/* UI model shared by every UI that draws regions (desktop, custom Amiga UI): the frame strings, transport flags,
 * progress in Q16 and one dirty bit per region, built from sel_engine_state() once per pump (plan
 * 2026-10-24-desktop-ui.md DUI-P1-4, M4 plan section 2). Plain C99: no float, no allocation, fixed buffers. */
#ifndef SELECTA_UIMODEL_H
#define SELECTA_UIMODEL_H

#include <selecta/engine.h>

SEL_EXTERN_C_BEGIN

/* Regions of a frame. A widget redraws only when its region's bit is set. */
enum {
    SEL_UIM_DIRTY_SONG = 1u,      /* title, artist, format */
    SEL_UIM_DIRTY_QUEUE = 2u,     /* entry count, playing entry */
    SEL_UIM_DIRTY_TRANSPORT = 4u, /* play state, previous and next availability */
    SEL_UIM_DIRTY_PROGRESS = 8u,  /* elapsed and remaining clock, progress bar */
    SEL_UIM_DIRTY_VOLUME = 16u,
    SEL_UIM_DIRTY_STATUS = 32u    /* status line */
};
#define SEL_UIM_REGIONS 6u
#define SEL_UIM_DIRTY_ALL ((1u << SEL_UIM_REGIONS) - 1u)

typedef struct sel_uim_frame {
    char title[96];
    char artist[64];
    char format[40]; /* the I819 format label, SEL_FORMAT_LABEL_MAX */
    char clock[16];     /* elapsed, "m:ss" */
    char remaining[16]; /* "-m:ss", empty when the duration is unknown */
    char length[16];    /* song length, "m:ss", empty when the duration is unknown */
    char status[96];
    sel_play_state play;
    uint32_t can_prev, can_next;
    uint32_t no_seek; /* 1 greys the seek bar: the replayer reports the song not seekable (I434e) */
    uint32_t progress_q16; /* 0 .. 65536, 0 when the duration is unknown */
    uint32_t queue_count, queue_playing;
    int32_t volume;
    uint32_t subsong, subsong_count; /* 1-based subsong number and how many the song has */
    uint32_t repeat_mode;            /* 0 off, 1 all, 2 one */
    uint32_t random_on;              /* 1 when the random option is on */
    int32_t lyric_slot;              /* synced lyric line index plus one at the play position, 0 none (zero start state) (DUI-P4-7: a new line redraws the song) */
    uint32_t panel_serial;           /* sel_state.panel_serial: a reloaded panel (new rating) redraws the song (I288) */
} sel_uim_frame;

/* Frame layouts, the values of the pref ui.desktop.mode (full, window, mini, visual). */
enum { SEL_UIM_LAYOUT_FULL = 0, SEL_UIM_LAYOUT_WINDOW = 1, SEL_UIM_LAYOUT_MINI = 2, SEL_UIM_LAYOUT_VISUAL = 3 };

typedef struct sel_uim {
    sel_uim_frame frame;
    uint32_t layout;      /* SEL_UIM_LAYOUT_* */
    uint32_t dirty;       /* regions changed since sel_uim_take_dirty */
    uint32_t last_taken;  /* regions of the latest frame that had any to redraw */
    uint32_t updates;     /* sel_uim_update calls */
} sel_uim;

/* Empty model with every region dirty (the first frame draws everything). */
void sel_uim_init(sel_uim* uim);
/* Rebuild the frame from the engine snapshot; returns the regions whose content changed in this update. */
uint32_t sel_uim_update(sel_uim* uim, const sel_state* st);
/* Select the layout by its pref value; returns 0 for an unknown name. A layout change dirties every region. */
int sel_uim_set_layout(sel_uim* uim, const char* mode);
/* The regions to redraw; clears them. */
uint32_t sel_uim_take_dirty(sel_uim* uim);

/* Display strings and panel models (lifted from the text UI, DUI-P1-5); every UI formats these the same way. */
/* "mm:ss", or "--:--" when `known` is 0. */
void sel_uim_clock(char* out, size_t cap, uint32_t ms, int known);
/* "Playing", "Paused" or "Stopped". */
const char* sel_uim_play_word(sel_play_state p);
/* Appends the mixer stage settings that differ from the defaults ("  LED Filter On", "  Stereo Width 40"). */
void sel_uim_stage_status(char* buf, size_t cap, const sel_state* s);
/* Queue heading: the entry count, or the grouping key and the drilldown breadcrumb. `library` names a query view
 * "Library" instead of "Query". */
