// The POSIX (Linux) implementation of sys.h's platform functions, over open/read/write, opendir,
// posix_spawnp and pthreads. It defines the same snc_ functions as sys_windows.h, with the same
// behavior. Paths are UTF-8 bytes on both sides of the interface, so nothing is converted; each
// path is copied once to add the zero terminator the C library needs.
//
// Where Windows behavior is part of the contract, this file reproduces it: a move fails when the
// destination exists, a copy keeps the source's write time, an empty environment variable reads
// as unset, folder listings are sorted in NTFS order (see snc_entry_order), and a command line is
// split into arguments by the rules base/process.snail quotes for (CommandLineToArgvW).
#pragma once
#include <dirent.h>
#include <stdint.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/inotify.h>
#endif

extern char **environ;

// Returns a malloc'd, zero-terminated copy of `len` bytes. The caller frees it.
static char *snc_z(const char *text, int len)
{
    char *z = (char *)malloc((size_t)(len > 0 ? len : 0) + 1);
    if (len > 0) memcpy(z, text, (size_t)len);
    z[len > 0 ? len : 0] = 0;
    return z;
}

// Returns a write time as 100 ns ticks since 0001-01-01 UTC, the unit sys_windows.h reports.
// 621355968000000000 ticks lie between 0001-01-01 and 1970-01-01.
static int64_t snc_ticks(const struct timespec *t)
{
    return (int64_t)t->tv_sec * 10000000LL + (int64_t)t->tv_nsec / 100 + 621355968000000000LL;
}

// ---- Files -------------------------------------------------------------------------------------

// Reads a whole file into a malloc'd buffer followed by 16 zero bytes, so a reader may look a few
// bytes past the end without a bounds check. NULL when the file cannot be opened or is a folder,
// which CreateFileW also refuses. The file is read in chunks of at most 1 GB; a read error ends
// the loop early and the bytes read so far are returned.
static unsigned char *snc_read_file(const char *path, int len, int64_t *size)
{
    char *z = snc_z(path, len);
    int fd = open(z, O_RDONLY | O_CLOEXEC);
    free(z);
    if (fd < 0) return NULL;
    struct stat st;
    if (fstat(fd, &st) != 0 || S_ISDIR(st.st_mode))
    {
        close(fd);
        return NULL;
    }
    int64_t n = (int64_t)st.st_size;
    unsigned char *data = (unsigned char *)malloc((size_t)n + 16);
    int64_t got = 0;
    while (got < n)
    {
        size_t chunk = n - got > (1 << 30) ? (size_t)(1 << 30) : (size_t)(n - got);
        ssize_t r = read(fd, data + got, chunk);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        got += r;
    }
    close(fd);
    memset(data + got, 0, 16);
    *size = got;
    return data;
}

// Writes all size bytes of data to fd in chunks of at most 1 GB, retrying short and interrupted
// writes. 1 on success, 0 on failure.
static int snc_write_all(int fd, const unsigned char *data, int64_t size)
{
    int64_t done = 0;
    while (done < size)
    {
        size_t chunk = size - done > (1 << 30) ? (size_t)(1 << 30) : (size_t)(size - done);
        ssize_t w = write(fd, data + done, chunk);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return 0;
        done += w;
    }
    return 1;
}

