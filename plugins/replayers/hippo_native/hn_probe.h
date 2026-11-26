/* Probe helpers shared by the Hippo native wrappers' probe.c; static inline so the manifest unit stays self-contained. */
#ifndef SEL_HN_PROBE_H
#define SEL_HN_PROBE_H

#include <selecta/replayer.h>

#include <stddef.h>
#include <string.h>

static inline int hn_magic_at(const uint8_t* d, size_t n, size_t at, const char* m) {
    size_t l = strlen(m);
    return d != NULL && n >= at + l && memcmp(d + at, m, l) == 0;
}

/* 1 when the path `name` has extension `ext` or the Amiga prefix form `ext.` (case-insensitive, base name only). */
static inline int hn_name_is(const char* name, const char* ext) {
    const char* base = name;
    const char* p;
    size_t l = strlen(ext), i;
    if (name == NULL) {
        return 0;
    }
    for (p = name; *p != '\0'; p++) {
        if (*p == '/' || *p == ':') {
            base = p + 1;
        }
    }
    for (i = 0; i < l; i++) {
        char a = base[i], b = ext[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
        if (a != b) {
            break;
        }
    }
    if (i == l && base[l] == '.') {
        return 1; /* prefix form: bd.song */
    }
    p = strrchr(base, '.');
    if (p == NULL || strlen(p + 1) != l) {
        return 0;
    }
    for (i = 0; i < l; i++) {
        char a = p[1 + i];
        if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
        if (a != ext[i]) {
            return 0;
        }
    }
    return 1;
}

#endif
