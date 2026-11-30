/* T48 (phase-tap) and the viz unit checks of T40: phase ring and correlation,
 * VU ballistics, spectrum bands. Modes on the command line: phase vu spectrum.
 * Host test: it may use float to build its input, the code under test may not. */
#include <selecta/viz.h>
#include "viz/surface.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(cond, ...) \
    do { \
        if (!(cond)) { \
            printf("FAIL %s:%d ", __FILE__, __LINE__); \
            printf(__VA_ARGS__); \
            printf("\n"); \
            failures++; \
        } \
    } while (0)

static uint32_t lcg_state = 12345u;
static int16_t noise(void) {
    lcg_state = lcg_state * 1664525u + 1013904223u;
    return (int16_t)((int32_t)(lcg_state >> 16) - 32768) / 2;
}

/* Pushes `frames` stereo frames, closes the block, publishes, acquires and analyses. */
static const sel_viz_frame* run_block(sel_viz_tap* t, const int16_t* stereo, uint32_t frames, uint32_t rate) {
    uint32_t left = sel_viz_block_left(t, rate);
    int done = 0;
    uint32_t off = 0;
    while (off < frames) {
        uint32_t n = frames - off < left ? frames - off : left;
        done = sel_viz_pcm_push(t, stereo + (size_t)off * 2u, n);
        off += n;
        if (done) {
            sel_viz_begin(t, rate);
            sel_viz_publish(t);
            left = sel_viz_block_left(t, rate);
        } else {
            left -= n;
        }
    }
    sel_viz_acquire(t);
    sel_viz_analyse(t, 1);
    return sel_viz_current(t);
}

static void test_phase(void) {
    static sel_viz_tap tap;
    static int16_t buf[SEL_VIZ_PCM_FRAMES * 2u];
    const sel_viz_frame* f;
    uint32_t i;
    int diag = 1, anti = 1;
    /* mono: points on the diagonal */
    sel_viz_tap_init(&tap);
    for (i = 0; i < SEL_VIZ_PCM_FRAMES; i++) buf[i * 2] = buf[i * 2 + 1] = noise();
    f = run_block(&tap, buf, SEL_VIZ_PCM_FRAMES, 51200);
    CHECK(f->seq >= 1, "no frame published (seq %u)", (unsigned)f->seq);
    for (i = 0; i < SEL_VIZ_PCM_FRAMES; i++) diag &= f->pcm[i * 2] == f->pcm[i * 2 + 1] && f->pcm[i * 2] == buf[i * 2];
    CHECK(diag, "mono ring is not the diagonal L=R of the input");
    CHECK(f->correlation == 32767, "mono correlation %d, want 32767", f->correlation);
    /* inverted right channel: anti-diagonal */
    sel_viz_tap_init(&tap);
    for (i = 0; i < SEL_VIZ_PCM_FRAMES; i++) {
        buf[i * 2] = noise();
        buf[i * 2 + 1] = (int16_t)-buf[i * 2];
    }
    f = run_block(&tap, buf, SEL_VIZ_PCM_FRAMES, 51200);
    for (i = 0; i < SEL_VIZ_PCM_FRAMES; i++) anti &= f->pcm[i * 2 + 1] == -f->pcm[i * 2] && f->pcm[i * 2] == buf[i * 2];
    CHECK(anti, "inverted ring is not the anti-diagonal L=-R");
    CHECK(f->correlation == -32767, "inverted correlation %d, want -32767", f->correlation);
    /* uncorrelated noise */
    sel_viz_tap_init(&tap);
    for (i = 0; i < SEL_VIZ_PCM_FRAMES * 2u; i++) buf[i] = noise();
    f = run_block(&tap, buf, SEL_VIZ_PCM_FRAMES, 51200);
    CHECK(abs(f->correlation) < 2000, "uncorrelated correlation %d, want |c| < 2000", f->correlation);
    /* silence */
    memset(buf, 0, sizeof buf);
    sel_viz_tap_init(&tap);
    f = run_block(&tap, buf, SEL_VIZ_PCM_FRAMES, 51200);
    CHECK(f->correlation == 0, "silence correlation %d, want 0", f->correlation);
    CHECK(sel_viz_correlation(buf, SEL_VIZ_PCM_FRAMES) == 0, "pure function: silence");
}

/* 8c4f: Levels and Spectrum bars span the whole surface (Johan 2026-11-30: "not fullwidth in the component"): bar 0 at
 * x 0, the last ends at the right edge, gaps even, bars cover >= 90% of the width, with and without the host pen. */