// Creates or truncates the file and writes size bytes. 1 on success, 0 on failure; a failed write
// may leave the file partly written.
static int snc_write_file(const char *path, int len, const unsigned char *data, int64_t size)
{
    char *z = snc_z(path, len);
    int fd = open(z, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    free(z);
    if (fd < 0) return 0;
    int ok = snc_write_all(fd, data, size);
    if (close(fd) != 0) ok = 0;
    return ok;
}

// 0 when nothing is at path, 1 for a file, 2 for a folder. Symbolic links are followed.
static int snc_kind(const char *path, int len)
{
    char *z = snc_z(path, len);
    struct stat st;
    int ok = stat(z, &st) == 0;
    free(z);
    if (!ok) return 0;
    return S_ISDIR(st.st_mode) ? 2 : 1;
}

// Reads a file's size and last write time, as sys_windows.h reports them. Returns 0 if nothing is
// at `path`, 1 for a file, 2 for a folder, whose size is 0. base/sys.snail takes file stamps from
// either this function or snc_list_dir, so both must report identical values.
static int snc_stat(const char *path, int len, int64_t *size, int64_t *ticks)
{
    char *z = snc_z(path, len);
    struct stat st;
    int ok = stat(z, &st) == 0;
    free(z);
    if (!ok)
    {
        *size = 0;
        *ticks = 0;
        return 0;
    }
    int dir = S_ISDIR(st.st_mode);
    *size = dir ? 0 : (int64_t)st.st_size;
    *ticks = snc_ticks(&st.st_mtim);
    return dir ? 2 : 1;
}

// Writes the absolute form of `path`, as GetFullPathNameW makes it: relative paths are resolved
// against the current folder, "." and ".." components are applied (".." stops at the root), runs of
// '/' become one, and a trailing '/' is kept. Symbolic links are not resolved and nothing need
// exist. Returns the length written to out, or -1 on failure or when the result does not fit in cap
// or 4096 bytes.
static int snc_full_path(const char *path, int len, char *out, int cap)
{
    if (len <= 0) return -1;
    char cwd[4096];
    int base = 0;
    if (path[0] != '/')
    {
        if (!getcwd(cwd, sizeof cwd)) return -1;
        base = (int)strlen(cwd);
    }
    int total = base + 1 + len;
    char *joined = (char *)malloc((size_t)total + 1);
    if (base) memcpy(joined, cwd, (size_t)base);
    joined[base] = '/';
    memcpy(joined + base + 1, path, (size_t)len);
    joined[total] = 0;

    // result holds "/" and the kept components. starts[] records the length of result before each
    // component and the '/' preceding it were appended, so ".." can drop the last one.
    char result[4096];
    int starts[2048], depth = 0, n = 0;
    result[n++] = '/';
    int i = 0;
    while (i < total)
    {
        while (i < total && joined[i] == '/') i++;
        int start = i;
        while (i < total && joined[i] != '/') i++;
        int part = i - start;
        if (part == 0 || (part == 1 && joined[start] == '.')) continue;
        if (part == 2 && joined[start] == '.' && joined[start + 1] == '.')
        {
            if (depth > 0) n = starts[--depth];
            continue;
        }
        if (n + part + 1 >= (int)sizeof result || depth >= 2048)
        {
            free(joined);
            return -1;
        }
        if (n > 1) result[n++] = '/';
        starts[depth++] = n > 1 ? n - 1 : 1;
        memcpy(result + n, joined + start, (size_t)part);
        n += part;
    }
    // A trailing '/' other than the root is dropped, then restored when path ends with '/'.
    while (n > 1 && result[n - 1] == '/') n--;
    if (path[len - 1] == '/' && n > 1) result[n++] = '/';
    free(joined);
    if (n > cap) return -1;
    memcpy(out, result, (size_t)n);
    return n;
}

// snc_make_dir, snc_delete_file and snc_remove_dir return nonzero on success, as Win32 does.
static int snc_make_dir(const char *path, int len)
{
    char *z = snc_z(path, len);
    int ok = mkdir(z, 0777) == 0;
    free(z);
    return ok;
}

static int snc_delete_file(const char *path, int len)
{
    char *z = snc_z(path, len);
    int ok = unlink(z) == 0;
    free(z);
    return ok;
}

static int snc_remove_dir(const char *path, int len)
{
    char *z = snc_z(path, len);
    int ok = rmdir(z) == 0;
    free(z);
    return ok;
}

// Nonzero when moved. Fails when the destination exists, as MoveFileExW without
// MOVEFILE_REPLACE_EXISTING does (rename would replace it).
static int snc_move_file(const char *from, int from_len, const char *to, int to_len)
{
    char *a = snc_z(from, from_len), *b = snc_z(to, to_len);
    struct stat st;
    int ok = lstat(b, &st) != 0 && rename(a, b) == 0;
    free(a);
    free(b);
    return ok;
}

// Nonzero when copied; an existing destination is overwritten. As CopyFileW does, the copy gets
// the source's permissions and last write time, so an unchanged file keeps its stamp.
// Makes `to` another name of the file `from` (a hard link), on the same file system. 1 on
// success; 0 if `to` exists, the file systems differ or they have no hard links.
static int snc_link_file(const char *from, int from_len, const char *to, int to_len)
{
    char *a = snc_z(from, from_len), *b = snc_z(to, to_len);
    int ok = link(a, b) == 0;
    free(a);
    free(b);
    return ok;
}

static int snc_copy_file(const char *from, int from_len, const char *to, int to_len)
{
    char *a = snc_z(from, from_len), *b = snc_z(to, to_len);
    int in = open(a, O_RDONLY | O_CLOEXEC);
    struct stat st;
    int ok = in >= 0 && fstat(in, &st) == 0 && !S_ISDIR(st.st_mode);
    int out = ok ? open(b, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, st.st_mode & 0777) : -1;
    ok = ok && out >= 0;
    if (ok)
    {
        unsigned char *buffer = (unsigned char *)malloc(1 << 20);
        for (;;)
        {
            ssize_t r = read(in, buffer, 1 << 20);
            if (r < 0 && errno == EINTR) continue;
            if (r < 0) ok = 0;
            if (r <= 0) break;
            if (!snc_write_all(out, buffer, r))
            {
                ok = 0;
                break;
            }
        }
        free(buffer);
        fchmod(out, st.st_mode & 07777);
        struct timespec times[2] = { st.st_atim, st.st_mtim };
        futimens(out, times);
    }
    if (out >= 0 && close(out) != 0) ok = 0;
    if (in >= 0) close(in);
    free(a);
    free(b);
    return ok;
}

// 1 when the file cannot be opened for writing, as when it is a running executable (ETXTBSY).
// Any other failure to open, such as a missing file or denied access, also gives 1. Opening does
// not change the file.
static int snc_in_use(const char *path, int len)
{
    char *z = snc_z(path, len);
    int fd = open(z, O_WRONLY | O_CLOEXEC);
    free(z);
    if (fd < 0) return 1;
    close(fd);
    return 0;
}

// Always 0: a running executable is replaced by writing a new file in its place, so no process
// keeps a build from writing it. sys_windows.h finds the process that does on Windows.
static int snc_running_as(const char *path, int len)
{
    (void)path;
    (void)len;
    return 0;
}

typedef struct snc_dir_entry { char *name; int kind; int64_t size, ticks; } snc_dir_entry;

// NTFS order for ASCII names: names compare with ASCII letters upper-cased, and names equal under
// that comparison compare byte by byte. NTFS also upper-cases non-ASCII letters, which this does
// not, so a listing of such names may come out in a different order than on Windows.
static int snc_entry_order(const void *x, const void *y)
{
    const unsigned char *a = (const unsigned char *)((const snc_dir_entry *)x)->name;
    const unsigned char *b = (const unsigned char *)((const snc_dir_entry *)y)->name;
    for (size_t i = 0;; i++)
    {
        int ca = a[i] >= 'a' && a[i] <= 'z' ? a[i] - 32 : a[i];
        int cb = b[i] >= 'a' && b[i] <= 'z' ? b[i] - 32 : b[i];
        if (ca != cb) return ca - cb;
        if (!a[i]) break;
    }
    return strcmp((const char *)a, (const char *)b);
}

// Lists a folder without "." and "..", sorted by snc_entry_order, in the record format of
// sys_windows.h: the UTF-8 name, a kind byte (1 file, 2 folder), the 8-byte size and 8-byte write
// time exactly as snc_stat reports them, and a zero byte. Symbolic links are followed. An entry
// whose target is missing is left out, as is a name with a byte below 3, which would end the name
// early. Returns the records with their length in *size, or NULL when the folder cannot be read.
static unsigned char *snc_list_dir(const char *path, int len, int64_t *size)
{
    char *z = snc_z(path, len);
    DIR *d = opendir(z);
    free(z);
    if (!d) return NULL;
    int64_t count = 0, cap = 64;
    snc_dir_entry *list = (snc_dir_entry *)malloc((size_t)cap * sizeof(snc_dir_entry));
    struct dirent *e;
    while ((e = readdir(d)) != NULL)
    {
        const char *name = e->d_name;
        if (name[0] == '.' && (name[1] == 0 || (name[1] == '.' && name[2] == 0))) continue;
        int odd = 0;
        for (const unsigned char *p = (const unsigned char *)name; *p; p++)
            if (*p < 3) odd = 1;
        struct stat st;
        if (odd || fstatat(dirfd(d), name, &st, 0) != 0) continue;
        if (count == cap)
        {
            cap *= 2;
            list = (snc_dir_entry *)realloc(list, (size_t)cap * sizeof(snc_dir_entry));
        }
        int dir = S_ISDIR(st.st_mode);
        list[count].name = strdup(name);
        list[count].kind = dir ? 2 : 1;
        list[count].size = dir ? 0 : (int64_t)st.st_size;
        list[count].ticks = snc_ticks(&st.st_mtim);
        count++;
    }
    closedir(d);
    qsort(list, (size_t)count, sizeof(snc_dir_entry), snc_entry_order);
    int64_t bytes = 0;
    for (int64_t i = 0; i < count; i++) bytes += (int64_t)strlen(list[i].name) + 18;
    unsigned char *out = (unsigned char *)malloc((size_t)bytes + 1);
    int64_t used = 0;
    for (int64_t i = 0; i < count; i++)
    {
        size_t n = strlen(list[i].name);
        memcpy(out + used, list[i].name, n);
        used += (int64_t)n;
        out[used++] = (unsigned char)list[i].kind;
        memcpy(out + used, &list[i].size, 8);
        memcpy(out + used + 8, &list[i].ticks, 8);
        used += 16;
        out[used++] = 0;
        free(list[i].name);
    }
    free(list);
    *size = used;
    return out;
}

// ---- Process environment -----------------------------------------------------------------------

// Writes the current folder's path to out and returns its length, or -1 on failure or when it does
// not fit in cap bytes.
// Makes path the current folder. 1 on success, 0 on failure.
static int snc_set_cwd(const char *path, int len)
{
    char *z = (char *)malloc((size_t)len + 1);
    memcpy(z, path, (size_t)len);
    z[len] = 0;
    int ok = chdir(z) == 0;
    free(z);
    return ok;
}

static int snc_cwd(char *out, int cap)
{
    char buffer[4096];
    if (!getcwd(buffer, sizeof buffer)) return -1;
    int n = (int)strlen(buffer);
    if (n > cap) return -1;
    memcpy(out, buffer, (size_t)n);
    return n;
}

// $TMPDIR, or /tmp, ending with '/' as GetTempPathW's result ends with a separator.
static int snc_temp_dir(char *out, int cap)
{
    const char *t = getenv("TMPDIR");
    if (!t || !*t) t = "/tmp";
    int n = (int)strlen(t);
    int slash = t[n - 1] != '/';
    if (n + slash > cap) return -1;
    memcpy(out, t, (size_t)n);
    if (slash) out[n++] = '/';
    return n;
}

// Writes an environment variable's value to out and returns its length, or -1 when the variable
// is not set or the value does not fit in cap bytes. An empty value also gives -1, as on Windows.
static int snc_env(const char *name, int len, char *out, int cap)
{
    char *z = snc_z(name, len);
    const char *v = getenv(z);
    free(z);
    if (!v || !*v) return -1;
    int n = (int)strlen(v);
    if (n > cap) return -1;
    memcpy(out, v, (size_t)n);
    return n;
}

// Applies to this process and to the child processes it starts afterward.
static void snc_set_env(const char *name, int len, const char *value, int value_len)
{
    char *a = snc_z(name, len), *b = snc_z(value, value_len);
    setenv(a, b, 1);
    free(a);
    free(b);
}

// ---- Persistent user environment ---------------------------------------------------------------
// Linux has no store for the user's environment that a program can update for every later login
// (each shell reads its own startup files), so these report failure and the installer tells the
// user what to add to PATH.

static int snc_user_env(const char *name, int len, char *out, int cap, int *kind)
{
    (void)name, (void)len, (void)out, (void)cap, (void)kind;
    return -1;
}

static int snc_set_user_env(const char *name, int len, const char *value, int value_len, int kind)
{
    (void)name, (void)len, (void)value, (void)value_len, (void)kind;
    return -1;
}

static void snc_environment_changed(void) {}

static int snc_pid(void) { return (int)getpid(); }

// ---- Clock and random bytes --------------------------------------------------------------------

// Returns the wall-clock time in microseconds since 1970-01-01 UTC.
static long long snc_wall_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    return (long long)t.tv_sec * 1000000LL + t.tv_nsec / 1000;
}

