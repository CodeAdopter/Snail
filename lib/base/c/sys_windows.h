// The Win32 implementation of sys.h's platform functions, over hand-declared Win32 functions.
// sys.h includes this file on Windows and sys_posix.h elsewhere; both define the same snc_
// functions with the same behavior, so the Snail code that calls them is the same on every
// platform.
//
// Win32 is declared by hand rather than through windows.h, which is slow to parse and defines
// macros that collide with ordinary names. Paths and text cross the interface as UTF-8 (pointer
// and length) and become UTF-16 only here. The generated C includes this file before
// runtime/snail.h, so it uses only plain C types. Each Win32 function is declared under a name of
// its own, snc_w_ and the function's, bound to the real one by an asm label: another header's
// declaration of the same function, with other parameter types, cannot clash with it.
#pragma once

// A UTF-16 code unit (wchar_t on Windows).
typedef unsigned short snc_wchar;

// Win32 structures, laid out as in the SDK.

// SECURITY_ATTRIBUTES
typedef struct snc_security {
    unsigned long length;
    void *descriptor;
    int inherit;
} snc_security;

// STARTUPINFOW
typedef struct snc_startup {
    unsigned long cb;
    snc_wchar *reserved, *desktop, *title;
    unsigned long x, y, x_size, y_size, x_chars, y_chars, fill, flags;
    unsigned short show_window, reserved2_size;
    unsigned char *reserved2;
    void *std_input, *std_output, *std_error;
} snc_startup;

// STARTUPINFOEXW: STARTUPINFOW followed by a process attribute list.
typedef struct snc_startup_ex {
    snc_startup startup;
    void *attributes;
} snc_startup_ex;

// PROCESS_INFORMATION
typedef struct snc_process_info {
    void *process, *thread;
    unsigned long process_id, thread_id;
} snc_process_info;

// FILETIME
typedef struct snc_filetime { unsigned long low, high; } snc_filetime;

// WIN32_FILE_ATTRIBUTE_DATA
typedef struct snc_attributes {
    unsigned long attributes;
    snc_filetime created, accessed, written;
    unsigned long size_high, size_low;
} snc_attributes;

// WIN32_FIND_DATAW
typedef struct snc_find_data {
    unsigned long attributes;
    snc_filetime created, accessed, written;
    unsigned long size_high, size_low, reserved0, reserved1;
    snc_wchar name[260];
    snc_wchar alternate[14];
    unsigned long obsolete[3];
} snc_find_data;

__declspec(dllimport) int __stdcall snc_w_MultiByteToWideChar(unsigned int page, unsigned long flags, const char *text,
    int bytes, snc_wchar *wide, int chars) __asm__("MultiByteToWideChar");
__declspec(dllimport) int __stdcall snc_w_WideCharToMultiByte(unsigned int page, unsigned long flags, const snc_wchar *wide,
    int chars, char *text, int bytes, const char *fallback, int *used) __asm__("WideCharToMultiByte");

__declspec(dllimport) void *__stdcall snc_w_CreateFileW(const snc_wchar *name, unsigned long access, unsigned long share,
    void *security, unsigned long disposition, unsigned long flags, void *template_file) __asm__("CreateFileW");
__declspec(dllimport) int __stdcall snc_w_ReadFile(void *file, void *buffer, unsigned long size, unsigned long *read,
    void *overlapped) __asm__("ReadFile");
__declspec(dllimport) int __stdcall snc_w_WriteFile(void *file, const void *buffer, unsigned long size,
    unsigned long *written, void *overlapped) __asm__("WriteFile");
__declspec(dllimport) int __stdcall snc_w_CloseHandle(void *handle) __asm__("CloseHandle");
__declspec(dllimport) int __stdcall snc_w_GetFileSizeEx(void *file, long long *size) __asm__("GetFileSizeEx");
__declspec(dllimport) int __stdcall snc_w_SetFilePointerEx(void *file, long long distance, long long *position,
    unsigned long method) __asm__("SetFilePointerEx");
__declspec(dllimport) void *__stdcall snc_w_CreateFileMappingW(void *file, void *security, unsigned long protect,
    unsigned long size_high, unsigned long size_low, const snc_wchar *name) __asm__("CreateFileMappingW");
__declspec(dllimport) void *__stdcall snc_w_MapViewOfFile(void *mapping, unsigned long access, unsigned long offset_high,
    unsigned long offset_low, size_t bytes) __asm__("MapViewOfFile");
__declspec(dllimport) int __stdcall snc_w_UnmapViewOfFile(const void *view) __asm__("UnmapViewOfFile");
__declspec(dllimport) unsigned long __stdcall snc_w_GetLastError(void) __asm__("GetLastError");
__declspec(dllimport) unsigned long __stdcall snc_w_GetFileAttributesW(const snc_wchar *name) __asm__("GetFileAttributesW");
__declspec(dllimport) int __stdcall snc_w_GetFileAttributesExW(const snc_wchar *name, int level, void *info) __asm__("GetFileAttributesExW");
__declspec(dllimport) unsigned long __stdcall snc_w_GetFullPathNameW(const snc_wchar *name, unsigned long size,
    snc_wchar *buffer, snc_wchar **file_part) __asm__("GetFullPathNameW");
__declspec(dllimport) int __stdcall snc_w_CreateDirectoryW(const snc_wchar *name, void *security) __asm__("CreateDirectoryW");
__declspec(dllimport) int __stdcall snc_w_DeleteFileW(const snc_wchar *name) __asm__("DeleteFileW");
__declspec(dllimport) int __stdcall snc_w_RemoveDirectoryW(const snc_wchar *name) __asm__("RemoveDirectoryW");
__declspec(dllimport) int __stdcall snc_w_MoveFileExW(const snc_wchar *from, const snc_wchar *to, unsigned long flags) __asm__("MoveFileExW");
__declspec(dllimport) int __stdcall snc_w_CopyFileW(const snc_wchar *from, const snc_wchar *to, int fail_if_exists) __asm__("CopyFileW");
__declspec(dllimport) int __stdcall snc_w_CreateHardLinkW(const snc_wchar *link, const snc_wchar *existing, void *security) __asm__("CreateHardLinkW");
__declspec(dllimport) void *__stdcall snc_w_FindFirstFileW(const snc_wchar *pattern, snc_find_data *data) __asm__("FindFirstFileW");
__declspec(dllimport) int __stdcall snc_w_FindNextFileW(void *find, snc_find_data *data) __asm__("FindNextFileW");
__declspec(dllimport) int __stdcall snc_w_FindClose(void *find) __asm__("FindClose");

__declspec(dllimport) unsigned long __stdcall snc_w_GetCurrentDirectoryW(unsigned long size, snc_wchar *buffer) __asm__("GetCurrentDirectoryW");
__declspec(dllimport) int __stdcall snc_w_SetCurrentDirectoryW(const snc_wchar *path) __asm__("SetCurrentDirectoryW");
__declspec(dllimport) unsigned long __stdcall snc_w_GetTempPathW(unsigned long size, snc_wchar *buffer) __asm__("GetTempPathW");
__declspec(dllimport) unsigned long __stdcall snc_w_GetEnvironmentVariableW(const snc_wchar *name, snc_wchar *buffer,
    unsigned long size) __asm__("GetEnvironmentVariableW");
__declspec(dllimport) int __stdcall snc_w_SetEnvironmentVariableW(const snc_wchar *name, const snc_wchar *value) __asm__("SetEnvironmentVariableW");
__declspec(dllimport) unsigned long __stdcall snc_w_GetCurrentProcessId(void) __asm__("GetCurrentProcessId");
__declspec(dllimport) int __stdcall snc_w_K32EnumProcesses(unsigned long *ids, unsigned long size, unsigned long *used) __asm__("K32EnumProcesses");
__declspec(dllimport) void *__stdcall snc_w_OpenProcess(unsigned long access, int inherit, unsigned long id) __asm__("OpenProcess");
__declspec(dllimport) int __stdcall snc_w_QueryFullProcessImageNameW(void *process, unsigned long flags, snc_wchar *name,
    unsigned long *size) __asm__("QueryFullProcessImageNameW");
__declspec(dllimport) int __stdcall snc_w_CompareStringOrdinal(const snc_wchar *a, int a_len, const snc_wchar *b, int b_len,
    int ignore_case) __asm__("CompareStringOrdinal");

__declspec(dllimport) int __stdcall snc_w_CreatePipe(void **read, void **write, snc_security *security, unsigned long size) __asm__("CreatePipe");
__declspec(dllimport) int __stdcall snc_w_SetHandleInformation(void *handle, unsigned long mask, unsigned long flags) __asm__("SetHandleInformation");
__declspec(dllimport) int __stdcall snc_w_PeekNamedPipe(void *pipe, void *buffer, unsigned long size, unsigned long *read,
    unsigned long *available, unsigned long *left) __asm__("PeekNamedPipe");
__declspec(dllimport) int __stdcall snc_w_CreateProcessW(const snc_wchar *app, snc_wchar *command, snc_security *process,
    snc_security *thread, int inherit, unsigned long flags, void *environment, const snc_wchar *folder,
    snc_startup *startup, snc_process_info *info) __asm__("CreateProcessW");
__declspec(dllimport) int __stdcall snc_w_InitializeProcThreadAttributeList(void *list, unsigned long count,
    unsigned long flags, size_t *size) __asm__("InitializeProcThreadAttributeList");
