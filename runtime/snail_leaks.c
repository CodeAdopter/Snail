// The leak check of `snailc test` (--check leaks). A build with SN_LEAKS has the runtime tell this
// file of every block it hands out and takes back (runtime/snail.h: `alloc`, the storage of a
// list, `alloc_large`), with the calls that asked for it. When a test ends, `sn_leak_check` looks
// for blocks the test allocated that the program can no longer reach, and reports them by the
// calls that allocated them. snailc places those calls at Snail lines
// (compiler/src/driver/leak_reports.snail).
//
// A block is reached if a global holds a pointer into it, or a block that is reached does. The
// check reads memory a word at a time and takes any word that points into a block for a pointer,
// so it never calls memory lost that the program could still free. It does not read stacks: the
// test has returned, and what a thread that is still running holds counts as lost.
//
// Memory from `alloc_large` is not checked, since arenas are made of it and live until the
// program ends (lib/base/mem.snail). What such memory points to counts as reached. Blocks that
// were allocated before the test began are treated the same way.
//
// This is a C file of its own, added to the link (compiler/src/driver/builder.snail,
// `check_sources`). Its state must exist once in a program built as several C files, each of
// which has its own copy of the runtime.

#ifndef _WIN32
#define _GNU_SOURCE
#endif
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
// Declared by hand, as in snail.h: windows.h would triple the time this file takes to compile.
__declspec(dllimport) unsigned short __stdcall RtlCaptureStackBackTrace(unsigned long skip, unsigned long count,
    void **trace, unsigned long *hash);
__declspec(dllimport) void *__stdcall GetModuleHandleA(const char *name);
__declspec(dllimport) void *__stdcall GetCurrentProcess(void);
__declspec(dllimport) int __stdcall K32QueryWorkingSetEx(void *process, void *pages, unsigned long size);
#else
#include <link.h>
#include <sys/mman.h>
#include <unistd.h>
#if defined(__GLIBC__)
#include <execinfo.h>
#define SN_LEAK_BACKTRACE 1
#endif
#endif

// How many calls are kept for a block, from the one that allocated it outward.
enum { SN_LEAK_FRAMES = 24 };
// How many places a report names, the ones that lost the most bytes first.
enum { SN_LEAK_PLACES = 10 };

// The calls that allocated a block, as return addresses. Blocks allocated by the same calls share
// one of these.
typedef struct
{
    void *frames[SN_LEAK_FRAMES];
    int count;
    uint32_t hash;
} sn_leak_stack;

// A block that is allocated now.
typedef struct
{
    uintptr_t at;       // where it starts; 0 marks a free slot of the table
    uint64_t bytes;
    uint32_t stack;     // its calls, as an index in sn_leak_stacks
    uint8_t large;      // from alloc_large
    uint8_t old;        // allocated before the test began
    uint8_t held;       // the check reached it
    uint8_t read;       // the check read it for pointers
} sn_leak_block;

// The blocks, in a hash table with open addressing keyed by `at`. Its size is a power of two.
static sn_leak_block *sn_leak_blocks;
static size_t sn_leak_slots, sn_leak_live;

// The stacks in the order they were first seen, and a hash table of their indices plus one.
static sn_leak_stack *sn_leak_stacks;
static uint32_t sn_leak_stack_count, sn_leak_stack_room;
static uint32_t *sn_leak_stack_slots;
static size_t sn_leak_stack_slot_count;

// Held while the tables change, since threads allocate too.
static volatile char sn_leak_lock;

static void sn_leak_take(void)
{
    while (__atomic_test_and_set(&sn_leak_lock, __ATOMIC_ACQUIRE))
    {
#if defined(__x86_64__) || defined(__i386__)
        __builtin_ia32_pause();
#endif
    }
}

static void sn_leak_give(void) { __atomic_clear(&sn_leak_lock, __ATOMIC_RELEASE); }

static void *sn_leak_memory(size_t count, size_t size)
{
    void *p = calloc(count ? count : 1, size);
    if (!p)
    {
        fprintf(stderr, "panic: out of memory for the leak check\n");
        exit(1);
    }
    return p;
}

static size_t sn_leak_hash(uintptr_t at) { return (size_t)(((uint64_t)at >> 4) * 0x9E3779B97F4A7C15ull >> 20); }