static void check_bar_span(uint32_t w, uint32_t n, int pen) {
    sel_surface s;
    sel_viz_pen p;
    int32_t gap, x, bw, prev_end = 0, covered = 0;
    uint32_t i;
    memset(&s, 0, sizeof s);
    s.w = w;
    s.h = 64u;
    s.pen = pen ? &p : NULL;
    gap = vs_bar_gap(&s, n);
    for (i = 0; i < n; i++) {
        vs_bar_span(&s, n, gap, i, &x, &bw);
        CHECK(i == 0u ? x == 0 : x - prev_end == gap, "w %u n %u pen %d: bar %u at %d, gap %d want %d", (unsigned)w, (unsigned)n,
              pen, (unsigned)i, (int)x, (int)(x - prev_end), (int)gap);
        prev_end = x + bw;
        covered += bw;
    }
    CHECK(prev_end == (int32_t)w, "w %u n %u pen %d: last bar ends at %d", (unsigned)w, (unsigned)n, pen, (int)prev_end);
    CHECK(covered == (int32_t)w - (int32_t)(n - 1u) * gap, "w %u n %u pen %d: bars cover %d", (unsigned)w, (unsigned)n, pen, (int)covered);
    CHECK(!pen || covered * 10 >= (int32_t)w * 9, "w %u n %u pen: bars cover %d, under 90%%", (unsigned)w, (unsigned)n, (int)covered);
}

static void test_vu(void) {
    int16_t level = 0;
    uint32_t n = 0;
    level = sel_viz_vu_step(level, 20000);
    CHECK(level == 20000, "attack is instant: %d", level);
    level = sel_viz_vu_step(level, 0);
    CHECK(level == 20000 - 20000 / 8, "release is level - level/8: %d", level);
    level = sel_viz_vu_step(level, 30000);
    CHECK(level == 30000, "attack over a falling level: %d", level);
    CHECK(sel_viz_vu_step(8, 0) == 7, "8 falls by 1");
    CHECK(sel_viz_vu_step(1, 0) == 0, "1 falls to 0");
    CHECK(sel_viz_vu_step(0, 0) == 0, "0 holds 0");
    while (level > 0 && n < 1000) {
        level = sel_viz_vu_step(level, 0);
        n++;
    }
    CHECK(level == 0 && n < 120, "decays to 0 in %u blocks", (unsigned)n);
    check_bar_span(1064u, 2u, 1); /* render replayer: two stereo bars, TV strip width */
    check_bar_span(361u, 4u, 1);  /* four voices, Now Playing strip */
    check_bar_span(300u, 32u, 0); /* MUI / tests, no pen */
}

/* I434j: afterglow of the SID register scope: on = 0, on-to-off = 4, then counts down to 0. */
static void test_sid_glow(void) {
    sel_viz_sid_chip a, b, c;
    int i;
    memset(&a, 0, sizeof a);
    a.reg[4] = 0x01; /* voice 1 Gate */
    a.reg[0x17] = 0x02; /* voice 2 routed to the filter */
    a.reg[0x18] = 0x10; /* low pass */
    sel_viz_sid_glow(&a, NULL, NULL);
    CHECK(a.glow[0][0] == 0 && a.glow[1][8] == 0 && a.mode_glow[0] == 0, "on flags sit at 0");
    memset(&b, 0, sizeof b);
    sel_viz_sid_glow(&b, a.reg, &a);
    CHECK(b.glow[0][0] == 4 && b.glow[1][8] == 4 && b.mode_glow[0] == 4, "on to off sets 4");
    CHECK(b.glow[0][1] == 0 && b.mode_glow[1] == 0, "never-on flags stay 0");
    for (i = 3; i >= 0; i--) {
        memset(&c, 0, sizeof c);
        sel_viz_sid_glow(&c, b.reg, &b);
        CHECK(c.glow[0][0] == (uint8_t)i, "counts down: %d", (int)c.glow[0][0]);
        b = c;
    }
    memset(&c, 0, sizeof c);
    c.reg[4 + 14] = 0x80; /* voice 3 Noise */
    sel_viz_sid_glow(&c, b.reg, &b);
    CHECK(c.glow[2][7] == 0 && c.glow[0][0] == 0, "other flags independent");
}

static int argmax(const int16_t* b) {
    int i, best = 0;
    for (i = 1; i < (int)SEL_VIZ_BANDS; i++) {
        if (b[i] > b[best]) best = i;
    }
    return best;
}

