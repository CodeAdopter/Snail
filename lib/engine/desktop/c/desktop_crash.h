/* Crash reports. Once started, a crash, an abort, an exit nobody asked for (as a panic makes) or a
   main thread busy past the hang time writes a folder in the reports folder: report.txt with what
   happened, every thread's stack named by llvm-symbolizer when it can be found, and the notes the
   program left, crash.dmp, a minidump, and copies of the program and its PDB, which the next build
   would overwrite. latest.txt names the newest folder, and only the newest few are kept.
   Win32 is reached through GetProcAddress, so no prototype here can clash with another header's, and
   a report allocates nothing of its own, so a broken heap still gets one. */
#pragma once
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

__declspec(dllimport) void *__stdcall LoadLibraryW(const unsigned short *name);
__declspec(dllimport) void *__stdcall GetProcAddress(void *module, const char *name);

typedef unsigned short sncr_wch;
typedef unsigned long long sncr_u64;

/* The x64 CONTEXT, kept as bytes and read only at these offsets. */
typedef struct sncr_ctx { __attribute__((aligned(16))) unsigned char b[1232]; } sncr_ctx;
#define SNC_FLAGS(c) (*(unsigned long *)((c)->b + 0x30))
#define SNC_RSP(c) (*(sncr_u64 *)((c)->b + 0x98))
#define SNC_RIP(c) (*(sncr_u64 *)((c)->b + 0xF8))

typedef struct sncr_record {
    unsigned long code, flags;
    struct sncr_record *next;
    void *address;
    unsigned long count;
    sncr_u64 info[15];
} sncr_record;

typedef struct sncr_pointers { sncr_record *record; sncr_ctx *context; } sncr_pointers;

#pragma pack(push, 4)
typedef struct sncr_dump_exception { unsigned long thread; sncr_pointers *pointers; int client_pointers; } sncr_dump_exception;
#pragma pack(pop)

typedef struct sncr_thread_entry { unsigned long size, usage, thread, process; long base_priority, delta_priority; unsigned long flags; } sncr_thread_entry;
typedef struct sncr_mem { unsigned long cb, faults; sncr_u64 peak_set, set, quota[4], commit, peak_commit; } sncr_mem;
typedef struct sncr_status { unsigned long length, load; sncr_u64 total, avail, total_page, avail_page, total_virtual, avail_virtual, avail_extended; } sncr_status;
typedef struct sncr_time { unsigned short year, month, weekday, day, hour, minute, second, ms; } sncr_time;
typedef struct sncr_security { unsigned long length; void *descriptor; int inherit; } sncr_security;
typedef struct sncr_startup {
    unsigned long cb;
    sncr_wch *reserved, *desktop, *title;
    unsigned long x, y, x_size, y_size, x_chars, y_chars, fill, flags;
    unsigned short show_window, reserved2_size;
    unsigned char *reserved2;
    void *std_input, *std_output, *std_error;
} sncr_startup;
typedef struct sncr_process { void *process, *thread; unsigned long process_id, thread_id; } sncr_process;
typedef struct sncr_find { unsigned long attributes, times[6], size_high, size_low, reserved0, reserved1; sncr_wch name[260], short_name[14]; } sncr_find;
typedef struct sncr_region { void *base, *allocation_base; unsigned long allocation_protect; unsigned short partition; sncr_u64 size; unsigned long state, protect, type; } sncr_region;

#define SNC_KERNEL(X) \
    X(void *, CreateThread, (void *, sncr_u64, unsigned long (__stdcall *)(void *), void *, unsigned long, unsigned long *)) \
    X(unsigned long, WaitForSingleObject, (void *, unsigned long)) \
    X(int, CloseHandle, (void *)) \
    X(unsigned long, GetCurrentThreadId, (void)) \
    X(void *, GetCurrentProcess, (void)) \
    X(unsigned long, GetCurrentProcessId, (void)) \
    X(void *, OpenThread, (unsigned long, int, unsigned long)) \
    X(unsigned long, SuspendThread, (void *)) \
    X(unsigned long, ResumeThread, (void *)) \
    X(int, GetThreadContext, (void *, sncr_ctx *)) \
    X(void *, CreateToolhelp32Snapshot, (unsigned long, unsigned long)) \
    X(int, Thread32First, (void *, sncr_thread_entry *)) \
    X(int, Thread32Next, (void *, sncr_thread_entry *)) \
    X(void, RtlCaptureContext, (sncr_ctx *)) \
    X(void *, RtlLookupFunctionEntry, (sncr_u64, sncr_u64 *, void *)) \
    X(void *, RtlVirtualUnwind, (unsigned long, sncr_u64, sncr_u64, void *, sncr_ctx *, void **, sncr_u64 *, void *)) \
    X(int, GetModuleHandleExW, (unsigned long, const void *, void **)) \
    X(unsigned long, GetModuleFileNameW, (void *, sncr_wch *, unsigned long)) \
    X(void *, CreateFileW, (const sncr_wch *, unsigned long, unsigned long, sncr_security *, unsigned long, unsigned long, void *)) \
    X(int, WriteFile, (void *, const void *, unsigned long, unsigned long *, void *)) \
    X(int, ReadFile, (void *, void *, unsigned long, unsigned long *, void *)) \
    X(int, CreateDirectoryW, (const sncr_wch *, void *)) \
    X(int, CopyFileW, (const sncr_wch *, const sncr_wch *, int)) \
    X(void, GetLocalTime, (sncr_time *)) \
    X(sncr_u64, GetTickCount64, (void)) \
    X(void *, SetUnhandledExceptionFilter, (long (__stdcall *)(sncr_pointers *))) \
    X(int, CreateProcessW, (const sncr_wch *, sncr_wch *, void *, void *, int, unsigned long, void *, const sncr_wch *, sncr_startup *, sncr_process *)) \
    X(int, TerminateProcess, (void *, unsigned int)) \
    X(sncr_wch *, GetCommandLineW, (void)) \
    X(void *, LocalFree, (void *)) \
    X(int, K32GetProcessMemoryInfo, (void *, sncr_mem *, unsigned long)) \
    X(int, GlobalMemoryStatusEx, (sncr_status *)) \
    X(unsigned long, SearchPathW, (const sncr_wch *, const sncr_wch *, const sncr_wch *, unsigned long, sncr_wch *, sncr_wch **)) \
    X(unsigned long, GetFileAttributesW, (const sncr_wch *)) \
    X(void, Sleep, (unsigned long)) \
    X(void *, FindFirstFileW, (const sncr_wch *, sncr_find *)) \
    X(int, FindNextFileW, (void *, sncr_find *)) \
    X(int, FindClose, (void *)) \
    X(int, DeleteFileW, (const sncr_wch *)) \
    X(int, RemoveDirectoryW, (const sncr_wch *)) \
    X(int, IsDebuggerPresent, (void)) \
    X(sncr_u64, VirtualQuery, (const void *, sncr_region *, sncr_u64)) \
    X(int, MultiByteToWideChar, (unsigned int, unsigned long, const char *, int, sncr_wch *, int)) \
    X(int, WideCharToMultiByte, (unsigned int, unsigned long, const sncr_wch *, int, char *, int, const char *, int *)) \
    X(unsigned int, SetErrorMode, (unsigned int)) \
    X(unsigned int, GetErrorMode, (void))

