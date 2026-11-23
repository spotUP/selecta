/* Starkos (.sks) importer for the Arkos Tracker 3 song model (row I433d). A C port of AT3
 * source/import/starkos (StarkosImporter, TrackReader, InstrumentReader), MIT, Julien Nevo, commit in VERSION.txt.
 * No JUCE, no float. Reads the SKS image (optionally behind an Amsdos header) and fills the same at3_song as the
 * .aks importer, so the player is shared. Every read is bounds-checked: a damaged file fails, never reads outside. */
#include "at3_song.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define HDR_TAG "STK1.0SONG"
#define OFF_LINKER 58
#define TRACK_MAX 128

typedef struct {
  const uint8_t *d;
  size_t n, o;
  int bad;
} rd;

static unsigned r8(rd *r) {
  if (r->o >= r->n) { r->bad = 1; return 0; }
  return r->d[r->o++];
}
static unsigned r16(rd *r) {
  unsigned lo = r8(r);
  return lo | (r8(r) << 8);
}
static int rs8(rd *r) { return (signed char)r8(r); }
static int rs16(rd *r) { return (int16_t)r16(r); }

static int note_in_octave(int v) { int m = v % 12; return m < 0 ? m + 12 : m; }
static int octave_of(int v) { return v >= 0 ? v / 12 : -((-v - 1) / 12) - 1; }

/* Amsdos header: checksum of bytes 0..66 stored at 67 (le16), size at 24 (le16) non zero. */
static size_t amsdos_skip(const uint8_t *d, size_t n) {
  unsigned sum = 0, i, want;
  int nonzero = 0;
  if (n < 128 || (d[24] | d[25]) == 0) return 0;
  for (i = 0; i < 67; i++) { sum += d[i]; nonzero |= d[i] != 0; }
  want = d[67] | (d[68] << 8);
  return (sum == want && (nonzero || want)) ? 128 : 0;
}

int at3_sks_probe(const void *data, size_t size) {
  const uint8_t *d = (const uint8_t *)data;
  size_t h;
  if (!d || size < OFF_LINKER + 2) return 0;
  h = amsdos_skip(d, size);
  return size - h >= OFF_LINKER + 2 && memcmp(d + h, HDR_TAG, 10) == 0;
}

/* AT3 TrailingEffectContext reduced to what the SKS reader declares: -1 means "not set". */
typedef struct { int vol, up, down; } ctx;

static int ctx_volume(ctx *x, int v) { if (x->vol == v) return 0; x->vol = v; return 1; }
/* Returns 1 when the pitch must be written. The opposite direction is cancelled. */
static int ctx_pitch(ctx *x, int up, int v) {
  int *cur = up ? &x->up : &x->down;
  *(up ? &x->down : &x->up) = -1;
  if (*cur == v) return 0;
  *cur = v;
  return 1;
}
/* A line without pitch: returns 1 (up) or 2 (down) when a running pitch must be stopped, else 0. */
static int ctx_stop(ctx *x) {
  if (x->up >= 0) { x->up = -1; return 1; }
  if (x->down >= 0) { x->down = -1; return 2; }
  return 0;
}

static void add_effect(at3_cell *ce, const char *name, int value) {
  at3_effect *e = (at3_effect *)realloc(ce->effects, (ce->n_effects + 1) * sizeof *e);
  if (!e) return;
  ce->effects = e;
  e += ce->n_effects++;
  memset(e, 0, sizeof *e);
  strncpy(e->name, name, sizeof e->name - 1);
  e->index = (int)ce->n_effects - 1;
  e->value = value;
}

/* Appends an empty cell to a track, returns it or NULL. Cells arrive in row order. */
static at3_cell *new_cell(at3_track *t, int row) {
  at3_cell *c = (at3_cell *)realloc(t->cells, (t->n_cells + 1) * sizeof *c);
  if (!c) return NULL;
  t->cells = c;
  c += t->n_cells++;
  memset(c, 0, sizeof *c);
  c->index = row;
  c->note = -1;
  c->instrument = -1;
  return c;
}