void sel_uim_queue_title(char* buf, size_t cap, const sel_view_state* v, int library);
/* A tag name as a label: the META_ prefix dropped, underscores to spaces, lower case after the first letter. */
void sel_uim_tag_label(uint32_t tag, char* out, size_t cap);
/* Semitone 0..95 of a Q8 pitch value (piano-roll rows). */
uint32_t sel_uim_semitone(uint32_t pitch_q8);
/* The block glyph (U+2581..U+2588) for a Q15 level. */
uint32_t sel_uim_level_glyph(uint32_t q15);
/* Pattern note cell: "C-4", "^^^" (note off), "===" (cut), "..." (empty); out holds 4 bytes. */
void sel_uim_note_name(uint8_t n, char* out);
/* Pattern cell fields as text: note[4], instrument[4] and volume[4] (".." when empty), effect[8] ("..." when empty). */
void sel_uim_cell_fields(const sel_rp_cell* cell, char* note, char* ins, char* vol, char* fx);

/* Action table (plan DUI-P1-6). */
typedef struct sel_uim_action {
    const char* id;
    const char* label;   /* full English words */
    const char* tooltip;
    const char* icon;    /* icon id, lucide name */
    const char* menu;    /* "Menu/Item" path */
    const char* key;     /* default key name of keybind.c, "" when none */
    const char* line;    /* protocol line: a COMMANDS verb, or PREF_SET of a prefs.def key */
} sel_uim_action;

uint32_t sel_uim_action_count(void);
const sel_uim_action* sel_uim_action_at(uint32_t i);
/* I1522-T20b: 1 for a row only the desktop UI answers (TV mode, PREF_SET tv.*; design 2026-11-25-i1522-tv-ui section 9).
 * The text UI and MUI leave these out of their menus, keys, palette and help, so they show no dead item. */
int sel_uim_action_desktop_only(const sel_uim_action* a);
uint32_t sel_uim_exemption_count(void);
const char* sel_uim_exemption_at(uint32_t i, const char** reason);
/* One help overlay row per action: menu path and default key. */
/* Largest tooltip text a control shows: the action tooltip plus its key hint "(Ctrl+X)", with the terminator.
 * sel_uim_actions_check fails when any action's formatted text does not fit, so no tooltip is cut silently. */
#define SEL_UIM_TIP_MAX 112
size_t sel_uim_action_tip_text(const sel_uim_action* a, char* out, size_t cap);
void sel_uim_help_row(uint32_t i, char* out, size_t cap);
/* 0 when every line is a COMMANDS verb or a PREF_SET of a prefs.def key and every verb has a row or an exemption. */
int sel_uim_actions_check(char* msg, size_t cap);

/* Shared command lines and texts of the views (MUI-P4-3..P4-16; the desktop UI uses the same functions). */
/* LIBRARY_SEARCH "text" with backslash and quote escaped; returns the length (0 when it does not fit). */
size_t sel_uim_search_line(const char* text, char* out, size_t cap);
/* I1019d: SOURCE_SEARCH * "text" (the fan-out over the library and every searchable source), same escaping and return as above. */
size_t sel_uim_search_all_line(const char* text, char* out, size_t cap);
/* I285p-P7: "sc: q" / "soundcloud: q" (yt, sc, bc, mc) -> SOURCE_SEARCH <id> "q"; 0 when the text has no site prefix or no query. */
size_t sel_uim_search_prefix_line(const char* text, char* out, size_t cap);
/* I1019d: the kind of a search view heading row: 1 Songs, 2 Albums, 3 Artists, 4 "From <source>"; 0 for anything else. */
uint32_t sel_uim_search_group(const char* heading);
/* I1456: chip toggles over a bit set (facets: Songs 1, Albums 2, Artists 4; sources: one bit per chip); chip 0 = All clears. Desktop and text UI share this. */
uint32_t sel_uim_chip_toggle(uint32_t mask, uint32_t chip);
/* I1456: whether a search heading of `group` (sel_uim_search_group) is listed under the facet set (0 = all; several = union). With `scope_filtered` (source
 * chips on over shown results) only a From section whose source is on (`source_named`) is listed. */