__declspec(dllimport) int __stdcall snc_w_UpdateProcThreadAttribute(void *list, unsigned long flags, size_t attribute,
    void *value, size_t size, void *previous, size_t *returned) __asm__("UpdateProcThreadAttribute");
__declspec(dllimport) void __stdcall snc_w_DeleteProcThreadAttributeList(void *list) __asm__("DeleteProcThreadAttributeList");
__declspec(dllimport) unsigned long __stdcall snc_w_WaitForSingleObject(void *handle, unsigned long ms) __asm__("WaitForSingleObject");
__declspec(dllimport) unsigned long __stdcall snc_w_WaitForMultipleObjects(unsigned long count, void *const *handles, int all,
    unsigned long ms) __asm__("WaitForMultipleObjects");
__declspec(dllimport) void *__stdcall snc_w_FindFirstChangeNotificationW(const snc_wchar *path, int subtree,
    unsigned long filter) __asm__("FindFirstChangeNotificationW");
__declspec(dllimport) int __stdcall snc_w_FindNextChangeNotification(void *handle) __asm__("FindNextChangeNotification");
__declspec(dllimport) int __stdcall snc_w_FindCloseChangeNotification(void *handle) __asm__("FindCloseChangeNotification");
__declspec(dllimport) int __stdcall snc_w_GetExitCodeProcess(void *process, unsigned long *code) __asm__("GetExitCodeProcess");
__declspec(dllimport) int __stdcall snc_w_TerminateProcess(void *process, unsigned int code) __asm__("TerminateProcess");
__declspec(dllimport) unsigned long __stdcall snc_w_GetProcessId(void *process) __asm__("GetProcessId");
__declspec(dllimport) void *__stdcall snc_w_GetStdHandle(unsigned long which) __asm__("GetStdHandle");
__declspec(dllimport) int __stdcall snc_w_GetConsoleMode(void *console, unsigned long *mode) __asm__("GetConsoleMode");
__declspec(dllimport) int __stdcall snc_w_SetConsoleMode(void *console, unsigned long mode) __asm__("SetConsoleMode");
__declspec(dllimport) void *__stdcall snc_w_CreateThread(void *attributes, size_t stack,
    unsigned long (__stdcall *start)(void *), void *data, unsigned long flags, unsigned long *id) __asm__("CreateThread");
__declspec(dllimport) void __stdcall snc_w_Sleep(unsigned long milliseconds) __asm__("Sleep");
__declspec(dllimport) int __stdcall snc_w_QueryPerformanceCounter(long long *count) __asm__("QueryPerformanceCounter");
__declspec(dllimport) int __stdcall snc_w_QueryPerformanceFrequency(long long *frequency) __asm__("QueryPerformanceFrequency");

// ---- UTF-8 and UTF-16 --------------------------------------------------------------------------

// Returns a malloc'd, zero-terminated UTF-16 copy of `len` bytes of UTF-8. The caller frees it.
// 65001 is CP_UTF8.
static snc_wchar *snc_wide(const char *text, int len)
{
    int n = len > 0 ? snc_w_MultiByteToWideChar(65001, 0, text, len, NULL, 0) : 0;
    snc_wchar *w = (snc_wchar *)malloc(((size_t)n + 1) * sizeof(snc_wchar));
    if (n > 0) snc_w_MultiByteToWideChar(65001, 0, text, len, w, n);
    w[n] = 0;
    return w;
}

// Converts chars UTF-16 units to UTF-8 in out, which holds cap bytes. Returns the number of bytes
// written, with no terminator, or -1 when they do not fit.
static int snc_narrow(const snc_wchar *w, int chars, char *out, int cap)
{
    if (chars == 0) return 0;
    int n = snc_w_WideCharToMultiByte(65001, 0, w, chars, NULL, 0, NULL, NULL);
    if (n > cap) return -1;
    return snc_w_WideCharToMultiByte(65001, 0, w, chars, out, n, NULL, NULL);
}

// ---- Files -------------------------------------------------------------------------------------

// Reads a whole file into a malloc'd buffer followed by 16 zero bytes, so a reader may look a few
// bytes past the end without a bounds check. NULL when the file cannot be opened. The file is
// opened with GENERIC_READ and OPEN_EXISTING, sharing read, write and delete access so other
// processes are not blocked. ReadFile takes a 32-bit size, so the file is read in chunks of at
// most 1 GB; a read error ends the loop early and the bytes read so far are returned.
static unsigned char *snc_read_file(const char *path, int len, long long *size)
{
    snc_wchar *w = snc_wide(path, len);
    void *f = snc_w_CreateFileW(w, 0x80000000UL, 1 | 2 | 4, NULL, 3, 0x80, NULL);
    free(w);
    // INVALID_HANDLE_VALUE
    if (f == (void *)(long long)-1) return NULL;
    long long n = 0;
    if (!snc_w_GetFileSizeEx(f, &n))
    {
        snc_w_CloseHandle(f);
        return NULL;
    }
    unsigned char *data = (unsigned char *)malloc((size_t)n + 16);
    long long got = 0;
    while (got < n)
    {
        unsigned long chunk = n - got > (1 << 30) ? (1 << 30) : (unsigned long)(n - got);
        unsigned long read = 0;
        if (!snc_w_ReadFile(f, data + got, chunk, &read, NULL) || read == 0) break;
        got += read;
    }
    snc_w_CloseHandle(f);
    memset(data + got, 0, 16);
    *size = got;
    return data;
}

// Creates or truncates the file (GENERIC_WRITE, no sharing, CREATE_ALWAYS) and writes size bytes
// in chunks of at most 1 GB. 1 on success, 0 on failure; a failed write may leave the file partly
// written.
static int snc_write_file(const char *path, int len, const unsigned char *data, long long size)
{
    snc_wchar *w = snc_wide(path, len);
    void *f = snc_w_CreateFileW(w, 0x40000000UL, 0, NULL, 2, 0x80, NULL);
    free(w);
    if (f == (void *)(long long)-1) return 0;
    long long done = 0;
    while (done < size)
    {
        unsigned long chunk = size - done > (1 << 30) ? (1 << 30) : (unsigned long)(size - done);
        unsigned long wrote = 0;
        if (!snc_w_WriteFile(f, data + done, chunk, &wrote, NULL) || wrote == 0)
        {
            snc_w_CloseHandle(f);
            return 0;
        }
        done += wrote;
    }
    snc_w_CloseHandle(f);
    return 1;
}

// 0 when nothing is at path, 1 for a file, 2 for a folder (0x10 is FILE_ATTRIBUTE_DIRECTORY).
static int snc_kind(const char *path, int len)
{
    snc_wchar *w = snc_wide(path, len);
    unsigned long a = snc_w_GetFileAttributesW(w);
    free(w);
    if (a == 0xFFFFFFFFUL) return 0;
    return (a & 0x10) ? 2 : 1;
}

// Reads a file's size and last write time. Returns 0 if nothing is at `path`, 1 for a file, 2 for a
// folder. The time counts 100 ns intervals since 0001-01-01 UTC: the FILETIME count since 1601 plus
// 504911232000000000, the number of intervals between the two epochs. base/sys.snail takes file
// stamps from either this function or snc_list_dir, so both must report identical values.
static int snc_stat(const char *path, int len, long long *size, long long *ticks)
{
    snc_wchar *w = snc_wide(path, len);
    snc_attributes a;
    int ok = snc_w_GetFileAttributesExW(w, 0, &a);
    free(w);
    if (!ok)
    {
        *size = 0;
        *ticks = 0;
        return 0;
    }
    *size = ((long long)a.size_high << 32) | a.size_low;
    *ticks = (long long)(((unsigned long long)a.written.high << 32) | a.written.low) + 504911232000000000LL;
    return (a.attributes & 0x10) ? 2 : 1;
}

// Writes the absolute form of `path`, from GetFullPathNameW. Returns the UTF-8 length written to
// out, or -1 on failure, when the result is 4096 UTF-16 units or longer, or when it does not fit in
// cap bytes.
static int snc_full_path(const char *path, int len, char *out, int cap)
{
    snc_wchar *w = snc_wide(path, len);
    snc_wchar buffer[4096];
    unsigned long n = snc_w_GetFullPathNameW(w, 4096, buffer, NULL);
    free(w);
    if (n == 0 || n >= 4096) return -1;
    return snc_narrow(buffer, (int)n, out, cap);
}

// snc_make_dir, snc_delete_file and snc_remove_dir return the Win32 result: nonzero on success.
static int snc_make_dir(const char *path, int len)
{
    snc_wchar *w = snc_wide(path, len);
    int ok = snc_w_CreateDirectoryW(w, NULL);
    free(w);
    return ok;
}

static int snc_delete_file(const char *path, int len)
{
    snc_wchar *w = snc_wide(path, len);
    int ok = snc_w_DeleteFileW(w);
    free(w);
    return ok;
}

static int snc_remove_dir(const char *path, int len)
{
    snc_wchar *w = snc_wide(path, len);
    int ok = snc_w_RemoveDirectoryW(w);
    free(w);
    return ok;
}

// Nonzero when moved. Fails when the destination exists, since MOVEFILE_REPLACE_EXISTING is not
// set.
static int snc_move_file(const char *from, int from_len, const char *to, int to_len)
{
    snc_wchar *a = snc_wide(from, from_len), *b = snc_wide(to, to_len);
    int ok = snc_w_MoveFileExW(a, b, 0);
    free(a);
    free(b);
    return ok;
}

