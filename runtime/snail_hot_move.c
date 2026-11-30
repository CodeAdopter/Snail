// Moving a running program's values to a new layout (docs/hot.md), part of the hot runtime that
// follows runtime/snail_hot.c.
//
// When a change gives a struct new fields, takes some away or changes their types, the patch has
// the struct under a new C name (compiler/src/emit/hot_names.snail), and every global and local of
// main that holds it, directly or through lists, arrays and pointers, under a new name with new
// storage. The patch lists those as roots, each with a description of its type
// (compiler/src/emit/hot_types.snail). A new root that has an old one of the same name before its
// version gets the old one's value, moved to the new layout:
//
//   - A struct's fields are matched by name. A new field starts at its default, a field that is
//     gone is dropped, and a number whose type changed is converted. An enum's value is matched by
//     the member's name.
//   - A list of a changed type gets new items, converted one by one; an object reached through a
//     pointer is moved the same way, with the whole block sn_alloc gave out for it. The runtime
//     keeps the address and size of every such block, so it knows where each object begins and how
//     many items it holds.
//   - Then every pointer in the program's data that points into something that moved, through a
//     type that did not change as well, as &shot.pos does, is pointed at the new place.
//
// Old values are never freed, so a pointer kept where no type says it is a pointer still reaches
// valid memory. Anything the move cannot account for for certain, such as a pointer to a changed
// type into memory sn_alloc did not give out, a union holding a changed type, or an enum member
// that is gone while a value holds it, refuses the patch before anything changes, with the reason.
//
// snailc puts this file between runtime/snail_hot_types.h and runtime/snail_hot_save.c in a hot
// build's sn_hot.c.

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---- The blocks sn_alloc gave out ---------------------------------------------------------------

typedef struct { uintptr_t at; unsigned long long bytes; } sn_hot_block;

// Open addressing by address: 0 is an empty slot, 1 a removed one.
static sn_hot_block *sn_hot_blocks;
static size_t sn_hot_block_cap;
static size_t sn_hot_block_used;    // live and removed slots
static volatile LONG sn_hot_block_lock;

static void sn_hot_lock_blocks(void)
{
    while (InterlockedExchange(&sn_hot_block_lock, 1)) YieldProcessor();
}

static void sn_hot_unlock_blocks(void) { InterlockedExchange(&sn_hot_block_lock, 0); }

static size_t sn_hot_block_slot(uintptr_t at)
{
    return (size_t)(((uint64_t)at >> 6) * 11400714819323198485ull >> 20) & (sn_hot_block_cap - 1);
}

static void sn_hot_block_put(uintptr_t at, unsigned long long bytes)
{
    if ((sn_hot_block_used + 1) * 2 > sn_hot_block_cap)
    {
        sn_hot_block *old = sn_hot_blocks;
        size_t old_cap = sn_hot_block_cap;
        size_t live = 0;
        for (size_t i = 0; i < old_cap; i++)
            if (old[i].at > 1) live++;
        sn_hot_block_cap = 1 << 12;
        while (sn_hot_block_cap < (live + 1) * 4) sn_hot_block_cap *= 2;
        sn_hot_blocks = (sn_hot_block *)calloc(sn_hot_block_cap, sizeof(sn_hot_block));
        sn_hot_block_used = 0;
        for (size_t i = 0; i < old_cap; i++)
        {
            if (old[i].at <= 1) continue;
            size_t k = sn_hot_block_slot(old[i].at);
            while (sn_hot_blocks[k].at) k = (k + 1) & (sn_hot_block_cap - 1);
            sn_hot_blocks[k] = old[i];
            sn_hot_block_used++;
        }
        free(old);
    }
    size_t k = sn_hot_block_slot(at);
    while (sn_hot_blocks[k].at > 1 && sn_hot_blocks[k].at != at) k = (k + 1) & (sn_hot_block_cap - 1);
    if (sn_hot_blocks[k].at == 0) sn_hot_block_used++;
    sn_hot_blocks[k].at = at;
    sn_hot_blocks[k].bytes = bytes;
}

// Whether a checkpoint holds the block at (runtime/snail_hot_save.c).
static int sn_hot_is_held(uintptr_t at);

// sn_alloc in a hot build tells the runtime of each block it gives out and takes back.
void sn_hot_note_alloc(void *p, unsigned long long bytes)
{
    sn_hot_lock_blocks();
    sn_hot_block_put((uintptr_t)p, bytes);
    sn_hot_unlock_blocks();
}

// Gives whether sn_free must keep the block's memory, which a checkpoint holds.
int sn_hot_note_free(void *p)
{
    if (!p) return 0;
    sn_hot_lock_blocks();
    if (sn_hot_block_cap)
    {
        size_t k = sn_hot_block_slot((uintptr_t)p);
        while (sn_hot_blocks[k].at)
        {
            if (sn_hot_blocks[k].at == (uintptr_t)p) { sn_hot_blocks[k].at = 1; break; }
            k = (k + 1) & (sn_hot_block_cap - 1);
        }
    }
    int held = sn_hot_is_held((uintptr_t)p);
    sn_hot_unlock_blocks();
    return held;
}

