/* BoingCast client: portable reply parsing and wrappers, see boingcast.h. The ARexx send is in boingcast_amiga.c. */
#include "boingcast.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

int bc_parse_list(const char* reply, bc_receivers* out) {
    const char* p = reply;
    out->n = 0;
    while (p != NULL && *p != '\0') {
        size_t len = strcspn(p, "\r\n");
        size_t a = 0, b = len;
        while (a < b && isspace((unsigned char)p[a])) a++;
        while (b > a && isspace((unsigned char)p[b - 1])) b--;
        if (b > a && out->n < BC_MAX_RECEIVERS) {
            size_t n = b - a < BC_NAME_MAX - 1u ? b - a : BC_NAME_MAX - 1u;
            memcpy(out->name[out->n], p + a, n);
            out->name[out->n][n] = '\0';
            out->n++;
        }
        p += len;
        while (*p == '\r' || *p == '\n') p++;
    }
    return out->n > 0;
}

static const struct {
    const char* word;
    bc_state state;
} k_states[] = {{"idle", BC_IDLE}, {"connecting", BC_CONNECTING}, {"streaming", BC_STREAMING}, {"error", BC_ERROR}};

const char* bc_state_name(bc_state s) {
    unsigned i;
    for (i = 0; i < 4; i++) {
        if (k_states[i].state == s) return k_states[i].word;
    }
    return "unknown";
}

int bc_parse_status(const char* reply, bc_status* out) {
    unsigned i;
    size_t w, n;
    out->state = BC_UNKNOWN;
    out->receiver[0] = '\0';
    if (reply == NULL) return 0;
    while (isspace((unsigned char)*reply)) reply++;
    for (w = 0; isalpha((unsigned char)reply[w]); w++) {
    }
    for (i = 0; i < 4; i++) {
        if (strlen(k_states[i].word) == w && strncasecmp(reply, k_states[i].word, w) == 0) {
            out->state = k_states[i].state;
        }
    }
    if (out->state == BC_UNKNOWN) return 0;
    reply += w;
    while (*reply != '\0' && (isspace((unsigned char)*reply) || strchr(":,-=\"'", *reply) != NULL)) reply++;
    n = strcspn(reply, "\r\n");
    while (n > 0 && (isspace((unsigned char)reply[n - 1]) || reply[n - 1] == '"' || reply[n - 1] == '\'')) n--;
    if (n >= BC_NAME_MAX) n = BC_NAME_MAX - 1u;
    memcpy(out->receiver, reply, n);
    out->receiver[n] = '\0';
    return 1;
}

int bc_output_ok(const char* output_id) {
    return output_id != NULL && strcmp(output_id, "ahi") == 0;
}

int bc_list(bc_receivers* out) {
    char buf[BC_MAX_RECEIVERS * BC_NAME_MAX * 2];
    out->n = 0;
    return bc_cmd("LIST", buf, sizeof buf) == 0 && bc_parse_list(buf, out);
}

int bc_connect(const char* name) {
    char line[BC_NAME_MAX + 16];
    if (name == NULL || strchr(name, '"') != NULL) return 0;
    snprintf(line, sizeof line, "CONNECT \"%s\"", name);
    return bc_cmd(line, NULL, 0) == 0;
}

int bc_stop(void) {
    return bc_cmd("STOP", NULL, 0) == 0;
}

int bc_get_status(bc_status* out) {
    char buf[BC_NAME_MAX + 32];
    out->state = BC_UNKNOWN;
    out->receiver[0] = '\0';
    return bc_cmd("STATUS", buf, sizeof buf) == 0 && bc_parse_status(buf, out);
}

int bc_title(const char* text) {
    char line[200];
    char clean[160];
    size_t i, n = 0;
    for (i = 0; text[i] != '\0' && n < sizeof clean - 1u; i++) {
        clean[n++] = text[i] == '"' ? '\'' : text[i];
    }
    clean[n] = '\0';
    snprintf(line, sizeof line, "TITLE \"%s\"", clean);
    return bc_cmd(line, NULL, 0) == 0;
}

int bc_title_follow(bc_follow* f, int streaming, const char* artist, const char* title) {
    char text[160];
    if (!streaming) {
        f->last[0] = '\0'; /* the next connection resends the current song */
        return 0;
    }
    if (title == NULL || title[0] == '\0') return 0;
    if (artist != NULL && artist[0] != '\0') {
        snprintf(text, sizeof text, "%s - %s", artist, title);
    } else {
        snprintf(text, sizeof text, "%s", title);
    }
    if (strcmp(text, f->last) == 0) return 0;
    snprintf(f->last, sizeof f->last, "%s", text);
    return bc_title(text);
}

#ifndef __amigaos__
int bc_present(void) {
    return 0;
}
int bc_cmd(const char* line, char* out, size_t cap) {
    (void)line;
    if (out != NULL && cap > 0) out[0] = '\0';
    return -1;
}
#endif