static void test_spectrum(void) {
    static int16_t buf[SEL_VIZ_PCM_FRAMES * 2u];
    int16_t band[SEL_VIZ_BANDS];
    static const struct {
        double hz;
        int want;
    } cases[] = {{1000.0, 8}, {4000.0, 12}};
    uint32_t c, i;
    for (c = 0; c < 2; c++) {
        for (i = 0; i < SEL_VIZ_PCM_FRAMES; i++) {
            buf[i * 2] = buf[i * 2 + 1] = (int16_t)lrint(30000.0 * sin(2.0 * 3.14159265358979 * cases[c].hz * i / 44100.0));
        }
        sel_viz_spectrum(buf, SEL_VIZ_PCM_FRAMES, 44100, band);
        CHECK(argmax(band) == cases[c].want, "%.0f Hz peaks in band %d, want %d", cases[c].hz, argmax(band), cases[c].want);
        CHECK(band[cases[c].want] > 16000, "%.0f Hz band level %d too low", cases[c].hz, band[cases[c].want]);
        CHECK(band[(cases[c].want + 8) % 16] < band[cases[c].want] / 8, "far band not quiet");
    }
    memset(buf, 0, sizeof buf);
    sel_viz_spectrum(buf, SEL_VIZ_PCM_FRAMES, 44100, band);
    for (i = 0; i < SEL_VIZ_BANDS; i++) CHECK(band[i] == 0, "silence band %u = %d", (unsigned)i, band[i]);
    check_bar_span(1920u, SEL_VIZ_BANDS, 1);
    check_bar_span(361u, SEL_VIZ_BANDS, 1);
    check_bar_span(200u, SEL_VIZ_BANDS, 0);
}

/* I1042: with a visual delay of 2 blocks the shown frame is 2 blocks old AND carries its analysis (spectrum, correlation);
 * the analysis once went to the newest frame while the UI drew the held-back copy, so the spectrum stayed blank. */
static void test_delay(void) {
    static sel_viz_tap t;
    static int16_t buf[882u * 2u];
    uint32_t i, b;
    const sel_viz_frame* f = NULL;
    sel_viz_tap_init(&t);
    CHECK(sel_viz_set_delay(&t, 2u) == 2u, "delay not set");
    for (i = 0; i < 882u; i++) {
        buf[i * 2] = buf[i * 2 + 1] = (int16_t)lrint(30000.0 * sin(2.0 * 3.14159265358979 * 1000.0 * i / 44100.0));
    }
    for (b = 0; b < 6u; b++) f = run_block(&t, buf, 882u, 44100u);
    CHECK(f->seq != 0 && f->seq + 2u == t.frames[t.read_idx].seq, "shown seq %u, newest %u: want 2 blocks behind",
          (unsigned)f->seq, (unsigned)t.frames[t.read_idx].seq);
    CHECK(f->spectrum_valid == 1, "shown frame has no spectrum");
    CHECK(argmax(f->band) == 8, "shown 1000 Hz frame peaks in band %d, want 8", argmax(f->band));
    CHECK(f->correlation > 30000, "shown frame correlation %d, want mono (about 32767)", f->correlation);
    sel_viz_tap_free(&t);
}

/* I1246b: the delay is in audio blocks, not UI frames. A UI at 25 fps acquires every second block; with a delay of 5
 * blocks the shown frame must be 5 (at most 6, the frame granularity) blocks behind the newest, never 10. */
static void test_delay_slow_ui(void) {
    static sel_viz_tap t;
    static int16_t buf[882u * 2u];
    uint32_t b, lag = 0;
    sel_viz_tap_init(&t);
    CHECK(sel_viz_set_delay(&t, 5u) == 5u, "delay not set");
    for (b = 0; b < 40u; b++) {
        (void)sel_viz_block_left(&t, 44100u);
        if (sel_viz_pcm_push(&t, buf, 882u)) {
            sel_viz_begin(&t, 44100u);
            sel_viz_publish(&t);
        }
        if ((b & 1u) && sel_viz_acquire(&t)) sel_viz_analyse(&t, 0);
    }
    lag = t.frames[t.read_idx].seq - sel_viz_current(&t)->seq;
    CHECK(sel_viz_current(&t)->seq != 0u && lag >= 5u && lag <= 6u, "slow UI: shown %u blocks behind, want 5..6",
          (unsigned)lag);
    sel_viz_tap_free(&t);
}

/* I1390b2: the TV reader reads the same queue at a shorter delay. With main delay 5 and TV delay 2 the TV frame is 2
 * blocks behind the newest, carries its own analysis, and keeps the pattern position written when its block closed.
 * TV delay 0 reads the newest frame; a TV delay at or above the main delay shares the main frame. */
