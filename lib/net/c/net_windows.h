// lib/net on Windows: Winsock sockets on an I/O completion port, declared by hand so no Windows
// header is pulled in, each under a name of its own (sn_net_w_ and the function's) bound to the
// real one by an asm label, so no other header's declaration can clash with it. net_posix.h gives
// Linux the same functions.
#pragma once

typedef unsigned long long sn_net_socket;
#define SN_NET_NO_SOCKET (~0ull)

typedef struct sn_net_wsadata { unsigned short version, high; unsigned short max_sockets, max_udp; char *vendor; char description[257]; char status[129]; } sn_net_wsadata;
typedef struct sn_net_buf { unsigned long len; char *buf; } sn_net_buf;
typedef struct sn_net_overlapped { unsigned long long internal, internal_high; unsigned long offset, offset_high; void *event; } sn_net_overlapped;
typedef struct sn_net_guid { unsigned long a; unsigned short b, c; unsigned char d[8]; } sn_net_guid;
typedef struct sn_net_sockaddr_in { short family; unsigned short port; unsigned char addr[4]; char zero[8]; } sn_net_sockaddr_in;
typedef struct sn_net_sockaddr_in6 { short family; unsigned short port; unsigned long flow; unsigned char addr[16]; unsigned long scope; } sn_net_sockaddr_in6;
typedef struct sn_net_linger { unsigned short on, seconds; } sn_net_linger;
typedef struct sn_net_addrinfo { int flags, family, socktype, protocol; unsigned long long addrlen; char *canonname; void *addr; struct sn_net_addrinfo *next; } sn_net_addrinfo;

#pragma comment(lib, "ws2_32")
__declspec(dllimport) int __stdcall sn_net_w_WSAStartup(unsigned short version, sn_net_wsadata *data) __asm__("WSAStartup");
__declspec(dllimport) sn_net_socket __stdcall sn_net_w_WSASocketW(int af, int type, int protocol, void *info, unsigned group, unsigned long flags) __asm__("WSASocketW");
__declspec(dllimport) int __stdcall sn_net_w_bind(sn_net_socket s, const void *addr, int len) __asm__("bind");
__declspec(dllimport) int __stdcall sn_net_w_listen(sn_net_socket s, int backlog) __asm__("listen");
__declspec(dllimport) int __stdcall sn_net_w_connect(sn_net_socket s, const void *addr, int len) __asm__("connect");
__declspec(dllimport) int __stdcall sn_net_w_closesocket(sn_net_socket s) __asm__("closesocket");
__declspec(dllimport) int __stdcall sn_net_w_shutdown(sn_net_socket s, int how) __asm__("shutdown");
__declspec(dllimport) int __stdcall sn_net_w_setsockopt(sn_net_socket s, int level, int name, const char *value, int len) __asm__("setsockopt");
__declspec(dllimport) int __stdcall sn_net_w_getpeername(sn_net_socket s, void *addr, int *len) __asm__("getpeername");
__declspec(dllimport) int __stdcall sn_net_w_getsockname(sn_net_socket s, void *addr, int *len) __asm__("getsockname");
__declspec(dllimport) int __stdcall sn_net_w_recv(sn_net_socket s, char *buffer, int len, int flags) __asm__("recv");
__declspec(dllimport) int __stdcall sn_net_w_send(sn_net_socket s, const char *buffer, int len, int flags) __asm__("send");
__declspec(dllimport) int __stdcall sn_net_w_WSAGetLastError(void) __asm__("WSAGetLastError");
__declspec(dllimport) void __stdcall sn_net_w_WSASetLastError(int error) __asm__("WSASetLastError");
__declspec(dllimport) int __stdcall sn_net_w_WSAIoctl(sn_net_socket s, unsigned long code, void *in, unsigned long in_len, void *out, unsigned long out_len, unsigned long *returned, void *overlapped, void *routine) __asm__("WSAIoctl");
__declspec(dllimport) int __stdcall sn_net_w_WSARecv(sn_net_socket s, sn_net_buf *bufs, unsigned long count, unsigned long *received, unsigned long *flags, void *overlapped, void *routine) __asm__("WSARecv");
__declspec(dllimport) int __stdcall sn_net_w_WSASend(sn_net_socket s, sn_net_buf *bufs, unsigned long count, unsigned long *sent, unsigned long flags, void *overlapped, void *routine) __asm__("WSASend");
__declspec(dllimport) int __stdcall sn_net_w_inet_pton(int family, const char *text, void *addr) __asm__("inet_pton");
__declspec(dllimport) const char *__stdcall sn_net_w_inet_ntop(int family, const void *addr, char *text, unsigned long long size) __asm__("inet_ntop");
__declspec(dllimport) int __stdcall sn_net_w_getaddrinfo(const char *node, const char *service, const sn_net_addrinfo *hints, sn_net_addrinfo **result) __asm__("getaddrinfo");
__declspec(dllimport) void __stdcall sn_net_w_freeaddrinfo(sn_net_addrinfo *info) __asm__("freeaddrinfo");
__declspec(dllimport) void *__stdcall sn_net_w_CreateIoCompletionPort(void *file, void *port, unsigned long long key, unsigned long threads) __asm__("CreateIoCompletionPort");
__declspec(dllimport) int __stdcall sn_net_w_GetQueuedCompletionStatus(void *port, unsigned long *bytes, unsigned long long *key, void **overlapped, unsigned long ms) __asm__("GetQueuedCompletionStatus");
__declspec(dllimport) int __stdcall sn_net_w_PostQueuedCompletionStatus(void *port, unsigned long bytes, unsigned long long key, void *overlapped) __asm__("PostQueuedCompletionStatus");
__declspec(dllimport) int __stdcall sn_net_w_CloseHandle(void *handle) __asm__("CloseHandle");
__declspec(dllimport) int __stdcall sn_net_w_CancelIoEx(void *file, void *overlapped) __asm__("CancelIoEx");
__declspec(dllimport) int __stdcall sn_net_w_ReadFile(void *file, void *buffer, unsigned long size, unsigned long *read, void *overlapped) __asm__("ReadFile");
__declspec(dllimport) void *__stdcall sn_net_w_CreateFileW(const unsigned short *path, unsigned long access, unsigned long share, void *security, unsigned long disposition, unsigned long flags, void *from) __asm__("CreateFileW");
__declspec(dllimport) int __stdcall sn_net_w_GetFileSizeEx(void *file, long long *size) __asm__("GetFileSizeEx");
__declspec(dllimport) int __stdcall sn_net_w_MultiByteToWideChar(unsigned int page, unsigned long flags, const char *text, int bytes, unsigned short *wide, int chars) __asm__("MultiByteToWideChar");
__declspec(dllimport) int __stdcall sn_net_w_SetHandleInformation(void *object, unsigned long mask, unsigned long flags) __asm__("SetHandleInformation");