#define SNC_DECLARE(ret, name, args) typedef ret (__stdcall *sncr_##name##_fn) args; static sncr_##name##_fn sncr_##name;
SNC_KERNEL(SNC_DECLARE)
typedef long (__stdcall *sncr_describe_fn)(void *, sncr_wch **);
static sncr_describe_fn sncr_GetThreadDescription;
typedef int (__stdcall *sncr_dump_fn)(void *, unsigned long, void *, int, sncr_dump_exception *, void *, void *);
static sncr_dump_fn sncr_MiniDumpWriteDump;

enum { SNC_CRASH, SNC_EXIT, SNC_ABORT, SNC_HANG };
#define SNC_KEEP 6
#define SNC_NOTES 128
#define SNC_NOTE_LEN 120
#define SNC_THREADS 64
#define SNC_FRAMES 48
#define SNC_MODULES 48
#define SNC_ENTRIES 2048

typedef struct sncr_note { sncr_u64 ms; int len; char text[SNC_NOTE_LEN]; } sncr_note;
typedef struct sncr_thread { unsigned long id; char name[64]; int count; sncr_u64 pcs[SNC_FRAMES]; short entry[SNC_FRAMES]; } sncr_thread;
typedef struct sncr_module { sncr_u64 base; sncr_wch path[520]; char name[96]; int has_pdb; } sncr_module;
/* An address to name, in a module, and where its names landed in sncr_symbols. */
typedef struct sncr_entry { int module; sncr_u64 rva; int at, len; } sncr_entry;

static int sncr_on;
static volatile int sncr_ended;
static volatile int sncr_reporting;
static volatile sncr_u64 sncr_busy_ms;
static unsigned long sncr_main_thread, sncr_writer_thread, sncr_hang_ms;
static sncr_u64 sncr_start_ms;
static sncr_wch sncr_folder[520];
static char sncr_name[64];
static sncr_note sncr_notes[SNC_NOTES];
static volatile long long sncr_note_count;

/* What a report is about, filled by whoever asks for it. */
static struct { int kind; sncr_pointers *pointers; sncr_ctx context; unsigned long thread; sncr_u64 ms; } sncr_ask;
static sncr_thread sncr_threads[SNC_THREADS];
static int sncr_thread_count;
static sncr_module sncr_modules[SNC_MODULES];
static int sncr_module_count;
static sncr_entry sncr_entries[SNC_ENTRIES];
static int sncr_entry_count;
static sncr_wch sncr_report_folder[600];
static char sncr_report_name[96];
static char sncr_text[1 << 19];
static int sncr_text_len;
static char sncr_symbols[1 << 20];
static int sncr_symbols_len;
static int sncr_symbolized;
static char sncr_symbolizer_note[200];

static void sncr_wide(const char *text, sncr_wch *out, int size)
{
    int n = sncr_MultiByteToWideChar(65001, 0, text, -1, out, size);
    if (n <= 0) out[0] = 0;
}

static void sncr_utf8(const sncr_wch *text, char *out, int size)
{
    int n = sncr_WideCharToMultiByte(65001, 0, text, -1, out, size, 0, 0);
    if (n <= 0) out[0] = 0;
}

/* folder, a backslash and name, as one path. */
static void sncr_join(sncr_wch *out, int size, const sncr_wch *folder, const char *name)
{
    int n = 0;
    while (folder[n] && n < size - 2) { out[n] = folder[n]; n++; }
    out[n++] = '\\';
    sncr_wide(name, out + n, size - n);
}

static void sncr_put(const char *format, ...)
{
    if (sncr_text_len >= (int)sizeof sncr_text - 1) return;
    va_list args;
    va_start(args, format);
    int n = vsnprintf(sncr_text + sncr_text_len, sizeof sncr_text - sncr_text_len, format, args);
    va_end(args);
    if (n > 0) sncr_text_len += n;
    if (sncr_text_len > (int)sizeof sncr_text - 1) sncr_text_len = sizeof sncr_text - 1;
}

static int sncr_save(const sncr_wch *path, const char *bytes, int len)
{
    void *f = sncr_CreateFileW(path, 0x40000000, 1, 0, 2, 0x80, 0);
    if (f == (void *)-1) return 0;
    unsigned long wrote = 0;
    int ok = sncr_WriteFile(f, bytes, (unsigned long)len, &wrote, 0);
    sncr_CloseHandle(f);
    return ok;
}