static void tv_blocks(sel_viz_tap* t, const int16_t* buf, uint32_t n) {
    uint32_t b;
    for (b = 0; b < n; b++) {
        (void)sel_viz_block_left(t, 44100u);
        if (sel_viz_pcm_push(t, buf, 882u)) {
            sel_viz_frame* f = sel_viz_begin(t, 44100u);
            f->pos_valid = 1u;
            f->pos_row = f->seq * 4u;
            sel_viz_publish(t);
        }
        if (sel_viz_acquire(t)) sel_viz_analyse(t, 1);
        sel_viz_analyse_tv(t, 1);
    }
}

static void test_tv(void) {
    static sel_viz_tap t;
    static int16_t buf[882u * 2u];
    const sel_viz_frame* tv;
    uint32_t i, newest;
    for (i = 0; i < 882u; i++) {
        buf[i * 2] = buf[i * 2 + 1] = (int16_t)lrint(30000.0 * sin(2.0 * 3.14159265358979 * 1000.0 * i / 44100.0));
    }
    sel_viz_tap_init(&t);
    CHECK(sel_viz_set_delay(&t, 5u) == 5u, "delay not set");
    CHECK(sel_viz_set_tv_delay(&t, 2u) == 2u, "tv delay not set");
    tv_blocks(&t, buf, 12u);
    newest = t.frames[t.read_idx].seq;
    tv = sel_viz_tv_current(&t);
    CHECK(sel_viz_current(&t)->seq + 5u == newest, "main seq %u, newest %u: want 5 behind",
          (unsigned)sel_viz_current(&t)->seq, (unsigned)newest);
    CHECK(tv != sel_viz_current(&t) && tv->seq + 2u == newest, "tv seq %u, newest %u: want 2 behind", (unsigned)tv->seq,
          (unsigned)newest);
    CHECK(tv->pos_valid == 1u && tv->pos_row == tv->seq * 4u, "tv row %u for seq %u: want the row of its own block",
          (unsigned)tv->pos_row, (unsigned)tv->seq);
    CHECK(sel_viz_current(&t)->pos_row == sel_viz_current(&t)->seq * 4u, "main frame lost its row");
    CHECK(tv->spectrum_valid == 1 && argmax(tv->band) == 8, "tv frame not analysed (valid %d, peak band %d)",
          tv->spectrum_valid, argmax(tv->band));

    CHECK(sel_viz_set_tv_delay(&t, 0u) == 0u, "tv delay 0 not set");
    tv_blocks(&t, buf, 2u);
    newest = t.frames[t.read_idx].seq;
    CHECK(sel_viz_tv_current(&t)->seq == newest, "tv delay 0: seq %u, want newest %u",
          (unsigned)sel_viz_tv_current(&t)->seq, (unsigned)newest);

    CHECK(sel_viz_set_tv_delay(&t, 9u) == 5u, "tv delay above main not capped to it");
    tv_blocks(&t, buf, 2u);
    CHECK(sel_viz_tv_current(&t) == sel_viz_current(&t), "tv delay >= main: tv frame not shared with main");
    sel_viz_tap_free(&t);
}

/* 8c4f: sel_viz_offered, the one rule every picker uses: SID Registers only while a SID tune feeds registers. */
static void test_offered(void) {
    CHECK(sel_viz_offered("viz_sidregs", 1u), "sidregs not offered with a SID feed");
    CHECK(!sel_viz_offered("viz_sidregs", 0u), "sidregs offered without a SID feed");
    CHECK(sel_viz_offered("viz_scope", 0u) && sel_viz_offered("viz_levels", 0u) && sel_viz_offered("viz_spectrum", 0u),
          "plain plugins not offered without a SID feed");
    CHECK(sel_viz_offered("viz_sidregs2", 0u) && sel_viz_offered("viz_sid", 0u) && sel_viz_offered("", 0u),
          "prefix or longer id treated as viz_sidregs");
    CHECK(sel_viz_offered(NULL, 0u), "NULL id refused");
}

int main(int argc, char** argv) {
    int i;
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "phase") == 0) test_phase();
        else if (strcmp(argv[i], "vu") == 0) test_vu();
        else if (strcmp(argv[i], "sidglow") == 0) test_sid_glow();
        else if (strcmp(argv[i], "spectrum") == 0) test_spectrum();
        else if (strcmp(argv[i], "tv") == 0) test_tv();
        else if (strcmp(argv[i], "offered") == 0) test_offered();
        else if (strcmp(argv[i], "delay") == 0) {
            test_delay();
            test_delay_slow_ui();
        }
        else {
            printf("unknown mode %s\n", argv[i]);
            return 2;
        }
    }
    if (failures) return 1;
    printf("ok\n");
    return 0;
}