typedef int (__stdcall *sn_net_acceptex_fn)(sn_net_socket listener, sn_net_socket accepted, void *buffer, unsigned long data, unsigned long local, unsigned long remote, unsigned long *received, void *overlapped);

// One operation in flight on a socket. The overlapped block comes first, so the pointer the
// completion port hands back is the operation itself.
typedef struct sn_net_io {
    sn_net_overlapped overlapped;
    void *owner;
    int op;
    sn_net_socket accepted;
    char addresses[2 * (sizeof(sn_net_sockaddr_in6) + 16)];
} sn_net_io;

static sn_net_acceptex_fn sn_net_acceptex;
static int sn_net_family;

static int sn_net_start(void)
{
    static int started;
    if (started) return 1;
    sn_net_wsadata data;
    started = sn_net_w_WSAStartup(0x0202, &data) == 0;
    return started;
}

// addr (an IPv4 or IPv6 literal) and port as a socket address; its family, or 0 for other text.
static int sn_net_address(const char *addr, int addr_len, int port, sn_net_sockaddr_in6 *out, int *len)
{
    char text[64];
    if (addr_len <= 0 || addr_len >= 64) return 0;
    for (int i = 0; i < addr_len; i++) text[i] = addr[i];
    text[addr_len] = 0;
    sn_net_sockaddr_in6 zero = {0};
    *out = zero;
    sn_net_sockaddr_in *a4 = (sn_net_sockaddr_in *)out;
    if (sn_net_w_inet_pton(2, text, a4->addr) == 1) {
        a4->family = 2;
        a4->port = (unsigned short)((port >> 8) | (port << 8));
        *len = sizeof(sn_net_sockaddr_in);
        return 2;
    }
    if (sn_net_w_inet_pton(23, text, out->addr) == 1) {
        out->family = 23;
        out->port = (unsigned short)((port >> 8) | (port << 8));
        *len = sizeof(sn_net_sockaddr_in6);
        return 23;
    }
    return 0;
}