static int sncr_readable(sncr_u64 at, sncr_u64 size)
{
    sncr_region r;
    if (sncr_VirtualQuery((const void *)at, &r, sizeof r) == 0) return 0;
    if (r.state != 0x1000 || (r.protect & 0x101)) return 0;
    return at + size <= (sncr_u64)r.base + r.size;
}

/* Walks a stack from its context with the unwind tables, a function without one taken as a leaf whose
   return address is on top. Stops once the stack stops climbing. */
static int sncr_walk(sncr_ctx *c, sncr_u64 *pcs, int most)
{
    int n = 0;
    while (n < most) {
        sncr_u64 pc = SNC_RIP(c), sp = SNC_RSP(c);
        if (pc == 0) break;
        pcs[n++] = pc;
        if (!sncr_readable(sp, 64)) break;
        sncr_u64 base = 0;
        void *entry = sncr_RtlLookupFunctionEntry(pc, &base, 0);
        if (entry) {
            void *data = 0;
            sncr_u64 frame = 0;
            sncr_RtlVirtualUnwind(0, base, pc, entry, c, &data, &frame, 0);
        } else {
            SNC_RIP(c) = *(sncr_u64 *)sp;
            SNC_RSP(c) = sp + 8;
        }
        if (SNC_RSP(c) <= sp) break;
    }
    return n;
}

static sncr_thread *sncr_add_thread(unsigned long id, sncr_ctx *context)
{
    if (sncr_thread_count >= SNC_THREADS) return 0;
    static sncr_ctx walking;
    sncr_thread *t = &sncr_threads[sncr_thread_count++];
    t->id = id;
    t->name[0] = 0;
    memcpy(&walking, context, sizeof walking);
    t->count = sncr_walk(&walking, t->pcs, SNC_FRAMES);
    return t;
}

static void sncr_name_thread(sncr_thread *t, void *handle)
{
    if (!t || !handle || !sncr_GetThreadDescription) return;
    sncr_wch *w = 0;
    if (sncr_GetThreadDescription(handle, &w) >= 0 && w) {
        sncr_utf8(w, t->name, sizeof t->name);
        sncr_LocalFree(w);
    }
}

/* Another thread, stopped while its stack is walked and let go before anything else is done. */
static void sncr_take_thread(unsigned long id)
{
    void *h = sncr_OpenThread(0x0002 | 0x0008 | 0x0800, 0, id);
    if (!h) return;
    static sncr_ctx c;
    sncr_thread *t = 0;
    if (sncr_SuspendThread(h) != (unsigned long)-1) {
        memset(&c, 0, sizeof c);
        SNC_FLAGS(&c) = 0x10000B;
        if (sncr_GetThreadContext(h, &c)) t = sncr_add_thread(id, &c);
        sncr_ResumeThread(h);
    }
    sncr_name_thread(t, h);
    sncr_CloseHandle(h);
}

/* The thread that asked first, then the main thread, then the rest, all but the one writing. */
static void sncr_take_threads(void)
{
    unsigned long self = sncr_GetCurrentThreadId(), pid = sncr_GetCurrentProcessId();
    sncr_thread_count = 0;
    if (sncr_ask.thread) {
        sncr_thread *t = sncr_add_thread(sncr_ask.thread, &sncr_ask.context);
        void *h = sncr_OpenThread(0x0800, 0, sncr_ask.thread);
        sncr_name_thread(t, h);
        if (h) sncr_CloseHandle(h);
    }
    if (sncr_main_thread != sncr_ask.thread && sncr_main_thread != self) sncr_take_thread(sncr_main_thread);
    void *snap = sncr_CreateToolhelp32Snapshot(4, 0);
    if (snap == (void *)-1) return;
    sncr_thread_entry e;
    e.size = sizeof e;
    for (int ok = sncr_Thread32First(snap, &e); ok; ok = sncr_Thread32Next(snap, &e)) {
        if (e.process != pid || e.thread == self || e.thread == sncr_ask.thread || e.thread == sncr_main_thread) continue;
        sncr_take_thread(e.thread);
        e.size = sizeof e;
    }
    sncr_CloseHandle(snap);
}

/* The PDB beside a module, the path with its extension made pdb. 0 for a path with none. */
static int sncr_pdb_of(const sncr_wch *path, sncr_wch *pdb)
{
    int last = 0, dot = -1, n = 0;
    for (; path[n] && n < 515; n++) {
        pdb[n] = path[n];
        if (path[n] == '\\') last = n + 1;
        if (path[n] == '.') dot = n;
    }
    if (dot < last) return 0;
    pdb[dot + 1] = 'p';
    pdb[dot + 2] = 'd';
    pdb[dot + 3] = 'b';
    pdb[dot + 4] = 0;
    return 1;
}

/* The module of every frame and an entry for every address to name, the first frame's taken as it
   is and a return address one back, inside the call. */
