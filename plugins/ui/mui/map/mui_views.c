/* MUI view mappings of Phase 4 (plan 2026-10-25-amiga-mui.md): pure C, host tested. */
#include "mui_map.h"

#include <selecta/uimodel/doors.h>
#include <selecta/uimodel/keybind.h>
#include <selecta/uimodel/pages.h>
#include <selecta/uimodel/title.h>
#include <selecta/uimodel/viewcmds.h>

#include <stdio.h>
#include <string.h>

/* MUI-P4-1: what a click on a Home row does. The engine decides (VIEW_ACTIVATE plays a song, opens an album search or
 * opens a composer), so the lines are the same as the desktop shelf tile; the kind only picks the status word. */
mui_home_kind mui_home_kind_of(const sel_view_row* r) {
    if (r == NULL || r->kind != (uint32_t)SEL_ROW_HOME) {
        return MUI_HOME_NONE;
    }
    return r->composer ? MUI_HOME_COMPOSER : r->album ? MUI_HOME_ALBUM : MUI_HOME_SONG;
}

uint32_t mui_home_lines(const sel_view_state* v, uint32_t row, char lines[3][48]) {
    if (v == NULL || row >= v->row_n || mui_home_kind_of(&v->rows[row]) == MUI_HOME_NONE) {
        return 0;
    }
    snprintf(lines[0], 48, "VIEW_CURSOR %u", (unsigned)(v->window_start + row));
    snprintf(lines[1], 48, "VIEW_ACTIVATE");
    snprintf(lines[2], 48, "VIEW_SOURCE home");
    return 3;
}

/* MUI-P4-2: breadcrumb pieces of a browse path, split on "/" and on the AmigaDOS ":" (the volume keeps its colon). */
uint32_t mui_path_crumbs(const char* path, mui_crumb* out, uint32_t cap) {
    uint32_t n = 0;
    const char* p = path != NULL ? path : "";
    const char* start = p;
    for (;; p++) {
        if (*p == ':' || *p == '/' || *p == '\0') {
            size_t len = (size_t)(p - start) + (*p == ':' ? 1u : 0u);
            if (len > 0 && (*p != '/' || p > start)) {
                if (n < cap) {
                    if (len >= sizeof out[n].name) {
                        len = sizeof out[n].name - 1u;
                    }
                    memcpy(out[n].name, start, len);
                    out[n].name[len] = '\0';
                    out[n].end = (uint32_t)(p - path) + (*p == ':' ? 1u : 0u);
                }
                n++;
            }
            start = p + 1;
            if (*p == '\0') {
                break;
            }
        }
    }
    return n;
}

uint32_t mui_state_view_of(uint32_t source) {
    return source == SEL_VIEW_QUEUE ? SEL_UIM_SV_QUEUE : source == SEL_VIEW_QUERY || source == SEL_VIEW_SEARCH ? SEL_UIM_SV_SEARCH
           : source == SEL_VIEW_FOLDERS ? SEL_UIM_SV_PLAYLISTS : SEL_UIM_SV_LIBRARY;
}

int mui_view_is_empty(const sel_view_state* v) {
    uint32_t i;
    if (v == NULL || v->row_count == 0) {
        return 1;
    }
    if (v->source != SEL_VIEW_HOME && v->source != SEL_VIEW_SEARCH) {
        return 0;
    }
    for (i = 0; i < v->row_n; i++) {
        if (v->rows[i].kind != (uint32_t)SEL_ROW_HEADING) {
            return 0;
        }
    }
    return v->row_n == v->row_count;
}

/* MUI-P4-11: one status line, 3 s, errors 6 s; a new message replaces the visible one. */
uint32_t mui_toast_ms(int is_error) {
    return is_error ? 6000u : 3000u;
}

void mui_toast_show(mui_toast* t, const char* text, int is_error, uint32_t now_ms) {
    snprintf(t->text, sizeof t->text, "%s", text != NULL ? text : "");
    t->until_ms = now_ms + mui_toast_ms(is_error);
    t->visible = 1;
    t->shown++;
}

int mui_toast_tick(mui_toast* t, uint32_t now_ms) {
    if (t->visible && (int32_t)(now_ms - t->until_ms) >= 0) {
        t->visible = 0;
        t->text[0] = '\0';
        return 1;
    }
    return 0;
}