// Nonzero when copied; an existing destination is overwritten. The copy keeps the source's
// attributes and last write time.
static int snc_copy_file(const char *from, int from_len, const char *to, int to_len)
{
    snc_wchar *a = snc_wide(from, from_len), *b = snc_wide(to, to_len);
    int ok = snc_w_CopyFileW(a, b, 0);
    free(a);
    free(b);
    return ok;
}

// Makes `to` another name of the file `from` (a hard link), on the same volume. 1 on success; 0 if
// `to` exists, the volumes differ or the file system has no hard links.
static int snc_link_file(const char *from, int from_len, const char *to, int to_len)
{
    snc_wchar *a = snc_wide(from, from_len), *b = snc_wide(to, to_len);
    int ok = snc_w_CreateHardLinkW(b, a, NULL);
    free(a);
    free(b);
    return ok != 0;
}

// 1 when the file cannot be opened for exclusive writing (GENERIC_WRITE, no sharing,
// OPEN_EXISTING), as when a running program holds it. Any other failure to open, such as a
// missing file or denied access, also gives 1.
static int snc_in_use(const char *path, int len)
{
    snc_wchar *w = snc_wide(path, len);
    void *f = snc_w_CreateFileW(w, 0x40000000UL, 0, NULL, 3, 0x80, NULL);
    free(w);
    if (f == (void *)(long long)-1) return 1;
    snc_w_CloseHandle(f);
    return 0;
}

// Returns the id of a running process whose executable is `path`, or 0 if there is none. Windows
// keeps a running executable from being replaced, so this names what holds it. Processes that may
// not be queried, such as another user's, are passed over.
static int snc_running_as(const char *path, int len)
{
    snc_wchar *w = snc_wide(path, len);
    snc_wchar full[4096], image[4096];
    unsigned long n = snc_w_GetFullPathNameW(w, 4096, full, NULL);
    free(w);
    if (n == 0 || n >= 4096) return 0;
    unsigned long ids[4096], bytes = 0;
    if (!snc_w_K32EnumProcesses(ids, sizeof(ids), &bytes)) return 0;
    unsigned long me = snc_w_GetCurrentProcessId();
    for (unsigned long i = 0; i < bytes / sizeof(ids[0]); i++) {
        if (ids[i] == 0 || ids[i] == me) continue;
        void *p = snc_w_OpenProcess(0x1000UL, 0, ids[i]);  // PROCESS_QUERY_LIMITED_INFORMATION
        if (p == NULL) continue;
        unsigned long size = 4096;
        int named = snc_w_QueryFullProcessImageNameW(p, 0, image, &size);
        snc_w_CloseHandle(p);
        if (named && snc_w_CompareStringOrdinal(image, (int)size, full, (int)n, 1) == 2) return (int)ids[i];
    }
    return 0;
}

// Lists a folder in the order Windows returns its entries, without "." and "..". Returns a
// malloc'd buffer of records with its length in *size, or NULL when the folder cannot be read.
// Each record is the UTF-8 name, a kind byte (1 file, 2 folder), the 8-byte size and 8-byte
// write time exactly as snc_stat reports them, and a zero byte. File names contain no bytes
// below 32, so the kind byte also ends the name.
static unsigned char *snc_list_dir(const char *path, int len, long long *size)
{
    // The search pattern is path\*, with the separator added only when path lacks one.
    char *pattern = (char *)malloc((size_t)len + 3);
    memcpy(pattern, path, (size_t)len);
    int n = len;
    if (n > 0 && pattern[n - 1] != '\\' && pattern[n - 1] != '/') pattern[n++] = '\\';
    pattern[n++] = '*';
    snc_wchar *w = snc_wide(pattern, n);
    free(pattern);
    snc_find_data data;
    void *find = snc_w_FindFirstFileW(w, &data);
    free(w);
    if (find == (void *)(long long)-1) return NULL;
    long long cap = 4096, used = 0;
    unsigned char *out = (unsigned char *)malloc((size_t)cap);
    do
    {
        int chars = 0;
        while (data.name[chars]) chars++;
        if ((chars == 1 && data.name[0] == '.') || (chars == 2 && data.name[0] == '.' && data.name[1] == '.'))
            continue;

        // A UTF-16 unit becomes at most 3 UTF-8 bytes, and the rest of the record takes 18.
        if (used + chars * 3 + 20 > cap)
        {
            while (used + chars * 3 + 20 > cap) cap *= 2;
            out = (unsigned char *)realloc(out, (size_t)cap);
        }
        int bytes = snc_narrow(data.name, chars, (char *)out + used, (int)(cap - used));
        used += bytes;
        out[used++] = (data.attributes & 0x10) ? 2 : 1;
        long long length = ((long long)data.size_high << 32) | data.size_low;
        long long ticks = (long long)(((unsigned long long)data.written.high << 32) | data.written.low)
            + 504911232000000000LL;
        memcpy(out + used, &length, 8);
        memcpy(out + used + 8, &ticks, 8);
        used += 16;
        out[used++] = 0;
    }
    while (snc_w_FindNextFileW(find, &data));
    snc_w_FindClose(find);
    *size = used;
    return out;
}

// ---- Process environment -----------------------------------------------------------------------

// snc_cwd and snc_temp_dir return the UTF-8 length written to out, or -1 on failure, when the
// path is 4096 UTF-16 units or longer, or when it does not fit in cap bytes. The temporary folder
// path ends with a backslash.
static int snc_cwd(char *out, int cap)
{
    snc_wchar buffer[4096];
    unsigned long n = snc_w_GetCurrentDirectoryW(4096, buffer);
    return n == 0 || n >= 4096 ? -1 : snc_narrow(buffer, (int)n, out, cap);
}

// Makes path the current folder. 1 on success, 0 on failure.
static int snc_set_cwd(const char *path, int len)
{
    snc_wchar *w = snc_wide(path, len);
    int ok = snc_w_SetCurrentDirectoryW(w);
    free(w);
    return ok != 0;
}

static int snc_temp_dir(char *out, int cap)
{
    snc_wchar buffer[4096];
    unsigned long n = snc_w_GetTempPathW(4096, buffer);
    return n == 0 || n >= 4096 ? -1 : snc_narrow(buffer, (int)n, out, cap);
}

// Writes an environment variable's value to out as UTF-8 and returns its length, or -1 when the
// variable is not set or the value does not fit in cap bytes. An empty value also gives -1, since
// GetEnvironmentVariableW returns 0 for it. A value holds at most 32767 UTF-16 units.
static int snc_env(const char *name, int len, char *out, int cap)
{
    snc_wchar *w = snc_wide(name, len);
    snc_wchar buffer[32768];
    unsigned long n = snc_w_GetEnvironmentVariableW(w, buffer, 32768);
    free(w);
    if (n == 0 || n >= 32768) return -1;
    return snc_narrow(buffer, (int)n, out, cap);
}

// Applies to this process and to the child processes it starts afterward.
static void snc_set_env(const char *name, int len, const char *value, int value_len)
{
    snc_wchar *a = snc_wide(name, len), *b = snc_wide(value, value_len);
    snc_w_SetEnvironmentVariableW(a, b);
    free(a);
    free(b);
}

// ---- Persistent user environment ---------------------------------------------------------------
// The user's environment variables are values under HKEY_CURRENT_USER\Environment; snailc setup
// adds snailc's folder to PATH there. As these functions are static, clang leaves them out of a
// program that does not call them, so only a program that calls them needs advapi32. user32 is
// loaded only when the change is announced, so no program loads it at startup for this.

__declspec(dllimport) long __stdcall snc_w_RegOpenKeyExW(void *key, const snc_wchar *subkey, unsigned long options,
                                                   unsigned long access, void **result) __asm__("RegOpenKeyExW");
__declspec(dllimport) long __stdcall snc_w_RegQueryValueExW(void *key, const snc_wchar *name, unsigned long *reserved,
                                                      unsigned long *type, unsigned char *data, unsigned long *size) __asm__("RegQueryValueExW");
__declspec(dllimport) long __stdcall snc_w_RegSetValueExW(void *key, const snc_wchar *name, unsigned long reserved,
                                                    unsigned long type, const unsigned char *data, unsigned long size) __asm__("RegSetValueExW");
__declspec(dllimport) long __stdcall snc_w_RegCloseKey(void *key) __asm__("RegCloseKey");
__declspec(dllimport) void *__stdcall snc_w_LoadLibraryA(const char *name) __asm__("LoadLibraryA");
__declspec(dllimport) void *__stdcall snc_w_GetProcAddress(void *module, const char *name) __asm__("GetProcAddress");
typedef long long (__stdcall *snc_send_message_timeout)(void *window, unsigned message, unsigned long long wparam,
                                                        long long lparam, unsigned flags, unsigned timeout,
                                                        unsigned long long *result);

// HKEY_CURRENT_USER is the predefined handle 0x80000001, sign-extended to pointer width.
#define SNC_HKEY_CURRENT_USER ((void *)0xFFFFFFFF80000001ULL)
#define SNC_KEY_QUERY_VALUE 0x0001
#define SNC_KEY_SET_VALUE 0x0002
#define SNC_REG_SZ 1
#define SNC_REG_EXPAND_SZ 2