// Memory as sn_alloc gives it: zeroed, aligned to 64 bytes, and noted.
static void *sn_hot_alloc(unsigned long long bytes)
{
    unsigned long long size = (bytes + 63) & ~63ull;
    if (size == 0) size = 64;
    void *p = _aligned_malloc((size_t)size, 64);
    if (!p) return 0;
    memset(p, 0, (size_t)size);
    sn_hot_note_alloc(p, bytes);
    return p;
}

// ---- Roots -------------------------------------------------------------------------------------

// Every root the program has had: its build's, then each patch's, with its starting value, which a
// reset puts back (runtime/snail_hot.c). A root whose value moved to a newer one is retired. A
// global marked @keep (kind 4) is one a reset leaves alone.
typedef struct { const sn_hot_root *root; void *start; int retired; int replacing; } sn_hot_root_entry;

static sn_hot_root_entry *sn_hot_roots_known;
static int sn_hot_root_count;
static int sn_hot_root_cap;

static void *sn_hot_copy_of(const void *p, long long size)
{
    void *copy = malloc((size_t)size + 1);
    if (copy) memcpy(copy, p, (size_t)size);
    return copy;
}

// Adds a root with its starting value, or the value it holds now when start is 0.
static void sn_hot_add_root(const sn_hot_root *r, void *start)
{
    if (sn_hot_root_count == sn_hot_root_cap)
    {
        sn_hot_root_cap = sn_hot_root_cap ? sn_hot_root_cap * 2 : 256;
        size_t bytes = (size_t)sn_hot_root_cap * sizeof(sn_hot_root_entry);
        sn_hot_roots_known = (sn_hot_root_entry *)realloc(sn_hot_roots_known, bytes);
    }
    if (!start) start = sn_hot_copy_of(r->at, r->type->size);
    sn_hot_roots_known[sn_hot_root_count++] = (sn_hot_root_entry){ r, start, 0, 0 };
}

static sn_hot_root_entry *sn_hot_root_named(const char *name)
{
    for (int i = sn_hot_root_count - 1; i >= 0; i--)
        if (strcmp(sn_hot_roots_known[i].root->name, name) == 0) return &sn_hot_roots_known[i];
    return 0;
}

// The length of a root's name without its version: a global's "__v" and hex digits, a local's
// last "_" and hex digits (emit/hot_main.snail names its storage after its type).
static size_t sn_hot_stable_length(const sn_hot_root *r)
{
    size_t n = strlen(r->name);
    size_t k = n;
    while (k > 0)
    {
        char c = r->name[k - 1];
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'))) break;
        k--;
    }
    if (r->kind == 1 || r->kind == 4)
        return k >= 3 && k < n && r->name[k - 1] == 'v' && r->name[k - 2] == '_' && r->name[k - 3] == '_' ? k - 3 : n;
    return k >= 1 && k < n && r->name[k - 1] == '_' ? k - 1 : n;
}

// The root a new one takes the value of: the newest one of the same kind and name before its
// version, not retired. A let of main has a hash of its declaration in that name, so one written
// differently is made again instead.
static sn_hot_root_entry *sn_hot_root_before(const sn_hot_root *r)
{
    size_t n = sn_hot_stable_length(r);
    for (int i = sn_hot_root_count - 1; i >= 0; i--)
    {
        sn_hot_root_entry *e = &sn_hot_roots_known[i];
        if (e->retired || e->root->kind != r->kind) continue;
        if (sn_hot_stable_length(e->root) == n && strncmp(e->root->name, r->name, n) == 0) return e;
    }
    return 0;
}

// ---- Moving ------------------------------------------------------------------------------------

// A range of old memory that moved: items of old_type from old_at, now items of new_type at new_at.
typedef struct
{
    uintptr_t old_at;
    uintptr_t old_end;
    unsigned char *new_at;
    const sn_hot_type *old_type;
    const sn_hot_type *new_type;
} sn_hot_moved;

// A pointer in new memory still holding an old address, of a type whose items changed: where it
// is, and its old and new item types. A slice also has its length.
typedef struct
{
    unsigned char *slot;
    const sn_hot_type *old_type;
    const sn_hot_type *new_type;
    int is_slice;
} sn_hot_pending;

// A function a patch defines: its name and where it was placed.
typedef struct { const char *name; void *at; } sn_hot_function;

// The name the program or a patch gives the function at an address (runtime/snail_hot.c).
static const char *sn_hot_name_at(uintptr_t at);

// Whether two C names are one name but for their versions, each "__v" and eight hex digits.
static int sn_hot_same_but_versions(const char *a, const char *b)
{
    for (;;)
    {
        for (int k = 0; k < 2; k++)
        {
            const char **s = k == 0 ? &a : &b;
            const char *t = *s;
            if (t[0] == '_' && t[1] == '_' && t[2] == 'v')
            {
                int hex = 0;
                while (hex < 8)
                {
                    char c = t[3 + hex];
                    if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'))) break;
                    hex++;
                }
                if (hex == 8) *s = t + 11;
            }
        }
        if (*a != *b) return 0;
        if (!*a) return 1;
        a++;
        b++;
    }
}