static int read_instruments(rd *r, at3_song *s) {
  size_t cap = 0;
  unsigned idx = r16(r);
  while (idx < 0xffff && !r->bad) {
    at3_instrument *in;
    int end, k;
    if (idx >= 256) return -1;
    if (idx >= cap) {
      at3_instrument *p = (at3_instrument *)realloc(s->instruments, (idx + 1) * sizeof *p);
      if (!p) return -1;
      memset(p + cap, 0, (idx + 1 - cap) * sizeof *p);
      s->instruments = p;
      cap = s->n_instruments = idx + 1;
    }
    in = &s->instruments[idx];
    free(in->cells);
    memset(in, 0, sizeof *in);
    in->type = AT3_INSTRUMENT_PSG;
    r->o += 4; /* size and loop address */
    in->speed = (int)r8(r);
    in->retrig = r8(r) != 0;
    end = (int)r8(r);
    in->end = end;
    in->loop_start = (int)r8(r);
    in->looping = r8(r) != 0;
    if (r->o + 8 > r->n) return -1;
    memcpy(in->name, r->d + r->o, 8);
    r->o += 8; /* AT3 sizeInstrumentName */
    in->n_cells = (size_t)end + 1;
    in->cells = (at3_psg_cell *)calloc(in->n_cells, sizeof *in->cells);
    if (!in->cells) return -1;
    for (k = 0; k <= end && !r->bad; k++) {
      at3_psg_cell *c = &in->cells[k];
      unsigned b1 = r8(r), b2;
      c->ratio = 4;
      c->hardware_envelope = 8;
      if (!(b1 & 0x80)) { /* software */
        int manual = 0, sound = 1;
        if (!(b1 & 0x10)) {
          if (!(b1 & 0xf)) c->link = AT3_LINK_NONE;
          else { c->link = AT3_LINK_SOFTWARE_ONLY; c->volume = (int)(b1 & 0xf); }
        } else {
          unsigned noise;
          b2 = r8(r);
          noise = b2 & 0x1f;
          if (noise) c->noise = (int)noise;
          sound = (b2 & 0x20) != 0;
          c->volume = (sound || noise) ? (int)(b1 & 0xf) : 0;
          manual = (b2 & 0x40) != 0;
        }
        if (manual) c->primary_period = (int)r16(r);
        else {
          if (b1 & 0x20) { int a = rs8(r); c->primary_arp_note = note_in_octave(a); c->primary_arp_octave = octave_of(a); }
          if (b1 & 0x40) c->primary_pitch = -rs16(r);
        }
        c->link = sound ? AT3_LINK_SOFTWARE_ONLY : AT3_LINK_NONE;
      } else { /* hardware */
        unsigned b2v = r8(r);
        int sw_manual = (b1 & 0x10) != 0, hw_manual = (b1 & 0x20) != 0, sound = (b1 & 1) == 0, sw_arp = 0, ratio = 0;
        at3_link link = AT3_LINK_SOFTWARE_TO_HARDWARE;
        c->retrig = (b1 & 0x40) != 0;
        if (b1 & 8) c->noise = (int)r8(r);
        c->hardware_envelope = (int)((b2v & 3) * 2 + 8);
        if (!sw_manual) {
          if (b1 & 2) { sw_arp = rs8(r); c->primary_arp_note = note_in_octave(sw_arp); c->primary_arp_octave = octave_of(sw_arp); }
          if (b1 & 4) c->primary_pitch = -rs16(r);
        } else c->primary_period = (int)r16(r);
        if (!hw_manual) { ratio = 7 - (int)((b2v >> 2) & 7); c->ratio = ratio; }
        else { link = AT3_LINK_SOFTWARE_AND_HARDWARE; c->secondary_period = (int)r16(r); }
        if (sound && !hw_manual && (b2v & 0x80)) {
          int a = ratio * 12 + sw_arp;
          link = AT3_LINK_HARDWARE_TO_SOFTWARE;
          c->primary_arp_note = note_in_octave(a);
          c->primary_arp_octave = octave_of(a);
          c->secondary_arp_note = c->secondary_arp_octave = 0;
        }
        if (!sound) link = AT3_LINK_HARDWARE_ONLY;
        if (b2v & 0x40) {
          int fine = rs8(r);
          if (link == AT3_LINK_SOFTWARE_TO_HARDWARE) c->primary_pitch = fine;
          else if (link == AT3_LINK_HARDWARE_TO_SOFTWARE) c->secondary_pitch = fine;
        }
        c->link = link;
      }
    }
    idx = r16(r);
  }
  return r->bad ? -1 : 0;
}