int sel_uim_search_group_shown(uint32_t facets, int scope_filtered, uint32_t group, int source_named);
/* I1206: whether the search view heading row at `heading` is a zero-hit category the UIs leave out (its rows too): "Songs/Albums/Artists (0)" and a
 * "From <source> (0)" whose only row is the keyless Searching or No results state. 0 for anything else, a failed or unsynced source included. */
int sel_uim_search_section_hidden(const sel_view_row* rows, uint32_t row_n, uint32_t heading);
/* I1481: the "Nothing synced yet" section of an empty library offers two keyed action rows (the engine emits them, every UI draws them as
 * buttons). sel_uim_search_action: 1 Add Folder, 2 Sync Sources, 0 for any other key. */
#define SEL_UIM_SEARCH_ACT_ADD_FOLDER "action:add_folder"
#define SEL_UIM_SEARCH_ACT_SYNC_SOURCES "action:sync_sources"
uint32_t sel_uim_search_action(const char* key);
/* I1406: search categories fold to their first SEL_UIM_SEARCH_FOLD_ROWS rows with a Show all control. The fold state is per session (process
 * memory, never stored): a category the user expanded stays expanded on the next search. `heading` text is "Songs (12)" or "From X (3)"; the count is
 * ignored when keying, so the state outlives a changing count. */
#define SEL_UIM_SEARCH_FOLD_ROWS 3u
/* I1412: the divider between a result row title and its author (the row's artist field); every UI draws "Title - Author". */
#define SEL_UIM_AUTHOR_SEP " - "
/* Rows under the heading row at `heading` up to the next heading. */
uint32_t sel_uim_search_section_rows(const sel_view_row* rows, uint32_t row_n, uint32_t heading);
int sel_uim_search_expanded(const char* heading);
/* 1 when row `i` is a result row a folded category hides (past SEL_UIM_SEARCH_FOLD_ROWS under a heading that is not expanded); headings never fold. The text and MUI lists skip these rows. */
int sel_uim_search_row_folded(const sel_view_row* rows, uint32_t row_n, uint32_t i);
/* I1456: number of "From <source>" sections in the shown search rows (one source chip each). */
uint32_t sel_uim_search_from_n(const sel_view_row* rows, uint32_t row_n);
/* I1456: name of the k-th From section (the text between "From " and " ("), into out. */
void sel_uim_search_from_name(const sel_view_row* rows, uint32_t row_n, uint32_t k, char* out, size_t cap);
/* I1456: 1 when row `i` sits under (or is) a heading the chips leave out: `facets` and `src` are the chip bit sets (0 = All). The text and MUI lists skip these rows. */
int sel_uim_search_row_hidden(const sel_view_row* rows, uint32_t row_n, uint32_t i, uint32_t facets, uint32_t src);
/* I1454: the cover slide show clock shared by every UI. `key` names the playing song (a change restarts at still 0); time only counts while `playing`;
 * a step is capped at 5000 ms. Returns 1 when idx advanced on this call. */
typedef struct sel_uim_slide {
    char key[512];
    uint32_t idx, acc_ms, last_ms, switches;
} sel_uim_slide;
int sel_uim_slide_step(sel_uim_slide* s, const char* key, uint32_t n, int playing, uint32_t now_ms, uint32_t period_ms);
/* Pref art.slideshow_seconds ("6") to ms; under one second or unparsable gives 6000. */
uint32_t sel_uim_slide_period_ms(const char* pref_value);
/* Stills a `kinds` mask holds (bits 0..7: cover, dz1..dz7; the video bit is not a still); 1 when none, since a source without kinds holds the cover. */
uint32_t sel_uim_art_frames(uint32_t kinds);
/* I285o4b: 1 when the artwork row `album` is a YouTube video thumbnail (a negative dz id whose 'dz_key' row is a youtube: key, I285o4):
 * cover views centre-crop it to the square (sel_gui_image_fill_square) where other covers keep the whole picture (I1384c). */
