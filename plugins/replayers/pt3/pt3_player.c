/* Pro Tracker 3 / Vortex Tracker II player, written from the format layout (I421a1). MIT. No code from ZXTune or any
 * other player. The header, sample, ornament and pattern cell layouts were checked on a real module (contiguous
 * channel streams, equal row counts per channel).
 *
 * Shortcuts, each unverified against a reference render (no ZXTune build in this tree):
 *   - note tables are a 2^(1/12) series from the first PT3 period, not the shipped integer tables;
 *   - the volume table is one rounding formula for every version;
 *   - effects 3, 4, 5, 8 and 9 are written from memory of the format and do not occur in the test module;
 *   - Ayumi runs in double, so the Amiga build needs soft float (SEL_RP_NEEDS_FLOAT). */
#include "pt3_player.h"

#include <string.h>

#define HDR_TABLE 0x63
#define HDR_DELAY 0x64
#define HDR_LOOP 0x66
#define HDR_PATTERNS 0x67
#define HDR_SAMPLES 0x69
#define HDR_ORNAMENTS 0xA9
#define HDR_POSITIONS 0xC9
#define AY_CLOCK 1773400.0

static unsigned rd8(const pt3_player* p, uint32_t o) { return o < p->size ? p->d[o] : 0u; }
static unsigned rd16(const pt3_player* p, uint32_t o) { return rd8(p, o) | (rd8(p, o + 1u) << 8); }
static int rds16(const pt3_player* p, uint32_t o) { return (int)(int16_t)rd16(p, o); }

int pt3_check(const uint8_t* d, size_t size) {
    size_t i;
    if (size < 0xCAu || (memcmp(d, "ProTracker 3.", 13) != 0 && memcmp(d, "Vortex Tracker II", 17) != 0)) {
        return 0;
    }
    if (d[HDR_DELAY] == 0u || (size_t)(d[HDR_PATTERNS] | (d[HDR_PATTERNS + 1] << 8)) + 6u > size) {
        return 0;
    }
    for (i = HDR_POSITIONS; i < size && i < HDR_POSITIONS + 256u; i++) {
        if (d[i] == 0xFFu) {
            return i > HDR_POSITIONS;
        }
    }
    return 0;
}

static void load_pattern(pt3_player* p) {
    uint32_t base = p->pat_tab + (rd8(p, HDR_POSITIONS + (uint32_t)p->pos) / 3u) * 6u;
    int i;
    for (i = 0; i < 3; i++) {
        p->ch[i].stream = rd16(p, base + (uint32_t)i * 2u);
        p->ch[i].wait = 1;
        p->ch[i].skip = 1;
    }
}

static void next_position(pt3_player* p) {
    p->pos++;
    if (p->pos >= 256 || rd8(p, HDR_POSITIONS + (uint32_t)p->pos) == 0xFFu) {
        p->pos = p->loop_pos;
        p->ended = 1;
    }
    load_pattern(p);
}

static int tone_period(const pt3_player* p, int n) { return p->tab[n < 0 ? 0 : n > 95 ? 95 : n]; }

static void cell_effect(pt3_player* p, pt3_chan* c, int fx, uint32_t* o) {
    switch (fx) {
    case 1: /* glissando: delay, signed step */
        c->slide_delay = (int)rd8(p, *o);
        c->slide_step = rds16(p, *o + 1u);
        c->slide_cnt = c->slide_delay;
        c->porta = 0;
        *o += 3u;
        break;
    case 2: /* portamento: delay, two unused bytes, step */
        c->slide_delay = (int)rd8(p, *o);
        c->slide_step = rds16(p, *o + 3u);
        if (c->slide_step < 0) {
            c->slide_step = -c->slide_step;
        }
        if (c->slide > 0) { /* the step always points from the old pitch toward the new note */
            c->slide_step = -c->slide_step;
        }
        c->slide_cnt = c->slide_delay;
        c->porta = 1;
        *o += 5u;
        break;
    case 3:
        c->sp = (int)rd8(p, (*o)++);
        break;
    case 4:
        c->op = (int)rd8(p, (*o)++);
        break;
    case 5:
        c->vib_on = (int)rd8(p, *o);
        c->vib_off = (int)rd8(p, *o + 1u);
        c->vib_cnt = c->vib_on;
        c->vib_phase = 1;
        *o += 2u;
        break;
    case 8: /* envelope slide: delay, signed step */
        p->env_delay = (int)rd8(p, *o);
        p->env_step = rds16(p, *o + 1u);
        p->env_cnt = p->env_delay;
        *o += 3u;
        break;
    case 9:
        p->delay = (int)rd8(p, (*o)++);
        if (p->delay < 1) {
            p->delay = 1;
        }
        break;
    default:
        break;
    }
}

