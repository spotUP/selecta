/* The `sdl` backend of the desktop UI (DUI-P2-7); see backend_sdl.h. */
#include "backend_sdl.h"
#include "tv_layout.h"

#include <selecta/uimodel/keys.h>

#include <SDL3/SDL.h>
#ifdef __EMSCRIPTEN__
#include <emscripten/html5.h>
#endif
#ifdef __APPLE__
#include "macos/route_picker.h"
#endif
#include "video_av.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DESK_SDL_QUEUE 64u

enum { DESK_SDL_LAT_MAX = 512 };

struct desk_sdl {
    SDL_Window* window;
    SDL_Renderer* renderer;
    SDL_Texture* texture;
    int32_t w, h;
    int32_t scale; /* the scale the canvas was last sized for */
    int headless;
    uint64_t present_hash;    /* hash of the frame read back after present number hash_presents */
    uint32_t hash_presents;
    uint32_t raises;          /* SDL_RaiseWindow calls at open (I501) */
    uint32_t readbacks;       /* GPU readbacks: report time only, never per frame (I401) */
    uint32_t upload_pixels;
    uint32_t presents;
    sel_gui_input_map_state map; /* press state of the pointer buttons */
    void* video;                 /* I285g-3: the song video decoder (video_av.h), made on first open */
    void* route_picker;          /* I1039: the AVRoutePickerView host, made on first use (macOS, live window only) */
    void* video_picker;          /* I1390d: the second picker, bound to the AirPlay video stream's AVPlayer */
    sel_gui_input queue[DESK_SDL_QUEUE];
    uint32_t q_head, q_count;
    uint32_t drop_n;          /* files of the drop in progress so far (SDL_EVENT_DROP_BEGIN resets it) */
    char drop_hold[SEL_GUI_INPUT_PATH]; /* the newest file of the drop, sent at the next file or at DROP_COMPLETE */
    int drop_held;
    int ctrl_click; /* the left button went down with Control held on macOS and is reported as the right button until it is released (I632c) */
    char dlg_path[SEL_GUI_INPUT_PATH]; /* the folder the open dialog answered; read on the main thread in desk_sdl_poll */
    SDL_AtomicInt dlg_ready;
    uint64_t pending_ns;                    /* SDL timestamp of the first click, key or wheel event of this turn, until a present shows it (I291) */
    uint32_t lat_us[DESK_SDL_LAT_MAX];      /* event-to-present latencies, microseconds */
    uint32_t lat_n;
    uint32_t cost_us[DESK_SDL_LAT_MAX];     /* wheel notch cost (route, draw and present), microseconds */
    uint32_t cost_n;
    desk_sdl* tv;              /* I1390b3: the TV screen window, a second desk_sdl with its own renderer; NULL when closed */
    uint32_t tv_events;        /* DESK_SDL_TV_* seen by desk_sdl_poll since desk_sdl_tv_events last read them */
    uint32_t tv_key;           /* I1522 T20: the last key pressed on the TV window, 0 once read */
    desk_sdl_redraw_fn redraw; /* RESIZE-STRETCH-8C4F: lays out and presents at a new size from inside a live resize */
    void* redraw_ud;
    int in_redraw;
    int live_resize;           /* a live-resize expose arrived since the last desk_sdl_poll: the OS resize loop holds the main thread */
    int trace;                 /* SELECTA_RESIZE_TRACE: one stderr line per expose and pixel size event of the main window */
};

static int make_texture(desk_sdl* b, int32_t w, int32_t h) {
    SDL_Texture* t = SDL_CreateTexture(b->renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
    if (t == NULL) {
        fprintf(stderr, "selecta: SDL texture %dx%d failed: %s\n", (int)w, (int)h, SDL_GetError());
        return 0;
    }
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_NONE);
    SDL_SetTextureScaleMode(t, SDL_SCALEMODE_NEAREST);
    if (b->texture != NULL) {
        SDL_DestroyTexture(b->texture);
    }
    b->texture = t;
    b->w = w;
    b->h = h;
    SDL_SetRenderLogicalPresentation(b->renderer, w, h, SDL_LOGICAL_PRESENTATION_LETTERBOX); /* COVER-SQUISH-D4F7: a frame whose size lags the window keeps its aspect */
    return 1;
}

/* Test hook: SELECTA_SDL_TEST_EVENTS is a space separated list of events pushed on the SDL queue at open, so a test can
 * drive the real desk_sdl_poll. `k<keycode hex>/<keymod hex>` is a KEY_DOWN, `t<text>` a TEXT_INPUT. */
static void push_test_events(const char* list) {
    char* buf; /* I533: a copy sized from the input, so a long list never loses its tail */
    char* save = NULL;
    char* tok;
    if (list == NULL) {
        return;
    }
    buf = SDL_strdup(list);
    if (buf == NULL) {
        return;
    }
    for (tok = strtok_r(buf, " ", &save); tok != NULL; tok = strtok_r(NULL, " ", &save)) {
        SDL_Event ev;
        memset(&ev, 0, sizeof ev);
        if (tok[0] == 'k') {
            unsigned long key = 0ul, mod = 0ul;
            if (sscanf(tok + 1, "%lx/%lx", &key, &mod) < 1) {
                continue;
            }
            ev.type = SDL_EVENT_KEY_DOWN;
            ev.key.down = true;
            ev.key.key = (SDL_Keycode)key;
            ev.key.mod = (SDL_Keymod)mod;
        } else if (tok[0] == 't') {
            ev.type = SDL_EVENT_TEXT_INPUT;
            ev.text.text = SDL_strdup(tok + 1); /* the test hook never frees: it runs once per process */
        } else {
            continue;
        }
        SDL_PushEvent(&ev);
    }
    SDL_free(buf);
}

/* Test hook: SELECTA_SDL_TEST_TIMED is a space separated list of events pushed from an SDL timer thread while the live
 * loop waits in poll: `m<x>,<y>@<ms>` a mouse motion, `d<btn>,<x>,<y>@<ms>` a mouse button down, `u<btn>,<x>,<y>@<ms>` a button up (1 left, 3 right; a C or G after d/u, `dC1,..`, holds Control or Command;
 * D and U are the same with clicks=2, the second press of a double click: `d1,.. u1,.. D1,.. U1,..`),
 * `w<dx>,<dy>@<ms>` a wheel notch, `k<keycode hex>@<ms>` a key down, `t<text>@<ms>` typed text (`_` types a space), `q@<ms>` a quit, <ms> after open. SELECTA_SDL_TEST_LIVE=1 makes the
 * dummy driver count as a live display, so a test runs the real live loop (I341). */