static void sncr_take_modules(void)
{
    sncr_module_count = 0;
    sncr_entry_count = 0;
    for (int i = 0; i < sncr_thread_count; i++) {
        sncr_thread *t = &sncr_threads[i];
        for (int f = 0; f < t->count; f++) {
            t->entry[f] = -1;
            void *mod = 0;
            if (!sncr_GetModuleHandleExW(4 | 2, (const void *)t->pcs[f], &mod) || !mod) continue;
            int m = 0;
            while (m < sncr_module_count && sncr_modules[m].base != (sncr_u64)mod) m++;
            if (m == sncr_module_count) {
                if (m >= SNC_MODULES) continue;
                sncr_module *s = &sncr_modules[sncr_module_count++];
                s->base = (sncr_u64)mod;
                s->path[0] = 0;
                sncr_GetModuleFileNameW(mod, s->path, 519);
                s->path[519] = 0;
                int last = 0;
                for (int k = 0; s->path[k]; k++)
                    if (s->path[k] == '\\' || s->path[k] == '/') last = k + 1;
                sncr_utf8(s->path + last, s->name, sizeof s->name);
                sncr_wch pdb[520];
                s->has_pdb = sncr_pdb_of(s->path, pdb) && sncr_GetFileAttributesW(pdb) != (unsigned long)-1;
            }
            sncr_u64 rva = t->pcs[f] - sncr_modules[m].base - (f > 0 ? 1 : 0);
            int k = 0;
            while (k < sncr_entry_count && !(sncr_entries[k].module == m && sncr_entries[k].rva == rva)) k++;
            if (k == sncr_entry_count) {
                if (k >= SNC_ENTRIES) continue;
                sncr_entries[sncr_entry_count++] = (sncr_entry){ m, rva, 0, 0 };
            }
            t->entry[f] = (short)k;
        }
    }
}

static int sncr_find_symbolizer(sncr_wch *out, int size)
{
    sncr_wch name[32], fixed[80];
    sncr_wide("llvm-symbolizer.exe", name, 32);
    if (sncr_SearchPathW(0, name, 0, (unsigned long)size, out, 0)) return 1;
    sncr_wide("C:\\Program Files\\LLVM\\bin\\llvm-symbolizer.exe", fixed, 80);
    if (sncr_GetFileAttributesW(fixed) == (unsigned long)-1) return 0;
    memcpy(out, fixed, sizeof fixed);
    return 1;
}

/* Names one module's addresses: they go to llvm-symbolizer from a file and its answer comes back in
   another, so no pipe can fill while the other end waits. */
static void sncr_symbolize_module(int m, const sncr_wch *tool)
{
    static char list[SNC_ENTRIES * 20];
    int len = 0, count = 0;
    for (int k = 0; k < sncr_entry_count; k++)
        if (sncr_entries[k].module == m) { len += snprintf(list + len, sizeof list - len, "0x%llx\n", sncr_entries[k].rva); count++; }
    if (count == 0) return;
    sncr_wch in_path[620], out_path[620];
    sncr_join(in_path, 620, sncr_report_folder, "addresses.txt");
    sncr_join(out_path, 620, sncr_report_folder, "symbols.txt");
    if (!sncr_save(in_path, list, len)) return;
    sncr_security inherit = { sizeof(sncr_security), 0, 1 };
    void *in = sncr_CreateFileW(in_path, 0x80000000, 1, &inherit, 3, 0x80, 0);
    void *out = sncr_CreateFileW(out_path, 0x40000000, 1, &inherit, 2, 0x80, 0);
    /* its complaints go nowhere, so only names land in the answer */
    sncr_wch nul[4] = { 'N','U','L',0 };
    void *nothing = sncr_CreateFileW(nul, 0x40000000, 3, &inherit, 3, 0x80, 0);
    static sncr_wch command[1400];
    int n = 0;
    command[n++] = '"';
    for (int i = 0; tool[i] && n < 600; i++) command[n++] = tool[i];
    static const char obj[] = "\" --relative-address --obj=\"";
    for (int i = 0; obj[i]; i++) command[n++] = obj[i];
    for (int i = 0; sncr_modules[m].path[i] && n < 1390; i++) command[n++] = sncr_modules[m].path[i];
    command[n++] = '"';
    command[n] = 0;
    if (in != (void *)-1 && out != (void *)-1) {
        sncr_startup s = { 0 };
        sncr_process p = { 0 };
        s.cb = sizeof s;
        s.flags = 0x100;
        s.std_input = in;
        s.std_output = out;
        s.std_error = nothing;
        if (sncr_CreateProcessW(0, command, 0, 0, 1, 0x08000000, 0, 0, &s, &p)) {
            if (sncr_WaitForSingleObject(p.process, 60000) != 0) sncr_TerminateProcess(p.process, 1);
            sncr_CloseHandle(p.process);
            sncr_CloseHandle(p.thread);
        }
    }
    if (nothing != (void *)-1) sncr_CloseHandle(nothing);
    if (in != (void *)-1) sncr_CloseHandle(in);
    if (out != (void *)-1) sncr_CloseHandle(out);
    /* read back, the line ends made plain, then one block an address, split by blank lines */
    void *f = sncr_CreateFileW(out_path, 0x80000000, 1, 0, 3, 0x80, 0);
    int from = sncr_symbols_len;
    if (f != (void *)-1) {
        unsigned long got = 0;
        int room = (int)sizeof sncr_symbols - sncr_symbols_len - 1;
        if (room > 0 && sncr_ReadFile(f, sncr_symbols + sncr_symbols_len, (unsigned long)room, &got, 0)) sncr_symbols_len += (int)got;
        sncr_CloseHandle(f);
    }
    int w = from;
    for (int r = from; r < sncr_symbols_len; r++)
        if (sncr_symbols[r] != '\r') sncr_symbols[w++] = sncr_symbols[r];
    sncr_symbols_len = w;
    sncr_symbols[w] = 0;
    int at = from;
    for (int k = 0; k < sncr_entry_count && at < sncr_symbols_len; k++) {
        if (sncr_entries[k].module != m) continue;
        int end = at;
        while (end < sncr_symbols_len && !(sncr_symbols[end] == '\n' && (end + 1 >= sncr_symbols_len || sncr_symbols[end + 1] == '\n'))) end++;
        sncr_entries[k].at = at;
        sncr_entries[k].len = end - at;
        at = end + 2;
    }
    sncr_DeleteFileW(in_path);
    sncr_DeleteFileW(out_path);
}

