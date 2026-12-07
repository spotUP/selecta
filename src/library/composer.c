/* Composer name normalisation (composer.h; plan I182, T85). */
#include "composer.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static int is_alnum(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c >= 0x80u;
}

/* Copies `name` without "(...)" groups; "Last, First" with exactly one comma becomes "First Last". Whitespace is
 * collapsed and trimmed. Case and other punctuation are kept. */
static void clean(const char* name, char* out, size_t cap) {
    char tmp[SEL_COMPOSER_MAX];
    size_t n = 0, commas = 0, comma_at = 0, i, o = 0;
    int depth = 0, space = 1;

    for (i = 0; name[i] != '\0' && n + 1 < sizeof tmp; i++) {
        unsigned char c = (unsigned char)name[i];

        if (c == '(') {
            depth++;
        } else if (c == ')') {
            if (depth > 0) depth--;
        } else if (depth == 0) {
            if (c == ',') {
                commas++;
                comma_at = n;
            }
            tmp[n++] = (char)c;
        }
    }
    tmp[n] = '\0';
    if (commas == 1) {
        char swapped[SEL_COMPOSER_MAX];

        memcpy(swapped, tmp + comma_at + 1, n - comma_at - 1u);
        swapped[n - comma_at - 1u] = ' ';
        memcpy(swapped + n - comma_at, tmp, comma_at);
        swapped[n] = '\0';
        memcpy(tmp, swapped, n + 1u);
    }
    for (i = 0; tmp[i] != '\0' && o + 1 < cap; i++) {
        char c = tmp[i];

        if (c == ' ' || c == '\t' || (c == ',' && commas == 1)) {
            if (!space) out[o++] = ' ';
            space = 1;
        } else {
            out[o++] = c;
            space = 0;
        }
    }
    while (o > 0 && out[o - 1] == ' ') o--;
    out[o] = '\0';
}

