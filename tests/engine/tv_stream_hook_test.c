/* I1390d: the engine side of AirPlay video. An output that lists SEL_OUT_VIDEO_FRAME receives the TV screen frames
 * through sel_engine_tv_frame, and while it takes them the TV frames are not delayed (the stream stamps them at its
 * audio frontier). An output without the hook gets no call and the TV delay stays audio minus video latency.
 * Sentinels: the hook's call count and last frame size; stats tv_delay_blocks before, during and after streaming. */
#include <selecta/engine.h>
#include <selecta/host.h>
#include <selecta/output.h>
#include <selecta/tags.h>
#include <stdio.h>
#include <string.h>

static int g_fail;
#define CHECK(c)                                        \
    do {                                                \
        if (!(c)) {                                     \
            printf("FAIL line %d: %s\n", __LINE__, #c); \
            g_fail++;                                   \
        }                                               \
    } while (0)

static unsigned g_calls, g_w, g_h;
static int g_live = 1;

static int video_frame(const void* bgra, uint32_t w, uint32_t h, uint32_t stride) {
    (void)bgra;
    (void)stride;
    g_calls++;
    g_w = w;
    g_h = h;
    return g_live;
}
static int stream_url(char* out, size_t cap) {
    snprintf(out, cap, "http://192.0.2.1:1/t/live.m3u8");
    return g_live;
}
static uint32_t latency(void* state) {
    (void)state;
    return 1000u; /* 50 blocks of audio latency */
}
static uint32_t reg_count(void) {
    return 0u;
}
static const sel_tag* reg_get(uint32_t i) {
    (void)i;
    return NULL;
}

static uint32_t tv_blocks(sel_engine* e) {
    sel_engine_stats st;
    sel_engine_pump(e, NULL, NULL); /* refresh_snapshot sets the TV delay */
    memset(&st, 0, sizeof st);
    sel_engine_stats_get(e, &st);
    return st.tv_delay_blocks;
}

static sel_engine* make(const sel_tag* hooks) {
    sel_engine_config cfg;
    sel_engine* e;
    int dummy_out = 0;
    memset(&cfg, 0, sizeof cfg);
    cfg.registry_count = reg_count;
    cfg.registry_get = reg_get;
    e = sel_engine_create(sel_host_default(), &cfg);
    CHECK(e != NULL);
    sel_engine_set_output(e, hooks);
    sel_engine_output_opened(e, &dummy_out);
    return e;
}

int main(void) {
    static uint8_t px[4 * 4 * 2];
    static const sel_tag video_hooks[] = {{SEL_OUT_LATENCY_QUERY, (uintptr_t)latency},
                                          {SEL_OUT_VIDEO_FRAME, (uintptr_t)video_frame},
                                          {SEL_OUT_STREAM_URL, (uintptr_t)stream_url},
                                          {SEL_TAG_END, 0}};
    static const sel_tag plain_hooks[] = {{SEL_OUT_LATENCY_QUERY, (uintptr_t)latency}, {SEL_TAG_END, 0}};
    char url[64];
    sel_engine* e = make(video_hooks);
    uint32_t before = tv_blocks(e);
    CHECK(before > 0u); /* sentinel: without streaming the TV picture waits for the sound */
    CHECK(sel_engine_tv_frame(e, px, 4u, 2u, 16u) == 1);
    CHECK(g_calls == 1u && g_w == 4u && g_h == 2u);
    CHECK(tv_blocks(e) == 0u);
    CHECK(sel_engine_tv_stream_url(e, url, sizeof url) == 1 && strstr(url, "live.m3u8") != NULL);
    CHECK(sel_engine_tv_frame(e, NULL, 0u, 0u, 0u) == 0);
    CHECK(g_calls == 1u); /* NULL ends streaming without a call */
    CHECK(tv_blocks(e) == before);
    g_live = 0; /* hook present, no stream live: the delay stays */
    CHECK(sel_engine_tv_frame(e, px, 4u, 2u, 16u) == 0);
    CHECK(tv_blocks(e) == before);
    sel_engine_destroy(e);

    g_calls = 0;
    e = make(plain_hooks);
    CHECK(sel_engine_tv_frame(e, px, 4u, 2u, 16u) == 0);
    CHECK(sel_engine_tv_stream_url(e, url, sizeof url) == 0 && url[0] == '\0');
    CHECK(g_calls == 0u);
    CHECK(tv_blocks(e) == before);
    sel_engine_destroy(e);
    if (g_fail == 0) {
        printf("tv_stream_hook_ok\n");
    }
    return g_fail != 0;
}