// Fills buffer with len bytes from the kernel's cryptographically secure generator (getrandom,
// called through syscall so no newer header is needed); 0 when it fails.
static int snc_random(unsigned char *buffer, long long len)
{
    while (len > 0)
    {
        long n = syscall(SYS_getrandom, buffer, (size_t)(len > 0x1000000 ? 0x1000000 : len), 0);
        if (n < 0)
        {
            if (errno == EINTR) continue;
            return 0;
        }
        buffer += n;
        len -= n;
    }
    return 1;
}

// Waiting for a change, as in sys_windows.h: a futex wait on the 32-bit value, which returns once
// it no longer holds seen, after a wake, after ms milliseconds, or early. 128 and 129 are
// FUTEX_WAIT_PRIVATE and FUTEX_WAKE_PRIVATE; the futex is private to this process.
static void snc_wait_change(int *address, int seen, int ms)
{
    struct timespec limit = { ms / 1000, (long)(ms % 1000) * 1000000 };
    syscall(SYS_futex, address, 128, seen, &limit, NULL, 0);
}

static void snc_wake_all(int *address) { syscall(SYS_futex, address, 129, 0x7FFFFFFF, NULL, NULL, 0); }

// Writes to stdout, or to stderr when to_error is nonzero, and flushes, so the two streams
// interleave in call order.
// Reads up to len bytes of standard input, waiting only until some are available. Returns how
// many, or 0 at the end of the input.
static int64_t snc_read_in(unsigned char *buffer, int64_t len)
{
    for (;;)
    {
        ssize_t n = read(0, buffer, (size_t)(len > 0x40000000 ? 0x40000000 : len));
        if (n >= 0) return n;
        if (errno != EINTR) return 0;
    }
}