static void fold(const char* text, char* out, size_t cap) {
    size_t o = 0;
    int space = 1;

    for (; *text != '\0' && o + 1 < cap; text++) {
        unsigned char c = (unsigned char)*text;

        if (!is_alnum(c)) {
            if (!space) out[o++] = ' ';
            space = 1;
        } else if (c == 0xc3u && (unsigned char)text[1] >= 0x80u && (unsigned char)text[1] <= 0x9eu &&
                   (unsigned char)text[1] != 0x97u) {
            /* UTF-8 U+00C0..U+00DE (Latin-1 capitals such as A-ring, A-umlaut, O-umlaut; not U+00D7 the
             * multiplication sign) fold to their lowercase letter 0x20 code points higher. */
            if (o + 2 >= cap) break;
            out[o++] = (char)c;
            out[o++] = (char)((unsigned char)text[1] + 0x20u);
            text++;
            space = 0;
        } else {
            out[o++] = (char)(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
            space = 0;
        }
    }
    while (o > 0 && out[o - 1] == ' ') o--;
    out[o] = '\0';
}

int sel_composer_canon(const char* name, char* out, size_t cap) {
    char cleaned[SEL_COMPOSER_MAX];
    char folded[SEL_COMPOSER_MAX];

    if (out == NULL || cap == 0) return 0;
    out[0] = '\0';
    if (name == NULL) return 0;
    clean(name, cleaned, sizeof cleaned);
    fold(cleaned, folded, sizeof folded);
    strncpy(out, folded, cap - 1u);
    out[cap - 1u] = '\0';
    /* a cut inside the key may end on the space between two words */
    {
        size_t n = strlen(out);

        while (n > 0 && out[n - 1u] == ' ') out[--n] = '\0';
    }
    return out[0] != '\0';
}

static int word_cmp(const void* a, const void* b) {
    return strcmp(*(const char* const*)a, *(const char* const*)b);
}

int sel_person_key(const char* name, char* out, size_t cap) {
    char canon[SEL_COMPOSER_MAX];
    char* words[64]; /* shortcut: words past 64 are dropped; a name never has that many */
    char* p = canon;
    size_t n = 0, o = 0, i;

    if (out == NULL || cap == 0) return 0;
    out[0] = '\0';
    if (!sel_composer_canon(name, canon, sizeof canon)) return 0;
    while (*p != '\0' && n < sizeof words / sizeof words[0]) { /* canon words are split by single spaces */
        words[n++] = p;
        p = strchr(p, ' ');
        if (p == NULL) break;
        *p++ = '\0';
    }
    qsort(words, n, sizeof words[0], word_cmp);
    for (i = 0; i < n; i++) {
        size_t len = strlen(words[i]);

        if (o + len + (i > 0 ? 1u : 0u) + 1u > cap) break;
        if (i > 0) out[o++] = ' ';
        memcpy(out + o, words[i], len);
        o += len;
    }
    out[o] = '\0';
    return o > 0;
}

int sel_person_credited(const char* credit, const char* key) {
    char part[SEL_COMPOSER_MAX];
    char pk[SEL_COMPOSER_MAX];
    const char* p = credit;

    if (credit == NULL || key == NULL || key[0] == '\0') return 0;
    if (sel_person_key(credit, pk, sizeof pk) && strcmp(pk, key) == 0) return 1;
    p = strchr(credit, ',');
    if (p == NULL) return 0;
    if (p[1] == ' ' && strchr(p + 1, ',') == NULL) return 0; /* one ", ": "Last, First" (clean() swaps it), one person */
    p = credit;
    for (;;) {
        size_t len = strcspn(p, ",");

        if (len >= sizeof part) len = sizeof part - 1u;
        memcpy(part, p, len);
        part[len] = '\0';
        if (sel_person_key(part, pk, sizeof pk) && strcmp(pk, key) == 0) return 1;
        p += strcspn(p, ",");
        if (*p == '\0') return 0;
        p++;
    }
}

int sel_composer_display(const char* name, char* out, size_t cap) {
    char cleaned[SEL_COMPOSER_MAX];
    size_t i, o = 0, start = 0;

    if (out == NULL || cap == 0) return 0;
    out[0] = '\0';
    if (name == NULL) return 0;
    clean(name, cleaned, sizeof cleaned);
    /* words of four or more letters written in capitals: "LILJEDAHL" -> "Liljedahl" */
    for (i = 0;; i++) {
        if (cleaned[i] == ' ' || cleaned[i] == '\0') {
            size_t len = i - start, k;
            int caps = len >= 4u;

            for (k = start; k < i && caps; k++) {
                if (cleaned[k] >= 'a' && cleaned[k] <= 'z') caps = 0;
            }
            for (k = start; k < i && o + 1 < cap; k++) {
                char c = cleaned[k];

                if (caps && k > start && c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
                out[o++] = c;
            }
            if (cleaned[i] == '\0') break;
            if (o + 1 < cap) out[o++] = ' ';
            start = i + 1u;
        }
    }
    out[o] = '\0';
    return o > 0;
}

/* I1443: see composer.h. */
static void credit_copy(char* dst, size_t cap, const char* src) {
    size_t n = strlen(src);

    if (cap == 0) return;
    if (n >= cap) n = cap - 1u;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

int sel_sid_credit(const char* format, const char* author, const char* released, char* artist, size_t acap, char* group, size_t gcap,
                   int32_t* year) {
    char rel[SEL_COMPOSER_MAX];
    char* g = rel;
    size_t n, i;
    int digits = 0;

    if (format == NULL || strncmp(format, "SID", 3) != 0) return 0;
    credit_copy(rel, sizeof rel, released != NULL ? released : "");
    *year = 0;
    /* a leading year token is 4 digits or '?' ("1988", "198?"); only all digits give a year, either way it is not the group */
    for (i = 0; i < 4u && (isdigit((unsigned char)rel[i]) || rel[i] == '?'); i++) {
        digits += rel[i] != '?';
    }
    if (i == 4u && (rel[4] == '\0' || isspace((unsigned char)rel[4]))) {
        if (digits == 4) *year = (rel[0] - '0') * 1000 + (rel[1] - '0') * 100 + (rel[2] - '0') * 10 + (rel[3] - '0');
        g = rel + 4;
    }
    while (isspace((unsigned char)*g)) g++;
    for (n = strlen(g); n > 0 && isspace((unsigned char)g[n - 1u]); n--) g[n - 1u] = '\0';
    credit_copy(group, gcap, g);
    if (author == NULL || author[0] == '\0' || strcmp(author, "<?>") == 0) author = g;
    if (author != artist) credit_copy(artist, acap, author); /* a caller may pass its author buffer as the output */
    return 1;
}

#define TITLE_MAX 512u /* album names run longer than SEL_COMPOSER_MAX */

/* COVER-FUZZY-8C4F: see composer.h. */
static int ci_prefix(const char* s, const char* w) {
    for (; *w != '\0'; s++, w++) {
        char c = *s;

        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (c != *w) return 0;
    }
    return 1;
}

/* 1 when `s` (to `end`) holds a word that names an edition: what a " - " tail must carry before it is dropped. */
static int names_edition(const char* s) {
    static const char* const word[] = {"remaster", "deluxe", "expanded", "anniversary", "bonus", "edition", "reissue", "version"};
    size_t i;

    for (; *s != '\0'; s++) {
        for (i = 0; i < sizeof word / sizeof word[0]; i++) {
            if (ci_prefix(s, word[i])) return 1;
        }
    }
    return 0;
}

int sel_title_clean(const char* name, char* out, size_t cap) {
    static const char* const feat[] = {" feat. ", " feat ", " ft. ", " featuring "};
    char tmp[TITLE_MAX];
    size_t n = 0, i, o = 0, k;
    int depth = 0, space = 1;

    if (out == NULL || cap == 0) return 0;
    out[0] = '\0';
    if (name == NULL) return 0;
    for (i = 0; name[i] != '\0' && n + 1 < sizeof tmp; i++) {
        char c = name[i];

        if (c == '(' || c == '[') depth++;
        else if (c == ')' || c == ']') depth -= depth > 0;
        else if (depth == 0) tmp[n++] = c;
    }
    tmp[n] = '\0';
    for (i = 0; tmp[i] != '\0'; i++) {
        if (tmp[i] == ' ' && tmp[i + 1] == '-' && tmp[i + 2] == ' ' && names_edition(tmp + i + 3)) {
            tmp[i] = '\0';
            break;
        }
        for (k = 0; k < sizeof feat / sizeof feat[0]; k++) {
            if (ci_prefix(tmp + i, feat[k])) tmp[i + 1] = tmp[i] = '\0';
        }
        if (tmp[i] == '\0') break;
    }
    for (i = 0; tmp[i] != '\0' && o + 1 < cap; i++) {
        if (tmp[i] == ' ' || tmp[i] == '\t') {
            if (!space) out[o++] = ' ';
            space = 1;
        } else {
            out[o++] = tmp[i];
            space = 0;
        }
    }
    while (o > 0 && out[o - 1] == ' ') o--;
    out[o] = '\0';
    if (o == 0) { /* "(Untitled)": all groups, keep the name */
        strncpy(out, name, cap - 1u);
        out[cap - 1u] = '\0';
    }
    return out[0] != '\0';
}

int sel_title_canon(const char* name, char* out, size_t cap) {
    /* U+00C0..U+00FF to ASCII; '#' marks a two-letter fold, ' ' the multiplication and division signs.
     * shortcut: Latin-1 only (Latin Extended-A such as o-double-acute or l-stroke stays as bytes); widen when a miss shows one. */
    static const char lat[] = "AAAAAA#CEEEEIIIIDNOOOOO OUUUUY##aaaaaa#ceeeeiiiidnooooo ouuuuy#y";
    char cleaned[TITLE_MAX], ascii[TITLE_MAX];
    size_t i, o = 0;

    if (out == NULL || cap == 0) return 0;
    out[0] = '\0';
    if (!sel_title_clean(name, cleaned, sizeof cleaned)) return 0;
    for (i = 0; cleaned[i] != '\0' && o + 6 < sizeof ascii; i++) {
        unsigned char c = (unsigned char)cleaned[i], d = (unsigned char)cleaned[i + 1];

        if (c == 0xc3u && d >= 0x80u && d <= 0xbfu) {
            char a = lat[d - 0x80u];

            i++;
            if (a != '#') {
                ascii[o++] = a;
            } else if (d == 0x86u || d == 0xa6u) { /* AE ligature */
                ascii[o++] = 'a';
                ascii[o++] = 'e';
            } else if (d == 0x9fu) { /* sharp s */
                ascii[o++] = 's';
                ascii[o++] = 's';
            } else { /* thorn */
                ascii[o++] = 't';
                ascii[o++] = 'h';
            }
        } else if (c == '&') {
            memcpy(ascii + o, " and ", 5);
            o += 5;
        } else if (c == '\'') {
            /* "Guns N' Roses", "Collector's": an apostrophe joins, it does not split a word */
        } else {
            ascii[o++] = (char)c;
        }
    }
    ascii[o] = '\0';
    fold(ascii, out, cap);
    if (strncmp(out, "the ", 4) == 0) memmove(out, out + 4, strlen(out + 4) + 1u);
    return out[0] != '\0';
}

int sel_title_words_in(const char* have, const char* want) {
    size_t n = strlen(want);
    const char* p = have;

    if (n == 0) return 0;
    while ((p = strstr(p, want)) != NULL) {
        if ((p == have || p[-1] == ' ') && (p[n] == '\0' || p[n] == ' ')) return 1;
        p++;
    }
    return 0;
}
