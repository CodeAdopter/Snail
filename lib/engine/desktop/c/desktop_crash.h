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

typedef unsigned short snc_wch;
typedef unsigned long long snc_u64;

/* The x64 CONTEXT, kept as bytes and read only at these offsets. */
typedef struct snc_ctx { __attribute__((aligned(16))) unsigned char b[1232]; } snc_ctx;
#define SNC_FLAGS(c) (*(unsigned long *)((c)->b + 0x30))
#define SNC_RSP(c) (*(snc_u64 *)((c)->b + 0x98))
#define SNC_RIP(c) (*(snc_u64 *)((c)->b + 0xF8))

typedef struct snc_record {
    unsigned long code, flags;
    struct snc_record *next;
    void *address;
    unsigned long count;
    snc_u64 info[15];
} snc_record;

typedef struct snc_pointers { snc_record *record; snc_ctx *context; } snc_pointers;

#pragma pack(push, 4)
typedef struct snc_dump_exception { unsigned long thread; snc_pointers *pointers; int client_pointers; } snc_dump_exception;
#pragma pack(pop)

typedef struct snc_thread_entry { unsigned long size, usage, thread, process; long base_priority, delta_priority; unsigned long flags; } snc_thread_entry;
typedef struct snc_mem { unsigned long cb, faults; snc_u64 peak_set, set, quota[4], commit, peak_commit; } snc_mem;
typedef struct snc_status { unsigned long length, load; snc_u64 total, avail, total_page, avail_page, total_virtual, avail_virtual, avail_extended; } snc_status;
typedef struct snc_time { unsigned short year, month, weekday, day, hour, minute, second, ms; } snc_time;
typedef struct snc_security { unsigned long length; void *descriptor; int inherit; } snc_security;
typedef struct snc_startup {
    unsigned long cb;
    snc_wch *reserved, *desktop, *title;
    unsigned long x, y, x_size, y_size, x_chars, y_chars, fill, flags;
    unsigned short show_window, reserved2_size;
    unsigned char *reserved2;
    void *std_input, *std_output, *std_error;
} snc_startup;
typedef struct snc_process { void *process, *thread; unsigned long process_id, thread_id; } snc_process;
typedef struct snc_find { unsigned long attributes, times[6], size_high, size_low, reserved0, reserved1; snc_wch name[260], short_name[14]; } snc_find;
typedef struct snc_region { void *base, *allocation_base; unsigned long allocation_protect; unsigned short partition; snc_u64 size; unsigned long state, protect, type; } snc_region;

#define SNC_KERNEL(X) \
    X(void *, CreateThread, (void *, snc_u64, unsigned long (__stdcall *)(void *), void *, unsigned long, unsigned long *)) \
    X(unsigned long, WaitForSingleObject, (void *, unsigned long)) \
    X(int, CloseHandle, (void *)) \
    X(unsigned long, GetCurrentThreadId, (void)) \
    X(void *, GetCurrentProcess, (void)) \
    X(unsigned long, GetCurrentProcessId, (void)) \
    X(void *, OpenThread, (unsigned long, int, unsigned long)) \
    X(unsigned long, SuspendThread, (void *)) \
    X(unsigned long, ResumeThread, (void *)) \
    X(int, GetThreadContext, (void *, snc_ctx *)) \
    X(void *, CreateToolhelp32Snapshot, (unsigned long, unsigned long)) \
    X(int, Thread32First, (void *, snc_thread_entry *)) \
    X(int, Thread32Next, (void *, snc_thread_entry *)) \
    X(void, RtlCaptureContext, (snc_ctx *)) \
    X(void *, RtlLookupFunctionEntry, (snc_u64, snc_u64 *, void *)) \
    X(void *, RtlVirtualUnwind, (unsigned long, snc_u64, snc_u64, void *, snc_ctx *, void **, snc_u64 *, void *)) \
    X(int, GetModuleHandleExW, (unsigned long, const void *, void **)) \
    X(unsigned long, GetModuleFileNameW, (void *, snc_wch *, unsigned long)) \
    X(void *, CreateFileW, (const snc_wch *, unsigned long, unsigned long, snc_security *, unsigned long, unsigned long, void *)) \
    X(int, WriteFile, (void *, const void *, unsigned long, unsigned long *, void *)) \
    X(int, ReadFile, (void *, void *, unsigned long, unsigned long *, void *)) \
    X(int, CreateDirectoryW, (const snc_wch *, void *)) \
    X(int, CopyFileW, (const snc_wch *, const snc_wch *, int)) \
    X(void, GetLocalTime, (snc_time *)) \
    X(snc_u64, GetTickCount64, (void)) \
    X(void *, SetUnhandledExceptionFilter, (long (__stdcall *)(snc_pointers *))) \
    X(int, CreateProcessW, (const snc_wch *, snc_wch *, void *, void *, int, unsigned long, void *, const snc_wch *, snc_startup *, snc_process *)) \
    X(int, TerminateProcess, (void *, unsigned int)) \
    X(snc_wch *, GetCommandLineW, (void)) \
    X(void *, LocalFree, (void *)) \
    X(int, K32GetProcessMemoryInfo, (void *, snc_mem *, unsigned long)) \
    X(int, GlobalMemoryStatusEx, (snc_status *)) \
    X(unsigned long, SearchPathW, (const snc_wch *, const snc_wch *, const snc_wch *, unsigned long, snc_wch *, snc_wch **)) \
    X(unsigned long, GetFileAttributesW, (const snc_wch *)) \
    X(void, Sleep, (unsigned long)) \
    X(void *, FindFirstFileW, (const snc_wch *, snc_find *)) \
    X(int, FindNextFileW, (void *, snc_find *)) \
    X(int, FindClose, (void *)) \
    X(int, DeleteFileW, (const snc_wch *)) \
    X(int, RemoveDirectoryW, (const snc_wch *)) \
    X(int, IsDebuggerPresent, (void)) \
    X(snc_u64, VirtualQuery, (const void *, snc_region *, snc_u64)) \
    X(int, MultiByteToWideChar, (unsigned int, unsigned long, const char *, int, snc_wch *, int)) \
    X(int, WideCharToMultiByte, (unsigned int, unsigned long, const snc_wch *, int, char *, int, const char *, int *)) \
    X(unsigned int, SetErrorMode, (unsigned int)) \
    X(unsigned int, GetErrorMode, (void))