static int sncr_symbolize(void)
{
    static sncr_wch tool[600];
    sncr_symbols_len = 0;
    if (!sncr_find_symbolizer(tool, 600)) {
        snprintf(sncr_symbolizer_note, sizeof sncr_symbolizer_note, "llvm-symbolizer was not found, so frames are module offsets only.");
        return 0;
    }
    /* a module without its PDB, such as SDL3 or Windows' own, is named by its exports instead */
    for (int m = 0; m < sncr_module_count; m++)
        if (sncr_modules[m].has_pdb) sncr_symbolize_module(m, tool);
    if (sncr_module_count > 0 && !sncr_modules[0].has_pdb)
        snprintf(sncr_symbolizer_note, sizeof sncr_symbolizer_note, "The program has no PDB beside it, so its frames are offsets only. Build it with debug_info for Snail lines.");
    return 1;
}

/* The exported function an address is in or after, from the module's own export table, which is
   all a module without its PDB says of itself. It names the wrong function when the code is one
   that is not exported. */
static void sncr_put_export(sncr_u64 base, sncr_u64 rva)
{
    unsigned char *image = (unsigned char *)base;
    unsigned long nt = *(unsigned long *)(image + 0x3C);
    unsigned long dir = *(unsigned long *)(image + nt + 24 + 112), dir_size = *(unsigned long *)(image + nt + 24 + 116);
    if (dir == 0) return;
    unsigned char *e = image + dir;
    unsigned long names = *(unsigned long *)(e + 24);
    unsigned long *functions = (unsigned long *)(image + *(unsigned long *)(e + 28));
    unsigned long *name_at = (unsigned long *)(image + *(unsigned long *)(e + 32));
    unsigned short *ordinals = (unsigned short *)(image + *(unsigned long *)(e + 36));
    unsigned long best = 0;
    const char *best_name = 0;
    for (unsigned long i = 0; i < names; i++) {
        unsigned long f = functions[ordinals[i]];
        /* a forwarder's entry points into the directory itself and is no code */
        if (f > rva || f <= best || (f >= dir && f < dir + dir_size)) continue;
        best = f;
        best_name = (const char *)(image + name_at[i]);
    }
    if (best_name) sncr_put("  nearest export %s+0x%llx", best_name, rva - best);
}

static const char *sncr_code_name(unsigned long code)
{
    switch (code) {
    case 0xC0000005: return "access violation";
    case 0xC00000FD: return "stack overflow";
    case 0xC0000094: return "integer division by zero";
    case 0xC0000095: return "integer overflow";
    case 0xC000001D: return "illegal instruction";
    case 0xC0000096: return "privileged instruction";
    case 0xC0000006: return "in-page error, a file mapped into memory could not be read";
    case 0xC0000374: return "heap corruption";
    case 0xC0000409: return "stack buffer overrun or fast fail";
    case 0xC000008C: return "array bounds exceeded";
    case 0xC000008E: case 0xC000008F: case 0xC0000090: case 0xC0000091: case 0xC0000092: case 0xC0000093: return "floating point error";
    case 0x80000003: return "breakpoint";
    case 0xE06D7363: return "C++ exception";
    default: return "exception";
    }
}

/* An address as its module and offset. */
static void sncr_put_address(sncr_u64 at)
{
    void *mod = 0;
    if (sncr_GetModuleHandleExW(4 | 2, (const void *)at, &mod) && mod) {
        sncr_wch path[520];
        char name[96];
        path[0] = 0;
        sncr_GetModuleFileNameW(mod, path, 519);
        path[519] = 0;
        int last = 0;
        for (int k = 0; path[k]; k++)
            if (path[k] == '\\') last = k + 1;
        sncr_utf8(path + last, name, sizeof name);
        sncr_put("%s+0x%llx", name, at - (sncr_u64)mod);
    } else {
        sncr_put("0x%016llx", at);
    }
}

/* A thread's frames, each as module and offset, then the names llvm-symbolizer gave it, the code's
   own function first and those it was inlined into after. */
static void sncr_put_frames(sncr_thread *t)
{
    for (int f = 0; f < t->count; f++) {
        int k = t->entry[f];
        if (k < 0) { sncr_put("  %2d  0x%016llx\n", f, t->pcs[f]); continue; }
        sncr_entry *e = &sncr_entries[k];
        sncr_module *m = &sncr_modules[e->module];
        sncr_put("  %2d  %s+0x%llx", f, m->name, e->rva + (f > 0 ? 1 : 0));
        if (!m->has_pdb) sncr_put_export(m->base, e->rva);
        if (!sncr_symbolized || e->len <= 0) { sncr_put("\n"); continue; }
        const char *s = sncr_symbols + e->at, *end = s + e->len;
        int pair = 0;
        while (s < end) {
            const char *name = s;
            while (s < end && *s != '\n') s++;
            int name_len = (int)(s - name);
            if (s < end) s++;
            const char *place = s;
            while (s < end && *s != '\n') s++;
            int place_len = (int)(s - place);
            if (s < end) s++;
            if (name_len == 2 && name[0] == '?') continue;
            if (pair == 0) sncr_put("  %.*s", name_len, name);
            else sncr_put("        inlined into %.*s", name_len, name);
            if (place_len > 0 && place[0] != '?') sncr_put("  %.*s", place_len, place);
            sncr_put("\n");
            pair++;
        }
        if (pair == 0) sncr_put("\n");
    }
}