typedef struct {
    SDL_Event ev; /* first: the timer parameter is the event */
    SDL_Keymod mod; /* the modifier state the event is pushed under (a button token may carry C for Control or G for Command) */
} timed_ev;

static Uint32 SDLCALL timed_event(void* param, SDL_TimerID id, Uint32 interval) {
    timed_ev* te = (timed_ev*)param;
    (void)id;
    (void)interval;
    SDL_SetModState(te->mod);
    SDL_PushEvent(&te->ev);
    return 0u;
}

static void push_timed_events(const char* list) {
    char* buf; /* sized from the input: a cut list silently loses its trailing quit and hangs the run (I527, I533) */
    char* save = NULL;
    char* tok;
    if (list == NULL) {
        return;
    }
    buf = SDL_strdup(list);
    if (buf == NULL) {
        return;
    }
    for (tok = strtok_r(buf, " ", &save); tok != NULL; tok = strtok_r(NULL, " ", &save)) {
        timed_ev* te = (timed_ev*)SDL_calloc(1, sizeof *te); /* the test hook never frees: it runs once per process */
        SDL_Event* ev;
        const char* body = tok + 1;
        float x = 0.0f, y = 0.0f;
        unsigned ms = 0u, btn = 0u;
        const int is_btn = tok[0] == 'd' || tok[0] == 'u' || tok[0] == 'D' || tok[0] == 'U'; /* D/U: clicks=2 (I1540-HANG) */
        if (te == NULL) {
            break;
        }
        ev = &te->ev;
        if (is_btn && (body[0] == 'C' || body[0] == 'G')) { /* d1,.. -> dC1,.. : button held with Control / Command */
            te->mod = body[0] == 'C' ? SDL_KMOD_CTRL : SDL_KMOD_GUI;
            body++;
        }
        if (tok[0] == 'm' && sscanf(tok + 1, "%f,%f@%u", &x, &y, &ms) == 3) {
            ev->type = SDL_EVENT_MOUSE_MOTION;
            ev->motion.x = x;
            ev->motion.y = y;
        } else if (is_btn && sscanf(body, "%u,%f,%f@%u", &btn, &x, &y, &ms) == 4) {
            ev->type = tok[0] == 'd' || tok[0] == 'D' ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
            ev->button.button = (Uint8)btn;
            ev->button.down = tok[0] == 'd' || tok[0] == 'D';
            ev->button.clicks = tok[0] == 'D' || tok[0] == 'U' ? 2 : 1;
            ev->button.x = x;
            ev->button.y = y;
        } else if (tok[0] == 'w' && sscanf(tok + 1, "%f,%f@%u", &x, &y, &ms) == 3) { /* a wheel notch: dx, dy */
            ev->type = SDL_EVENT_MOUSE_WHEEL;
            ev->wheel.x = x;
            ev->wheel.y = y;
        } else if (tok[0] == 'q' && sscanf(tok + 1, "@%u", &ms) == 1) {
            ev->type = SDL_EVENT_QUIT;
        } else if (tok[0] == 'k' && sscanf(tok + 1, "%x@%u", &btn, &ms) == 2) { /* a key down: SDL keycode in hex */
            ev->type = SDL_EVENT_KEY_DOWN;
            ev->key.down = true;
            ev->key.key = (SDL_Keycode)btn;
        } else if (tok[0] == 't' && strrchr(tok, '@') != NULL && sscanf(strrchr(tok, '@'), "@%u", &ms) == 1) { /* typed text */
            char* sp;
            *strrchr(tok, '@') = '\0';
            for (sp = tok; (sp = strchr(sp, '_')) != NULL;) *sp = ' '; /* `_` types a space: the list itself splits on spaces (I1400) */
            ev->type = SDL_EVENT_TEXT_INPUT;
            ev->text.text = SDL_strdup(tok + 1);
        } else {
            continue;
        }
        (void)SDL_AddTimer(ms, timed_event, te);
    }
    SDL_free(buf);
}

/* I1164a: with SELECTA_SDL_TEST_READY set the timed list counts from the second presented frame (the first is the open-time frame; the first pump with a real db takes ~24 s),
 * not from the window open; prints `ready` on stderr when it arms. */
void desk_sdl_test_ready(desk_sdl* b) {
    static int done, seen;
    (void)b;
    if (done || ++seen < 2 || getenv("SELECTA_SDL_TEST_READY") == NULL) {
        return;
    }
    done = 1;
    fprintf(stderr, "ready\n");
    push_timed_events(getenv("SELECTA_SDL_TEST_TIMED"));
}

void desk_sdl_default_size(int32_t* w, int32_t* h) {
    const char* env = getenv("SELECTA_SDL_SCREEN");
    int ew, eh;
    *w = 1280;
    *h = 800;
    if (env != NULL && sscanf(env, "%dx%d", &ew, &eh) == 2 && ew >= 64 && eh >= 64) {
        *w = ew;
        *h = eh;
    }
}

