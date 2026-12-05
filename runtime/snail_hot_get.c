// `snailc hot get`: reads the program's values by their Snail names while it runs, so an agent can
// see a score, a position or a list's length without adding prints. A hot build describes every
// global and every local of main's top level, with the types they hold (runtime/snail_hot_types.h),
// so the runtime finds a value by name at a hot point, between frames, and writes it out as Snail
// prints values: `score = 6`, `pos = Vec3(x: 1.5, y: 0.0, z: -2.0)`. A path goes into a value:
// `pos.x`, `drops.len`, `drops[2].pos`, `scene.camera.position` through a pointer.
//
// It comes after runtime/snail_hot_move.c, whose list of roots it reads, and before
// runtime/snail_hot.c, which answers the session's request with what it writes.

#include <stdarg.h>
#ifndef _WIN32
#include <sys/mman.h>
#include <unistd.h>
#endif

// Writes `d` into `buf`, 32 bytes or more, as print writes a float: the shortest text that reads
// back as the same value, as an f32 if `single` is set (sn_float_text in runtime/snail.h). The
// build's sn_data.c defines it (compiler/src/emit/hot_types.snail), as this file is compiled
// without the runtime's header.
const char *sn_hot_base_float_text(char *buf, double d, int single);

// The most a value is written out to: items of a list or array, levels of structs inside structs,
// and characters of the whole answer.
#define SN_HOT_GET_ITEMS 8
#define SN_HOT_GET_DEPTH 4
#define SN_HOT_GET_ROOM 3000

// Returns true if `size` bytes at `at` may be read, so a pointer left dangling writes as one rather
// than ending the program.
static int sn_hot_get_readable(const void *at, long long size)
{
    if (!at || size < 0) return 0;
    if (size == 0) return 1;
#ifdef _WIN32
    uintptr_t p = (uintptr_t)at;
    uintptr_t end = p + (uintptr_t)size;
    while (p < end)
    {
        MEMORY_BASIC_INFORMATION m;
        if (!VirtualQuery((const void *)p, &m, sizeof m) || m.State != MEM_COMMIT) return 0;
        if (m.Protect & (PAGE_GUARD | PAGE_NOACCESS)) return 0;
        p = (uintptr_t)m.BaseAddress + m.RegionSize;
    }
    return 1;
#else
    long page = sysconf(_SC_PAGESIZE);
    uintptr_t first = (uintptr_t)at & ~(uintptr_t)(page - 1);
    uintptr_t end = (uintptr_t)at + (uintptr_t)size;
    unsigned char resident;
    for (uintptr_t p = first; p < end; p += (uintptr_t)page)
        if (mincore((void *)p, 1, &resident) != 0) return 0;
    return 1;
#endif
}

// What is written so far, and whether it ran out of room.
typedef struct
{
    char text[SN_HOT_GET_ROOM];
    size_t len;
} sn_hot_get_out;

static void sn_hot_get_add(sn_hot_get_out *o, const char *format, ...)
{
    if (o->len >= sizeof o->text - 1) return;
    va_list args;
    va_start(args, format);
    int n = vsnprintf(o->text + o->len, sizeof o->text - o->len, format, args);
    va_end(args);
    if (n < 0) return;
    o->len += (size_t)n;
    if (o->len >= sizeof o->text - 1)
    {
        o->len = sizeof o->text - 1;
        memcpy(o->text + o->len - 3, "...", 3);
    }
}

// Writes into `out` the Snail name of a C name: a type's or global's without "snl_", its version
// and private files' hashes ("__v" or "__p" and hex digits).
static void sn_hot_get_plain_name(const char *c_name, char *out, size_t size)
{
    const char *name = strncmp(c_name, "snl_", 4) == 0 ? c_name + 4 : c_name;
    size_t n = 0;
    for (const char *p = name; *p && n + 1 < size; )
    {
        if (p[0] == '_' && p[1] == '_' && (p[2] == 'v' || p[2] == 'p'))
        {
            const char *q = p + 3;
            while ((*q >= '0' && *q <= '9') || (*q >= 'A' && *q <= 'F')) q++;
            if (q - p >= 7)
            {
                p = q;
                continue;
            }
        }
        out[n++] = *p++;
    }
    out[n] = 0;
}