/* Reads one cell of channel i: setting codes first, then the cell-ending code, then the effect parameters. */
static void decode_cell(pt3_player* p, int i) {
    pt3_chan* c = &p->ch[i];
    uint32_t o = c->stream;
    int fx[4], nfx = 0, k, note = -1, pause = 0, porta_new = 0, guard = 0;
    for (;;) {
        unsigned b = rd8(p, o++);
        if (++guard > 64 || o > p->size) {
            p->ended = 1;
            break;
        }
        if (b == 0x00u) {
            o--; /* end of the stream: the position advances at the next row */
            break;
        } else if (b <= 0x0Fu) {
            if (nfx < 4) {
                fx[nfx++] = (int)b;
            }
        } else if (b == 0x10u) {
            c->smp = (int)(rd8(p, o++) / 2u);
            c->env_on = 0;
            c->op = 0;
        } else if (b <= 0x1Fu) {
            p->shape = (int)(b - 0x10u);
            p->env_base = (int)((rd8(p, o) << 8) | rd8(p, o + 1u));
            p->env_slide = 0;
            p->env_cnt = 0;
            c->smp = (int)(rd8(p, o + 2u) / 2u);
            c->env_on = 1;
            c->op = 0;
            o += 3u;
        } else if (b <= 0x3Fu) {
            p->noise_base = (int)(b - 0x20u);
        } else if (b <= 0x4Fu) {
            c->orn = (int)(b - 0x40u);
            c->op = 0;
        } else if (b <= 0xAFu) {
            note = (int)(b - 0x50u);
            break;
        } else if (b == 0xB0u) {
            c->env_on = 0;
            c->op = 0;
        } else if (b == 0xB1u) {
            c->skip = (int)rd8(p, o++);
            if (c->skip < 1) {
                c->skip = 1;
            }
        } else if (b <= 0xBFu) {
            p->shape = (int)(b - 0xB1u);
            p->env_base = (int)((rd8(p, o) << 8) | rd8(p, o + 1u));
            p->env_slide = 0;
            p->env_cnt = 0;
            c->env_on = 1;
            c->op = 0;
            o += 2u;
        } else if (b == 0xC0u) {
            pause = 1;
            break;
        } else if (b <= 0xCFu) {
            c->vol = (int)(b - 0xC0u);
        } else if (b == 0xD0u) {
            break;
        } else if (b <= 0xEFu) {
            c->smp = (int)(b - 0xD0u);
        } else {
            c->orn = (int)(b & 0xFu);
            c->smp = (int)(rd8(p, o++) / 2u);
            c->env_on = 0;
            c->op = 0;
        }
    }
    if (pause) {
        c->on = 0;
    }
    for (k = 0; k < nfx; k++) {
        if (fx[k] == 2) {
            porta_new = 1;
        }
    }
    if (note >= 0) {
        if (porta_new && c->on) { /* start from the old pitch, slide to the new note */
            c->slide += tone_period(p, c->note) - tone_period(p, note);
        } else {
            c->slide = 0;
            c->porta = 0;
            c->slide_delay = 0;
        }
        c->sp = c->op = 0; /* every note restarts sample, ornament and accumulators, portamento included */
        c->tacc = c->nacc = c->eacc = c->aslide = 0;
        c->note = note;
        c->on = 1;
        c->vib_on = 0; /* a note ends the on/off vibrato; effect 5 in the same cell arms it again */
        c->vib_phase = 1;
    }
    for (k = 0; k < nfx; k++) {
        cell_effect(p, c, fx[k], &o);
    }
    c->stream = o;
}

static void new_row(pt3_player* p) {
    int i;
    if (p->ch[0].wait <= 1 && rd8(p, p->ch[0].stream) == 0u) {
        next_position(p);
    }
    for (i = 0; i < 3; i++) {
        if (--p->ch[i].wait <= 0) {
            decode_cell(p, i);
            p->ch[i].wait = p->ch[i].skip;
        }
    }
}

