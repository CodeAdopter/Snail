// lib/net on Linux: the completion calls of net_windows.h over epoll. An operation posted on a socket
// is tried at once; when it finishes, its completion goes on the posting thread's own queue, which
// that thread's next sn_net_wait gives back before it asks epoll, so a ready socket costs no
// system call beyond the read or write. A socket that is not ready is armed once (EPOLLONESHOT)
// with its io block, and the worker that sees it ready does the read or write and gives that as
// the completion. Accepts wait on the listener, which wakes one worker (EPOLLEXCLUSIVE).
#pragma once
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <fcntl.h>
#include <netdb.h>
#include <pthread.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <sys/time.h>

// accept4 is declared here, as its header shows it only when _GNU_SOURCE came before every header.
extern int accept4(int fd, struct sockaddr *addr, socklen_t *len, int flags);

typedef unsigned long long sn_net_socket;
#define SN_NET_NO_SOCKET (~0ull)

enum { SN_NET_NONE, SN_NET_RECV, SN_NET_SEND, SN_NET_ACCEPT };

// One operation in flight on a socket, and what it was given.
typedef struct sn_net_io {
    void *owner;
    int op;
    int kind;
    int fd;
    char *buffer;
    long long size;
    sn_net_socket accepted;
    struct sn_net_io *next_accept;
} sn_net_io;

// A completion port: the epoll set, a wake event, the accepts posted, and posted wake keys.
typedef struct sn_net_port {
    int epoll;
    int wake;
    int listener;
    sn_net_io *accepts;
    pthread_mutex_t lock;
    unsigned long long keys[256];
    int key_count;
} sn_net_port;

// Completions a thread made while posting, given back by its next wait.
typedef struct sn_net_done { sn_net_io *io; long long bytes; int ok; } sn_net_done;
static __thread sn_net_done sn_net_ready[64];
static __thread int sn_net_ready_count;
static char sn_net_wake_mark, sn_net_listen_mark;

static int sn_net_start(void) { return 1; }

static int sn_net_address(const char *addr, int addr_len, int port, struct sockaddr_storage *out, socklen_t *len)
{
    char text[64];
    if (addr_len <= 0 || addr_len >= 64) return 0;
    memcpy(text, addr, (size_t)addr_len);
    text[addr_len] = 0;
    memset(out, 0, sizeof *out);
    struct sockaddr_in *a4 = (struct sockaddr_in *)out;
    struct sockaddr_in6 *a6 = (struct sockaddr_in6 *)out;
    if (inet_pton(AF_INET, text, &a4->sin_addr) == 1) {
        a4->sin_family = AF_INET;
        a4->sin_port = htons((unsigned short)port);
        *len = sizeof *a4;
        return AF_INET;
    }
    if (inet_pton(AF_INET6, text, &a6->sin6_addr) == 1) {
        a6->sin6_family = AF_INET6;
        a6->sin6_port = htons((unsigned short)port);
        *len = sizeof *a6;
        return AF_INET6;
    }
    return 0;
}

