/* Jam party guest server (I1544b; design thoughts/shared/designs/2026-12-05-i1543-jam-party.md sections 3, 8).
 * Serves the guest page at /j/<token> and a whitelisted JSON API at /j/<token>/api/<verb>: status, queue?since=N,
 * sources, search?src=&q=, add?key=. Nothing off that list reaches the host; a wrong token answers 404. Guests are
 * named by the page's jam_name cookie; the server gives each guest a jam_gid cookie "<id>.<secret>" on first use, so a
 * guest cannot add under another guest's id. Adds go through sel_jam_add (fair slot, 3 waiting per guest) after the
 * source check and the rate limit (2 adds per 10 s per guest). Same socket layer as cast_http (sel_net_listen), single
 * threaded, one request per connection: the host pumps sel_jam_http_poll on the thread that owns the queue. */
#ifndef SELECTA_SHARED_JAM_HTTP_H
#define SELECTA_SHARED_JAM_HTTP_H

#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include "jam.h"

#define SEL_JAM_HTTP_RATE_ADDS 2
#define SEL_JAM_HTTP_RATE_SECS 10
#define SEL_JAM_HTTP_E_SESSION -110 /* sel_jam not active (no token) */

/* What the host supplies. Every hook runs on the polling thread. Hooks that write JSON write one complete JSON value
 * into out (cap bytes, NUL terminated) and return 0, or -1 for {"error":"unavailable"}. A NULL hook answers
 * {"error":"unavailable"} too, except `allowed` (NULL: no source is allowed) and `name` (NULL: the path's last part). */
typedef struct sel_jam_http_ops {
    /* The queue and the first waiting position (playing index + 1, 0 when nothing plays; I1544a). */
    sel_queue* (*queue)(void* ctx, uint32_t* from);
    /* After a successful add: bump the host's change feed (the engine emits QUEUE_CHANGED). May be NULL. */
    void (*changed)(void* ctx);
    /* 1 when guests may search and add from this source id (decision 11.3; the host never allows local files). */
    int (*allowed)(void* ctx, const char* source_id);
    /* {"title":..,"artist":..,"position":s,"duration":s} */
    int (*status)(void* ctx, char* out, size_t cap);
    /* [{"id":..,"name":..}] of the allowed searchable sources */
    int (*sources)(void* ctx, char* out, size_t cap);
    /* {"hits":[{"key":..,"title":..,"artist":..}]}; keys are song keys "<source id>:<path>" */
    int (*search)(void* ctx, const char* source_id, const char* query, char* out, size_t cap);
    /* Title and artist of a queue path for the guest list; never a local path. Return 0 when filled. */
    int (*name)(void* ctx, const char* path, char* title, size_t title_cap, char* artist, size_t artist_cap);
    /* Seconds clock for the rate limit; NULL uses time(). Tests pass their own. */
    time_t (*now)(void* ctx);
} sel_jam_http_ops;

typedef struct sel_jam_http_guest {
    uint32_t id; /* sel_jam guest id, 0 = free slot */
    char secret[SEL_HTTP_TOKEN_LEN + 1];
    time_t adds[SEL_JAM_HTTP_RATE_ADDS]; /* times of the last adds, oldest first */
} sel_jam_http_guest;

typedef struct sel_jam_http {
    int lh; /* listen handle, -1 when closed */
    unsigned port;
    sel_jam* jam;
    const sel_jam_http_ops* ops;
    void* ctx;
    sel_jam_http_guest guests[SEL_JAM_GUESTS_MAX];
    unsigned requests;
    unsigned refused; /* requests answered 404 or a non-whitelisted verb */
} sel_jam_http;

/* The guest page (plugins/shared/jam/guest_page.html, embedded at build time by cmake/embed_blob.cmake). */
extern const unsigned char sel_jam_guest_page[];
extern const unsigned long sel_jam_guest_page_len;

/* Starts listening on an ephemeral port for the active session `jam`. 0, a negative SEL_NET_E_* code, or
 * SEL_JAM_HTTP_E_SESSION. `jam`, `ops` and `ctx` must outlive the server. */
int sel_jam_http_open(sel_jam_http* s, sel_jam* jam, const sel_jam_http_ops* ops, void* ctx);
/* "http://<ip>:<port>/j/<token>": the join link and QR text. 0 on success. */
int sel_jam_http_url(const sel_jam_http* s, const char* ip, char* out, size_t cap);
/* Accepts one connection within timeout_ms and answers its one request. 1 answered, 0 nobody, negative on error. */
int sel_jam_http_poll(sel_jam_http* s, unsigned timeout_ms);
/* Host kick: drops the guest from the session (and their waiting songs) and forgets their cookie secret. */
int sel_jam_http_kick(sel_jam_http* s, uint32_t guest_id);
void sel_jam_http_close(sel_jam_http* s);

/* Pure, for the host test: answers one request line target ("/j/<token>/api/add?key=..") with cookie header value
 * `cookie` (may be NULL). Writes the HTTP status code, an optional Set-Cookie value and the body into the out args; the
 * body is either JSON or the page (then *page is 1 and body is untouched). */
int sel_jam_http_answer(sel_jam_http* s, const char* target, const char* cookie, char* body, size_t cap,
                        char* set_cookie, size_t set_cap, int* page);

#endif