// Opens a listening socket on `addr` and `port` and returns it, or SN_NET_NO_SOCKET if it cannot.
// Port 0 takes a free port, which `sn_net_local_port` tells.
static sn_net_socket sn_net_listen(const char *addr, int addr_len, int port, int backlog)
{
    sn_net_sockaddr_in6 where;
    int len = 0;
    int family = sn_net_address(addr, addr_len, port, &where, &len);
    if (!family) return SN_NET_NO_SOCKET;
    sn_net_socket s = sn_net_w_WSASocketW(family, 1, 6, 0, 0, 0x81);
    if (s == SN_NET_NO_SOCKET) return s;
    int on = 1;
    sn_net_w_setsockopt(s, 0xffff, ~4, (const char *)&on, sizeof on); // SO_EXCLUSIVEADDRUSE: no one else binds this port
    if (sn_net_w_bind(s, &where, len) != 0 || sn_net_w_listen(s, backlog) != 0) {
        int error = sn_net_w_WSAGetLastError(); // closesocket clears it, and the caller reports it
        sn_net_w_closesocket(s);
        sn_net_w_WSASetLastError(error);
        return SN_NET_NO_SOCKET;
    }
    sn_net_guid id = { 0xb5367df1, 0xcbac, 0x11cf, { 0x95, 0xca, 0x00, 0x80, 0x5f, 0x48, 0xa1, 0x92 } };
    unsigned long got = 0;
    if (sn_net_w_WSAIoctl(s, 0xC8000006, &id, sizeof id, &sn_net_acceptex, sizeof sn_net_acceptex, &got, 0, 0) != 0) {
        sn_net_w_closesocket(s);
        return SN_NET_NO_SOCKET;
    }
    sn_net_family = family;
    return s;
}

// Returns the port a socket is bound to, or -1.
static int sn_net_local_port(sn_net_socket s)
{
    sn_net_sockaddr_in6 a = {0};
    int len = sizeof a;
    if (sn_net_w_getsockname(s, &a, &len) != 0) return -1;
    return (int)(((a.port & 0xff) << 8) | (a.port >> 8));
}

static void *sn_net_port_new(void) { return sn_net_w_CreateIoCompletionPort((void *)(long long)-1, 0, 0, 0); }

static int sn_net_port_add(void *port, sn_net_socket s, unsigned long long key)
{
    return sn_net_w_CreateIoCompletionPort((void *)s, port, key, 0) != 0;
}

// Closes a port. No thread may wait on it, and no operation may be in flight on its sockets.
static void sn_net_port_free(void *port) { if (port) sn_net_w_CloseHandle(port); }

static void *sn_net_io_new(void *owner, int op)
{
    sn_net_io *io = (sn_net_io *)calloc(1, sizeof(sn_net_io));
    if (io) { io->owner = owner; io->op = op; }
    return io;
}

static void sn_net_io_free(void *io) { free(io); }
static void *sn_net_io_owner(void *io) { return ((sn_net_io *)io)->owner; }
static int sn_net_io_op(void *io) { return ((sn_net_io *)io)->op; }
static sn_net_socket sn_net_io_accepted(void *io) { return ((sn_net_io *)io)->accepted; }

static void sn_net_io_clear(sn_net_io *io)
{
    sn_net_overlapped zero = {0};
    io->overlapped = zero;
}

// Posts an accept: 1 posted, 0 failed.
static int sn_net_accept(void *port, sn_net_socket listener, void *block)
{
    (void)port;
    sn_net_io *io = (sn_net_io *)block;
    sn_net_io_clear(io);
    io->accepted = sn_net_w_WSASocketW(sn_net_family, 1, 6, 0, 0, 0x81);
    if (io->accepted == SN_NET_NO_SOCKET) return 0;
    unsigned long got = 0;
    int part = (int)sizeof(sn_net_sockaddr_in6) + 16;
    if (sn_net_acceptex(listener, io->accepted, io->addresses, 0, part, part, &got, &io->overlapped)) return 1;
    if (sn_net_w_WSAGetLastError() == 997) return 1;
    sn_net_w_closesocket(io->accepted);
    io->accepted = SN_NET_NO_SOCKET;
    return 0;
}

// Returns 1 if closing a listener finishes the accepts posted on it, each as a failed operation
// that sn_net_wait gives back. It does here, and the system uses an accept's io block until then.
static int sn_net_accepts_finish(void) { return 1; }

// Makes an accepted socket a full socket of the listener, with no delay on small writes.
static int sn_net_accepted(sn_net_socket listener, sn_net_socket s)
{
    if (sn_net_w_setsockopt(s, 0xffff, 0x700B, (const char *)&listener, sizeof listener) != 0) return 0; // SO_UPDATE_ACCEPT_CONTEXT
    int on = 1;
    sn_net_w_setsockopt(s, 6, 1, (const char *)&on, sizeof on); // TCP_NODELAY
    sn_net_w_SetHandleInformation((void *)s, 1, 0); // not inherited by child processes
    return 1;
}