#define SNC_DECLARE(ret, name, args) typedef ret (__stdcall *snc_##name##_fn) args; static snc_##name##_fn snc_##name;
SNC_KERNEL(SNC_DECLARE)
typedef long (__stdcall *snc_describe_fn)(void *, snc_wch **);
static snc_describe_fn snc_GetThreadDescription;
typedef int (__stdcall *snc_dump_fn)(void *, unsigned long, void *, int, snc_dump_exception *, void *, void *);
static snc_dump_fn snc_MiniDumpWriteDump;

enum { SNC_CRASH, SNC_EXIT, SNC_ABORT, SNC_HANG };
#define SNC_KEEP 6
#define SNC_NOTES 128
#define SNC_NOTE_LEN 120
#define SNC_THREADS 64
#define SNC_FRAMES 48
#define SNC_MODULES 48
#define SNC_ENTRIES 2048

typedef struct snc_note { snc_u64 ms; int len; char text[SNC_NOTE_LEN]; } snc_note;
typedef struct snc_thread { unsigned long id; char name[64]; int count; snc_u64 pcs[SNC_FRAMES]; short entry[SNC_FRAMES]; } snc_thread;
typedef struct snc_module { snc_u64 base; snc_wch path[520]; char name[96]; int has_pdb; } snc_module;
/* An address to name, in a module, and where its names landed in snc_symbols. */
typedef struct snc_entry { int module; snc_u64 rva; int at, len; } snc_entry;

static int snc_on;
static volatile int snc_ended;
static volatile int snc_reporting;
static volatile snc_u64 snc_busy_ms;
static unsigned long snc_main_thread, snc_writer_thread, snc_hang_ms;
static snc_u64 snc_start_ms;
static snc_wch snc_folder[520];
static char snc_name[64];
static snc_note snc_notes[SNC_NOTES];
static volatile long long snc_note_count;

/* What a report is about, filled by whoever asks for it. */
static struct { int kind; snc_pointers *pointers; snc_ctx context; unsigned long thread; snc_u64 ms; } snc_ask;
static snc_thread snc_threads[SNC_THREADS];
static int snc_thread_count;
static snc_module snc_modules[SNC_MODULES];
static int snc_module_count;
static snc_entry snc_entries[SNC_ENTRIES];
static int snc_entry_count;
static snc_wch snc_report_folder[600];
static char snc_report_name[96];
static char snc_text[1 << 19];
static int snc_text_len;
static char snc_symbols[1 << 20];
static int snc_symbols_len;
static int snc_symbolized;
static char snc_symbolizer_note[200];

static void snc_wide(const char *text, snc_wch *out, int size)
{
    int n = snc_MultiByteToWideChar(65001, 0, text, -1, out, size);
    if (n <= 0) out[0] = 0;
}

static void snc_utf8(const snc_wch *text, char *out, int size)
{
    int n = snc_WideCharToMultiByte(65001, 0, text, -1, out, size, 0, 0);
    if (n <= 0) out[0] = 0;
}

/* folder, a backslash and name, as one path. */
static void snc_join(snc_wch *out, int size, const snc_wch *folder, const char *name)
{
    int n = 0;
    while (folder[n] && n < size - 2) { out[n] = folder[n]; n++; }
    out[n++] = '\\';
    snc_wide(name, out + n, size - n);
}

static void snc_put(const char *format, ...)
{
    if (snc_text_len >= (int)sizeof snc_text - 1) return;
    va_list args;
    va_start(args, format);
    int n = vsnprintf(snc_text + snc_text_len, sizeof snc_text - snc_text_len, format, args);
    va_end(args);
    if (n > 0) snc_text_len += n;
    if (snc_text_len > (int)sizeof snc_text - 1) snc_text_len = sizeof snc_text - 1;
}