/* MUI-P4-14: one help row per action table row, the shared formatter; desktop-only rows (TV mode, I1522-T20b) left out. */
static uint32_t help_action(uint32_t i) {
    uint32_t a, n = sel_uim_action_count();
    for (a = 0; a < n; a++) {
        if (!sel_uim_action_desktop_only(sel_uim_action_at(a)) && i-- == 0u) {
            return a;
        }
    }
    return n;
}

uint32_t mui_help_count(void) {
    uint32_t a, n = sel_uim_action_count(), count = 0;
    for (a = 0; a < n; a++) {
        count += !sel_uim_action_desktop_only(sel_uim_action_at(a));
    }
    return count;
}

void mui_help_row(uint32_t i, char* out, size_t cap) {
    sel_uim_help_row(help_action(i), out, cap);
}

/* MUI-P4-3: a changed search String gadget sends the one LIBRARY_SEARCH line, then selects the result view as the desktop does. */
uint32_t mui_search_lines(const char* text, char lines[3][160]) {
    if (sel_uim_search_line(text, lines[0], 160) == 0) {
        return 0;
    }
    snprintf(lines[1], 160, "VIEW_SOURCE search");
    snprintf(lines[2], 160, "VIEW_STYLE regular");
    return 3;
}

/* I1019g: the online sections. Sent on String acknowledge (Return) only, never per change: the Amiga build has no library job thread,
 * so a fan-out would run every source's network search inline on the engine command path. Returns 1 when `out` holds the line. */
uint32_t mui_search_all_line(const char* text, char* out, size_t cap) {
    return sel_uim_search_all_line(text, out, cap) > 0u ? 1u : 0u;
}

/* MUI-P4-4: the queue verbs take entry ids (the desktop sends the same). */
void mui_queue_line(const char* verb, uint32_t id, uint32_t to_id, char* out, size_t cap) {
    if (strcmp(verb, "move") == 0) {
        snprintf(out, cap, "QUEUE_MOVE %u %u", (unsigned)id, (unsigned)to_id);
    } else if (strcmp(verb, "remove") == 0) {
        snprintf(out, cap, "QUEUE_REMOVE %u", (unsigned)id);
    } else if (strcmp(verb, "clear") == 0) {
        snprintf(out, cap, "QUEUE_CLEAR");
    } else {
        out[0] = '\0';
    }
}

/* MUI-P4-6: the lines the desktop song menu sends per item (desktop_ui.c, the sm_open branch). */
uint32_t mui_song_menu_line(uint32_t item, const char* path, uint32_t qid, uint32_t playlist_id, int on_queue, char* out, size_t cap) {
    char head[40];
    out[0] = '\0';
    switch (item) {
    case 0:
        return mui_path_line("OPEN", path, out, cap);
    case 1:
        return mui_path_line("QUEUE_PLAY_NEXT", path, out, cap);
    case 2:
        return mui_path_line("QUEUE_ADD", path, out, cap);
    case 3:
        if (playlist_id == 0u) {
            return 0;
        }
        snprintf(head, sizeof head, "PLAYLIST_ADD_SONG %u", (unsigned)playlist_id);
        return mui_path_line(head, path, out, cap);
    case 4:
        if (on_queue) {
            return qid != 0u ? (uint32_t)snprintf(out, cap, "QUEUE_REMOVE %u", (unsigned)qid) : 0u;
        }
        return mui_path_line("LIBRARY_REMOVE", path, out, cap);
    default:
        return 0;
    }
}

const char* mui_song_menu_follow(uint32_t item) {
    return item == 0u ? "PLAY" : NULL;
}

uint32_t mui_ctx_kind(uint32_t row_kind) {
    return row_kind == (uint32_t)SEL_ROW_FILE      ? SEL_UIM_CTXK_SONG
           : row_kind == (uint32_t)SEL_ROW_QUEUE   ? SEL_UIM_CTXK_QUEUE
           : row_kind == (uint32_t)SEL_ROW_PLAYLIST ? SEL_UIM_CTXK_PLAYLIST
                                                    : SEL_UIM_CTXK_NONE;
}

/* MUI-P4-5: playlist row actions. Open activates the row the list cursor is on (the list click sets VIEW_CURSOR first). */
uint32_t mui_playlist_line(const char* action, uint32_t id, const char* name, char* out, size_t cap) {
    if (strcmp(action, "open") == 0) {
        snprintf(out, cap, "VIEW_ACTIVATE");
    } else if (strcmp(action, "rename") == 0) {
        snprintf(out, cap, "PLAYLIST_RENAME %u \"%s\"", (unsigned)id, name != NULL ? name : "");
    } else if (strcmp(action, "delete") == 0) {
        snprintf(out, cap, "PLAYLIST_DEL %u", (unsigned)id);
    } else {
        return 0;
    }
    return 1;
}