// A pointer to write once the move is certain.
typedef struct { void **slot; void *value; } sn_hot_write;

typedef struct
{
    sn_hot_moved *moved;
    int moved_count, moved_cap;
    sn_hot_pending *pending;
    int pending_count, pending_cap;
    sn_hot_write *writes;
    int write_count, write_cap;
    sn_hot_block *blocks;           // the live blocks, sorted by address
    size_t block_count;
    uintptr_t *seen;                // the fix-up walk's visited (address, type) pairs, hashed
    size_t seen_cap, seen_count;
    long long values;               // values moved
    int failed;
    char error[512];
    char report[1024];
    const char *noted[64];          // the struct types whose changes the report names
    int noted_count;
    const sn_hot_function *fresh;   // the functions the patch defines, for function values
    int fresh_count;
} sn_hot_mover;

static void sn_hot_fail(sn_hot_mover *m, const char *text, const char *what)
{
    if (m->failed) return;
    m->failed = 1;
    snprintf(m->error, sizeof m->error, text, what);
}

static void sn_hot_say(sn_hot_mover *m, const char *text)
{
    size_t n = strlen(m->report);
    if (n + strlen(text) + 3 >= sizeof m->report) return;
    if (n) strcat(m->report, "; ");
    strcat(m->report, text);
}

static int sn_hot_same(const sn_hot_type *a, const sn_hot_type *b)
{
    return a == b || (a->size == b->size && a->kind == b->kind && strcmp(a->name, b->name) == 0);
}

// The name a type had before its version, for the report: Shot for Shot__v1A2B3C4D.
static void sn_hot_shown(const char *name, char *out, size_t size)
{
    snprintf(out, size, "%s", name);
    char *v = strstr(out, "__v");
    while (v && strstr(v + 1, "__v")) v = strstr(v + 1, "__v");
    if (v) *v = 0;
}

static void sn_hot_add_moved(sn_hot_mover *m, uintptr_t old_at, long long count, unsigned char *new_at,
    const sn_hot_type *old_type, const sn_hot_type *new_type)
{
    if (m->moved_count == m->moved_cap)
    {
        m->moved_cap = m->moved_cap ? m->moved_cap * 2 : 64;
        m->moved = (sn_hot_moved *)realloc(m->moved, (size_t)m->moved_cap * sizeof(sn_hot_moved));
    }
    uintptr_t old_end = old_at + (uintptr_t)(count * old_type->size);
    m->moved[m->moved_count++] = (sn_hot_moved){ old_at, old_end, new_at, old_type, new_type };
}

static sn_hot_moved *sn_hot_find_moved(sn_hot_mover *m, uintptr_t at)
{
    for (int i = 0; i < m->moved_count; i++)
        if (at >= m->moved[i].old_at && at < m->moved[i].old_end) return &m->moved[i];
    return 0;
}

static const sn_hot_block *sn_hot_find_block(sn_hot_mover *m, uintptr_t at)
{
    size_t lo = 0, hi = m->block_count;
    while (lo < hi)
    {
        size_t mid = (lo + hi) / 2;
        if (m->blocks[mid].at <= at) lo = mid + 1;
        else hi = mid;
    }
    if (lo == 0) return 0;
    const sn_hot_block *b = &m->blocks[lo - 1];
    return at < b->at + b->bytes ? b : 0;
}

static int sn_hot_block_order(const void *a, const void *b)
{
    uintptr_t x = ((const sn_hot_block *)a)->at, y = ((const sn_hot_block *)b)->at;
    return x < y ? -1 : x > y;
}

// A number as the type t holds it, as a double and, exactly, as an integer.
static void sn_hot_read_number(const unsigned char *p, const sn_hot_type *t, double *f, long long *i)
{
    *f = 0;
    *i = 0;
    if (t->kind == SN_HOT_FLOAT)
    {
        if (t->size == 4) { float v; memcpy(&v, p, 4); *f = v; }
        else memcpy(f, p, 8);
        *i = (long long)*f;
        return;
    }
    unsigned long long u = 0;
    memcpy(&u, p, (size_t)(t->size < 8 ? t->size : 8));
    if (t->kind == SN_HOT_INT && t->size < 8 && (u >> (t->size * 8 - 1)) & 1) u |= ~0ull << (t->size * 8);
    *i = (long long)u;
    *f = t->kind == SN_HOT_UINT ? (double)u : (double)*i;
}

static void sn_hot_write_number(unsigned char *p, const sn_hot_type *t, double f, long long i, int from_float)
{
    if (t->kind == SN_HOT_FLOAT)
    {
        double v = from_float ? f : (double)i;
        if (t->size == 4) { float x = (float)v; memcpy(p, &x, 4); }
        else memcpy(p, &v, 8);
        return;
    }
    long long v = from_float ? (long long)f : i;
    if (t->kind == SN_HOT_BOOL) v = v != 0;
    memcpy(p, &v, (size_t)(t->size < 8 ? t->size : 8));
}