// Reads the user variable name into out as UTF-8. Returns the byte length, or -1 when it is not
// set, is not a string, or does not fit in cap bytes. *kind receives the registry type
// (SNC_REG_SZ or SNC_REG_EXPAND_SZ), which a caller writing the value back should keep.
static int snc_user_env(const char *name, int len, char *out, int cap, int *kind)
{
    void *key = NULL;
    if (snc_w_RegOpenKeyExW(SNC_HKEY_CURRENT_USER, L"Environment", 0, SNC_KEY_QUERY_VALUE, &key) != 0) return -1;
    snc_wchar *w = snc_wide(name, len);
    unsigned long type = 0, size = 0;
    int result = -1;
    if (snc_w_RegQueryValueExW(key, w, NULL, &type, NULL, &size) == 0 && (type == SNC_REG_SZ || type == SNC_REG_EXPAND_SZ))
    {
        snc_wchar *buffer = (snc_wchar *)malloc((size_t)size + sizeof(snc_wchar));
        if (buffer && snc_w_RegQueryValueExW(key, w, NULL, &type, (unsigned char *)buffer, &size) == 0)
        {
            // The stored size may or may not include the terminating zero.
            int chars = (int)(size / sizeof(snc_wchar));
            while (chars > 0 && buffer[chars - 1] == 0) chars--;
            result = snc_narrow(buffer, chars, out, cap);
            *kind = (int)type;
        }
        free(buffer);
    }
    free(w);
    snc_w_RegCloseKey(key);
    return result;
}

// Sets the user variable name to value with registry type kind. Returns 0 on success, -1 otherwise.
static int snc_set_user_env(const char *name, int len, const char *value, int value_len, int kind)
{
    void *key = NULL;
    if (snc_w_RegOpenKeyExW(SNC_HKEY_CURRENT_USER, L"Environment", 0, SNC_KEY_SET_VALUE, &key) != 0) return -1;
    snc_wchar *a = snc_wide(name, len), *b = snc_wide(value, value_len);
    unsigned long chars = 0;
    while (b[chars]) chars++;
    long status = snc_w_RegSetValueExW(key, a, 0, (unsigned long)kind, (const unsigned char *)b,
                                 (chars + 1) * (unsigned long)sizeof(snc_wchar));
    free(a);
    free(b);
    snc_w_RegCloseKey(key);
    return status == 0 ? 0 : -1;
}

// Tells running programs, Explorer in particular, that the user environment changed, so the
// programs they start see the new values. A window that does not respond within 5 s is skipped.
static void snc_environment_changed(void)
{
    void *user32 = snc_w_LoadLibraryA("user32.dll");
    snc_send_message_timeout send = user32 ? (snc_send_message_timeout)snc_w_GetProcAddress(user32, "SendMessageTimeoutW") : 0;
    if (!send) return;
    unsigned long long result = 0;
    // 0xFFFF is HWND_BROADCAST, 0x001A WM_SETTINGCHANGE and 0x0002 SMTO_ABORTIFHUNG.
    send((void *)0xFFFF, 0x001A, 0, (long long)L"Environment", 0x0002, 5000, &result);
}

static int snc_pid(void) { return (int)snc_w_GetCurrentProcessId(); }

// ---- Clock and random bytes --------------------------------------------------------------------

__declspec(dllimport) void __stdcall snc_w_GetSystemTimePreciseAsFileTime(snc_filetime *time) __asm__("GetSystemTimePreciseAsFileTime");
// RtlGenRandom, in advapi32, which runtime/snail.h links.
__declspec(dllimport) unsigned char __stdcall snc_w_SystemFunction036(void *buffer, unsigned long length) __asm__("SystemFunction036");

// Returns the wall-clock time in microseconds since 1970-01-01 UTC. 116444736000000000 ticks of 100
// ns lie between 1601-01-01, where a FILETIME counts from, and 1970-01-01.
static long long snc_wall_us(void)
{
    snc_filetime t;
    snc_w_GetSystemTimePreciseAsFileTime(&t);
    long long ticks = (long long)(((unsigned long long)t.high << 32) | t.low);
    return (ticks - 116444736000000000LL) / 10;
}

// Fills buffer with len bytes from the system's cryptographically secure generator; 0 when it
// fails, which it does not in practice.
static int snc_random(unsigned char *buffer, long long len)
{
    while (len > 0)
    {
        unsigned long n = len > 0x40000000 ? 0x40000000 : (unsigned long)len;
        if (!snc_w_SystemFunction036(buffer, n)) return 0;
        buffer += n;
        len -= n;
    }
    return 1;
}

// Waiting for a change: snc_wait_change returns once *address no longer holds seen, after a
// snc_wake_all on it, or after ms milliseconds, whichever comes first; it may also return early.
// WaitOnAddress (Windows 8 and later) puts the thread to sleep instead of spinning.
#pragma comment(lib, "synchronization")
__declspec(dllimport) int __stdcall snc_w_WaitOnAddress(volatile void *address, void *compare, size_t size, unsigned long ms) __asm__("WaitOnAddress");
__declspec(dllimport) void __stdcall snc_w_WakeByAddressAll(void *address) __asm__("WakeByAddressAll");

static void snc_wait_change(int *address, int seen, int ms)
{
    snc_w_WaitOnAddress(address, &seen, sizeof seen, (unsigned long)ms);
}

static void snc_wake_all(int *address) { snc_w_WakeByAddressAll(address); }

int __cdecl _setmode(int fd, int mode);
int __cdecl _read(int fd, void *buffer, unsigned int count);

// Writes to stdout, or to stderr when to_error is nonzero. Both streams switch to binary mode
// (0x8000, _O_BINARY) on first use, so "\n" is written as is rather than translated to "\r\n";
// anything already buffered in text mode is flushed first. Every write is flushed, so the two
// streams interleave in call order.
// Reads up to len bytes of standard input, in binary mode, waiting only until some are available:
// what a pipe holds, or one line from a console. Returns how many, or 0 at the end of the input.
static long long snc_read_in(unsigned char *buffer, long long len)
{
    static int binary;
    if (!binary)
    {
        _setmode(_fileno(stdin), 0x8000);
        binary = 1;
    }
    int n = _read(_fileno(stdin), buffer, len > 0x40000000 ? 0x40000000u : (unsigned)len);
    return n > 0 ? n : 0;
}

// Returns true if standard error is a console that shows ANSI colors. A console interprets escape
// sequences once ENABLE_VIRTUAL_TERMINAL_PROCESSING (4) is set, which Windows 10 and later allow; a
// pipe or file, as when an editor or a test runner reads the output, has no console mode.
static int snc_stderr_colors(void)
{
    void *h = snc_w_GetStdHandle((unsigned long)-12);
    unsigned long mode;
    if (!h || h == (void *)-1 || !snc_w_GetConsoleMode(h, &mode)) return 0;
    if (mode & 4) return 1;
    return snc_w_SetConsoleMode(h, mode | 4) != 0;
}

static void snc_write_out(int to_error, const unsigned char *text, long long len)
{
    static int binary;
    if (!binary)
    {
        fflush(stdout);
        fflush(stderr);
        _setmode(_fileno(stdout), 0x8000);
        _setmode(_fileno(stderr), 0x8000);
        binary = 1;
    }
    FILE *f = to_error ? stderr : stdout;
    fwrite(text, 1, (size_t)len, f);
    fflush(f);
}

// ---- Child processes ---------------------------------------------------------------------------

typedef struct snc_pipe_reader { void *pipe; unsigned char *data; long long len, cap; } snc_pipe_reader;

// Reads a pipe to end of file into a growing malloc'd buffer, keeping at least 64 KB free for
// each ReadFile. Also a thread entry point.
static unsigned long __stdcall snc_drain(void *p)
{
    snc_pipe_reader *r = (snc_pipe_reader *)p;
    for (;;)
    {
        if (r->len + 65536 > r->cap)
        {
            r->cap = r->cap < 65536 ? 131072 : r->cap * 2;
            r->data = (unsigned char *)realloc(r->data, (size_t)r->cap);
        }
        unsigned long got = 0;
        if (!snc_w_ReadFile(r->pipe, r->data + r->len, 65536, &got, NULL) || got == 0) break;
        r->len += got;
    }
    return 0;
}

typedef struct snc_pipe_writer { void *pipe; const unsigned char *data; long long len; } snc_pipe_writer;

// Thread entry point: writes the child's input in 64 KB chunks, then closes the pipe so the child
// reads end of file.
static unsigned long __stdcall snc_feed(void *p)
{
    snc_pipe_writer *w = (snc_pipe_writer *)p;
    long long done = 0;
    while (done < w->len)
    {
        unsigned long wrote = 0;
        unsigned long chunk = w->len - done > 65536 ? 65536 : (unsigned long)(w->len - done);
        if (!snc_w_WriteFile(w->pipe, w->data + done, chunk, &wrote, NULL) || wrote == 0) break;
        done += wrote;
    }
    snc_w_CloseHandle(w->pipe);
    return 0;
}

// Runs a command line, already quoted, and returns its exit code, or -1 when it cannot start.
// capture: 0 inherits this console; 1 captures stdout and stderr, each into its own malloc'd
// buffer that the caller releases with snc_free; 2 captures stdout and lets stderr through.
// input, when not NULL, is written to the child's stdin, which is then closed.
//
// The child's stdout is drained on the calling thread while stderr and stdin are serviced on
// threads of their own, so a child blocked on one full pipe cannot deadlock against this process
// waiting on another.
//
// Pipes are created inheritable, and a child started with handle inheritance on inherits every
// inheritable handle that exists when it starts. If two threads started children at once, one
// child could inherit the other's pipe ends and hold them open until it exited, so the other's
// reads would not see end of file in time. snc_create_process therefore names the handles each
// child inherits, its three standard handles, in an explicit list, so children start on many
// threads at once without a lock: 32 threads start 128 small programs in 90 ms that way, against
// 500 ms one at a time.