// Returns true if standard error is a terminal, which shows ANSI colors. A pipe or file does not.
static int snc_stderr_colors(void)
{
    return isatty(2);
}

static void snc_write_out(int to_error, const unsigned char *text, int64_t len)
{
    FILE *f = to_error ? stderr : stdout;
    fwrite(text, 1, (size_t)len, f);
    fflush(f);
}

// ---- Child processes ---------------------------------------------------------------------------

// Splits a command line into a malloc'd, NULL-terminated argv by the rules of the Windows C runtime
// and CommandLineToArgvW, which base/process.snail quotes for. The program name ends at the first
// whitespace or, when it starts with a quote, is the text up to the next quote, with no escapes.
// In the arguments, 2n backslashes before a quote are n backslashes and the quote opens or closes
// a quoted part, 2n + 1 backslashes before a quote are n backslashes and a literal quote, other
// backslashes are literal, and whitespace outside quotes separates arguments. All strings live in
// one block after the pointers, so a single free releases everything.
static char **snc_split_command(const char *command, int len)
{
    char **argv = (char **)malloc((size_t)(len / 2 + 2) * sizeof(char *) + (size_t)len * 2 + 2);
    char *text = (char *)(argv + len / 2 + 2);
    int count = 0, i = 0;
    while (i < len && (command[i] == ' ' || command[i] == '\t')) i++;
    argv[count++] = text;
    if (i < len && command[i] == '"')
    {
        i++;
        while (i < len && command[i] != '"') *text++ = command[i++];
        if (i < len) i++;
    }
    else
        while (i < len && command[i] != ' ' && command[i] != '\t') *text++ = command[i++];
    *text++ = 0;
    for (;;)
    {
        while (i < len && (command[i] == ' ' || command[i] == '\t')) i++;
        if (i >= len) break;
        argv[count++] = text;
        int quoted = 0;
        while (i < len && (quoted || (command[i] != ' ' && command[i] != '\t')))
        {
            if (command[i] == '\\')
            {
                int n = 0;
                while (i < len && command[i] == '\\')
                {
                    n++;
                    i++;
                }
                if (i < len && command[i] == '"')
                {
                    for (int k = 0; k < n / 2; k++) *text++ = '\\';
                    if (n % 2)
                    {
                        *text++ = '"';
                        i++;
                    }
                }
                else
                    for (int k = 0; k < n; k++) *text++ = '\\';
                continue;
            }
            if (command[i] == '"')
            {
                // "" inside a quoted part is a literal quote and the part continues, as the 2008
                // and later C runtimes read it.
                if (quoted && i + 1 < len && command[i + 1] == '"')
                {
                    *text++ = '"';
                    i += 2;
                    continue;
                }
                quoted = !quoted;
                i++;
                continue;
            }
            *text++ = command[i++];
        }
        *text++ = 0;
    }
    argv[count] = NULL;
    return argv;
}

typedef struct snc_pipe_reader { int fd; unsigned char *data; int64_t len, cap; } snc_pipe_reader;

// Reads a pipe to end of file into a growing malloc'd buffer, keeping at least 64 KB free for each
// read. Also a thread entry point.
static void *snc_drain(void *p)
{
    snc_pipe_reader *r = (snc_pipe_reader *)p;
    for (;;)
    {
        if (r->len + 65536 > r->cap)
        {
            r->cap = r->cap < 65536 ? 131072 : r->cap * 2;
            r->data = (unsigned char *)realloc(r->data, (size_t)r->cap);
        }
        ssize_t got = read(r->fd, r->data + r->len, 65536);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) break;
        r->len += got;
    }
    return NULL;
}

typedef struct snc_pipe_writer { int fd; const unsigned char *data; int64_t len; } snc_pipe_writer;

// Thread entry point: writes the child's input, then closes the pipe so the child reads end of
// file. A child that exits without reading everything makes the write fail with EPIPE (SIGPIPE is
// ignored in this process), which ends the loop.
static void *snc_feed(void *p)
{
    snc_pipe_writer *w = (snc_pipe_writer *)p;
    snc_write_all(w->fd, w->data, w->len);
    close(w->fd);
    return NULL;
}

// Makes a pipe whose two ends are closed in children (FD_CLOEXEC). posix_spawn's dup2 onto 0, 1 or
// 2 gives the child its own end without the flag.
static void snc_pipe(int fds[2])
{
    if (pipe(fds) != 0)
    {
        fds[0] = fds[1] = -1;
        return;
    }
    fcntl(fds[0], F_SETFD, FD_CLOEXEC);
    fcntl(fds[1], F_SETFD, FD_CLOEXEC);
}

