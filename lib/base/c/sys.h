// Operating-system interface of lib/base: whole-file I/O, folder listings, paths, file times, the
// environment, child processes with captured output, the wall clock, secure random bytes, a
// non-local exit for failed checks, a sampling profiler, hardware SHA-256 and the hooks that add
// to the runtime's crash reports. lib/base's files bind to it with `extern fn`.
//
// The platform code is in sys_windows.h (Win32) and sys_posix.h (Linux), which define the same
// functions with the same behavior. _WIN32 selects one when clang compiles the generated C, so
// the C that snailc generates is the same on every platform. snc_os() tells the Snail code which
// platform it runs on; it is a constant, so clang removes the branches for the other platforms.
//
// It is C because parts of it cannot be written in Snail, which has no inline assembly and no
// per-function target attributes: snc_save and snc_restore are naked assembly functions, and
// snc_sha256_blocks enables the SHA instructions for itself alone. The rest of the platform code
// is here too, so the Snail code needs no platform types or declarations.
//
// Every function is static. A split build includes this header in every translation unit, each
// with its own copy of the static state (snc_depth, snc_spawning, the profiler's buffers); snailc
// calls every extern through one wrapper in sn_data.c, so all calls reach the same copy.
#pragma once
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include "sys_windows.h"
#else
#include "sys_posix.h"
#endif

// 0 on Windows, 1 on Linux.
static int snc_os(void)
{
#ifdef _WIN32
    return 0;
#else
    return 1;
#endif
}

// ---- SHA-256 with the SHA extensions -----------------------------------------------------------
// base/sha256.snail uses these when snc_has_sha reports support, and its own portable code
// otherwise.

#include <immintrin.h>

static int snc_sha_checked, snc_sha_present;

// Runs CPUID for `leaf` and `subleaf` and stores EAX, EBX, ECX and EDX in `regs`. It is written
// with inline assembly because <cpuid.h> defines __cpuid as a macro, which breaks the function of
// that name that clang's <intrin.h> declares, and the Windows headers SDL reads include <intrin.h>.
static void snc_cpuid(unsigned int leaf, unsigned int subleaf, unsigned int regs[4])
{
    __asm__("cpuid" : "=a"(regs[0]), "=b"(regs[1]), "=c"(regs[2]), "=d"(regs[3]) : "a"(leaf), "c"(subleaf));
}

// Returns true if the CPU has the SHA extensions (CPUID.7.0:EBX bit 29) and the SSSE3 and SSE4.1
// instructions used alongside them (CPUID.1:ECX bits 9 and 19). The result is cached.
static int snc_has_sha(void)
{
    if (!snc_sha_checked)
    {
        unsigned int regs[4];
        snc_cpuid(0, 0, regs);
        unsigned int highest_leaf = regs[0];
        int ok = 0;
        if (highest_leaf >= 1)
        {
            snc_cpuid(1, 0, regs);
            ok = (regs[2] & (1u << 9)) && (regs[2] & (1u << 19));
        }
        if (ok && highest_leaf >= 7)
        {
            snc_cpuid(7, 0, regs);
            snc_sha_present = (regs[1] >> 29) & 1;
        }
        snc_sha_checked = 1;
    }
    return snc_sha_present;
}