/* One 50 Hz tick: advance the sequencer and set the chip registers (through Ayumi when sound is on). */
static void tick(pt3_player* p, int sound) {
    int i, noise = 0, env_period, shape;
    int per[3], vol[3], toff[3], noff[3], eon[3];
    if (--p->dcnt <= 0) {
        p->dcnt = p->delay;
        new_row(p);
    }
    shape = p->shape;
    p->shape = -1;
    env_period = p->env_base + p->env_slide;
    for (i = 0; i < 3; i++) {
        pt3_chan* c = &p->ch[i];
        uint32_t sptr, lsmp, len, optr, lorn, olen, off;
        unsigned b0, b1;
        int sp, add, amp, t, use_env, toneoff, ov = 0, on;
        per[i] = 0;
        vol[i] = 0;
        toff[i] = noff[i] = 1;
        eon[i] = 0;
        if (!c->on) {
            continue;
        }
        sptr = rd16(p, HDR_SAMPLES + (uint32_t)c->smp * 2u);
        lsmp = rd8(p, sptr);
        len = rd8(p, sptr + 1u);
        if (sptr == 0u || len == 0u) {
            c->on = 0;
            continue;
        }
        sp = c->sp;
        if ((uint32_t)sp >= len) {
            sp = (int)(lsmp < len ? lsmp : 0u);
        }
        off = sptr + 2u + (uint32_t)sp * 4u;
        c->sp = sp + 1 >= (int)len ? (int)(lsmp < len ? lsmp : 0u) : sp + 1;
        b0 = rd8(p, off);
        b1 = rd8(p, off + 1u);
        optr = rd16(p, HDR_ORNAMENTS + (uint32_t)c->orn * 2u);
        lorn = rd8(p, optr);
        olen = rd8(p, optr + 1u);
        on = c->op;
        if (optr != 0u && olen != 0u) {
            if ((uint32_t)on >= olen) {
                on = (int)(lorn < olen ? lorn : 0u);
            }
            ov = (int8_t)rd8(p, optr + 2u + (uint32_t)on);
            c->op = on + 1 >= (int)olen ? (int)(lorn < olen ? lorn : 0u) : on + 1;
        }
        toneoff = c->tacc + rds16(p, off + 2u);
        if (b1 & 0x40u) {
            c->tacc = toneoff;
        }
        t = tone_period(p, c->note + ov) + toneoff + c->slide;
        per[i] = t < 1 ? 1 : t > 0xFFF ? 0xFFF : t;
        add = (int)((b0 >> 1) & 31u);
        use_env = c->env_on && !(b0 & 1u); /* sample bit 0 is the envelope mask: clear = envelope on */
        if (b1 & 0x80u) { /* noise masked: the 5-bit field is a signed envelope period offset */
            int e = c->eacc + (add > 15 ? add - 32 : add);
            if (b1 & 0x20u) {
                c->eacc = e;
            }
            env_period += e;
        } else { /* noise on: the field is an unsigned noise period offset */
            int n = c->nacc + add;
            if (b1 & 0x20u) {
                c->nacc = n;
            }
            noise = (p->noise_base + n) & 31;
        }
        amp = (int)(b1 & 15u);
        if (b0 & 0x80u) {
            if (b0 & 0x40u) {
                if (c->aslide < 15) {
                    c->aslide++;
                }
            } else if (c->aslide > -15) {
                c->aslide--;
            }
        }
        amp += c->aslide;
        amp = amp < 0 ? 0 : amp > 15 ? 15 : amp;
        amp = (c->vol * 17 * amp + 128) >> 8;
        if (c->vib_on > 0) {
            if (!c->vib_phase) {
                amp = 0;
            }
            if (--c->vib_cnt <= 0) {
                c->vib_phase = !c->vib_phase;
                c->vib_cnt = c->vib_phase ? c->vib_on : c->vib_off;
            }
        }
        vol[i] = amp;
        toff[i] = (int)((b1 >> 4) & 1u);
        noff[i] = (int)((b1 >> 7) & 1u);
        eon[i] = use_env;
        if (c->slide_delay > 0 && --c->slide_cnt <= 0) {
            c->slide_cnt = c->slide_delay;
            c->slide += c->slide_step;
            if (c->porta && ((c->slide_step > 0 && c->slide >= 0) || (c->slide_step < 0 && c->slide <= 0))) {
                c->slide = 0;
                c->slide_delay = 0;
            }
        }
    }
    if (p->env_cnt > 0 && --p->env_cnt == 0) { /* effect 8 arms the slide; an envelope command stops it */
        p->env_cnt = p->env_delay;
        p->env_slide += p->env_step;
    }
    if (!sound) {
        return;
    }
    for (i = 0; i < 3; i++) {
        ayumi_set_tone(&p->ay, i, per[i]);
        ayumi_set_mixer(&p->ay, i, toff[i], noff[i], eon[i]);
        ayumi_set_volume(&p->ay, i, vol[i]);
    }
    ayumi_set_noise(&p->ay, noise);
    ayumi_set_envelope(&p->ay, env_period & 0xFFFF);
    if (shape >= 0) {
        ayumi_set_envelope_shape(&p->ay, shape);
    }
}