struct sel_ui_art;
int sel_uim_art_video_cover(const struct sel_ui_art* art, int64_t album);
/* Bit index (0 = cover, k = dz<k>) of the n-th still of `kinds`; 0 when the mask is empty. */
uint32_t sel_uim_art_frame_kind(uint32_t kinds, uint32_t n);
/* I1488d: 1 when the n-th still of `kinds` is the cover and the cover is an artist/composer photo (SEL_ART_KIND_PHOTO); a screenshot still of the slide show is not. */
int sel_uim_art_photo_shown(uint32_t kinds, uint32_t n);
/* Flips the category of `heading` between folded and expanded. */
void sel_uim_search_fold_toggle(const char* heading);
/* Song context menu (DUI-P4-16): five items on every page; item 4 is Remove from Queue on the Queue page. */
#define SEL_UIM_SONG_MENU_ITEMS 5u
const char* sel_uim_song_menu_label(uint32_t item, int on_queue);
/* I1542: the song row actions (the desktop hover icons, the text UI focused row, the MUI row strip): 0 Play, 1 Rate 5 stars
 * (Like), 2 Add to Queue, 3 Add to Playlist, 4 More Options. Full English labels; NULL past the last. */
#define SEL_UIM_ROW_ACTS 5u
const char* sel_uim_row_act_label(uint32_t k);
/* RATE n for a click on star `star` (1..5) while the song has `current`: clicking the current rating clears it. */
void sel_uim_rate_line(uint32_t current, uint32_t star, char* out, size_t cap);
/* Confirm texts of the library removals (DUI-P4-18). */
void sel_uim_remove_text(const char* title, char* out, size_t cap);
void sel_uim_clear_text(uint32_t songs, uint32_t playlists, char* out, size_t cap);
/* I1368: the one table of the confirm dialogs shared by desktop, text and MUI: title, the confirm button label, the short confirm label
 * of the MUI requester, and the fixed body text (NULL when the body is built by sel_uim_remove_text / sel_uim_clear_text). */
typedef enum sel_uim_dlg_kind { SEL_UIM_DLG_REMOVE = 0, SEL_UIM_DLG_CLEAR, SEL_UIM_DLG_QUIT, SEL_UIM_DLG_COUNT } sel_uim_dlg_kind;
const char* sel_uim_dlg_title(sel_uim_dlg_kind k);
const char* sel_uim_dlg_confirm_label(sel_uim_dlg_kind k);
const char* sel_uim_dlg_mui_confirm_label(sel_uim_dlg_kind k);
const char* sel_uim_dlg_text(sel_uim_dlg_kind k);
const char* sel_uim_dlg_cancel_label(void);
/* The text UI hint line of a confirm: "Enter <confirm>  Esc <cancel>". */
void sel_uim_dlg_hint(sel_uim_dlg_kind k, char* out, size_t cap);
/* The MUI requester gadget string: "*<confirm>|<cancel>". */
void sel_uim_dlg_mui_gadgets(sel_uim_dlg_kind k, char* out, size_t cap);
/* View states (DUI-P4-21): the text of an empty, loading or error state of a view; NULL for an unknown pair. */
typedef enum sel_uim_state_view { SEL_UIM_SV_LIBRARY = 0, SEL_UIM_SV_QUEUE, SEL_UIM_SV_SEARCH, SEL_UIM_SV_PLAYLISTS,
                                  SEL_UIM_SV_NOWPLAYING, SEL_UIM_SV_LYRICS, SEL_UIM_SV_LIKED, SEL_UIM_SV_COUNT } sel_uim_state_view;
typedef enum sel_uim_state_kind { SEL_UIM_ST_EMPTY = 0, SEL_UIM_ST_LOADING, SEL_UIM_ST_ERROR } sel_uim_state_kind;
const char* sel_uim_state_text(uint32_t view, uint32_t kind);
/* Settings window rows (MUI-P4-10): the prefs a settings UI offers with the gadget each needs. */
typedef enum sel_uim_pref_ui { SEL_UIM_PREF_CYCLE = 0, SEL_UIM_PREF_CHECK, SEL_UIM_PREF_SLIDER, SEL_UIM_PREF_STRING,
                      SEL_UIM_PREF_ROM /* MPS-1c: a C64 ROM file chooser, choices = the config-dir file name; not a prefs.def key */ } sel_uim_pref_ui;