static int snc_save(const snc_wch *path, const char *bytes, int len)
{
    void *f = snc_CreateFileW(path, 0x40000000, 1, 0, 2, 0x80, 0);
    if (f == (void *)-1) return 0;
    unsigned long wrote = 0;
    int ok = snc_WriteFile(f, bytes, (unsigned long)len, &wrote, 0);
    snc_CloseHandle(f);
    return ok;
}

static int snc_readable(snc_u64 at, snc_u64 size)
{
    snc_region r;
    if (snc_VirtualQuery((const void *)at, &r, sizeof r) == 0) return 0;
    if (r.state != 0x1000 || (r.protect & 0x101)) return 0;
    return at + size <= (snc_u64)r.base + r.size;
}

/* Walks a stack from its context with the unwind tables, a function without one taken as a leaf whose
   return address is on top. Stops once the stack stops climbing. */
static int snc_walk(snc_ctx *c, snc_u64 *pcs, int most)
{
    int n = 0;
    while (n < most) {
        snc_u64 pc = SNC_RIP(c), sp = SNC_RSP(c);
        if (pc == 0) break;
        pcs[n++] = pc;
        if (!snc_readable(sp, 64)) break;
        snc_u64 base = 0;
        void *entry = snc_RtlLookupFunctionEntry(pc, &base, 0);
        if (entry) {
            void *data = 0;
            snc_u64 frame = 0;
            snc_RtlVirtualUnwind(0, base, pc, entry, c, &data, &frame, 0);
        } else {
            SNC_RIP(c) = *(snc_u64 *)sp;
            SNC_RSP(c) = sp + 8;
        }
        if (SNC_RSP(c) <= sp) break;
    }
    return n;
}

static snc_thread *snc_add_thread(unsigned long id, snc_ctx *context)
{
    if (snc_thread_count >= SNC_THREADS) return 0;
    static snc_ctx walking;
    snc_thread *t = &snc_threads[snc_thread_count++];
    t->id = id;
    t->name[0] = 0;
    memcpy(&walking, context, sizeof walking);
    t->count = snc_walk(&walking, t->pcs, SNC_FRAMES);
    return t;
}

static void snc_name_thread(snc_thread *t, void *handle)
{
    if (!t || !handle || !snc_GetThreadDescription) return;
    snc_wch *w = 0;
    if (snc_GetThreadDescription(handle, &w) >= 0 && w) {
        snc_utf8(w, t->name, sizeof t->name);
        snc_LocalFree(w);
    }
}

/* Another thread, stopped while its stack is walked and let go before anything else is done. */
static void snc_take_thread(unsigned long id)
{
    void *h = snc_OpenThread(0x0002 | 0x0008 | 0x0800, 0, id);
    if (!h) return;
    static snc_ctx c;
    snc_thread *t = 0;
    if (snc_SuspendThread(h) != (unsigned long)-1) {
        memset(&c, 0, sizeof c);
        SNC_FLAGS(&c) = 0x10000B;
        if (snc_GetThreadContext(h, &c)) t = snc_add_thread(id, &c);
        snc_ResumeThread(h);
    }
    snc_name_thread(t, h);
    snc_CloseHandle(h);
}

/* The thread that asked first, then the main thread, then the rest, all but the one writing. */
static void snc_take_threads(void)
{
    unsigned long self = snc_GetCurrentThreadId(), pid = snc_GetCurrentProcessId();
    snc_thread_count = 0;
    if (snc_ask.thread) {
        snc_thread *t = snc_add_thread(snc_ask.thread, &snc_ask.context);
        void *h = snc_OpenThread(0x0800, 0, snc_ask.thread);
        snc_name_thread(t, h);
        if (h) snc_CloseHandle(h);
    }
    if (snc_main_thread != snc_ask.thread && snc_main_thread != self) snc_take_thread(snc_main_thread);
    void *snap = snc_CreateToolhelp32Snapshot(4, 0);
    if (snap == (void *)-1) return;
    snc_thread_entry e;
    e.size = sizeof e;
    for (int ok = snc_Thread32First(snap, &e); ok; ok = snc_Thread32Next(snap, &e)) {
        if (e.process != pid || e.thread == self || e.thread == snc_ask.thread || e.thread == snc_main_thread) continue;
        snc_take_thread(e.thread);
        e.size = sizeof e;
    }
    snc_CloseHandle(snap);
}