desk_sdl* desk_sdl_open(int32_t w, int32_t h) {
    desk_sdl* b;
    const char* drv;
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        fprintf(stderr, "selecta: SDL video init failed: %s\n", SDL_GetError());
        return NULL;
    }
    b = (desk_sdl*)SDL_calloc(1, sizeof *b);
    if (b == NULL) {
        return NULL;
    }
    b->scale = 1;
    drv = SDL_GetCurrentVideoDriver();
    b->headless = drv != NULL && (strcmp(drv, "offscreen") == 0 || strcmp(drv, "dummy") == 0);
    b->window = SDL_CreateWindow("Selecta", w, h, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (b->window != NULL) { /* the offscreen and dummy drivers have no GL: render in software */
        b->renderer = SDL_CreateRenderer(b->window, b->headless ? "software" : NULL);
    }
#ifdef __EMSCRIPTEN__ /* I694a: name the renderer SDL picked, the browser round 4 could not tell */
    {
        int ww = 0, wh = 0, pw = 0, ph = 0, ow = 0, oh = 0;
        SDL_GetWindowSize(b->window, &ww, &wh);
        SDL_GetWindowSizeInPixels(b->window, &pw, &ph);
        if (b->renderer != NULL) {
            SDL_GetCurrentRenderOutputSize(b->renderer, &ow, &oh);
        }
        fprintf(stderr, "selecta: web renderer %s, request %dx%d window %dx%d pixels %dx%d render %dx%d density %.2f\n", b->renderer != NULL ? SDL_GetRendererName(b->renderer) : "none", (int)w, (int)h, ww, wh, pw, ph, ow, oh, (double)SDL_GetWindowPixelDensity(b->window));
    }
#endif
    if (b->renderer == NULL || !make_texture(b, w, h)) {
        if (b->renderer == NULL) {
            fprintf(stderr, "selecta: SDL %s failed: %s\n", b->window == NULL ? "window" : "renderer", SDL_GetError());
        }
        desk_sdl_close(b);
        return NULL;
    }
#ifdef __APPLE__
    if (!b->headless) { /* RESIZE-STRETCH-8C4F: NULL (no Metal renderer) is ignored */
        int pinned = sel_metal_layer_pin(SDL_GetRenderMetalLayer(b->renderer));
        if (getenv("SELECTA_RESIZE_TRACE") != NULL) {
            fprintf(stderr, "selecta: resize-trace renderer=%s layer_pinned=%d\n", SDL_GetRendererName(b->renderer), pinned);
        }
    }
#endif
    if (SDL_RaiseWindow(b->window)) { /* I501: the window takes focus when it opens, so the first key and click reach it */
        b->raises++;
    }
    SDL_StartTextInput(b->window); /* typed characters arrive as SDL_EVENT_TEXT_INPUT, layout and shift already applied */
    push_test_events(getenv("SELECTA_SDL_TEST_EVENTS"));
    if (getenv("SELECTA_SDL_TEST_READY") == NULL) {
        push_timed_events(getenv("SELECTA_SDL_TEST_TIMED"));
    } /* else desk_sdl_test_ready arms them at the second presented frame (I1164a) */
    return b;
}

static void sdl_destroy(desk_sdl* b) { /* the window, its renderer, texture, song video and pickers: SDL itself stays up */
    /* I1548: these frees sat in make_texture, so every resize freed the video and both pickers and kept the pointers;
     * the next AirPlay stream tick, picker place or video frame then used freed objects (the TV mode resize crash). */
    sel_video_free(b->video);
#ifdef __APPLE__
    if (b->route_picker != NULL) {
        sel_route_picker_free(b->route_picker);
    }
    if (b->video_picker != NULL) {
        sel_route_picker_free(b->video_picker);
    }
#endif
    if (b->texture != NULL) {
        SDL_DestroyTexture(b->texture);
    }
    if (b->renderer != NULL) {
        SDL_DestroyRenderer(b->renderer);
    }
    if (b->window != NULL) {
        SDL_DestroyWindow(b->window);
    }
    SDL_free(b);
}

/* RESIZE-STRETCH-8C4F: a live resize (macOS, Windows) runs the OS modal loop inside SDL_PumpEvents, so desk_sdl_poll does not
 * return until the drag ends. SDL (cocoa: a 60 Hz timer in the resize loop) sends a live-resize SDL_EVENT_WINDOW_EXPOSED
 * (data1 1) to event watches on the main thread during that loop: lay out and present there. Once that loop is known to
 * run, a pixel size event redraws at once instead of up to a timer tick later (SDL has sized the Metal drawable before the
 * watch sees that event; SDL_EVENT_WINDOW_RESIZED comes before it and is too early). The present is still asynchronous, so
 * the window shows the frame before for a moment at every step: sel_metal_layer_pin keeps macOS from scaling that one. */
static bool SDLCALL live_resize_watch(void* userdata, SDL_Event* ev) {
    desk_sdl* b = (desk_sdl*)userdata;
    int expose = ev->type == SDL_EVENT_WINDOW_EXPOSED;
    if ((expose || ev->type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) && ev->window.windowID == SDL_GetWindowID(b->window) &&
        b->redraw != NULL) {
        int pw = 0, ph = 0, ow = 0, oh = 0, ran = 0;
        int32_t tw = b->w, th = b->h;
        uint64_t t0 = SDL_GetTicksNS();
        SDL_GetWindowSizeInPixels(b->window, &pw, &ph);
        if (expose && ev->window.data1 == 1) {
            b->live_resize = 1;
        }
        if (b->live_resize && (!expose || ev->window.data1 == 1) && !b->in_redraw && pw > 0 && ph > 0 &&
            (pw != b->w || ph != b->h || desk_sdl_scale(b) != b->scale)) {
            b->in_redraw = 1; /* the redraw resizes and presents, which may pump events again */
            b->redraw(b->redraw_ud, pw, ph);
            b->in_redraw = 0;
            ran = 1;
        }
        if (b->trace) {
            SDL_GetCurrentRenderOutputSize(b->renderer, &ow, &oh);
            fprintf(stderr, "selecta: resize-trace ev=%s data=%d,%d live=%d window=%dx%d texture=%dx%d redraw=%d ms=%.1f output=%dx%d\n",
                    expose ? "expose" : "pixel", (int)ev->window.data1, (int)ev->window.data2, b->live_resize, pw, ph, (int)tw, (int)th, ran,
                    (double)(SDL_GetTicksNS() - t0) / 1e6, ow, oh);
        }
    }
    return true;
}

void desk_sdl_set_live_redraw(desk_sdl* b, desk_sdl_redraw_fn fn, void* userdata) {
    if (b->redraw != NULL) {
        SDL_RemoveEventWatch(live_resize_watch, b);
    }
    b->redraw = fn;
    b->redraw_ud = userdata;
    b->trace = getenv("SELECTA_RESIZE_TRACE") != NULL;
    if (fn != NULL && !b->headless) {
        SDL_AddEventWatch(live_resize_watch, b);
    }
}

void desk_sdl_close(desk_sdl* b) {
    if (b == NULL) {
        return;
    }
    if (b->redraw != NULL) {
        SDL_RemoveEventWatch(live_resize_watch, b);
    }
    desk_sdl_tv_close(b);
    sdl_destroy(b);
    SDL_Quit();
}

