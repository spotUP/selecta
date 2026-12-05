/* POSIX socket table (macOS, Linux); interface and env contract in
 * src/library/net/net.h. Non-blocking sockets driven through poll() so every
 * wait has a timeout. */
#include "../../library/net/net.h"

#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include <libproc.h>
#endif

/* The slot table is shared by every thread that talks HTTP (engine, prefetch, DEViLBOX push, I173c): g_lock guards
 * slot choice and the stats; a slot is reserved (-2) while its connect runs, and a handle belongs to one caller. */
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_fd[SEL_NET_MAX_CONN];
static int g_init;
static sel_net_stats g_stats;

static void table_init(void) {
    int i;
    if (!g_init) {
        for (i = 0; i < SEL_NET_MAX_CONN; i++) {
            g_fd[i] = -1;
        }
        signal(SIGPIPE, SIG_IGN);
        g_init = 1;
    }
}

unsigned long sel_net_now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long)ts.tv_sec * 1000ul + (unsigned long)(ts.tv_nsec / 1000000);
}

const char* sel_net_ca_file(void) {
    const char* p = getenv("SELECTA_CA_FILE");
    return p != NULL && p[0] != '\0' ? p : NULL;
}

/* Reads everything the command or file yields into a malloc'd NUL-terminated buffer. */
static char* slurp(FILE* f, size_t* len) {
    size_t cap = 1u << 16, n = 0, got;
    char* buf = malloc(cap);
    while (buf != NULL && (got = fread(buf + n, 1, cap - n - 1, f)) > 0) {
        char* grown;
        n += got;
        if (cap - n < 2) {
            cap *= 2;
            grown = realloc(buf, cap);
            if (grown == NULL) {
                free(buf);
                return NULL;
            }
            buf = grown;
        }
    }
    if (buf != NULL) {
        buf[n] = '\0';
        *len = n;
    }
    return buf;
}

char* sel_net_os_ca_bundle(size_t* len) {
    char* out = NULL;
    *len = 0;
#ifdef __APPLE__
    {
        FILE* p = popen("/usr/bin/security find-certificate -a -p "
                        "/System/Library/Keychains/SystemRootCertificates.keychain "
                        "/Library/Keychains/System.keychain 2>/dev/null", "r");
        if (p != NULL) {
            out = slurp(p, len);
            pclose(p);
        }
    }
#else
    {
        static const char* const files[] = {"/etc/ssl/certs/ca-certificates.crt", "/etc/pki/tls/certs/ca-bundle.crt",
                                            "/etc/ssl/cert.pem", NULL};
        int i;
        for (i = 0; files[i] != NULL && out == NULL; i++) {
            FILE* f = fopen(files[i], "rb");
            if (f != NULL) {
                out = slurp(f, len);
                fclose(f);
            }
        }
    }
#endif
    if (out != NULL && *len == 0) {
        free(out);
        out = NULL;
    }
    return out;
}

void sel_net_stats_get(sel_net_stats* out) {
    pthread_mutex_lock(&g_lock);
    *out = g_stats;
    pthread_mutex_unlock(&g_lock);
}

/* The calling thread's cancel generation (sel_net_set_cancel) and the value it had when the fetch started; wait_fd
 * polls in slices so a generation that has moved ends any wait. */
static __thread const volatile unsigned* t_cancel;
static __thread unsigned t_cancel_start;
#define NET_CANCEL_SLICE_MS 50u

void sel_net_kill_children(void) {
#ifdef __APPLE__
    pid_t kids[256];
    int n = proc_listchildpids(getpid(), kids, (int)sizeof kids), i;

    if (n > (int)(sizeof kids / sizeof kids[0])) {
        n = (int)(sizeof kids / sizeof kids[0]);
    }
    for (i = 0; i < n; i++) {
        if (kids[i] > 0 && getpgid(kids[i]) == kids[i]) {
            (void)kill(-kids[i], SIGKILL);
        }
    }
#endif
    /* shortcut: Linux has no proc_listchildpids; scan /proc/<pid>/stat for ppid when the exit hang shows there. */
}

void sel_net_set_cancel(const volatile unsigned* gen, unsigned start) {
    t_cancel = gen;
    t_cancel_start = start;
}

