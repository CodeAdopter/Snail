// Checkpoints of a running program (docs/hot.md), part of the hot runtime between
// runtime/snail_hot_move.c and runtime/snail_hot.c.
//
// snailc hot save copies the whole state of the program at a moment between two frames, when no
// Snail code runs: every root, each global and local of main with whether the local has a value
// yet, and every block sn_alloc gave out. From then on the checkpoint holds those blocks: one the
// program frees is free for the program, but its memory stays, so the addresses the copy holds
// stay the program's own. snailc hot restore copies it all back in place, so that every pointer,
// whether a type says it is one or not, points where it did, and the newest code goes on from
// there: the same moment, new code. A root that a change has given a new layout since then takes
// its value as a patch moves one (runtime/snail_hot_move.c). What @keep marks stays as it is, as
// in a reset, so a game keeps its window and its GPU device; and what the program allocated after
// the save is left as it is, never freed.

#ifdef _WIN32

extern int sn_hot_main_now;
static void sn_hot_reset(void);
static sn_hot_function *sn_hot_functions_newest(int *count);

// ---- Held blocks -------------------------------------------------------------------------------

// How many checkpoints hold each block, by address, under the blocks' lock. A slot whose count
// fell to 0 stays as it is, and is dropped when the table grows.
typedef struct { uintptr_t at; int count; } sn_hot_held_block;

static sn_hot_held_block *sn_hot_held;
static size_t sn_hot_held_cap;
static size_t sn_hot_held_used;

static sn_hot_held_block *sn_hot_held_find(uintptr_t at)
{
    if (!sn_hot_held_cap) return 0;
    size_t k = (size_t)(((uint64_t)at >> 6) * 11400714819323198485ull >> 20) & (sn_hot_held_cap - 1);
    while (sn_hot_held[k].at)
    {
        if (sn_hot_held[k].at == at) return &sn_hot_held[k];
        k = (k + 1) & (sn_hot_held_cap - 1);
    }
    return 0;
}

static void sn_hot_held_add(uintptr_t at, int by)
{
    sn_hot_held_block *found = sn_hot_held_find(at);
    if (found)
    {
        found->count += by;
        return;
    }
    if ((sn_hot_held_used + 1) * 2 > sn_hot_held_cap)
    {
        sn_hot_held_block *old = sn_hot_held;
        size_t old_cap = sn_hot_held_cap;
        size_t live = 0;
        for (size_t i = 0; i < old_cap; i++)
            if (old[i].count > 0) live++;
        sn_hot_held_cap = 1 << 12;
        while (sn_hot_held_cap < (live + 1) * 4) sn_hot_held_cap *= 2;
        sn_hot_held = (sn_hot_held_block *)calloc(sn_hot_held_cap, sizeof(sn_hot_held_block));
        sn_hot_held_used = 0;
        for (size_t i = 0; i < old_cap; i++)
        {
            if (old[i].count <= 0) continue;
            size_t k = (size_t)(((uint64_t)old[i].at >> 6) * 11400714819323198485ull >> 20) & (sn_hot_held_cap - 1);
            while (sn_hot_held[k].at) k = (k + 1) & (sn_hot_held_cap - 1);
            sn_hot_held[k] = old[i];
            sn_hot_held_used++;
        }
        free(old);
    }
    size_t k = (size_t)(((uint64_t)at >> 6) * 11400714819323198485ull >> 20) & (sn_hot_held_cap - 1);
    while (sn_hot_held[k].at) k = (k + 1) & (sn_hot_held_cap - 1);
    sn_hot_held[k] = (sn_hot_held_block){ at, by };
    sn_hot_held_used++;
}

// Whether a checkpoint holds the block at, which a free then keeps. Called under the blocks' lock.
static int sn_hot_is_held(uintptr_t at)
{
    sn_hot_held_block *b = sn_hot_held_find(at);
    return b && b->count > 0;
}

