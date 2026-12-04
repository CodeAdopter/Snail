// The hot runtime: patches loaded into a hot build's program while it runs. snailc compiles this
// file in every hot build as sn_hot.c, a C file of its own, apart from the program's shared header,
// after runtime/snail_hot_types.h, runtime/snail_hot_os.h, runtime/snail_hot_move.c and
// runtime/snail_hot_save.c, and before the loader of the system's object files
// (runtime/snail_hot_coff.c on Windows, runtime/snail_hot_elf.c on Linux).
//
// snailc run --hot starts the program with SNAIL_HOT naming its session folder. Each change the
// session compiles is an object file, listed in the folder's patches.txt. hot_point(), which a
// game's frame loop calls once a frame (lib/game's Window.frame, lib/engine's App.frame), reads the
// list when it changes and loads each patch it has not loaded yet:
//
//   - The object is placed in memory near the program's own image, so the 32-bit offsets its code
//     uses to reach the program's functions and globals fit, and its relocations are applied. A
//     name it needs comes from the program's own names (on Windows the map the link wrote beside
//     the executable, on Linux the executable's symbol table), from the patches loaded before it,
//     or from the libraries the program has loaded.
//   - Each Snail function the object defines that the program or an earlier patch also has is then
//     sent to the new copy. Every function of a hot build starts with a 2-byte nop that 14 bytes
//     of nops precede (-fpatchable-function-entry=16,14): the 14 bytes become an absolute jump to
//     the new copy, then the nop becomes a short jump back to them. On Windows the program's other
//     threads are suspended meanwhile, so none of them sees half a patch. Old code is never freed,
//     so a thread still inside it, or a pointer kept to it, goes on working, and its next call
//     goes to the new copy.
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

#ifdef SN_HOT_OS

// ---- Interpolated text --------------------------------------------------------------------------

// The scratch memory of interpolated text (runtime/snail_temp.h). Every file of a hot build reaches
// this one copy, as a loaded patch cannot hold thread-local storage of its own. The sizes match
// SN_TEMP_FIRST and sn_temp_mark there.
static _Thread_local _Alignas(16) unsigned char sn_temp_first_tls[4096];
static _Thread_local struct { void *block; long long used; } sn_temp_at_tls;

void *sn_temp_first_ptr(void) { return sn_temp_first_tls; }
void *sn_temp_at_ptr(void) { return &sn_temp_at_tls; }

// ---- Names --------------------------------------------------------------------------------------

// Addresses by name: the program's own, then what each patch defines that was not there before.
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

// Reads the program's own names into the table above (runtime/snail_hot_coff.c,
// runtime/snail_hot_elf.c); 0 with the reason in error when it cannot.
static int sn_hot_read_names(char *error, size_t error_size);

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

// Returns every copy of every function, newest first, for the function values a restore moves
// (runtime/snail_hot_save.c). The caller frees the list.
static sn_hot_function *sn_hot_functions_newest(int *count)
{
    sn_hot_function *list = (sn_hot_function *)malloc((sn_hot_copy_count + 1) * sizeof(sn_hot_function));
    *count = 0;
    for (size_t i = sn_hot_copy_count; i-- > 0;)
        list[(*count)++] = (sn_hot_function){ sn_hot_copies[i].name, sn_hot_copies[i].at };
    return list;
}

// Returns the name that the program or a patch gives the function at `at`, or 0.
static const char *sn_hot_name_at(uintptr_t at)
{
    for (size_t i = 0; i < sn_hot_copy_count; i++)
        if ((uintptr_t)sn_hot_copies[i].at == at) return sn_hot_copies[i].name;
    for (size_t i = 0; i < sn_hot_name_cap; i++)
        if (sn_hot_names[i].name && (uintptr_t)sn_hot_names[i].at == at) return sn_hot_names[i].name;
    return 0;
}