/* The PDB beside a module, the path with its extension made pdb. 0 for a path with none. */
static int snc_pdb_of(const snc_wch *path, snc_wch *pdb)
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
static void snc_take_modules(void)
{
    snc_module_count = 0;
    snc_entry_count = 0;
    for (int i = 0; i < snc_thread_count; i++) {
        snc_thread *t = &snc_threads[i];
        for (int f = 0; f < t->count; f++) {
            t->entry[f] = -1;
            void *mod = 0;
            if (!snc_GetModuleHandleExW(4 | 2, (const void *)t->pcs[f], &mod) || !mod) continue;
            int m = 0;
            while (m < snc_module_count && snc_modules[m].base != (snc_u64)mod) m++;
            if (m == snc_module_count) {
                if (m >= SNC_MODULES) continue;
                snc_module *s = &snc_modules[snc_module_count++];
                s->base = (snc_u64)mod;
                s->path[0] = 0;
                snc_GetModuleFileNameW(mod, s->path, 519);
                s->path[519] = 0;
                int last = 0;
                for (int k = 0; s->path[k]; k++)
                    if (s->path[k] == '\\' || s->path[k] == '/') last = k + 1;
                snc_utf8(s->path + last, s->name, sizeof s->name);
                snc_wch pdb[520];
                s->has_pdb = snc_pdb_of(s->path, pdb) && snc_GetFileAttributesW(pdb) != (unsigned long)-1;
            }
            snc_u64 rva = t->pcs[f] - snc_modules[m].base - (f > 0 ? 1 : 0);
            int k = 0;
            while (k < snc_entry_count && !(snc_entries[k].module == m && snc_entries[k].rva == rva)) k++;
            if (k == snc_entry_count) {
                if (k >= SNC_ENTRIES) continue;
                snc_entries[snc_entry_count++] = (snc_entry){ m, rva, 0, 0 };
            }
            t->entry[f] = (short)k;
        }
    }
}

static int snc_find_symbolizer(snc_wch *out, int size)
{
    snc_wch name[32], fixed[80];
    snc_wide("llvm-symbolizer.exe", name, 32);
    if (snc_SearchPathW(0, name, 0, (unsigned long)size, out, 0)) return 1;
    snc_wide("C:\\Program Files\\LLVM\\bin\\llvm-symbolizer.exe", fixed, 80);
    if (snc_GetFileAttributesW(fixed) == (unsigned long)-1) return 0;
    memcpy(out, fixed, sizeof fixed);
    return 1;
}

/* Names one module's addresses: they go to llvm-symbolizer from a file and its answer comes back in
   another, so no pipe can fill while the other end waits. */
static void snc_symbolize_module(int m, const snc_wch *tool)
{
    static char list[SNC_ENTRIES * 20];
    int len = 0, count = 0;
    for (int k = 0; k < snc_entry_count; k++)
        if (snc_entries[k].module == m) { len += snprintf(list + len, sizeof list - len, "0x%llx\n", snc_entries[k].rva); count++; }
    if (count == 0) return;
    snc_wch in_path[620], out_path[620];
    snc_join(in_path, 620, snc_report_folder, "addresses.txt");
    snc_join(out_path, 620, snc_report_folder, "symbols.txt");
    if (!snc_save(in_path, list, len)) return;
    snc_security inherit = { sizeof(snc_security), 0, 1 };
    void *in = snc_CreateFileW(in_path, 0x80000000, 1, &inherit, 3, 0x80, 0);
    void *out = snc_CreateFileW(out_path, 0x40000000, 1, &inherit, 2, 0x80, 0);
    /* its complaints go nowhere, so only names land in the answer */
    snc_wch nul[4] = { 'N','U','L',0 };
    void *nothing = snc_CreateFileW(nul, 0x40000000, 3, &inherit, 3, 0x80, 0);
    static snc_wch command[1400];
    int n = 0;
    command[n++] = '"';
    for (int i = 0; tool[i] && n < 600; i++) command[n++] = tool[i];
    static const char obj[] = "\" --relative-address --obj=\"";
    for (int i = 0; obj[i]; i++) command[n++] = obj[i];
    for (int i = 0; snc_modules[m].path[i] && n < 1390; i++) command[n++] = snc_modules[m].path[i];
    command[n++] = '"';
    command[n] = 0;
    if (in != (void *)-1 && out != (void *)-1) {
        snc_startup s = { 0 };
        snc_process p = { 0 };
        s.cb = sizeof s;
        s.flags = 0x100;
        s.std_input = in;
        s.std_output = out;
        s.std_error = nothing;
        if (snc_CreateProcessW(0, command, 0, 0, 1, 0x08000000, 0, 0, &s, &p)) {
            if (snc_WaitForSingleObject(p.process, 60000) != 0) snc_TerminateProcess(p.process, 1);
            snc_CloseHandle(p.process);
            snc_CloseHandle(p.thread);
        }
    }
    if (nothing != (void *)-1) snc_CloseHandle(nothing);
    if (in != (void *)-1) snc_CloseHandle(in);
    if (out != (void *)-1) snc_CloseHandle(out);
    /* read back, the line ends made plain, then one block an address, split by blank lines */
    void *f = snc_CreateFileW(out_path, 0x80000000, 1, 0, 3, 0x80, 0);
    int from = snc_symbols_len;
    if (f != (void *)-1) {
        unsigned long got = 0;
        int room = (int)sizeof snc_symbols - snc_symbols_len - 1;
        if (room > 0 && snc_ReadFile(f, snc_symbols + snc_symbols_len, (unsigned long)room, &got, 0)) snc_symbols_len += (int)got;
        snc_CloseHandle(f);
    }
    int w = from;
    for (int r = from; r < snc_symbols_len; r++)
        if (snc_symbols[r] != '\r') snc_symbols[w++] = snc_symbols[r];
    snc_symbols_len = w;
    snc_symbols[w] = 0;
    int at = from;
    for (int k = 0; k < snc_entry_count && at < snc_symbols_len; k++) {
        if (snc_entries[k].module != m) continue;
        int end = at;
        while (end < snc_symbols_len && !(snc_symbols[end] == '\n' && (end + 1 >= snc_symbols_len || snc_symbols[end + 1] == '\n'))) end++;
        snc_entries[k].at = at;
        snc_entries[k].len = end - at;
        at = end + 2;
    }
    snc_DeleteFileW(in_path);
    snc_DeleteFileW(out_path);
}