// Whether the program has the block at now: given out and not freed.
static int sn_hot_block_live(uintptr_t at)
{
    if (!sn_hot_block_cap) return 0;
    size_t k = sn_hot_block_slot(at);
    while (sn_hot_blocks[k].at)
    {
        if (sn_hot_blocks[k].at == at) return 1;
        k = (k + 1) & (sn_hot_block_cap - 1);
    }
    return 0;
}

// ---- Checkpoints -------------------------------------------------------------------------------

typedef struct { uintptr_t at; unsigned long long bytes; unsigned char *copy; } sn_hot_saved_block;

// A root's value, by its place in the roots known, which only grow; set is what main's flag of
// whether a local has a value held.
typedef struct { int index; unsigned char *copy; int set; } sn_hot_saved_root;

typedef struct
{
    char name[64];
    sn_hot_saved_root *roots;
    int root_count;
    sn_hot_saved_block *blocks;
    size_t block_count;
    unsigned long long bytes;
    int main_now;               // the loop of main the program was at
} sn_hot_checkpoint;

#define SN_HOT_CHECKPOINTS 16

static sn_hot_checkpoint sn_hot_checkpoints[SN_HOT_CHECKPOINTS];
static int sn_hot_checkpoint_count;

static sn_hot_checkpoint *sn_hot_checkpoint_named(const char *name)
{
    for (int i = 0; i < sn_hot_checkpoint_count; i++)
        if (strcmp(sn_hot_checkpoints[i].name, name) == 0) return &sn_hot_checkpoints[i];
    return 0;
}

// Lets go of a checkpoint: its copies, and its hold on its blocks, freeing each one the program
// freed meanwhile and no other checkpoint holds.
static void sn_hot_release(sn_hot_checkpoint *c)
{
    for (int i = 0; i < c->root_count; i++)
        free(c->roots[i].copy);
    sn_hot_lock_blocks();
    for (size_t i = 0; i < c->block_count; i++)
    {
        sn_hot_saved_block *b = &c->blocks[i];
        sn_hot_held_add(b->at, -1);
        if (!sn_hot_is_held(b->at) && !sn_hot_block_live(b->at)) _aligned_free((void *)b->at);
        free(b->copy);
    }
    sn_hot_unlock_blocks();
    free(c->roots);
    free(c->blocks);
    memset(c, 0, sizeof *c);
}

static double sn_hot_ms_since(LARGE_INTEGER t0)
{
    LARGE_INTEGER t1, hz;
    QueryPerformanceCounter(&t1);
    QueryPerformanceFrequency(&hz);
    return (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)hz.QuadPart;
}

// Saves the program's state as the checkpoint name, replacing one of that name. Writes the answer
// for the session into text: "ok" and what was saved, or "error" and why.
static int sn_hot_save(const char *name, char *text, size_t size)
{
    LARGE_INTEGER t0;
    QueryPerformanceCounter(&t0);
    sn_hot_checkpoint c;
    memset(&c, 0, sizeof c);
    snprintf(c.name, sizeof c.name, "%s", name);
    c.main_now = sn_hot_main_now;
    c.roots = (sn_hot_saved_root *)malloc((size_t)(sn_hot_root_count + 1) * sizeof(sn_hot_saved_root));
    for (int i = 0; i < sn_hot_root_count; i++)
    {
        sn_hot_root_entry *e = &sn_hot_roots_known[i];
        const sn_hot_root *r = e->root;
        if (e->retired || r->kind == 4) continue;
        unsigned char *copy = (unsigned char *)sn_hot_copy_of(r->at, r->type->size);
        if (!copy) continue;
        c.roots[c.root_count++] = (sn_hot_saved_root){ i, copy, r->set ? *r->set : 1 };
        c.bytes += (unsigned long long)r->type->size;
    }
    sn_hot_lock_blocks();
    size_t live = 0;
    for (size_t i = 0; i < sn_hot_block_cap; i++)
        if (sn_hot_blocks[i].at > 1) live++;
    c.blocks = (sn_hot_saved_block *)malloc((live + 1) * sizeof(sn_hot_saved_block));
    int short_of_memory = 0;
    for (size_t i = 0; i < sn_hot_block_cap; i++)
    {
        sn_hot_block b = sn_hot_blocks[i];
        if (b.at <= 1) continue;
        unsigned char *copy = (unsigned char *)malloc((size_t)b.bytes + 1);
        if (!copy) { short_of_memory = 1; break; }
        memcpy(copy, (const void *)b.at, (size_t)b.bytes);
        sn_hot_held_add(b.at, 1);
        c.blocks[c.block_count++] = (sn_hot_saved_block){ b.at, b.bytes, copy };
        c.bytes += b.bytes;
    }
    sn_hot_unlock_blocks();
    if (short_of_memory)
    {
        sn_hot_release(&c);
        snprintf(text, size, "error out of memory saving the program's state");
        return 0;
    }
    sn_hot_checkpoint *slot = sn_hot_checkpoint_named(name);
    if (slot) sn_hot_release(slot);
    else if (sn_hot_checkpoint_count < SN_HOT_CHECKPOINTS) slot = &sn_hot_checkpoints[sn_hot_checkpoint_count++];
    else
    {
        sn_hot_release(&c);
        snprintf(text, size, "error %d checkpoints are kept already; save over one of them", SN_HOT_CHECKPOINTS);
        return 0;
    }
    *slot = c;
    snprintf(text, size, "ok %s: %d values and %zu blocks, %.1f MB, in %.1f ms", name, c.root_count, c.block_count,
        (double)c.bytes / 1048576.0, sn_hot_ms_since(t0));
    return 1;
}