uint32_t desk_sdl_tv_display(desk_sdl* b) {
    int i, n = 0;
    uint32_t found = 0u;
    SDL_DisplayID home = b != NULL && b->window != NULL ? SDL_GetDisplayForWindow(b->window) : 0u;
    SDL_DisplayID* ids = SDL_GetDisplays(&n);
    if (ids == NULL) {
        return 0u;
    }
    /* shortcut: any display other than the main window's is taken as the AirPlay display; the name is not checked
     * (macOS names an AirPlay display after the receiver). Upgrade to a display chooser when a Mac has more screens. */
    for (i = 0; i < n && found == 0u; i++) {
        if (ids[i] != home) {
            found = (uint32_t)ids[i];
        }
    }
    SDL_free(ids);
    return found;
}

int desk_sdl_tv_open(desk_sdl* b, uint32_t display, int32_t w, int32_t h) {
    desk_sdl* t;
    SDL_PropertiesID p;
    if (b == NULL || display == 0u) {
        return 0;
    }
    if (b->tv != NULL) {
        return 1;
    }
    t = (desk_sdl*)SDL_calloc(1, sizeof *t);
    if (t == NULL) {
        return 0;
    }
    t->scale = 1;
    t->headless = b->headless;
    p = SDL_CreateProperties();
    SDL_SetStringProperty(p, SDL_PROP_WINDOW_CREATE_TITLE_STRING, "Selecta TV Screen");
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_X_NUMBER, SDL_WINDOWPOS_UNDEFINED_DISPLAY(display));
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_Y_NUMBER, SDL_WINDOWPOS_UNDEFINED_DISPLAY(display));
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, w);
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, h);
    SDL_SetBooleanProperty(p, SDL_PROP_WINDOW_CREATE_BORDERLESS_BOOLEAN, true);
    SDL_SetBooleanProperty(p, SDL_PROP_WINDOW_CREATE_FULLSCREEN_BOOLEAN, !b->headless); /* desktop full screen on the TV display */
    t->window = SDL_CreateWindowWithProperties(p);
    SDL_DestroyProperties(p);
    if (t->window != NULL) {
        t->renderer = SDL_CreateRenderer(t->window, t->headless ? "software" : NULL);
    }
    if (t->renderer == NULL || !make_texture(t, w, h)) { /* the texture is the canvas size; the renderer stretches it to the TV */
        fprintf(stderr, "selecta: TV screen window failed: %s\n", SDL_GetError());
        sdl_destroy(t);
        return 0;
    }
    b->tv = t;
    return 1;
}

void desk_sdl_tv_close(desk_sdl* b) {
    if (b != NULL && b->tv != NULL) {
        sdl_destroy(b->tv);
        b->tv = NULL;
    }
}

int desk_sdl_tv_is_open(const desk_sdl* b) {
    return b != NULL && b->tv != NULL;
}

void desk_sdl_tv_present(desk_sdl* b, const sel_gui_canvas* c) {
    if (b != NULL && b->tv != NULL) {
        desk_sdl_present(b->tv, c);
    }
}

uint32_t desk_sdl_tv_key(desk_sdl* b) {
    uint32_t k = b != NULL ? b->tv_key : 0u;
    if (b != NULL) {
        b->tv_key = 0u;
    }
    return k;
}

void desk_sdl_set_fullscreen(desk_sdl* b, int on) {
    if (b != NULL && b->window != NULL) {
        (void)SDL_SetWindowFullscreen(b->window, on != 0);
        if (b->renderer != NULL) {
            (void)SDL_SetRenderVSync(b->renderer, on != 0 ? 1 : 0); /* I1522-FPS: TV mode presents on the display refresh, no tearing */
        }
    }
}

uint32_t desk_sdl_tv_events(desk_sdl* b) {
    uint32_t e = b != NULL ? b->tv_events : 0u;
    if (b != NULL) {
        b->tv_events = 0u;
    }
    return e;
}

int desk_sdl_headless(const desk_sdl* b) {
    const char* live = getenv("SELECTA_SDL_TEST_LIVE");
    return b->headless && !(live != NULL && live[0] == '1');
}

int32_t desk_sdl_scale(const desk_sdl* b) {
    float density = SDL_GetWindowPixelDensity(b->window);
    int32_t scale = density > 1.0f ? (int32_t)density + (density > (float)(int32_t)density ? 1 : 0) : 1;
    return scale > 3 ? 3 : scale; /* a fractional density rounds the layout scale up and SDL scales the texture down */
}

int desk_sdl_resize(desk_sdl* b, int32_t w, int32_t h) {
    int pw = 0, ph = 0;
    int32_t scale = desk_sdl_scale(b);
    SDL_GetWindowSizeInPixels(b->window, &pw, &ph);
    if (pw != w || ph != h) { /* a user resize already sized the window; only a scripted one changes it */
        SDL_SetWindowSize(b->window, w / scale, h / scale);
        SDL_SyncWindow(b->window);
    }
    b->scale = scale;
    return make_texture(b, w, h);
}

/* Hashes a rendered frame with the one canvas hash, by putting it in a canvas value. */
static uint64_t hash_surface(const SDL_Surface* s, int32_t w, int32_t h) {
    sel_gui_canvas* tmp = (sel_gui_canvas*)SDL_malloc(sizeof *tmp);
    uint32_t* copy = (uint32_t*)SDL_malloc(sel_gui_pixel_bytes(SEL_GUI_RGBA32, w, h));
    uint64_t hash = 0u;
    if (tmp != NULL && copy != NULL) {
        int32_t y;
        sel_gui_canvas_init(tmp, SEL_GUI_RGBA32, w, h, copy);
        for (y = 0; y < h; y++) {
            memcpy(copy + (size_t)y * (size_t)w, (const uint8_t*)s->pixels + (size_t)y * (size_t)s->pitch, (size_t)w * 4u);
        }
        hash = sel_gui_hash(tmp);
    }
    SDL_free(tmp);
    SDL_free(copy);
    return hash;
}