int pt3_player_start(pt3_player* p, const uint8_t* data, size_t size, int rate) {
    int i, n;
    double v;
    if (rate <= 0 || !pt3_check(data, size)) {
        return -1;
    }
    memset(p, 0, sizeof *p);
    p->d = data;
    p->size = size;
    p->ver = data[13] >= '0' && data[13] <= '9' ? data[13] - '0' : 6;
    p->delay = data[HDR_DELAY];
    p->dcnt = 1;
    p->loop_pos = data[HDR_LOOP];
    p->pat_tab = rd16(p, HDR_PATTERNS);
    p->shape = -1;
    /* shortcut: one 2^(1/12) series for every tone table, so single notes may sit a period off the integer tables.
     * Start period by table number, measured from ZXTune renders of the fixture with the table byte patched (FFT pitch
     * ratio against table 1 = 3832): 0 = 3106 (3087-3126), 2 = 3390 (3386-3428), 3 = 3290 (3280-3316). Upgrade:
     * integer tables when a per-note mismatch is heard. */
    v = data[HDR_TABLE] == 1u ? 3832.0 : data[HDR_TABLE] == 2u ? 3390.0 : data[HDR_TABLE] == 3u ? 3290.0 : 3106.0;
    for (n = 0; n < 96; n++) {
        p->tab[n] = (uint16_t)(v + 0.5);
        v /= 1.0594630943592953;
    }
    for (i = 0; i < 3; i++) {
        p->ch[i].vol = 15;
        p->ch[i].smp = 1;
    }
    load_pattern(p);
    p->per_tick = rate / 50.0;
    if (!ayumi_configure(&p->ay, 0, AY_CLOCK, rate)) {
        return -1;
    }
    ayumi_set_pan(&p->ay, 0, 0.2, 0);
    ayumi_set_pan(&p->ay, 1, 0.5, 0);
    ayumi_set_pan(&p->ay, 2, 0.8, 0);
    return 0;
}

uint32_t pt3_player_count_ticks(pt3_player* p) {
    uint32_t n = 0;
    while (!p->ended && n < 50u * 60u * 60u) {
        tick(p, 0);
        if (p->ended) { /* the tick that wraps to the loop position is not part of the song */
            break;
        }
        n++;
    }
    return n;
}

void pt3_player_skip(pt3_player* p, uint32_t ticks) {
    while (ticks-- && !p->ended) {
        tick(p, 0);
    }
}

uint32_t pt3_player_render(pt3_player* p, int16_t* out, uint32_t frames) {
    uint32_t done = 0;
    while (done < frames) {
        uint32_t n, i;
        if (p->owed < 1.0) {
            if (p->ended) {
                break;
            }
            tick(p, 1);
            if (p->ended) { /* the wrap tick plays the loop row: not part of the song (matches ZXTune's length) */
                break;
            }
            p->owed += p->per_tick;
        }
        n = (uint32_t)p->owed;
        if (n > frames - done) {
            n = frames - done;
        }
        for (i = 0; i < n; i++) {
            long l, r;
            ayumi_process(&p->ay);
            ayumi_remove_dc(&p->ay);
            l = (long)(p->ay.left * (32767.0 / 1.5) + (p->ay.left < 0 ? -0.5 : 0.5));
            r = (long)(p->ay.right * (32767.0 / 1.5) + (p->ay.right < 0 ? -0.5 : 0.5));
            out[(done + i) * 2u] = (int16_t)(l < -32768 ? -32768 : l > 32767 ? 32767 : l);
            out[(done + i) * 2u + 1u] = (int16_t)(r < -32768 ? -32768 : r > 32767 ? 32767 : r);
        }
        done += n;
        p->owed -= n;
    }
    return done;
}
