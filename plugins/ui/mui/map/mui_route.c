/* I794: MUI route handler, see mui_route.h. */
#include "mui_route.h"

#include "mui_map.h"

#include <selecta/library_item.h>

#include <selecta/uimodel/doors.h>
#include <stdio.h>
#include <string.h>

void mui_route_init(mui_route* r) {
    memset(r, 0, sizeof *r);
    sel_route_hist_init(&r->rh);
}

void mui_route_set_leave(mui_route* r, mui_route_leave_fn fn, void* ctx) {
    r->leave_fn = fn;
    r->leave_ctx = ctx;
}

int mui_route_take_scroll(mui_route* r, int32_t* scroll) {
    if (!r->restore_pending) {
        return 0;
    }
    r->restore_pending = 0u;
    *scroll = r->restore_scroll;
    return 1;
}

uint32_t mui_col_play_line(const sel_collection_page* pg, uint32_t picked, char* out, size_t cap) {
    uint32_t pos = picked;
    if (pg == NULL || picked >= pg->songs) {
        return 0u;
    }
    if (pg->order != NULL) {
        for (pos = 0u; pos < pg->shown && pg->order[pos] != picked; pos++) {
        }
        if (pos >= pg->shown) {
            return 0u; /* filtered out of the shown order */
        }
    }
    return (uint32_t)sel_uim_context_line((uint32_t)SEL_UIM_LIST_COLLECTION, 0u, pg->serial, pos, pg->title, out, cap);
}

uint32_t mui_col_shown(const sel_collection_page* pg) {
    return pg == NULL ? 0u : pg->order != NULL ? pg->shown : pg->songs;
}

uint32_t mui_col_stored(const sel_collection_page* pg, uint32_t row) {
    if (pg == NULL || row >= mui_col_shown(pg)) {
        return UINT32_MAX;
    }
    return pg->order != NULL ? pg->order[row] : row;
}

const char* mui_col_path(const sel_collection_page* pg, uint32_t stored) {
    const char* r;
    uint32_t i;
    if (pg == NULL || pg->rows == NULL || stored >= pg->songs) {
        return NULL;
    }
    for (r = pg->rows, i = 0; i < stored && *r != '\0'; i++) {
        r += strlen(r) + 1u;
        r += strlen(r) + 1u;
    }
    return r;
}

void mui_col_stars_text(uint32_t stars, char* out, size_t cap) {
    uint32_t k;
    if (out == NULL || cap == 0u) {
        return;
    }
    out[0] = '\0';
    if (cap < 6u) {
        return;
    }
    for (k = 0; k < 5u; k++) {
        out[k] = k < stars ? '*' : '.';
    }
    out[5] = '\0';
}

uint32_t mui_col_sort_next(uint32_t sort) {
    return sort == (uint32_t)SEL_COLL_SORT_CUSTOM ? (uint32_t)SEL_COLL_SORT_TITLE
           : sort == (uint32_t)SEL_COLL_SORT_TITLE ? (uint32_t)SEL_COLL_SORT_RATING
                                                    : (uint32_t)SEL_COLL_SORT_CUSTOM;
}

const char* mui_col_sort_label(uint32_t sort) {
    return sort == (uint32_t)SEL_COLL_SORT_TITLE ? "Sort: Title" : sort == (uint32_t)SEL_COLL_SORT_RATING ? "Sort: Rating" : "Sort: Custom Order";
}

int mui_col_view_shown(const sel_collection_page* pg, uint32_t drill_n) {
    return pg != NULL && pg->songs > 0u && pg->kind != (uint32_t)SEL_LIB_ITEM_SOURCE && drill_n == 0u;
}

uint32_t mui_col_view_from_slot(uint32_t slot) {
    return slot == 2u ? 0u : slot + 1u;
}

uint32_t mui_col_view_line(const char* filter, uint32_t sort, char* out, size_t cap) {
    int n = snprintf(out, cap, "COLLECTION_VIEW \"%s\" %u%s", filter != NULL ? filter : "", (unsigned)sort,
                     sort == (uint32_t)SEL_COLL_SORT_RATING ? " 1" : "");
    return n > 0 && (size_t)n < cap ? (uint32_t)n : 0u;
}

static void seed_home(mui_route* r) {
    sel_route_entry cur;
    memset(&cur, 0, sizeof cur);
    cur.page = (uint32_t)SEL_ROUTE_PAGE_HOME;
    sel_route_hist_seed(&r->rh, &cur); /* the window opens on Home */
}

/* desk_rt_leave: the leaving page keeps its scroll in the history entry, the Search page also its facet. */
static void leave(mui_route* r) {
    mui_route_leave_info in;
    const sel_route_entry* cur = mui_route_cur(r);
    memset(&in, 0, sizeof in);
    if (r->leave_fn == NULL || cur == NULL) {
        return;
    }
    r->leave_fn(r->leave_ctx, &in);
    if (cur->page == (uint32_t)SEL_ROUTE_PAGE_COLLECTION) {
        sel_route_hist_scroll(&r->rh, in.scroll);
    } else if (cur->page == (uint32_t)SEL_ROUTE_PAGE_SEARCH) {
        sel_route_hist_keep(&r->rh, cur->name, cur->sub, in.facet);
    }
}

/* The lines that make the page of entry `e` (desk_page_load, desk_route_enter, col_kind_open). `restore` marks Back and Forward: the
 * collection is rebuilt without touching Recents. */