// Starts `command` (a writable copy, as CreateProcessW may change it) with the standard handles in
// `startup`, which must have STARTF_USESTDHANDLES set, and fills `info`. The child inherits exactly
// those handles, each made inheritable here, through PROC_THREAD_ATTRIBUTE_HANDLE_LIST. If none of
// them is a valid handle, as in a program without a console, the child inherits nothing and opens
// its own standard handles. Returns nonzero if the child started.
static int snc_create_process(snc_wchar *command, snc_startup *startup, snc_process_info *info)
{
    void *given[3] = { startup->std_input, startup->std_output, startup->std_error };
    void *handles[3];
    int count = 0;
    for (int i = 0; i < 3; i++)
    {
        void *handle = given[i];
        // NULL and INVALID_HANDLE_VALUE are no handles, and a list may not name one twice.
        if (handle == NULL || handle == (void *)(long long)-1) continue;
        int listed = 0;
        for (int j = 0; j < count; j++)
            if (handles[j] == handle) listed = 1;
        if (listed || !snc_w_SetHandleInformation(handle, 1, 1)) continue;
        handles[count++] = handle;
    }
    size_t size = 0;
    void *list = NULL;
    if (count > 0)
    {
        snc_w_InitializeProcThreadAttributeList(NULL, 1, 0, &size);
        list = malloc(size);
        if (list && !snc_w_InitializeProcThreadAttributeList(list, 1, 0, &size))
        {
            free(list);
            list = NULL;
        }
        // PROC_THREAD_ATTRIBUTE_HANDLE_LIST
        if (list && !snc_w_UpdateProcThreadAttribute(list, 0, 0x20002, handles, count * sizeof(void *), NULL, NULL))
        {
            snc_w_DeleteProcThreadAttributeList(list);
            free(list);
            list = NULL;
        }
    }
    if (!list)
    {
        startup->flags &= ~0x100UL;
        return snc_w_CreateProcessW(NULL, command, NULL, NULL, 0, 0, NULL, NULL, startup, info);
    }
    snc_startup_ex extended;
    memset(&extended, 0, sizeof extended);
    extended.startup = *startup;
    extended.startup.cb = sizeof extended;
    extended.attributes = list;
    // EXTENDED_STARTUPINFO_PRESENT
    int started = snc_w_CreateProcessW(NULL, command, NULL, NULL, 1, 0x80000, NULL, NULL, &extended.startup, info);
    snc_w_DeleteProcThreadAttributeList(list);
    free(list);
    return started;
}

static int snc_run(const char *command, int command_len, int capture, const unsigned char *input, long long input_len,
    unsigned char **out, long long *out_len, unsigned char **err, long long *err_len)
{
    snc_security inherit = { sizeof(snc_security), NULL, 1 };
    void *out_read = NULL, *out_write = NULL, *err_read = NULL, *err_write = NULL, *in_read = NULL, *in_write = NULL;
    snc_startup startup;
    memset(&startup, 0, sizeof startup);
    startup.cb = sizeof startup;

    // With STARTF_USESTDHANDLES the child takes all three standard handles from startup, so the
    // ones not redirected below are this process's own (STD_INPUT_HANDLE -10, STD_OUTPUT_HANDLE
    // -11, STD_ERROR_HANDLE -12).
    startup.flags = 0x100; // STARTF_USESTDHANDLES
    startup.std_input = snc_w_GetStdHandle((unsigned long)-10);
    startup.std_output = snc_w_GetStdHandle((unsigned long)-11);
    startup.std_error = snc_w_GetStdHandle((unsigned long)-12);

    // This process's end of each pipe is made non-inheritable (HANDLE_FLAG_INHERIT is 1).
    if (capture)
    {
        snc_w_CreatePipe(&out_read, &out_write, &inherit, 0);
        snc_w_SetHandleInformation(out_read, 1, 0);
        startup.std_output = out_write;
        if (capture == 1)
        {
            snc_w_CreatePipe(&err_read, &err_write, &inherit, 0);
            snc_w_SetHandleInformation(err_read, 1, 0);
            startup.std_error = err_write;
        }
    }
    if (input)
    {
        snc_w_CreatePipe(&in_read, &in_write, &inherit, 0);
        snc_w_SetHandleInformation(in_write, 1, 0);
        startup.std_input = in_read;
    }

    // CreateProcessW may modify the command line, so it gets snc_wide's writable copy.
    snc_wchar *w = snc_wide(command, command_len);
    snc_process_info info;
    memset(&info, 0, sizeof info);
    int started = snc_create_process(w, &startup, &info);
    free(w);
    if (out_write) snc_w_CloseHandle(out_write);
    if (err_write) snc_w_CloseHandle(err_write);
    if (in_read) snc_w_CloseHandle(in_read);
    if (!started)
    {
        if (out_read) snc_w_CloseHandle(out_read);
        if (err_read) snc_w_CloseHandle(err_read);
        if (in_write) snc_w_CloseHandle(in_write);
        return -1;
    }

    snc_pipe_reader o = { out_read, NULL, 0, 0 }, e = { err_read, NULL, 0, 0 };
    snc_pipe_writer i = { in_write, input, input_len };
    void *threads[3];
    int count = 0;
    if (in_write) threads[count++] = snc_w_CreateThread(NULL, 0, snc_feed, &i, 0, NULL);
    if (err_read) threads[count++] = snc_w_CreateThread(NULL, 0, snc_drain, &e, 0, NULL);
    if (out_read) snc_drain(&o);
    for (int t = 0; t < count; t++)
    {
        snc_w_WaitForSingleObject(threads[t], 0xFFFFFFFFUL);
        snc_w_CloseHandle(threads[t]);
    }
    snc_w_WaitForSingleObject(info.process, 0xFFFFFFFFUL);
    unsigned long code = 1;
    snc_w_GetExitCodeProcess(info.process, &code);
    snc_w_CloseHandle(info.process);
    snc_w_CloseHandle(info.thread);
    if (out_read) snc_w_CloseHandle(out_read);
    if (err_read) snc_w_CloseHandle(err_read);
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
    return (int)code;
}

// Starts a command attached to this console and returns at once with its process handle, or 0
// when it cannot start. snc_ended tells when it has exited and snc_stop ends it.
static long long snc_start(const char *command, int command_len)
{
    snc_startup startup;
    memset(&startup, 0, sizeof startup);
    startup.cb = sizeof startup;
    startup.flags = 0x100; // STARTF_USESTDHANDLES
    startup.std_input = snc_w_GetStdHandle((unsigned long)-10);
    startup.std_output = snc_w_GetStdHandle((unsigned long)-11);
    startup.std_error = snc_w_GetStdHandle((unsigned long)-12);
    snc_wchar *w = snc_wide(command, command_len);
    snc_process_info info;
    memset(&info, 0, sizeof info);
    int started = snc_create_process(w, &startup, &info);
    free(w);
    if (!started) return 0;
    snc_w_CloseHandle(info.thread);
    return (long long)info.process;
}

// Starts a command that goes on after this process ends: with a console of its own that has no
// window (CREATE_NO_WINDOW), which the programs it starts share, as without one each of them would
// get a console of its own, which took clang 10 ms a run; in a process group of its own
// (CREATE_NEW_PROCESS_GROUP); out of this process's job where the job lets it go
// (CREATE_BREAKAWAY_FROM_JOB); and with no standard handles or other handles inherited. 1 if it
// started.
static int snc_start_detached(const char *command, int command_len)
{
    snc_startup startup;
    memset(&startup, 0, sizeof startup);
    startup.cb = sizeof startup;
    snc_wchar *w = snc_wide(command, command_len);
    snc_process_info info;
    memset(&info, 0, sizeof info);
    int started = snc_w_CreateProcessW(NULL, w, NULL, NULL, 0, 0x08000000 | 0x200 | 0x01000000, NULL, NULL, &startup, &info);
    if (!started) started = snc_w_CreateProcessW(NULL, w, NULL, NULL, 0, 0x08000000 | 0x200, NULL, NULL, &startup, &info);
    free(w);
    if (!started) return 0;
    snc_w_CloseHandle(info.thread);
    snc_w_CloseHandle(info.process);
    return 1;
}

// Returns true if the process has exited, waiting up to `ms` for it to. Its exit code goes to
// `*code`.
static int snc_ended(long long process, int ms, int *code)
{
    if (snc_w_WaitForSingleObject((void *)process, (unsigned long)ms) != 0) return 0;
    unsigned long c = 1;
    snc_w_GetExitCodeProcess((void *)process, &c);
    *code = (int)c;
    return 1;
}

// Ends the process and waits until it has.
static void snc_stop(long long process)
{
    snc_w_TerminateProcess((void *)process, 1);
    snc_w_WaitForSingleObject((void *)process, 0xFFFFFFFFUL);
}

// Returns the id of the process that a handle from snc_start names.
static int snc_process_id(long long process) { return (int)snc_w_GetProcessId((void *)process); }

// The change notifications of a FolderWatch (base/sys.snail), one per folder.
typedef struct snc_watch {
    int count;
    void *handles[63];
} snc_watch;