static int sn_hot_numeric(const sn_hot_type *t)
{
    return t->kind == SN_HOT_INT || t->kind == SN_HOT_UINT || t->kind == SN_HOT_FLOAT || t->kind == SN_HOT_BOOL;
}

static void sn_hot_start_value(unsigned char *p, const sn_hot_type *t)
{
    if (t->start) memcpy(p, t->start, (size_t)t->size);
    else if (t->kind == SN_HOT_ARRAY && t->elem && t->elem->start)
        for (long long i = 0; i < t->length; i++) memcpy(p + i * t->elem->size, t->elem->start, (size_t)t->elem->size);
    else memset(p, 0, (size_t)t->size);
}

// Puts back into to, a value of type t, what the structs marked @keep in it hold in now, the value
// it had: a reset leaves those as they are.
static void sn_hot_keep_back(unsigned char *to, const unsigned char *now, const sn_hot_type *t, int depth)
{
    if (depth > 32) return;
    if (t->keep)
    {
        memcpy(to, now, (size_t)t->size);
        return;
    }
    if (t->kind == SN_HOT_STRUCT)
        for (int i = 0; i < t->count; i++)
            sn_hot_keep_back(to + t->fields[i].offset, now + t->fields[i].offset, t->fields[i].type, depth + 1);
    else if (t->kind == SN_HOT_ARRAY && t->elem && (t->elem->kind == SN_HOT_STRUCT || t->elem->kind == SN_HOT_ARRAY))
        for (long long i = 0; i < t->length; i++)
            sn_hot_keep_back(to + i * t->elem->size, now + i * t->elem->size, t->elem, depth + 1);
}

static void sn_hot_convert(sn_hot_mover *m, const unsigned char *old, const sn_hot_type *ot, unsigned char *nw,
    const sn_hot_type *nt, const char *where);

// Names what changed in a struct, once for each struct.
static void sn_hot_note_struct(sn_hot_mover *m, const sn_hot_type *ot, const sn_hot_type *nt)
{
    for (int i = 0; i < m->noted_count; i++)
        if (m->noted[i] == nt->name) return;
    if (m->noted_count < 64) m->noted[m->noted_count++] = nt->name;
    char shown[128], text[512];
    sn_hot_shown(nt->name, shown, sizeof shown);
    if (shown[0] >= '0' && shown[0] <= '9') return;   // a tuple
    int n = snprintf(text, sizeof text, "%s", shown);
    const char *sep = ": ";
    for (int i = 0; i < nt->count; i++)
    {
        int found = 0;
        for (int k = 0; k < ot->count; k++)
            if (strcmp(ot->fields[k].name, nt->fields[i].name) == 0) found = 1;
        if (!found && n < (int)sizeof text - 64)
        {
            n += snprintf(text + n, sizeof text - (size_t)n, "%snew %s", sep, nt->fields[i].name);
            sep = ", ";
        }
    }
    for (int k = 0; k < ot->count; k++)
    {
        int found = 0;
        for (int i = 0; i < nt->count; i++)
            if (strcmp(ot->fields[k].name, nt->fields[i].name) == 0) found = 1;
        if (!found && n < (int)sizeof text - 64)
        {
            n += snprintf(text + n, sizeof text - (size_t)n, "%s%s gone", sep, ot->fields[k].name);
            sep = ", ";
        }
    }
    if (strcmp(sep, ", ") == 0) sn_hot_say(m, text);
}

static void sn_hot_convert_struct(sn_hot_mover *m, const unsigned char *old, const sn_hot_type *ot, unsigned char *nw,
    const sn_hot_type *nt, const char *where)
{
    sn_hot_start_value(nw, nt);
    for (int i = 0; i < nt->count; i++)
    {
        const sn_hot_field *nf = &nt->fields[i];
        for (int k = 0; k < ot->count; k++)
        {
            const sn_hot_field *of = &ot->fields[k];
            if (strcmp(of->name, nf->name) != 0) continue;
            sn_hot_convert(m, old + of->offset, of->type, nw + nf->offset, nf->type, where);
            break;
        }
    }
    sn_hot_note_struct(m, ot, nt);
}

static void sn_hot_add_pending(sn_hot_mover *m, unsigned char *slot, const sn_hot_type *ot, const sn_hot_type *nt,
    int is_slice)
{
    if (m->pending_count == m->pending_cap)
    {
        m->pending_cap = m->pending_cap ? m->pending_cap * 2 : 64;
        m->pending = (sn_hot_pending *)realloc(m->pending, (size_t)m->pending_cap * sizeof(sn_hot_pending));
    }
    m->pending[m->pending_count++] = (sn_hot_pending){ slot, ot, nt, is_slice };
}