/* MUI-P4-7: the rating Cycle holds None and 1..5 stars; picking an entry sets that rating. */
void mui_rating_line(uint32_t cycle_index, char* out, size_t cap) {
    snprintf(out, cap, "RATE %u", (unsigned)(cycle_index > 5u ? 5u : cycle_index));
}

uint32_t mui_rate_key_line(uint32_t stars, const char* key, char* out, size_t cap) {
    size_t o;
    int n = snprintf(out, cap, "RATE %u \"", (unsigned)(stars > 5u ? 5u : stars));
    if (n <= 0 || key == NULL || (size_t)n >= cap) {
        return 0u;
    }
    for (o = (size_t)n; *key != '\0'; key++) {
        if (o + 3u >= cap) {
            return 0u; /* a cut key would rate another song */
        }
        if (*key == '"' || *key == '\\') {
            out[o++] = '\\';
        }
        out[o++] = *key;
    }
    out[o++] = '"';
    out[o] = '\0';
    return (uint32_t)o;
}

const char* mui_like_line(void) {
    return "LIKE";
}

/* MUI-P4-8 */
uint32_t mui_np_objects(const char** names, uint32_t cap) {
    static const char* const objs[] = {"artwork", "title", "artist", "album", "lyrics", "upnext"};
    uint32_t i, n = (uint32_t)(sizeof objs / sizeof objs[0]);
    for (i = 0; i < n && i < cap; i++) {
        names[i] = objs[i];
    }
    return n;
}

int32_t mui_lyric_line_of(int32_t lyric_slot) {
    return lyric_slot > 0 ? lyric_slot - 1 : -1;
}

/* MUI-P4-9 */
uint32_t mui_subsong_cycle_line(uint32_t subsong, uint32_t count, char* out, size_t cap) {
    if (count < 2u) {
        return 0;
    }
    /* `subsong` is the Cycle's active entry, 0-based and already advanced by the Cycle itself; the engine's SUBSONG index is 0-based too
     * (the desktop bar sends frame.subsong - 2 / frame.subsong for its 1-based value), so the line carries the entry as it is. Entries
     * past the song's count wrap to the first (I973d: it sent entry + 1, and 1 instead of 0 at the wrap). */
    snprintf(out, cap, "SUBSONG %u", (unsigned)(subsong % count));
    return 1;
}

uint32_t mui_subsong_label(uint32_t subsong, uint32_t count, char* out, size_t cap) {
    return sel_uim_subsong_label((unsigned)subsong, (unsigned)count, out, cap); /* I1464: the shared "Subsong n/m" */
}

uint32_t mui_subsong_step_line(uint32_t subsong, uint32_t count, int dir, char* out, size_t cap) {
    if (count < 2u || subsong < 1u || subsong > count || (dir < 0 && subsong < 2u) || (dir >= 0 && subsong >= count)) {
        return 0;
    }
    snprintf(out, cap, "SUBSONG %u", (unsigned)(dir < 0 ? subsong - 2u : subsong));
    return 1;
}

/* MUI-P4-12 */
void mui_confirm_text(uint32_t kind, const char* title, uint32_t songs, uint32_t playlists, char* out, size_t cap) {
    if (kind == 1u) {
        sel_uim_clear_text(songs, playlists, out, cap);
    } else {
        sel_uim_remove_text(title, out, cap);
    }
}

const char* mui_confirm_line(uint32_t kind) {
    return kind == 1u ? "LIBRARY_CLEAR" : NULL; /* a remove confirm sends LIBRARY_REMOVE with the path the caller holds */
}

/* MUI-P4-13 */
int mui_cmdline_submit(mui_send_fn send, void* ctx, const char* text) {
    return send != NULL && text != NULL && text[0] != '\0' ? send(ctx, text) : 0;
}

/* MUI-P4-16 */
void mui_tracker_cell_text(const sel_rp_cell* cell, char* out, size_t cap) {
    char note[8], ins[8], vol[8], fx[8];
    sel_uim_cell_fields(cell, note, ins, vol, fx);
    snprintf(out, cap, "%s %s %s %s", note, ins, vol, fx);
}

/* MUI-P4-0: sidebar doors. The page name picks the engine line the desktop page switch sends (desk_page_load). */
uint32_t mui_door_count(void) {
    return SEL_UIM_DOOR_COUNT;
}

