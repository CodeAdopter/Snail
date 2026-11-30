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
//
// The outcome of each patch is appended to the folder's applied.txt, which the session reads.

int sn_hot_main_gen;
int sn_hot_main_loop;

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>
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
typedef struct { int replaced; int added; } sn_hot_result;

// Loads the object file at path into the program and sends each function it replaces to it.
// Gives 0 with the reason in error when it cannot, before anything is replaced.
static int sn_hot_load(const char *path, sn_hot_result *result, char *error, size_t error_size)
{
    result->replaced = 0;
    result->added = 0;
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

    // Each symbol's address, 0 for one in a section left out.
    uint64_t *address = (uint64_t *)calloc(symbol_count + 1, sizeof(uint64_t));
    for (uint32_t i = 0; i < symbol_count; i += 1 + symbols[i * 18 + 17])
    {
        const unsigned char *s = symbols + (size_t)i * 18;
        int16_t section = (int16_t)sn_hot_u16(s + 12);
        uint8_t storage = s[16];
        if (section > 0)
        {
            if (place[section - 1] == (size_t)-1) continue;
            // a global the program or an earlier patch defines already is that one
            if (storage == 2 && !(sn_hot_u32(sections + (section - 1) * 40 + 36) & 0x20))
            {
                const char *name = sn_hot_symbol_name(s, strings, short_name);
                void *at = sn_hot_find(name, strlen(name));
                if (at) { address[i] = (uint64_t)(uintptr_t)at; continue; }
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
    sn_hot_threads threads;
    sn_hot_suspend(&threads);
    for (size_t k = 0; k < send_count; k++)
        sn_hot_jump(sends[k].from, sends[k].to);
    sn_hot_resume(&threads);
    FlushInstructionCache(GetCurrentProcess(), 0, 0);
    free(sends);
    if (replaces_main) sn_hot_main_gen++;
    // What it defines that was not there before is there for the patches after it.
    for (uint32_t i = 0; i < symbol_count; i += 1 + symbols[i * 18 + 17])
    {
        const unsigned char *s = symbols + (size_t)i * 18;
        if ((int16_t)sn_hot_u16(s + 12) <= 0 || s[16] != 2 || !address[i]) continue;
        const char *name = sn_hot_symbol_name(s, strings, short_name);
        if (name == short_name) name = _strdup(name);
        sn_hot_put(name, strlen(name), (void *)(uintptr_t)address[i]);
    }
    free(place);
    free(address);
    return 1;
}

// ---- Hot points ---------------------------------------------------------------------------------

static int sn_hot_state;            // 0 before the first hot point, 1 taking patches, 2 not
static char sn_hot_list[MAX_PATH];  // the session's patches.txt
static char sn_hot_log[MAX_PATH];   // its applied.txt
static FILETIME sn_hot_list_seen;
static int sn_hot_loaded;           // the number of the last patch loaded

static void sn_hot_report(int number, const char *text)
{
    FILE *f = fopen(sn_hot_log, "ab");
    if (!f) return;
    fprintf(f, "%d %s\n", number, text);
    fclose(f);
}

// The first hot point reads SNAIL_HOT and the program's map; a program started without it takes no
// patches.
static void sn_hot_start(void)
{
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
    sn_hot_report(0, "ready");
    sn_hot_state = 1;
}

void sn_hot_point(void)
{
    if (sn_hot_state == 2) return;
    if (sn_hot_state == 0)
    {
        sn_hot_start();
        if (sn_hot_state != 1) return;
    }
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExA(sn_hot_list, GetFileExInfoStandard, &a)) return;
    if (CompareFileTime(&a.ftLastWriteTime, &sn_hot_list_seen) == 0) return;
    FILE *f = fopen(sn_hot_list, "rb");
    if (!f) return;   // being written: read it again at the next hot point
    sn_hot_list_seen = a.ftLastWriteTime;
    // one line a patch: its number and its object file. A line without its end is still being
    // written, so the list is read again at the next hot point.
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
        char *space = strchr(line, ' ');
        if (!space) continue;
        int number = atoi(line);
        if (number <= sn_hot_loaded) continue;
        LARGE_INTEGER t0, t1, hz;
        QueryPerformanceCounter(&t0);
        sn_hot_result result;
        char error[1024];
        int ok = sn_hot_load(space + 1, &result, error, sizeof error);
        QueryPerformanceCounter(&t1);
        QueryPerformanceFrequency(&hz);
        sn_hot_loaded = number;
        char text[1100];
        if (ok)
            snprintf(text, sizeof text, "ok %.2f ms, %d replaced, %d new", (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)hz.QuadPart,
                result.replaced, result.added);
        else
            snprintf(text, sizeof text, "error %s", error);
        sn_hot_report(number, text);
    }
    fclose(f);
}

#else

void sn_hot_point(void) {}

#endif