void desk_sdl_present(desk_sdl* b, const sel_gui_canvas* c) {
    const uint32_t* px = (const uint32_t*)c->pixels;
#ifndef __EMSCRIPTEN__
    uint32_t i;
#endif
#ifdef __EMSCRIPTEN__ /* I694a: the web texture keeps only what was uploaded; upload the whole canvas so a lost or partial dirty list never leaves black regions */
    {
        SDL_Rect all;
        all.x = 0;
        all.y = 0;
        all.w = c->w;
        all.h = c->h;
        SDL_UpdateTexture(b->texture, &all, px, c->w * 4);
        b->upload_pixels += (uint32_t)all.w * (uint32_t)all.h;
    }
#else
    for (i = 0; i < c->dirty_n; i++) {
        SDL_Rect r;
        r.x = c->dirty[i].x;
        r.y = c->dirty[i].y;
        r.w = c->dirty[i].w;
        r.h = c->dirty[i].h;
        SDL_UpdateTexture(b->texture, &r, px + (size_t)r.y * (size_t)c->w + (size_t)r.x, c->w * 4);
        b->upload_pixels += (uint32_t)r.w * (uint32_t)r.h;
    }
#endif
    SDL_RenderClear(b->renderer);
    SDL_RenderTexture(b->renderer, b->texture, NULL, NULL);
    SDL_RenderPresent(b->renderer);
    b->presents++;
    if (b->pending_ns != 0u) { /* the present that shows the result of the input event (I291) */
        if (b->lat_n < DESK_SDL_LAT_MAX) {
            b->lat_us[b->lat_n++] = (uint32_t)((SDL_GetTicksNS() - b->pending_ns) / 1000u);
        }
        b->pending_ns = 0u;
    }
}

/* The texture holds the last presented canvas, so rendering it again without a present reads back the frame the
 * window shows. The GPU readback waits for the render to finish (about 100 ms at 2560x1600 on an M1), so it runs only
 * here, when a report asks for the hash (I401). */
uint64_t desk_sdl_present_hash(desk_sdl* b) {
    SDL_Surface* s;
    SDL_Surface* conv;
    if (b->readbacks != 0u && b->hash_presents == b->presents) { /* no new frame since the last readback */
        return b->present_hash;
    }
    b->readbacks++;
    b->hash_presents = b->presents;
    SDL_RenderClear(b->renderer);
    SDL_RenderTexture(b->renderer, b->texture, NULL, NULL);
    s = SDL_RenderReadPixels(b->renderer, NULL);
    conv = s != NULL ? SDL_ConvertSurface(s, SDL_PIXELFORMAT_ARGB8888) : NULL;
    b->present_hash = conv != NULL && conv->w == b->w && conv->h == b->h ? hash_surface(conv, b->w, b->h) : 0u;
    SDL_DestroySurface(conv);
    SDL_DestroySurface(s);
    return b->present_hash;
}

uint32_t desk_sdl_raises(const desk_sdl* b) {
    return b->raises;
}

uint32_t desk_sdl_readbacks(const desk_sdl* b) {
    return b->readbacks;
}

uint32_t desk_sdl_upload_pixels(const desk_sdl* b) {
    return b->upload_pixels;
}

uint32_t desk_sdl_presents(const desk_sdl* b) {
    return b->presents;
}

static int32_t q16_of(float v) {
    return (int32_t)SDL_lroundf(v * 65536.0f);
}

/* One raw pointer event through the shared mapping into the queue; returns 1 when an event was queued. */
static int queue_raw(desk_sdl* b, const sel_gui_raw* raw) {
    sel_gui_input in;
    if (!sel_gui_input_map(&b->map, raw, &in)) {
        return 0;
    }
    if (b->q_count > 0u && sel_gui_input_coalesce(&b->queue[(b->q_head + b->q_count - 1u) % DESK_SDL_QUEUE], &in)) {
        return 1;
    }
    if (b->q_count >= DESK_SDL_QUEUE) {
        return 0;
    }
    b->queue[(b->q_head + b->q_count) % DESK_SDL_QUEUE] = in;
    b->q_count++;
    return 1;
}

/* A dropped file or folder as a SEL_GUI_IN_DROP: x is 0 for a lone file (the UI plays it) and 1 for a file of a drop of
 * several (the UI queues each). */
static int queue_drop(desk_sdl* b, const char* path, int32_t more) {
    sel_gui_input in;
    if (path == NULL || b->q_count >= DESK_SDL_QUEUE) {
        return 0;
    }
    memset(&in, 0, sizeof in);
    in.kind = SEL_GUI_IN_DROP;
    in.x = more;
    SDL_strlcpy(in.path, path, sizeof in.path);
    b->queue[(b->q_head + b->q_count) % DESK_SDL_QUEUE] = in;
    b->q_count++;
    return 1;
}

static void SDLCALL folder_chosen(void* userdata, const char* const* list, int filter) {
    desk_sdl* b = (desk_sdl*)userdata;
    (void)filter;
    if (list != NULL && list[0] != NULL) {
        SDL_strlcpy(b->dlg_path, list[0], sizeof b->dlg_path);
        SDL_SetAtomicInt(&b->dlg_ready, 1);
    }
}

int desk_sdl_open_folder_dialog(desk_sdl* b) {
    if (b == NULL || b->window == NULL || b->headless) {
        return 0;
    }
#ifdef __EMSCRIPTEN__ /* I694a: the SDL 3.2.22 Emscripten port has no file dialogs */
    (void)folder_chosen;
    return 0;
#else
    SDL_ShowOpenFolderDialog(folder_chosen, b, b->window, NULL, 0);
    return 1;
#endif
}

/* I652c: the native file dialog for a playlist file (.m3u .m3u8 .pls); the answer arrives like the folder dialog's, as a drop. */
size_t desk_sdl_clipboard(desk_sdl* b, char* out, size_t cap) {
    char* text;
    size_t n = 0u;
    (void)b;
    if (cap == 0u) {
        return 0u;
    }
    out[0] = '\0';
    if (!SDL_HasClipboardText()) {
        return 0u;
    }
    text = SDL_GetClipboardText();
    if (text == NULL) {
        return 0u;
    }
    while (text[n] != '\0' && text[n] != '\n' && text[n] != '\r' && n + 1u < cap) {
        out[n] = text[n];
        n++;
    }
    out[n] = '\0';
    SDL_free(text);
    return n;
}