// Returns the slot that holds the block at `at`, or the free slot where it would go.
static sn_leak_block *sn_leak_slot(uintptr_t at)
{
    size_t mask = sn_leak_slots - 1;
    size_t i = sn_leak_hash(at) & mask;
    while (sn_leak_blocks[i].at && sn_leak_blocks[i].at != at)
        i = (i + 1) & mask;
    return &sn_leak_blocks[i];
}

static void sn_leak_grow(void)
{
    size_t old_slots = sn_leak_slots;
    sn_leak_block *old = sn_leak_blocks;
    sn_leak_slots = old_slots ? old_slots * 2 : 1024;
    sn_leak_blocks = (sn_leak_block *)sn_leak_memory(sn_leak_slots, sizeof *sn_leak_blocks);
    for (size_t i = 0; i < old_slots; i++)
        if (old[i].at) *sn_leak_slot(old[i].at) = old[i];
    free(old);
}

// Frees `slot`, and moves the blocks after it that it stood before back toward their own slots,
// so a search never stops early at the gap.
static void sn_leak_remove(sn_leak_block *slot)
{
    size_t mask = sn_leak_slots - 1;
    size_t gap = (size_t)(slot - sn_leak_blocks);
    for (;;)
    {
        sn_leak_blocks[gap].at = 0;
        size_t next = gap;
        for (;;)
        {
            next = (next + 1) & mask;
            if (!sn_leak_blocks[next].at) return;
            size_t home = sn_leak_hash(sn_leak_blocks[next].at) & mask;
            // It may move into the gap unless its own slot lies after the gap, up to where it is.
            int between = gap <= next ? (home > gap && home <= next) : (home > gap || home <= next);
            if (!between) break;
        }
        sn_leak_blocks[gap] = sn_leak_blocks[next];
        gap = next;
    }
}

// Returns the index of the stack made of `frames`, adding it if it is new.
static uint32_t sn_leak_stack_of(void **frames, int count)
{
    uint32_t hash = 2166136261u;
    for (int i = 0; i < count; i++)
    {
        uint64_t frame = (uint64_t)(uintptr_t)frames[i];
        hash = (hash ^ (uint32_t)frame ^ (uint32_t)(frame >> 32)) * 16777619u;
    }
    if ((size_t)(sn_leak_stack_count + 1) * 2 > sn_leak_stack_slot_count)
    {
        free(sn_leak_stack_slots);
        sn_leak_stack_slot_count = sn_leak_stack_slot_count ? sn_leak_stack_slot_count * 2 : 256;
        sn_leak_stack_slots = (uint32_t *)sn_leak_memory(sn_leak_stack_slot_count, sizeof *sn_leak_stack_slots);
        size_t slot_mask = sn_leak_stack_slot_count - 1;
        for (uint32_t s = 0; s < sn_leak_stack_count; s++)
        {
            size_t i = sn_leak_stacks[s].hash & slot_mask;
            while (sn_leak_stack_slots[i])
                i = (i + 1) & slot_mask;
            sn_leak_stack_slots[i] = s + 1;
        }
    }
    size_t mask = sn_leak_stack_slot_count - 1;
    size_t i = hash & mask;
    for (; sn_leak_stack_slots[i]; i = (i + 1) & mask)
    {
        sn_leak_stack *known = &sn_leak_stacks[sn_leak_stack_slots[i] - 1];
        if (known->hash == hash && known->count == count
            && memcmp(known->frames, frames, (size_t)count * sizeof frames[0]) == 0)
            return sn_leak_stack_slots[i] - 1;
    }
    if (sn_leak_stack_count == sn_leak_stack_room)
    {
        sn_leak_stack_room = sn_leak_stack_room ? sn_leak_stack_room * 2 : 128;
        sn_leak_stack *grown = (sn_leak_stack *)sn_leak_memory(sn_leak_stack_room, sizeof *grown);
        if (sn_leak_stack_count) memcpy(grown, sn_leak_stacks, sn_leak_stack_count * sizeof *grown);
        free(sn_leak_stacks);
        sn_leak_stacks = grown;
    }
    sn_leak_stack *added = &sn_leak_stacks[sn_leak_stack_count];
    memcpy(added->frames, frames, (size_t)count * sizeof frames[0]);
    added->count = count;
    added->hash = hash;
    sn_leak_stack_slots[i] = ++sn_leak_stack_count;
    return sn_leak_stack_count - 1;
}