static int snc_symbolize(void)
{
    static snc_wch tool[600];
    snc_symbols_len = 0;
    if (!snc_find_symbolizer(tool, 600)) {
        snprintf(snc_symbolizer_note, sizeof snc_symbolizer_note, "llvm-symbolizer was not found, so frames are module offsets only.");
        return 0;
    }
    /* a module without its PDB, such as SDL3 or Windows' own, is named by its exports instead */
    for (int m = 0; m < snc_module_count; m++)
        if (snc_modules[m].has_pdb) snc_symbolize_module(m, tool);
    if (snc_module_count > 0 && !snc_modules[0].has_pdb)
        snprintf(snc_symbolizer_note, sizeof snc_symbolizer_note, "The program has no PDB beside it, so its frames are offsets only. Build it with debug_info for Snail lines.");
    return 1;
}

/* The exported function an address is in or after, from the module's own export table, which is
   all a module without its PDB says of itself. It names the wrong function when the code is one
   that is not exported. */
static void snc_put_export(snc_u64 base, snc_u64 rva)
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
    if (best_name) snc_put("  nearest export %s+0x%llx", best_name, rva - best);
}

static const char *snc_code_name(unsigned long code)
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
static void snc_put_address(snc_u64 at)
{
    void *mod = 0;
    if (snc_GetModuleHandleExW(4 | 2, (const void *)at, &mod) && mod) {
        snc_wch path[520];
        char name[96];
        path[0] = 0;
        snc_GetModuleFileNameW(mod, path, 519);
        path[519] = 0;
        int last = 0;
        for (int k = 0; path[k]; k++)
            if (path[k] == '\\') last = k + 1;
        snc_utf8(path + last, name, sizeof name);
        snc_put("%s+0x%llx", name, at - (snc_u64)mod);
    } else {
        snc_put("0x%016llx", at);
    }
}

/* A thread's frames, each as module and offset, then the names llvm-symbolizer gave it, the code's
   own function first and those it was inlined into after. */
static void snc_put_frames(snc_thread *t)
{
    for (int f = 0; f < t->count; f++) {
        int k = t->entry[f];
        if (k < 0) { snc_put("  %2d  0x%016llx\n", f, t->pcs[f]); continue; }
        snc_entry *e = &snc_entries[k];
        snc_module *m = &snc_modules[e->module];
        snc_put("  %2d  %s+0x%llx", f, m->name, e->rva + (f > 0 ? 1 : 0));
        if (!m->has_pdb) snc_put_export(m->base, e->rva);
        if (!snc_symbolized || e->len <= 0) { snc_put("\n"); continue; }
        const char *s = snc_symbols + e->at, *end = s + e->len;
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
            if (pair == 0) snc_put("  %.*s", name_len, name);
            else snc_put("        inlined into %.*s", name_len, name);
            if (place_len > 0 && place[0] != '?') snc_put("  %.*s", place_len, place);
            snc_put("\n");
            pair++;
        }
        if (pair == 0) snc_put("\n");
    }
}