typedef struct sel_uim_pref_row {
    const char* key;      /* a prefs.def key */
    const char* label;    /* full English words */
    uint32_t ui;          /* sel_uim_pref_ui */
    const char* choices;  /* cycle: comma list; check: "off,on"; slider: "min,max" */
    uint32_t machines;    /* SEL_UIM_MACH_* mask: where the row does something (MPS-1b) */
} sel_uim_pref_row;
/* Machines a Settings row applies to. The runtime, not the UI kind: the desktop UI also runs on the Amiga. */
enum { SEL_UIM_MACH_HOST = 1, SEL_UIM_MACH_AMIGA = 2, SEL_UIM_MACH_ALL = 3 };
/* Capacity UIs size their per-row arrays with; features.c fails to compile when the table outgrows it. */
#define SEL_UIM_PREF_ROWS_MAX 40u
/* The machine this build runs on (SEL_UIM_MACH_AMIGA under the 68k build, else SEL_UIM_MACH_HOST). */
uint32_t sel_uim_machine_here(void);
/* The visible rows for a machine, in table order. The single filter both the MUI window and the desktop Settings page use. */
uint32_t sel_uim_pref_row_count_for(uint32_t machine);
const sel_uim_pref_row* sel_uim_pref_row_at_for(uint32_t machine, uint32_t i);
/* The same for the machine this build runs on. */
uint32_t sel_uim_pref_row_count(void);
const sel_uim_pref_row* sel_uim_pref_row_at(uint32_t i);
/* C64 ROM files (MPS-1c). The sid adapter reads <config dir>/kernal, basic and chargen when present at exactly the right size. */
enum { SEL_UIM_ROM_KERNAL = 0, SEL_UIM_ROM_BASIC, SEL_UIM_ROM_CHARGEN, SEL_UIM_ROM_COUNT };
int sel_uim_rom_slot(const char* name);     /* "kernal", "basic", "chargen" -> slot, else -1 */
uint32_t sel_uim_rom_size(uint32_t slot);   /* 8192, 8192, 4096 */
/* Checks the exact size, then copies src into the config dir. 0 and a one-line reason in err (nothing copied) on failure. */
int sel_uim_rom_install(const char* config_dir, uint32_t slot, const char* src, char* err, size_t cap);
int sel_uim_rom_is_user(const char* config_dir, uint32_t slot);   /* 1: the user's file is in force */
const char* sel_uim_rom_source_text(int user);                    /* "Your ROM" or "Open ROMs (bundled)" */
int sel_uim_rom_reset(const char* config_dir, uint32_t slot);     /* removes the copied file; 1 when none is left */
/* The nth choice of a cycle row's comma list copied to out; returns the list length. */
uint32_t sel_uim_pref_choice(const char* choices, uint32_t n, char* out, size_t cap);
/* The index of the choice equal to cur, 0 when none is (the first choice is the default). */
uint32_t sel_uim_pref_choice_index(const char* choices, const char* cur);
/* PREF_SET key "value" */
void sel_uim_pref_line(const char* key, const char* value, char* out, size_t cap);

/* Layout tree and breakpoints (plan DUI-P1-7). A canvas width picks the breakpoint; the regions tile the canvas. */
enum {
    SEL_UIM_BP_THREE_COLUMN = 0,   /* 1200 wide and up */
    SEL_UIM_BP_TWO_COLUMN = 1,     /* 900 to 1199 */
    SEL_UIM_BP_ICON_SIDEBAR = 2,   /* 700 to 899 */
    SEL_UIM_BP_MINI_SUGGESTION = 3, /* below 700: main list plus a banner suggesting the mini layout */
    SEL_UIM_BP_COUNT = 4
};
#define SEL_UIM_LAYOUT_REGIONS 5u
#define SEL_UIM_TOPBAR_H 56u       /* I615: the top bar height, logical px */
#define SEL_UIM_TOPBAR_BUTTON 40u  /* the round Home button and the field height */
#define SEL_UIM_TOPBAR_FIELD_MAX 480u

/* I733: empty-field hint text, one source for the desktop and the MUI UI. */
#define SEL_UIM_SEARCH_FACETS 4u
extern const char* const sel_uim_search_facets[SEL_UIM_SEARCH_FACETS]; /* All, Songs, Albums, Artists */
/* I774n R11c: the filter chips beside the facets (Mac R9): Format and Publisher start their term in the field; Channels cycles Any, 4, more than 4,
 * fewer than 4. sel_uim_search_chan_apply drops the old channels token (keeping words typed after it) and appends the term of `chan` (0..3). */