// SHA-256 round constants (FIPS 180-4).
static const unsigned int snc_sha_k[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

// Runs blocks consecutive 64-byte blocks of data through the eight-word state, in place. The
// target attribute enables SHA, SSSE3 and SSE4.1 for this function alone; callers check
// snc_has_sha first. The SHA instructions hold the state as ABEF and CDGH, so it is shuffled into
// that form on entry and back on exit.
//
// Rounds go in groups of four, each consuming one vector of four message words. The first four
// vectors are the block's sixteen words; each later one is derived from the four before it:
// W[g] = msg2(msg1(W[g-4], W[g-3]) + (W[g-2..g-1] shifted by one word), W[g-1]).
__attribute__((target("sha,ssse3,sse4.1"))) static void snc_sha256_blocks(unsigned int *state,
    const unsigned char *data, long long blocks)
{
    // Reverses the bytes of each 32-bit word, since message words are big-endian.
    const __m128i mask = _mm_set_epi64x(0x0c0d0e0f08090a0bULL, 0x0405060700010203ULL);
    __m128i tmp = _mm_loadu_si128((const __m128i *)&state[0]);
    __m128i state1 = _mm_loadu_si128((const __m128i *)&state[4]);
    tmp = _mm_shuffle_epi32(tmp, 0xB1);                 // CDAB
    state1 = _mm_shuffle_epi32(state1, 0x1B);           // EFGH
    __m128i state0 = _mm_alignr_epi8(tmp, state1, 8);   // ABEF
    state1 = _mm_blend_epi16(state1, tmp, 0xF0);        // CDGH
    while (blocks-- > 0)
    {
        __m128i abef = state0, cdgh = state1;
        __m128i w[4];
        for (int g = 0; g < 4; g++)
            w[g] = _mm_shuffle_epi8(_mm_loadu_si128((const __m128i *)(data + 16 * g)), mask);
        for (int g = 0; g < 16; g++)
        {
            if (g >= 4)
            {
                __m128i t = _mm_sha256msg1_epu32(w[g & 3], w[(g + 1) & 3]);
                t = _mm_add_epi32(t, _mm_alignr_epi8(w[(g + 3) & 3], w[(g + 2) & 3], 4));
                w[g & 3] = _mm_sha256msg2_epu32(t, w[(g + 3) & 3]);
            }

            // Each sha256rnds2 performs two rounds with the low two words of msg; the shuffle
            // moves the high two words down for the next two.
            __m128i msg = _mm_add_epi32(w[g & 3], _mm_loadu_si128((const __m128i *)&snc_sha_k[4 * g]));
            state1 = _mm_sha256rnds2_epu32(state1, state0, msg);
            msg = _mm_shuffle_epi32(msg, 0x0E);
            state0 = _mm_sha256rnds2_epu32(state0, state1, msg);
        }
        state0 = _mm_add_epi32(state0, abef);
        state1 = _mm_add_epi32(state1, cdgh);
        data += 64;
    }
    tmp = _mm_shuffle_epi32(state0, 0x1B);              // FEBA
    state1 = _mm_shuffle_epi32(state1, 0xB1);           // DCHG
    state0 = _mm_blend_epi16(tmp, state1, 0xF0);        // DCBA
    state1 = _mm_alignr_epi8(state1, tmp, 8);           // HGFE
    _mm_storeu_si128((__m128i *)&state[0], state0);
    _mm_storeu_si128((__m128i *)&state[4], state1);
}

// ---- Non-local exit from a failed check --------------------------------------------------------
// snc_try runs a function and catches an snc_throw from anywhere inside it; base/error.snail uses
// it so that fail() abandons the current job instead of exiting. snc_save and snc_restore, the
// interface's own setjmp and longjmp, are in the platform files, since the registers they save
// are the ones the platform's calling convention makes callee-saved.

// The jump buffers of the active snc_try calls, innermost last. They are process-wide, not per
// thread, so only one thread at a time may use snc_try and snc_throw.
static snc_jump snc_jumps[256];
static int snc_depth;

// Runs fn(env) and returns 0 when it returned, or 1 when it failed through snc_throw. noinline
// keeps the returns_twice call to snc_save inside this function's own frame. Nesting is limited
// to 256.
static __attribute__((noinline)) int snc_try(void (*fn)(void *), void *env)
{
    if (snc_depth >= 256)
    {
        fprintf(stderr, "snailc: tries nest too deeply\n");
        exit(3);
    }
    if (snc_save(&snc_jumps[snc_depth++]) == 0)
    {
        fn(env);
        snc_depth--;
        return 0;
    }
    snc_depth--;
    return 1;
}

// snc_throw is valid only while snc_trying() is nonzero.
static int snc_trying(void) { return snc_depth > 0; }
static void snc_throw(void) { snc_restore(&snc_jumps[snc_depth - 1]); }

// ---- Crash reports -----------------------------------------------------------------------------
// The runtime's crash report (runtime/snail.h, Crash reports) calls the hooks SN_CRASH_NOTE and
// SN_CRASH_PATH, defined below, to name what the program was doing, as base/sys's `crash_place`
// says, and to put the report in the folder that `set_crash_folder` names. They run in the crash
// handler, so they read only what was set before the crash and keep their buffers on the stack.

// A `str`: the runtime's type is declared after this header.
typedef struct snc_text { const char *ptr; long long len; } snc_text;

// base/sys's CrashPlace, field for field.
typedef struct snc_crash_place { snc_text doing, file, name; int line; } snc_crash_place;

static const snc_crash_place *snc_crash_watched;
static char snc_crash_folder_path[1024];
static int snc_crash_keep;

// Remembers the program's `crash_place`, which a crash reads as it is then.
static void snc_crash_watch(const void *place) { snc_crash_watched = (const snc_crash_place *)place; }

// Sends crash reports to the folder `path` (UTF-8), keeping the newest `keep` there. An empty or
// over-long path puts them back beside the executable.
static void snc_crash_folder(const char *path, int len, int keep)
{
    snc_crash_folder_path[0] = 0;
    if (len <= 0 || len >= (int)sizeof snc_crash_folder_path) return;
    memcpy(snc_crash_folder_path, path, (size_t)len);
    snc_crash_folder_path[len] = 0;
    snc_crash_keep = keep < 1 ? 1 : keep;
}

// Returns the length of a text of `crash_place` to print: at most 400 bytes, so a field that was
// half written when the crash came cannot run the line away.
static int snc_crash_length(snc_text text)
{
    return !text.ptr || text.len <= 0 ? 0 : text.len > 400 ? 400 : (int)text.len;
}

// SN_CRASH_NOTE: writes "while checking main.snail:12 in update" from `crash_place` to `out` and
// returns its length, or 0 if the program is doing nothing it named.
static int snc_crash_note(char *out, int size)
{
    const snc_crash_place *place = snc_crash_watched;
    if (!place || size < 64) return 0;
    int doing = snc_crash_length(place->doing), file = snc_crash_length(place->file);
    int name = snc_crash_length(place->name);
    if (!doing) return 0;
    int n = snprintf(out, (size_t)size, "while %.*s", doing, place->doing.ptr);
    if (file && n < size && place->line > 0)
        n += snprintf(out + n, (size_t)(size - n), " %.*s:%d", file, place->file.ptr, place->line);
    else if (file && n < size)
        n += snprintf(out + n, (size_t)(size - n), " %.*s", file, place->file.ptr);
    if (name && n < size)
        n += snprintf(out + n, (size_t)(size - n), " in %.*s", name, place->name.ptr);
    return n < size ? n : size - 1;
}

// SN_CRASH_PATH: writes the path of the report named `name`, without its extension, in the folder
// of `set_crash_folder` and returns 1, after making the folder and deleting its oldest reports so
// that `keep` remain with the new one. Returns 0 for the place beside the executable: no folder was
// named, or it cannot be made.
static int snc_crash_path(char *out, int size, const char *name)
{
    if (!snc_crash_folder_path[0] || size < 64) return 0;
    if (!snc_crash_dir(snc_crash_folder_path, snc_crash_keep, out, size - 64)) return 0;
    size_t n = strlen(out);
    snprintf(out + n, (size_t)size - n, "%c%s", snc_os() == 0 ? '\\' : '/', name);
    return 1;
}

#define SN_CRASH_NOTE snc_crash_note
#define SN_CRASH_PATH snc_crash_path
