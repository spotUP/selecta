/* The Your Library kind filter: see include/selecta/uimodel/libfilter.h (I669, I670). */
#include <selecta/uimodel/libfilter.h>
#include <selecta/library_item.h>

static const char* const k_lfilter_label[SEL_UIM_LFILTERS] = {"All", "Playlists", "Albums", "Artists", "Sources", "Local Files", "Formats", "Radio", "Genres"};
/* I678b: the kind mask each chip hands the library call (design 2026-10-29 section 4); index 0 is All. */
static const uint32_t k_lfilter_mask[SEL_UIM_LFILTERS] = {
    SEL_LIB_ITEM_ALL,
    SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_PLAYLIST),
    SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_ALBUM),
    SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_ARTIST) | SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_COMPOSER), /* I1395: Artists and Composers are one chip */
    SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_SOURCE),
    SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_LOCAL),
    SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_FORMAT), /* I1394 */
    SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_RADIO),  /* RADIO-CHIP-D4F7 */
    SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_GENRE)}; /* I1392e: appended last so older filter indexes keep their meaning */

static uint32_t g_passes;

const char* sel_uim_lfilter_label(uint32_t filter) { return filter < SEL_UIM_LFILTERS ? k_lfilter_label[filter] : NULL; }

uint32_t sel_uim_lfilter_mask(uint32_t filter) { return filter < SEL_UIM_LFILTERS ? k_lfilter_mask[filter] : SEL_LIB_ITEM_ALL; }

const char* sel_uim_lfilter_page(uint32_t filter, const char** name) {
    int radio = filter < SEL_UIM_LFILTERS && k_lfilter_mask[filter] == SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_RADIO);
    if (name != NULL) *name = radio ? "Radio Browser" : NULL;
    return radio ? "radiobrowser" : NULL; /* keep in step with PART_RADIO in src/library/db/items.c */
}

uint32_t sel_uim_lfilter_step(uint32_t filter, int dir) {
    if (filter >= SEL_UIM_LFILTERS) {
        filter = SEL_UIM_LFILTERS - 1u;
    }
    if (dir < 0 && filter > 0u) {
        return filter - 1u;
    }
    if (dir > 0 && filter + 1u < SEL_UIM_LFILTERS) {
        return filter + 1u;
    }
    return filter;
}

uint32_t sel_uim_lfilter_pass(sel_engine* e, uint32_t filter, sel_engine_library_item* out, uint32_t max, uint32_t* total) {
    g_passes++;
    if (e == NULL) {
        if (total != NULL) {
            *total = 0u;
        }
        return 0u;
    }
    return sel_engine_library_items(e, sel_uim_lfilter_mask(filter), 0u, out, max, total);
}

uint32_t sel_uim_lfilter_passes(void) { return g_passes; }

int32_t sel_uim_lfilter_chips_total(const int32_t* widths, uint32_t n, int32_t gap) {
    int32_t t = 0;
    uint32_t k;
    for (k = 0; k < n; k++) {
        t += widths[k] + (k != 0u ? gap : 0);
    }
    return t;
}

void sel_uim_chips_place(const int32_t* w, uint32_t n, int32_t gap, int32_t band, uint32_t k, int32_t* x, int32_t* row) {
    uint32_t i;
    int32_t cx = 0, r = 0;
    for (i = 0; i < n && i <= k; i++) {
        if (cx > 0 && cx + w[i] > band) {
            cx = 0;
            r++;
        }
        if (i == k) {
            break;
        }
        cx += w[i] + gap;
    }
    *x = cx;
    *row = r;
}

int32_t sel_uim_chips_flow(const int32_t* w, uint32_t n, int32_t gap, int32_t band, int32_t* x, int32_t* row) {
    uint32_t k;
    for (k = 0; k < n; k++) {
        sel_uim_chips_place(w, n, gap, band, k, &x[k], &row[k]);
    }
    return n == 0u ? 0 : row[n - 1u] + 1;
}

int sel_uim_lfilter_chips_single(int bitmap, int32_t total, int32_t band) { return bitmap || total > band; }

uint32_t sel_uim_lfilter_chips_first_max(const int32_t* widths, uint32_t n, int32_t gap, int32_t band) {
    uint32_t first;
    for (first = 0; first + 1u < n; first++) {
        if (sel_uim_lfilter_chips_total(widths + first, n - first, gap) <= band) {
            return first;
        }
    }
    return n != 0u ? n - 1u : 0u;
}

int sel_uim_viz_tabs_fit(const int32_t* label_w, uint32_t n, int32_t gap, int32_t avail) {
    return n != 0u && sel_uim_lfilter_chips_total(label_w, n, gap) <= avail;
}

/* I831: the left button of the label control is the x (clear to All) once a filter is in force, else Previous (which stops at All). */
int sel_uim_lfilter_left_clears(uint32_t filter) { return filter != 0u; }

const char* sel_uim_lfilter_left_name(uint32_t filter) { return sel_uim_lfilter_left_clears(filter) ? "Clear Filter" : "Previous Filter"; }

uint32_t sel_uim_lfilter_single_step(uint32_t filter, int dir) { return dir < 0 ? 0u : sel_uim_lfilter_step(filter, dir); }
