// The hot runtime: patches loaded into a hot build's program while it runs. snailc compiles this
// file in every hot build as sn_hot.c, a C file of its own, apart from the program's shared header.
//
// snailc run --hot starts the program with SNAIL_HOT naming its session folder. Each change the
// session compiles is an object file, listed in the folder's patches.txt. hot_point(), which a
// game's frame loop calls once a frame (lib/game's Window.frame, lib/engine's App.frame), reads the
// list when it changes and loads each patch it has not loaded yet:
//
//   - The object is placed in memory near the program's own image, so the 32-bit offsets its code
//     uses to reach the program's functions and globals fit, and its relocations are applied. A
//     name it needs comes from the program's map (written by the link beside the executable), from
//     the patches loaded before it, or from the DLLs the program has loaded.
//   - Each Snail function the object defines that the program or an earlier patch also has is then
//     sent to the new copy. Every function of a hot build starts with a 2-byte nop that 14 bytes
//     of nops precede (-fpatchable-function-entry=16,14): the 14 bytes become an absolute jump to
//     the new copy, then the nop becomes a short jump back to them. The program's other threads
//     are suspended meanwhile, so none of them sees half a patch. Old code is never freed, so a
//     thread still inside it, or a pointer kept to it, goes on working, and its next call goes to
//     the new copy.
//
//   - A global the object defines that the program or an earlier patch already has is that one:
//     the first definition of a global is the one every patch uses, with the value it holds.
//   - main runs for as long as the program does, so a patch that replaces it counts in
//     sn_hot_main_gen. main's loops see the count change and return, and the C main calls main
//     again, which is then the new copy and goes on at the same loop (emit/hot_main.snail).
//   - A patch that changes what data looks like, such as a struct's fields, waits for the moment
//     between two calls of main, when no Snail code runs (sn_hot_settle), so no frame runs half
//     with the old code and half with the new.
//   - A patch's sn_hot_init, if it has one, computes the starting values of the globals it adds.
//
// The outcome of each patch is appended to the folder's applied.txt, which the session reads.

#include <setjmp.h>

int sn_hot_main_gen;
int sn_hot_main_loop;

// The build's roots, in sn_data.c (compiler/src/emit/hot_types.snail).
extern const sn_hot_root sn_hot_base_roots[];
// The functions marked @on_reset in the build, which a reset calls first, ending in 0.
extern void (*const sn_hot_base_resetters[])(void);

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <malloc.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---- Interpolated text --------------------------------------------------------------------------

// The scratch memory of interpolated text (runtime/snail_temp.h). Every file of a hot build reaches
// this one copy, as a loaded patch cannot hold thread-local storage of its own. The sizes match
// SN_TEMP_FIRST and sn_temp_mark there.
static _Thread_local _Alignas(16) unsigned char sn_temp_first_tls[4096];
static _Thread_local struct { void *block; long long used; } sn_temp_at_tls;

void *sn_temp_first_ptr(void) { return sn_temp_first_tls; }
void *sn_temp_at_ptr(void) { return &sn_temp_at_tls; }

// ---- Names --------------------------------------------------------------------------------------

// Addresses by name: the program's map, then what each patch defines that was not there before.
// The first address given for a name is kept, so a function is always reached through the
// program's own copy, which jumps to the newest.
typedef struct { const char *name; uint32_t length; uint64_t hash; void *at; } sn_hot_name;

static sn_hot_name *sn_hot_names;
static size_t sn_hot_name_cap;
static size_t sn_hot_name_count;

static uint64_t sn_hot_hash(const char *s, size_t n)
{
    uint64_t h = 14695981039346656037ull;
    for (size_t i = 0; i < n; i++) h = (h ^ (unsigned char)s[i]) * 1099511628211ull;
    return h;
}

static sn_hot_name *sn_hot_slot(const char *s, size_t n, uint64_t h)
{
    size_t i = (size_t)h & (sn_hot_name_cap - 1);
    while (sn_hot_names[i].name)
    {
        sn_hot_name *e = &sn_hot_names[i];
        if (e->hash == h && e->length == n && memcmp(e->name, s, n) == 0) return e;
        i = (i + 1) & (sn_hot_name_cap - 1);
    }
    return &sn_hot_names[i];
}

static void *sn_hot_find(const char *s, size_t n)
{
    if (!sn_hot_names) return 0;
    sn_hot_name *e = sn_hot_slot(s, n, sn_hot_hash(s, n));
    return e->name ? e->at : 0;
}

// Adds name, which must last, unless it is there already.
static void sn_hot_put(const char *s, size_t n, void *at)
{
    if ((sn_hot_name_count + 1) * 2 > sn_hot_name_cap)
    {
        size_t old_cap = sn_hot_name_cap;
        sn_hot_name *old = sn_hot_names;
        sn_hot_name_cap = old_cap ? old_cap * 2 : 1 << 16;
        sn_hot_names = (sn_hot_name *)calloc(sn_hot_name_cap, sizeof(sn_hot_name));
        for (size_t i = 0; i < old_cap; i++)
            if (old[i].name) *sn_hot_slot(old[i].name, old[i].length, old[i].hash) = old[i];
        free(old);
    }
    uint64_t h = sn_hot_hash(s, n);
    sn_hot_name *e = sn_hot_slot(s, n, h);
    if (e->name) return;
    *e = (sn_hot_name){ s, (uint32_t)n, h, at };
    sn_hot_name_count++;
}

// Reads the link's map of the program, whose lines name a symbol and its address at the preferred
// load address: " 0001:00000020       snl_main                   0000000140001020     sn_f00.obj".
static int sn_hot_read_map(const char *path, char *error, size_t error_size)
{
    FILE *f = fopen(path, "rb");
    if (!f) { snprintf(error, error_size, "cannot read the program's map %s", path); return 0; }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *text = (char *)malloc((size_t)size + 1);
    size_t got = fread(text, 1, (size_t)size, f);
    fclose(f);
    text[got] = 0;
    const char *preferred_line = strstr(text, "Preferred load address is ");
    if (!preferred_line) { snprintf(error, error_size, "%s is not a map lld wrote", path); return 0; }
    uint64_t preferred = strtoull(preferred_line + 26, 0, 16);
    uint64_t actual = (uint64_t)(uintptr_t)GetModuleHandleA(0);
    char *p = text;
    while (*p)
    {
        char *line = p;
        while (*p && *p != '\n') p++;
        if (*p) *p++ = 0;
        // section:offset, then the name, then the address
        char *q = line;
        while (*q == ' ') q++;
        if (!(q[4] == ':' && q[0] >= '0' && q[0] <= '9')) continue;
        if (strncmp(q, "0000:", 5) == 0) continue;
        q += 13;
        while (*q == ' ') q++;
        char *name = q;
        while (*q && *q != ' ') q++;
        size_t n = (size_t)(q - name);
        while (*q == ' ') q++;
        if (n == 0 || !*q) continue;
        // string literals and labels are never another file's to name
        if (name[0] == '?' || name[0] == '$' || name[0] == '.') continue;
        uint64_t at = strtoull(q, 0, 16);
        name[n] = 0;
        sn_hot_put(name, n, (void *)(uintptr_t)(at - preferred + actual));
    }
    return 1;
}