void desk_sdl_set_clipboard(desk_sdl* b, const char* text) {
    if (b != NULL && !b->headless) {
        SDL_SetClipboardText(text);
    }
}

int desk_sdl_open_file_dialog(desk_sdl* b) {
    static const SDL_DialogFileFilter filters[] = {{"Playlists", "m3u;m3u8;pls"}};
    if (b == NULL || b->window == NULL || b->headless) {
        return 0;
    }
#ifdef __EMSCRIPTEN__ /* I694a: the SDL 3.2.22 Emscripten port has no file dialogs */
    (void)filters;
    return 0;
#else
    SDL_ShowOpenFileDialog(folder_chosen, b, b->window, filters, 1, NULL, 0);
    return 1;
#endif
}

int desk_sdl_next_input(desk_sdl* b, sel_gui_input* ev) {
    if (b->q_count == 0u) {
        return 0;
    }
    *ev = b->queue[b->q_head];
    b->q_head = (b->q_head + 1u) % DESK_SDL_QUEUE;
    b->q_count--;
    return 1;
}

/* TXT_MOD_* of an SDL modifier state. Command counts as Control on macOS (the platform's shortcut key); the key grammar
 * has no meta modifier. */
static uint32_t txt_mods_of(SDL_Keymod m) {
    uint32_t mods = 0u;
    if ((m & SDL_KMOD_SHIFT) != 0) {
        mods |= TXT_MOD_SHIFT;
    }
    if ((m & SDL_KMOD_ALT) != 0) {
        mods |= TXT_MOD_ALT;
    }
    if ((m & SDL_KMOD_CTRL) != 0) {
        mods |= TXT_MOD_CTRL;
    }
#ifdef __APPLE__
    if ((m & SDL_KMOD_GUI) != 0) {
        mods |= TXT_MOD_CTRL;
    }
#endif
    return mods;
}

/* The button number a mouse event reports. On macOS Control+left-click is the platform's right-click (I632c): the press is
 * reported as button 3, and so is its release even when Control was let go first, so the pair stays one right click. Command
 * is not Control here, so Command+left-click stays a left click and is free for multi-select. */
static Uint8 mouse_button_of(desk_sdl* b, const SDL_Event* ev, SDL_Keymod mod) {
    Uint8 btn = ev->button.button;
#ifdef __APPLE__
    if (btn == SDL_BUTTON_LEFT) {
        if (ev->type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
            b->ctrl_click = (mod & SDL_KMOD_CTRL) != 0;
        }
        if (b->ctrl_click) {
            btn = SDL_BUTTON_RIGHT;
        }
        if (ev->type == SDL_EVENT_MOUSE_BUTTON_UP) {
            b->ctrl_click = 0;
        }
    }
#else
    (void)b;
    (void)mod;
#endif
    return btn;
}

/* The key code (TXT_KEY_* or a code point) a KEY_DOWN delivers, or 0 when the key is a modifier, unknown, or a
 * printable one that arrives as text instead. Printable keys are delivered here only under Control or Alt. */
static uint32_t txt_code_of(SDL_Keycode k, uint32_t mods) {
    switch (k) {
    case SDLK_RETURN:
    case SDLK_KP_ENTER: return 13u;
    case SDLK_ESCAPE: return 27u;
    case SDLK_TAB: return 9u;
    case SDLK_BACKSPACE: return 127u;
    case SDLK_UP: return TXT_KEY_UP;
    case SDLK_DOWN: return TXT_KEY_DOWN;
    case SDLK_LEFT: return TXT_KEY_LEFT;
    case SDLK_RIGHT: return TXT_KEY_RIGHT;
    case SDLK_HOME: return TXT_KEY_HOME;
    case SDLK_END: return TXT_KEY_END;
    case SDLK_PAGEUP: return TXT_KEY_PAGE_UP;
    case SDLK_PAGEDOWN: return TXT_KEY_PAGE_DOWN;
    case SDLK_INSERT: return TXT_KEY_INSERT;
    case SDLK_DELETE: return TXT_KEY_DELETE;
    default: break;
    }
    if (k >= SDLK_F1 && k <= SDLK_F12) {
        return TXT_KEY_F1 + (uint32_t)(k - SDLK_F1);
    }
    if (k >= 0x20 && k <= 0x7e && (mods & (TXT_MOD_CTRL | TXT_MOD_ALT)) != 0u) {
        return (uint32_t)k;
    }
    return 0u;
}

/* One KEY_DOWN or TEXT_INPUT event through the shared mapping into the queue. */
static int queue_key(desk_sdl* b, const SDL_Event* ev) {
    sel_gui_raw raw;
    memset(&raw, 0, sizeof raw);
    if (ev->type == SDL_EVENT_KEY_DOWN) {
        if (ev->key.repeat && ev->key.key == SDLK_ESCAPE) { /* I1522 T20c: one held Escape is one step back, never TV exit then the quit question */
            return 0;
        }
        raw.kind = SEL_GUI_RAW_KEY;
        raw.mods = txt_mods_of(ev->key.mod);
        raw.code = txt_code_of(ev->key.key, raw.mods);
        return queue_raw(b, &raw);
    }
    /* Text typed while Control, Command or Alt is held is the key chord, which KEY_DOWN already delivered. */
    if ((SDL_GetModState() & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI)) != 0 || ev->text.text == NULL) {
        return 0;
    }
    {
        const char* t = ev->text.text;
        int queued = 0;
        while (*t != '\0') {
            size_t len = SDL_strlen(t);
            Uint32 cp = SDL_StepUTF8(&t, &len);
            if (cp == 0u) {
                break;
            }
            raw.kind = SEL_GUI_RAW_TEXT;
            raw.code = cp;
            queued |= queue_raw(b, &raw);
        }
        return queued;
    }
}