static void snc_compose(void)
{
    snc_text_len = 0;
    snc_time now;
    snc_GetLocalTime(&now);
    snc_u64 up = (snc_ask.ms - snc_start_ms) / 1000;
    snc_put("%s report\n\n", snc_name);
    if (snc_ask.kind == SNC_CRASH && snc_ask.pointers) {
        snc_record *r = snc_ask.pointers->record;
        snc_put("What: it crashed, %s (0x%08lX) at ", snc_code_name(r->code), r->code);
        snc_put_address((snc_u64)r->address);
        if ((r->code == 0xC0000005 || r->code == 0xC0000006) && r->count >= 2)
            snc_put(", %s address 0x%llx", r->info[0] == 0 ? "reading" : r->info[0] == 8 ? "running code at" : "writing", r->info[1]);
        snc_put(".\n");
    } else if (snc_ask.kind == SNC_EXIT) {
        snc_put("What: it ended without closing, as a panic does. exit was called from the thread below, and a panic's message went to stderr.\n");
    } else if (snc_ask.kind == SNC_ABORT) {
        snc_put("What: abort was called from the thread below.\n");
    } else {
        snc_put("What: the window stopped answering. The main thread has been busy for %lu s without a frame ending.\n", (unsigned long)(snc_hang_ms / 1000));
    }
    snc_put("When: %04u-%02u-%02u %02u:%02u:%02u, %llu min %llu s after it started.\n", now.year, now.month, now.day, now.hour, now.minute, now.second, up / 60, up % 60);
    snc_wch exe[520];
    char exe_text[1040];
    exe[0] = 0;
    snc_GetModuleFileNameW(0, exe, 519);
    exe[519] = 0;
    snc_utf8(exe, exe_text, sizeof exe_text);
    void *base = 0;
    snc_GetModuleHandleExW(4 | 2, (const void *)&snc_compose, &base);
    if (base) {
        unsigned char *image = (unsigned char *)base;
        time_t linked = (time_t)*(unsigned long *)(image + *(long *)(image + 0x3C) + 8);
        struct tm *t = gmtime(&linked);
        if (t) snc_put("Program: %s, linked %04d-%02d-%02d %02d:%02d:%02d UTC.\n", exe_text, t->tm_year + 1900, t->tm_mon + 1, t->tm_mday, t->tm_hour, t->tm_min, t->tm_sec);
    }
    static char command[4096];
    snc_utf8(snc_GetCommandLineW(), command, sizeof command);
    snc_put("Command line: %s\n", command);
    snc_mem m = { sizeof(snc_mem) };
    snc_status s = { sizeof(snc_status) };
    if (snc_K32GetProcessMemoryInfo(snc_GetCurrentProcess(), &m, sizeof m) && snc_GlobalMemoryStatusEx(&s))
        snc_put("Memory: working set %llu MB, committed %llu MB. The machine has %llu MB free of %llu MB.\n", m.set >> 20, m.commit >> 20, s.avail >> 20, s.total >> 20);
    snc_put("Files: crash.dmp is a minidump, and the exe and PDB beside it are copies of the program, for a debugger.\n");
    if (snc_symbolizer_note[0]) snc_put("%s\n", snc_symbolizer_note);
    long long count = snc_note_count, first = count > SNC_NOTES ? count - SNC_NOTES : 0;
    snc_put("\nLast notes, oldest first, in seconds before the report\n");
    if (count == 0) snc_put("  none\n");
    for (long long i = first; i < count; i++) {
        snc_note *n = &snc_notes[i % SNC_NOTES];
        snc_u64 ago = snc_ask.ms > n->ms ? snc_ask.ms - n->ms : 0;
        snc_put("  %7.3f  %.*s\n", ago / 1000.0, n->len, n->text);
    }
    for (int i = 0; i < snc_thread_count; i++) {
        snc_thread *t = &snc_threads[i];
        const char *role = t->id == snc_ask.thread ? (snc_ask.kind == SNC_CRASH ? ", crashed" : snc_ask.kind == SNC_EXIT ? ", called exit" : ", called abort") : "";
        snc_put("\nThread %lu%s%s%s%s\n", t->id, t->name[0] ? " " : "", t->name, t->id == snc_main_thread ? ", main" : "", role);
        snc_put_frames(t);
    }
}

static void snc_dump(void)
{
    /* loaded only now, so a program that never crashes never maps it */
    snc_wch dbghelp[16] = { 'd','b','g','h','e','l','p','.','d','l','l',0 };
    void *d = snc_MiniDumpWriteDump ? 0 : LoadLibraryW(dbghelp);
    if (d) snc_MiniDumpWriteDump = (snc_dump_fn)GetProcAddress(d, "MiniDumpWriteDump");
    if (!snc_MiniDumpWriteDump) return;
    snc_wch path[620];
    snc_join(path, 620, snc_report_folder, "crash.dmp");
    void *f = snc_CreateFileW(path, 0x40000000, 0, 0, 2, 0x80, 0);
    if (f == (void *)-1) return;
    snc_dump_exception e = { snc_ask.thread, snc_ask.pointers, 0 };
    /* data sections, handles, unloaded modules, memory the stacks point at, thread and memory info */
    int type = 0x1 | 0x4 | 0x20 | 0x40 | 0x100 | 0x800 | 0x1000;
    snc_MiniDumpWriteDump(snc_GetCurrentProcess(), snc_GetCurrentProcessId(), f, type, snc_ask.pointers ? &e : 0, 0, 0);
    snc_CloseHandle(f);
}

/* The program and its PDB beside the report, as the next build overwrites them. */
static void snc_copy_program(void)
{
    snc_wch exe[520], pdb[520], to[620];
    exe[0] = 0;
    unsigned long n = snc_GetModuleFileNameW(0, exe, 519);
    if (n == 0 || n >= 519) return;
    exe[n] = 0;
    int last = 0;
    for (int k = 0; exe[k]; k++)
        if (exe[k] == '\\') last = k + 1;
    char name[260];
    snc_utf8(exe + last, name, sizeof name);
    snc_join(to, 620, snc_report_folder, name);
    snc_CopyFileW(exe, to, 0);
    if (!snc_pdb_of(exe, pdb) || snc_GetFileAttributesW(pdb) == (unsigned long)-1) return;
    snc_utf8(pdb + last, name, sizeof name);
    snc_join(to, 620, snc_report_folder, name);
    snc_CopyFileW(pdb, to, 0);
}