// Returns nonzero if the function at `from` starts as a hot build's functions do: 14 nops and a
// 2-byte nop, or those already sent elsewhere, which gives 2.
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
// bytes before from. Allocates nothing, as the other threads are suspended meanwhile. The
// program's own code becomes code again after; a patch's memory, whose pages hold its data too,
// stays writable.
static void sn_hot_jump(unsigned char *from, void *to)
{
    unsigned char *pad = from - 14;
    int sent = sn_hot_patchable(from) == 2;
    sn_hot_code_writable(pad, 16, 1);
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
    if (sn_hot_in_image((uintptr_t)from)) sn_hot_code_writable(pad, 16, 0);
}

#ifdef _WIN32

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

#else

// On Linux the other threads go on while the jumps are written: each jump is one 2-byte write, so
// a thread sees a function's old copy or its new one, but it may see some functions of a patch new
// and others still old for a moment.
typedef struct { int count; } sn_hot_threads;
static void sn_hot_suspend(sn_hot_threads *t) { t->count = 0; }
static void sn_hot_resume(sn_hot_threads *t) { (void)t; }

#endif

// ---- Loading an object file ---------------------------------------------------------------------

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
    if (sn_hot_in_image(pc)) return 1;
    for (int i = 0; i < sn_hot_region_count; i++)
        if (pc >= sn_hot_regions[i].at && pc < sn_hot_regions[i].end) return 1;
    return 0;
}

static int sn_hot_starts(const char *s, const char *prefix) { return strncmp(s, prefix, strlen(prefix)) == 0; }

// A name a patch defines: where it was placed, whether it is a function, and whether other
// object files see it (a global or a function that is not static).
typedef struct { const char *name; void *at; int function; int global; } sn_hot_defined;

// A global the program already had that a patch defines again, and the value the patch gives it.
typedef struct { sn_hot_root_entry *root; const unsigned char *value; } sn_hot_restart;

// A patch placed in memory with its relocations applied, by the loader of the system's object
// files: where it is, the names it defines, and its globals that are the program's.
typedef struct
{
    unsigned char *base;
    size_t size;
    sn_hot_defined *defined;
    int defined_count;
    sn_hot_restart restarts[64];
    int restart_count;
} sn_hot_object;

// Places the object file at path and fills o; 0 with the reason in error when it cannot, before
// anything the program uses changes (runtime/snail_hot_coff.c, runtime/snail_hot_elf.c).
static int sn_hot_place_object(const char *path, sn_hot_object *o, char *error, size_t error_size);

// Returns the address of a global that a patch defines if the program or an earlier patch has it
// already. From now on, that global's starting value is the patch's own, which a reset goes back
// to. Returns 0 if the global is new.
static void *sn_hot_existing_global(sn_hot_object *o, const char *name, const unsigned char *own)
{
    void *at = sn_hot_find(name, strlen(name));
    if (!at) return 0;
    sn_hot_root_entry *e = sn_hot_root_named(name);
    if (e && e->start && o->restart_count < 64) o->restarts[o->restart_count++] = (sn_hot_restart){ e, own };
    return at;
}