static sn_net_socket sn_net_listen(const char *addr, int addr_len, int port, int backlog)
{
    struct sockaddr_storage where;
    socklen_t len = 0;
    int family = sn_net_address(addr, addr_len, port, &where, &len);
    if (!family) return SN_NET_NO_SOCKET;
    int s = socket(family, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (s < 0) return SN_NET_NO_SOCKET;
    int on = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    if (bind(s, (struct sockaddr *)&where, len) != 0 || listen(s, backlog) != 0) {
        int error = errno; // kept for the caller to report
        close(s);
        errno = error;
        return SN_NET_NO_SOCKET;
    }
    return (sn_net_socket)s;
}

static int sn_net_local_port(sn_net_socket s)
{
    struct sockaddr_storage a;
    socklen_t len = sizeof a;
    if (getsockname((int)s, (struct sockaddr *)&a, &len) != 0) return -1;
    if (a.ss_family == AF_INET) return ntohs(((struct sockaddr_in *)&a)->sin_port);
    return ntohs(((struct sockaddr_in6 *)&a)->sin6_port);
}

static void *sn_net_port_new(void)
{
    sn_net_port *p = (sn_net_port *)calloc(1, sizeof(sn_net_port));
    p->epoll = epoll_create1(EPOLL_CLOEXEC);
    p->wake = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    p->listener = -1;
    pthread_mutex_init(&p->lock, 0);
    struct epoll_event e = { .events = EPOLLIN, .data.ptr = &sn_net_wake_mark };
    epoll_ctl(p->epoll, EPOLL_CTL_ADD, p->wake, &e);
    return p;
}

// Adds a socket: a listener (key 0) waits for accepts; any other waits disarmed until an operation
// is posted on it.
static int sn_net_port_add(void *port, sn_net_socket s, unsigned long long key)
{
    sn_net_port *p = (sn_net_port *)port;
    struct epoll_event e = {0};
    if (key == 0) {
        p->listener = (int)s;
        e.events = EPOLLIN | EPOLLEXCLUSIVE;
        e.data.ptr = &sn_net_listen_mark;
    } else {
        e.events = EPOLLONESHOT;
        e.data.ptr = 0;
    }
    return epoll_ctl(p->epoll, EPOLL_CTL_ADD, (int)s, &e) == 0;
}

// Closes a port. No thread may wait on it, and no operation may be in flight on its sockets.
static void sn_net_port_free(void *port)
{
    sn_net_port *p = (sn_net_port *)port;
    if (!p) return;
    close(p->epoll);
    close(p->wake);
    pthread_mutex_destroy(&p->lock);
    free(p);
}

static void *sn_net_io_new(void *owner, int op)
{
    sn_net_io *io = (sn_net_io *)calloc(1, sizeof(sn_net_io));
    if (io) { io->owner = owner; io->op = op; io->accepted = SN_NET_NO_SOCKET; }
    return io;
}

static void sn_net_io_free(void *io) { free(io); }
static void *sn_net_io_owner(void *io) { return ((sn_net_io *)io)->owner; }
static int sn_net_io_op(void *io) { return ((sn_net_io *)io)->op; }
static sn_net_socket sn_net_io_accepted(void *io) { return ((sn_net_io *)io)->accepted; }

// Posts an accept, which the next accepted connection finishes.
static int sn_net_accept(void *port, sn_net_socket listener, void *block)
{
    (void)listener;
    sn_net_port *p = (sn_net_port *)port;
    sn_net_io *io = (sn_net_io *)block;
    io->kind = SN_NET_ACCEPT;
    io->accepted = SN_NET_NO_SOCKET;
    pthread_mutex_lock(&p->lock);
    io->next_accept = p->accepts;
    p->accepts = io;
    pthread_mutex_unlock(&p->lock);
    return 1;
}

// Returns 1 if closing a listener finishes the accepts posted on it, each as a failed operation
// that sn_net_wait gives back. It does not here: they stay on the port's list, which only threads
// waiting on the port read.
static int sn_net_accepts_finish(void) { return 0; }

static int sn_net_accepted(sn_net_socket listener, sn_net_socket s)
{
    (void)listener;
    int on = 1;
    setsockopt((int)s, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
    return 1;
}

// Does the read or write io stands for, as far as the socket lets it now: 1 done (bytes and ok
// set), 0 it would wait.
static int sn_net_try(sn_net_io *io, long long *bytes, int *ok)
{
    long long n;
    if (io->kind == SN_NET_RECV) n = recv(io->fd, io->buffer, (size_t)io->size, 0);
    else n = send(io->fd, io->buffer, (size_t)io->size, MSG_NOSIGNAL);
    if (n >= 0) {
        *bytes = n;
        *ok = 1;
        return 1;
    }
    if (errno == EAGAIN || errno == EWOULDBLOCK) return 0;
    if (errno == EINTR) return sn_net_try(io, bytes, ok);
    *bytes = 0;
    *ok = 0;
    return 1;
}

// Arms the socket to report when io's read or write can go on.
static int sn_net_arm(void *port, sn_net_io *io)
{
    sn_net_port *p = (sn_net_port *)port;
    struct epoll_event e = {0};
    e.events = (io->kind == SN_NET_RECV ? EPOLLIN | EPOLLRDHUP : EPOLLOUT) | EPOLLONESHOT;
    e.data.ptr = io;
    return epoll_ctl(p->epoll, EPOLL_CTL_MOD, io->fd, &e) == 0;
}

// The port the thread waits on, which the sockets it posts on belong to.
static __thread void *sn_net_posting_port;

static int sn_net_post(sn_net_socket s, void *buffer, long long size, sn_net_io *io, int kind)
{
    io->kind = kind;
    io->fd = (int)s;
    io->buffer = (char *)buffer;
    io->size = size;
    long long bytes = 0;
    int ok = 0;
    if (sn_net_ready_count < 64 && sn_net_try(io, &bytes, &ok)) {
        sn_net_ready[sn_net_ready_count++] = (sn_net_done){ io, bytes, ok };
        return 1;
    }
    return sn_net_arm(sn_net_posting_port, io);
}

static int sn_net_recv(sn_net_socket s, void *buffer, long long size, void *block)
{
    return sn_net_post(s, buffer, size, (sn_net_io *)block, SN_NET_RECV);
}

static int sn_net_send(sn_net_socket s, const void *data, long long size, void *block)
{
    return sn_net_post(s, (void *)data, size, (sn_net_io *)block, SN_NET_SEND);
}

// Waits for one finished operation. 1: it succeeded, 0: it failed (bytes is 0), -1: nothing in ms
// or a wake, whose key is set.
static int sn_net_wait(void *port, int ms, uint64_t *key, int64_t *bytes, void **io)
{
    sn_net_port *p = (sn_net_port *)port;
    sn_net_posting_port = port;
    *key = 0;
    *io = 0;
    *bytes = 0;
    for (;;) {
        if (sn_net_ready_count > 0) {
            sn_net_done d = sn_net_ready[0];
            sn_net_ready_count--;
            memmove(&sn_net_ready[0], &sn_net_ready[1], (size_t)sn_net_ready_count * sizeof(sn_net_done));
            *io = d.io;
            *bytes = d.bytes;
            return d.ok;
        }
        struct epoll_event e;
        int n = epoll_wait(p->epoll, &e, 1, ms);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return -1;
        if (e.data.ptr == &sn_net_wake_mark) {
            pthread_mutex_lock(&p->lock);
            int had = p->key_count > 0;
            if (had) *key = p->keys[--p->key_count];
            if (p->key_count == 0) {
                unsigned long long drain;
                if (read(p->wake, &drain, sizeof drain) < 0) {}
            }
            pthread_mutex_unlock(&p->lock);
            if (had) return -1;
            continue;
        }
        if (e.data.ptr == &sn_net_listen_mark) {
            pthread_mutex_lock(&p->lock);
            sn_net_io *a = p->accepts;
            if (a) p->accepts = a->next_accept;
            pthread_mutex_unlock(&p->lock);
            if (!a) continue;
            int s = accept4(p->listener, 0, 0, SOCK_NONBLOCK | SOCK_CLOEXEC);
            if (s < 0) {
                pthread_mutex_lock(&p->lock);
                a->next_accept = p->accepts;
                p->accepts = a;
                pthread_mutex_unlock(&p->lock);
                if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) continue;
                *io = a;
                return 0;
            }
            a->accepted = (sn_net_socket)s;
            *io = a;
            return 1;
        }
        sn_net_io *o = (sn_net_io *)e.data.ptr;
        if (!o) continue;
        long long got = 0;
        int ok = 0;
        if (!sn_net_try(o, &got, &ok)) {
            sn_net_arm(port, o);
            continue;
        }
        *io = o;
        *bytes = got;
        return ok;
    }
}

static int sn_net_wake(void *port, unsigned long long key)
{
    sn_net_port *p = (sn_net_port *)port;
    pthread_mutex_lock(&p->lock);
    if (p->key_count < 256) p->keys[p->key_count++] = key;
    pthread_mutex_unlock(&p->lock);
    unsigned long long one = 1;
    return write(p->wake, &one, sizeof one) == sizeof one;
}

static void sn_net_close(sn_net_socket s) { if (s != SN_NET_NO_SOCKET) close((int)s); }
static void sn_net_stop(sn_net_socket s) { shutdown((int)s, SHUT_RDWR); }
static void sn_net_shutdown_send(sn_net_socket s) { shutdown((int)s, SHUT_WR); }

static void sn_net_abort(sn_net_socket s)
{
    struct linger l = { 1, 0 };
    setsockopt((int)s, SOL_SOCKET, SO_LINGER, &l, sizeof l);
    close((int)s);
}

static int sn_net_peer(sn_net_socket s, char *text, int room, int *loopback)
{
    struct sockaddr_storage a;
    socklen_t len = sizeof a;
    *loopback = 0;
    text[0] = 0;
    if (getpeername((int)s, (struct sockaddr *)&a, &len) != 0) return 0;
    if (a.ss_family == AF_INET) {
        struct sockaddr_in *a4 = (struct sockaddr_in *)&a;
        *loopback = ((unsigned char *)&a4->sin_addr)[0] == 127;
        if (!inet_ntop(AF_INET, &a4->sin_addr, text, (socklen_t)room)) return 0;
    } else {
        struct sockaddr_in6 *a6 = (struct sockaddr_in6 *)&a;
        unsigned char *b = a6->sin6_addr.s6_addr;
        int mapped = 1;
        for (int i = 0; i < 10; i++) if (b[i]) mapped = 0;
        if (b[10] != 0xff || b[11] != 0xff) mapped = 0;
        if (mapped) {
            *loopback = b[12] == 127;
            if (!inet_ntop(AF_INET, b + 12, text, (socklen_t)room)) return 0;
        } else {
            int one = b[15] == 1;
            for (int i = 0; i < 15; i++) if (b[i]) one = 0;
            *loopback = one;
            if (!inet_ntop(AF_INET6, b, text, (socklen_t)room)) return 0;
        }
    }
    return (int)strnlen(text, (size_t)room);
}

static int sn_net_last_error(void) { return errno; }

// ---- Blocking client sockets ----

static sn_net_socket sn_net_connect(const char *host, int host_len, int port)
{
    char name[256], service[16];
    if (host_len <= 0 || host_len >= 256) return SN_NET_NO_SOCKET;
    memcpy(name, host, (size_t)host_len);
    name[host_len] = 0;
    snprintf(service, sizeof service, "%d", port);
    struct addrinfo hints = {0}, *found = 0;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(name, service, &hints, &found) != 0) return SN_NET_NO_SOCKET;
    int s = -1;
    for (struct addrinfo *a = found; a; a = a->ai_next) {
        s = socket(a->ai_family, a->ai_socktype | SOCK_CLOEXEC, a->ai_protocol);
        if (s < 0) continue;
        if (connect(s, a->ai_addr, a->ai_addrlen) == 0) break;
        close(s);
        s = -1;
    }
    freeaddrinfo(found);
    if (s < 0) return SN_NET_NO_SOCKET;
    int on = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
    return (sn_net_socket)s;
}

