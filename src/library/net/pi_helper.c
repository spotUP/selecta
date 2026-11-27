/* Raspberry Pi helper client (I1530c); see pi_helper.h. */
#include "pi_helper.h"

#include "http.h"
#include "net.h"

#include <stdio.h>
#include <string.h>

/* Copies the next space-separated field of [*p, end) into out; 0 when none or it does not fit. */
static int next_field(const char** p, const char* end, char* out, size_t cap) {
    const char* s = *p;
    size_t n;
    while (s < end && *s == ' ') {
        s++;
    }
    for (n = 0; s + n < end && s[n] != ' ' && s[n] != '\r' && s[n] != '\n' && s[n] != '\0'; n++) {
    }
    if (n == 0 || n >= cap) {
        return 0;
    }
    memcpy(out, s, n);
    out[n] = '\0';
    *p = s + n;
    return 1;
}

int sel_pi_parse_reply(const char* data, size_t len, sel_pi_info* out) {
    static const char magic[] = "SELECTA-PI ";
    const char* p;
    const char* end;
    char port[8];
    sel_pi_info r;
    unsigned long v = 0;
    size_t i;
    if (data == NULL || out == NULL || len < sizeof magic - 1 || memcmp(data, magic, sizeof magic - 1) != 0) {
        return 0;
    }
    p = data + sizeof magic - 1;
    end = data + len;
    memset(&r, 0, sizeof r);
    if (!next_field(&p, end, r.name, sizeof r.name) || !next_field(&p, end, r.version, sizeof r.version) ||
        !next_field(&p, end, port, sizeof port)) {
        return 0;
    }
    for (i = 0; port[i] != '\0'; i++) {
        if (port[i] < '0' || port[i] > '9') {
            return 0;
        }
        v = v * 10u + (unsigned long)(port[i] - '0');
    }
    if (v == 0 || v > 65535u) {
        return 0;
    }
    r.port = (unsigned)v;
    if (!next_field(&p, end, r.features, sizeof r.features)) {
        r.features[0] = '\0'; /* a daemon with every feature off sends an empty list */
    }
    memcpy(r.addr, out->addr, sizeof r.addr);
    *out = r;
    return 1;
}

int sel_pi_find(sel_pi_info* out, unsigned wait_ms) {
    static const char ask[] = "SELECTA-PI?";
    char buf[256], from[16];
    unsigned long end = sel_net_now_ms() + wait_ms;
    int h = sel_net_udp_open();
    if (h < 0) {
        return SEL_PI_FIND_NET;
    }
    if (sel_net_udp_broadcast(h) != 0 || sel_net_udp_broadcast_send(h, SEL_PI_DISCOVERY_PORT, ask, sizeof ask - 1) != 0) {
        sel_net_close(h);
        return SEL_PI_FIND_NET;
    }
    for (;;) {
        unsigned long now = sel_net_now_ms();
        int n;
        if (now >= end) {
            break;
        }
        n = sel_net_udp_recv(h, buf, sizeof buf, (unsigned)(end - now), from, sizeof from, NULL);
        if (n > 0 && sel_pi_parse_reply(buf, (size_t)n, out)) {
            snprintf(out->addr, sizeof out->addr, "%s", from);
            sel_net_close(h);
            return SEL_PI_FIND_FOUND;
        }
        if (n < 0) {
            break; /* timeout or error: the window is over */
        }
    }
    sel_net_close(h);
    return SEL_PI_FIND_NONE;
}

int sel_pi_has_feature(const char* features, const char* feature) {
    size_t n = feature != NULL ? strlen(feature) : 0;
    const char* p = features;
    if (p == NULL || n == 0) {
        return 0;
    }
    for (;;) {
        const char* c = strchr(p, ',');
        size_t len = c != NULL ? (size_t)(c - p) : strlen(p);
        if (len == n && memcmp(p, feature, n) == 0) {
            return 1;
        }
        if (c == NULL) {
            return 0;
        }
        p = c + 1;
    }
}

static int discard_sink(void* ctx, const void* data, size_t len) {
    (void)ctx;
    (void)data;
    return len <= 4096u; /* /health is a short JSON object */
}

static int http_probe(const char* addr, unsigned port) {
    char url[96];
    sel_http_req req;
    sel_http_res res;
    memset(&req, 0, sizeof req);
    memset(&res, 0, sizeof res);
    snprintf(url, sizeof url, "http://%s:%u/health", addr, port);
    req.url = url;
    req.connect_ms = 1000u;
    req.first_byte_ms = 1000u;
    req.total_ms = 2000u;
    return sel_http_request(&req, discard_sink, NULL, &res) == SEL_HTTP_OK && res.status == 200;
}