static void sncr_compose(void)
{
    sncr_text_len = 0;
    sncr_time now;
    sncr_GetLocalTime(&now);
    sncr_u64 up = (sncr_ask.ms - sncr_start_ms) / 1000;
    sncr_put("%s report\n\n", sncr_name);
    if (sncr_ask.kind == SNC_CRASH && sncr_ask.pointers) {
        sncr_record *r = sncr_ask.pointers->record;
        sncr_put("What: it crashed, %s (0x%08lX) at ", sncr_code_name(r->code), r->code);
        sncr_put_address((sncr_u64)r->address);
        if ((r->code == 0xC0000005 || r->code == 0xC0000006) && r->count >= 2)
            sncr_put(", %s address 0x%llx", r->info[0] == 0 ? "reading" : r->info[0] == 8 ? "running code at" : "writing", r->info[1]);
        sncr_put(".\n");
    } else if (sncr_ask.kind == SNC_EXIT) {
        sncr_put("What: it ended without closing, as a panic does. exit was called from the thread below, and a panic's message went to stderr.\n");
    } else if (sncr_ask.kind == SNC_ABORT) {
        sncr_put("What: abort was called from the thread below.\n");
    } else {
        sncr_put("What: the window stopped answering. The main thread has been busy for %lu s without a frame ending.\n", (unsigned long)(sncr_hang_ms / 1000));
    }
    sncr_put("When: %04u-%02u-%02u %02u:%02u:%02u, %llu min %llu s after it started.\n", now.year, now.month, now.day, now.hour, now.minute, now.second, up / 60, up % 60);
    sncr_wch exe[520];
    char exe_text[1040];
    exe[0] = 0;
    sncr_GetModuleFileNameW(0, exe, 519);
    exe[519] = 0;
    sncr_utf8(exe, exe_text, sizeof exe_text);
    void *base = 0;
    sncr_GetModuleHandleExW(4 | 2, (const void *)&sncr_compose, &base);
    if (base) {
        unsigned char *image = (unsigned char *)base;
        time_t linked = (time_t)*(unsigned long *)(image + *(long *)(image + 0x3C) + 8);
        struct tm *t = gmtime(&linked);
        if (t) sncr_put("Program: %s, linked %04d-%02d-%02d %02d:%02d:%02d UTC.\n", exe_text, t->tm_year + 1900, t->tm_mon + 1, t->tm_mday, t->tm_hour, t->tm_min, t->tm_sec);
    }
    static char command[4096];
    sncr_utf8(sncr_GetCommandLineW(), command, sizeof command);
    sncr_put("Command line: %s\n", command);
    sncr_mem m = { sizeof(sncr_mem) };
    sncr_status s = { sizeof(sncr_status) };
    if (sncr_K32GetProcessMemoryInfo(sncr_GetCurrentProcess(), &m, sizeof m) && sncr_GlobalMemoryStatusEx(&s))
        sncr_put("Memory: working set %llu MB, committed %llu MB. The machine has %llu MB free of %llu MB.\n", m.set >> 20, m.commit >> 20, s.avail >> 20, s.total >> 20);
    sncr_put("Files: crash.dmp is a minidump, and the exe and PDB beside it are copies of the program, for a debugger.\n");
    if (sncr_symbolizer_note[0]) sncr_put("%s\n", sncr_symbolizer_note);
    long long count = sncr_note_count, first = count > SNC_NOTES ? count - SNC_NOTES : 0;
    sncr_put("\nLast notes, oldest first, in seconds before the report\n");
    if (count == 0) sncr_put("  none\n");
    for (long long i = first; i < count; i++) {
        sncr_note *n = &sncr_notes[i % SNC_NOTES];
        sncr_u64 ago = sncr_ask.ms > n->ms ? sncr_ask.ms - n->ms : 0;
        sncr_put("  %7.3f  %.*s\n", ago / 1000.0, n->len, n->text);
    }
    for (int i = 0; i < sncr_thread_count; i++) {
        sncr_thread *t = &sncr_threads[i];
        const char *role = t->id == sncr_ask.thread ? (sncr_ask.kind == SNC_CRASH ? ", crashed" : sncr_ask.kind == SNC_EXIT ? ", called exit" : ", called abort") : "";
        sncr_put("\nThread %lu%s%s%s%s\n", t->id, t->name[0] ? " " : "", t->name, t->id == sncr_main_thread ? ", main" : "", role);
        sncr_put_frames(t);
    }
}

static void sncr_dump(void)
{
    /* loaded only now, so a program that never crashes never maps it */
    sncr_wch dbghelp[16] = { 'd','b','g','h','e','l','p','.','d','l','l',0 };
    void *d = sncr_MiniDumpWriteDump ? 0 : LoadLibraryW(dbghelp);
    if (d) sncr_MiniDumpWriteDump = (sncr_dump_fn)GetProcAddress(d, "MiniDumpWriteDump");
    if (!sncr_MiniDumpWriteDump) return;
    sncr_wch path[620];
    sncr_join(path, 620, sncr_report_folder, "crash.dmp");
    void *f = sncr_CreateFileW(path, 0x40000000, 0, 0, 2, 0x80, 0);
    if (f == (void *)-1) return;
    sncr_dump_exception e = { sncr_ask.thread, sncr_ask.pointers, 0 };
    /* data sections, handles, unloaded modules, memory the stacks point at, thread and memory info */
    int type = 0x1 | 0x4 | 0x20 | 0x40 | 0x100 | 0x800 | 0x1000;
    sncr_MiniDumpWriteDump(sncr_GetCurrentProcess(), sncr_GetCurrentProcessId(), f, type, sncr_ask.pointers ? &e : 0, 0, 0);
    sncr_CloseHandle(f);
}

/* The program and its PDB beside the report, as the next build overwrites them. */
static void sncr_copy_program(void)
{
    sncr_wch exe[520], pdb[520], to[620];
    exe[0] = 0;
    unsigned long n = sncr_GetModuleFileNameW(0, exe, 519);
    if (n == 0 || n >= 519) return;
    exe[n] = 0;
    int last = 0;
    for (int k = 0; exe[k]; k++)
        if (exe[k] == '\\') last = k + 1;
    char name[260];
    sncr_utf8(exe + last, name, sizeof name);
    sncr_join(to, 620, sncr_report_folder, name);
    sncr_CopyFileW(exe, to, 0);
    if (!sncr_pdb_of(exe, pdb) || sncr_GetFileAttributesW(pdb) == (unsigned long)-1) return;
    sncr_utf8(pdb + last, name, sizeof name);
    sncr_join(to, 620, sncr_report_folder, name);
    sncr_CopyFileW(pdb, to, 0);
}