// Starts a change notification for each folder in `paths`, one per line, up to 63, the most that
// WaitForMultipleObjects waits on besides a process. Returns the watch, or 0 if no folder could be
// watched.
static long long snc_watch_folders(const char *paths, int len)
{
    snc_watch *watch = (snc_watch *)calloc(1, sizeof(snc_watch));
    int start = 0;
    for (int i = 0; i <= len && watch->count < 63; i++)
    {
        if (i < len && paths[i] != '\n') continue;
        if (i > start)
        {
            snc_wchar *w = snc_wide(paths + start, i - start);
            // FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE
            void *handle = snc_w_FindFirstChangeNotificationW(w, 0, 0x01 | 0x08 | 0x10);
            free(w);
            if (handle != (void *)(long long)-1) watch->handles[watch->count++] = handle;
        }
        start = i + 1;
    }
    if (watch->count == 0)
    {
        free(watch);
        return 0;
    }
    return (long long)watch;
}

// Waits up to `ms` for a change in a watched folder or for `process` (0 for none) to end. Returns 1
// for a change, whose notification is armed again, 2 if the process ended, 0 when the time ran out.
static int snc_watch_wait(long long watch_handle, long long process, int ms)
{
    snc_watch *watch = (snc_watch *)watch_handle;
    void *handles[64];
    unsigned long count = 0;
    if (watch)
        for (int i = 0; i < watch->count; i++) handles[count++] = watch->handles[i];
    if (process) handles[count++] = (void *)process;
    if (count == 0)
    {
        snc_w_Sleep((unsigned long)ms);
        return 0;
    }
    unsigned long result = snc_w_WaitForMultipleObjects(count, handles, 0, (unsigned long)ms);
    if (result >= count) return 0;
    if (process && result == count - 1) return 2;
    snc_w_FindNextChangeNotification(watch->handles[result]);
    return 1;
}

// Ends a watch's change notifications.
static void snc_watch_close(long long watch_handle)
{
    snc_watch *watch = (snc_watch *)watch_handle;
    if (!watch) return;
    for (int i = 0; i < watch->count; i++) snc_w_FindCloseChangeNotification(watch->handles[i]);
    free(watch);
}

// Sets this process's timer resolution to 1 ms with winmm's timeBeginPeriod, which since Windows 10
// (2004) applies to the calling process alone. winmm is loaded only now, so programs that never ask
// do not load it.
static void snc_fine_timer(void)
{
    void *winmm = snc_w_LoadLibraryA("winmm.dll");
    if (!winmm) return;
    typedef unsigned int (__stdcall *snc_time_begin_period)(unsigned int period);
    snc_time_begin_period begin = (snc_time_begin_period)snc_w_GetProcAddress(winmm, "timeBeginPeriod");
    if (begin) begin(1);
}

// Returns true if the process with the id `id` is running. A process that may not be queried, such
// as another user's, counts as not running.
static int snc_process_running(int id)
{
    void *p = snc_w_OpenProcess(0x1000UL, 0, (unsigned long)id);  // PROCESS_QUERY_LIMITED_INFORMATION
    if (p == NULL) return 0;
    unsigned long code = 0;
    int ok = snc_w_GetExitCodeProcess(p, &code);
    snc_w_CloseHandle(p);
    return ok && code == 259;  // STILL_ACTIVE
}

// Releases buffers from snc_read_file, snc_list_dir and snc_run. They come from malloc, not from
// Snail's allocator, so Snail's free must not be used on them.
static void snc_free(void *p) { free(p); }

// ---- Streams -----------------------------------------------------------------------------------
// Files and child processes read and written in pieces (base/stream.snail). A handle is a Win32
// HANDLE as an integer, -1 for none. Reads go straight into the caller's buffer and writes straight
// from it, at most 1 GB per ReadFile or WriteFile, which take 32-bit sizes.

// Opens path. mode 0 reads, sharing read, write and delete access, with FILE_FLAG_SEQUENTIAL_SCAN
// (0x08000000) so Windows reads ahead; 1 creates or truncates the file for writing (CREATE_ALWAYS);
// 2 appends, creating the file if needed (OPEN_ALWAYS with only FILE_APPEND_DATA, 0x4, so every
// write goes to the end). Both write modes share read access, so a log can be read while it is
// written. A folder cannot be opened. -1 on failure.
static long long snc_open(const char *path, int len, int mode)
{
    snc_wchar *w = snc_wide(path, len);
    void *f;
    if (mode == 0)
        f = snc_w_CreateFileW(w, 0x80000000UL, 1 | 2 | 4, NULL, 3, 0x80 | 0x08000000UL, NULL);
    else if (mode == 1)
        f = snc_w_CreateFileW(w, 0x40000000UL, 1, NULL, 2, 0x80, NULL);
    else
        f = snc_w_CreateFileW(w, 0x4UL | 0x00100000UL, 1, NULL, 4, 0x80, NULL);
    free(w);
    return f == (void *)(long long)-1 ? -1 : (long long)f;
}

// Reads until bytes have been read or the stream ends, and returns the number read; -1 on an
// error. A pipe whose writer has closed it reports ERROR_BROKEN_PIPE (109), its end of file.
static long long snc_read(long long handle, unsigned char *buffer, long long bytes)
{
    long long got = 0;
    while (got < bytes)
    {
        unsigned long chunk = bytes - got > (1 << 30) ? (1 << 30) : (unsigned long)(bytes - got);
        unsigned long n = 0;
        if (!snc_w_ReadFile((void *)handle, buffer + got, chunk, &n, NULL))
        {
            if (snc_w_GetLastError() == 109) break;
            return -1;
        }
        if (n == 0) break;
        got += n;
    }
    return got;
}

// Writes all bytes; 1 on success, 0 on an error.
static int snc_write(long long handle, const unsigned char *data, long long bytes)
{
    long long done = 0;
    while (done < bytes)
    {
        unsigned long chunk = bytes - done > (1 << 30) ? (1 << 30) : (unsigned long)(bytes - done);
        unsigned long wrote = 0;
        if (!snc_w_WriteFile((void *)handle, data + done, chunk, &wrote, NULL) || wrote == 0) return 0;
        done += wrote;
    }
    return 1;
}

// Moves to offset bytes from the start (FILE_BEGIN); 1 on success.
static int snc_seek(long long handle, long long offset)
{
    long long position = 0;
    return snc_w_SetFilePointerEx((void *)handle, offset, &position, 0) ? 1 : 0;
}

// Returns the file's size in bytes, or -1 for a pipe or on an error.
static long long snc_size(long long handle)
{
    long long n = 0;
    return snc_w_GetFileSizeEx((void *)handle, &n) ? n : -1;
}

static void snc_close(long long handle) { snc_w_CloseHandle((void *)handle); }

// The bytes an empty file maps to, since Windows cannot map a file of size 0.
static unsigned char snc_empty_map[16];

// Maps a whole file read-only (PAGE_READONLY 2, FILE_MAP_READ 4) and sets *size. The view stays
// valid after its file and mapping handles are closed, until snc_unmap. NULL on failure.
static unsigned char *snc_map(const char *path, int len, long long *size)
{
    *size = 0;
    long long f = snc_open(path, len, 0);
    if (f < 0) return NULL;
    long long n = 0;
    if (!snc_w_GetFileSizeEx((void *)f, &n))
    {
        snc_w_CloseHandle((void *)f);
        return NULL;
    }
    if (n == 0)
    {
        snc_w_CloseHandle((void *)f);
        return snc_empty_map;
    }
    void *mapping = snc_w_CreateFileMappingW((void *)f, NULL, 2, 0, 0, NULL);
    snc_w_CloseHandle((void *)f);
    if (!mapping) return NULL;
    void *view = snc_w_MapViewOfFile(mapping, 4, 0, 0, 0);
    snc_w_CloseHandle(mapping);
    if (!view) return NULL;
    *size = n;
    return (unsigned char *)view;
}

static void snc_unmap(unsigned char *data, long long size)
{
    if (size > 0) snc_w_UnmapViewOfFile(data);
}

// Starts a command line, already quoted, with its standard output going to a pipe that this
// process reads with snc_read, and its standard input and error this process's own. Returns the
// process as an integer handle and the pipe's read end in *output, or -1 when it cannot start.
// The pipe holds 1 MB, so a fast writer rarely waits for its reader. As in snc_run, the child
// inherits only its standard handles.
static long long snc_spawn(const char *command, int command_len, long long *output)
{
    snc_security inherit = { sizeof(snc_security), NULL, 1 };
    void *out_read = NULL, *out_write = NULL;
    if (!snc_w_CreatePipe(&out_read, &out_write, &inherit, 1 << 20)) return -1;
    snc_w_SetHandleInformation(out_read, 1, 0);
    snc_startup startup;
    memset(&startup, 0, sizeof startup);
    startup.cb = sizeof startup;
    startup.flags = 0x100; // STARTF_USESTDHANDLES
    startup.std_input = snc_w_GetStdHandle((unsigned long)-10);
    startup.std_output = out_write;
    startup.std_error = snc_w_GetStdHandle((unsigned long)-12);
    snc_wchar *w = snc_wide(command, command_len);
    snc_process_info info;
    memset(&info, 0, sizeof info);
    int started = snc_create_process(w, &startup, &info);
    free(w);
    snc_w_CloseHandle(out_write);
    if (!started)
    {
        snc_w_CloseHandle(out_read);
        return -1;
    }
    snc_w_CloseHandle(info.thread);
    *output = (long long)out_read;
    return (long long)info.process;
}