/* Returns > 0 ready, 0 timeout, < 0 error or cancelled. */
static int wait_fd(int fd, short ev, unsigned ms) {
    struct pollfd p;
    unsigned long end = sel_net_now_ms() + ms;
    int r;
    for (;;) {
        unsigned long now = sel_net_now_ms();
        unsigned slice = now >= end ? 0u : (unsigned)(end - now);
        if (t_cancel != NULL) {
            if (__atomic_load_n(t_cancel, __ATOMIC_ACQUIRE) != t_cancel_start) {
                return -1;
            }
            if (slice > NET_CANCEL_SLICE_MS) {
                slice = NET_CANCEL_SLICE_MS;
            }
        }
        p.fd = fd;
        p.events = ev;
        p.revents = 0;
        r = poll(&p, 1, (int)slice);
        if (r < 0 && errno == EINTR) {
            continue;
        }
        if (r != 0 || now + slice >= end) {
            return r;
        }
    }
}

/* nowait: keep the socket while its connect is still in flight (sel_net_open_nowait). */
static int open_impl(const char* host, unsigned port, unsigned connect_ms, int nowait) {
    char addr[256];
    char portstr[16];
    struct addrinfo hints, *res, *ai;
    const char* target = host;
    unsigned tport = port;
    int slot, fd = -1, err = SEL_NET_E_CONNECT;

    pthread_mutex_lock(&g_lock);
    table_init();
    if (sel_net_map_lookup(getenv("SELECTA_NET_MAP"), host, addr, sizeof addr, &tport)) {
        target = addr;
        g_stats.mapped++;
    }
    /* The guard judges the real target (after the map), so a mapped fixture address passes. */
    if (!sel_net_allowed(getenv("SELECTA_NET_ALLOW"), target)) {
        g_stats.blocked++;
        pthread_mutex_unlock(&g_lock);
        return SEL_NET_E_BLOCKED;
    }
    for (slot = 0; slot < SEL_NET_MAX_CONN && g_fd[slot] != -1; slot++) {
    }
    if (slot == SEL_NET_MAX_CONN) {
        pthread_mutex_unlock(&g_lock);
        return SEL_NET_E_TABLE;
    }
    g_fd[slot] = -2;
    pthread_mutex_unlock(&g_lock);
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    snprintf(portstr, sizeof portstr, "%u", tport);
    if (getaddrinfo(target, portstr, &hints, &res) != 0) {
        pthread_mutex_lock(&g_lock);
        g_fd[slot] = -1;
        pthread_mutex_unlock(&g_lock);
        return SEL_NET_E_RESOLVE;
    }
    for (ai = res; ai != NULL && fd < 0; ai = ai->ai_next) {
        int s = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (s < 0) {
            continue;
        }
        fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
        if (connect(s, ai->ai_addr, ai->ai_addrlen) == 0) {
            fd = s;
        } else if (errno == EINPROGRESS && nowait) {
            fd = s;
        } else if (errno == EINPROGRESS) {
            int w = wait_fd(s, POLLOUT, connect_ms);
            if (w == 0) {
                err = SEL_NET_E_TIMEOUT;
            } else if (w > 0) {
                int soerr = 0;
                socklen_t sl = sizeof soerr;
                if (getsockopt(s, SOL_SOCKET, SO_ERROR, &soerr, &sl) == 0 && soerr == 0) {
                    fd = s;
                }
            }
        }
        if (fd < 0) {
            close(s);
        }
    }
    freeaddrinfo(res);
    pthread_mutex_lock(&g_lock);
    g_fd[slot] = fd < 0 ? -1 : fd;
    if (fd >= 0) {
        g_stats.connects++;
    }
    pthread_mutex_unlock(&g_lock);
    return fd < 0 ? err : slot;
}

int sel_net_open(const char* host, unsigned port, unsigned connect_ms) {
    return open_impl(host, port, connect_ms, 0);
}

int sel_net_open_nowait(const char* host, unsigned port) {
    return open_impl(host, port, 0u, 1);
}

int sel_net_connected(int h) {
    int fd, soerr = 0, w;
    socklen_t sl = sizeof soerr;
    if (h < 0 || h >= SEL_NET_MAX_CONN || (fd = g_fd[h]) < 0) {
        return SEL_NET_E_IO;
    }
    w = wait_fd(fd, POLLOUT, 0u);
    if (w == 0) {
        return 0;
    }
    if (w < 0 || getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &sl) != 0 || soerr != 0) {
        return SEL_NET_E_CONNECT;
    }
    return 1;
}

int sel_net_send(int h, const void* data, size_t len, unsigned timeout_ms) {
    const char* p = data;
    unsigned long end = sel_net_now_ms() + timeout_ms;
    if (h < 0 || h >= SEL_NET_MAX_CONN || g_fd[h] < 0) {
        return SEL_NET_E_IO;
    }
    while (len > 0) {
        unsigned long now = sel_net_now_ms();
        ssize_t n;
        int w;
        /* past the deadline still polls once with 0 ms: timeout 0 is a non-waiting send (the Jam follower) */
        w = wait_fd(g_fd[h], POLLOUT, now >= end ? 0u : (unsigned)(end - now));
        if (w < 0) {
            return SEL_NET_E_IO; /* cancelled or poll error: not a timeout, or a TLS handshake retries until its deadline */
        }
        if (w == 0) {
            return SEL_NET_E_TIMEOUT;
        }
        n = send(g_fd[h], p, len, 0);
        if (n < 0) {
            if (errno == EAGAIN || errno == EINTR) {
                continue;
            }
            return SEL_NET_E_IO;
        }
        p += n;
        len -= (size_t)n;
    }
    return 0;
}