static int sn_net_recv(sn_net_socket s, void *buffer, long long size, void *block)
{
    sn_net_io *io = (sn_net_io *)block;
    sn_net_io_clear(io);
    sn_net_buf b = { (unsigned long)size, (char *)buffer };
    unsigned long flags = 0, got = 0;
    if (sn_net_w_WSARecv(s, &b, 1, &got, &flags, &io->overlapped, 0) == 0) return 1;
    return sn_net_w_WSAGetLastError() == 997;
}

static int sn_net_send(sn_net_socket s, const void *data, long long size, void *block)
{
    sn_net_io *io = (sn_net_io *)block;
    sn_net_io_clear(io);
    sn_net_buf b = { (unsigned long)size, (char *)data };
    unsigned long sent = 0;
    if (sn_net_w_WSASend(s, &b, 1, &sent, 0, &io->overlapped, 0) == 0) return 1;
    return sn_net_w_WSAGetLastError() == 997;
}

// Waits for one finished operation. 1: it succeeded, 0: it failed (bytes is 0), -1: nothing in ms
// or a wake, whose key is set.
static int sn_net_wait(void *port, int ms, unsigned long long *key, long long *bytes, void **io)
{
    unsigned long n = 0;
    void *o = 0;
    *key = 0;
    int ok = sn_net_w_GetQueuedCompletionStatus(port, &n, key, &o, (unsigned long)ms);
    *io = o;
    *bytes = (long long)n;
    if (!o) return -1;
    return ok ? 1 : 0;
}

static int sn_net_wake(void *port, unsigned long long key) { return sn_net_w_PostQueuedCompletionStatus(port, 0, key, 0); }

static void sn_net_close(sn_net_socket s) { if (s != SN_NET_NO_SOCKET) sn_net_w_closesocket(s); }

// Stops a socket's traffic both ways, so whatever is waiting on it finishes with an error. The
// shutdown alone leaves a receive waiting for as long as the peer stays silent, so the operations
// in flight are canceled too.
static void sn_net_stop(sn_net_socket s)
{
    sn_net_w_shutdown(s, 2);
    sn_net_w_CancelIoEx((void *)s, 0);
}

// Ends the sending side: the peer reads what was sent, then sees the end of the stream.
static void sn_net_shutdown_send(sn_net_socket s) { sn_net_w_shutdown(s, 1); }

// Closes at once with a reset, for a connection that broke the protocol.
static void sn_net_abort(sn_net_socket s)
{
    sn_net_linger l = { 1, 0 };
    sn_net_w_setsockopt(s, 0xffff, 0x0080, (const char *)&l, sizeof l);
    sn_net_w_closesocket(s);
}

// Writes the peer's address as text to `text` and sets `*loopback` if it is this machine
// (127.0.0.0/8 or ::1, or an IPv4 loopback address carried in IPv6).
static int sn_net_peer(sn_net_socket s, char *text, int room, int *loopback)
{
    sn_net_sockaddr_in6 a = {0};
    int len = sizeof a;
    *loopback = 0;
    text[0] = 0;
    if (sn_net_w_getpeername(s, &a, &len) != 0) return 0;
    if (a.family == 2) {
        sn_net_sockaddr_in *a4 = (sn_net_sockaddr_in *)&a;
        *loopback = a4->addr[0] == 127;
        if (!sn_net_w_inet_ntop(2, a4->addr, text, (unsigned long long)room)) return 0;
    } else {
        int mapped = 1;
        for (int i = 0; i < 10; i++) if (a.addr[i]) mapped = 0;
        if (a.addr[10] != 0xff || a.addr[11] != 0xff) mapped = 0;
        if (mapped) {
            *loopback = a.addr[12] == 127;
            if (!sn_net_w_inet_ntop(2, a.addr + 12, text, (unsigned long long)room)) return 0;
        } else {
            int one = a.addr[15] == 1;
            for (int i = 0; i < 15; i++) if (a.addr[i]) one = 0;
            *loopback = one;
            if (!sn_net_w_inet_ntop(23, a.addr, text, (unsigned long long)room)) return 0;
        }
    }
    int n = 0;
    while (n < room && text[n]) n++;
    return n;
}

static int sn_net_last_error(void) { return sn_net_w_WSAGetLastError(); }