// The root that holds now what a retired one held: the newest of the same kind and the same name
// before its version.
static sn_hot_root_entry *sn_hot_successor(const sn_hot_root *o)
{
    size_t n = sn_hot_stable_length(o);
    for (int i = sn_hot_root_count - 1; i >= 0; i--)
    {
        sn_hot_root_entry *e = &sn_hot_roots_known[i];
        if (e->retired || e->root->kind != o->kind || e->root == o) continue;
        if (sn_hot_stable_length(e->root) == n && strncmp(e->root->name, o->name, n) == 0) return e;
    }
    return 0;
}

// Moves the values of the checkpoint's roots that a change has given a new layout since, back in
// place in their old storage, to the roots that hold them now. Returns 0 with the reason in
// m->error when that cannot be done for certain.
static int sn_hot_move_restored(sn_hot_mover *m, sn_hot_checkpoint *c)
{
    memset(m, 0, sizeof *m);
    int fresh_count = 0;
    sn_hot_function *fresh = sn_hot_functions_newest(&fresh_count);
    m->fresh = fresh;
    m->fresh_count = fresh_count;
    sn_hot_lock_blocks();
    m->blocks = (sn_hot_block *)malloc((sn_hot_block_cap + 1) * sizeof(sn_hot_block));
    for (size_t i = 0; i < sn_hot_block_cap; i++)
        if (sn_hot_blocks[i].at > 1) m->blocks[m->block_count++] = sn_hot_blocks[i];
    sn_hot_unlock_blocks();
    qsort(m->blocks, m->block_count, sizeof(sn_hot_block), sn_hot_block_order);
    for (int i = 0; i < c->root_count && !m->failed; i++)
    {
        sn_hot_root_entry *e = &sn_hot_roots_known[c->roots[i].index];
        if (!e->retired) continue;
        sn_hot_root_entry *to = sn_hot_successor(e->root);
        if (!to) continue;
        to->replacing = 1;
        const sn_hot_root *o = e->root;
        const sn_hot_root *r = to->root;
        if (r->set) *r->set = c->roots[i].set;
        char shown[128];
        snprintf(shown, sizeof shown, "%.*s", (int)sn_hot_stable_length(r), r->name);
        sn_hot_add_moved(m, (uintptr_t)o->at, 1, (unsigned char *)r->at, o->type, r->type);
        sn_hot_convert(m, (const unsigned char *)o->at, o->type, (unsigned char *)r->at, r->type, shown);
    }
    sn_hot_resolve(m);
    for (int i = 0; i < sn_hot_root_count && !m->failed; i++)
        if (!sn_hot_roots_known[i].retired)
            sn_hot_walk(m, (unsigned char *)sn_hot_roots_known[i].root->at, sn_hot_roots_known[i].root->type, 0);
    if (!m->failed)
        for (int i = 0; i < m->write_count; i++)
            *m->writes[i].slot = m->writes[i].value;
    sn_hot_cancel_move();
    free(fresh);
    return !m->failed;
}

