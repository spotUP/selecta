/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Port of bbmp backends/mend.py. Tried only when ZXTune refuses a file as it is (adapter.c rp_open).
 *   .hvl .ahx  closing zero bytes of the title and instrument names that the file lost
 *   .ftc       file ends inside its last sample or ornament: zero padding
 *   .sap       last Atari binary block ends before its stated end: zero fill
 *   .st11      Sound Tracker 1.1 values ZXTune checks and the replay never uses */
#include "song_mend.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#define MAX_SIZE (16u << 20)
#define FTC_PAD (3u + 256u * 5u)
#define ST_SAMPLES 15u
#define ST_SAMPLE 130u
#define ST_PATTERN_LENGTH 3008u
#define ST_PATTERNS 3009u
#define ST_PATTERN 576u
#define ST_ROW 9u

static uint8_t* grow(const uint8_t* d, size_t n, size_t extra, size_t* out) {
    uint8_t* r = (uint8_t*)calloc(n + extra, 1u);
    if (r != NULL) {
        memcpy(r, d, n);
        *out = n + extra;
    }
    return r;
}

static uint8_t* mend_names(const uint8_t* d, size_t n, size_t* out) {
    size_t names, zeros = 0, i, missing;
    if (n < 16u || (memcmp(d, "HVL", 3) != 0 && memcmp(d, "THX", 3) != 0)) {
        return NULL;
    }
    names = (size_t)d[4] << 8 | d[5];
    if (names < 16u || names > n) {
        return NULL;
    }
    for (i = names; i < n; i++) {
        zeros += d[i] == 0u;
    }
    if ((size_t)d[12] + 1u <= zeros) {
        return NULL;
    }
    missing = (size_t)d[12] + 1u - zeros;
    return missing <= 64u ? grow(d, n, missing, out) : NULL;
}

static uint8_t* mend_ftc(const uint8_t* d, size_t n, size_t* out) {
    return n >= 8u && memcmp(d, "Module: ", 8) == 0 ? grow(d, n, FTC_PAD, out) : NULL;
}

static uint8_t* mend_sap(const uint8_t* d, size_t n, size_t* out) {
    size_t at = 0, start, end;
    int found = 0;
    if (n < 3u || memcmp(d, "SAP", 3) != 0) {
        return NULL;
    }
    for (at = 0; at + 1u < n; at++) {
        if (d[at] == 0xFFu && d[at + 1u] == 0xFFu) {
            found = 1;
            break;
        }
    }
    if (!found) {
        return NULL;
    }
    at += 2u;
    while (at + 4u <= n) {
        if (d[at] == 0xFFu && d[at + 1u] == 0xFFu) {
            at += 2u;
            continue;
        }
        start = (size_t)d[at] | (size_t)d[at + 1u] << 8;
        end = (size_t)d[at + 2u] | (size_t)d[at + 3u] << 8;
        if (end < start) {
            return NULL;
        }
        at += 4u + end - start + 1u;
    }
    return at > n && at - n <= 0x10000u ? grow(d, n, at - n, out) : NULL;
}

static uint8_t* mend_st11(const uint8_t* d, size_t n, size_t* out) {
    size_t base = n >= 8u && memcmp(d, "ZXAYST11", 8) == 0 ? 56u : 0u;
    size_t s, i, p, first, rows;
    uint8_t* o;
    if (n < base + ST_PATTERNS + ST_PATTERN) {
        return NULL;
    }
    rows = d[base + ST_PATTERN_LENGTH];
    if (rows < 1u || rows > 64u) {
        return NULL;
    }
    o = (uint8_t*)malloc(n);
    if (o == NULL) {
        return NULL;
    }
    memcpy(o, d, n);
    for (s = 0; s < ST_SAMPLES; s++) {
        size_t at = base + s * ST_SAMPLE;
        for (i = 0; i < 32u; i++) {
            o[at + 32u + i] &= 0xDFu;
            o[at + 64u + 2u * i + 1u] &= 0x1Fu;
        }
        if (o[at + 128u] > 31u) {
            o[at + 128u] = 0;
            o[at + 129u] = 0;
        }
        if (o[at + 129u] > 31u) {
            o[at + 129u] = 31u;
        }
    }
    first = base + ST_PATTERNS;
    for (p = 0; p < (n - first) / ST_PATTERN; p++) {
        memset(o + first + p * ST_PATTERN + rows * ST_ROW, 0, ST_PATTERN - rows * ST_ROW);
    }
    if (memcmp(o, d, n) == 0) {
        free(o);
        return NULL;
    }
    *out = n;
    return o;
}

uint8_t* zx_mend(const char* name, const uint8_t* data, size_t size, size_t* out_size) {
    const char* dot = name != NULL ? strrchr(name, '.') : NULL;
    char ext[8];
    size_t i;
    if (dot == NULL || data == NULL || size > MAX_SIZE || strlen(dot) >= sizeof ext) {
        return NULL;
    }
    for (i = 0; dot[i] != '\0'; i++) {
        ext[i] = (char)tolower((unsigned char)dot[i]);
    }
    ext[i] = '\0';
    if (strcmp(ext, ".hvl") == 0 || strcmp(ext, ".ahx") == 0) {
        return mend_names(data, size, out_size);
    }
    if (strcmp(ext, ".ftc") == 0) {
        return mend_ftc(data, size, out_size);
    }
    if (strcmp(ext, ".sap") == 0) {
        return mend_sap(data, size, out_size);
    }
    if (strcmp(ext, ".st11") == 0) {
        return mend_st11(data, size, out_size);
    }
    return NULL;
}