static long long sn_net_send_wait(sn_net_socket s, const void *data, long long size)
{
    long long done = 0;
    while (done < size) {
        long long n = send((int)s, (const char *)data + done, (size_t)(size - done), MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return done > 0 ? done : -1;
        done += n;
    }
    return done;
}

static long long sn_net_recv_wait(sn_net_socket s, void *buffer, long long size)
{
    for (;;) {
        long long n = recv((int)s, buffer, (size_t)size, 0);
        if (n < 0 && errno == EINTR) continue;
        return n < 0 ? -1 : n;
    }
}

static void sn_net_recv_timeout(sn_net_socket s, int ms)
{
    struct timeval t = { ms / 1000, (ms % 1000) * 1000 };
    setsockopt((int)s, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t);
}

// ---- Files read for streamed answers ----

static void *sn_net_open_read(const char *path, int len)
{
    char name[4096];
    if (len <= 0 || len >= 4096) return 0;
    memcpy(name, path, (size_t)len);
    name[len] = 0;
    int fd = open(name, O_RDONLY | O_CLOEXEC);
    return fd < 0 ? 0 : (void *)(long long)(fd + 1);
}

static long long sn_net_file_size(void *file)
{
    off_t end = lseek((int)((long long)file - 1), 0, SEEK_END);
    return end < 0 ? -1 : (long long)end;
}

static void sn_net_file_close(void *file) { if (file) close((int)((long long)file - 1)); }

static long long sn_net_read_at(void *file, long long at, void *buffer, long long size)
{
    long long done = 0;
    while (done < size) {
        ssize_t n = pread((int)((long long)file - 1), (char *)buffer + done, (size_t)(size - done), at + done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        done += n;
    }
    return done;
}
