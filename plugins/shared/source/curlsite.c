/* Shared curl scraper of the yt-dlp sites (I285p-P3); see curlsite.h. */
#include "source/curlsite.h"
#include "source/ytdlp.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __amigaos__
/* The Amiga has no curl child (same stub as ytdlp.c, I285i): the call fails at once and libc needs no pclose. */
#define popen(cmd, mode) ((void)(cmd), (void)(mode), (FILE*)NULL)
#define pclose(f) ((void)(f), -1)
#endif

char* curlsite_get(const char* url, size_t cap) {
    char cmd[1100], *buf;
    size_t got = 0, r;
    FILE* f;
    int st;

    /* -L: Bandcamp and Mixcloud redirect to the canonical host. The agent string: Bandcamp answers a bare curl with a captcha page. */
    snprintf(cmd, sizeof cmd, "curl -s -f -L --max-time 20 -A 'Mozilla/5.0 (compatible; Selecta)' ");
    if (url == NULL || !ytdlp_quote(cmd, sizeof cmd - 16u, url)) {
        return NULL;
    }
    strcat(cmd, " 2>/dev/null");
    if ((buf = malloc(cap)) == NULL || (f = ytdlp_popen(cmd)) == NULL) {
        free(buf);
        return NULL;
    }
    while (got + 1u < cap && (r = fread(buf + got, 1, cap - 1u - got, f)) > 0) {
        got += r;
    }
    buf[got] = '\0';
    st = ytdlp_pclose(f);
    if (st != 0 || got == 0u) {
        free(buf);
        return NULL;
    }
    return buf;
}

int curlsite_pct(const char* s, char* out, size_t n) {
    size_t o = 0;

    for (; *s != '\0'; s++) {
        unsigned char c = (unsigned char)*s;

        if (o + 4u > n) {
            return 0;
        }
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out[o++] = (char)c;
        } else {
            o += (size_t)snprintf(out + o, n - o, "%%%02X", c);
        }
    }
    out[o] = '\0';
    return 1;
}

/* Appends code point cp as UTF-8 at dst[*o] when it fits in n (one byte kept for the NUL). */
static void put_utf8(char* dst, size_t* o, size_t n, unsigned cp) {
    size_t need = cp < 0x80u ? 1u : cp < 0x800u ? 2u : 3u;

    if (*o + need >= n) {
        return;
    }
    if (cp < 0x80u) {
        dst[(*o)++] = (char)cp;
    } else if (cp < 0x800u) {
        dst[(*o)++] = (char)(0xC0u | (cp >> 6));
        dst[(*o)++] = (char)(0x80u | (cp & 0x3Fu));
    } else {
        dst[(*o)++] = (char)(0xE0u | (cp >> 12));
        dst[(*o)++] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        dst[(*o)++] = (char)(0x80u | (cp & 0x3Fu));
    }
}

void curlsite_json_compact(char* s) {
    char* o = s;
    int in_str = 0;

    for (; *s != '\0'; s++) {
        if (in_str) {
            if (*s == '\\' && s[1] != '\0') {
                *o++ = *s++;
            } else if (*s == '"') {
                in_str = 0;
            }
        } else if (*s == '"') {
            in_str = 1;
        } else if (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r') {
            continue;
        }
        *o++ = *s;
    }
    *o = '\0';
}

/* shortcut: the same decoder as json_text in plugins/sources/youtube/youtube.c (left there so this row stays out of the YouTube
 * plugin); fold youtube.c onto this one when that file is next edited. */
const char* curlsite_json_text(const char* s, char* dst, size_t n) {
    size_t o = 0;

    for (; *s != '\0' && *s != '"'; s++) {
        unsigned cp = (unsigned char)*s;

        if (*s == '\\' && s[1] != '\0') {
            s++;
            cp = (unsigned char)*s;
            if (*s == 'n' || *s == 't' || *s == 'r') {
                cp = ' ';
            } else if (*s == 'u' && isxdigit((unsigned char)s[1]) && isxdigit((unsigned char)s[2]) && isxdigit((unsigned char)s[3]) &&
                       isxdigit((unsigned char)s[4])) {
                char h[5] = {s[1], s[2], s[3], s[4], '\0'};

                cp = (unsigned)strtoul(h, NULL, 16);
                s += 4;
            }
        }
        put_utf8(dst, &o, n, cp);
    }
    if (n > 0u) {
        dst[o] = '\0';
    }
    return *s == '"' ? s + 1 : s;
}

void curlsite_html_text(char* s) {
    static const struct {
        const char* name;
        char ch;
    } named[] = {{"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}, {"&nbsp;", ' '}};
    size_t o = 0, i, len;

    for (i = 0; s[i] != '\0';) {
        if (s[i] == '&') {
            size_t k;
            int hit = 0;

            for (k = 0; k < sizeof named / sizeof named[0]; k++) {
                size_t nl = strlen(named[k].name);

                if (strncmp(s + i, named[k].name, nl) == 0) {
                    s[o++] = named[k].ch;
                    i += nl;
                    hit = 1;
                    break;
                }
            }
            if (!hit && s[i + 1] == '#') {
                int hex = s[i + 2] == 'x' || s[i + 2] == 'X';
                char* tail;
                unsigned long cp = strtoul(s + i + 2 + hex, &tail, hex ? 16 : 10);

                if (*tail == ';' && tail > s + i + 2 + hex && cp > 0ul && cp < 0x10000ul) {
                    char u[4];
                    size_t ul = 0, j;

                    put_utf8(u, &ul, sizeof u, (unsigned)cp); /* at most 3 bytes plus the kept NUL slot */
                    for (j = 0; j < ul; j++) {
                        s[o++] = u[j];
                    }
                    i = (size_t)(tail - s) + 1u;
                    hit = 1;
                }
            }
            if (hit) {
                continue;
            }
        }
        if ((unsigned char)s[i] <= ' ' && (o == 0u || s[o - 1u] == ' ')) { /* control characters and runs of blanks become one space */
            i++;
            continue;
        }
        s[o++] = (unsigned char)s[i] < ' ' ? ' ' : s[i];
        i++;
    }
    s[o] = '\0';
    for (len = o; len > 0u && s[len - 1u] == ' '; len--) {
        s[len - 1u] = '\0';
    }
    for (i = 0; s[i] == ' '; i++) {
    }
    if (i > 0u) {
        memmove(s, s + i, strlen(s + i) + 1u);
    }
}