// Returns the length of the Snail name at the start of a local of main's storage name,
// "snk_m_<name>_<hash>" or "snk_m_<name>_<hash>_<hash>", or 0 if `c_name` is not one.
static size_t sn_hot_get_local_length(const char *c_name)
{
    if (strncmp(c_name, "snk_m_", 6) != 0) return 0;
    const char *name = c_name + 6;
    size_t n = strlen(name);
    // Up to two hashes of eight or more hex digits come off the end.
    for (int hashes = 0; hashes < 2; hashes++)
    {
        size_t k = n;
        while (k > 0 && ((name[k - 1] >= '0' && name[k - 1] <= '9') || (name[k - 1] >= 'A' && name[k - 1] <= 'F'))) k--;
        if (n - k < 8 || k == 0 || name[k - 1] != '_') break;
        n = k - 1;
    }
    return n;
}

// Returns the newest root, not retired, whose Snail name is `name`, the `len` characters at its
// start, preferring a local of main that holds a value, or 0.
static const sn_hot_root *sn_hot_get_root(const char *name, size_t len)
{
    const sn_hot_root *global = 0;
    char plain[256];
    for (int i = sn_hot_root_count - 1; i >= 0; i--)
    {
        const sn_hot_root_entry *e = &sn_hot_roots_known[i];
        if (e->retired) continue;
        const sn_hot_root *r = e->root;
        size_t local = sn_hot_get_local_length(r->name);
        if (local)
        {
            if (local == len && strncmp(r->name + 6, name, len) == 0 && (!r->set || *r->set)) return r;
            continue;
        }
        sn_hot_get_plain_name(r->name, plain, sizeof plain);
        if (!global && strlen(plain) == len && strncmp(plain, name, len) == 0) global = r;
    }
    return global;
}

// Reads a signed or unsigned integer of `size` bytes at `p`.
static long long sn_hot_get_int(const unsigned char *p, long long size, int is_signed)
{
    switch (size)
    {
    case 1: return is_signed ? (long long)*(const signed char *)p : (long long)*p;
    case 2: { short v; unsigned short u; memcpy(&v, p, 2); memcpy(&u, p, 2); return is_signed ? v : u; }
    case 4: { int v; unsigned u; memcpy(&v, p, 4); memcpy(&u, p, 4); return is_signed ? v : (long long)u; }
    default: { long long v; memcpy(&v, p, 8); return v; }
    }
}

static void sn_hot_get_value(sn_hot_get_out *o, const unsigned char *p, const sn_hot_type *t, int depth);

// Writes `count` items of `elem` from `items`, at most SN_HOT_GET_ITEMS of them, as [a, b, ...].
static void sn_hot_get_items(sn_hot_get_out *o, const unsigned char *items, long long count, const sn_hot_type *elem,
    int depth)
{
    long long shown = count < SN_HOT_GET_ITEMS ? count : SN_HOT_GET_ITEMS;
    sn_hot_get_add(o, "[");
    if (!elem || !sn_hot_get_readable(items, shown * elem->size))
    {
        sn_hot_get_add(o, "%s]", count > 0 ? "?" : "");
        return;
    }
    for (long long i = 0; i < shown; i++)
    {
        if (i > 0) sn_hot_get_add(o, ", ");
        sn_hot_get_value(o, items + i * elem->size, elem, depth + 1);
    }
    if (count > shown) sn_hot_get_add(o, ", ... %lld more", count - shown);
    sn_hot_get_add(o, "]");
}