int desk_sdl_poll(desk_sdl* b, uint32_t timeout_ms, int32_t* w, int32_t* h) {
    SDL_Event ev;
    int result = DESK_SDL_NONE;
    int got;
    b->live_resize = 0; /* RESIZE-STRETCH-8C4F: back in the app's own loop, so no OS resize loop is running */
    if (timeout_ms > 0u) { /* the loop is about to idle: the events of the turns before are routed and drawn (a tween frame may follow
                            * on the next turn's poll(0), so only a waiting poll closes them); one that drew nothing has no latency */
        b->pending_ns = 0u;
    }
    got = timeout_ms > 0u ? SDL_WaitEventTimeout(&ev, (int32_t)timeout_ms) : SDL_PollEvent(&ev);
    while (got) {
        if (b->tv != NULL && SDL_GetWindowFromEvent(&ev) == b->tv->window) { /* I1390b3: TV window events never reach the main UI */
            if (ev.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                b->tv_events |= DESK_SDL_TV_CLOSE;
            } else if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat) {
                b->tv_key = (uint32_t)ev.key.key; /* SDL keycodes: '1'-'6', 'g', 9 for Tab and 27 for Escape */
                if (ev.key.key == SDLK_TAB && (ev.key.mod & SDL_KMOD_SHIFT) != 0) {
                    b->tv_key = SEL_TV_CODE_BACK_TAB;
                }
            }
            got = SDL_PollEvent(&ev);
            continue;
        }
        if (b->pending_ns == 0u && (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN || ev.type == SDL_EVENT_MOUSE_WHEEL || ev.type == SDL_EVENT_KEY_DOWN)) {
            b->pending_ns = ev.common.timestamp;
        }
        switch (ev.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            return DESK_SDL_QUIT;
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: /* a resize, or a move between screens of another scale */
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
        case SDL_EVENT_WINDOW_RESIZED: {
            int pw = 0, ph = 0;
            SDL_GetWindowSizeInPixels(b->window, &pw, &ph);
            if (pw > 0 && ph > 0 && (pw != b->w || ph != b->h || desk_sdl_scale(b) != b->scale)) {
                *w = pw;
                *h = ph;
                result = DESK_SDL_RESIZE;
            } else if (result == DESK_SDL_NONE) {
                result = DESK_SDL_ACTIVITY;
            }
            break;
        }
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
        case SDL_EVENT_MOUSE_MOTION:
        case SDL_EVENT_MOUSE_WHEEL:
#ifndef __EMSCRIPTEN__ /* I694a: the SDL 3.2.22 Emscripten port has no pinch events (touch lands in I694j) */
        case SDL_EVENT_PINCH_UPDATE:
#endif
        {
            sel_gui_raw raw;
            memset(&raw, 0, sizeof raw);
            SDL_ConvertEventToRenderCoordinates(b->renderer, &ev);
            if (ev.type == SDL_EVENT_MOUSE_MOTION) {
                raw.kind = SEL_GUI_RAW_MOTION;
                raw.x = (int32_t)ev.motion.x;
                raw.y = (int32_t)ev.motion.y;
            } else if (ev.type == SDL_EVENT_MOUSE_WHEEL) {
                float dir = ev.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0f : 1.0f;
                raw.kind = SEL_GUI_RAW_WHEEL;
                raw.dx = q16_of(ev.wheel.x * dir);
                raw.dy = q16_of(ev.wheel.y * dir);
#ifndef __EMSCRIPTEN__
            } else if (ev.type == SDL_EVENT_PINCH_UPDATE) {
                raw.kind = SEL_GUI_RAW_PINCH;
                raw.scale = q16_of(ev.pinch.scale);
#endif
            } else {
                raw.kind = ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN ? SEL_GUI_RAW_BUTTON_DOWN : SEL_GUI_RAW_BUTTON_UP;
                raw.x = (int32_t)ev.button.x;
                raw.y = (int32_t)ev.button.y;
                raw.button = mouse_button_of(b, &ev, SDL_GetModState());
                raw.clicks = ev.button.clicks;
                raw.mods = txt_mods_of(SDL_GetModState()); /* I632d: Command (Control elsewhere) and Shift ride on the click */
            }
            if (queue_raw(b, &raw) && result == DESK_SDL_NONE) {
                result = DESK_SDL_ACTIVITY;
            }
            break;
        }
        case SDL_EVENT_KEY_DOWN:
#ifdef __APPLE__
            if (ev.key.key == SDLK_Q && (ev.key.mod & SDL_KMOD_GUI) != 0) { /* Command-Q quits at once, as the window close does (I623) */
                return DESK_SDL_QUIT;
            }
#endif
            /* fall through */
        case SDL_EVENT_TEXT_INPUT:
            if (queue_key(b, &ev) && result == DESK_SDL_NONE) {
                result = DESK_SDL_ACTIVITY;
            }
            break;
        case SDL_EVENT_DISPLAY_ADDED: /* I1390b3: an AirPlay display came or went; the TV screen opens or closes */
        case SDL_EVENT_DISPLAY_REMOVED:
            b->tv_events |= DESK_SDL_TV_DISPLAYS;
            if (result == DESK_SDL_NONE) {
                result = DESK_SDL_ACTIVITY;
            }
            break;
        case SDL_EVENT_DROP_BEGIN:
            b->drop_n = 0u;
            b->drop_held = 0;
            break;
        case SDL_EVENT_DROP_FILE: /* hold one path back: a lone file plays, so it is sent only once DROP_COMPLETE says it is alone */
            if (ev.drop.data != NULL) {
                if (b->drop_held) {
                    (void)queue_drop(b, b->drop_hold, 1);
                }
                SDL_strlcpy(b->drop_hold, ev.drop.data, sizeof b->drop_hold);
                b->drop_held = 1;
                b->drop_n++;
                if (result == DESK_SDL_NONE) {
                    result = DESK_SDL_ACTIVITY;
                }
            }
            break;
        case SDL_EVENT_DROP_COMPLETE:
            if (b->drop_held) {
                (void)queue_drop(b, b->drop_hold, b->drop_n > 1u ? 1 : 0);
                b->drop_held = 0;
            }
            if (result == DESK_SDL_NONE) {
                result = DESK_SDL_ACTIVITY;
            }
            break;
        default:
            break;
        }
        got = SDL_PollEvent(&ev);
    }
    if (SDL_GetAtomicInt(&b->dlg_ready) != 0) { /* the folder dialog answered: the same event a dropped folder gives */
        SDL_SetAtomicInt(&b->dlg_ready, 0);
        if (queue_drop(b, b->dlg_path, 0) && result == DESK_SDL_NONE) {
            result = DESK_SDL_ACTIVITY;
        }
    }
    /* I694a: on the web the canvas may be sized after the window opens without any resize event. COVER-SQUISH-D4F7: on macOS a
     * full screen exit (TV mode off) can end at a pixel size no resize event reports, or after desk_sdl_resize pushed the window
     * back to a stale event size; the texture then no longer matches the window and every cover is drawn squashed. Re-read the
     * live pixel size each poll so the canvas always follows the window. */
    if (result != DESK_SDL_RESIZE && !desk_sdl_headless(b)) {
        int pw = 0, ph = 0;
        SDL_GetWindowSizeInPixels(b->window, &pw, &ph);
        if (pw > 0 && ph > 0 && (pw != b->w || ph != b->h)) {
            *w = pw;
            *h = ph;
            result = DESK_SDL_RESIZE;
        }
    }
    return result;
}

