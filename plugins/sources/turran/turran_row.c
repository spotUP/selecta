/* Row handling of the `turran` source; see turran_row.h. */
#include "turran_row.h"

#include <selecta/platform.h>

#include <stdio.h>
#include <string.h>

#define KEY_CAP 400
#define DIR_MARK "Collection/"

static int key_ok(const char* key) {
    const char* c;
    const char* name;

    if (strncmp(key, DIR_MARK, 11) != 0 || strstr(key, "..") != NULL) {
        return 0;
    }
    name = strrchr(key, '/') + 1; /* the mark holds a '/' */
    if (name[0] == '\0' || !sel_platform_ext_known(sel_platform_path_ext(name))) {
        return 0;
    }
    for (c = key; *c != '\0'; c++) {
        if ((unsigned char)*c < 32 || *c == '|' || *c == '"' || *c == '\\' || *c == '?' || *c == '#') {
            return 0;
        }
    }
    return 1;
}

int sel_turran_row(void* ctx, const char* dir, const char* file, const char* title, const char* artist, const char* format) {
    const sel_search_sink* out = ctx;
    char key[KEY_CAP], name[KEY_CAP];

    (void)format;
    if ((size_t)snprintf(key, sizeof key, "%s/%s", dir, file) >= sizeof key || !key_ok(key)) {
        return -1;
    }
    if (title == NULL || title[0] == '\0') { /* I1457: the index carries no title; the search row shows the file name without its extension */
        const char* dot = strrchr(file, '.');
        snprintf(name, sizeof name, "%.*s", (int)(dot != NULL && dot != file ? (size_t)(dot - file) : strlen(file)), file);
        title = name;
    }
    return out->row(out->ctx, key, title, artist, sel_platform_path_ext(file));
}

int sel_turran_parse(const char* path, char* scratch, size_t n, sel_tag* out) {
    static const char label[] = "Turran FTP";
    const char* name = path != NULL && key_ok(path) ? strrchr(path, '/') + 1 : NULL;
    size_t nl;

    if (name == NULL) {
        return 0;
    }
    nl = strlen(name) + 1u;
    if (sizeof label + nl > n) {
        return 0;
    }
    memcpy(scratch, label, sizeof label);
    memcpy(scratch + sizeof label, name, nl);
    out[0].tag = SEL_SRC_FORMAT;
    out[0].value = (uintptr_t)scratch;
    out[1].tag = SEL_SRC_NAME;
    out[1].value = (uintptr_t)(scratch + sizeof label);
    out[2].tag = SEL_TAG_END;
    out[2].value = 0;
    return 1;
}

int sel_turran_credit(const char* dir, const char* file, char* artist, size_t an, char* title, size_t tn) {
    const char* dot = strrchr(file, '.');
    size_t stem = dot != NULL && dot != file ? (size_t)(dot - file) : strlen(file);
    const char* sep = strstr(file, "_-_");
    const char* parent = strrchr(dir, '/');
    size_t skip = 3;
    int depth = 0;
    const char* c;
    char* u;

    if (sep == NULL || (size_t)(sep - file) >= stem) {
        sep = strstr(file, " - ");
    }
    if (sep != NULL && sep != file && (size_t)(sep - file) + skip < stem) {
        snprintf(artist, an, "%.*s", (int)(sep - file), file);
        snprintf(title, tn, "%.*s", (int)(stem - (size_t)(sep - file) - skip), sep + skip);
        if (sep[0] == '_') {
            for (u = artist; *u != '\0'; u++) {
                *u = *u == '_' ? ' ' : *u;
            }
            for (u = title; *u != '\0'; u++) {
                *u = *u == '_' ? ' ' : *u;
            }
        }
        return 1;
    }
    for (c = dir; *c != '\0'; c++) {
        depth += *c == '/';
    }
    parent = parent != NULL ? parent + 1 : dir;
    artist[0] = '\0';
    if (depth >= 3 && !(parent[0] >= '0' && parent[0] <= '9') && strstr(parent, "Half Year") == NULL) {
        snprintf(artist, an, "%s", parent);
    }
    title[0] = '\0';
    return 0;
}