static int read_tracks(rd *r, at3_subsong *ss) {
  unsigned ti = r16(r);
  while (ti < 0xffff && !r->bad) {
    at3_track *tr = (at3_track *)realloc(ss->tracks, (ss->n_tracks + 1) * sizeof *tr);
    int row = 0, over = 0, instr = 0;
    ctx x;
    if (!tr) return -1;
    ss->tracks = tr;
    tr += ss->n_tracks++;
    memset(tr, 0, sizeof *tr);
    tr->index = (int)ti;
    x.vol = x.up = x.down = -1;
    r->o += 2; /* size */
    while (!over && row < TRACK_MAX && !r->bad) {
      unsigned b = r8(r);
      if (b == 0xff) over = 1;
      else if (b & 0x80) {
        int st = ctx_stop(&x);
        if (st) {
          at3_cell *ce = new_cell(tr, row);
          if (!ce) return -1;
          add_effect(ce, st == 1 ? "fastPitchUp" : "fastPitchDown", 0);
        }
        row += (int)(b & 0x7f) + 1;
      } else {
        int note = 0, vol = 0, pitch = 0, flg = 1, st;
        unsigned flags = 0;
        at3_cell *ce = new_cell(tr, row);
        if (!ce) return -1;
        switch (b) {
          case 99: ce->note = 48; ce->instrument = 0; flg = 0; break; /* RST */
          case 100: r->o++; flg = 0; break; /* digidrum, ignored */
          case 96: vol = 1; break;
          case 97: pitch = 1; flg = 0; break;
          case 98: vol = pitch = 1; break;
          default: note = 1; break;
        }
        if (note || pitch || vol) {
          if (note) { x.up = x.down = -1; ce->note = (int)b; }
          if (flg) {
            flags = r8(r);
            vol |= (flags & 0x40) == 0;
            pitch |= (flags & 0x10) != 0;
          }
          if (vol && ctx_volume(&x, 15 - (int)(flags & 0xf))) add_effect(ce, "volume", 15 - (int)(flags & 0xf));
          if (note) {
            if (!(flags & 0x20)) instr = (int)r8(r);
            ce->instrument = instr;
          }
          if (pitch) {
            int p = rs8(r) * 8, up = p < 0;
            if (up) p = -p;
            if (ctx_pitch(&x, up, p & 0xfff)) add_effect(ce, up ? "fastPitchUp" : "fastPitchDown", p & 0xfff);
          } else if (!note && (st = ctx_stop(&x)) != 0) {
            add_effect(ce, st == 1 ? "fastPitchUp" : "fastPitchDown", 0);
          }
        }
        row++;
      }
    }
    ti = r16(r);
  }
  return r->bad ? -1 : 0;
}

static int read_special(rd *r, at3_subsong *ss) {
  unsigned ti = r16(r);
  while (ti < 0xffff && !r->bad) {
    at3_special_track *sp = (at3_special_track *)realloc(ss->speed_tracks, (ss->n_speed_tracks + 1) * sizeof *sp);
    at3_special_track *ev;
    int line = 0, over = 0;
    if (!sp) return -1;
    ss->speed_tracks = sp;
    sp += ss->n_speed_tracks++;
    memset(sp, 0, sizeof *sp);
    sp->index = (int)ti;
    ev = (at3_special_track *)realloc(ss->event_tracks, (ss->n_event_tracks + 1) * sizeof *ev);
    if (!ev) return -1;
    ss->event_tracks = ev;
    ev += ss->n_event_tracks++;
    memset(ev, 0, sizeof *ev);
    ev->index = (int)ti;
    r->o++; /* size */
    while (!over && line < TRACK_MAX && !r->bad) {
      unsigned b = r8(r);
      if (b == 0xff) over = 1;
      else if (b & 0x80) line += (int)(b & 0x7f) + 1;
      else {
        at3_special_track *t = (b & 0x40) ? ev : sp;
        at3_special_cell *c = (at3_special_cell *)realloc(t->cells, (t->n_cells + 1) * sizeof *c);
        if (!c) return -1;
        t->cells = c;
        c += t->n_cells++;
        c->index = line;
        c->row = line;
        c->value = (int)(b & 0x1f);
        line++;
      }
    }
    ti = r16(r);
  }
  return r->bad ? -1 : 0;
}