static void enter(mui_route* r, const sel_route_entry* e, int restore, mui_route_send_fn send, void* ctx) {
    char line[512];
    r->entered++;
    if (e->page == (uint32_t)SEL_ROUTE_PAGE_HOME || e->page == (uint32_t)SEL_ROUTE_PAGE_SHELF) { /* the Shelf page reads the Home source too */
        send(ctx, "VIEW_SOURCE home");
    } else if (e->page == (uint32_t)SEL_ROUTE_PAGE_SEARCH) {
        send(ctx, "VIEW_SOURCE search");
    } else if (e->page == (uint32_t)SEL_ROUTE_PAGE_COLLECTION) {
        char head[40];
        if (e->key[0] == '\0') {
            return;
        }
        snprintf(head, sizeof head, "COLLECTION_OPEN %u", (unsigned)e->kind);
        if (mui_path_line(head, e->key, line, sizeof line) != 0u) {
            if (restore) {
                size_t n = strlen(line);
                snprintf(line + n, sizeof line - n, " 1");
            }
            send(ctx, line);
        }
    } else if (e->page >= (uint32_t)SEL_ROUTE_PAGE_OTHER_BASE) { /* a door page: key holds its lines, ';' apart */
        const char* p = e->key;
        while (*p != '\0') {
            const char* semi = strchr(p, ';');
            size_t n = semi != NULL ? (size_t)(semi - p) : strlen(p);
            if (n > 0u && n < sizeof line) {
                memcpy(line, p, n);
                line[n] = '\0';
                send(ctx, line);
            }
            p += n + (semi != NULL ? 1u : 0u);
        }
    }
}

int mui_route_click(mui_route* r, sel_route_target target, uint32_t item_kind, uint32_t id, const char* key, const char* name, const char* sub,
                    mui_route_send_fn send, void* ctx) {
    sel_route_entry e;
    seed_home(r);
    if (!sel_route_go(&r->rh, target, item_kind, id, key != NULL ? key : "", name != NULL ? name : "", sub != NULL ? sub : "", &e)) {
        return 0;
    }
    leave(r);
    sel_route_hist_push(&r->rh, &e);
    r->restore_pending = 0u;
    enter(r, &e, 0, send, ctx);
    return 1;
}

int mui_route_door(mui_route* r, uint32_t door, const char* lines, mui_route_send_fn send, void* ctx) {
    sel_route_target t = door == 0u ? SEL_ROUTE_DOOR_HOME : SEL_ROUTE_DOOR_PAGE;
    return mui_route_click(r, t, door, 0u, lines, "", "", send, ctx);
}

int mui_route_walk(mui_route* r, int dir, mui_route_send_fn send, void* ctx) {
    const sel_route_entry* w;
    sel_route_entry e;
    seed_home(r);
    if (!sel_route_hist_can(&r->rh, dir)) {
        return 0;
    }
    leave(r);
    w = sel_route_hist_walk(&r->rh, dir);
    e = *w;
    r->restore_scroll = e.page == (uint32_t)SEL_ROUTE_PAGE_COLLECTION ? e.scroll : 0;
    r->restore_pending = r->restore_scroll > 0 ? 1u : 0u;
    enter(r, &e, 1, send, ctx);
    return 1;
}

static uint32_t g_lit_calls;

uint32_t mui_route_lit_calls(void) { return g_lit_calls; }

int mui_route_lit_door(const mui_route* r) {
    const sel_route_entry* e = mui_route_cur(r);
    g_lit_calls++;
    if (e == NULL || e->page == (uint32_t)SEL_ROUTE_PAGE_HOME) { /* nothing entered yet: the window opens on Home */
        return 0;
    }
    if (e->page >= (uint32_t)SEL_ROUTE_PAGE_OTHER_BASE && e->page < (uint32_t)SEL_ROUTE_PAGE_OTHER_BASE + SEL_UIM_DOOR_COUNT) {
        return (int)(e->page - (uint32_t)SEL_ROUTE_PAGE_OTHER_BASE);
    }
    return -1;
}

int mui_route_can(const mui_route* r, int dir) { return sel_route_hist_can(&r->rh, dir); }

const sel_route_entry* mui_route_cur(const mui_route* r) { return r->rh.n > 0u && r->rh.pos < r->rh.n ? &r->rh.e[r->rh.pos] : NULL; }

int mui_route_on_collection(const mui_route* r) {
    const sel_route_entry* e = mui_route_cur(r);
    return e != NULL && e->page == (uint32_t)SEL_ROUTE_PAGE_COLLECTION; /* I1172: a playlist page too (its key is the playlist id, design 11.6) */
}

int mui_route_on_shelf(const mui_route* r) {
    const sel_route_entry* e = mui_route_cur(r);
    return e != NULL && e->page == (uint32_t)SEL_ROUTE_PAGE_SHELF;
}

void mui_route_title(const mui_route* r, char* out, size_t cap) {
    const sel_route_entry* e = mui_route_cur(r);
    if (e == NULL) {
        snprintf(out, cap, " ");
    } else if (e->page == (uint32_t)SEL_ROUTE_PAGE_SHELF) {
        snprintf(out, cap, "Shelf %u", (unsigned)e->id);
    } else {
        snprintf(out, cap, "%s", e->name[0] != '\0' ? e->name : e->key);
    }
}

/* I966: see mui_route.h. */
static uint32_t g_flag_writes, g_flag_skips;

int mui_flag_commit(mui_flag* f, int value) {
    uint8_t v = value != 0 ? 1u : 0u;
    if (f->known != 0u && f->value == v) {
        g_flag_skips++;
        return 0;
    }
    f->known = 1u;
    f->value = v;
    g_flag_writes++;
    return 1;
}

uint32_t mui_flag_writes(void) {
    return g_flag_writes;
}

uint32_t mui_flag_skips(void) {
    return g_flag_skips;
}