// Writes into nw, of type nt, the value at old, of type ot. Writes only new memory.
static void sn_hot_convert(sn_hot_mover *m, const unsigned char *old, const sn_hot_type *ot, unsigned char *nw,
    const sn_hot_type *nt, const char *where)
{
    if (m->failed) return;
    if (sn_hot_same(ot, nt))
    {
        memcpy(nw, old, (size_t)nt->size);
        return;
    }
    m->values++;
    if (sn_hot_numeric(ot) && sn_hot_numeric(nt))
    {
        double f;
        long long i;
        sn_hot_read_number(old, ot, &f, &i);
        sn_hot_write_number(nw, nt, f, i, ot->kind == SN_HOT_FLOAT);
        return;
    }
    if (ot->kind == SN_HOT_ENUM && nt->kind == SN_HOT_ENUM)
    {
        long long v = 0;
        memcpy(&v, old, (size_t)(ot->size < 8 ? ot->size : 8));
        if (ot->size < 8) v &= (1ll << (ot->size * 8)) - 1;
        const char *name = 0;
        for (int k = 0; k < ot->count; k++)
            if (ot->members[k].value == v) name = ot->members[k].name;
        if (!name) { memcpy(nw, old, (size_t)(nt->size < ot->size ? nt->size : ot->size)); return; }
        for (int k = 0; k < nt->count; k++)
        {
            if (strcmp(nt->members[k].name, name) != 0) continue;
            long long w = nt->members[k].value;
            memcpy(nw, &w, (size_t)(nt->size < 8 ? nt->size : 8));
            return;
        }
        char text[256];
        snprintf(text, sizeof text, "%s holds the enum member %s, which is gone", where, name);
        sn_hot_fail(m, "%s", text);
        return;
    }
    if (ot->kind != nt->kind)
    {
        // A field whose type changed to another kind starts at its default.
        sn_hot_start_value(nw, nt);
        return;
    }
    switch (nt->kind)
    {
    case SN_HOT_STRUCT:
        sn_hot_convert_struct(m, old, ot, nw, nt, where);
        return;
    case SN_HOT_ARRAY:
    {
        sn_hot_start_value(nw, nt);
        long long n = ot->length < nt->length ? ot->length : nt->length;
        for (long long i = 0; i < n; i++)
            sn_hot_convert(m, old + i * ot->elem->size, ot->elem, nw + i * nt->elem->size, nt->elem, where);
        return;
    }
    case SN_HOT_LIST:
    {
        void *items;
        long long len;
        memcpy(&items, old, 8);
        memcpy(&len, old + 8, 8);
        memset(nw, 0, 24);
        if (!items || len <= 0) return;
        // A list copied by value shares its items with the original: they move once.
        sn_hot_moved *done = sn_hot_find_moved(m, (uintptr_t)items);
        if (done && done->old_at == (uintptr_t)items && done->new_type == nt->elem)
        {
            memcpy(nw, &done->new_at, 8);
            memcpy(nw + 8, &len, 8);
            memcpy(nw + 16, &len, 8);
            return;
        }
        unsigned char *fresh = (unsigned char *)sn_hot_alloc((unsigned long long)(len * nt->elem->size));
        if (!fresh) { sn_hot_fail(m, "%s", "out of memory"); return; }
        sn_hot_add_moved(m, (uintptr_t)items, len, fresh, ot->elem, nt->elem);
        for (long long i = 0; i < len; i++)
            sn_hot_convert(m, (const unsigned char *)items + i * ot->elem->size, ot->elem, fresh + i * nt->elem->size,
                nt->elem, where);
        memcpy(nw, &fresh, 8);
        memcpy(nw + 8, &len, 8);
        memcpy(nw + 16, &len, 8);
        return;
    }
    case SN_HOT_SLICE:
    case SN_HOT_PTR:
        memcpy(nw, old, (size_t)nt->size);
        if (!ot->elem || !nt->elem) return;
        sn_hot_add_pending(m, nw, ot->elem, nt->elem, nt->kind == SN_HOT_SLICE);
        return;
    case SN_HOT_UNION:
        sn_hot_fail(m, "%s holds a union whose types changed, and a union does not say which of them it holds", where);
        return;
    case SN_HOT_FN:
    {
        // A function value kept in data names a function by its thunk, and captures nothing: it
        // now names the patch's copy of the same function, whose parameters changed with it.
        void *fn;
        memcpy(nw, old, (size_t)nt->size);
        memcpy(&fn, old, 8);
        if (!fn) return;
        const char *name = sn_hot_name_at((uintptr_t)fn);
        size_t n = name ? strlen(name) : 0;
        if (n > 7 && strcmp(name + n - 7, "__value") == 0)
            for (int i = 0; i < m->fresh_count; i++)
                if (sn_hot_same_but_versions(m->fresh[i].name, name))
                {
                    memcpy(nw, &m->fresh[i].at, 8);
                    return;
                }
        sn_hot_fail(m, "%s holds a function value whose parameters changed, and the change has no new copy of it",
            where);
        return;
    }
    default:
        sn_hot_start_value(nw, nt);
        return;
    }
}