// A name no Snail file defines, such as a C library or SDL function: the first loaded DLL that
// exports it.
static void *sn_hot_module_symbol(const char *name)
{
    HMODULE modules[512];
    DWORD bytes = 0;
    if (!K32EnumProcessModules(GetCurrentProcess(), modules, sizeof modules, &bytes)) return 0;
    for (DWORD i = 0; i < bytes / sizeof(HMODULE) && i < 512; i++)
    {
        FARPROC p = GetProcAddress(modules[i], name);
        if (p) return (void *)p;
    }
    return 0;
}

// ---- Copies of functions ------------------------------------------------------------------------

// Every copy of every function a patch replaced: the program's first, then each patch's.
typedef struct { const char *name; unsigned char *at; } sn_hot_copy;

static sn_hot_copy *sn_hot_copies;
static size_t sn_hot_copy_count;
static size_t sn_hot_copy_cap;

static void sn_hot_add_copy(const char *name, unsigned char *at)
{
    if (sn_hot_copy_count == sn_hot_copy_cap)
    {
        sn_hot_copy_cap = sn_hot_copy_cap ? sn_hot_copy_cap * 2 : 256;
        sn_hot_copies = (sn_hot_copy *)realloc(sn_hot_copies, sn_hot_copy_cap * sizeof(sn_hot_copy));
    }
    sn_hot_copies[sn_hot_copy_count++] = (sn_hot_copy){ name, at };
}

// Every copy of every function, newest first, for the function values a restore moves
// (runtime/snail_hot_save.c). The caller frees the list.
static sn_hot_function *sn_hot_functions_newest(int *count)
{
    sn_hot_function *list = (sn_hot_function *)malloc((sn_hot_copy_count + 1) * sizeof(sn_hot_function));
    *count = 0;
    for (size_t i = sn_hot_copy_count; i-- > 0;)
        list[(*count)++] = (sn_hot_function){ sn_hot_copies[i].name, sn_hot_copies[i].at };
    return list;
}

// The name the program or a patch gives the function at, or 0.
static const char *sn_hot_name_at(uintptr_t at)
{
    for (size_t i = 0; i < sn_hot_copy_count; i++)
        if ((uintptr_t)sn_hot_copies[i].at == at) return sn_hot_copies[i].name;
    for (size_t i = 0; i < sn_hot_name_cap; i++)
        if (sn_hot_names[i].name && (uintptr_t)sn_hot_names[i].at == at) return sn_hot_names[i].name;
    return 0;
}

// Whether the function at from starts as a hot build's functions do: 14 nops and a 2-byte nop, or
// those already sent elsewhere (2 when so).
static int sn_hot_patchable(const unsigned char *from)
{
    const unsigned char *pad = from - 14;
    if (from[0] == 0xEB && from[1] == 0xF0 && pad[0] == 0xFF && pad[1] == 0x25) return 2;
    if (from[0] != 0x66 || from[1] != 0x90) return 0;
    for (int i = 0; i < 14; i++)
        if (pad[i] != 0x90) return 0;
    return 1;
}

// Sends calls of the function at from, which must be patchable, to the one at to, through the 14
// bytes before from. Allocates nothing, as the other threads are suspended meanwhile.
static void sn_hot_jump(unsigned char *from, void *to)
{
    unsigned char *pad = from - 14;
    int sent = sn_hot_patchable(from) == 2;
    DWORD old;
    VirtualProtect(pad, 16, PAGE_EXECUTE_READWRITE, &old);
    if (sent)
        // already sent elsewhere: only the address changes, in one write within a cache line
        *(void *volatile *)(from - 8) = to;
    else
    {
        unsigned char jump[14] = { 0xFF, 0x25, 0, 0, 0, 0 };
        memcpy(jump + 6, &to, 8);
        memcpy(pad, jump, 14);
        *(volatile unsigned short *)from = 0xF0EB;   // jmp -16
    }
    VirtualProtect(pad, 16, old, &old);
}

// The program's other threads, suspended while functions are sent elsewhere.
typedef struct { HANDLE list[256]; int count; } sn_hot_threads;

typedef LONG (NTAPI *sn_hot_next_thread_fn)(HANDLE, HANDLE, ACCESS_MASK, ULONG, ULONG, PHANDLE);

static void sn_hot_suspend(sn_hot_threads *t)
{
    t->count = 0;
    DWORD me = GetCurrentThreadId();
    // ntdll's NtGetNextThread walks this process's threads alone, in microseconds. A snapshot
    // lists every thread of the machine, which takes tens of milliseconds, so it is only the
    // fallback.
    sn_hot_next_thread_fn next = (sn_hot_next_thread_fn)(void *)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtGetNextThread");
    if (next)
    {
        HANDLE h = 0, after;
        while (t->count < 256 && next(GetCurrentProcess(), h, THREAD_SUSPEND_RESUME | THREAD_QUERY_LIMITED_INFORMATION, 0, 0, &after) == 0)
        {
            if (h && (t->count == 0 || t->list[t->count - 1] != h)) CloseHandle(h);
            h = after;
            if (GetThreadId(h) == me) continue;
            if (SuspendThread(h) == (DWORD)-1) continue;
            t->list[t->count++] = h;
        }
        if (h && (t->count == 0 || t->list[t->count - 1] != h)) CloseHandle(h);
        return;
    }
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    THREADENTRY32 e;
    e.dwSize = sizeof e;
    DWORD process = GetCurrentProcessId();
    for (BOOL ok = Thread32First(snap, &e); ok && t->count < 256; ok = Thread32Next(snap, &e))
    {
        if (e.th32OwnerProcessID != process || e.th32ThreadID == me) continue;
        HANDLE h = OpenThread(THREAD_SUSPEND_RESUME, FALSE, e.th32ThreadID);
        if (!h) continue;
        if (SuspendThread(h) == (DWORD)-1) { CloseHandle(h); continue; }
        t->list[t->count++] = h;
    }
    CloseHandle(snap);
}

static void sn_hot_resume(sn_hot_threads *t)
{
    for (int i = 0; i < t->count; i++)
    {
        ResumeThread(t->list[i]);
        CloseHandle(t->list[i]);
    }
}

// ---- Loading an object file ---------------------------------------------------------------------