int sel_net_recv(int h, void* buf, size_t cap, unsigned timeout_ms) {
    ssize_t n;
    int w;
    if (h < 0 || h >= SEL_NET_MAX_CONN || g_fd[h] < 0) {
        return SEL_NET_E_IO;
    }
    for (;;) {
        w = wait_fd(g_fd[h], POLLIN, timeout_ms);
        if (w == 0) {
            return SEL_NET_E_TIMEOUT;
        }
        if (w < 0) {
            return SEL_NET_E_IO;
        }
        n = recv(g_fd[h], buf, cap, 0);
        if (n > 0) {
            return (int)n;
        }
        if (n == 0) {
            return SEL_NET_E_CLOSED;
        }
        if (errno != EAGAIN && errno != EINTR) {
            return SEL_NET_E_IO;
        }
    }
}

void sel_net_close(int h) {
    if (h >= 0 && h < SEL_NET_MAX_CONN && g_fd[h] >= 0) {
        int fd = g_fd[h];
        pthread_mutex_lock(&g_lock);
        g_fd[h] = -1;
        pthread_mutex_unlock(&g_lock);
        close(fd);
    }
}

/* ---- Listening side (I892e2). Same slot table, same wait helper. ---- */

static int reserve_slot(int fd) {
    int slot;
    pthread_mutex_lock(&g_lock);
    table_init();
    for (slot = 0; slot < SEL_NET_MAX_CONN && g_fd[slot] != -1; slot++) {
    }
    if (slot < SEL_NET_MAX_CONN) {
        g_fd[slot] = fd;
    }
    pthread_mutex_unlock(&g_lock);
    return slot < SEL_NET_MAX_CONN ? slot : SEL_NET_E_TABLE;
}

/* ---- UDP (I1530c: the Raspberry Pi helper Find broadcast). Same slot table; the Amiga twin is src/core/amiga/net.c. ---- */

int sel_net_udp_open(void) {
    int slot, s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) {
        return SEL_NET_E_CONNECT;
    }
    slot = reserve_slot(s);
    if (slot < 0) {
        close(s);
    }
    return slot;
}

int sel_net_udp_broadcast(int h) {
    int one = 1;
    if (h < 0 || h >= SEL_NET_MAX_CONN || g_fd[h] < 0) {
        return SEL_NET_E_IO;
    }
    return setsockopt(g_fd[h], SOL_SOCKET, SO_BROADCAST, &one, sizeof one) == 0 ? 0 : SEL_NET_E_IO;
}

int sel_net_udp_send(int h, const char* ip, unsigned port, const void* data, size_t len) {
    struct sockaddr_in sa;
    if (h < 0 || h >= SEL_NET_MAX_CONN || g_fd[h] < 0) {
        return SEL_NET_E_IO;
    }
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port = htons((unsigned short)port);
    if (inet_pton(AF_INET, ip, &sa.sin_addr) != 1) {
        return SEL_NET_E_IO;
    }
    return sendto(g_fd[h], data, len, 0, (struct sockaddr*)&sa, sizeof sa) == (ssize_t)len ? 0 : SEL_NET_E_IO;
}

int sel_net_udp_broadcast_send(int h, unsigned port, const void* data, size_t len) {
    struct ifaddrs* list = NULL;
    struct ifaddrs* i;
    int rc = sel_net_udp_send(h, "255.255.255.255", port, data, len);
    if (getifaddrs(&list) != 0) {
        return rc;
    }
    for (i = list; i != NULL; i = i->ifa_next) {
        char ip[INET_ADDRSTRLEN];
        if (i->ifa_addr == NULL || i->ifa_addr->sa_family != AF_INET || i->ifa_broadaddr == NULL ||
            (i->ifa_flags & (IFF_UP | IFF_BROADCAST | IFF_LOOPBACK)) != (IFF_UP | IFF_BROADCAST) ||
            inet_ntop(AF_INET, &((struct sockaddr_in*)(void*)i->ifa_broadaddr)->sin_addr, ip, sizeof ip) == NULL) {
            continue;
        }
        if (sel_net_udp_send(h, ip, port, data, len) == 0) {
            rc = 0;
        }
    }
    freeifaddrs(list);
    return rc;
}

