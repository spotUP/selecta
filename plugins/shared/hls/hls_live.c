/* Live HLS playlist and segment ring; see hls_live.h. */
#include "hls/hls_live.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void sel_hls_live_init(sel_hls_live* h, unsigned window, double start) {
    memset(h, 0, sizeof *h);
    h->window = window == 0 ? SEL_HLS_WINDOW_DEFAULT : window > SEL_HLS_WINDOW_MAX ? SEL_HLS_WINDOW_MAX : window;
    h->start = start < 0 ? SEL_HLS_START_DEFAULT : start;
}

static unsigned char* dup_bytes(const void* data, size_t len) {
    unsigned char* p = (unsigned char*)malloc(len > 0 ? len : 1);

    if (p != NULL && len > 0) {
        memcpy(p, data, len);
    }
    return p;
}

int sel_hls_live_set_init(sel_hls_live* h, const void* data, size_t len) {
    unsigned char* p = dup_bytes(data, len);

    if (p == NULL) {
        return -1;
    }
    free(h->init);
    h->init = p;
    h->init_len = len;
    return 0;
}

int sel_hls_live_add(sel_hls_live* h, const void* data, size_t len, double dur) {
    unsigned char* p = dup_bytes(data, len);

    if (p == NULL) {
        return -1;
    }
    if (h->count == h->window) {
        free(h->seg[0].data);
        memmove(&h->seg[0], &h->seg[1], (h->count - 1) * sizeof h->seg[0]);
        h->count--;
    }
    h->seg[h->count].data = p;
    h->seg[h->count].len = len;
    h->seg[h->count].dur = dur;
    h->seg[h->count].seq = h->next_seq++;
    h->count++;
    return 0;
}

int sel_hls_live_playlist(const sel_hls_live* h, char* out, size_t cap) {
    double maxd = 0;
    size_t used;
    unsigned i;
    int n, td;

    if (h->init == NULL || h->count == 0) {
        return -1;
    }
    for (i = 0; i < h->count; i++) {
        maxd = h->seg[i].dur > maxd ? h->seg[i].dur : maxd;
    }
    td = (int)maxd; /* TARGETDURATION must cover every EXTINF; round up (no libm on every target) */
    td += maxd - td > 0.001 || td < 1 ? 1 : 0;
    n = snprintf(out, cap,
                 "#EXTM3U\n#EXT-X-VERSION:7\n#EXT-X-TARGETDURATION:%d\n#EXT-X-MEDIA-SEQUENCE:%lu\n"
                 "#EXT-X-INDEPENDENT-SEGMENTS\n#EXT-X-MAP:URI=\"init.mp4\"\n",
                 td, h->seg[0].seq);
    if (n < 0 || (size_t)n >= cap) {
        return -1;
    }
    used = (size_t)n;
    if (h->start > 0) {
        n = snprintf(out + used, cap - used, "#EXT-X-START:TIME-OFFSET=-%.3f\n", h->start);
        if (n < 0 || (size_t)n >= cap - used) {
            return -1;
        }
        used += (size_t)n;
    }
    for (i = 0; i < h->count; i++) {
        n = snprintf(out + used, cap - used, "#EXTINF:%.3f,\ns%lu.m4s\n", h->seg[i].dur, h->seg[i].seq);
        if (n < 0 || (size_t)n >= cap - used) {
            return -1;
        }
        used += (size_t)n;
    }
    return (int)used;
}

int sel_hls_live_get(void* ctx, const char* name, unsigned char** data, size_t* len, const char** mime) {
    const sel_hls_live* h = (const sel_hls_live*)ctx;
    unsigned long seq;
    char tail[8];
    unsigned i;

    if (strcmp(name, "live.m3u8") == 0) {
        char buf[256 + SEL_HLS_WINDOW_MAX * 48];
        int n = sel_hls_live_playlist(h, buf, sizeof buf);

        if (n < 0 || (*data = dup_bytes(buf, (size_t)n)) == NULL) {
            return -1;
        }
        *len = (size_t)n;
        *mime = "application/vnd.apple.mpegurl";
        return 0;
    }
    if (strcmp(name, "init.mp4") == 0) {
        if (h->init == NULL || (*data = dup_bytes(h->init, h->init_len)) == NULL) {
            return -1;
        }
        *len = h->init_len;
        *mime = "video/mp4";
        return 0;
    }
    if (sscanf(name, "s%lu%7s", &seq, tail) == 2 && strcmp(tail, ".m4s") == 0) {
        for (i = 0; i < h->count; i++) {
            if (h->seg[i].seq == seq) {
                if ((*data = dup_bytes(h->seg[i].data, h->seg[i].len)) == NULL) {
                    return -1;
                }
                *len = h->seg[i].len;
                *mime = "video/iso.segment";
                return 0;
            }
        }
    }
    return -1;
}

void sel_hls_live_free(sel_hls_live* h) {
    unsigned i;

    free(h->init);
    for (i = 0; i < h->count; i++) {
        free(h->seg[i].data);
    }
    memset(h, 0, sizeof *h);
}