// Runs a command line, quoted as base/process.snail quotes it, and returns its exit code (128 plus
// the signal number when a signal ended it), or -1 when it cannot start. capture: 0 inherits this
// process's streams; 1 captures stdout and stderr, each into its own malloc'd buffer that the
// caller releases with snc_free; 2 captures stdout and lets stderr through. input, when not NULL,
// is written to the child's stdin, which is then closed. The program is found on PATH unless its
// name contains a '/'.
//
// stdout is drained on the calling thread while stderr and stdin are serviced on threads of their
// own, so a child blocked on one full pipe cannot deadlock against this process waiting on
// another. A pipe is created and marked close-on-exec in two steps, so a child started by another
// thread between them could inherit it and hold it open; creating the pipes and starting the
// child happen one thread at a time, under the snc_spawning spin lock, as in sys_windows.h.
static volatile long snc_spawning;

static int snc_run(const char *command, int command_len, int capture, const unsigned char *input, int64_t input_len,
    unsigned char **out, int64_t *out_len, unsigned char **err, int64_t *err_len)
{
    static int sigpipe_ignored;
    char **argv = snc_split_command(command, command_len);
    int outp[2] = { -1, -1 }, errp[2] = { -1, -1 }, inp[2] = { -1, -1 };
    while (__atomic_exchange_n(&snc_spawning, 1, __ATOMIC_ACQUIRE)) sched_yield();
    if (!sigpipe_ignored)
    {
        signal(SIGPIPE, SIG_IGN);
        sigpipe_ignored = 1;
    }
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    if (capture)
    {
        snc_pipe(outp);
        posix_spawn_file_actions_adddup2(&actions, outp[1], 1);
        if (capture == 1)
        {
            snc_pipe(errp);
            posix_spawn_file_actions_adddup2(&actions, errp[1], 2);
        }
    }
    if (input)
    {
        snc_pipe(inp);
        posix_spawn_file_actions_adddup2(&actions, inp[0], 0);
    }
    // The child starts with SIGPIPE at its default action, not inheriting this process's SIG_IGN.
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    sigset_t defaults;
    sigemptyset(&defaults);
    sigaddset(&defaults, SIGPIPE);
    posix_spawnattr_setsigdefault(&attributes, &defaults);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSIGDEF);
    pid_t pid = 0;
    int started = argv[0][0] && posix_spawnp(&pid, argv[0], &actions, &attributes, argv, environ) == 0;
    posix_spawnattr_destroy(&attributes);
    posix_spawn_file_actions_destroy(&actions);
    if (outp[1] >= 0) close(outp[1]);
    if (errp[1] >= 0) close(errp[1]);
    if (inp[0] >= 0) close(inp[0]);
    __atomic_store_n(&snc_spawning, 0, __ATOMIC_RELEASE);
    free(argv);
    if (!started)
    {
        if (outp[0] >= 0) close(outp[0]);
        if (errp[0] >= 0) close(errp[0]);
        if (inp[1] >= 0) close(inp[1]);
        return -1;
    }

    snc_pipe_reader o = { outp[0], NULL, 0, 0 }, e = { errp[0], NULL, 0, 0 };
    snc_pipe_writer w = { inp[1], input, input_len };
    pthread_t threads[2];
    int count = 0;
    if (inp[1] >= 0 && pthread_create(&threads[count], NULL, snc_feed, &w) == 0) count++;
    if (errp[0] >= 0 && pthread_create(&threads[count], NULL, snc_drain, &e) == 0) count++;
    if (outp[0] >= 0) snc_drain(&o);
    for (int t = 0; t < count; t++) pthread_join(threads[t], NULL);
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    int code = WIFEXITED(status) ? WEXITSTATUS(status) : WIFSIGNALED(status) ? 128 + WTERMSIG(status) : 1;
    if (outp[0] >= 0) close(outp[0]);
    if (errp[0] >= 0) close(errp[0]);
    if (out)
    {
        *out = o.data;
        *out_len = o.len;
    }
    else
        free(o.data);
    if (err)
    {
        *err = e.data;
        *err_len = e.len;
    }
    else
        free(e.data);
    return code;
}

// Starts a command attached to this terminal and returns at once with its process id, or 0 when
// it cannot start. snc_ended tells when it has exited and snc_stop ends it.
static long long snc_start(const char *command, int command_len)
{
    char **argv = snc_split_command(command, command_len);
    while (__atomic_exchange_n(&snc_spawning, 1, __ATOMIC_ACQUIRE)) sched_yield();
    pid_t pid = 0;
    int started = argv[0][0] && posix_spawnp(&pid, argv[0], NULL, NULL, argv, environ) == 0;
    __atomic_store_n(&snc_spawning, 0, __ATOMIC_RELEASE);
    free(argv);
    return started ? (long long)pid : 0;
}

// glibc (since 2.26) and musl declare this only with _GNU_SOURCE, both as 0x80.
#ifndef POSIX_SPAWN_SETSID
#define POSIX_SPAWN_SETSID 0x80
#endif

// Starts a command that goes on after this process ends: in a session of its own, with its standard
// input and output on /dev/null. 1 if it started. Its exit is never waited for, so until this
// process ends it remains as a zombie after it exits.
static int snc_start_detached(const char *command, int command_len)
{
    char **argv = snc_split_command(command, command_len);
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    for (int fd = 0; fd < 3; fd++)
        posix_spawn_file_actions_addopen(&actions, fd, "/dev/null", fd == 0 ? O_RDONLY : O_WRONLY, 0);
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSID);
    while (__atomic_exchange_n(&snc_spawning, 1, __ATOMIC_ACQUIRE)) sched_yield();
    pid_t pid = 0;
    int started = argv[0][0] && posix_spawnp(&pid, argv[0], &actions, &attributes, argv, environ) == 0;
    __atomic_store_n(&snc_spawning, 0, __ATOMIC_RELEASE);
    posix_spawnattr_destroy(&attributes);
    posix_spawn_file_actions_destroy(&actions);
    free(argv);
    return started;
}