static void sncr_write_report(void)
{
    static const char *kinds[] = { "crash", "exit", "abort", "hang" };
    sncr_writer_thread = sncr_GetCurrentThreadId();
    sncr_time t;
    sncr_GetLocalTime(&t);
    snprintf(sncr_report_name, sizeof sncr_report_name, "%04u-%02u-%02u %02u.%02u.%02u %s", t.year, t.month, t.day, t.hour, t.minute, t.second, kinds[sncr_ask.kind]);
    sncr_join(sncr_report_folder, 600, sncr_folder, sncr_report_name);
    sncr_CreateDirectoryW(sncr_report_folder, 0);
    sncr_symbolized = 0;
    sncr_symbolizer_note[0] = 0;
    sncr_take_threads();
    sncr_take_modules();
    /* a plain report first, in case naming the frames or the dump goes wrong */
    sncr_wch path[620];
    sncr_join(path, 620, sncr_report_folder, "report.txt");
    sncr_compose();
    sncr_save(path, sncr_text, sncr_text_len);
    char latest[120];
    int len = snprintf(latest, sizeof latest, "%s\r\n", sncr_report_name);
    sncr_wch latest_path[620];
    sncr_join(latest_path, 620, sncr_folder, "latest.txt");
    sncr_save(latest_path, latest, len);
    sncr_dump();
    sncr_copy_program();
    sncr_symbolized = sncr_symbolize();
    sncr_compose();
    sncr_save(path, sncr_text, sncr_text_len);
}

static unsigned long __stdcall sncr_worker(void *unused)
{
    (void)unused;
    sncr_write_report();
    return 0;
}

/* A report written on a thread of its own, which has stack to spare when the asking one has none. */
static void sncr_request(int kind, sncr_pointers *pointers)
{
    sncr_ask.kind = kind;
    sncr_ask.pointers = pointers;
    sncr_ask.thread = sncr_GetCurrentThreadId();
    sncr_ask.ms = sncr_GetTickCount64();
    if (pointers) memcpy(&sncr_ask.context, pointers->context, sizeof sncr_ask.context);
    else sncr_RtlCaptureContext(&sncr_ask.context);
    void *t = sncr_CreateThread(0, 1 << 20, sncr_worker, 0, 0, 0);
    if (t) {
        sncr_WaitForSingleObject(t, 180000);
        sncr_CloseHandle(t);
    }
}

/* Takes the turn to write a report, waiting out one being written. False for the thread writing it,
   which crashed, so the report stays as far as it got. A crash's report ends the program, so a
   thread waiting behind one never gets its turn. */
static int sncr_take_turn(void)
{
    while (__atomic_exchange_n(&sncr_reporting, 1, __ATOMIC_SEQ_CST) != 0) {
        if (sncr_GetCurrentThreadId() == sncr_writer_thread) return 0;
        sncr_Sleep(50);
    }
    return 1;
}

static long __stdcall sncr_filter(sncr_pointers *pointers)
{
    if (sncr_take_turn()) sncr_request(SNC_CRASH, pointers);
    sncr_TerminateProcess(sncr_GetCurrentProcess(), pointers->record->code);
    return 1;
}

static void sncr_at_exit(void)
{
    if (!sncr_ended && sncr_take_turn()) sncr_request(SNC_EXIT, 0);
}

static void sncr_on_abort(int sig)
{
    (void)sig;
    if (!sncr_ended && sncr_take_turn()) sncr_request(SNC_ABORT, 0);
    sncr_TerminateProcess(sncr_GetCurrentProcess(), 3);
}

/* Watches the main thread, and when it has been busy past the hang time writes a report while it
   stays busy, then adds to it how long it took to answer again. */
static unsigned long __stdcall sncr_watch(void *unused)
{
    (void)unused;
    sncr_u64 hung = 0;
    for (;;) {
        sncr_Sleep(500);
        sncr_u64 since = sncr_busy_ms, now = sncr_GetTickCount64();
        if (hung && since != hung) {
            char line[120];
            int len = snprintf(line, sizeof line, "\nIt answered again %.1f s after the frame began.\n", (now - hung) / 1000.0);
            sncr_wch path[620];
            sncr_join(path, 620, sncr_report_folder, "report.txt");
            void *f = sncr_CreateFileW(path, 0x0004, 1, 0, 3, 0x80, 0);
            if (f != (void *)-1) {
                unsigned long wrote = 0;
                sncr_WriteFile(f, line, (unsigned long)len, &wrote, 0);
                sncr_CloseHandle(f);
            }
            hung = 0;
        }
        if (hung || !since || sncr_ended || now - since < sncr_hang_ms || sncr_IsDebuggerPresent()) continue;
        hung = since;
        if (__atomic_exchange_n(&sncr_reporting, 1, __ATOMIC_SEQ_CST) != 0) continue;
        sncr_ask.kind = SNC_HANG;
        sncr_ask.pointers = 0;
        sncr_ask.thread = 0;
        sncr_ask.ms = now;
        sncr_write_report();
        __atomic_store_n(&sncr_reporting, 0, __ATOMIC_SEQ_CST);
    }
    return 0;
}