// ---- What @keep reaches ------------------------------------------------------------------------

typedef struct { uintptr_t *at; size_t count, cap; } sn_hot_marks;

static int sn_hot_address_order(const void *a, const void *b)
{
    uintptr_t x = *(const uintptr_t *)a, y = *(const uintptr_t *)b;
    return x < y ? -1 : x > y;
}

// Marks the blocks the value at p of type t reaches through the pointers, lists and slices its
// type says it has.
static void sn_hot_mark_reach(sn_hot_mover *m, sn_hot_marks *marks, unsigned char *p, const sn_hot_type *t, int depth)
{
    if (depth > 10000 || !sn_hot_has_pointers(t, 0)) return;
    switch (t->kind)
    {
    case SN_HOT_STRUCT:
        for (int i = 0; i < t->count; i++)
            sn_hot_mark_reach(m, marks, p + t->fields[i].offset, t->fields[i].type, depth);
        return;
    case SN_HOT_ARRAY:
        for (long long i = 0; i < t->length; i++)
            sn_hot_mark_reach(m, marks, p + i * t->elem->size, t->elem, depth);
        return;
    case SN_HOT_LIST:
    case SN_HOT_SLICE:
    case SN_HOT_PTR:
    {
        void *target;
        memcpy(&target, p, 8);
        if (!target || !t->elem) return;
        const sn_hot_block *b = sn_hot_find_block(m, (uintptr_t)target);
        if (!b || sn_hot_seen(m, (uintptr_t)target, t)) return;
        if (marks->count == marks->cap)
        {
            marks->cap = marks->cap ? marks->cap * 2 : 256;
            marks->at = (uintptr_t *)realloc(marks->at, marks->cap * sizeof(uintptr_t));
        }
        marks->at[marks->count++] = b->at;
        long long count = 1;
        if (t->kind != SN_HOT_PTR) memcpy(&count, p + 8, 8);
        uintptr_t end = b->at + (uintptr_t)b->bytes;
        if ((uintptr_t)target + (uintptr_t)(count * t->elem->size) > end)
            count = (long long)((end - (uintptr_t)target) / (uintptr_t)t->elem->size);
        for (long long i = 0; i < count; i++)
            sn_hot_mark_reach(m, marks, (unsigned char *)target + i * t->elem->size, t->elem, depth + 1);
        return;
    }
    default:
        return;
    }
}

// Marks what the @keep parts of the value at p reach, the structs marked @keep in it.
static void sn_hot_mark_kept(sn_hot_mover *m, sn_hot_marks *marks, unsigned char *p, const sn_hot_type *t, int depth)
{
    if (depth > 32) return;
    if (t->keep)
    {
        sn_hot_mark_reach(m, marks, p, t, 0);
        return;
    }
    if (t->kind == SN_HOT_STRUCT)
        for (int i = 0; i < t->count; i++)
            sn_hot_mark_kept(m, marks, p + t->fields[i].offset, t->fields[i].type, depth + 1);
    else if (t->kind == SN_HOT_ARRAY && t->elem && (t->elem->kind == SN_HOT_STRUCT || t->elem->kind == SN_HOT_ARRAY))
        for (long long i = 0; i < t->length; i++)
            sn_hot_mark_kept(m, marks, p + i * t->elem->size, t->elem, depth + 1);
}