// Where a pointer to a want, at inner bytes into an item of old type ot, points in the item's new
// layout nt, as an offset from the new item's start: the item itself when it is a want, else the
// field it points into, found by name. -1 when that field is gone or its type changed.
static long long sn_hot_map_offset(const sn_hot_type *ot, const sn_hot_type *nt, long long inner,
    const sn_hot_type *want)
{
    if (inner == 0 && (!want || sn_hot_same(ot, want))) return 0;
    if (sn_hot_same(ot, nt)) return inner;
    if (ot->kind == SN_HOT_ARRAY && nt->kind == SN_HOT_ARRAY)
    {
        long long i = inner / ot->elem->size;
        if (i >= nt->length) return -1;
        long long r = sn_hot_map_offset(ot->elem, nt->elem, inner - i * ot->elem->size, want);
        return r < 0 ? -1 : i * nt->elem->size + r;
    }
    if (ot->kind != SN_HOT_STRUCT || nt->kind != SN_HOT_STRUCT) return -1;
    for (int k = ot->count - 1; k >= 0; k--)
    {
        const sn_hot_field *of = &ot->fields[k];
        if (inner < of->offset || inner >= of->offset + of->type->size) continue;
        for (int i = 0; i < nt->count; i++)
        {
            if (strcmp(nt->fields[i].name, of->name) != 0) continue;
            long long r = sn_hot_map_offset(of->type, nt->fields[i].type, inner - of->offset, want);
            return r < 0 ? -1 : nt->fields[i].offset + r;
        }
        return -1;
    }
    return -1;
}

// The new address of old memory at, which a pointer to a want holds, when it moved; 0 when it did
// not. Fails when it moved but the part it points into has no place in the new layout.
static void *sn_hot_new_address(sn_hot_mover *m, uintptr_t at, const sn_hot_type *want, int *moved)
{
    *moved = 0;
    sn_hot_moved *r = sn_hot_find_moved(m, at);
    if (!r) return 0;
    *moved = 1;
    long long i = (long long)(at - r->old_at) / r->old_type->size;
    long long inner = (long long)(at - r->old_at) - i * r->old_type->size;
    long long mapped = sn_hot_map_offset(r->old_type, r->new_type, inner, want);
    if (mapped < 0)
    {
        char shown[128];
        sn_hot_shown(r->new_type->name, shown, sizeof shown);
        sn_hot_fail(m, "a pointer points into a field of %s that is gone or changed", shown);
        return 0;
    }
    return r->new_at + i * r->new_type->size + mapped;
}

// Points the pointers left in new memory at their targets' new places, moving each target the
// first time: a list's items moved already, and any other target moves with the whole block
// sn_alloc gave out for it.
static void sn_hot_resolve(sn_hot_mover *m)
{
    for (int k = 0; k < m->pending_count && !m->failed; k++)
    {
        sn_hot_pending p = m->pending[k];
        void *target;
        memcpy(&target, p.slot, 8);
        if (!target) continue;
        int moved;
        void *fresh = sn_hot_new_address(m, (uintptr_t)target, p.old_type, &moved);
        if (!moved)
        {
            const sn_hot_block *b = sn_hot_find_block(m, (uintptr_t)target);
            char shown[128];
            sn_hot_shown(p.new_type->name, shown, sizeof shown);
            if (!b)
            {
                sn_hot_fail(m, "a pointer to %s points into memory sn_alloc did not give out, so the objects "
                    "around it are not known", shown);
                return;
            }
            uintptr_t item = (uintptr_t)p.old_type->size;
            if (b->bytes % (unsigned long long)item != 0 || ((uintptr_t)target - b->at) % item != 0)
            {
                sn_hot_fail(m, "a pointer to %s points into a block that does not hold whole items of it", shown);
                return;
            }
            long long count = (long long)(b->bytes / (unsigned long long)p.old_type->size);
            unsigned char *block = (unsigned char *)sn_hot_alloc((unsigned long long)(count * p.new_type->size));
            if (!block) { sn_hot_fail(m, "%s", "out of memory"); return; }
            sn_hot_add_moved(m, b->at, count, block, p.old_type, p.new_type);
            for (long long i = 0; i < count; i++)
            {
                const unsigned char *from = (const unsigned char *)b->at + i * p.old_type->size;
                sn_hot_convert(m, from, p.old_type, block + i * p.new_type->size, p.new_type, shown);
            }
            fresh = sn_hot_new_address(m, (uintptr_t)target, p.old_type, &moved);
        }
        if (p.is_slice)
        {
            long long len;
            memcpy(&len, p.slot + 8, 8);
            sn_hot_moved *r = sn_hot_find_moved(m, (uintptr_t)target);
            if (r && (uintptr_t)target + (uintptr_t)(len * p.old_type->size) > r->old_end)
            {
                sn_hot_fail(m, "%s", "a slice reaches past the items that moved");
                return;
            }
        }
        memcpy(p.slot, &fresh, 8);
    }
}

// ---- Pointers into what moved ------------------------------------------------------------------