// As snc_spawn, with the child's standard error going into the same pipe as its output, and its
// standard input coming from a second pipe, whose write end is returned in *input: a program this
// one talks with, as a hot session talks with its compiler.
static long long snc_spawn_piped(const char *command, int command_len, long long *output, long long *input)
{
    snc_security inherit = { sizeof(snc_security), NULL, 1 };
    void *out_read = NULL, *out_write = NULL, *in_read = NULL, *in_write = NULL;
    if (!snc_w_CreatePipe(&out_read, &out_write, &inherit, 1 << 20)) return -1;
    if (!snc_w_CreatePipe(&in_read, &in_write, &inherit, 1 << 16))
    {
        snc_w_CloseHandle(out_read);
        snc_w_CloseHandle(out_write);
        return -1;
    }
    snc_w_SetHandleInformation(out_read, 1, 0);
    snc_w_SetHandleInformation(in_write, 1, 0);
    snc_startup startup;
    memset(&startup, 0, sizeof startup);
    startup.cb = sizeof startup;
    startup.flags = 0x100; // STARTF_USESTDHANDLES
    startup.std_input = in_read;
    startup.std_output = out_write;
    startup.std_error = out_write;
    snc_wchar *w = snc_wide(command, command_len);
    snc_process_info info;
    memset(&info, 0, sizeof info);
    int started = snc_create_process(w, &startup, &info);
    free(w);
    snc_w_CloseHandle(out_write);
    snc_w_CloseHandle(in_read);
    if (!started)
    {
        snc_w_CloseHandle(out_read);
        snc_w_CloseHandle(in_write);
        return -1;
    }
    snc_w_CloseHandle(info.thread);
    *output = (long long)out_read;
    *input = (long long)in_write;
    return (long long)info.process;
}

// Returns the bytes a pipe holds, which a read takes without waiting: 0 while none has come, -1
// once its writer has closed it and every byte is read, or on an error.
static long long snc_waiting(long long handle)
{
    unsigned long n = 0;
    if (!snc_w_PeekNamedPipe((void *)handle, NULL, 0, NULL, &n, NULL)) return -1;
    return (long long)n;
}

// This process's standard input.
static long long snc_stdin(void) { return (long long)snc_w_GetStdHandle((unsigned long)-10); }

// Waits for a process from snc_spawn to end, releases it, and returns its exit code.
static int snc_wait(long long process)
{
    snc_w_WaitForSingleObject((void *)process, 0xFFFFFFFFUL);
    unsigned long code = 1;
    snc_w_GetExitCodeProcess((void *)process, &code);
    snc_w_CloseHandle((void *)process);
    return (int)code;
}

// Ends a process from snc_spawn at once; snc_wait still releases it.
static void snc_kill(long long process) { snc_w_TerminateProcess((void *)process, 1); }

// Ends this process at once with code, without the C library's and the loaded libraries'
// shutdown, which can wait forever on a driver that has stopped answering.
__declspec(dllimport) void *__stdcall snc_w_GetCurrentProcess(void) __asm__("GetCurrentProcess");
static void snc_quit(int code)
{
    fflush(stdout);
    snc_w_TerminateProcess(snc_w_GetCurrentProcess(), (unsigned int)code);
}

// ---- Sampling profiler -------------------------------------------------------------------------
// For work on snailc's own speed. With SNAILC_PROFILE=<file>, a thread suspends the main thread
// every half millisecond and records its call stack, unwound from the suspended registers;
// unwinding needs the unwind tables that a --debug-info build keeps. At exit the samples go to
// the file, one per line, innermost frame first: an address in snailc.exe as its offset from the
// image base, for llvm-symbolizer to name, and an address in a DLL as the DLL's file name.

// The x86-64 CONTEXT: 1232 bytes, 16-byte aligned. Fields are read by offset: ContextFlags at 48,
// Rsp at 152, Rip at 248.
typedef struct snc_context { unsigned char bytes[1232]; } __attribute__((aligned(16))) snc_context;
__declspec(dllimport) void *__stdcall snc_w_GetCurrentThread(void) __asm__("GetCurrentThread");
__declspec(dllimport) void *__stdcall snc_w_GetCurrentProcess(void) __asm__("GetCurrentProcess");
__declspec(dllimport) int __stdcall snc_w_DuplicateHandle(void *sp, void *sh, void *tp, void **th, unsigned long access,
    int inherit, unsigned long options) __asm__("DuplicateHandle");
__declspec(dllimport) unsigned long __stdcall snc_w_SuspendThread(void *thread) __asm__("SuspendThread");
__declspec(dllimport) unsigned long __stdcall snc_w_ResumeThread(void *thread) __asm__("ResumeThread");
__declspec(dllimport) int __stdcall snc_w_GetThreadContext(void *thread, void *context) __asm__("GetThreadContext");
__declspec(dllimport) void *__stdcall snc_w_GetModuleHandleW(const snc_wchar *name) __asm__("GetModuleHandleW");
__declspec(dllimport) int __stdcall snc_w_GetModuleHandleExW(unsigned long flags, const void *address, void **module) __asm__("GetModuleHandleExW");
__declspec(dllimport) unsigned long __stdcall snc_w_GetModuleFileNameW(void *module, snc_wchar *name, unsigned long size) __asm__("GetModuleFileNameW");
__declspec(dllimport) void *__stdcall snc_w_RtlLookupFunctionEntry(unsigned long long pc, unsigned long long *base,
    void *history) __asm__("RtlLookupFunctionEntry");
__declspec(dllimport) void *__stdcall snc_w_RtlVirtualUnwind(unsigned long type, unsigned long long base,
    unsigned long long pc, void *entry, void *context, void **data, unsigned long long *frame, void *pointers) __asm__("RtlVirtualUnwind");

// The most frames recorded per sample.
#define SNC_FRAMES 48

static void *snc_profiled;
static unsigned long long *snc_samples;  // per sample: the frame count, then the frames
static long long snc_sample_used, snc_sample_cap;
static volatile int snc_profiling;
static char snc_profile_path[1024];

// Sampling stops when the buffer is full or the main thread cannot be suspended.
static unsigned long __stdcall snc_sampler(void *unused)
{
    (void)unused;
    long long frequency, start, now;
    snc_w_QueryPerformanceFrequency(&frequency);
    while (snc_profiling)
    {
        // Sleep(1) lasts a whole timer tick, about 15 ms, so the sampler spins between samples.
        snc_w_QueryPerformanceCounter(&start);
        do snc_w_QueryPerformanceCounter(&now);
        while (now - start < frequency / 2000);

        if (snc_sample_used + SNC_FRAMES + 1 > snc_sample_cap) break;
        if (snc_w_SuspendThread(snc_profiled) == (unsigned long)-1) break;
        snc_context c;
        memset(&c, 0, sizeof c);
        *(unsigned long *)(c.bytes + 48) = 0x100003;  // CONTEXT_CONTROL | CONTEXT_INTEGER

        // Nothing here may take a lock the suspended thread could hold, such as the heap's, so
        // samples go into the buffer allocated before sampling started.
        if (snc_w_GetThreadContext(snc_profiled, &c))
        {
            unsigned long long *count = &snc_samples[snc_sample_used++];
            *count = 0;
            unsigned long long *rip = (unsigned long long *)(c.bytes + 248),
                *rsp = (unsigned long long *)(c.bytes + 152);
            while (*count < SNC_FRAMES && *rip != 0)
            {
                snc_samples[snc_sample_used++] = *rip;
                *count += 1;
                unsigned long long base = 0, frame = 0;
                void *data = NULL;
                void *entry = snc_w_RtlLookupFunctionEntry(*rip, &base, NULL);
                if (entry)
                    snc_w_RtlVirtualUnwind(0, base, *rip, entry, &c, &data, &frame, NULL);
                else
                {
                    // A function without unwind data is a leaf, whose return address is on top
                    // of the stack.
                    *rip = *(unsigned long long *)*rsp;
                    *rsp += 8;
                }
            }
        }
        snc_w_ResumeThread(snc_profiled);
    }
    return 0;
}

// Registered with atexit. Stops the sampler and gives it 5 ms to finish a sample in progress
// before the buffer is written out.
static void snc_profile_dump(void)
{
    snc_profiling = 0;
    snc_w_Sleep(5);
    FILE *f = fopen(snc_profile_path, "w");
    if (!f) return;
    void *exe = snc_w_GetModuleHandleW(NULL);
    for (long long i = 0; i < snc_sample_used;)
    {
        long long n = (long long)snc_samples[i++];
        for (long long k = 0; k < n; k++, i++)
        {
            void *module = NULL;
            // GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT
            snc_w_GetModuleHandleExW(6, (const void *)snc_samples[i], &module);
            if (k) fputc(' ', f);
            if (module == exe)
                fprintf(f, "0x%llx", snc_samples[i] - (unsigned long long)exe);
            else
            {
                snc_wchar w[512];
                char name[1024];
                unsigned long len = module ? snc_w_GetModuleFileNameW(module, w, 512) : 0;
                int bytes = len ? snc_narrow(w, (int)len, name, 1023) : 0;
                name[bytes > 0 ? bytes : 0] = 0;
                const char *last = name;
                for (const char *p = name; *p; p++)
                    if (*p == '\\' || *p == '/') last = p + 1;
                fprintf(f, "@%s", *last ? last : "?");
            }
        }
        fputc('\n', f);
    }
    fclose(f);
}