// The runtime calls this with each block it hands out. `large` is nonzero for alloc_large.
void sn_leak_note(void *p, unsigned long long bytes, int large)
{
    // The calls are read before the lock is taken, since that is most of the work. The first one
    // kept is the runtime's call of this function.
    void *frames[SN_LEAK_FRAMES + 1];
    void **calls = frames;
    int count = 0;
#ifdef _WIN32
    count = RtlCaptureStackBackTrace(1, SN_LEAK_FRAMES, frames, 0);
#elif defined(SN_LEAK_BACKTRACE)
    count = backtrace(frames, SN_LEAK_FRAMES + 1) - 1;
    calls = frames + 1;
    if (count < 0) count = 0;
#endif
    sn_leak_take();
    if ((sn_leak_live + 1) * 2 > sn_leak_slots) sn_leak_grow();
    sn_leak_block *slot = sn_leak_slot((uintptr_t)p);
    if (!slot->at) sn_leak_live++;
    slot->at = (uintptr_t)p;
    slot->bytes = bytes;
    slot->stack = sn_leak_stack_of(calls, count);
    slot->large = large != 0;
    slot->old = 0;
    slot->held = 0;
    slot->read = 0;
    sn_leak_give();
}

// The runtime calls this with each block it takes back.
void sn_leak_forget(void *p)
{
    if (!p) return;
    sn_leak_take();
    if (sn_leak_slots)
    {
        sn_leak_block *slot = sn_leak_slot((uintptr_t)p);
        if (slot->at)
        {
            sn_leak_remove(slot);
            sn_leak_live--;
        }
    }
    sn_leak_give();
}

// A test's main calls this before its tests: the blocks allocated so far are the program's, not a
// test's.
void sn_leak_begin(void)
{
    sn_leak_take();
    for (size_t i = 0; i < sn_leak_slots; i++)
        if (sn_leak_blocks[i].at) sn_leak_blocks[i].old = 1;
    sn_leak_give();
}

// ---- The check ---------------------------------------------------------------------------------

// What one check works with. It is on the stack of `sn_leak_check` and not in a global, since the
// check reads the globals for pointers and this holds the addresses of blocks.
typedef struct
{
    sn_leak_block **sorted;     // the live blocks in address order
    size_t count;
    sn_leak_block **waiting;    // the blocks reached and not read yet
    size_t waiting_count;
    uintptr_t lowest, highest;  // every block is between these
    // The executable in memory, whose writable data holds the program's globals.
    uintptr_t image, image_end;
} sn_leak_run;

static int sn_leak_by_address(const void *a, const void *b)
{
    uintptr_t x = (*(sn_leak_block *const *)a)->at, y = (*(sn_leak_block *const *)b)->at;
    return x < y ? -1 : x > y;
}

// A pointer to a block's start counts, and one into it. A block of no bytes has its start.
static uintptr_t sn_leak_end(const sn_leak_block *block) { return block->at + (block->bytes ? block->bytes : 1); }

// Marks the block that `word` points into as reached, if there is one, to be read later.
static void sn_leak_reach(sn_leak_run *run, uintptr_t word)
{
    if (word < run->lowest || word >= run->highest) return;
    size_t low = 0, high = run->count;
    while (high - low > 1)
    {
        size_t middle = low + (high - low) / 2;
        if (run->sorted[middle]->at <= word) low = middle;
        else high = middle;
    }
    sn_leak_block *block = run->sorted[low];
    if (word < block->at || word >= sn_leak_end(block) || block->held) return;
    block->held = 1;
    run->waiting[run->waiting_count++] = block;
}

// Reads the words from `from` up to `to` for pointers. The address checks are off here: globals
// have poisoned gaps between them, and a block has one after its last byte.
__attribute__((no_sanitize("address")))
static void sn_leak_read(sn_leak_run *run, uintptr_t from, uintptr_t to)
{
    from = (from + 7) & ~(uintptr_t)7;
    for (uintptr_t at = from; at + 8 <= to; at += 8)
        sn_leak_reach(run, *(const uintptr_t *)at);
}