static void fail(char *err, size_t n, const char *msg) {
  if (err && n) { strncpy(err, msg, n - 1); err[n - 1] = 0; }
}

int at3_sks_load(const void *data, size_t size, at3_song **out, char *err, size_t err_size) {
  static const int hz_milli[6] = {12500, 25000, 50000, 100000, 150000, 300000};
  const uint8_t *d = (const uint8_t *)data;
  size_t h = d ? amsdos_skip(d, size) : 0, i;
  at3_song *s = NULL;
  at3_subsong *ss;
  rd r;
  unsigned last, freq;

  *out = NULL;
  if (!at3_sks_probe(data, size)) { fail(err, err_size, "not a Starkos song"); return -1; }
  r.d = d + h; r.n = size - h; r.o = 42; r.bad = 0;
  s = (at3_song *)calloc(1, sizeof *s);
  if (!s) goto oom;
  s->title = strdup("Untitled");
  s->author = (char *)calloc(11, 1);
  s->composer = strdup("");
  s->comment = strdup("Converted with Arkos Tracker.");
  if (!s->title || !s->author || !s->composer || !s->comment) goto oom;
  memcpy(s->author, r.d + 10, 10);
  for (i = 10; i > 0 && s->author[i - 1] == ' '; i--) s->author[i - 1] = 0;
  s->n_subsongs = 1;
  ss = s->subsongs = (at3_subsong *)calloc(1, sizeof *ss);
  if (!ss) goto oom;
  strcpy(ss->title, "Main");
  ss->digi_channel = (int)r8(&r) - 1;
  ss->end_position = (int)r8(&r);
  ss->loop_start_position = (int)r8(&r);
  r.o++; /* transposition ignored */
  ss->initial_speed = (int)r8(&r);
  freq = r8(&r);
  ss->replay_milli_hz = hz_milli[freq > 5 ? 2 : freq];
  ss->n_psgs = 1;
  ss->psgs = (at3_psg *)calloc(1, sizeof *ss->psgs);
  if (!ss->psgs) goto oom;
  ss->psgs[0].frequency_hz = 1000000;
  ss->psgs[0].reference_milli_hz = 440000;
  ss->psgs[0].sample_player_hz = 11025;
  strcpy(ss->psgs[0].mixing, "ABC");
  r.o = OFF_LINKER;
  last = r8(&r);
  r.o++;
  ss->positions = (at3_position *)calloc(last + 1, sizeof *ss->positions);
  ss->patterns = (at3_pattern *)calloc(last + 1, sizeof *ss->patterns);
  if (!ss->positions || !ss->patterns) goto oom;
  ss->n_positions = ss->n_patterns = last + 1;
  for (i = 0; i <= last && !r.bad; i++) {
    at3_pattern *pt = &ss->patterns[i];
    at3_position *ps = &ss->positions[i];
    int ch, height, special;
    pt->track_index = (int *)calloc(3, sizeof(int));
    ps->transpositions = (int *)calloc(6, sizeof(int));
    if (!pt->track_index || !ps->transpositions) goto oom;
    pt->n_channels = 3;
    ps->n_transpositions = 3;
    for (ch = 0; ch < 3; ch++) {
      unsigned b1 = r8(&r), b2 = r8(&r);
      pt->track_index[ch] = (int)(b1 | ((b2 & 1) << 8));
      ps->transpositions[ch * 2] = ch;
      ps->transpositions[ch * 2 + 1] = (int)(signed char)b2 >> 1;
    }
    height = (int)r8(&r);
    special = (int)r8(&r);
    if (height > 127) { fail(err, err_size, "invalid pattern height"); goto bad; }
    pt->speed_track_index = pt->event_track_index = special;
    ps->pattern_index = (int)i;
    ps->height = height + 1;
  }
  if (r.bad || read_instruments(&r, s) || read_special(&r, ss) || read_tracks(&r, ss)) {
    fail(err, err_size, r.bad ? "truncated Starkos song" : "damaged Starkos song");
    goto bad;
  }
  *out = s;
  return 0;
oom:
  fail(err, err_size, "out of memory");
bad:
  at3_song_free(s);
  return -1;
}