static void snc_write_report(void)
{
    static const char *kinds[] = { "crash", "exit", "abort", "hang" };
    snc_writer_thread = snc_GetCurrentThreadId();
    snc_time t;
    snc_GetLocalTime(&t);
    snprintf(snc_report_name, sizeof snc_report_name, "%04u-%02u-%02u %02u.%02u.%02u %s", t.year, t.month, t.day, t.hour, t.minute, t.second, kinds[snc_ask.kind]);
    snc_join(snc_report_folder, 600, snc_folder, snc_report_name);
    snc_CreateDirectoryW(snc_report_folder, 0);
    snc_symbolized = 0;
    snc_symbolizer_note[0] = 0;
    snc_take_threads();
    snc_take_modules();
    /* a plain report first, in case naming the frames or the dump goes wrong */
    snc_wch path[620];
    snc_join(path, 620, snc_report_folder, "report.txt");
    snc_compose();
    snc_save(path, snc_text, snc_text_len);
    char latest[120];
    int len = snprintf(latest, sizeof latest, "%s\r\n", snc_report_name);
    snc_wch latest_path[620];
    snc_join(latest_path, 620, snc_folder, "latest.txt");
    snc_save(latest_path, latest, len);
    snc_dump();
    snc_copy_program();
    snc_symbolized = snc_symbolize();
    snc_compose();
    snc_save(path, snc_text, snc_text_len);
}

static unsigned long __stdcall snc_worker(void *unused)
{
    (void)unused;
    snc_write_report();
    return 0;
}

/* A report written on a thread of its own, which has stack to spare when the asking one has none. */
static void snc_request(int kind, snc_pointers *pointers)
{
    snc_ask.kind = kind;
    snc_ask.pointers = pointers;
    snc_ask.thread = snc_GetCurrentThreadId();
    snc_ask.ms = snc_GetTickCount64();
    if (pointers) memcpy(&snc_ask.context, pointers->context, sizeof snc_ask.context);
    else snc_RtlCaptureContext(&snc_ask.context);
    void *t = snc_CreateThread(0, 1 << 20, snc_worker, 0, 0, 0);
    if (t) {
        snc_WaitForSingleObject(t, 180000);
        snc_CloseHandle(t);
    }
}

/* Takes the turn to write a report, waiting out one being written. False for the thread writing it,
   which crashed, so the report stays as far as it got. A crash's report ends the program, so a
   thread waiting behind one never gets its turn. */
static int snc_take_turn(void)
{
    while (__atomic_exchange_n(&snc_reporting, 1, __ATOMIC_SEQ_CST) != 0) {
        if (snc_GetCurrentThreadId() == snc_writer_thread) return 0;
        snc_Sleep(50);
    }
    return 1;
}

static long __stdcall snc_filter(snc_pointers *pointers)
{
    if (snc_take_turn()) snc_request(SNC_CRASH, pointers);
    snc_TerminateProcess(snc_GetCurrentProcess(), pointers->record->code);
    return 1;
}

static void snc_at_exit(void)
{
    if (!snc_ended && snc_take_turn()) snc_request(SNC_EXIT, 0);
}

static void snc_on_abort(int sig)
{
    (void)sig;
    if (!snc_ended && snc_take_turn()) snc_request(SNC_ABORT, 0);
    snc_TerminateProcess(snc_GetCurrentProcess(), 3);
}

/* Watches the main thread, and when it has been busy past the hang time writes a report while it
   stays busy, then adds to it how long it took to answer again. */
static unsigned long __stdcall snc_watch(void *unused)
{
    (void)unused;
    snc_u64 hung = 0;
    for (;;) {
        snc_Sleep(500);
        snc_u64 since = snc_busy_ms, now = snc_GetTickCount64();
        if (hung && since != hung) {
            char line[120];
            int len = snprintf(line, sizeof line, "\nIt answered again %.1f s after the frame began.\n", (now - hung) / 1000.0);
            snc_wch path[620];
            snc_join(path, 620, snc_report_folder, "report.txt");
            void *f = snc_CreateFileW(path, 0x0004, 1, 0, 3, 0x80, 0);
            if (f != (void *)-1) {
                unsigned long wrote = 0;
                snc_WriteFile(f, line, (unsigned long)len, &wrote, 0);
                snc_CloseHandle(f);
            }
            hung = 0;
        }
        if (hung || !since || snc_ended || now - since < snc_hang_ms || snc_IsDebuggerPresent()) continue;
        hung = since;
        if (__atomic_exchange_n(&snc_reporting, 1, __ATOMIC_SEQ_CST) != 0) continue;
        snc_ask.kind = SNC_HANG;
        snc_ask.pointers = 0;
        snc_ask.thread = 0;
        snc_ask.ms = now;
        snc_write_report();
        __atomic_store_n(&snc_reporting, 0, __ATOMIC_SEQ_CST);
    }
    return 0;
}