// Returns true if the process has exited, waiting up to `ms` for it to. Its exit code goes to
// `*code`.
static int snc_ended(long long process, int ms, int *code)
{
    for (int waited = 0;; waited++)
    {
        int status = 0;
        pid_t r = waitpid((pid_t)process, &status, WNOHANG);
        if (r == (pid_t)process)
        {
            *code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
            return 1;
        }
        if (waited >= ms) return 0;
        usleep(1000);
    }
}

// Ends the process and waits until it has.
static void snc_stop(long long process)
{
    kill((pid_t)process, SIGKILL);
    int status = 0;
    while (waitpid((pid_t)process, &status, 0) < 0 && errno == EINTR) {}
}

// Returns the id of the process that a handle from snc_start names, which is its id.
static int snc_process_id(long long process) { return (int)process; }

// Linux timers wake on time already.
static void snc_fine_timer(void) {}

// Watches each folder in `paths`, one per line, with inotify for files written, created, moved in
// or deleted. Returns the inotify descriptor plus one, or 0 if nothing could be watched.
static long long snc_watch_folders(const char *paths, int len)
{
#ifdef __linux__
    int fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (fd < 0) return 0;
    int watched = 0;
    int start = 0;
    for (int i = 0; i <= len; i++)
    {
        if (i < len && paths[i] != '\n') continue;
        if (i > start)
        {
            char *z = snc_z(paths + start, i - start);
            if (inotify_add_watch(fd, z, IN_CLOSE_WRITE | IN_MODIFY | IN_CREATE | IN_MOVED_TO | IN_DELETE) >= 0) watched++;
            free(z);
        }
        start = i + 1;
    }
    if (!watched)
    {
        close(fd);
        return 0;
    }
    return (long long)fd + 1;
#else
    (void)paths;
    (void)len;
    return 0;
#endif
}

// Waits up to `ms` for an inotify event, and drains the events that came. Returns 1 for a change and
// 0 when the time ran out. The process is the caller's to check: Linux has no handle to wait on.
static int snc_watch_wait(long long watch, long long process, int ms)
{
    (void)process;
    if (!watch)
    {
        usleep((useconds_t)ms * 1000);
        return 0;
    }
    struct pollfd p = { (int)(watch - 1), POLLIN, 0 };
    if (poll(&p, 1, ms) <= 0) return 0;
    char events[4096];
    while (read((int)(watch - 1), events, sizeof events) > 0) {}
    return 1;
}

// Closes an inotify watch.
static void snc_watch_close(long long watch)
{
    if (watch) close((int)(watch - 1));
}

// Returns true if the process with the id `id` is running, or has ended without its parent
// waiting for it yet.
static int snc_process_running(int id) { return id > 0 && (kill((pid_t)id, 0) == 0 || errno == EPERM); }

// Releases buffers from snc_read_file, snc_list_dir and snc_run. They come from malloc, not from
// Snail's allocator, so Snail's free must not be used on them.
static void snc_free(void *p) { free(p); }

// ---- Streams -----------------------------------------------------------------------------------
// Files and child processes read and written in pieces (base/stream.snail). A handle is a file
// descriptor, -1 for none. Reads go straight into the caller's buffer and writes straight from it,
// at most 1 GB per read or write.

// Opens path. mode 0 reads, advising the kernel of sequential access so it reads ahead; 1 creates
// or truncates the file for writing; 2 appends, creating the file if needed. A folder cannot be
// opened, as on Windows. -1 on failure.
static int64_t snc_open(const char *path, int len, int mode)
{
    char *z = snc_z(path, len);
    int flags = mode == 0 ? O_RDONLY : mode == 1 ? O_WRONLY | O_CREAT | O_TRUNC : O_WRONLY | O_CREAT | O_APPEND;
    int fd = open(z, flags | O_CLOEXEC, 0666);
    free(z);
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st) != 0 || S_ISDIR(st.st_mode))
    {
        close(fd);
        return -1;
    }
    if (mode == 0) posix_fadvise(fd, 0, 0, POSIX_FADV_SEQUENTIAL);
    return fd;
}

// Reads until bytes have been read or the stream ends, and returns the number read; -1 on an
// error.
static int64_t snc_read(int64_t handle, unsigned char *buffer, int64_t bytes)
{
    int64_t got = 0;
    while (got < bytes)
    {
        size_t chunk = bytes - got > (1 << 30) ? (size_t)(1 << 30) : (size_t)(bytes - got);
        ssize_t r = read((int)handle, buffer + got, chunk);
        if (r < 0 && errno == EINTR) continue;
        if (r < 0) return -1;
        if (r == 0) break;
        got += r;
    }
    return got;
}

// Writes all bytes; 1 on success, 0 on an error.
static int snc_write(int64_t handle, const unsigned char *data, int64_t bytes)
{
    return snc_write_all((int)handle, data, bytes);
}

// Moves to offset bytes from the start; 1 on success.
static int snc_seek(int64_t handle, int64_t offset)
{
    return lseek((int)handle, (off_t)offset, SEEK_SET) >= 0 ? 1 : 0;
}

// Returns the file's size in bytes, or -1 for a pipe or on an error.
static int64_t snc_size(int64_t handle)
{
    struct stat st;
    if (fstat((int)handle, &st) != 0 || !S_ISREG(st.st_mode)) return -1;
    return (int64_t)st.st_size;
}

static void snc_close(int64_t handle) { close((int)handle); }

// The bytes an empty file maps to, as on Windows, which cannot map a file of size 0.
static unsigned char snc_empty_map[16];

// Maps a whole file read-only and sets *size. The mapping stays valid after the file is closed,
// until snc_unmap. NULL on failure.
static unsigned char *snc_map(const char *path, int len, int64_t *size)
{
    *size = 0;
    int64_t fd = snc_open(path, len, 0);
    if (fd < 0) return NULL;
    int64_t n = snc_size(fd);
    if (n <= 0)
    {
        close((int)fd);
        return n == 0 ? snc_empty_map : NULL;
    }
    void *view = mmap(NULL, (size_t)n, PROT_READ, MAP_PRIVATE, (int)fd, 0);
    close((int)fd);
    if (view == MAP_FAILED) return NULL;
    *size = n;
    return (unsigned char *)view;
}