static int cmp_u32(const void* a, const void* b) {
    uint32_t x = *(const uint32_t*)a, y = *(const uint32_t*)b;
    return x < y ? -1 : x > y;
}

static void sample_stats(const uint32_t* v, uint32_t n, uint32_t* med, uint32_t* p95, uint32_t* max) {
    uint32_t tmp[DESK_SDL_LAT_MAX];
    *med = *p95 = *max = 0u;
    if (n == 0u) {
        return;
    }
    memcpy(tmp, v, n * sizeof tmp[0]);
    qsort(tmp, n, sizeof tmp[0], cmp_u32);
    *med = tmp[n / 2u];
    *p95 = tmp[(n * 95u) / 100u < n ? (n * 95u) / 100u : n - 1u];
    *max = tmp[n - 1u];
}

void desk_sdl_latency(const desk_sdl* b, desk_sdl_lat* out) {
    memset(out, 0, sizeof *out);
    out->n = b->lat_n;
    sample_stats(b->lat_us, b->lat_n, &out->med_us, &out->p95_us, &out->max_us);
    out->cost_n = b->cost_n;
    sample_stats(b->cost_us, b->cost_n, &out->cost_med_us, &out->cost_p95_us, &out->cost_max_us);
}

uint64_t desk_sdl_now_ns(void) {
    return SDL_GetTicksNS();
}

void desk_sdl_note_cost(desk_sdl* b, uint64_t start_ns) {
    if (b->cost_n < DESK_SDL_LAT_MAX) {
        b->cost_us[b->cost_n++] = (uint32_t)((SDL_GetTicksNS() - start_ns) / 1000u);
    }
}

/* Milliseconds since SDL started: the live UI clock (DUI-P3-5). */
uint32_t desk_sdl_ticks(void) {
    return (uint32_t)SDL_GetTicks();
}

/* I1039: the system AirPlay picker over a canvas rect (canvas pixels). The canvas is scaled onto the window, so the rect
 * maps to window points by the window size over the canvas size. Headless windows and other platforms have none. */
#ifdef __APPLE__
static int route_picker_place(desk_sdl* b, int video, int32_t x, int32_t y, int32_t w, int32_t h, int show) {
    void** slot = video ? &b->video_picker : &b->route_picker;
    void* win;
    int ww = 0, wh = 0;
    double sx, sy;
    if (b == NULL || b->headless) {
        return 0;
    }
    win = SDL_GetPointerProperty(SDL_GetWindowProperties(b->window), SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, NULL);
    if (win == NULL) {
        return 0;
    }
    if (*slot == NULL) {
        if (!show) {
            return 1;
        }
        *slot = video ? sel_route_picker_new_video() : sel_route_picker_new();
    }
    SDL_GetWindowSize(b->window, &ww, &wh);
    sx = b->w > 0 ? (double)ww / (double)b->w : 1.0;
    sy = b->h > 0 ? (double)wh / (double)b->h : 1.0;
    sel_route_picker_place(*slot, win, x * sx, y * sy, w * sx, h * sy, show);
    return 1;
}
#endif

int desk_sdl_route_picker(desk_sdl* b, int32_t x, int32_t y, int32_t w, int32_t h, int show) {
#ifdef __APPLE__
    return route_picker_place(b, 0, x, y, w, h, show);
#else
    (void)b; (void)x; (void)y; (void)w; (void)h; (void)show;
    return 0;
#endif
}

/* I1390d: the video picker over the "Apple TV (TV Screen)" device row, and the stream its player plays (url NULL stops). */
int desk_sdl_tv_picker(desk_sdl* b, int32_t x, int32_t y, int32_t w, int32_t h, int show) {
#ifdef __APPLE__
    return route_picker_place(b, 1, x, y, w, h, show);
#else
    (void)b; (void)x; (void)y; (void)w; (void)h; (void)show;
    return 0;
#endif
}

uint32_t desk_sdl_tv_picker_presents(const desk_sdl* b) {
#ifdef __APPLE__
    return b != NULL && b->video_picker != NULL ? (uint32_t)sel_route_picker_presents(b->video_picker) : 0u;
#else
    (void)b;
    return 0u;
#endif
}

int desk_sdl_tv_stream(desk_sdl* b, const char* url) {
#ifdef __APPLE__
    if (b == NULL || b->headless || b->video_picker == NULL) {
        return 0;
    }
    sel_route_picker_video_url(b->video_picker, url);
    return sel_route_picker_video_state(b->video_picker);
#else
    (void)b; (void)url;
    return 0;
#endif
}

/* I285g-3: the song video (design doc section 3). url NULL closes; 0 from frame shows the cover. */
void desk_sdl_video_open(desk_sdl* b, const char* url) {
    if (b == NULL || (b->video == NULL && url == NULL)) {
        return;
    }
    if (b->video == NULL) {
        b->video = sel_video_new();
    }
    sel_video_open(b->video, url);
}

int desk_sdl_video_frame(desk_sdl* b, uint32_t target_ms, int playing, uint32_t w, uint32_t h, uint32_t* px) {
    return b != NULL && !b->headless ? sel_video_frame(b->video, target_ms, playing, w, h, px) : 0;
}

uint32_t desk_sdl_route_picker_presents(const desk_sdl* b) {
#ifdef __APPLE__
    return b != NULL && b->route_picker != NULL ? (uint32_t)sel_route_picker_presents(b->route_picker) : 0u;
#else
    (void)b;
    return 0u;
#endif
}