/* shortcut: 4 cached helpers, the oldest replaced; one Pi per LAN is the use case. */
#define PI_CACHE 4u
static struct {
    char addr[64];
    unsigned port;
    int ok;
} g_cache[PI_CACHE];
static unsigned g_cache_n, g_cache_next;

int sel_pi_available(const char* addr, unsigned port, sel_pi_probe_fn probe) {
    unsigned i;
    int ok;
    if (addr == NULL || addr[0] == '\0' || strlen(addr) >= sizeof g_cache[0].addr) {
        return 0;
    }
    if (port == 0) {
        port = SEL_PI_HTTP_PORT;
    }
    for (i = 0; i < g_cache_n; i++) {
        if (g_cache[i].port == port && strcmp(g_cache[i].addr, addr) == 0) {
            return g_cache[i].ok;
        }
    }
    ok = (probe != NULL ? probe : http_probe)(addr, port) ? 1 : 0;
    i = g_cache_n < PI_CACHE ? g_cache_n++ : g_cache_next++ % PI_CACHE;
    snprintf(g_cache[i].addr, sizeof g_cache[i].addr, "%s", addr);
    g_cache[i].port = port;
    g_cache[i].ok = ok;
    return ok;
}

void sel_pi_health_reset(void) {
    g_cache_n = 0;
    g_cache_next = 0;
}

const char* sel_pi_down_line(void) {
    return "Raspberry Pi helper not reachable, playing without it";
}

static int pi_pct(const char* s, char* out, size_t n) {
    size_t o = 0;

    for (; *s != '\0'; s++) {
        unsigned char ch = (unsigned char)*s;

        if (o + 4 > n) {
            return 0;
        }
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' ||
            ch == '.' || ch == '~') {
            out[o++] = (char)ch;
        } else {
            o += (size_t)snprintf(out + o, n - o, "%%%02X", ch);
        }
    }
    out[o] = '\0';
    return 1;
}

int sel_pi_url(char* out, size_t n, const char* addr, unsigned port, const char* route, const char* key, const char* arg,
               const char* value) {
    char k[128], v[1024];
    int w;

    if (out == NULL || n == 0 || addr == NULL || addr[0] == '\0' || route == NULL || route[0] != '/' ||
        !pi_pct(key != NULL ? key : "", k, sizeof k) || (arg != NULL && !pi_pct(value != NULL ? value : "", v, sizeof v))) {
        return 0;
    }
    w = arg != NULL ? snprintf(out, n, "http://%s:%u%s?key=%s&%s=%s", addr, port ? port : SEL_PI_HTTP_PORT, route, k, arg, v)
                    : snprintf(out, n, "http://%s:%u%s?key=%s", addr, port ? port : SEL_PI_HTTP_PORT, route, k);
    return w > 0 && (size_t)w < n;
}

int sel_pi_route_decode(int pi_decode_on, int native_ok, const char* addr, unsigned port, sel_pi_probe_fn probe) {
    return pi_decode_on && !native_ok && sel_pi_available(addr, port, probe);
}

void sel_pi_pcm_header(unsigned char out[SEL_PI_PCM_HEADER], unsigned long rate, unsigned long channels) {
    unsigned i;
    memcpy(out, "SELPCM16", 8u);
    for (i = 0; i < 4u; i++) {
        out[8u + i] = (unsigned char)(rate >> (24u - 8u * i));
        out[12u + i] = (unsigned char)(channels >> (24u - 8u * i));
    }
}

typedef struct pi_pcm_sink {
    FILE* f;
    unsigned long bytes;
} pi_pcm_sink;

static int pi_pcm_write(void* ctx, const void* data, size_t len) {
    pi_pcm_sink* s = (pi_pcm_sink*)ctx;
    if (fwrite(data, 1, len, s->f) != len) {
        return 0;
    }
    s->bytes += (unsigned long)len;
    return 1;
}