static void snc_unmap(unsigned char *data, int64_t size)
{
    if (size > 0) munmap(data, (size_t)size);
}

// Starts a command line, quoted as base/process.snail quotes it, with its standard output going
// to a pipe that this process reads with snc_read, and its standard input and error this
// process's own. Returns the process id and the pipe's read end in *output, or -1 when it cannot
// start. The pipe is raised to 1 MB (F_SETPIPE_SZ, 1031) where the system allows it, so a fast
// writer rarely waits for its reader. As in snc_run, the pipe is created and the child started
// under the snc_spawning lock, and SIGPIPE is ignored here but not in the child.
static int64_t snc_spawn(const char *command, int command_len, int64_t *output)
{
    char **argv = snc_split_command(command, command_len);
    int outp[2] = { -1, -1 };
    while (__atomic_exchange_n(&snc_spawning, 1, __ATOMIC_ACQUIRE)) sched_yield();
    signal(SIGPIPE, SIG_IGN);
    snc_pipe(outp);
    if (outp[0] < 0)
    {
        __atomic_store_n(&snc_spawning, 0, __ATOMIC_RELEASE);
        free(argv);
        return -1;
    }
    fcntl(outp[0], 1031, 1 << 20);
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, outp[1], 1);
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    sigset_t defaults;
    sigemptyset(&defaults);
    sigaddset(&defaults, SIGPIPE);
    posix_spawnattr_setsigdefault(&attributes, &defaults);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSIGDEF);
    pid_t pid = 0;
    int started = argv[0][0] && posix_spawnp(&pid, argv[0], &actions, &attributes, argv, environ) == 0;
    posix_spawnattr_destroy(&attributes);
    posix_spawn_file_actions_destroy(&actions);
    close(outp[1]);
    __atomic_store_n(&snc_spawning, 0, __ATOMIC_RELEASE);
    free(argv);
    if (!started)
    {
        close(outp[0]);
        return -1;
    }
    *output = outp[0];
    return (int64_t)pid;
}

// As snc_spawn, with the child's standard error going into the same pipe as its output, and its
// standard input coming from a second pipe, whose write end is returned in *input: a program this
// one talks with, as a hot session talks with its compiler.
static int64_t snc_spawn_piped(const char *command, int command_len, int64_t *output, int64_t *input)
{
    char **argv = snc_split_command(command, command_len);
    int outp[2] = { -1, -1 }, inp[2] = { -1, -1 };
    while (__atomic_exchange_n(&snc_spawning, 1, __ATOMIC_ACQUIRE)) sched_yield();
    signal(SIGPIPE, SIG_IGN);
    snc_pipe(outp);
    snc_pipe(inp);
    if (outp[0] < 0 || inp[0] < 0)
    {
        if (outp[0] >= 0) { close(outp[0]); close(outp[1]); }
        if (inp[0] >= 0) { close(inp[0]); close(inp[1]); }
        __atomic_store_n(&snc_spawning, 0, __ATOMIC_RELEASE);
        free(argv);
        return -1;
    }
    fcntl(outp[0], 1031, 1 << 20);
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, outp[1], 1);
    posix_spawn_file_actions_adddup2(&actions, outp[1], 2);
    posix_spawn_file_actions_adddup2(&actions, inp[0], 0);
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    sigset_t defaults;
    sigemptyset(&defaults);
    sigaddset(&defaults, SIGPIPE);
    posix_spawnattr_setsigdefault(&attributes, &defaults);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSIGDEF);
    pid_t pid = 0;
    int started = argv[0][0] && posix_spawnp(&pid, argv[0], &actions, &attributes, argv, environ) == 0;
    posix_spawnattr_destroy(&attributes);
    posix_spawn_file_actions_destroy(&actions);
    close(outp[1]);
    close(inp[0]);
    __atomic_store_n(&snc_spawning, 0, __ATOMIC_RELEASE);
    free(argv);
    if (!started)
    {
        close(outp[0]);
        close(inp[1]);
        return -1;
    }
    *output = outp[0];
    *input = inp[1];
    return (int64_t)pid;
}

// Returns the bytes a pipe holds, which a read takes without waiting: 0 while none has come, -1
// once its writer has closed it and every byte is read, or on an error.
static int64_t snc_waiting(int64_t handle)
{
    int n = 0;
    if (ioctl((int)handle, FIONREAD, &n) != 0) return -1;
    if (n > 0) return n;
    struct pollfd p = { (int)handle, POLLIN, 0 };
    if (poll(&p, 1, 0) > 0 && (p.revents & (POLLHUP | POLLERR))) return -1;
    return 0;
}

// This process's standard input.
static int64_t snc_stdin(void) { return 0; }

// Waits for a process from snc_spawn to end and returns its exit code, 128 plus the signal number
// when a signal ended it.
static int snc_wait(int64_t process)
{
    int status = 0;
    while (waitpid((pid_t)process, &status, 0) < 0 && errno == EINTR) {}
    return WIFEXITED(status) ? WEXITSTATUS(status) : WIFSIGNALED(status) ? 128 + WTERMSIG(status) : 1;
}

// Ends a process from snc_spawn at once; snc_wait still collects it.
static void snc_kill(int64_t process) { kill((pid_t)process, SIGKILL); }

// Ends this process at once with code, without the C library's and the loaded libraries'
// shutdown, which can wait forever on a driver that has stopped answering.
static void snc_quit(int code)
{
    fflush(stdout);
    _exit(code);
}

// ---- Sampling profiler -------------------------------------------------------------------------
// The SNAILC_PROFILE sampler unwinds with Win64 unwind tables; on Linux use perf instead.