static uint16_t sn_hot_u16(const unsigned char *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static uint32_t sn_hot_u32(const unsigned char *p) { uint32_t v; memcpy(&v, p, 4); return v; }

// The C main's place to come back to after a crash, whether main is running, and the loop of
// main's top level it is in (runtime/snail.h). busy is set while the runtime loads a patch, when a
// crash is the runtime's own.
jmp_buf sn_hot_crash_point;
volatile int sn_hot_guarded;
int sn_hot_main_now;
static volatile int sn_hot_busy;

// Hot points reached so far, and until which count the watchdog looks for new code that never
// comes back to one: a patch's first few seconds, at a frame a hot point.
#define SN_HOT_WATCH_POINTS 600
static volatile long long sn_hot_points;
static volatile long long sn_hot_watch_until;

// The code a crash in goes back to main's frame loop from: the program's image and the patches.
typedef struct { uintptr_t at; uintptr_t end; } sn_hot_region;

static sn_hot_region *sn_hot_regions;
static int sn_hot_region_count;
static int sn_hot_region_cap;

static void sn_hot_add_region(void *at, size_t size)
{
    if (sn_hot_region_count == sn_hot_region_cap)
    {
        sn_hot_region_cap = sn_hot_region_cap ? sn_hot_region_cap * 2 : 64;
        sn_hot_regions = (sn_hot_region *)realloc(sn_hot_regions, (size_t)sn_hot_region_cap * sizeof(sn_hot_region));
    }
    sn_hot_regions[sn_hot_region_count++] = (sn_hot_region){ (uintptr_t)at, (uintptr_t)at + size };
}

static int sn_hot_in_code(uintptr_t pc)
{
    unsigned char *image = (unsigned char *)GetModuleHandleA(0);
    uint32_t nt = *(const uint32_t *)(image + 0x3C);
    uint32_t image_size = *(const uint32_t *)(image + nt + 24 + 56);
    if (pc >= (uintptr_t)image && pc < (uintptr_t)image + image_size) return 1;
    for (int i = 0; i < sn_hot_region_count; i++)
        if (pc >= sn_hot_regions[i].at && pc < sn_hot_regions[i].end) return 1;
    return 0;
}

// Memory for size bytes within reach of 32-bit offsets from the program's image.
static unsigned char *sn_hot_near(size_t size)
{
    unsigned char *image = (unsigned char *)GetModuleHandleA(0);
    uint32_t nt = sn_hot_u32(image + 0x3C);
    uint32_t image_size = sn_hot_u32(image + nt + 24 + 56);
    size = (size + 0xFFFF) & ~(size_t)0xFFFF;
    for (uint64_t d = 0x10000; d < 0x50000000; d += 0x10000)
    {
        uintptr_t below = (uintptr_t)image - d - size;
        void *p = VirtualAlloc((void *)below, size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
        if (p) return (unsigned char *)p;
        uintptr_t above = (uintptr_t)image + image_size + d;
        p = VirtualAlloc((void *)above, size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
        if (p) return (unsigned char *)p;
    }
    return 0;
}

// A symbol's or section's name: 8 bytes, or a string table offset.
static const char *sn_hot_symbol_name(const unsigned char *s, const char *strings, char short_name[9])
{
    if (sn_hot_u32(s) == 0) return strings + sn_hot_u32(s + 4);
    memcpy(short_name, s, 8);
    short_name[8] = 0;
    return short_name;
}

static const char *sn_hot_section_name(const unsigned char *s, const char *strings, char short_name[9])
{
    memcpy(short_name, s, 8);
    short_name[8] = 0;
    if (short_name[0] == '/') return strings + atoi(short_name + 1);
    return short_name;
}

static int sn_hot_starts(const char *s, const char *prefix) { return strncmp(s, prefix, strlen(prefix)) == 0; }

// What loading a patch did.
typedef struct { int replaced; int added; char moved[1024]; } sn_hot_result;

// The function that computes the globals' starting values again for a reset: the build's, or the
// newest patch's (compiler/src/emit/hot_types.snail).
static void (*sn_hot_reinit_fn)(void);
// The functions marked @on_reset: the build's, or the newest patch's.
static void (*const *sn_hot_resetters)(void);

// Loads the object file at path into the program and sends each function it replaces to it.
// Gives 0 with the reason in error when it cannot, before anything is replaced. With force, the
// roots it adds do not take the values of those they replace; a reset follows.
static int sn_hot_load(const char *path, int force, sn_hot_result *result, char *error, size_t error_size)
{
    result->replaced = 0;
    result->added = 0;
    result->moved[0] = 0;
    FILE *f = fopen(path, "rb");
    if (!f) { snprintf(error, error_size, "cannot read %s", path); return 0; }
    fseek(f, 0, SEEK_END);
    long file_size = ftell(f);
    fseek(f, 0, SEEK_SET);
    // The file stays in memory: the names in its string table are kept.
    unsigned char *data = (unsigned char *)malloc((size_t)file_size);
    size_t got = fread(data, 1, (size_t)file_size, f);
    fclose(f);
    if (got != (size_t)file_size || file_size < 20 || sn_hot_u16(data) != 0x8664)
    {
        snprintf(error, error_size, "%s is not an x86-64 object file", path);
        return 0;
    }
    int section_count = sn_hot_u16(data + 2);
    uint32_t symbol_at = sn_hot_u32(data + 8);
    uint32_t symbol_count = sn_hot_u32(data + 12);
    const unsigned char *sections = data + 20 + sn_hot_u16(data + 16);
    const unsigned char *symbols = data + symbol_at;
    const char *strings = (const char *)(symbols + (size_t)symbol_count * 18);
    char short_name[9];

    // Where each section goes, or -1 for one left out.
    size_t *place = (size_t *)calloc((size_t)section_count + 1, sizeof(size_t));
    size_t total = 0;
    for (int i = 0; i < section_count; i++)
    {
        const unsigned char *s = sections + i * 40;
        const char *name = sn_hot_section_name(s, strings, short_name);
        uint32_t flags = sn_hot_u32(s + 36);
        place[i] = (size_t)-1;
        if (flags & 0xA00) continue;   // linker directives, removed sections
        if (sn_hot_starts(name, ".debug") || sn_hot_starts(name, ".llvm")) continue;
        if (sn_hot_starts(name, ".tls"))
        {
            snprintf(error, error_size, "%s holds thread-local storage, which a patch cannot add", path);
            return 0;
        }
        uint32_t align_bits = (flags >> 20) & 0xF;
        size_t align = align_bits ? (size_t)1 << (align_bits - 1) : 16;
        total = (total + align - 1) & ~(align - 1);
        place[i] = total;
        total += sn_hot_u32(s + 16);
    }
    // Room for a jump or an address per name the object needs from outside it.
    total = (total + 15) & ~(size_t)15;
    size_t far_at = total;
    total += (size_t)symbol_count * 16;
    unsigned char *base = sn_hot_near(total);
    if (!base) { snprintf(error, error_size, "no memory near the program for %s", path); return 0; }
    size_t far_used = far_at;
    for (int i = 0; i < section_count; i++)
    {
        const unsigned char *s = sections + i * 40;
        uint32_t raw = sn_hot_u32(s + 20);
        if (place[i] != (size_t)-1 && raw && !(sn_hot_u32(s + 36) & 0x80))
            memcpy(base + place[i], data + raw, sn_hot_u32(s + 16));
    }

    sn_hot_add_region(base, total);

    // Each symbol's address, 0 for one in a section left out.
    uint64_t *address = (uint64_t *)calloc(symbol_count + 1, sizeof(uint64_t));
    typedef struct { sn_hot_root_entry *root; const unsigned char *value; } sn_hot_restart;
    sn_hot_restart restarts[64];
    int restart_count = 0;
    for (uint32_t i = 0; i < symbol_count; i += 1 + symbols[i * 18 + 17])
    {
        const unsigned char *s = symbols + (size_t)i * 18;
        int16_t section = (int16_t)sn_hot_u16(s + 12);
        uint8_t storage = s[16];
        if (section > 0)
        {
            if (place[section - 1] == (size_t)-1) continue;
            // a global the program or an earlier patch defines already is that one; the value the
            // patch gives it is its starting value from now on, which a reset goes back to
            if (storage == 2 && !(sn_hot_u32(sections + (section - 1) * 40 + 36) & 0x20))
            {
                const char *name = sn_hot_symbol_name(s, strings, short_name);
                void *at = sn_hot_find(name, strlen(name));
                if (at)
                {
                    address[i] = (uint64_t)(uintptr_t)at;
                    sn_hot_root_entry *e = sn_hot_root_named(name);
                    if (e && e->start && restart_count < 64)
                        restarts[restart_count++] = (sn_hot_restart){ e, base + place[section - 1] + sn_hot_u32(s + 8) };
                    continue;
                }
            }
            address[i] = (uint64_t)(uintptr_t)(base + place[section - 1] + sn_hot_u32(s + 8));
            continue;
        }
        if (section == -1) { address[i] = sn_hot_u32(s + 8); continue; }
        if (section != 0 || (storage != 2 && storage != 105)) continue;
        const char *name = sn_hot_symbol_name(s, strings, short_name);
        size_t n = strlen(name);
        void *at = sn_hot_find(name, n);
        if (!at && sn_hot_starts(name, "__imp_"))
        {
            // an import's address, kept in a slot of its own
            void *target = sn_hot_module_symbol(name + 6);
            if (target)
            {
                memcpy(base + far_used, &target, 8);
                at = base + far_used;
                far_used += 16;
            }
        }
        else if (!at)
        {
            // a DLL's function, reached through a jump within reach
            void *target = sn_hot_module_symbol(name);
            if (target)
            {
                unsigned char jump[14] = { 0xFF, 0x25, 0, 0, 0, 0 };
                memcpy(jump + 6, &target, 8);
                memcpy(base + far_used, jump, 14);
                at = base + far_used;
                far_used += 16;
            }
        }
        if (!at && storage == 105 && s[17] > 0)
        {
            // a weak name with nothing to define it takes its default, resolved below
            address[i] = (uint64_t)-1;
            continue;
        }
        if (!at)
        {
            snprintf(error, error_size, "the program has no '%s' for %s", name, path);
            return 0;
        }
        address[i] = (uint64_t)(uintptr_t)at;
    }
    for (uint32_t i = 0; i < symbol_count; i += 1 + symbols[i * 18 + 17])
        if (address[i] == (uint64_t)-1) address[i] = address[sn_hot_u32(symbols + (size_t)(i + 1) * 18)];

    // Relocations, whose addends are already in place.
    for (int i = 0; i < section_count; i++)
    {
        if (place[i] == (size_t)-1) continue;
        const unsigned char *s = sections + i * 40;
        const unsigned char *r = data + sn_hot_u32(s + 24);
        int count = sn_hot_u16(s + 32);
        if (sn_hot_u32(s + 36) & 0x01000000)
        {
            snprintf(error, error_size, "%s has a section with too many relocations", path);
            return 0;
        }
        for (int k = 0; k < count; k++, r += 10)
        {
            unsigned char *at = base + place[i] + sn_hot_u32(r);
            uint32_t symbol = sn_hot_u32(r + 4);
            uint16_t type = sn_hot_u16(r + 8);
            uint64_t target = address[symbol];
            if (!target)
            {
                snprintf(error, error_size, "%s refers to a section a patch leaves out", path);
                return 0;
            }
            if (type == 1)
            {
                uint64_t v;
                memcpy(&v, at, 8);
                v += target;
                memcpy(at, &v, 8);
            }
            else if (type == 3)
            {
                // an offset from the base, as the unwind tables registered below hold
                int64_t offset = (int64_t)(target - (uint64_t)(uintptr_t)base);
                if (offset < 0 || offset > 0xFFFFFFFFll)
                {
                    snprintf(error, error_size, "%s has unwind data that leaves the patch", path);
                    return 0;
                }
                uint32_t v = sn_hot_u32(at) + (uint32_t)offset;
                memcpy(at, &v, 4);
            }
            else if (type >= 4 && type <= 9)
            {
                int64_t delta = (int64_t)target - (int64_t)(uintptr_t)(at + 4 + (type - 4));
                int32_t v;
                memcpy(&v, at, 4);
                delta += v;
                if (delta != (int32_t)delta)
                {
                    snprintf(error, error_size, "%s cannot reach a name from where it was placed", path);
                    return 0;
                }
                v = (int32_t)delta;
                memcpy(at, &v, 4);
            }
            else
            {
                snprintf(error, error_size, "%s has a relocation of type %u, which a patch cannot hold", path, type);
                return 0;
            }
        }
    }
    // The unwind tables, for stack traces and for a jump out of a frame through the new code.
    for (int i = 0; i < section_count; i++)
    {
        const unsigned char *s = sections + i * 40;
        if (place[i] != (size_t)-1 && strcmp(sn_hot_section_name(s, strings, short_name), ".pdata") == 0)
            RtlAddFunctionTable((PRUNTIME_FUNCTION)(base + place[i]), sn_hot_u32(s + 16) / 12, (DWORD64)(uintptr_t)base);
    }
    FlushInstructionCache(GetCurrentProcess(), base, total);

    // The Snail functions it defines: each one the program or an earlier patch has replaces every
    // copy of it, and the rest are new. The jumps are found first, then written with the other
    // threads suspended, when nothing may allocate, as a suspended thread may hold the heap's lock.
    typedef struct { unsigned char *from; unsigned char *to; } sn_hot_send;
    sn_hot_send *sends = (sn_hot_send *)malloc(((size_t)sn_hot_copy_count + symbol_count + 1) * sizeof(sn_hot_send));
    size_t send_count = 0;
    size_t copies_before = sn_hot_copy_count;
    int replaces_main = 0;
    for (uint32_t i = 0; i < symbol_count; i += 1 + symbols[i * 18 + 17])
    {
        const unsigned char *s = symbols + (size_t)i * 18;
        int16_t section = (int16_t)sn_hot_u16(s + 12);
        if (section <= 0 || !address[i] || sn_hot_u16(s + 14) != 0x20 || (s[16] != 2 && s[16] != 3)) continue;
        const char *name = sn_hot_symbol_name(s, strings, short_name);
        int is_main = strcmp(name, "sn_user_main") == 0;
        if (!sn_hot_starts(name, "snl_") && !is_main) continue;
        if (is_main) replaces_main = 1;
        if (name == short_name) name = _strdup(name);
        unsigned char *fresh = (unsigned char *)(uintptr_t)address[i];
        int known = 0;
        for (size_t k = 0; k < copies_before; k++)
        {
            if (strcmp(sn_hot_copies[k].name, name) != 0) continue;
            known = 1;
            sends[send_count++] = (sn_hot_send){ sn_hot_copies[k].at, fresh };
        }
        if (!known)
        {
            unsigned char *own = (unsigned char *)sn_hot_find(name, strlen(name));
            if (own)
            {
                known = 1;
                sn_hot_add_copy(name, own);
                sends = (sn_hot_send *)realloc(sends, ((size_t)sn_hot_copy_count + symbol_count + 1) * sizeof(sn_hot_send));
                sends[send_count++] = (sn_hot_send){ own, fresh };
            }
        }
        sn_hot_add_copy(name, fresh);
        if (known) result->replaced++;
        else result->added++;
    }
    for (size_t k = 0; k < send_count; k++)
    {
        if (sn_hot_patchable(sends[k].from)) continue;
        // nothing is sent anywhere: the copies recorded above are taken back
        sn_hot_copy_count = copies_before;
        snprintf(error, error_size, "a function %s replaces does not start as a hot build's functions do", path);
        free(sends);
        return 0;
    }
    // The roots it adds: storage whose old values move to it, when their types changed
    // (runtime/snail_hot_move.c). The move is planned before anything is sent, so a move that
    // cannot be done leaves the program as it was.
    const sn_hot_root *roots = 0;
    void (*reinit)(void) = 0;
    void (*const *resetters)(void) = 0;
    for (uint32_t i = 0; i < symbol_count; i += 1 + symbols[i * 18 + 17])
    {
        const unsigned char *s = symbols + (size_t)i * 18;
        if ((int16_t)sn_hot_u16(s + 12) <= 0 || !address[i]) continue;
        const char *name = sn_hot_symbol_name(s, strings, short_name);
        if (strcmp(name, "sn_hot_roots") == 0) roots = (const sn_hot_root *)(uintptr_t)address[i];
        if (strcmp(name, "sn_hot_reinit") == 0) reinit = (void (*)(void))(uintptr_t)address[i];
        if (strcmp(name, "sn_hot_resetters") == 0) resetters = (void (*const *)(void))(uintptr_t)address[i];
    }
    // The starting values of the roots it adds, as the patch gives them, for a reset.
    void **starts = 0;
    if (roots)
    {
        int n = 0;
        while (roots[n].name) n++;
        starts = (void **)calloc((size_t)n + 1, sizeof(void *));
        for (int k = 0; k < n; k++)
            if (!sn_hot_root_named(roots[k].name)) starts[k] = sn_hot_copy_of(roots[k].at, roots[k].type->size);
    }
    sn_hot_mover mover;
    memset(&mover, 0, sizeof mover);
    // The functions it defines, which function values kept in the program's data move to when their
    // parameters changed.
    sn_hot_function *fresh = (sn_hot_function *)malloc((symbol_count + 1) * sizeof(sn_hot_function));
    int fresh_count = 0;
    for (uint32_t i = 0; i < symbol_count; i += 1 + symbols[i * 18 + 17])
    {
        const unsigned char *s = symbols + (size_t)i * 18;
        if ((int16_t)sn_hot_u16(s + 12) <= 0 || !address[i] || sn_hot_u16(s + 14) != 0x20) continue;
        const char *name = sn_hot_symbol_name(s, strings, short_name);
        if (name == short_name) continue;   // eight letters or fewer: no thunk's name
        fresh[fresh_count++] = (sn_hot_function){ name, (void *)(uintptr_t)address[i] };
    }
    int planned = !roots || force || sn_hot_plan_move(&mover, roots, fresh, fresh_count);
    free(fresh);
    if (!planned)
    {
        sn_hot_copy_count = copies_before;
        snprintf(error, error_size, "refused: %s", mover.error);
        sn_hot_cancel_move();
        sn_hot_free_mover(&mover);
        free(sends);
        free(starts);
        return 0;
    }
    sn_hot_threads threads;
    sn_hot_suspend(&threads);
    for (size_t k = 0; k < send_count; k++)
        sn_hot_jump(sends[k].from, sends[k].to);
    sn_hot_resume(&threads);
    FlushInstructionCache(GetCurrentProcess(), 0, 0);
    free(sends);
    if (replaces_main) sn_hot_main_gen++;
    // What it defines that was not there before is there for the patches after it.
    void (*init)(void) = 0;
    for (uint32_t i = 0; i < symbol_count; i += 1 + symbols[i * 18 + 17])
    {
        const unsigned char *s = symbols + (size_t)i * 18;
        if ((int16_t)sn_hot_u16(s + 12) <= 0 || s[16] != 2 || !address[i]) continue;
        const char *name = sn_hot_symbol_name(s, strings, short_name);
        if (strcmp(name, "sn_hot_init") == 0) init = (void (*)(void))(uintptr_t)address[i];
        if (name == short_name) name = _strdup(name);
        sn_hot_put(name, strlen(name), (void *)(uintptr_t)address[i]);
    }
    for (int k = 0; k < restart_count; k++)
        memcpy(restarts[k].root->start, restarts[k].value, (size_t)restarts[k].root->root->type->size);
    if (reinit) sn_hot_reinit_fn = reinit;
    if (resetters) sn_hot_resetters = resetters;
    free(place);
    free(address);
    // The starting values of the globals the patch adds that are computed as the program starts,
    // computed now, with the new code in place (driver/hot_patch.snail).
    if (init) init();
    if (roots)
    {
        sn_hot_finish_move(&mover, roots, starts);
        snprintf(result->moved, sizeof result->moved, "%s", mover.report);
    }
    sn_hot_free_mover(&mover);
    free(starts);
    return 1;
}

// ---- Hot points ---------------------------------------------------------------------------------

static int sn_hot_state;            // 0 before sn_hot_begin, 1 taking patches, 2 not
static char sn_hot_list[MAX_PATH];  // the session's patches.txt
static char sn_hot_log[MAX_PATH];   // its applied.txt
static FILETIME sn_hot_list_seen;
static int sn_hot_loaded;           // the number of the last line of the list taken in

// A line of the list: a patch to load, or a request. Its flags say what it asks for:
//   q  a patch that changes what data looks like, which waits for a moment when no Snail code runs
//   f  a patch to put in without moving values to new layouts, followed by a reset
//   r  a reset: the program starts over, in the same process, keeping what @keep marks
//   c  go on after a crash, without a change
//   s  save the program's state as the checkpoint the path names (runtime/snail_hot_save.c)
//   l  put that checkpoint back; with p, have the input since it played again
typedef struct { int number; char flags[8]; char path[MAX_PATH]; } sn_hot_request;

// Requests waiting for a moment when no Snail code runs, which sn_hot_settle takes in order: the
// moment between two calls of main. One that changes what data looks like waits, so no frame runs
// half with the old code and half with the new, and those listed after it wait with it, as they
// build on it.
static sn_hot_request *sn_hot_queue;
static int sn_hot_queue_count;
static int sn_hot_queue_cap;

static void sn_hot_report(int number, const char *text)
{
    FILE *f = fopen(sn_hot_log, "ab");
    if (!f) return;
    fprintf(f, "%d %s\n", number, text);
    fclose(f);
}

// Loads patch number from path and reports how it went; gives whether it is in.
static int sn_hot_take(int number, const char *path, int force)
{
    LARGE_INTEGER t0, t1, hz;
    QueryPerformanceCounter(&t0);
    sn_hot_result result;
    char error[1024];
    sn_hot_busy = 1;
    int ok = sn_hot_load(path, force, &result, error, sizeof error);
    sn_hot_busy = 0;
    QueryPerformanceCounter(&t1);
    QueryPerformanceFrequency(&hz);
    char text[2200];
    if (ok)
        snprintf(text, sizeof text, "ok %.2f ms, %d replaced, %d new%s%s",
            (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)hz.QuadPart, result.replaced, result.added,
            result.moved[0] ? "; " : "", result.moved);
    else
        snprintf(text, sizeof text, "error %s", error);
    sn_hot_report(number, text);
    // New code that never comes back to a hot point is looked for over the next few seconds.
    if (ok) sn_hot_watch_until = sn_hot_points + SN_HOT_WATCH_POINTS;
    return ok;
}

// Starts the program over in the same process: the functions marked @on_reset close what the old
// state opened, every root goes back to its starting value except those marked @keep, the globals
// computed as the program starts are computed again, and main starts at its top. What the old
// values reached is left as it is, never freed.
static void sn_hot_reset(void)
{
    // A crash in one of them comes back to the C main as one in main does.
    sn_hot_guarded = 1;
    for (int i = 0; sn_hot_resetters && sn_hot_resetters[i]; i++)
        sn_hot_resetters[i]();
    sn_hot_guarded = 0;
    for (int i = 0; i < sn_hot_root_count; i++)
    {
        sn_hot_root_entry *e = &sn_hot_roots_known[i];
        const sn_hot_root *r = e->root;
        if (e->retired || r->kind == 4 || !e->start) continue;
        void *now = sn_hot_copy_of(r->at, r->type->size);
        if (!now) continue;
        if (r->plain && r->set)
        {
            // A local of main declared without a value takes its type's defaults, as its
            // declaration would give, and keeps what @keep structs in it hold: its declaration does
            // not run again, so an engine's App keeps its open window and GPU device.
            sn_hot_start_value((unsigned char *)r->at, r->type);
        }
        else
        {
            memcpy(r->at, e->start, (size_t)r->type->size);
            if (r->set) *r->set = 0;
        }
        sn_hot_keep_back((unsigned char *)r->at, (const unsigned char *)now, r->type, 0);
        free(now);
    }
    sn_hot_main_loop = 0;
    sn_hot_main_now = 0;
    // A crash computing a starting value comes back to the C main as one in main does.
    sn_hot_guarded = 1;
    if (sn_hot_reinit_fn) sn_hot_reinit_fn();
    sn_hot_guarded = 0;
}

static void sn_hot_add_message(int number, const char *text);

// Carries out a request at a moment when no Snail code runs. Gives whether the program goes on
// from a crash: the request put a change in, reset the program, or asked to go on. After a
// checkpoint is saved or comes back, the program's next message, before its next frame, says so:
// "checkpoint saved <name>", "checkpoint restored <name>", or "checkpoint replay <name>" when the
// request asks that the input since it be played again, which lib/engine does
// (lib/engine/platform/recorder.snail).
static int sn_hot_do(const sn_hot_request *r)
{
    if (strchr(r->flags, 'r'))
    {
        sn_hot_report(r->number, "ok reset");
        sn_hot_reset();
        return 1;
    }
    if (strchr(r->flags, 'c'))
    {
        sn_hot_report(r->number, "ok");
        return 1;
    }
    if (strchr(r->flags, 's'))
    {
        char text[300];
        if (sn_hot_save(r->path, text, sizeof text))
        {
            char told[MAX_PATH + 32];
            snprintf(told, sizeof told, "checkpoint saved %s", r->path);
            sn_hot_add_message(0, told);
        }
        sn_hot_report(r->number, text);
        return 0;
    }
    if (strchr(r->flags, 'l'))
    {
        char text[2400];
        int ok = sn_hot_restore(r->path, text, sizeof text);
        if (ok && strncmp(text, "ok", 2) == 0)
        {
            char told[MAX_PATH + 32];
            snprintf(told, sizeof told, "checkpoint %s %s", strchr(r->flags, 'p') ? "replay" : "restored", r->path);
            sn_hot_add_message(0, told);
        }
        sn_hot_report(r->number, text);
        return ok;
    }
    int force = strchr(r->flags, 'f') != 0;
    int ok = sn_hot_take(r->number, r->path, force);
    if (ok && force) sn_hot_reset();
    return ok;
}

static void sn_hot_wait(const sn_hot_request *r)
{
    if (sn_hot_queue_count == sn_hot_queue_cap)
    {
        sn_hot_queue_cap = sn_hot_queue_cap ? sn_hot_queue_cap * 2 : 8;
        sn_hot_queue = (sn_hot_request *)realloc(sn_hot_queue, (size_t)sn_hot_queue_cap * sizeof(sn_hot_request));
    }
    sn_hot_queue[sn_hot_queue_count++] = *r;
    // main's loops return at their head when the count changes, and the C main then settles.
    if (sn_hot_queue_count == 1) sn_hot_main_gen++;
}

void sn_hot_settle(void)
{
    for (int i = 0; i < sn_hot_queue_count; i++)
        sn_hot_do(&sn_hot_queue[i]);
    sn_hot_queue_count = 0;
}

// ---- Messages -----------------------------------------------------------------------------------

// Messages snailc hot sends the program (flag m), such as "shot file.png", which the program's code
// takes with hot_message() and answers with hot_reply(); lib/game and lib/engine take them in
// their frame(). A str as the program's C spells it.
typedef struct { unsigned char *ptr; long long len; } sn_hot_text;
typedef struct { int number; char text[MAX_PATH + 32]; } sn_hot_message_entry;

static sn_hot_message_entry sn_hot_messages[16];
static int sn_hot_message_count;
static int sn_hot_message_taken;    // the number of the message hot_reply answers, or 0
static char sn_hot_message_now[MAX_PATH + 32];

static void sn_hot_add_message(int number, const char *text)
{
    if (sn_hot_message_count == 16)
    {
        sn_hot_report(number, "error the program has not taken the messages sent before");
        return;
    }
    sn_hot_message_entry *m = &sn_hot_messages[sn_hot_message_count++];
    m->number = number;
    snprintf(m->text, sizeof m->text, "%s", text);
}

// The oldest message not taken yet, or "". Its text lasts until the next call.
sn_hot_text sn_hot_message(void)
{
    if (sn_hot_message_count == 0) return (sn_hot_text){ 0, 0 };
    sn_hot_message_taken = sn_hot_messages[0].number;
    snprintf(sn_hot_message_now, sizeof sn_hot_message_now, "%s", sn_hot_messages[0].text);
    sn_hot_message_count--;
    memmove(&sn_hot_messages[0], &sn_hot_messages[1], (size_t)sn_hot_message_count * sizeof(sn_hot_message_entry));
    return (sn_hot_text){ (unsigned char *)sn_hot_message_now, (long long)strlen(sn_hot_message_now) };
}

// Answers the message taken last: "ok" and text, which snailc hot prints, or the text itself when
// it starts with "error ".
void sn_hot_reply(sn_hot_text text)
{
    if (!sn_hot_message_taken) return;
    char line[1100];
    int n = (int)(text.len < 1000 ? text.len : 1000);
    int error = n >= 6 && memcmp(text.ptr, "error ", 6) == 0;
    snprintf(line, sizeof line, "%s%.*s", error ? "" : "ok ", n, (const char *)text.ptr);
    sn_hot_report(sn_hot_message_taken, line);
    sn_hot_message_taken = 0;
}

// Takes the lines of the list added since it was read last. While main runs, a line is done at once
// unless it must wait for the end of the frame; while the program is paused after a crash, every
// line is done at once. Gives whether one let the paused program go on.
static int sn_hot_read_list(int paused)
{
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExA(sn_hot_list, GetFileExInfoStandard, &a)) return 0;
    if (CompareFileTime(&a.ftLastWriteTime, &sn_hot_list_seen) == 0) return 0;
    FILE *f = fopen(sn_hot_list, "rb");
    if (!f) return 0;   // being written: read it again next time
    sn_hot_list_seen = a.ftLastWriteTime;
    int go_on = 0;
    // one line a request: its number, its flags ("-" for none) and its object file ("-" for none).
    // A line without its end is still being written, so the list is read again next time.
    char line[MAX_PATH + 32];
    while (fgets(line, sizeof line, f))
    {
        char *end = line + strlen(line);
        if (end == line || end[-1] != '\n')
        {
            memset(&sn_hot_list_seen, 0, sizeof sn_hot_list_seen);
            break;
        }
        while (end > line && (end[-1] == '\n' || end[-1] == '\r')) *--end = 0;
        char *flags = strchr(line, ' ');
        if (!flags) continue;
        char *path = strchr(flags + 1, ' ');
        if (!path) continue;
        *path++ = 0;
        int number = atoi(line);
        if (number <= sn_hot_loaded) continue;
        sn_hot_loaded = number;
        sn_hot_request r;
        r.number = number;
        snprintf(r.flags, sizeof r.flags, "%s", flags + 1);
        snprintf(r.path, sizeof r.path, "%s", path);
        if (strchr(r.flags, 'm'))
        {
            // A message for the program's own code, which a paused program cannot take.
            if (paused) sn_hot_report(number, "error the program is paused after a crash; fix it or reset it first");
            else sn_hot_add_message(number, r.path);
        }
        else if (paused)
        {
            if (sn_hot_do(&r)) go_on = 1;
        }
        else if (sn_hot_queue_count > 0 || strpbrk(r.flags, "qfrsl")) sn_hot_wait(&r);
        else if (strchr(r.flags, 'c')) sn_hot_report(number, "ok");
        else sn_hot_take(number, path, 0);
    }
    fclose(f);
    return go_on;
}

void sn_hot_point(void)
{
    if (sn_hot_state != 1) return;
    sn_hot_points++;
    sn_hot_read_list(0);
}

// ---- Starting, crashes and pauses ---------------------------------------------------------------

static DWORD sn_hot_main_thread;
static char sn_hot_crash_text[600];
static DWORD sn_hot_crash_code;     // the exception's code, or 0 for a panic

// The name of the function pc is in: the name the program or a patch defines nearest below it,
// among the program's names and every copy of a function a patch brought, without snl_ and its
// version; "" when none is near.
static void sn_hot_place_name(uintptr_t pc, char *out, size_t size)
{
    const char *best = 0;
    uintptr_t best_at = 0;
    for (size_t i = 0; i < sn_hot_name_cap; i++)
    {
        const sn_hot_name *e = &sn_hot_names[i];
        if (!e->name || (uintptr_t)e->at > pc || (uintptr_t)e->at < best_at) continue;
        best = e->name;
        best_at = (uintptr_t)e->at;
    }
    for (size_t i = 0; i < sn_hot_copy_count; i++)
    {
        uintptr_t at = (uintptr_t)sn_hot_copies[i].at;
        if (at > pc || at < best_at) continue;
        best = sn_hot_copies[i].name;
        best_at = at;
    }
    out[0] = 0;
    if (!best || pc - best_at > 1 << 20) return;
    const char *name = best;
    if (strncmp(name, "snl_", 4) == 0) name += 4;
    snprintf(out, size, "%s", name);
    char *v = strstr(out, "__v");
    while (v && strstr(v + 1, "__v")) v = strstr(v + 1, "__v");
    if (v) *v = 0;
}

// Points c at the C main's setjmp, as if it returned 1: the registers it saved come back and the
// frames above it are left, as C has nothing to run on the way out.
static void sn_hot_back_to_main(CONTEXT *c)
{
    const _JUMP_BUFFER *j = (const _JUMP_BUFFER *)sn_hot_crash_point;
    c->Rbx = j->Rbx;
    c->Rsp = j->Rsp;
    c->Rbp = j->Rbp;
    c->Rsi = j->Rsi;
    c->Rdi = j->Rdi;
    c->R12 = j->R12;
    c->R13 = j->R13;
    c->R14 = j->R14;
    c->R15 = j->R15;
    c->Rip = j->Rip;
    c->Rax = 1;
    c->MxCsr = j->MxCsr;
    memcpy(&c->Xmm6, &j->Xmm6, 10 * sizeof(SETJMP_FLOAT128));
}

// A crash on the main thread in the program's own code, while main runs, goes back to the C main.
static LONG CALLBACK sn_hot_exception(EXCEPTION_POINTERS *e)
{
    const char *what = 0;
    switch (e->ExceptionRecord->ExceptionCode)
    {
    case EXCEPTION_ACCESS_VIOLATION: what = "an access violation"; break;
    case EXCEPTION_INT_DIVIDE_BY_ZERO: what = "an integer division by zero"; break;
    case EXCEPTION_INT_OVERFLOW: what = "an integer overflow"; break;
    case EXCEPTION_ILLEGAL_INSTRUCTION: what = "a trap"; break;
    case EXCEPTION_PRIV_INSTRUCTION: what = "a privileged instruction"; break;
    case EXCEPTION_STACK_OVERFLOW: what = "a stack overflow"; break;
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: what = "an index out of bounds"; break;
    default: return EXCEPTION_CONTINUE_SEARCH;
    }
    if (sn_hot_state != 1 || !sn_hot_guarded || sn_hot_busy || GetCurrentThreadId() != sn_hot_main_thread)
        return EXCEPTION_CONTINUE_SEARCH;
    uintptr_t pc = (uintptr_t)e->ContextRecord->Rip;
    if (!sn_hot_in_code(pc)) return EXCEPTION_CONTINUE_SEARCH;
    char place[256];
    sn_hot_place_name(pc, place, sizeof place);
    if (e->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && e->ExceptionRecord->NumberParameters >= 2)
        snprintf(sn_hot_crash_text, sizeof sn_hot_crash_text, "%s %s address 0x%llx%s%s", what,
            e->ExceptionRecord->ExceptionInformation[0] == 1 ? "writing" : "reading",
            (unsigned long long)e->ExceptionRecord->ExceptionInformation[1], place[0] ? " in " : "", place);
    else
        snprintf(sn_hot_crash_text, sizeof sn_hot_crash_text, "%s%s%s", what, place[0] ? " in " : "", place);
    sn_hot_crash_code = e->ExceptionRecord->ExceptionCode;
    sn_hot_back_to_main(e->ContextRecord);
    return EXCEPTION_CONTINUE_EXECUTION;
}

// A panic on the main thread while main runs goes back to the C main; elsewhere it ends the
// program.
void sn_hot_panicked(void)
{
    if (sn_hot_state != 1 || !sn_hot_guarded || sn_hot_busy || GetCurrentThreadId() != sn_hot_main_thread) return;
    snprintf(sn_hot_crash_text, sizeof sn_hot_crash_text, "a panic");
    sn_hot_crash_code = 0;
    fflush(stderr);
    CONTEXT c;
    RtlCaptureContext(&c);
    sn_hot_back_to_main(&c);
    RtlRestoreContext(&c, 0);
}

// Handles the messages of the program's windows, so a paused game's window still answers.
static void sn_hot_pump(void)
{
    static BOOL (WINAPI *peek)(MSG *, HWND, UINT, UINT, UINT);
    static BOOL (WINAPI *translate)(const MSG *);
    static LRESULT (WINAPI *dispatch)(const MSG *);
    if (!peek)
    {
        HMODULE user = GetModuleHandleA("user32.dll");
        if (!user) return;   // a program without windows
        translate = (BOOL (WINAPI *)(const MSG *))(void *)GetProcAddress(user, "TranslateMessage");
        dispatch = (LRESULT (WINAPI *)(const MSG *))(void *)GetProcAddress(user, "DispatchMessageW");
        peek = (BOOL (WINAPI *)(MSG *, HWND, UINT, UINT, UINT))(void *)GetProcAddress(user, "PeekMessageW");
        if (!translate || !dispatch) peek = 0;
        if (!peek) return;
    }
    MSG m;
    while (peek(&m, 0, 0, 0, PM_REMOVE))
    {
        translate(&m);
        dispatch(&m);
    }
}

// Called by the C main when main crashed or panicked: reports it, then waits until a change comes
// in, a reset is asked for, or going on is (snailc hot resume). main then goes on at the loop it
// was in, with the values it had.
void sn_hot_crashed(void)
{
    sn_hot_guarded = 0;
    if (sn_hot_crash_code == EXCEPTION_STACK_OVERFLOW) _resetstkoflw();
    fflush(stdout);
    fflush(stderr);
    sn_hot_main_loop = sn_hot_main_now;
    char text[700];
    snprintf(text, sizeof text, "crash %s", sn_hot_crash_text);
    FILE *f = fopen(sn_hot_log, "ab");
    if (f)
    {
        fprintf(f, "%s\n", text);
        fclose(f);
    }
    // What waited for the end of the frame comes in now.
    sn_hot_settle();
    for (;;)
    {
        sn_hot_pump();
        if (sn_hot_read_list(1)) return;
        Sleep(15);
    }
}

// The watchdog: when new code keeps the main thread from every hot point for three seconds, as a
// loop that never ends does, and the thread is in the program's own code, it is pointed back at the
// C main as a crash would be, and the program pauses. Only the first few seconds after a patch are
// watched, so a long job the program does later is left alone.
static DWORD WINAPI sn_hot_watchdog(void *unused)
{
    (void)unused;
    DWORD access = THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_SET_CONTEXT;
    HANDLE main = OpenThread(access, FALSE, sn_hot_main_thread);
    if (!main) return 0;
    long long seen = -1;
    int still = 0;
    for (;;)
    {
        Sleep(250);
        long long now = sn_hot_points;
        if (now != seen || !sn_hot_guarded || sn_hot_busy || now >= sn_hot_watch_until)
        {
            seen = now;
            still = 0;
            continue;
        }
        still += 250;
        if (still < 3000 || SuspendThread(main) == (DWORD)-1) continue;
        CONTEXT c;
        memset(&c, 0, sizeof c);
        c.ContextFlags = CONTEXT_FULL;
        if (sn_hot_guarded && !sn_hot_busy && GetThreadContext(main, &c) && sn_hot_in_code((uintptr_t)c.Rip))
        {
            char place[256];
            sn_hot_place_name((uintptr_t)c.Rip, place, sizeof place);
            snprintf(sn_hot_crash_text, sizeof sn_hot_crash_text, "a loop that does not end%s%s: 3 s without a frame",
                place[0] ? " in " : "", place);
            sn_hot_crash_code = 0;
            sn_hot_back_to_main(&c);
            SetThreadContext(main, &c);
            sn_hot_watch_until = 0;
        }
        ResumeThread(main);
        still = 0;
    }
}

// Called first in the C main, before the globals get their starting values. Under a session
// (SNAIL_HOT names its folder) it reads the program's map, notes the roots with their starting
// values, and takes crashes back to main; a program started without one takes no patches.
void sn_hot_begin(void (*reinit)(void))
{
    sn_hot_reinit_fn = reinit;
    sn_hot_resetters = sn_hot_base_resetters;
    sn_hot_main_thread = GetCurrentThreadId();
    sn_hot_state = 2;
    const char *dir = getenv("SNAIL_HOT");
    if (!dir || !*dir) return;
    snprintf(sn_hot_list, sizeof sn_hot_list, "%s\\patches.txt", dir);
    snprintf(sn_hot_log, sizeof sn_hot_log, "%s\\applied.txt", dir);
    char map[MAX_PATH];
    DWORD n = GetModuleFileNameA(0, map, MAX_PATH - 4);
    if (n < 4) return;
    memcpy(map + n - 4, ".map", 5);
    char error[512];
    if (!sn_hot_read_map(map, error, sizeof error))
    {
        sn_hot_report(0, error);
        return;
    }
    // The build's own roots: its globals and main's locals (compiler/src/emit/hot_types.snail).
    for (const sn_hot_root *r = sn_hot_base_roots; r->name; r++)
        sn_hot_add_root(r, 0);
    AddVectoredExceptionHandler(0, sn_hot_exception);
    HANDLE watchdog = CreateThread(0, 64 * 1024, sn_hot_watchdog, 0, 0, 0);
    if (watchdog) CloseHandle(watchdog);
    sn_hot_report(0, "ready");
    sn_hot_state = 1;
}

#else

jmp_buf sn_hot_crash_point;
volatile int sn_hot_guarded;
int sn_hot_main_now;
void sn_hot_point(void) {}
void sn_hot_settle(void) {}
void sn_hot_begin(void (*reinit)(void)) { (void)reinit; }
void sn_hot_crashed(void) {}
void sn_hot_panicked(void) {}
typedef struct { unsigned char *ptr; long long len; } sn_hot_text;
sn_hot_text sn_hot_message(void) { return (sn_hot_text){ 0, 0 }; }
void sn_hot_reply(sn_hot_text text) { (void)text; }
void sn_hot_note_alloc(void *p, unsigned long long bytes) { (void)p; (void)bytes; }
int sn_hot_note_free(void *p) { (void)p; return 0; }

#endif