static void sn_hot_add_defined(sn_hot_object *o, const char *name, void *at, int function, int global)
{
    o->defined = (sn_hot_defined *)realloc(o->defined, (size_t)(o->defined_count + 1) * sizeof(sn_hot_defined));
    o->defined[o->defined_count++] = (sn_hot_defined){ name, at, function, global };
}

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
    sn_hot_object o;
    memset(&o, 0, sizeof o);
    if (!sn_hot_place_object(path, &o, error, error_size)) return 0;
    sn_hot_add_region(o.base, o.size);

    // The Snail functions it defines: each one the program or an earlier patch has replaces every
    // copy of it, and the rest are new. The jumps are found first, then written with the other
    // threads suspended, when nothing may allocate, as a suspended thread may hold the heap's lock.
    typedef struct { unsigned char *from; unsigned char *to; } sn_hot_send;
    sn_hot_send *sends = (sn_hot_send *)malloc(((size_t)sn_hot_copy_count + (size_t)o.defined_count + 1) * sizeof(sn_hot_send));
    size_t send_count = 0;
    size_t copies_before = sn_hot_copy_count;
    int replaces_main = 0;
    for (int i = 0; i < o.defined_count; i++)
    {
        const sn_hot_defined *d = &o.defined[i];
        if (!d->function) continue;
        int is_main = strcmp(d->name, "sn_user_main") == 0;
        if (!sn_hot_starts(d->name, "snl_") && !is_main) continue;
        if (is_main) replaces_main = 1;
        unsigned char *fresh = (unsigned char *)d->at;
        int known = 0;
        for (size_t k = 0; k < copies_before; k++)
        {
            if (strcmp(sn_hot_copies[k].name, d->name) != 0) continue;
            known = 1;
            sends[send_count++] = (sn_hot_send){ sn_hot_copies[k].at, fresh };
        }
        if (!known)
        {
            unsigned char *own = (unsigned char *)sn_hot_find(d->name, strlen(d->name));
            if (own)
            {
                known = 1;
                sn_hot_add_copy(d->name, own);
                sends = (sn_hot_send *)realloc(sends, ((size_t)sn_hot_copy_count + (size_t)o.defined_count + 1) * sizeof(sn_hot_send));
                sends[send_count++] = (sn_hot_send){ own, fresh };
            }
        }
        sn_hot_add_copy(d->name, fresh);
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
    void (*init)(void) = 0;
    for (int i = 0; i < o.defined_count; i++)
    {
        const sn_hot_defined *d = &o.defined[i];
        if (strcmp(d->name, "sn_hot_roots") == 0) roots = (const sn_hot_root *)d->at;
        if (strcmp(d->name, "sn_hot_reinit") == 0) reinit = (void (*)(void))d->at;
        if (strcmp(d->name, "sn_hot_resetters") == 0) resetters = (void (*const *)(void))d->at;
        if (strcmp(d->name, "sn_hot_init") == 0 && d->global) init = (void (*)(void))d->at;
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
    sn_hot_function *fresh = (sn_hot_function *)malloc(((size_t)o.defined_count + 1) * sizeof(sn_hot_function));
    int fresh_count = 0;
    for (int i = 0; i < o.defined_count; i++)
        if (o.defined[i].function) fresh[fresh_count++] = (sn_hot_function){ o.defined[i].name, o.defined[i].at };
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
    for (size_t k = 0; k < send_count; k++)
        sn_hot_flush_code(sends[k].from - 14, 16);
    free(sends);
    if (replaces_main) sn_hot_main_gen++;
    // What it defines that was not there before is there for the patches after it.
    for (int i = 0; i < o.defined_count; i++)
        if (o.defined[i].global) sn_hot_put(o.defined[i].name, strlen(o.defined[i].name), o.defined[i].at);
    for (int k = 0; k < o.restart_count; k++)
        memcpy(o.restarts[k].root->start, o.restarts[k].value, (size_t)o.restarts[k].root->root->type->size);
    if (reinit) sn_hot_reinit_fn = reinit;
    if (resetters) sn_hot_resetters = resetters;
    free(o.defined);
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

static int sn_hot_state;                    // 0 before sn_hot_begin, 1 taking patches, 2 not
static char sn_hot_list[SN_HOT_PATH_MAX];   // the session's patches.txt
static char sn_hot_log[SN_HOT_PATH_MAX];    // its applied.txt
static uint64_t sn_hot_list_seen;           // the list's write time when it was read last
static int sn_hot_loaded;                   // the number of the last line of the list taken in

// A line of the list: a patch to load, or a request. Its flags say what it asks for:
//   q  a patch that changes what data looks like, which waits for a moment when no Snail code runs
//   f  a patch to put in without moving values to new layouts, followed by a reset
//   r  a reset: the program starts over, in the same process, keeping what @keep marks
//   c  go on after a crash, without a change
//   s  save the program's state as the checkpoint the path names (runtime/snail_hot_save.c)
//   l  put that checkpoint back; with p, have the input since it played again
typedef struct { int number; char flags[8]; char path[SN_HOT_PATH_MAX]; } sn_hot_request;

// Requests waiting for a moment when no Snail code runs, which sn_hot_settle takes in order: the
// moment between two calls of main. One that changes what data looks like waits, so no frame runs
// half with the old code and half with the new, and those listed after it wait with it, as they
// build on it.
static sn_hot_request *sn_hot_queue;
static int sn_hot_queue_count;
static int sn_hot_queue_cap;

// How many changes the program has taken: patches put in, resets and checkpoints brought back,
// for `hot_changes()`.
static int sn_hot_change_count;

int sn_hot_changes(void) { return sn_hot_change_count; }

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
    double t0 = sn_hot_clock_ms();
    sn_hot_result result;
    char error[1024];
    sn_hot_busy = 1;
    int ok = sn_hot_load(path, force, &result, error, sizeof error);
    sn_hot_busy = 0;
    char text[2200];
    if (ok)
        snprintf(text, sizeof text, "ok %.2f ms, %d replaced, %d new%s%s", sn_hot_clock_ms() - t0, result.replaced,
            result.added, result.moved[0] ? "; " : "", result.moved);
    else
        snprintf(text, sizeof text, "error %s", error);
    sn_hot_report(number, text);
    // New code that never comes back to a hot point is looked for over the next few seconds.
    if (ok) sn_hot_watch_until = sn_hot_points + SN_HOT_WATCH_POINTS;
    if (ok) sn_hot_change_count++;
    return ok;
}

// Starts the program over in the same process: the functions marked @on_reset close what the old
// state opened, every root goes back to its starting value except those marked @keep, the globals
// computed as the program starts are computed again, and main starts at its top. What the old
// values reached is left as it is, never freed.
static void sn_hot_reset(void)
{
    sn_hot_change_count++;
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
            char told[SN_HOT_PATH_MAX + 32];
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
            sn_hot_change_count++;
            char told[SN_HOT_PATH_MAX + 32];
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
typedef struct { int number; char text[SN_HOT_PATH_MAX + 32]; } sn_hot_message_entry;

static sn_hot_message_entry sn_hot_messages[16];
static int sn_hot_message_count;
static int sn_hot_message_taken;    // the number of the message hot_reply answers, or 0
static char sn_hot_message_now[SN_HOT_PATH_MAX + 32];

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

// Returns the oldest message not taken yet, or "". Its text lasts until the next call.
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
    uint64_t written = sn_hot_file_time(sn_hot_list);
    if (!written || written == sn_hot_list_seen) return 0;
    FILE *f = fopen(sn_hot_list, "rb");
    if (!f) return 0;   // being written: read it again next time
    sn_hot_list_seen = written;
    int go_on = 0;
    // one line a request: its number, its flags ("-" for none) and its object file ("-" for none).
    // A line without its end is still being written, so the list is read again next time.
    char line[SN_HOT_PATH_MAX + 32];
    while (fgets(line, sizeof line, f))
    {
        char *end = line + strlen(line);
        if (end == line || end[-1] != '\n')
        {
            sn_hot_list_seen = 0;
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
        if (strchr(r.flags, 'g'))
        {
            // Values read by name (runtime/snail_hot_get.c), between frames or while paused.
            static sn_hot_get_out out;
            static char line[SN_HOT_GET_ROOM + 8];
            out.len = 0;
            out.text[0] = 0;
            sn_hot_get_paths(&out, r.path);
            snprintf(line, sizeof line, "ok %s", out.text);
            sn_hot_report(number, line);
        }
        else if (strchr(r.flags, 'm'))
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

// ---- Crashes and pauses -------------------------------------------------------------------------

static uint64_t sn_hot_main_thread;
static char sn_hot_crash_text[600];
static int sn_hot_stack_overflow;   // the crash was one, which Windows needs told

// Writes the name of the function that `pc` is in: the name the program or a patch defines nearest
// below it, among the program's names and every copy of a function a patch brought, without snl_
// and its version. Writes "" if none is near.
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
    // A private name carries its file's hash, "__p" and eight hex digits, which says nothing here.
    for (char *p = strstr(out, "__p"); p; p = strstr(p, "__p"))
    {
        int hex = 0;
        while (hex < 8)
        {
            char d = p[3 + hex];
            if (!((d >= '0' && d <= '9') || (d >= 'A' && d <= 'F') || (d >= 'a' && d <= 'f'))) break;
            hex++;
        }
        if (hex == 8) memmove(p, p + 11, strlen(p + 11) + 1);
        else p += 3;
    }
}

// Returns true if a crash at `pc` on this thread goes back to the C main: on the main thread, while
// main runs, in the program's own code or a patch's, and not while the runtime loads a patch.
static int sn_hot_takes_crash(uintptr_t pc)
{
    return sn_hot_state == 1 && sn_hot_guarded && !sn_hot_busy && sn_hot_thread() == sn_hot_main_thread &&
        sn_hot_in_code(pc);
}

static void sn_hot_crash_was(const char *what, const char *detail, uintptr_t pc)
{
    char place[256];
    sn_hot_place_name(pc, place, sizeof place);
    snprintf(sn_hot_crash_text, sizeof sn_hot_crash_text, "%s%s%s%s", what, detail, place[0] ? " in " : "", place);
}

// ---- A frame that takes long --------------------------------------------------------------------

// While main has not come back to a hot point for a second or more, as a first frame that builds a
// game's models in a debug build does, the watchdog writes the session's busy.txt: the hot points
// reached, the milliseconds since the last, and where main is, the functions it is in from the
// outermost, so the session can tell why a message waits. Once main comes back it writes 0 for the
// milliseconds. A line without its end is being written.
static char sn_hot_busy_file[SN_HOT_PATH_MAX];

static void sn_hot_note_stall(long long points, int ms, const char *where)
{
    if (!sn_hot_busy_file[0]) return;
    FILE *f = fopen(sn_hot_busy_file, "wb");
    if (!f) return;
    fprintf(f, "%lld %d %s\n", points, ms, where && where[0] ? where : "-");
    fclose(f);
}

// Writes into `out` the names of the functions at `pcs`, innermost first, as one line from the
// outermost below main: all of them when they are few, else the outermost three and the innermost.
static void sn_hot_chain_text(const uintptr_t *pcs, int n, char *out, size_t size)
{
    char names[48][96];
    int count = 0;
    for (int i = n - 1; i >= 0 && count < 48; i--)
    {
        if (!sn_hot_in_code(pcs[i])) continue;
        sn_hot_place_name(pcs[i], names[count], sizeof names[count]);
        if (!names[count][0]) continue;
        if (count > 0 && strcmp(names[count], names[count - 1]) == 0) continue;
        // What main called is where the program's own work starts; a hot build's main body is
        // sn_user_main.
        if (strcmp(names[count], "main") == 0 || strcmp(names[count], "sn_user_main") == 0) count = 0;
        else count++;
    }
    out[0] = 0;
    for (int i = 0; i < count; i++)
    {
        if (count > 4 && i == 3)
        {
            strncat(out, " > ... > ", size - strlen(out) - 1);
            strncat(out, names[count - 1], size - strlen(out) - 1);
            break;
        }
        if (i > 0) strncat(out, " > ", size - strlen(out) - 1);
        strncat(out, names[i], size - strlen(out) - 1);
    }
}

#ifdef _WIN32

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

// Sends a crash on the main thread in the program's own code, while main runs, back to the C main.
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
    uintptr_t pc = (uintptr_t)e->ContextRecord->Rip;
    if (!sn_hot_takes_crash(pc)) return EXCEPTION_CONTINUE_SEARCH;
    char detail[128] = "";
    if (e->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && e->ExceptionRecord->NumberParameters >= 2)
        snprintf(detail, sizeof detail, " %s address 0x%llx",
            e->ExceptionRecord->ExceptionInformation[0] == 1 ? "writing" : "reading",
            (unsigned long long)e->ExceptionRecord->ExceptionInformation[1]);
    sn_hot_crash_was(what, detail, pc);
    sn_hot_stack_overflow = e->ExceptionRecord->ExceptionCode == EXCEPTION_STACK_OVERFLOW;
    sn_hot_back_to_main(e->ContextRecord);
    return EXCEPTION_CONTINUE_EXECUTION;
}

// Sends a panic on the main thread while main runs back to the C main. Elsewhere, the panic ends
// the program.
void sn_hot_panicked(void)
{
    if (sn_hot_state != 1 || !sn_hot_guarded || sn_hot_busy || sn_hot_thread() != sn_hot_main_thread) return;
    snprintf(sn_hot_crash_text, sizeof sn_hot_crash_text, "a panic");
    sn_hot_stack_overflow = 0;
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

static void sn_hot_after_crash(void)
{
    if (sn_hot_stack_overflow) _resetstkoflw();
}

// Returns true if `size` bytes at `at` are memory the program may read.
static int sn_hot_readable(uintptr_t at, size_t size)
{
    MEMORY_BASIC_INFORMATION m;
    if (!VirtualQuery((const void *)at, &m, sizeof m) || m.State != MEM_COMMIT) return 0;
    if (m.Protect & (PAGE_GUARD | PAGE_NOACCESS)) return 0;
    return at + size <= (uintptr_t)m.BaseAddress + m.RegionSize;
}

// Writes into `out` where the main thread is: the functions it is in, found by unwinding its stack
// while it is held still, through the unwind data the program, its patches and the system's DLLs
// register, as a debugger walks it.
static void sn_hot_main_chain(HANDLE main, char *out, size_t size)
{
    out[0] = 0;
    uintptr_t pcs[64];
    int n = 0;
    CONTEXT c;
    memset(&c, 0, sizeof c);
    c.ContextFlags = CONTEXT_FULL;
    if (SuspendThread(main) == (DWORD)-1) return;
    if (GetThreadContext(main, &c))
    {
        while (n < 64 && c.Rip && sn_hot_readable((uintptr_t)c.Rsp, 8))
        {
            pcs[n++] = (uintptr_t)c.Rip;
            DWORD64 image = 0;
            PRUNTIME_FUNCTION function = RtlLookupFunctionEntry(c.Rip, &image, 0);
            if (!function)
            {
                // A leaf function, which moves no registers: its return address is on top.
                c.Rip = *(const DWORD64 *)c.Rsp;
                c.Rsp += 8;
                continue;
            }
            void *handler_data = 0;
            DWORD64 frame = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, c.Rip, function, &c, &handler_data, &frame, 0);
        }
    }
    ResumeThread(main);
    sn_hot_chain_text(pcs, n, out, size);
}

// Runs the watchdog. When new code keeps the main thread from every hot point for three seconds, as
// a loop that never ends does, and the thread is in the program's own code, it is pointed back at
// the C main as a crash would be, and the program pauses. Only the first few seconds after a patch
// are watched, so a long job the program does later is left alone.
static DWORD WINAPI sn_hot_watchdog(void *unused)
{
    (void)unused;
    DWORD access = THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_SET_CONTEXT;
    HANDLE main = OpenThread(access, FALSE, (DWORD)sn_hot_main_thread);
    if (!main) return 0;
    long long seen = -1;
    int still = 0;
    long long beat = -1;
    double beat_at = sn_hot_clock_ms();
    int stalled = 0;
    for (;;)
    {
        Sleep(250);
        long long now = sn_hot_points;
        // A frame that takes long, noted for the session.
        double clock = sn_hot_clock_ms();
        if (now != beat || !sn_hot_guarded || sn_hot_busy)
        {
            if (stalled) sn_hot_note_stall(now, 0, "");
            stalled = 0;
            beat = now;
            beat_at = clock;
        }
        else if (clock - beat_at >= 1000.0)
        {
            char where[512];
            sn_hot_main_chain(main, where, sizeof where);
            sn_hot_note_stall(now, (int)(clock - beat_at), where);
            stalled = 1;
        }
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
            sn_hot_crash_was("a loop that does not end", "", (uintptr_t)c.Rip);
            strncat(sn_hot_crash_text, ": 3 s without a frame", sizeof sn_hot_crash_text - strlen(sn_hot_crash_text) - 1);
            sn_hot_stack_overflow = 0;
            sn_hot_back_to_main(&c);
            SetThreadContext(main, &c);
            sn_hot_watch_until = 0;
        }
        ResumeThread(main);
        still = 0;
    }
}

// Takes crashes back to main and starts the watchdog.
static void sn_hot_guard(void)
{
    AddVectoredExceptionHandler(0, sn_hot_exception);
    HANDLE watchdog = CreateThread(0, 64 * 1024, sn_hot_watchdog, 0, 0, 0);
    if (watchdog) CloseHandle(watchdog);
}

#else

// On Linux a crash is a signal, taken on a stack of its own so a stack overflow can be too, and
// with SA_NODEFER so it stays open once the handler leaves for the C main with longjmp. The
// watchdog stops a loop that does not end with SIGUSR2.
static pthread_t sn_hot_main_pthread;

static void sn_hot_signal(int sig, siginfo_t *info, void *context)
{
    ucontext_t *uc = (ucontext_t *)context;
    uintptr_t pc = (uintptr_t)uc->uc_mcontext.gregs[REG_RIP];
    if (!sn_hot_takes_crash(pc))
    {
        if (sig == SIGUSR2) return;
        // Not one main's frame loop can take: the program ends as any other does.
        signal(sig, SIG_DFL);
        return;
    }
    char detail[128] = "";
    const char *what = "a crash";
    switch (sig)
    {
    case SIGSEGV:
    case SIGBUS:
        what = "an access violation";
        snprintf(detail, sizeof detail, " %s address 0x%llx", uc->uc_mcontext.gregs[REG_ERR] & 2 ? "writing" : "reading",
            (unsigned long long)(uintptr_t)info->si_addr);
        break;
    case SIGFPE: what = "an integer division by zero"; break;
    case SIGILL: case SIGTRAP: what = "a trap"; break;
    case SIGUSR2: what = "a loop that does not end"; break;
    }
    sn_hot_crash_was(what, detail, pc);
    if (sig == SIGUSR2)
    {
        strncat(sn_hot_crash_text, ": 3 s without a frame", sizeof sn_hot_crash_text - strlen(sn_hot_crash_text) - 1);
        sn_hot_watch_until = 0;
    }
    longjmp(sn_hot_crash_point, 1);
}

void sn_hot_panicked(void)
{
    if (sn_hot_state != 1 || !sn_hot_guarded || sn_hot_busy || sn_hot_thread() != sn_hot_main_thread) return;
    snprintf(sn_hot_crash_text, sizeof sn_hot_crash_text, "a panic");
    fflush(stderr);
    longjmp(sn_hot_crash_point, 1);
}

// Has SDL handle the program's window events, when it has SDL loaded, so a paused game's window
// still answers.
static void sn_hot_pump(void)
{
    static void (*pump)(void);
    static int looked;
    if (!looked)
    {
        pump = (void (*)(void))dlsym(RTLD_DEFAULT, "SDL_PumpEvents");
        looked = 1;
    }
    if (pump) pump();
}

static void sn_hot_after_crash(void) {}

static void *sn_hot_watchdog(void *unused)
{
    (void)unused;
    long long seen = -1;
    int still = 0;
    long long beat = -1;
    double beat_at = sn_hot_clock_ms();
    int stalled = 0;
    for (;;)
    {
        sn_hot_sleep_ms(250);
        long long now = sn_hot_points;
        // A frame that takes long, noted for the session. Linux cannot hold the main thread still to
        // read where it is.
        double clock = sn_hot_clock_ms();
        if (now != beat || !sn_hot_guarded || sn_hot_busy)
        {
            if (stalled) sn_hot_note_stall(now, 0, "");
            stalled = 0;
            beat = now;
            beat_at = clock;
        }
        else if (clock - beat_at >= 1000.0)
        {
            sn_hot_note_stall(now, (int)(clock - beat_at), "");
            stalled = 1;
        }
        if (now != seen || !sn_hot_guarded || sn_hot_busy || now >= sn_hot_watch_until)
        {
            seen = now;
            still = 0;
            continue;
        }
        still += 250;
        if (still < 3000) continue;
        // The main thread's handler leaves for the C main when it is in the program's own code.
        pthread_kill(sn_hot_main_pthread, SIGUSR2);
        still = 0;
    }
    return 0;
}

static void sn_hot_guard(void)
{
    sn_hot_main_pthread = pthread_self();
    stack_t alternate;
    alternate.ss_sp = malloc(256 * 1024);
    alternate.ss_size = 256 * 1024;
    alternate.ss_flags = 0;
    if (alternate.ss_sp) sigaltstack(&alternate, 0);
    struct sigaction action;
    memset(&action, 0, sizeof action);
    action.sa_sigaction = sn_hot_signal;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
    sigemptyset(&action.sa_mask);
    int signals[] = { SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGTRAP, SIGUSR2 };
    for (int i = 0; i < 6; i++)
        sigaction(signals[i], &action, 0);
    pthread_t watchdog;
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&attributes, 64 * 1024);
    pthread_create(&watchdog, &attributes, sn_hot_watchdog, 0);
    pthread_attr_destroy(&attributes);
}