// Reads a block from alloc_large, which may be far larger than what the program has used of it,
// as an arena's is. Only the pages that are in memory are read, since reading any other would
// bring it in.
static void sn_leak_read_large(sn_leak_run *run, uintptr_t from, uintptr_t to)
{
    const uintptr_t page = 4096;
#ifdef _WIN32
    // PSAPI_WORKING_SET_EX_INFORMATION: bit 0 of the attributes says the page is in memory.
    struct { void *address; uintptr_t attributes; } pages[256];
    for (uintptr_t at = from & ~(page - 1); at < to;)
    {
        unsigned long n = 0;
        for (; n < 256 && at + n * page < to; n++)
        {
            pages[n].address = (void *)(at + n * page);
            pages[n].attributes = 0;
        }
        int known = K32QueryWorkingSetEx(GetCurrentProcess(), pages, n * (unsigned long)sizeof pages[0]);
        for (unsigned long i = 0; i < n; i++)
        {
            if (known && !(pages[i].attributes & 1)) continue;
            uintptr_t start = at + i * page, end = start + page;
            sn_leak_read(run, start < from ? from : start, end > to ? to : end);
        }
        at += n * page;
    }
#else
    uintptr_t start = from & ~(page - 1);
    size_t count = (size_t)((to - start + page - 1) / page);
    unsigned char *present = (unsigned char *)sn_leak_memory(count, 1);
    int known = mincore((void *)start, count * page, present) == 0;
    for (size_t i = 0; i < count; i++)
    {
        if (known && !(present[i] & 1)) continue;
        uintptr_t first = start + i * page, end = first + page;
        sn_leak_read(run, first < from ? from : first, end > to ? to : end);
    }
    free(present);
#endif
}

// Reads every block that was reached and not read, and those that this reaches.
static void sn_leak_follow(sn_leak_run *run)
{
    while (run->waiting_count)
    {
        sn_leak_block *block = run->waiting[--run->waiting_count];
        // Memory from alloc_large is read only if something still looks lost (`sn_leak_check`).
        if (block->large || block->read) continue;
        block->read = 1;
        sn_leak_read(run, block->at, block->at + block->bytes);
    }
}

// Returns how many blocks of the tests' own were not reached.
static size_t sn_leak_lost(const sn_leak_run *run)
{
    size_t lost = 0;
    for (size_t i = 0; i < run->count; i++)
        if (!run->sorted[i]->held && !run->sorted[i]->large && !run->sorted[i]->old) lost++;
    return lost;
}

// Reads the program's globals, and notes where the executable is in memory.
#ifdef _WIN32
static void sn_leak_read_globals(sn_leak_run *run)
{
    // The PE header: the count of sections is 6 bytes in, the size of the optional header 20, the
    // size of the image 56 bytes into the optional header, which starts at 24. Each section header
    // is 40 bytes: its size in memory at 8, its address at 12, its flags at 36, where 0x80000000
    // says writable.
    const unsigned char *base = (const unsigned char *)GetModuleHandleA(0);
    const unsigned char *pe = base + *(const int32_t *)(base + 0x3c);
    unsigned sections = *(const uint16_t *)(pe + 6);
    const unsigned char *section = pe + 24 + *(const uint16_t *)(pe + 20);
    run->image = (uintptr_t)base;
    run->image_end = run->image + *(const uint32_t *)(pe + 24 + 56);
    for (unsigned i = 0; i < sections; i++, section += 40)
    {
        uint32_t size = *(const uint32_t *)(section + 8), address = *(const uint32_t *)(section + 12);
        if (*(const uint32_t *)(section + 36) & 0x80000000u)
            sn_leak_read(run, run->image + address, run->image + address + size);
    }
}
#else
static int sn_leak_program(struct dl_phdr_info *info, size_t size, void *data)
{
    (void)size;
    sn_leak_run *run = (sn_leak_run *)data;
    // The first object is the program itself.
    run->image = (uintptr_t)info->dlpi_addr;
    for (int i = 0; i < info->dlpi_phnum; i++)
    {
        const ElfW(Phdr) *segment = &info->dlpi_phdr[i];
        if (segment->p_type != PT_LOAD) continue;
        uintptr_t from = run->image + segment->p_vaddr, to = from + segment->p_memsz;
        if (to > run->image_end) run->image_end = to;
        if (segment->p_flags & PF_W) sn_leak_read(run, from, to);
    }
    return 1;
}

static void sn_leak_read_globals(sn_leak_run *run) { dl_iterate_phdr(sn_leak_program, run); }
#endif