/* Deletes all but the newest reports, by their names, which sort by date. */
static void sncr_prune(void)
{
    static sncr_wch names[64][96];
    int count = 0;
    sncr_wch pattern[620];
    sncr_join(pattern, 620, sncr_folder, "20*");
    sncr_find found;
    void *h = sncr_FindFirstFileW(pattern, &found);
    if (h == (void *)-1) return;
    do {
        if ((found.attributes & 0x10) && count < 64) {
            memcpy(names[count], found.name, sizeof names[count] - 2);
            names[count][95] = 0;
            count++;
        }
    } while (sncr_FindNextFileW(h, &found));
    sncr_FindClose(h);
    for (int a = 0; a < count; a++)
        for (int b = a + 1; b < count; b++) {
            int k = 0;
            while (names[a][k] && names[a][k] == names[b][k]) k++;
            if (names[a][k] > names[b][k]) {
                static sncr_wch swap[96];
                memcpy(swap, names[a], sizeof swap);
                memcpy(names[a], names[b], sizeof swap);
                memcpy(names[b], swap, sizeof swap);
            }
        }
    for (int i = 0; i + SNC_KEEP - 1 < count; i++) {
        sncr_wch dir[620], inside[700];
        char name[200];
        sncr_utf8(names[i], name, sizeof name);
        sncr_join(dir, 620, sncr_folder, name);
        sncr_join(pattern, 620, dir, "*");
        void *f = sncr_FindFirstFileW(pattern, &found);
        if (f != (void *)-1) {
            do {
                if (found.attributes & 0x10) continue;
                sncr_utf8(found.name, name, sizeof name);
                sncr_join(inside, 700, dir, name);
                sncr_DeleteFileW(inside);
            } while (sncr_FindNextFileW(f, &found));
            sncr_FindClose(f);
        }
        sncr_RemoveDirectoryW(dir);
    }
}

/* Starts reports into folder, made when it is not there, headed with name. hang_ms is how long the
   main thread may stay busy, 0 for 15 seconds. 0 when Windows lacks what it needs. */
static int sn_crash_start(const unsigned char *folder, int folder_len, const unsigned char *name, int name_len, int hang_ms)
{
    if (sncr_on) return 1;
    sncr_wch kernel[16] = { 'k','e','r','n','e','l','3','2','.','d','l','l',0 };
    void *k = LoadLibraryW(kernel);
    if (!k) return 0;
    const char *missing = 0;
#define SNC_LOAD(ret, fn, args) sncr_##fn = (sncr_##fn##_fn)GetProcAddress(k, #fn); if (!sncr_##fn) missing = #fn;
    SNC_KERNEL(SNC_LOAD)
#undef SNC_LOAD
    if (missing) return 0;
    sncr_GetThreadDescription = (sncr_describe_fn)GetProcAddress(k, "GetThreadDescription");
    int n =sncr_MultiByteToWideChar(65001, 0, (const char *)folder, folder_len, sncr_folder, 519);
    if (n <= 0) return 0;
    sncr_folder[n] = 0;
    sncr_CreateDirectoryW(sncr_folder, 0);
    int len = name_len < (int)sizeof sncr_name - 1 ? name_len : (int)sizeof sncr_name - 1;
    memcpy(sncr_name, name, (size_t)len);
    sncr_name[len] = 0;
    sncr_main_thread = sncr_GetCurrentThreadId();
    sncr_start_ms = sncr_GetTickCount64();
    sncr_hang_ms = hang_ms > 0 ? (unsigned long)hang_ms : 15000;
    sncr_busy_ms = sncr_start_ms;
    sncr_prune();
    /* the report is the record, so no Windows dialog waits over a crash, nor over a child's */
    sncr_SetErrorMode(sncr_GetErrorMode() | 0x0002);
    sncr_SetUnhandledExceptionFilter(sncr_filter);
    signal(SIGABRT, sncr_on_abort);
    atexit(sncr_at_exit);
    void *watcher = sncr_CreateThread(0, 256 << 10, sncr_watch, 0, 0, 0);
    if (watcher) sncr_CloseHandle(watcher);
    sncr_on = 1;
    return 1;
}

/* A line for the report's notes, of what the program was doing, what and its detail after a space.
   The newest SNC_NOTES are kept. */
static void sn_crash_note(const unsigned char *what, int what_len, const unsigned char *detail, int detail_len)
{
    if (!sncr_on) return;
    long long i = __atomic_fetch_add(&sncr_note_count, 1, __ATOMIC_SEQ_CST);
    sncr_note *n = &sncr_notes[i % SNC_NOTES];
    n->ms = sncr_GetTickCount64();
    int len = what_len < SNC_NOTE_LEN ? what_len : SNC_NOTE_LEN;
    memcpy(n->text, what, (size_t)len);
    if (detail_len > 0 && len < SNC_NOTE_LEN - 1) {
        n->text[len++] = ' ';
        int more = detail_len < SNC_NOTE_LEN - len ? detail_len : SNC_NOTE_LEN - len;
        memcpy(n->text + len, detail, (size_t)more);
        len += more;
    }
    n->len = len;
}

/* The main thread going to work, busy 1, or waiting for events, busy 0. */
static void sn_crash_beat(int busy)
{
    if (sncr_on) sncr_busy_ms = busy ? sncr_GetTickCount64() : 0;
}

/* The program closing as it should, so its exit is no report. */
static void sn_crash_end(void)
{
    sncr_ended = 1;
}

static int sncr_deeper(volatile int *n)
{
    volatile char pad[4096];
    pad[0] = (char)*n;
    *n += 1;
    return sncr_deeper(n) + pad[0];
}

/* Fails on purpose, for tests: 1 writes through a bad pointer, 2 aborts, 3 overflows the stack. */
static void sn_crash_try(int kind)
{
    volatile int depth = 0;
    if (kind == 1) *(volatile int *)(sncr_u64)0x10 = 1;
    if (kind == 2) abort();
    if (kind == 3) sncr_deeper(&depth);
}
