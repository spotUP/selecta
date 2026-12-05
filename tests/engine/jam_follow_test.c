/* I1543b: Synced Jam over loopback (plugins/shared/jam/jam_follow.c, design 2026-12-05-i1543-jam-party.md sections 6, 9).
 * A host thread runs a real sel_remote and the real pusher over a fake player on the real clock; the main thread runs the
 * real follower over a second fake player. Asserts: the follower mirrors the host queue, plays the host key within
 * SEL_JAM_DRIFT_MS of the host position, follows a skip, and corrects a forced drift. I1543c: a join to a closed port or
 * to a host that never answers costs the calling (engine) thread under 100 ms in all and fails; a paused host pauses the
 * follower with zero seeks over 3 s. Silent: no audio, no engine.
 * Red proof: ctest jam-follow-red runs it with SELECTA_JAM_NO_RESEEK=1 and must fail (the forced drift stays). */
#define _DEFAULT_SOURCE /* usleep under a strict -std on glibc */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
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
    unsigned opens, seeks;
    int paused;
} fake;

static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static fake g_host, g_fol;
static sel_remote g_s;
static volatile int g_run = 1;

static uint32_t fake_pos(const fake* f) {
    return f->paused ? f->base : f->base + (uint32_t)(sel_net_now_ms() - f->since);
}

static int op_now(void* ctx, char* key, size_t cap, uint32_t* sub, uint32_t* pos) {
    fake* f = ctx;
    int on;
    pthread_mutex_lock(&g_mu);
    on = f->key[0] == '\0' ? 0 : f->paused ? 2 : 1;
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
    ((fake*)ctx)->paused = 0;
    play(ctx, key, sub, 0u);
    ((fake*)ctx)->opens++;
    return 0;
}

static void op_seek(void* ctx, uint32_t pos) {
    fake* f = ctx;
    play(f, f->key, f->sub, pos);
    f->seeks++;
}

static void op_pause(void* ctx, int on) {
    fake* f = ctx;
    pthread_mutex_lock(&g_mu);
    if (on && !f->paused) {
        f->base = fake_pos(f);
        f->paused = 1;
    } else if (!on && f->paused) {
        f->since = sel_net_now_ms();
        f->paused = 0;
    }
    pthread_mutex_unlock(&g_mu);
}

static void op_stop(void* ctx) {
    play(ctx, "", 0u, 0u);
}

static void op_mirror(void* ctx, const char* paths, uint32_t n) {
    (void)paths;
    ((fake*)ctx)->mirror_n = n;
}

static const sel_jam_ops k_ops = {op_now, op_open, op_seek, op_stop, op_mirror, op_pause};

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

/* Engine-thread CPU time in microseconds. */
static unsigned long cpu_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return (unsigned long)ts.tv_sec * 1000000ul + (unsigned long)(ts.tv_nsec / 1000);
}

/* Joins `link` and turns until the follower fails or `wait_ms` passes. Returns the turn result. The engine-thread cost
 * is split in two, because a wall-clock sum over ~600 turns also counts every time the scheduler preempts this thread
 * (207 ms under ctest -j2, while every follower net call uses a 0 ms timeout): *work_ms is the CPU time spent in join and turn, *stall_ms
 * the longest single call in wall time (a network wait shows there, preemption only as a few ms). */
static int join_dead(const char* link, unsigned wait_ms, unsigned long* work_ms, unsigned long* stall_ms) {
    static sel_jam_follower d;
    unsigned long until = sel_net_now_ms() + wait_ms, t0, c0, work = 0;
    int r;

    c0 = cpu_us();
    t0 = sel_net_now_ms();
    r = sel_jam_follow_join(&d, link, &k_ops, &g_fol);
    *stall_ms = sel_net_now_ms() - t0;
    work += cpu_us() - c0;
    while (r == 0 && sel_net_now_ms() < until) {
        c0 = cpu_us();
        t0 = sel_net_now_ms();
        r = sel_jam_follow_turn(&d);
        t0 = sel_net_now_ms() - t0;
        work += cpu_us() - c0;
        if (t0 > *stall_ms) {
            *stall_ms = t0;
        }
        usleep(5000);
    }
    sel_jam_follow_leave(&d);
    *work_ms = work / 1000u;
    return r;
}

int main(void) {
    static sel_jam_follower f;
    pthread_t th;
    unsigned port = 0;
    char link[128], ip[64], tok[80];
    unsigned p2, dead_port = 0;
    unsigned long spent, stall, t_dead, seeks, reseeks;
    int lh;

    CHECK(sel_jam_link_parse("selecta://jam/192.168.0.5:4711/" TOKEN, ip, sizeof ip, &p2, tok, sizeof tok) == 0);
    CHECK(strcmp(ip, "192.168.0.5") == 0 && p2 == 4711u && strcmp(tok, TOKEN) == 0);
    CHECK(sel_jam_link_parse("garbage", ip, sizeof ip, &p2, tok, sizeof tok) != 0);

    /* 0a. closed loopback port: fails at once, no engine-thread wait */
    lh = sel_net_listen(&dead_port);
    CHECK(lh >= 0);
    sel_net_close(lh);
    sprintf(link, "selecta://jam/127.0.0.1:%u/%s", dead_port, TOKEN);
    CHECK(join_dead(link, 4000u, &spent, &stall) != 0);
    printf("closed port: engine work %lu ms, longest call %lu ms\n", spent, stall);
    CHECK(spent < 100u && stall < 100u);

    /* 0b. a host that takes the connect (listen backlog) but never answers: fails at the step timeout, no wait. The
     * elapsed check keeps the case honest: before 646d1f2bd the AUTH send failed at once and this passed without ever
     * turning against a silent host. */
    lh = sel_net_listen(&dead_port);
    CHECK(lh >= 0);
    sprintf(link, "selecta://jam/127.0.0.1:%u/%s", dead_port, TOKEN);
    t_dead = sel_net_now_ms();
    CHECK(join_dead(link, 5000u, &spent, &stall) != 0);
    t_dead = sel_net_now_ms() - t_dead;
    printf("silent host: engine work %lu ms, longest call %lu ms, failed after %lu ms\n", spent, stall, t_dead);
    CHECK(spent < 100u && stall < 100u);
    CHECK(t_dead >= 2500u);
    sel_net_close(lh);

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
    {
        unsigned long until = sel_net_now_ms() + 1500u;
        while (f.step != SEL_JAM_STEP_FOLLOW && sel_net_now_ms() < until) {
            CHECK(sel_jam_follow_turn(&f) == 0);
            usleep(5000);
        }
    }
    CHECK(f.step == SEL_JAM_STEP_FOLLOW);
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

    /* 3b. the host pauses: the follower pauses, no seek and no re-seek for 3 s; resume plays on */
    op_pause(&g_host, 1);
    seeks = g_fol.seeks;
    reseeks = f.reseeks;
    follow_for(&f, 3000u);
    printf("paused: seeks %lu, reseeks %lu, follower paused %d\n", (unsigned long)(g_fol.seeks - seeks),
           f.reseeks - reseeks, g_fol.paused);
    CHECK(g_fol.seeks == seeks && f.reseeks == reseeks);
    CHECK(g_fol.paused);
    CHECK(drift() < (long)SEL_JAM_DRIFT_MS);
    op_pause(&g_host, 0);
    follow_for(&f, 1000u);
    CHECK(!g_fol.paused);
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