static void snc_profile_start(void)
{
    const char *p = getenv("SNAILC_PROFILE");
    if (p && *p) fprintf(stderr, "snailc: SNAILC_PROFILE works on Windows only; use perf on Linux\n");
}

// ---- setjmp and longjmp for snc_try ------------------------------------------------------------
// snc_save saves the registers the System V x86-64 ABI makes callee-saved (rbx, rbp, r12-r15),
// the stack pointer and the return address; snc_restore reloads them and returns from snc_save a
// second time, with 1. The C library's setjmp would also work here, but this keeps the two
// platforms alike and saves no signal mask.

// regs: rbx, rbp, r12-r15, the stack pointer after return, the return address.
typedef struct snc_jump { uint64_t regs[8]; } snc_jump;

// naked: there is no prologue, so on entry (%rsp) is the return address and 8(%rsp) the caller's
// stack pointer after the return. The argument arrives in rdi (System V calling convention).
__attribute__((naked, returns_twice, noinline)) static int snc_save(snc_jump *j)
{
    __asm__ volatile(
        "movq %rbx, 0(%rdi)\n\t"
        "movq %rbp, 8(%rdi)\n\t"
        "movq %r12, 16(%rdi)\n\t"
        "movq %r13, 24(%rdi)\n\t"
        "movq %r14, 32(%rdi)\n\t"
        "movq %r15, 40(%rdi)\n\t"
        "leaq 8(%rsp), %rdx\n\t"
        "movq %rdx, 48(%rdi)\n\t"
        "movq (%rsp), %rdx\n\t"
        "movq %rdx, 56(%rdi)\n\t"
        "xorl %eax, %eax\n\t"
        "ret\n\t");
}

// Reloads the saved registers and stack pointer, then jumps to the saved return address with
// eax = 1.
__attribute__((naked, noreturn, noinline)) static void snc_restore(snc_jump *j)
{
    __asm__ volatile(
        "movq 0(%rdi), %rbx\n\t"
        "movq 8(%rdi), %rbp\n\t"
        "movq 16(%rdi), %r12\n\t"
        "movq 24(%rdi), %r13\n\t"
        "movq 32(%rdi), %r14\n\t"
        "movq 40(%rdi), %r15\n\t"
        "movq 48(%rdi), %rsp\n\t"
        "movl $1, %eax\n\t"
        "jmpq *56(%rdi)\n\t");
}

// ---- Executable path ---------------------------------------------------------------------------

// Writes this executable's path to out and returns its length, or -1 on failure or when it does
// not fit in cap bytes.
static int snc_self_path(char *out, int cap)
{
    ssize_t n = readlink("/proc/self/exe", out, (size_t)cap);
    return n <= 0 || n >= cap ? -1 : (int)n;
}

// ---- Crash report folder -----------------------------------------------------------------------
// These run in the runtime's crash handler, a signal handler (sys.h, Crash reports), so they call
// only functions that are safe there: no opendir, which allocates, but getdents64 on an open
// folder.

// A record of getdents64 (struct linux_dirent64).
typedef struct snc_dirent64 {
    unsigned long long inode;
    long long offset;
    unsigned short size;
    unsigned char type;
    char name[];
} snc_dirent64;

// Returns true if `name` is a crash report's file name, crash-*.txt.
static int snc_crash_report_name(const char *name)
{
    size_t length = strlen(name);
    return length > 10 && memcmp(name, "crash-", 6) == 0 && memcmp(name + length - 4, ".txt", 4) == 0;
}

// Deletes the oldest crash-*.txt reports in the folder `dir`, and the .dmp file beside each, until
// fewer than `keep` reports are left. Report names hold their date and time, so the name that sorts
// first is the oldest. Stops if one cannot be deleted.
static void snc_crash_prune(const char *dir, int keep)
{
    char buffer[4096], oldest[256], path[1400];
    size_t dir_length = strlen(dir);
    if (dir_length + 260 > sizeof path) return;
    for (int round = 0; round < 1000; round++)
    {
        int fd = open(dir, O_RDONLY | O_DIRECTORY);
        if (fd < 0) return;
        int count = 0;
        oldest[0] = 0;
        long got;
        while ((got = syscall(SYS_getdents64, fd, buffer, sizeof buffer)) > 0)
            for (long at = 0; at < got;)
            {
                snc_dirent64 *entry = (snc_dirent64 *)(buffer + at);
                at += entry->size;
                if (!snc_crash_report_name(entry->name) || strlen(entry->name) >= sizeof oldest) continue;
                count++;
                if (!oldest[0] || strcmp(entry->name, oldest) < 0) strcpy(oldest, entry->name);
            }
        close(fd);
        if (count < keep) return;
        memcpy(path, dir, dir_length);
        path[dir_length] = '/';
        strcpy(path + dir_length + 1, oldest);
        if (unlink(path) != 0) return;
        strcpy(path + strlen(path) - 3, "dmp");
        unlink(path);
    }
}

// Makes the folder `dir` and the folders above it that are missing, deletes its oldest reports
// until fewer than `keep` are left, and writes its path to `out`. Returns 0 if the folder cannot be
// made or its path does not fit.
static int snc_crash_dir(const char *dir, int keep, char *out, int cap)
{
    int n = (int)strlen(dir);
    if (n == 0 || n >= cap) return 0;
    memcpy(out, dir, (size_t)n + 1);
    while (n > 1 && out[n - 1] == '/')
        out[--n] = 0;
    for (int i = 1; i <= n; i++)
        if (i == n || out[i] == '/')
        {
            out[i] = 0;
            mkdir(out, 0777);
            out[i] = i == n ? 0 : '/';
        }
    struct stat info;
    if (stat(out, &info) != 0 || !S_ISDIR(info.st_mode)) return 0;
    snc_crash_prune(out, keep);
    return 1;
}