extern const char* const sel_uim_search_chan_label[4]; /* "Channels: Any" ... */
extern const char* const sel_uim_search_chan_term[4];  /* "", "channels:4", "channels:>4", "channels:<4" */
void sel_uim_search_chan_apply(char* query, size_t cap, uint32_t chan);
/* Starts "format:" or "publisher:" at the end of the query (word = "format" / "publisher"). */
void sel_uim_search_term_start(char* query, size_t cap, const char* word);
#define SEL_UIM_CMD_HINT "Type a command"
/* Search field hint: with a top bar "What do you want to play?", else "Search" plus the chip names after the leading All chip, lowercased
 * ("Search songs, albums, artists"). */
void sel_uim_search_hint(int topbar, const char* const* chips, uint32_t n, char* out, size_t cap);

typedef struct sel_uim_region {
    const char* name;
    int32_t x, y;
    uint32_t w, h;
    uint32_t min_w, min_h;
} sel_uim_region;

typedef struct sel_uim_layout {
    uint32_t width, height;
    uint32_t breakpoint; /* SEL_UIM_BP_* */
    uint32_t count;
    sel_uim_region regions[SEL_UIM_LAYOUT_REGIONS];
    /* I615: the window-wide top bar of the default tier (Spotify's): a round Home button, then a pill search field with
     * a Browse button at its right end, the group centred. topbar.h is 0 when the layout has none (the bitmap tier, the
     * mini layout, a canvas too short); the four rects are then all empty. The regions below start under the bar. */
    sel_uim_region topbar, topbar_home, topbar_field, topbar_browse;
} sel_uim_layout;

/* DUI-P1-11 (D-DUI-2): the decided breakpoint edges in logical pixels, one place for the layout, the tests and the MUI. */
#define SEL_UIM_BP_THREE_COLUMN_MIN 1100u
#define SEL_UIM_BP_TWO_COLUMN_MIN 900u
#define SEL_UIM_BP_ICON_SIDEBAR_MIN 700u

const char* sel_uim_breakpoint_name(uint32_t bp);
uint32_t sel_uim_breakpoint_for(uint32_t width);
/* I526: the layout tier. SEL_UIM_TIER_BITMAP is the native 640 wide bitmap-font screen (AGA 640x256 at scale 1.0): the
 * 600-699 wide canvas gets a labelled rail instead of the mini suggestion. */
enum { SEL_UIM_TIER_DEFAULT = 0, SEL_UIM_TIER_BITMAP = 1, SEL_UIM_TIER_TEXT = 2, SEL_UIM_TIER_COUNT = 3 };
/* I1222c: the numbers a tier's layout is built from. Default and bitmap count logical px; the text tier counts cells (columns and rows). */
typedef struct sel_uim_metrics {
    int32_t bp_three, bp_two, bp_icons;                     /* breakpoint edges */
    int32_t side_wide, side_narrow, side_icons;             /* sidebar per breakpoint */
    int32_t side_exp_wide, side_exp_narrow, side_exp_icons; /* expanded sidebar */
    int32_t side_exp_pct;                                   /* 0: fixed widths; else percent of the width (text: 40) */
    int32_t detail_w, main_min_w, main_min_h;
    int32_t topbar_h;
    int32_t bar_h, bar_one_row_h, one_row_max_h;
    int32_t banner_h; /* mini suggestion banner; 0 on text */
} sel_uim_metrics;
const sel_uim_metrics* sel_uim_metrics_for(uint32_t tier);
/* I1222c: the text tier's layout, `cols` x `rows` cells; regions sidebar, main, detail, player and the topbar rect; no hints row. */
int sel_uim_layout_compute_text(sel_uim_layout* l, uint32_t cols, uint32_t rows, uint32_t expand, uint32_t detail_hidden);
uint32_t sel_uim_breakpoint_for_tier(uint32_t width, uint32_t tier);
void sel_uim_layout_compute_tier(sel_uim_layout* l, uint32_t width, uint32_t height, uint32_t tier);
/* I547: as compute_tier, with the bitmap tier rail width measured by the caller from its font (0: the default). */
void sel_uim_layout_compute_rail(sel_uim_layout* l, uint32_t width, uint32_t height, uint32_t tier, uint32_t rail_w);
void sel_uim_layout_compute(sel_uim_layout* l, uint32_t width, uint32_t height);
/* DUI-P4-20: a canvas this tall (logical px) or shorter gets the one row footer. */
#define SEL_UIM_FOOTER_ONE_ROW_MAX_H 600u
uint32_t sel_uim_footer_height(uint32_t height);
void sel_uim_layout_compute_bar(sel_uim_layout* l, uint32_t width, uint32_t height, uint32_t tier, uint32_t rail_w,
                                uint32_t bar_height);