// Writes the value of type `t` at `p` as Snail prints it.
static void sn_hot_get_value(sn_hot_get_out *o, const unsigned char *p, const sn_hot_type *t, int depth)
{
    char name[256];
    switch (t->kind)
    {
    case SN_HOT_INT: sn_hot_get_add(o, "%lld", sn_hot_get_int(p, t->size, 1)); return;
    case SN_HOT_UINT: sn_hot_get_add(o, "%llu", (unsigned long long)sn_hot_get_int(p, t->size, 0)); return;
    case SN_HOT_BOOL: sn_hot_get_add(o, "%s", *p ? "true" : "false"); return;
    case SN_HOT_FLOAT:
    {
        double v;
        if (t->size == 4)
        {
            float f;
            memcpy(&f, p, 4);
            v = f;
        }
        else memcpy(&v, p, 8);
        char number[64];
        sn_hot_get_add(o, "%s", sn_hot_base_float_text(number, v, t->size == 4));
        return;
    }
    case SN_HOT_ENUM:
    {
        long long v = sn_hot_get_int(p, t->size, 1);
        for (int i = 0; i < t->count; i++)
            if (t->members[i].value == v)
            {
                sn_hot_get_add(o, "%s", t->members[i].name);
                return;
            }
        sn_hot_get_add(o, "%lld", v);
        return;
    }
    case SN_HOT_STRUCT:
    {
        sn_hot_get_plain_name(t->name, name, sizeof name);
        if (depth >= SN_HOT_GET_DEPTH)
        {
            sn_hot_get_add(o, "%s(...)", name);
            return;
        }
        // A tuple's fields are numbered and written bare.
        int tuple = t->count > 0 && strcmp(t->fields[0].name, "0") == 0;
        sn_hot_get_add(o, "%s(", tuple ? "" : name);
        for (int i = 0; i < t->count; i++)
        {
            if (i > 0) sn_hot_get_add(o, ", ");
            if (!tuple) sn_hot_get_add(o, "%s: ", t->fields[i].name);
            sn_hot_get_value(o, p + t->fields[i].offset, t->fields[i].type, depth + 1);
        }
        sn_hot_get_add(o, ")");
        return;
    }
    case SN_HOT_ARRAY: sn_hot_get_items(o, p, t->length, t->elem, depth); return;
    case SN_HOT_LIST:
    case SN_HOT_SLICE:
    {
        const unsigned char *items;
        long long len;
        memcpy(&items, p, 8);
        memcpy(&len, p + 8, 8);
        sn_hot_get_items(o, items, len, t->elem, depth);
        return;
    }
    case SN_HOT_PTR:
    {
        void *target;
        memcpy(&target, p, 8);
        sn_hot_get_add(o, target ? "%s at %p" : "null", t->name, target);
        return;
    }
    case SN_HOT_FN: sn_hot_get_add(o, "a function"); return;
    case SN_HOT_UNION: sn_hot_get_add(o, "a union of %lld bytes", t->size); return;
    default:
        if (strcmp(t->name, "str") == 0)
        {
            const char *text;
            long long len;
            memcpy(&text, p, 8);
            memcpy(&len, p + 8, 8);
            if (len < 0 || !sn_hot_get_readable(text, len))
            {
                sn_hot_get_add(o, "\"?\"");
                return;
            }
            // Written on one line, as the session reads its answers a line each.
            long long shown = len < 200 ? len : 200;
            sn_hot_get_add(o, "\"");
            for (long long i = 0; i < shown; i++)
            {
                unsigned char c = (unsigned char)text[i];
                if (c == '\n') sn_hot_get_add(o, "\\n");
                else if (c == '\t') sn_hot_get_add(o, "\\t");
                else if (c == '"' || c == '\\') sn_hot_get_add(o, "\\%c", c);
                else if (c < 32) sn_hot_get_add(o, "?");
                else sn_hot_get_add(o, "%c", c);
            }
            sn_hot_get_add(o, "%s\"", len > shown ? "..." : "");
            return;
        }
        sn_hot_get_add(o, "%s, %lld bytes", t->name, t->size);
        return;
    }
}