// ---- Blocking client sockets ----

// Connects to `host` (a name or an address) and `port`, waiting, and returns the socket, or
// SN_NET_NO_SOCKET.
static sn_net_socket sn_net_connect(const char *host, int host_len, int port)
{
    char name[256], service[16];
    if (host_len <= 0 || host_len >= 256) return SN_NET_NO_SOCKET;
    for (int i = 0; i < host_len; i++) name[i] = host[i];
    name[host_len] = 0;
    int n = 0;
    char digits[16];
    int p = port;
    do { digits[n++] = (char)('0' + p % 10); p /= 10; } while (p && n < 15);
    for (int i = 0; i < n; i++) service[i] = digits[n - 1 - i];
    service[n] = 0;
    sn_net_addrinfo hints = {0};
    hints.socktype = 1;
    sn_net_addrinfo *found = 0;
    if (sn_net_w_getaddrinfo(name, service, &hints, &found) != 0) return SN_NET_NO_SOCKET;
    sn_net_socket s = SN_NET_NO_SOCKET;
    for (sn_net_addrinfo *a = found; a; a = a->next) {
        s = sn_net_w_WSASocketW(a->family, a->socktype, a->protocol, 0, 0, 0x80);
        if (s == SN_NET_NO_SOCKET) continue;
        if (sn_net_w_connect(s, a->addr, (int)a->addrlen) == 0) break;
        sn_net_w_closesocket(s);
        s = SN_NET_NO_SOCKET;
    }
    sn_net_w_freeaddrinfo(found);
    if (s != SN_NET_NO_SOCKET) {
        int on = 1;
        sn_net_w_setsockopt(s, 6, 1, (const char *)&on, sizeof on);
    }
    return s;
}

// Sends size bytes, waiting: how many went, or -1.
static long long sn_net_send_wait(sn_net_socket s, const void *data, long long size)
{
    long long done = 0;
    while (done < size) {
        long long left = size - done;
        int part = left > 0x40000000 ? 0x40000000 : (int)left;
        int n = sn_net_w_send(s, (const char *)data + done, part, 0);
        if (n <= 0) return done > 0 ? done : -1;
        done += n;
    }
    return done;
}

// Receives up to size bytes, waiting for some: how many came, 0 at the end of the stream, -1 on
// an error.
static long long sn_net_recv_wait(sn_net_socket s, void *buffer, long long size)
{
    int n = sn_net_w_recv(s, (char *)buffer, size > 0x40000000 ? 0x40000000 : (int)size, 0);
    return n < 0 ? -1 : n;
}

// Waits at most ms for each receive, 0 for no limit.
static void sn_net_recv_timeout(sn_net_socket s, int ms)
{
    unsigned long t = (unsigned long)ms;
    sn_net_w_setsockopt(s, 0xffff, 0x1006, (const char *)&t, sizeof t); // SO_RCVTIMEO
}

// ---- Files read for streamed answers ----

// Opens a file (a UTF-8 path) to read, letting others read, write, rename or delete it meanwhile.
// Gives the handle, or null.
static void *sn_net_open_read(const char *path, int len)
{
    unsigned short wide[1024];
    if (len <= 0) return 0;
    int n = sn_net_w_MultiByteToWideChar(65001, 0, path, len, wide, 1023);
    if (n <= 0) return 0;
    wide[n] = 0;
    void *file = sn_net_w_CreateFileW(wide, 0x80000000ul, 7, 0, 3, 0x80, 0);
    return file == (void *)(long long)-1 ? 0 : file;
}

static long long sn_net_file_size(void *file)
{
    long long size = 0;
    if (!sn_net_w_GetFileSizeEx(file, &size)) return -1;
    return size;
}

static void sn_net_file_close(void *file) { if (file) sn_net_w_CloseHandle(file); }

// Reads size bytes of an open file from at, as several threads may at once. Gives how many it
// read: fewer only at the end of the file or on an error.
static long long sn_net_read_at(void *file, long long at, void *buffer, long long size)
{
    long long done = 0;
    while (done < size) {
        sn_net_overlapped where = {0};
        long long spot = at + done;
        where.offset = (unsigned long)spot;
        where.offset_high = (unsigned long)(spot >> 32);
        long long left = size - done;
        unsigned long part = left > 0x40000000 ? 0x40000000 : (unsigned long)left;
        unsigned long got = 0;
        if (!sn_net_w_ReadFile(file, (char *)buffer + done, part, &got, &where) || got == 0) break;
        done += got;
    }
    return done;
}