static int sn_hot_seen(sn_hot_mover *m, uintptr_t at, const sn_hot_type *t)
{
    if ((m->seen_count + 1) * 2 > m->seen_cap)
    {
        uintptr_t *old = m->seen;
        size_t old_cap = m->seen_cap;
        m->seen_cap = old_cap ? old_cap * 2 : 1 << 14;
        m->seen = (uintptr_t *)calloc(m->seen_cap * 2, sizeof(uintptr_t));
        m->seen_count = 0;
        for (size_t i = 0; i < old_cap; i++)
        {
            if (!old[i * 2]) continue;
            size_t k = (size_t)((old[i * 2] ^ old[i * 2 + 1] * 31) * 11400714819323198485ull >> 20) & (m->seen_cap - 1);
            while (m->seen[k * 2]) k = (k + 1) & (m->seen_cap - 1);
            m->seen[k * 2] = old[i * 2];
            m->seen[k * 2 + 1] = old[i * 2 + 1];
            m->seen_count++;
        }
        free(old);
    }
    size_t k = (size_t)((at ^ (uintptr_t)t * 31) * 11400714819323198485ull >> 20) & (m->seen_cap - 1);
    while (m->seen[k * 2])
    {
        if (m->seen[k * 2] == at && m->seen[k * 2 + 1] == (uintptr_t)t) return 1;
        k = (k + 1) & (m->seen_cap - 1);
    }
    m->seen[k * 2] = at;
    m->seen[k * 2 + 1] = (uintptr_t)t;
    m->seen_count++;
    return 0;
}

// Whether a value of type t can hold a pointer, which the walk below follows.
static int sn_hot_has_pointers(const sn_hot_type *t, int depth)
{
    if (depth > 32) return 1;
    switch (t->kind)
    {
    case SN_HOT_LIST: case SN_HOT_SLICE: case SN_HOT_PTR: return t->elem != 0;
    case SN_HOT_ARRAY: return sn_hot_has_pointers(t->elem, depth + 1);
    case SN_HOT_STRUCT:
        for (int i = 0; i < t->count; i++)
            if (sn_hot_has_pointers(t->fields[i].type, depth + 1)) return 1;
        return 0;
    default: return 0;
    }
}

static void sn_hot_add_write(sn_hot_mover *m, void **slot, void *value)
{
    if (m->write_count == m->write_cap)
    {
        m->write_cap = m->write_cap ? m->write_cap * 2 : 64;
        m->writes = (sn_hot_write *)realloc(m->writes, (size_t)m->write_cap * sizeof(sn_hot_write));
    }
    m->writes[m->write_count++] = (sn_hot_write){ slot, value };
}

// Walks the value at p of type t, noting a new address for each pointer into what moved, and
// walks on through every pointer, list and slice to the values they reach.
static void sn_hot_walk(sn_hot_mover *m, unsigned char *p, const sn_hot_type *t, int depth)
{
    if (m->failed || !sn_hot_has_pointers(t, 0) || depth > 10000) return;
    switch (t->kind)
    {
    case SN_HOT_STRUCT:
        for (int i = 0; i < t->count; i++)
            sn_hot_walk(m, p + t->fields[i].offset, t->fields[i].type, depth);
        return;
    case SN_HOT_ARRAY:
        for (long long i = 0; i < t->length; i++)
            sn_hot_walk(m, p + i * t->elem->size, t->elem, depth);
        return;
    case SN_HOT_LIST:
    case SN_HOT_SLICE:
    case SN_HOT_PTR:
    {
        void *target;
        memcpy(&target, p, 8);
        if (!target || !t->elem) return;
        int moved;
        void *fresh = sn_hot_new_address(m, (uintptr_t)target, t->elem, &moved);
        if (m->failed) return;
        if (moved)
        {
            sn_hot_add_write(m, (void **)p, fresh);
            target = fresh;
        }
        long long count = 1;
        if (t->kind != SN_HOT_PTR) memcpy(&count, p + 8, 8);
        if (count <= 0 || !sn_hot_has_pointers(t->elem, 0)) return;
        // Only memory known to hold the program's values is read: a block sn_alloc gave out, or a
        // root. A pointer kept after its block was freed is not followed.
        uintptr_t end = 0;
        const sn_hot_block *b = sn_hot_find_block(m, (uintptr_t)target);
        if (b) end = b->at + (uintptr_t)b->bytes;
        else
        {
            for (int i = 0; i < sn_hot_root_count && !end; i++)
            {
                const sn_hot_root *r = sn_hot_roots_known[i].root;
                uintptr_t at = (uintptr_t)r->at;
                if ((uintptr_t)target >= at && (uintptr_t)target < at + (uintptr_t)r->type->size)
                    end = at + (uintptr_t)r->type->size;
            }
            if (!end) return;
        }
        if ((uintptr_t)target + (uintptr_t)(count * t->elem->size) > end)
            count = (long long)((end - (uintptr_t)target) / (uintptr_t)t->elem->size);
        if (sn_hot_seen(m, (uintptr_t)target, t)) return;
        for (long long i = 0; i < count; i++)
            sn_hot_walk(m, (unsigned char *)target + i * t->elem->size, t->elem, depth + 1);
        return;
    }
    default:
        return;
    }
}

