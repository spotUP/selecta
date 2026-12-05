/* I1543b: Synced Jam over loopback (plugins/shared/jam/jam_follow.c, design 2026-12-05-i1543-jam-party.md sections 6, 9).
 * A host thread runs a real sel_remote and the real pusher over a fake player on the real clock; the main thread runs the
 * real follower over a second fake player. Asserts: the follower mirrors the host queue, plays the host key within
 * SEL_JAM_DRIFT_MS of the host position, follows a skip, and corrects a forced drift. Silent: no audio, no engine.
 * Red proof: ctest jam-follow-red runs it with SELECTA_JAM_NO_RESEEK=1 and must fail (the forced drift stays). */
#define _DEFAULT_SOURCE /* usleep under a strict -std on glibc */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "jam/jam_follow.h"
#include "net/net.h"

#define TOKEN "0123456789abcdef0123456789abcdef"
#define KEY_A "modland:pub/modules/Protracker/a b.mod" /* a space in the key on purpose */
#define KEY_B "modland:pub/modules/Protracker/b.mod"

static int g_fail;
#define CHECK(c)                                        \
    do {                                                \
        if (!(c)) {                                     \
            printf("FAIL line %d: %s\n", __LINE__, #c); \
            g_fail++;                                   \
        }                                               \
    } while (0)

/* A fake player: plays `key` from `base` ms at clock `since`. */
typedef struct fake {
    char key[SEL_JAM_KEY_MAX];
    uint32_t sub, base;
    unsigned long since;
    uint32_t mirror_n;
    unsigned opens;
} fake;

static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static fake g_host, g_fol;
static sel_remote g_s;
static volatile int g_run = 1;

static uint32_t fake_pos(const fake* f) {
    return f->base + (uint32_t)(sel_net_now_ms() - f->since);
}

static int op_now(void* ctx, char* key, size_t cap, uint32_t* sub, uint32_t* pos) {
    fake* f = ctx;
    int on;
    pthread_mutex_lock(&g_mu);
    on = f->key[0] != '\0';
    if (on) {
        snprintf(key, cap, "%s", f->key);
        *sub = f->sub;
        *pos = fake_pos(f);
    }
    pthread_mutex_unlock(&g_mu);
    return on;
}

static void play(fake* f, const char* key, uint32_t sub, uint32_t pos) {
    pthread_mutex_lock(&g_mu);
    snprintf(f->key, sizeof f->key, "%s", key);
    f->sub = sub;
    f->base = pos;
    f->since = sel_net_now_ms();
    pthread_mutex_unlock(&g_mu);
}

static int op_open(void* ctx, const char* key, uint32_t sub) {
    if (strncmp(key, "local:", 6) == 0) {
        return -1;
    }
    play(ctx, key, sub, 0u);
    ((fake*)ctx)->opens++;
    return 0;
}

static void op_seek(void* ctx, uint32_t pos) {
    fake* f = ctx;
    play(f, f->key, f->sub, pos);
}

static void op_stop(void* ctx) {
    play(ctx, "", 0u, 0u);
}

static void op_mirror(void* ctx, const char* paths, uint32_t n) {
    (void)paths;
    ((fake*)ctx)->mirror_n = n;
}

static const sel_jam_ops k_ops = {op_now, op_open, op_seek, op_stop, op_mirror};

/* The host's line executor: only what the follower asks for. */
static int exec(void* ctx, const char* line, char* reply, size_t cap, int* rc) {
    unsigned long from = 0;
    (void)ctx;
    *rc = 0;
    if (sscanf(line, "SNAPSHOT_QUEUE %lu", &from) == 1) {
        snprintf(reply, cap, from == 0 ? "version 7\n1 %s\n2 %s" : "version 7", KEY_A, KEY_B);
        return 0;
    }
    snprintf(reply, cap, "unknown_command");
    *rc = 1;
    return 0;
}

static void* host_main(void* arg) {
    sel_jam_pusher p;
    (void)arg;
    memset(&p, 0, sizeof p);
    while (g_run) {
        (void)sel_remote_poll(&g_s, 5u);
        sel_jam_pusher_tick(&p, &g_s, &k_ops, &g_host);
    }
    return NULL;
}

static long drift(void) {
    long d;
    pthread_mutex_lock(&g_mu);
    d = (long)fake_pos(&g_fol) - (long)fake_pos(&g_host);
    pthread_mutex_unlock(&g_mu);
    return d < 0 ? -d : d;
}

static void follow_for(sel_jam_follower* f, unsigned ms) {
    unsigned long until = sel_net_now_ms() + ms;
    while (sel_net_now_ms() < until) {
        CHECK(sel_jam_follow_turn(f) == 0);
        usleep(5000);
    }
}

int main(void) {
    static sel_jam_follower f;
    pthread_t th;
    unsigned port = 0;
    char link[128], ip[64], tok[80];
    unsigned p2;

    CHECK(sel_jam_link_parse("selecta://jam/192.168.0.5:4711/" TOKEN, ip, sizeof ip, &p2, tok, sizeof tok) == 0);
    CHECK(strcmp(ip, "192.168.0.5") == 0 && p2 == 4711u && strcmp(tok, TOKEN) == 0);
    CHECK(sel_jam_link_parse("garbage", ip, sizeof ip, &p2, tok, sizeof tok) != 0);

    if (sel_remote_open(&g_s, &port, TOKEN, exec, NULL) != 0) {
        printf("FAIL: listen\n");
        return 1;
    }
    play(&g_host, KEY_A, 0u, 10000u);
    play(&g_fol, "local:own.mod", 0u, 3000u); /* the follower's own song: must stop at join */
    if (pthread_create(&th, NULL, host_main, NULL) != 0) {
        printf("FAIL: thread\n");
        return 1;
    }
    sprintf(link, "selecta://jam/127.0.0.1:%u/%s", port, TOKEN);
    CHECK(sel_jam_follow_join(&f, link, &k_ops, &g_fol) == 0);
    CHECK(g_fol.mirror_n == 2u);
    CHECK(strcmp(g_fol.key, "local:own.mod") != 0);

    /* 1. join: the host key within 1.5 s of the host position */
    follow_for(&f, 1500u);
    CHECK(strcmp(g_fol.key, KEY_A) == 0);
    CHECK(drift() < (long)SEL_JAM_DRIFT_MS);
    printf("join drift %ld ms\n", drift());

    /* 2. skip on the host: the follower opens the new key */
    play(&g_host, KEY_B, 1u, 0u);
    follow_for(&f, 1000u);
    CHECK(strcmp(g_fol.key, KEY_B) == 0 && g_fol.sub == 1u);
    CHECK(drift() < (long)SEL_JAM_DRIFT_MS);

    /* 3. forced drift: the follower runs 5 s ahead; the drift check re-seeks (SELECTA_JAM_NO_RESEEK=1: it stays) */
    op_seek(&g_fol, fake_pos(&g_fol) + 5000u);
    follow_for(&f, 2500u);
    printf("forced drift %ld ms, reseeks %lu\n", drift(), f.reseeks);
    CHECK(drift() < (long)SEL_JAM_DRIFT_MS);

    /* 4. a key this follower cannot reach: silent, still following */
    play(&g_host, "local:host-only.mod", 0u, 0u);
    follow_for(&f, 1000u);
    CHECK(f.unavailable && g_fol.key[0] == '\0');

    sel_jam_follow_leave(&f);
    g_run = 0;
    pthread_join(th, NULL);
    sel_remote_close(&g_s);
    if (g_fail != 0) {
        printf("jam_follow FAILED %d\n", g_fail);
        return 1;
    }
    printf("jam_follow_ok\n");
    return 0;
}
