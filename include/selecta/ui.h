/* UI plugin hooks, stored in the descriptor's PLUGIN_TAGS list under the
 * UI_* tags (design doc section 7). A UI renders sel_engine_state() and sends
 * commands; it holds no playback logic. */
#ifndef SELECTA_UI_H
#define SELECTA_UI_H

#include <selecta/engine.h>

SEL_EXTERN_C_BEGIN

/* Album artwork source the shell fills from the library (design doc 2.7). Calls may come from any thread. The
 * blobs are the encoded cover (kind "cover") and the written-back thumbnails (kind "thumb<size>"). */
typedef struct sel_ui_art {
    void* ctx;
    int64_t (*find)(void* ctx, const char* song_ref);                                          /* album id of the song a queue path (or song key) names, 0 = none */
    uint32_t (*get)(void* ctx, int64_t album, const char* kind, uint8_t* out, uint32_t cap);   /* blob size, 0 = none */
    int (*put)(void* ctx, int64_t album, const char* kind, const uint8_t* data, uint32_t len); /* 1 = stored */
    uint32_t (*kinds)(void* ctx, int64_t album); /* I1384b: stills of the album: bit 0 'cover', bit n 'dz<n>' (n 1..7), bit 8 a 'dz_video' link; NULL or 0 = just the cover */
    int (*album_name)(void* ctx, int64_t album, char* out, uint32_t cap); /* I1390a: the album's name, 1 = written; NULL = none */
} sel_ui_art;
#define SEL_ART_KIND_PHOTO (1u << 9) /* I1488: bit of sel_ui_art.kinds: the cover is an artist/composer photo (a 'cover_photo' marker row), not a screenshot or album art */
#define SEL_ART_KIND_VIDEO (1u << 8) /* I1384b: bit of sel_ui_art.kinds: the album holds a 'dz_video' link row */

/* Passed to UI_OPEN. `library` is reserved and NULL until M3 creates
 * sel_library. `argv` carries the UI's own options. */
typedef struct sel_ui_open_args {
    sel_engine* engine;
    const sel_host* host;
    int argc;
    const char* const* argv;
    void* library;
    const sel_ui_art* art; /* NULL without a library */
    int* input_consumed;   /* shell-owned, NULL when absent: a UI sets it when it starts replaying a scripted --input, and a UI
                            * opened later in the same process (UI_SWITCH) skips the script, so each event fires once */
    /* Plugin lookup (sel_registry_find): a UI finds the viz plugins it renders with. NULL when the shell has no registry. */
    const sel_tag* (*find_plugin)(uint32_t kind, const char* id);
    /* Refusal reason (I916): shell-owned buffer of why_cap bytes, NULL when the caller wants none. A UI that returns NULL from
     * UI_OPEN writes the reason it refused for here, and the shell's startup report carries it. */
    const char* output_id; /* id of the output the shell opened (I1039): the UI asks that plugin for its device list; NULL = unknown */
    char* why;
    uint32_t why_cap;
    /* Start-up phase trace (I625a5): the shell's own trace line writer, so a UI adds sub-phase lines on the same millisecond base
     * as the shell's ("trace t_ms=<ms> <phase>", written only under --log or --stats). NULL when the shell has none. */
    void (*trace)(const sel_host* host, const char* phase);
} sel_ui_open_args;

typedef void* (*sel_ui_open_fn)(const sel_ui_open_args* args);               /* UI_OPEN: state or NULL */
typedef void (*sel_ui_on_event_fn)(void* state, const sel_message* evt);     /* UI_ON_EVENT */
/* UI_WAIT: blocks up to timeout_ms; 0 = timeout, 1 = input handled, -1 = quit. */
typedef int (*sel_ui_wait_fn)(void* state, uint32_t timeout_ms);
typedef void (*sel_ui_close_fn)(void* state);                                /* UI_CLOSE */
typedef const sel_tag* (*sel_ui_stats_fn)(void* state);                      /* UI_STATS */
/* UI_CONTROL (I1013): `line` is the text after `ui.`; the result lines go to reply; 0 = OK, non-zero = ERROR. */
typedef int (*sel_ui_control_fn)(void* state, const char* line, char* reply, size_t cap);

SEL_EXTERN_C_END

#endif /* SELECTA_UI_H */