const char* mui_door_label(uint32_t i) {
    const sel_uim_door* d = sel_uim_door_at(i);
    return d != NULL ? d->label : NULL;
}

/* I615d (design 8.3): the lines the MUI top bar sends. Home is the Home door's line; Browse is what the rich top bar Browse slice
 * sends (desktop_ui.c desk_page_load, PG_BROWSE: the formats and composers catalog and the sources). */
const char* const mui_topbar_browse_lines[MUI_TOPBAR_BROWSE_LINES] = {"FORMATS_SHOW", "COMPOSERS_SHOW", "SOURCES"};

/* I792: one entry per page of the shared page table. The designated initialisers are sized by SEL_UIM_PG_COUNT, so a page added to
 * uimodel/pages.h without an entry here is a zero entry (MUI_PAGE_GAP) and the route loop in mui_contract_test goes red. */
static const mui_page_slot_t g_page_slots[SEL_UIM_PG_COUNT] = {
    [SEL_UIM_PG_HOME] = {MUI_PAGE_MAIN_VIEW, NULL},
    [SEL_UIM_PG_SEARCH] = {MUI_PAGE_MAIN_VIEW, NULL},
    [SEL_UIM_PG_FOLDERS] = {MUI_PAGE_MAIN_VIEW, NULL},
    [SEL_UIM_PG_PLAYLISTS] = {MUI_PAGE_MAIN_VIEW, NULL},
    [SEL_UIM_PG_QUEUE] = {MUI_PAGE_MAIN_VIEW, NULL},
    [SEL_UIM_PG_NOWPLAYING] = {MUI_PAGE_GROUP, NULL},
    [SEL_UIM_PG_SONGS] = {MUI_PAGE_EXEMPT, "the MUI main list shows the songs of whatever source is open; no separate Songs page (drift doc section 5)"},
    [SEL_UIM_PG_SONGINFO] = {MUI_PAGE_GROUP, NULL},
    [SEL_UIM_PG_VIZ] = {MUI_PAGE_MAIN_VIEW, NULL},     /* I735: the main-area Visualizer pane (mui_pane_open), reached by the @viz key and the View menu */
    [SEL_UIM_PG_TRACKER] = {MUI_PAGE_MAIN_VIEW, NULL}, /* I735: the main-area Pattern pane, @pattern */
    [SEL_UIM_PG_SHELF] = {MUI_PAGE_MAIN_VIEW, NULL}, /* I1172: Show all keeps the Home source; mui_home_fill shows the one chosen shelf in full (mui_route_on_shelf) */
    [SEL_UIM_PG_BROWSE] = {MUI_PAGE_MAIN_VIEW, NULL}, /* the top bar Browse button sends mui_topbar_browse_lines */
    [SEL_UIM_PG_COLLECTION] = {MUI_PAGE_MAIN_VIEW, NULL}, /* I1172: album, artist, composer and playlist pages: COLLECTION_OPEN + the collection page group (mui_route_sync) */
    [SEL_UIM_PG_SETTINGS] = {MUI_PAGE_EXEMPT, "MUI opens Settings as its own window (mui_settings_open, MUI-P4-10) on the shared pref rows, not as a main-area page (I799a added the page)"},
    [SEL_UIM_PG_TV] = {MUI_PAGE_EXEMPT, "the TV page is a second full-screen window of the Mac app (I1390b3); MUI has one screen, no TV output"}};

const mui_page_slot_t* mui_page_slot(uint32_t page) {
    return page < (uint32_t)SEL_UIM_PG_COUNT ? &g_page_slots[page] : (const mui_page_slot_t*)0;
}

const char* mui_door_line(uint32_t i) {
    const sel_uim_door* d = sel_uim_door_at(i); /* I791: the line lives in the shared door table, so a page rename cannot orphan it */
    return d != NULL ? d->line : NULL;
}

/* I735: the main-area panes. The Mac UI opens PG_VIZ and PG_TRACKER from the text UI page keys (txt_bindings default "v" -> @viz,
 * "t" -> @pattern; desktop_ui.c k_page_keys). The MUI opens the same pages from the same keys, as View menu shortcuts and through
 * mui_pane_key, in the main slot (so at every width: the detail slot is hidden under 1100 px). */
static const struct {
    uint32_t page;
    const char* action;
    const char* title;
} k_panes[MUI_PANE_COUNT] = {{SEL_UIM_PG_HOME, NULL, "List"},
                             {SEL_UIM_PG_VIZ, "@viz", "Visualizer Page"},
                             {SEL_UIM_PG_TRACKER, "@pattern", "Pattern Page"},
                             {SEL_UIM_PG_NOWPLAYING, NULL, "Now Playing Page"}}; /* I960: no key (the Mac has none; `n` is next) */