/* Deletes all but the newest reports, by their names, which sort by date. */
static void snc_prune(void)
{
    static snc_wch names[64][96];
    int count = 0;
    snc_wch pattern[620];
    snc_join(pattern, 620, snc_folder, "20*");
    snc_find found;
    void *h = snc_FindFirstFileW(pattern, &found);
    if (h == (void *)-1) return;
    do {
        if ((found.attributes & 0x10) && count < 64) {
            memcpy(names[count], found.name, sizeof names[count] - 2);
            names[count][95] = 0;
            count++;
        }
    } while (snc_FindNextFileW(h, &found));
    snc_FindClose(h);
    for (int a = 0; a < count; a++)
        for (int b = a + 1; b < count; b++) {
            int k = 0;
            while (names[a][k] && names[a][k] == names[b][k]) k++;
            if (names[a][k] > names[b][k]) {
                static snc_wch swap[96];
                memcpy(swap, names[a], sizeof swap);
                memcpy(names[a], names[b], sizeof swap);
                memcpy(names[b], swap, sizeof swap);
            }
        }
    for (int i = 0; i + SNC_KEEP - 1 < count; i++) {
        snc_wch dir[620], inside[700];
        char name[200];
        snc_utf8(names[i], name, sizeof name);
        snc_join(dir, 620, snc_folder, name);
        snc_join(pattern, 620, dir, "*");
        void *f = snc_FindFirstFileW(pattern, &found);
        if (f != (void *)-1) {
            do {
                if (found.attributes & 0x10) continue;
                snc_utf8(found.name, name, sizeof name);
                snc_join(inside, 700, dir, name);
                snc_DeleteFileW(inside);
            } while (snc_FindNextFileW(f, &found));
            snc_FindClose(f);
        }
        snc_RemoveDirectoryW(dir);
    }
}

/* Starts reports into folder, made when it is not there, headed with name. hang_ms is how long the
   main thread may stay busy, 0 for 15 seconds. 0 when Windows lacks what it needs. */
static int sn_crash_start(const unsigned char *folder, int folder_len, const unsigned char *name, int name_len, int hang_ms)
{
    if (snc_on) return 1;
    snc_wch kernel[16] = { 'k','e','r','n','e','l','3','2','.','d','l','l',0 };
    void *k = LoadLibraryW(kernel);
    if (!k) return 0;
    const char *missing = 0;
#define SNC_LOAD(ret, fn, args) snc_##fn = (snc_##fn##_fn)GetProcAddress(k, #fn); if (!snc_##fn) missing = #fn;
    SNC_KERNEL(SNC_LOAD)
#undef SNC_LOAD
    if (missing) return 0;
    snc_GetThreadDescription = (snc_describe_fn)GetProcAddress(k, "GetThreadDescription");
    int n =snc_MultiByteToWideChar(65001, 0, (const char *)folder, folder_len, snc_folder, 519);
    if (n <= 0) return 0;
    snc_folder[n] = 0;
    snc_CreateDirectoryW(snc_folder, 0);
    int len = name_len < (int)sizeof snc_name - 1 ? name_len : (int)sizeof snc_name - 1;
    memcpy(snc_name, name, (size_t)len);
    snc_name[len] = 0;
    snc_main_thread = snc_GetCurrentThreadId();
    snc_start_ms = snc_GetTickCount64();
    snc_hang_ms = hang_ms > 0 ? (unsigned long)hang_ms : 15000;
    snc_busy_ms = snc_start_ms;
    snc_prune();
    /* the report is the record, so no Windows dialog waits over a crash, nor over a child's */
    snc_SetErrorMode(snc_GetErrorMode() | 0x0002);
    snc_SetUnhandledExceptionFilter(snc_filter);
    signal(SIGABRT, snc_on_abort);
    atexit(snc_at_exit);
    void *watcher = snc_CreateThread(0, 256 << 10, snc_watch, 0, 0, 0);
    if (watcher) snc_CloseHandle(watcher);
    snc_on = 1;
    return 1;
}

/* A line for the report's notes, of what the program was doing, what and its detail after a space.
   The newest SNC_NOTES are kept. */
static void sn_crash_note(const unsigned char *what, int what_len, const unsigned char *detail, int detail_len)
{
    if (!snc_on) return;
    long long i = __atomic_fetch_add(&snc_note_count, 1, __ATOMIC_SEQ_CST);
    snc_note *n = &snc_notes[i % SNC_NOTES];
    n->ms = snc_GetTickCount64();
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
    if (snc_on) snc_busy_ms = busy ? snc_GetTickCount64() : 0;
}

/* The program closing as it should, so its exit is no report. */
static void sn_crash_end(void)
{
    snc_ended = 1;
}

static int snc_deeper(volatile int *n)
{
    volatile char pad[4096];
    pad[0] = (char)*n;
    *n += 1;
    return snc_deeper(n) + pad[0];
}

/* Fails on purpose, for tests: 1 writes through a bad pointer, 2 aborts, 3 overflows the stack. */
static void sn_crash_try(int kind)
{
    volatile int depth = 0;
    if (kind == 1) *(volatile int *)(snc_u64)0x10 = 1;
    if (kind == 2) abort();
    if (kind == 3) snc_deeper(&depth);
}