// Writes the lost blocks to standard error, grouped by the calls that allocated them, the group
// that lost the most bytes first.
static void sn_leak_report(const sn_leak_run *run)
{
    // The bytes and blocks lost by each stack.
    uint64_t *bytes = (uint64_t *)sn_leak_memory(sn_leak_stack_count, sizeof *bytes);
    uint64_t *blocks = (uint64_t *)sn_leak_memory(sn_leak_stack_count, sizeof *blocks);
    size_t places = 0;
    for (size_t i = 0; i < run->count; i++)
    {
        const sn_leak_block *block = run->sorted[i];
        if (block->held || block->large || block->old) continue;
        if (!blocks[block->stack]) places++;
        bytes[block->stack] += block->bytes;
        blocks[block->stack]++;
    }
    for (int named = 0; named < SN_LEAK_PLACES && places > 0; named++, places--)
    {
        uint32_t most = 0;
        for (uint32_t s = 0; s < sn_leak_stack_count; s++)
            if (blocks[s] && (!blocks[most] || bytes[s] > bytes[most])) most = s;
        fprintf(stderr, "leak: %llu bytes in %llu %s, allocated and never freed\n", (unsigned long long)bytes[most],
            (unsigned long long)blocks[most], blocks[most] == 1 ? "block" : "blocks");
        const sn_leak_stack *stack = &sn_leak_stacks[most];
        for (int f = 0; f < stack->count; f++)
        {
            uintptr_t frame = (uintptr_t)stack->frames[f];
            if (frame >= run->image && frame < run->image_end)
                fprintf(stderr, "    0x%llx\n", (unsigned long long)(frame - run->image));
        }
        blocks[most] = 0;
    }
    if (places > 0)
    {
        uint64_t more_bytes = 0, more_blocks = 0;
        for (uint32_t s = 0; s < sn_leak_stack_count; s++)
            if (blocks[s])
            {
                more_bytes += bytes[s];
                more_blocks += blocks[s];
            }
        fprintf(stderr, "leak: %llu bytes in %llu %s more, allocated in %llu other %s\n",
            (unsigned long long)more_bytes, (unsigned long long)more_blocks, more_blocks == 1 ? "block" : "blocks",
            (unsigned long long)places, places == 1 ? "place" : "places");
    }
    free(bytes);
    free(blocks);
}

// A test's main calls this when its tests have passed. Returns how many blocks the tests allocated
// that are still allocated and can no longer be reached, after writing them to standard error,
// grouped by the calls that allocated them:
//
//     leak: 800 bytes in 1 block, allocated and never freed
//         0x1a2b0
//         0x3c4d0
//
// Each call is an offset in the executable, as in a crash report.
int sn_leak_check(void)
{
    sn_leak_take();
    if (!sn_leak_live)
    {
        sn_leak_give();
        return 0;
    }
    sn_leak_run run = { 0 };
    run.sorted = (sn_leak_block **)sn_leak_memory(sn_leak_live, sizeof *run.sorted);
    run.waiting = (sn_leak_block **)sn_leak_memory(sn_leak_live, sizeof *run.waiting);
    for (size_t i = 0; i < sn_leak_slots; i++)
    {
        if (!sn_leak_blocks[i].at) continue;
        sn_leak_blocks[i].held = 0;
        sn_leak_blocks[i].read = 0;
        run.sorted[run.count++] = &sn_leak_blocks[i];
    }
    qsort(run.sorted, run.count, sizeof *run.sorted, sn_leak_by_address);
    run.lowest = run.sorted[0]->at;
    for (size_t i = 0; i < run.count; i++)
        if (sn_leak_end(run.sorted[i]) > run.highest) run.highest = sn_leak_end(run.sorted[i]);

    sn_leak_read_globals(&run);
    sn_leak_follow(&run);
    size_t lost = sn_leak_lost(&run);
    if (lost)
    {
        // What still looks lost may be held by memory that is never reported: an arena, or a block
        // from before the tests. Reading those costs the most, so it waits until something needs
        // it.
        for (size_t i = 0; i < run.count; i++)
        {
            sn_leak_block *block = run.sorted[i];
            if (block->read || (!block->large && !block->old && !block->held)) continue;
            block->read = 1;
            block->held = 1;
            if (block->large) sn_leak_read_large(&run, block->at, block->at + block->bytes);
            else sn_leak_read(&run, block->at, block->at + block->bytes);
            sn_leak_follow(&run);
        }
        lost = sn_leak_lost(&run);
    }
    if (lost) sn_leak_report(&run);
    free(run.sorted);
    free(run.waiting);
    sn_leak_give();
    return lost > 2147483647 ? 2147483647 : (int)lost;
}