uint32_t mui_pane_of_page(uint32_t page) {
    uint32_t p;
    for (p = 1; p < MUI_PANE_COUNT; p++) {
        if (k_panes[p].page == page) {
            return p;
        }
    }
    return MUI_PANE_LIST;
}

uint32_t mui_pane_page(uint32_t pane) {
    return pane < MUI_PANE_COUNT ? k_panes[pane].page : (uint32_t)SEL_UIM_PG_HOME;
}

uint32_t mui_pane_of_action(const char* act) {
    uint32_t p;
    for (p = 1; act != NULL && p < MUI_PANE_COUNT; p++) {
        if (k_panes[p].action != NULL && strcmp(k_panes[p].action, act) == 0) {
            return p;
        }
    }
    return MUI_PANE_COUNT;
}

const char* mui_pane_title(uint32_t pane) {
    return pane > MUI_PANE_LIST && pane < MUI_PANE_COUNT ? k_panes[pane].title : NULL;
}

char mui_pane_shortcut(uint32_t pane) {
    txt_bindings def;
    char key[24];
    if (pane == MUI_PANE_LIST || pane >= MUI_PANE_COUNT || k_panes[pane].action == NULL) {
        return '\0';
    }
    txt_bindings_default(&def);
    return txt_bindings_key_for(&def, k_panes[pane].action, key, sizeof key) != NULL && key[1] == '\0' ? key[0] : '\0';
}

uint32_t mui_pane_open(mui_mainpane* mp, uint32_t page) {
    uint32_t pane = mui_pane_of_page(page);
    if (mp == NULL) {
        return MUI_PANE_LIST;
    }
    mp->pane = pane;
    mp->opens[pane]++;
    return pane;
}

uint32_t mui_pane_key(mui_mainpane* mp, uint32_t code, uint32_t mods) {
    txt_bindings def;
    const char* act;
    uint32_t pane;
    txt_bindings_default(&def);
    act = txt_bindings_lookup(&def, TXT_CTX_LIST, code, mods);
    pane = mui_pane_of_action(act);
    if (pane == MUI_PANE_COUNT) {
        return MUI_PANE_COUNT;
    }
    return mui_pane_open(mp, k_panes[pane].page);
}

uint32_t mui_door_detail_tab(uint32_t door, uint32_t* tab) {
    const sel_uim_door* d = sel_uim_door_at(door);
    uint32_t pg;
    if (tab != NULL) {
        *tab = 0u;
    }
    if (d == NULL || d->line != NULL) {
        return 0u;
    }
    pg = sel_uim_page_by_name(d->page);
    if (pg == (uint32_t)SEL_UIM_PG_NOWPLAYING) {
        return 1u;
    }
    if (pg == (uint32_t)SEL_UIM_PG_SONGINFO) {
        if (tab != NULL) {
            *tab = 1u;
        }
        return 1u;
    }
    return 0u;
}

uint32_t mui_door_pane(uint32_t door, uint32_t np_page, uint32_t* tab) {
    if (tab != NULL) {
        *tab = 0u;
    }
    return np_page && mui_door_detail_tab(door, tab) ? MUI_PANE_NOWPLAYING : MUI_PANE_COUNT;
}

/* I670: see mui_map.h. */
static uint32_t g_libfilter_presses;

uint32_t mui_libfilter_press(uint32_t filter, int dir, sel_engine* e, sel_engine_library_item* out, uint32_t max, uint32_t* rows, char* label,
                             uint32_t cap) {
    g_libfilter_presses++;
    return mui_libfilter_set(sel_uim_lfilter_single_step(filter, dir), e, out, max, rows, label, cap);
}

uint32_t mui_libfilter_set(uint32_t filter, sel_engine* e, sel_engine_library_item* out, uint32_t max, uint32_t* rows, char* label, uint32_t cap) {
    const char* name;
    uint32_t n;
    n = sel_uim_lfilter_pass(e, filter, out, max, NULL);
    if (rows != NULL) {
        *rows = n;
    }
    name = sel_uim_lfilter_label(filter);
    if (label != NULL && cap > 0u) {
        snprintf(label, cap, "%s", name != NULL ? name : "");
    }
    return filter;
}

uint32_t mui_libfilter_presses(void) { return g_libfilter_presses; }