// The blocks that what @keep marks reaches now, sorted: a global marked @keep and the @keep
// structs in the others. A restore leaves them as they are, as it leaves what reaches them.
static sn_hot_marks sn_hot_kept_blocks(void)
{
    sn_hot_mover m;
    memset(&m, 0, sizeof m);
    sn_hot_lock_blocks();
    m.blocks = (sn_hot_block *)malloc((sn_hot_block_cap + 1) * sizeof(sn_hot_block));
    for (size_t i = 0; i < sn_hot_block_cap; i++)
        if (sn_hot_blocks[i].at > 1) m.blocks[m.block_count++] = sn_hot_blocks[i];
    sn_hot_unlock_blocks();
    qsort(m.blocks, m.block_count, sizeof(sn_hot_block), sn_hot_block_order);
    sn_hot_marks marks = { 0, 0, 0 };
    for (int i = 0; i < sn_hot_root_count; i++)
    {
        sn_hot_root_entry *e = &sn_hot_roots_known[i];
        if (e->retired) continue;
        if (e->root->kind == 4) sn_hot_mark_reach(&m, &marks, (unsigned char *)e->root->at, e->root->type, 0);
        else sn_hot_mark_kept(&m, &marks, (unsigned char *)e->root->at, e->root->type, 0);
    }
    sn_hot_free_mover(&m);
    qsort(marks.at, marks.count, sizeof(uintptr_t), sn_hot_address_order);
    return marks;
}

static int sn_hot_marked(const sn_hot_marks *marks, uintptr_t at)
{
    return marks->count && bsearch(&at, marks->at, marks->count, sizeof(uintptr_t), sn_hot_address_order) != 0;
}

// Puts the checkpoint name back: its blocks and roots in place, except what @keep marks and the
// blocks that reaches. Writes the answer for the session into text. A move to a new layout that
// cannot be made for certain leaves a mixed state, so the program starts over then, as in a reset.
static int sn_hot_restore(const char *name, char *text, size_t size)
{
    LARGE_INTEGER t0;
    QueryPerformanceCounter(&t0);
    sn_hot_checkpoint *c = sn_hot_checkpoint_named(name);
    if (!c)
    {
        snprintf(text, size, "error no checkpoint is named %s; save one with snailc hot save %s", name, name);
        return 0;
    }
    sn_hot_marks kept = sn_hot_kept_blocks();
    sn_hot_lock_blocks();
    for (size_t i = 0; i < c->block_count; i++)
    {
        sn_hot_saved_block *b = &c->blocks[i];
        if (sn_hot_marked(&kept, b->at)) continue;
        memcpy((void *)b->at, b->copy, (size_t)b->bytes);
        sn_hot_block_put(b->at, b->bytes);
    }
    sn_hot_unlock_blocks();
    free(kept.at);
    int moved = 0;
    for (int i = 0; i < c->root_count; i++)
    {
        sn_hot_root_entry *e = &sn_hot_roots_known[c->roots[i].index];
        const sn_hot_root *r = e->root;
        if (e->retired)
        {
            // Its storage is still there, and the root that took its place takes the value below.
            memcpy(r->at, c->roots[i].copy, (size_t)r->type->size);
            moved++;
            continue;
        }
        void *now = sn_hot_copy_of(r->at, r->type->size);
        memcpy(r->at, c->roots[i].copy, (size_t)r->type->size);
        if (r->set) *r->set = c->roots[i].set;
        if (now) sn_hot_keep_back((unsigned char *)r->at, (const unsigned char *)now, r->type, 0);
        free(now);
    }
    sn_hot_main_now = c->main_now;
    if (moved)
    {
        sn_hot_mover m;
        int ok = sn_hot_move_restored(&m, c);
        if (!ok)
        {
            snprintf(text, size, "error %s cannot come back for certain: %s; the program started over", name, m.error);
            sn_hot_free_mover(&m);
            sn_hot_reset();
            return 1;
        }
        double ms = sn_hot_ms_since(t0);
        snprintf(text, size, "ok %s, in %.1f ms%s%s", name, ms, m.report[0] ? "; " : "", m.report);
        sn_hot_free_mover(&m);
        return 1;
    }
    snprintf(text, size, "ok %s, in %.1f ms", name, sn_hot_ms_since(t0));
    return 1;
}

#endif
