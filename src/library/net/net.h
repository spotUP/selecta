/* Socket table (plan 2026-10-25-m3-library.md, I152, D-M3-4/D-M3-6). The only
 * module that touches OS sockets: src/core/posix/net.c (macOS, Linux) and
 * src/core/amiga/net.c (bsdsocket.library). A connection is a small integer
 * handle into a fixed table, so nothing allocates after start.
 *
 * Environment contract (read by the back ends only, see tests/net/fixture_server.py):
 *   SELECTA_NET_ALLOW   comma list of hosts/addresses a connect may reach. When set,
 *                       any other target fails before any SYN with SEL_NET_E_BLOCKED.
 *   SELECTA_NET_MAP     <host>=http://<addr>:<port>[,...]; connects to <host> are
 *                       redirected to <addr>:<port>. The caller keeps sending the
 *                       original name in the Host header.
 *   SELECTA_CA_FILE     TLS trust anchor path (consumed by tls.c, row I154).
 */
#ifndef SELECTA_LIBRARY_NET_NET_H
#define SELECTA_LIBRARY_NET_NET_H

#include <stddef.h>

/* Connection table size. Amiga searches one source at a time (serial library slot), so 8 covers it. Threaded builds run
 * every searchable source's search on its own thread (I1044) beside stream, prefetch, sync and the DLNA server, so the
 * table must hold all of them at once (with 8 the dui search-online tests fail: sources get SEL_NET_E_TABLE). */
#if defined(__amigaos__) || defined(AMIGA)
#define SEL_NET_MAX_CONN 8
#else
#define SEL_NET_MAX_CONN 32
#endif

enum {
    SEL_NET_E_BLOCKED = -1, /* guard refused the target; no socket was created */
    SEL_NET_E_RESOLVE = -2,
    SEL_NET_E_CONNECT = -3,
    SEL_NET_E_TIMEOUT = -4,
    SEL_NET_E_TABLE = -5, /* no free slot */
    SEL_NET_E_IO = -6,
    SEL_NET_E_CLOSED = -7 /* orderly shutdown by the peer (recv returned 0) */
};

typedef struct sel_net_stats {
    unsigned blocked; /* connects refused by the guard */
    unsigned mapped;  /* connects redirected by SELECTA_NET_MAP */
    unsigned connects;
} sel_net_stats;

/* Connect to host:port with the guard and map applied. Returns a handle >= 0
 * or a negative SEL_NET_E_* code. connect_ms bounds the connect. */
int sel_net_open(const char* host, unsigned port, unsigned connect_ms);
/* Same, but returns at once with the connect still in flight (I1543c: the Jam follower joins from the engine thread,
 * which never waits on the network). Poll sel_net_connected before send/recv. The host should be an address: a name
 * still resolves synchronously. */
int sel_net_open_nowait(const char* host, unsigned port);
/* 1 connected, 0 still connecting, negative SEL_NET_E_* when the connect failed (close the handle). */
int sel_net_connected(int h);
/* Send all len bytes within timeout_ms (0: only what the socket takes at once, never waits). Returns 0 or a negative
 * code. */
int sel_net_send(int h, const void* data, size_t len, unsigned timeout_ms);
/* Receive up to cap bytes. Returns the count (> 0), SEL_NET_E_TIMEOUT after
 * timeout_ms, SEL_NET_E_CLOSED on peer shutdown, or another negative code. */
int sel_net_recv(int h, void* buf, size_t cap, unsigned timeout_ms);
void sel_net_close(int h);
/* Listening TCP socket on all interfaces (I892e2: the Chromecast media server). *port 0 picks an ephemeral port and
 * receives the bound port. Returns a handle (close it with sel_net_close) or a negative code. The environment guard
 * does not apply: it judges connect targets only. */
int sel_net_listen(unsigned* port);
/* Waits up to timeout_ms for a connection on a listen handle. Returns the new connection handle (same table, same
 * send/recv/close), SEL_NET_E_TIMEOUT, or another negative code. */
int sel_net_accept(int lh, unsigned timeout_ms);
/* Local address of a socket as dotted text; for a connected socket the interface its route uses (the address a peer on
 * the LAN reaches this machine on). 0 on success. */
int sel_net_local_ip(int h, char* out, size_t cap);
/* The machine's own LAN IPv4 address as dotted text (no socket needed): the first up, non-loopback IPv4 interface,
 * en* preferred (I1544d join URL). 0, or SEL_NET_E_IO when there is none. */
int sel_net_lan_ip(char* out, size_t cap);
/* Cancel generation of the calling thread: every connect, send and recv wait on this thread ends within ~50 ms (the
 * call fails with a negative code) once *gen differs from start, the value it had when the fetch began. A cancel is a
 * generation increment, so one that lands at any moment is seen; nothing is ever cleared. NULL clears the
 * registration. Used by the library job thread so close does not wait out a server that never answers (I173f, start 0
 * with the quit flag as generation) and by the engine pump for STOP and OPEN (I195a, I195c). No-op where there is no
 * second thread (Amiga: jobs run inline, decided later with I199). */
void sel_net_set_cancel(const volatile unsigned* gen, unsigned start);
/* SIGKILLs the process group of every child of this process that leads its own group (helper children started by
 * ytdlp_popen and stream_open's pipe_download), so threads blocked reading their pipes see EOF. Engine destroy only
 * (CTFIX-D4F7). POSIX host only; no-op where children cannot be listed. */
void sel_net_kill_children(void);
void sel_net_stats_get(sel_net_stats* out);
/* Milliseconds on a monotonic clock (for deadlines). */
unsigned long sel_net_now_ms(void);
/* SELECTA_CA_FILE or NULL. */
const char* sel_net_ca_file(void);
/* The OS trust store as one malloc'd, NUL-terminated PEM text (macOS: Keychain export through
 * `security`, Linux: the distribution bundle), or NULL when none is found or the OS has none
 * (the Amiga). The caller frees it. *len is the text length without the NUL. */
char* sel_net_os_ca_bundle(size_t* len);

/* UDP on the same table (sel_net_close closes it), both back ends (I1004 Amiga, I1530c POSIX). Addresses are dotted
 * quads. open returns a handle; broadcast enables SO_BROADCAST; send returns 0; recv returns the datagram length or
 * SEL_NET_E_TIMEOUT after timeout_ms (`from` / `from_port` may be NULL). The environment guard does not apply. */
int sel_net_udp_open(void);
int sel_net_udp_broadcast(int h);
int sel_net_udp_send(int h, const char* ip, unsigned port, const void* data, size_t len);
/* Sends to 255.255.255.255 and, on POSIX, to every up non-loopback IPv4 interface's directed broadcast (some LANs drop
 * the limited broadcast, I1530 live test). Needs sel_net_udp_broadcast first; 0 when at least one send went out. */
int sel_net_udp_broadcast_send(int h, unsigned port, const void* data, size_t len);
int sel_net_udp_recv(int h, void* buf, size_t cap, unsigned timeout_ms, char* from, size_t from_cap, unsigned* from_port);

/* Pure helpers shared by both back ends (src/library/net/netpolicy.c). */
/* 1 when host is allowed by the allow list (list NULL or empty allows all). */
int sel_net_allowed(const char* allow_list, const char* host);
/* Look up host in a map string; on a hit fill addr/port and return 1. */
int sel_net_map_lookup(const char* map, const char* host, char* addr, size_t addr_cap, unsigned* port);

#endif