int sel_net_udp_recv(int h, void* buf, size_t cap, unsigned timeout_ms, char* from, size_t from_cap, unsigned* from_port) {
    struct sockaddr_in sa;
    socklen_t sl = sizeof sa;
    ssize_t n;
    int w;
    if (h < 0 || h >= SEL_NET_MAX_CONN || g_fd[h] < 0) {
        return SEL_NET_E_IO;
    }
    w = wait_fd(g_fd[h], POLLIN, timeout_ms);
    if (w == 0) {
        return SEL_NET_E_TIMEOUT;
    }
    if (w < 0) {
        return SEL_NET_E_IO;
    }
    n = recvfrom(g_fd[h], buf, cap, 0, (struct sockaddr*)&sa, &sl);
    if (n < 0) {
        return SEL_NET_E_IO;
    }
    if (from != NULL && from_cap > 0 && inet_ntop(AF_INET, &sa.sin_addr, from, (socklen_t)from_cap) == NULL) {
        from[0] = '\0';
    }
    if (from_port != NULL) {
        *from_port = ntohs(sa.sin_port);
    }
    return (int)n;
}

int sel_net_listen(unsigned* port) {
    struct sockaddr_in sa;
    socklen_t sl = sizeof sa;
    int one = 1, slot;
    int s = socket(AF_INET, SOCK_STREAM, 0);

    if (s < 0) {
        return SEL_NET_E_CONNECT;
    }
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_ANY);
    sa.sin_port = htons((unsigned short)*port);
    if (bind(s, (struct sockaddr*)&sa, sizeof sa) != 0 || listen(s, 4) != 0 ||
        getsockname(s, (struct sockaddr*)&sa, &sl) != 0) {
        close(s);
        return SEL_NET_E_IO;
    }
    fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
    slot = reserve_slot(s);
    if (slot < 0) {
        close(s);
        return slot;
    }
    *port = ntohs(sa.sin_port);
    return slot;
}

int sel_net_accept(int lh, unsigned timeout_ms) {
    int w, c, slot;

    if (lh < 0 || lh >= SEL_NET_MAX_CONN || g_fd[lh] < 0) {
        return SEL_NET_E_IO;
    }
    w = wait_fd(g_fd[lh], POLLIN, timeout_ms);
    if (w == 0) {
        return SEL_NET_E_TIMEOUT;
    }
    if (w < 0) {
        return SEL_NET_E_IO;
    }
    c = accept(g_fd[lh], NULL, NULL);
    if (c < 0) {
        return errno == EAGAIN || errno == EINTR ? SEL_NET_E_TIMEOUT : SEL_NET_E_IO;
    }
    fcntl(c, F_SETFL, fcntl(c, F_GETFL, 0) | O_NONBLOCK);
    slot = reserve_slot(c);
    if (slot < 0) {
        close(c);
    }
    return slot;
}

int sel_net_lan_ip(char* out, size_t cap) {
    struct ifaddrs* list = NULL;
    struct ifaddrs* it;
    struct in_addr best;
    int found = 0; /* 1 any interface, 2 an en* interface */

    if (out == NULL || cap == 0u || getifaddrs(&list) != 0) {
        return SEL_NET_E_IO;
    }
    memset(&best, 0, sizeof best);
    for (it = list; it != NULL; it = it->ifa_next) {
        int rank;
        if (it->ifa_addr == NULL || it->ifa_addr->sa_family != AF_INET || (it->ifa_flags & IFF_UP) == 0 ||
            (it->ifa_flags & IFF_LOOPBACK) != 0) {
            continue;
        }
        rank = strncmp(it->ifa_name, "en", 2) == 0 ? 2 : 1;
        if (rank > found) {
            best = ((const struct sockaddr_in*)(const void*)it->ifa_addr)->sin_addr;
            found = rank;
        }
    }
    freeifaddrs(list);
    if (!found) {
        return SEL_NET_E_IO;
    }
    return inet_ntop(AF_INET, &best, out, (socklen_t)cap) != NULL ? 0 : SEL_NET_E_IO;
}

int sel_net_local_ip(int h, char* out, size_t cap) {
    struct sockaddr_in sa;
    socklen_t sl = sizeof sa;

    if (h < 0 || h >= SEL_NET_MAX_CONN || g_fd[h] < 0 || getsockname(g_fd[h], (struct sockaddr*)&sa, &sl) != 0 ||
        sa.sin_family != AF_INET) {
        return SEL_NET_E_IO;
    }
    return inet_ntop(AF_INET, &sa.sin_addr, out, (socklen_t)cap) != NULL ? 0 : SEL_NET_E_IO;
}