int sel_pi_decode_file(const char* addr, unsigned port, const char* key, const char* name, unsigned rate,
                       const void* song, size_t size, const char* out_path) {
    char url[1400];
    size_t used;
    unsigned char head[SEL_PI_PCM_HEADER];
    pi_pcm_sink sink;
    sel_http_req req;
    sel_http_res res;
    int ok;

    if (song == NULL || size == 0 || out_path == NULL || rate == 0 ||
        !sel_pi_url(url, sizeof url - 32u, addr, port, "/pcm", key, "name", name != NULL ? name : "")) {
        return 0;
    }
    used = strlen(url);
    snprintf(url + used, sizeof url - used, "&rate=%u&ch=2", rate);
    sink.f = fopen(out_path, "wb");
    if (sink.f == NULL) {
        return 0;
    }
    sink.bytes = 0;
    sel_pi_pcm_header(head, rate, 2u);
    memset(&req, 0, sizeof req);
    req.method = "POST";
    req.url = url;
    req.body = song;
    req.body_len = size;
    req.connect_ms = 3000u;
    req.first_byte_ms = 120000u; /* the daemon renders the whole song first */
    req.total_ms = 900000u;
    memset(&res, 0, sizeof res);
    ok = fwrite(head, 1, sizeof head, sink.f) == sizeof head && sel_http_request(&req, pi_pcm_write, &sink, &res) == SEL_HTTP_OK &&
         res.status == 200 && strcmp(res.content_type, "audio/l16") == 0 && sink.bytes >= 4u;
    if (fclose(sink.f) != 0) {
        ok = 0;
    }
    if (!ok) {
        remove(out_path);
    }
    return ok;
}

static int is_https(const char* url) {
    static const char p[] = "https://";
    size_t i;

    for (i = 0; p[i] != '\0'; i++) {
        char c = url[i];
        if (c >= 'A' && c <= 'Z') {
            c = (char)(c + 32);
        }
        if (c != p[i]) {
            return 0;
        }
    }
    return 1;
}

/* The shared rule: usable says the setting is on and the helper healthy; the URL test and the rewrite live here only. */
static int tls_rewrite(char* out, size_t n, const char* url, int usable, const char* addr, unsigned port, const char* key) {
    if (out == NULL || n == 0) {
        return 0;
    }
    if (url == NULL || strlen(url) >= n) {
        out[0] = '\0';
        return 0;
    }
    if (usable && is_https(url) && sel_pi_url(out, n, addr, port, "/fetch", key, "url", url)) {
        return 1;
    }
    strcpy(out, url);
    return 0;
}

int sel_pi_tls_url(char* out, size_t n, const char* url, int pi_tls_on, const char* addr, unsigned port, const char* key,
                   sel_pi_probe_fn probe) {
    int usable = pi_tls_on && url != NULL && is_https(url) && addr != NULL && addr[0] != '\0' &&
                 sel_pi_available(addr, port, probe);
    return tls_rewrite(out, n, url, usable, addr, port, key);
}

/* The stored setting. usable drops to 0 before the strings change and comes back after, so a fetch that starts after
 * the change sees the new route or the direct path.
 * shortcut: no lock or barrier, so a fetch thread that read usable==1 just before an address change can copy a
 * half-written addr/key once (that fetch fails); add a lock if pi.addr changes while fetches run. */
static struct {
    volatile int usable;
    char addr[sizeof g_cache[0].addr]; /* every address sel_pi_available takes, raspberrypi.local included */
    unsigned port;
    char key[128];
} g_tls;

void sel_pi_tls_set(int pi_tls_on, const char* addr, unsigned port, const char* key, sel_pi_probe_fn probe) {
    int ok = pi_tls_on && addr != NULL && addr[0] != '\0' && strlen(addr) < sizeof g_tls.addr &&
             sel_pi_available(addr, port, probe);

    if (ok && g_tls.usable && g_tls.port == port && strcmp(g_tls.addr, addr) == 0 &&
        strcmp(g_tls.key, key != NULL ? key : "") == 0) {
        return;
    }
    g_tls.usable = 0;
    if (ok) {
        snprintf(g_tls.addr, sizeof g_tls.addr, "%s", addr);
        snprintf(g_tls.key, sizeof g_tls.key, "%s", key != NULL ? key : "");
        g_tls.port = port;
        g_tls.usable = 1;
    }
}

int sel_pi_tls_usable(void) {
    return g_tls.usable;
}

int sel_pi_tls_route(char* out, size_t n, const char* method, const char* url) {
    /* /fetch answers GET only (tools/pi/pi_routes.py has no HEAD), so every other method stays direct */
    return tls_rewrite(out, n, url, g_tls.usable && method != NULL && strcmp(method, "GET") == 0, g_tls.addr, g_tls.port,
                       g_tls.key);
}
