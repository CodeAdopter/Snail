// Interpolated strings used as values: "score {n}" passed to a function, bound with `let` or
// handed to C as a `cstr`. snailc appends this file after snail.h, whose `str` and `sn_panic` it
// uses, only when the program makes such a string.
//
// The text is formatted into per-thread scratch memory and lasts until the end of the block that
// made it. A block that makes such text records the scratch position when it starts
// (`sn_temp_get`) and restores it at every exit (`sn_temp_set`), so a loop's body reuses the same
// bytes on every pass. A `return` whose value makes the text records and restores the position
// around the value instead, so the paths of its block that make no text do neither. Text is never
// moved once written, so each string made in a block stays valid until that block ends, however
// many are made after it. Each one ends with a zero byte, past its length, so its bytes are also
// a C string.
//
// The first `SN_TEMP_FIRST` bytes are a thread-local array, which needs no allocation and goes
// away with its thread. Text beyond it goes into blocks from `malloc`, each chained to the one
// before. Restoring a position frees the blocks made after it, so no memory outlives the outermost
// block that made text, and a thread that ends holds none.

#define SN_TEMP_FIRST 4096

typedef struct sn_temp_block { struct sn_temp_block *prev; i64 cap; } sn_temp_block;

// A scratch position: the block in use (null for the thread's array) and the bytes used in it.
typedef struct { sn_temp_block *block; i64 used; } sn_temp_mark;

#ifdef SN_HOT
// A hot build's patches cannot hold thread-local storage of their own, so every file reaches the
// one copy in its runtime (runtime/snail_hot.c), whose sizes match these.
void *sn_temp_first_ptr(void);
void *sn_temp_at_ptr(void);
#define sn_temp_first ((u8 *)sn_temp_first_ptr())
#define sn_temp_at (*(sn_temp_mark *)sn_temp_at_ptr())
#else
// A program built as several C files has these declared extern in each, and defined once
// (compiler/src/emit/split.snail, split_temp_runtime): text that a function returns is released by
// the block that called it, which may be in another file.
static _Thread_local u8 sn_temp_first[SN_TEMP_FIRST];
static _Thread_local sn_temp_mark sn_temp_at;
#endif

// Returns the current scratch position, for `sn_temp_set` to restore.
static inline sn_temp_mark sn_temp_get(void) { return sn_temp_at; }

// Restores the scratch position `m` and frees the blocks made since. Blocks are restored in the
// reverse order they were entered, so every block made since `m` is newer than `m`'s and is freed.
static inline void sn_temp_set(sn_temp_mark m)
{
    while (sn_temp_at.block != m.block && sn_temp_at.block)
    {
        sn_temp_block *b = sn_temp_at.block;
        sn_temp_at.block = b->prev;
        free(b);
    }
    sn_temp_at.used = m.used;
}

// Formats into the scratch memory and returns the text. A string that does not fit in the room
// left starts a new block, twice the size of the current one or large enough for the string.
// Panics if the text cannot be formatted or there is no memory for it.
static __attribute__((unused, format(printf, 1, 2))) str sn_temp_format(const char *format, ...)
{
    u8 *base = sn_temp_at.block ? (u8 *)(sn_temp_at.block + 1) : sn_temp_first;
    i64 cap = sn_temp_at.block ? sn_temp_at.block->cap : SN_TEMP_FIRST;
    i64 room = cap - sn_temp_at.used;
    va_list args;
    va_start(args, format);
    int n = sn_vformat((char *)base + sn_temp_at.used, (size_t)room, format, args);
    va_end(args);
    if (n < 0) sn_panic(sn_str("an interpolated string could not be formatted"));
    if ((i64)n >= room)
    {
        i64 size = cap * 2;
        if (size < (i64)n + 1) size = (i64)n + 1;
        sn_temp_block *b = (sn_temp_block *)malloc(sizeof(sn_temp_block) + (size_t)size);
        if (!b) sn_panic(sn_str("out of memory for an interpolated string"));
        b->prev = sn_temp_at.block;
        b->cap = size;
        sn_temp_at.block = b;
        sn_temp_at.used = 0;
        base = (u8 *)(b + 1);
        va_start(args, format);
        sn_vformat((char *)base, (size_t)n + 1, format, args);
        va_end(args);
    }
    str s = { base + sn_temp_at.used, n };
    sn_temp_at.used += (i64)n + 1;
    return s;
}
