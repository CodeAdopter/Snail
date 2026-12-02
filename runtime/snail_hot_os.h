// The hot runtime's view of the operating system (docs/hot.md), so that the rest of it reads the
// same on Windows and Linux: a spin lock's pause, aligned memory, time, a file's write time, the
// current thread, memory for code within reach of the program's image, writing to code, and the
// names the libraries the program loaded define. snailc puts this file after
// runtime/snail_hot_types.h in a hot build's sn_hot.c, before any system header.

#if defined(_WIN32) || defined(__linux__)
#define SN_HOT_OS 1
#endif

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

#define SN_HOT_PATH_MAX MAX_PATH
#define sn_hot_strdup _strdup

static void sn_hot_pause(void) { YieldProcessor(); }
static void *sn_hot_aligned(size_t size) { return _aligned_malloc(size, 64); }
static void sn_hot_aligned_free(void *p) { _aligned_free(p); }
static void sn_hot_sleep_ms(int ms) { Sleep((DWORD)ms); }
static uint64_t sn_hot_thread(void) { return GetCurrentThreadId(); }

static double sn_hot_clock_ms(void)
{
    LARGE_INTEGER t, hz;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&hz);
    return (double)t.QuadPart * 1000.0 / (double)hz.QuadPart;
}

// Returns the file's last write time, or 0 if it cannot be read.
static uint64_t sn_hot_file_time(const char *path)
{
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &a)) return 0;
    return (uint64_t)a.ftLastWriteTime.dwHighDateTime << 32 | a.ftLastWriteTime.dwLowDateTime;
}

static void sn_hot_image(uintptr_t *at, uintptr_t *end)
{
    unsigned char *image = (unsigned char *)GetModuleHandleA(0);
    uint32_t nt;
    memcpy(&nt, image + 0x3C, 4);
    uint32_t size;
    memcpy(&size, image + nt + 24 + 56, 4);
    *at = (uintptr_t)image;
    *end = (uintptr_t)image + size;
}

static unsigned char *sn_hot_reserve_at(uintptr_t at, size_t size)
{
    return (unsigned char *)VirtualAlloc((void *)at, size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
}

// Lets the code at [at, at + size) be written, or makes it code again.
static void sn_hot_code_writable(void *at, size_t size, int writable)
{
    DWORD old;
    VirtualProtect(at, size, writable ? PAGE_EXECUTE_READWRITE : PAGE_EXECUTE_READ, &old);
}

static void sn_hot_flush_code(void *at, size_t size) { FlushInstructionCache(GetCurrentProcess(), at, size); }

// Finds a name that no Snail file defines, such as a C library or SDL function, in the first loaded
// DLL that exports it.
static void *sn_hot_library_symbol(const char *name)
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

#elif defined(__linux__)

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <dlfcn.h>
#include <elf.h>
#include <errno.h>
#include <link.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>

#define SN_HOT_PATH_MAX 4096
#define sn_hot_strdup strdup

static void sn_hot_pause(void) { __builtin_ia32_pause(); }
static void *sn_hot_aligned(size_t size) { return aligned_alloc(64, (size + 63) & ~(size_t)63); }
static void sn_hot_aligned_free(void *p) { free(p); }
static uint64_t sn_hot_thread(void) { return (uint64_t)syscall(SYS_gettid); }

static void sn_hot_sleep_ms(int ms)
{
    struct timespec t = { ms / 1000, (long)(ms % 1000) * 1000000L };
    nanosleep(&t, 0);
}

static double sn_hot_clock_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1e6;
}

static uint64_t sn_hot_file_time(const char *path)
{
    struct stat s;
    if (stat(path, &s) != 0) return 0;
    return (uint64_t)s.st_mtim.tv_sec * 1000000000ull + (uint64_t)s.st_mtim.tv_nsec;
}

// The program's image: where its loaded segments begin and end, and how far it was moved from
// the addresses its symbol table gives (a position-independent executable's base).
static uintptr_t sn_hot_image_at, sn_hot_image_end, sn_hot_image_bias;

static int sn_hot_image_of(struct dl_phdr_info *info, size_t size, void *data)
{
    (void)size;
    (void)data;
    // The first object listed is the program itself.
    uintptr_t lo = UINTPTR_MAX, hi = 0;
    for (int i = 0; i < info->dlpi_phnum; i++)
    {
        const ElfW(Phdr) *p = &info->dlpi_phdr[i];
        if (p->p_type != PT_LOAD) continue;
        uintptr_t a = info->dlpi_addr + p->p_vaddr;
        if (a < lo) lo = a;
        if (a + p->p_memsz > hi) hi = a + p->p_memsz;
    }
    sn_hot_image_at = lo;
    sn_hot_image_end = hi;
    sn_hot_image_bias = info->dlpi_addr;
    return 1;
}

static void sn_hot_image(uintptr_t *at, uintptr_t *end)
{
    if (!sn_hot_image_end) dl_iterate_phdr(sn_hot_image_of, 0);
    *at = sn_hot_image_at;
    *end = sn_hot_image_end;
}

static unsigned char *sn_hot_reserve_at(uintptr_t at, size_t size)
{
    void *p = mmap((void *)at, size, PROT_READ | PROT_WRITE | PROT_EXEC,
        MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (p == MAP_FAILED) return 0;
    if ((uintptr_t)p != at)
    {
        // a kernel that does not know MAP_FIXED_NOREPLACE took it as a hint
        munmap(p, size);
        return 0;
    }
    return (unsigned char *)p;
}

static void sn_hot_code_writable(void *at, size_t size, int writable)
{
    uintptr_t page = (uintptr_t)sysconf(_SC_PAGESIZE);
    uintptr_t from = (uintptr_t)at & ~(page - 1);
    uintptr_t to = ((uintptr_t)at + size + page - 1) & ~(page - 1);
    mprotect((void *)from, to - from, PROT_READ | PROT_EXEC | (writable ? PROT_WRITE : 0));
}

static void sn_hot_flush_code(void *at, size_t size)
{
    __builtin___clear_cache((char *)at, (char *)at + size);
}

static void *sn_hot_library_symbol(const char *name) { return dlsym(RTLD_DEFAULT, name); }

#endif

#ifdef SN_HOT_OS

// Memory for size bytes, readable, writable and runnable, within reach of 32-bit offsets from the
// program's image: the nearest free place below or above it.
static unsigned char *sn_hot_near(size_t size)
{
    uintptr_t image, image_end;
    sn_hot_image(&image, &image_end);
    size = (size + 0xFFFF) & ~(size_t)0xFFFF;
    for (uint64_t d = 0x10000; d < 0x50000000; d += 0x10000)
    {
        uintptr_t below = (image - d - size) & ~(uintptr_t)0xFFFF;
        unsigned char *p = sn_hot_reserve_at(below, size);
        if (p) return p;
        uintptr_t above = (image_end + d + 0xFFFF) & ~(uintptr_t)0xFFFF;
        p = sn_hot_reserve_at(above, size);
        if (p) return p;
    }
    return 0;
}

// Returns true if `pc` is in the program's own image.
static int sn_hot_in_image(uintptr_t pc)
{
    uintptr_t image, image_end;
    sn_hot_image(&image, &image_end);
    return pc >= image && pc < image_end;
}

#endif