// Starts the profiler when SNAILC_PROFILE is set. GetCurrentThread returns a pseudo-handle that
// means the calling thread, so the sampler gets a real handle from DuplicateHandle (2 is
// DUPLICATE_SAME_ACCESS). The sample buffer holds 2^24 entries (128 MB).
static void snc_profile_start(void)
{
    unsigned long n = snc_w_GetEnvironmentVariableW(L"SNAILC_PROFILE", NULL, 0);
    if (n == 0) return;
    snc_wchar w[1024];
    n = snc_w_GetEnvironmentVariableW(L"SNAILC_PROFILE", w, 1024);
    snc_narrow(w, (int)n, snc_profile_path, 1023);
    snc_w_DuplicateHandle(snc_w_GetCurrentProcess(), snc_w_GetCurrentThread(), snc_w_GetCurrentProcess(), &snc_profiled, 0, 0, 2);
    snc_sample_cap = 1 << 24;
    snc_samples = (unsigned long long *)malloc((size_t)snc_sample_cap * 8);
    snc_profiling = 1;
    snc_w_CreateThread(NULL, 0, snc_sampler, NULL, 0, NULL);
    atexit(snc_profile_dump);
}

// ---- setjmp and longjmp for snc_try ------------------------------------------------------------
// snc_save and snc_restore are this file's own setjmp and longjmp. The CRT's longjmp unwinds
// through SEH, which needs unwind tables, and release builds leave them out unless debug_info is
// set. clang's __builtin_setjmp saves the frame address, which on Win64 lies 128 bytes below the
// frame pointer the function sets up, and restores it as the frame pointer, so after a jump the
// calling function reads every local from the wrong place. snc_save instead saves every register
// the Win64 ABI makes callee-saved (rbx, rbp, rdi, rsi, r12-r15, xmm6-xmm15), the stack pointer
// and the return address; snc_restore reloads them all and returns from snc_save a second time,
// with 1.

// regs: rbx, rbp, rdi, rsi, r12-r15, the stack pointer after return, the return address.
// xmm: xmm6-xmm15.
typedef struct snc_jump { unsigned long long regs[10]; unsigned char xmm[160]; } snc_jump;

// naked: there is no prologue, so on entry (%rsp) is the return address and 8(%rsp) the caller's
// stack pointer after the return. The argument arrives in rcx (Win64 calling convention).
// returns_twice tells clang that the call can return again, as setjmp does.
__attribute__((naked, returns_twice, noinline)) static int snc_save(snc_jump *j)
{
    __asm__ volatile(
        "movq %rbx, 0(%rcx)\n\t"
        "movq %rbp, 8(%rcx)\n\t"
        "movq %rdi, 16(%rcx)\n\t"
        "movq %rsi, 24(%rcx)\n\t"
        "movq %r12, 32(%rcx)\n\t"
        "movq %r13, 40(%rcx)\n\t"
        "movq %r14, 48(%rcx)\n\t"
        "movq %r15, 56(%rcx)\n\t"
        "leaq 8(%rsp), %rdx\n\t"
        "movq %rdx, 64(%rcx)\n\t"
        "movq (%rsp), %rdx\n\t"
        "movq %rdx, 72(%rcx)\n\t"
        "movdqu %xmm6, 80(%rcx)\n\t"
        "movdqu %xmm7, 96(%rcx)\n\t"
        "movdqu %xmm8, 112(%rcx)\n\t"
        "movdqu %xmm9, 128(%rcx)\n\t"
        "movdqu %xmm10, 144(%rcx)\n\t"
        "movdqu %xmm11, 160(%rcx)\n\t"
        "movdqu %xmm12, 176(%rcx)\n\t"
        "movdqu %xmm13, 192(%rcx)\n\t"
        "movdqu %xmm14, 208(%rcx)\n\t"
        "movdqu %xmm15, 224(%rcx)\n\t"
        "xorl %eax, %eax\n\t"
        "ret\n\t");
}

// Reloads the saved registers and stack pointer, then jumps to the saved return address with
// eax = 1.
__attribute__((naked, noreturn, noinline)) static void snc_restore(snc_jump *j)
{
    __asm__ volatile(
        "movq 0(%rcx), %rbx\n\t"
        "movq 8(%rcx), %rbp\n\t"
        "movq 16(%rcx), %rdi\n\t"
        "movq 24(%rcx), %rsi\n\t"
        "movq 32(%rcx), %r12\n\t"
        "movq 40(%rcx), %r13\n\t"
        "movq 48(%rcx), %r14\n\t"
        "movq 56(%rcx), %r15\n\t"
        "movdqu 80(%rcx), %xmm6\n\t"
        "movdqu 96(%rcx), %xmm7\n\t"
        "movdqu 112(%rcx), %xmm8\n\t"
        "movdqu 128(%rcx), %xmm9\n\t"
        "movdqu 144(%rcx), %xmm10\n\t"
        "movdqu 160(%rcx), %xmm11\n\t"
        "movdqu 176(%rcx), %xmm12\n\t"
        "movdqu 192(%rcx), %xmm13\n\t"
        "movdqu 208(%rcx), %xmm14\n\t"
        "movdqu 224(%rcx), %xmm15\n\t"
        "movq 64(%rcx), %rsp\n\t"
        "movl $1, %eax\n\t"
        "jmpq *72(%rcx)\n\t");
}

// ---- Executable path ---------------------------------------------------------------------------

// Writes this executable's path to out as UTF-8 and returns its length, or -1 on failure, when the
// path is 4096 UTF-16 units or longer, or when it does not fit in cap bytes.
static int snc_self_path(char *out, int cap)
{
    snc_wchar buffer[4096];
    unsigned long n = snc_w_GetModuleFileNameW(NULL, buffer, 4096);
    return n == 0 || n >= 4096 ? -1 : snc_narrow(buffer, (int)n, out, cap);
}

// ---- Crash report folder -----------------------------------------------------------------------
// These run in the runtime's crash handler (sys.h, Crash reports), so they keep their buffers on
// the stack instead of the heap, which the crash may have broken.

__declspec(dllimport) unsigned int __stdcall snc_w_GetACP(void) __asm__("GetACP");

// Returns true if the zero-terminated UTF-16 name `a` sorts before `b`. Report names hold their
// date and time, so this is also the order they were written in.
static int snc_crash_older(const snc_wchar *a, const snc_wchar *b)
{
    while (*a && *a == *b)
    {
        a++;
        b++;
    }
    return *a < *b;
}

// Deletes the oldest crash-*.txt reports in the folder `dir`, `n` UTF-16 units long, and the .dmp
// minidump beside each, until fewer than `keep` reports are left. Stops if one cannot be deleted.
static void snc_crash_prune(const snc_wchar *dir, int n, int keep)
{
    static const char pattern[] = "\\crash-*.txt";
    snc_wchar path[1100];
    if (n + 300 > 1100) return;
    memcpy(path, dir, (size_t)n * sizeof(snc_wchar));
    for (int round = 0; round < 1000; round++)
    {
        for (int i = 0; i < (int)sizeof pattern; i++)
            path[n + i] = (snc_wchar)pattern[i];
        snc_find_data data;
        void *find = snc_w_FindFirstFileW(path, &data);
        if (find == (void *)(long long)-1) return;
        int count = 0;
        snc_wchar oldest[260];
        oldest[0] = 0;
        do
        {
            if (data.attributes & 0x10) continue;
            count++;
            if (!oldest[0] || snc_crash_older(data.name, oldest)) memcpy(oldest, data.name, sizeof oldest);
        }
        while (snc_w_FindNextFileW(find, &data));
        snc_w_FindClose(find);
        if (count < keep) return;

        // dir\oldest, then the same name with .dmp for .txt.
        int length = 0;
        while (oldest[length] && length < 259) length++;
        path[n] = '\\';
        memcpy(path + n + 1, oldest, (size_t)length * sizeof(snc_wchar));
        int end = n + 1 + length;
        path[end] = 0;
        if (!snc_w_DeleteFileW(path)) return;
        if (length > 4)
        {
            path[end - 3] = 'd';
            path[end - 2] = 'm';
            path[end - 1] = 'p';
            snc_w_DeleteFileW(path);
        }
    }
}

// Makes the folder `dir` (UTF-8, zero-terminated) and the folders above it that are missing,
// deletes its oldest reports until fewer than `keep` are left, and writes its path in the ANSI code
// page, which the runtime's fopen takes, to `out`. Returns 0 if the folder cannot be made or its
// path cannot be spelled in that code page.
static int snc_crash_dir(const char *dir, int keep, char *out, int cap)
{
    snc_wchar w[1024];
    int n = snc_w_MultiByteToWideChar(65001, 0, dir, -1, w, 1024) - 1;
    if (n <= 0) return 0;
    while (n > 1 && (w[n - 1] == '\\' || w[n - 1] == '/'))
        w[--n] = 0;
    for (int i = 1; i <= n; i++)
        if (i == n || w[i] == '\\' || w[i] == '/')
        {
            snc_wchar separator = w[i];
            w[i] = 0;
            snc_w_CreateDirectoryW(w, NULL);
            w[i] = separator;
        }
    unsigned long attributes = snc_w_GetFileAttributesW(w);
    if (attributes == 0xFFFFFFFFUL || !(attributes & 0x10)) return 0;
    snc_crash_prune(w, n, keep);
    // A UTF-8 code page has no default character to report.
    int lossy = 0;
    unsigned int page = snc_w_GetACP();
    int bytes = snc_w_WideCharToMultiByte(page, 0, w, n, out, cap - 1, NULL, page == 65001 ? NULL : &lossy);
    if (bytes <= 0 || lossy) return 0;
    out[bytes] = 0;
    return 1;
}