// Follows the rest of a path, ".field", "[index]" or ".len", from the value of type `*t` at `*p`.
// Returns 0 with the reason written to `o`, or 1 with `*p` and `*t` at the value it names; a path
// ending in .len of a list or slice writes the length itself and returns 2.
static int sn_hot_get_follow(sn_hot_get_out *o, const char *path, const unsigned char **p, const sn_hot_type **t)
{
    while (*path)
    {
        // A pointer is gone through to what it points at.
        while ((*t)->kind == SN_HOT_PTR)
        {
            void *target;
            memcpy(&target, *p, 8);
            if (!(*t)->elem || !sn_hot_get_readable(target, (*t)->elem->size))
            {
                sn_hot_get_add(o, "error cannot read through the pointer before %s", path);
                return 0;
            }
            *p = (const unsigned char *)target;
            *t = (*t)->elem;
        }
        if (*path == '.')
        {
            path++;
            size_t n = strcspn(path, ".[");
            if (n == 3 && strncmp(path, "len", 3) == 0 && ((*t)->kind == SN_HOT_LIST || (*t)->kind == SN_HOT_SLICE ||
                (*t)->kind == SN_HOT_ARRAY))
            {
                long long len = (*t)->length;
                if ((*t)->kind != SN_HOT_ARRAY) memcpy(&len, *p + 8, 8);
                sn_hot_get_add(o, "%lld", len);
                return 2;
            }
            if ((*t)->kind != SN_HOT_STRUCT)
            {
                sn_hot_get_add(o, "error a %s has no field %.*s", (*t)->name, (int)n, path);
                return 0;
            }
            int found = -1;
            for (int i = 0; i < (*t)->count && found < 0; i++)
                if (strlen((*t)->fields[i].name) == n && strncmp((*t)->fields[i].name, path, n) == 0) found = i;
            if (found < 0)
            {
                char name[256];
                sn_hot_get_plain_name((*t)->name, name, sizeof name);
                // A method that takes no arguments reads like a field elsewhere in Snail.
                sn_hot_get_add(o, "error %s has no field %.*s; hot get reads fields, not methods, and %s's fields are",
                    name, (int)n, path, name);
                for (int i = 0; i < (*t)->count; i++) sn_hot_get_add(o, "%s %s", i ? "," : "", (*t)->fields[i].name);
                return 0;
            }
            *p += (*t)->fields[found].offset;
            *t = (*t)->fields[found].type;
            path += n;
        }
        else if (*path == '[')
        {
            char *end;
            long long index = strtoll(path + 1, &end, 10);
            if (*end != ']')
            {
                sn_hot_get_add(o, "error an index is a number in brackets: %s", path);
                return 0;
            }
            path = end + 1;
            const unsigned char *items = *p;
            long long len = (*t)->length;
            if ((*t)->kind == SN_HOT_LIST || (*t)->kind == SN_HOT_SLICE)
            {
                memcpy(&items, *p, 8);
                memcpy(&len, *p + 8, 8);
            }
            else if ((*t)->kind != SN_HOT_ARRAY)
            {
                sn_hot_get_add(o, "error a %s cannot be indexed", (*t)->name);
                return 0;
            }
            if (index < 0 || index >= len || !(*t)->elem)
            {
                sn_hot_get_add(o, "error index %lld is out of range for a length of %lld", index, len);
                return 0;
            }
            *p = items + index * (*t)->elem->size;
            *t = (*t)->elem;
            if (!sn_hot_get_readable(*p, (*t)->size))
            {
                sn_hot_get_add(o, "error cannot read item %lld", index);
                return 0;
            }
        }
        else
        {
            sn_hot_get_add(o, "error cannot read the path at %s", path);
            return 0;
        }
    }
    return 1;
}

// Writes into `o` each path of `paths`, which spaces separate, as "path = value", a tab between
// them, or "path: error ..." for one that names nothing.
static void sn_hot_get_paths(sn_hot_get_out *o, const char *paths)
{
    const char *at = paths;
    int first = 1;
    while (*at)
    {
        while (*at == ' ') at++;
        if (!*at) break;
        size_t n = strcspn(at, " ");
        char path[256];
        snprintf(path, sizeof path, "%.*s", (int)(n < 255 ? n : 255), at);
        at += n;
        if (!first) sn_hot_get_add(o, "\t");
        first = 0;
        size_t name_len = strcspn(path, ".[");
        const sn_hot_root *r = sn_hot_get_root(path, name_len);
        if (!r)
        {
            sn_hot_get_add(o, "%s: error no global or local of main is named %.*s", path, (int)name_len, path);
            continue;
        }
        const unsigned char *p = (const unsigned char *)r->at;
        const sn_hot_type *t = r->type;
        sn_hot_get_add(o, "%s = ", path);
        size_t before = o->len;
        int found = sn_hot_get_follow(o, path + name_len, &p, &t);
        if (found == 1) sn_hot_get_value(o, p, t, 0);
        else if (found == 0)
        {
            // The reason replaces the "path = " it followed.
            char reason[512];
            snprintf(reason, sizeof reason, "%.*s", (int)(o->len - before), o->text + before);
            o->len = before - 3;
            o->text[o->len] = 0;
            sn_hot_get_add(o, ": %s", reason);
        }
    }
}