#endif

// Called by the C main when main crashed or panicked: reports it, then waits until a change comes
// in, a reset is asked for, or going on is (snailc hot resume). main then goes on at the loop it
// was in, with the values it had.
void sn_hot_crashed(void)
{
    sn_hot_guarded = 0;
    sn_hot_after_crash();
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
        sn_hot_sleep_ms(15);
    }
}

// Called first in the C main, before the globals get their starting values. Under a session
// (SNAIL_HOT names its folder) it reads the program's names, notes the roots with their starting
// values, and takes crashes back to main; a program started without one takes no patches.
void sn_hot_begin(void (*reinit)(void))
{
    sn_hot_reinit_fn = reinit;
    sn_hot_resetters = sn_hot_base_resetters;
    sn_hot_main_thread = sn_hot_thread();
    sn_hot_state = 2;
    const char *dir = getenv("SNAIL_HOT");
    if (!dir || !*dir) return;
    snprintf(sn_hot_list, sizeof sn_hot_list, "%s/patches.txt", dir);
    snprintf(sn_hot_log, sizeof sn_hot_log, "%s/applied.txt", dir);
    snprintf(sn_hot_busy_file, sizeof sn_hot_busy_file, "%s/busy.txt", dir);
    char error[512];
    if (!sn_hot_read_names(error, sizeof error))
    {
        sn_hot_report(0, error);
        return;
    }
    // The build's own roots: its globals and main's locals (compiler/src/emit/hot_types.snail).
    for (const sn_hot_root *r = sn_hot_base_roots; r->name; r++)
        sn_hot_add_root(r, 0);
    sn_hot_guard();
    sn_hot_report(0, "ready");
    sn_hot_state = 1;
}

#else

jmp_buf sn_hot_crash_point;
volatile int sn_hot_guarded;
int sn_hot_main_now;
void sn_hot_point(void) {}
int sn_hot_changes(void) { return 0; }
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