// ---- A patch's roots ---------------------------------------------------------------------------

// Plans the move of every old root a patch's roots replace, writing the new values into the new
// roots and new memory only. Returns 0 with the reason in m->error when it cannot be done for
// certain; nothing the program uses has changed then.
static int sn_hot_plan_move(sn_hot_mover *m, const sn_hot_root *roots, const sn_hot_function *fresh,
    int fresh_count)
{
    memset(m, 0, sizeof *m);
    m->fresh = fresh;
    m->fresh_count = fresh_count;
    int pairs = 0;
    for (const sn_hot_root *r = roots; r->name; r++)
        if (!sn_hot_root_named(r->name) && sn_hot_root_before(r)) pairs++;
    if (!pairs) return 1;
    // The blocks as they are now, sorted, to find the one an address is in.
    sn_hot_lock_blocks();
    m->blocks = (sn_hot_block *)malloc((sn_hot_block_cap + 1) * sizeof(sn_hot_block));
    for (size_t i = 0; i < sn_hot_block_cap; i++)
        if (sn_hot_blocks[i].at > 1) m->blocks[m->block_count++] = sn_hot_blocks[i];
    sn_hot_unlock_blocks();
    qsort(m->blocks, m->block_count, sizeof(sn_hot_block), sn_hot_block_order);

    char kept[512] = "";
    for (const sn_hot_root *r = roots; r->name && !m->failed; r++)
    {
        if (sn_hot_root_named(r->name)) continue;
        sn_hot_root_entry *before = sn_hot_root_before(r);
        if (!before) continue;
        before->replacing = 1;
        const sn_hot_root *o = before->root;
        // A local of main that has no value yet has nothing to move.
        if (o->set && !*o->set) continue;
        char shown[128];
        snprintf(shown, sizeof shown, "%.*s", (int)sn_hot_stable_length(r), r->name);
        // A let's name ends in a hash of its declaration too, which the report leaves out.
        if (r->kind == 3)
        {
            char *cut = strrchr(shown, '_');
            if (cut && cut > shown) *cut = 0;
        }
        const char *name = shown;
        if (strncmp(shown, "snl_", 4) == 0) name = shown + 4;
        else if (strncmp(shown, "snk_m_", 6) == 0) name = shown + 6;
        sn_hot_add_moved(m, (uintptr_t)o->at, 1, (unsigned char *)r->at, o->type, r->type);
        sn_hot_convert(m, (const unsigned char *)o->at, o->type, (unsigned char *)r->at, r->type, name);
        if (strlen(kept) + strlen(name) + 3 < sizeof kept)
        {
            if (kept[0]) strcat(kept, ", ");
            strcat(kept, name);
        }
    }
    sn_hot_resolve(m);
    if (m->failed) return 0;
    if (kept[0])
    {
        char text[1600];
        snprintf(text, sizeof text, "%s%s%s", kept, m->report[0] ? "; " : "", m->report);
        snprintf(m->report, sizeof m->report, "%s", text);
    }
    // Every root still in use, and the new ones, may hold a pointer into what moved.
    for (int i = 0; i < sn_hot_root_count && !m->failed; i++)
    {
        sn_hot_root_entry *e = &sn_hot_roots_known[i];
        if (!e->retired && !e->replacing) sn_hot_walk(m, (unsigned char *)e->root->at, e->root->type, 0);
    }
    for (const sn_hot_root *r = roots; r->name && !m->failed; r++)
        if (!sn_hot_root_named(r->name)) sn_hot_walk(m, (unsigned char *)r->at, r->type, 0);
    return !m->failed;
}

// Takes back a plan that cannot be carried out: the roots it would replace stay in use.
static void sn_hot_cancel_move(void)
{
    for (int i = 0; i < sn_hot_root_count; i++)
        sn_hot_roots_known[i].replacing = 0;
}

// Finishes the move once the patch is in: writes the pointers into what moved, marks the moved
// locals of main as having values, retires the old roots and adds the patch's, with the starting
// values starts holds for them.
static void sn_hot_finish_move(sn_hot_mover *m, const sn_hot_root *roots, void **starts)
{
    for (int i = 0; i < m->write_count; i++)
        *m->writes[i].slot = m->writes[i].value;
    for (int k = 0; roots[k].name; k++)
    {
        const sn_hot_root *r = &roots[k];
        if (sn_hot_root_named(r->name)) continue;
        sn_hot_root_entry *before = sn_hot_root_before(r);
        if (before && before->replacing)
        {
            if (!before->root->set || *before->root->set)
                if (r->set) *r->set = 1;
            before->retired = 1;
        }
        sn_hot_add_root(r, starts[k]);
        starts[k] = 0;
    }
    sn_hot_cancel_move();
}

static void sn_hot_free_mover(sn_hot_mover *m)
{
    free(m->moved);
    free(m->pending);
    free(m->writes);
    free(m->blocks);
    free(m->seen);
}

#endif