/* I609: as compute_bar; a non-zero `expand` widens the sidebar of the default tier. */
void sel_uim_layout_compute_expand(sel_uim_layout* l, uint32_t width, uint32_t height, uint32_t tier, uint32_t rail_w,
                                   uint32_t bar_height, uint32_t expand);
/* I619: as compute_expand; a non-zero `detail_hidden` removes the "detail" region of the three column breakpoint. */
void sel_uim_layout_compute_panel(sel_uim_layout* l, uint32_t width, uint32_t height, uint32_t tier, uint32_t rail_w,
                                  uint32_t bar_height, uint32_t expand, uint32_t detail_hidden);
/* I798: compute_panel with the default bar and no rail. */
void sel_uim_layout_compute_tier_panel(sel_uim_layout* l, uint32_t width, uint32_t height, uint32_t tier, uint32_t detail_hidden);
/* I1166b: compute_tier_panel with the Expand Library sidebar of compute_expand. */
void sel_uim_layout_compute_tier_expand(sel_uim_layout* l, uint32_t width, uint32_t height, uint32_t tier, uint32_t detail_hidden, uint32_t expand);
/* I798: tooltip texts both UIs share for the controls that are not table actions: the Now Playing add button and the top bar
 * Hide / Show Now Playing button. */
const char* sel_uim_tip_like(int liked);
const char* sel_uim_tip_np_panel(int hidden);
/* I1248: the tooltip of the close button in the visual layout. */
const char* sel_uim_tip_viz_close(void);
/* I1127c: the note line of the Now Playing panels ("Sample bank not found" when a companion bank of the open remote song was on no mirror), NULL: none. */
const char* sel_uim_np_note(const sel_song_state* song);
/* I710ga6: the button on the note line ("Get File...") while the open song waits for a system file that could not be fetched, else NULL. */
const char* sel_uim_np_note_action(const sel_song_state* song);
/* I710ga6: the text of the system file dialog: the file's label and why the engine gave up (the SYSFILE_FAILED reason code). */
void sel_uim_sysfile_text(const char* label, const char* reason, char* out, size_t cap);
/* I668: the sidebar `side` wide mid-tween; the main region takes the rest. */
void sel_uim_layout_set_side_width(sel_uim_layout* l, uint32_t side);
int sel_uim_layout_check(const sel_uim_layout* l, char* msg, size_t cap);
/* Hit test (DUI-P3-2): the index of the region of the layout tree that holds the point (x, y) in layout units, or -1
 * outside every region. The regions tile the canvas, so a point belongs to at most one. */
int sel_uim_hit(const sel_uim_layout* l, int32_t x, int32_t y);

/* Effects governor (plan DUI-P1-9): what the canvas format can afford. INDEX8 runs no tween, blur or shadow. */
enum { SEL_UIM_FMT_RGBA32 = 0, SEL_UIM_FMT_INDEX8 = 1 };
enum { SEL_UIM_FX_TWEEN = 1, SEL_UIM_FX_BLUR = 2, SEL_UIM_FX_SHADOW = 3 };

typedef struct sel_uim_budget {
    uint32_t format; /* SEL_UIM_FMT_* */
    uint32_t tweens, blur, shadow; /* 1 when the effect may run */
} sel_uim_budget;

/* Budget for a backend format name ("rgba32", "index8"; NULL means rgba32); returns 0 for an unknown name. */
int sel_uim_budget_for(sel_uim_budget* b, const char* format);
/* The format name a backend uses when --format is absent: "index8" for "aga", NULL (rgba32) otherwise (I522). */
const char* sel_uim_default_format(const char* backend);
/* 1 when the effect (SEL_UIM_FX_*) may run. Every effect asks before it starts. */
int sel_uim_budget_allows(const sel_uim_budget* b, uint32_t effect);
/* 1 when tweens may run: the format allows them and the pref ui.desktop.reduce_motion is not set (DUI-P3-5). */
int sel_uim_motion_allowed(const sel_uim_budget* b, int reduce_motion);

SEL_EXTERN_C_END

#endif /* SELECTA_UIMODEL_H */
