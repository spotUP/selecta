/* Amiga MUI UI plugin: descriptor and hooks (plan 2026-10-25-amiga-mui.md MUI-P1-2). Same shape as the text and
 * desktop UI plugins. The MUI calls (MUI-P1-3) compile only on the Amiga with the MUI 3.8 headers; on the host this
 * file builds for the descriptor test and open always refuses. */
#include <selecta/engine.h>
#include <selecta/plugin.h>
#include <selecta/ui.h>
#include <selecta/uimodel.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <selecta/platform.h>

#include "map/mui_map.h"
#include "map/mui_grid_art.h"
#include "map/mui_theme.h"
#include "map/mui_fontprobe.h"
#include "map/mui_pens.h"
#include "map/mui_iconmap.h"
#include "map/mui_icons.h"
#include "map/mui_route.h"
#include <selecta/jam.h> /* I1544f: jam session, guests, "Added by" (the Mac panel reads the same) */
#include <selecta/uimodel/about.h>
#include <selecta/uimodel/nppanel.h>
#include <selecta/uimodel/doors.h>
#include <selecta/uimodel/siinfo.h>
#include <selecta/uimodel/support.h>
#include <selecta/uimodel/drill.h>
#include <selecta/uimodel/failtext.h>
#include <selecta/uimodel/signup.h>
#include <selecta/uimodel/libfilter.h>
#include <selecta/uimodel/open_progress.h>
#include <selecta/uimodel/briefs.h>
#include <selecta/uimodel/title.h>
#include <selecta/uimodel/pages.h>
#include <selecta/uimodel/csdb.h>
#include <selecta/uimodel/theme.h>
#include <selecta/uimodel/viewcmds.h>
#include <selecta/tags.h>
#include <selecta/library_item.h>

#if defined(__amigaos__) || defined(AMIGA)
#define MUI_ABOUT_MAX 12 /* I1440q: header rows of a composer page (the Mac ABOUT_MAX) */
#define SEL_MUI_NATIVE 1
#include <exec/types.h>
#include <libraries/mui.h>
#include <clib/muimaster_protos.h>
#include <clib/alib_protos.h>
#include <proto/dos.h>
#include <devices/clipboard.h>
#include <devices/timer.h>
#include <dos/dos.h>
#include <workbench/startup.h>
#include <workbench/workbench.h>
#include <utility/hooks.h>
#include <proto/exec.h>
#include <proto/intuition.h>
/* I1473h: asl.library base renamed like DiskfontBase below, else libnix opens it at program start and the vamos
 * text UI runs exit 20 "asl.library failed to load". Opened only around the Add Folder requester. */
#define AslBase sel_mui_AslBase
#include <libraries/asl.h>
#include <proto/asl.h>
#include "mui_gfxbase.h"
#include <graphics/displayinfo.h>
#include <graphics/view.h>
#include <intuition/screens.h>
#include <proto/muimaster.h>
/* I972: diskfont.library loads the screen font; the base is renamed for the same reason as GfxBase (mui_gfxbase.h, I719):
 * libnix would open it at program start in selecta-cli too. Opened and closed around the own screen only. */
#define DiskfontBase sel_mui_DiskfontBase
#include <graphics/text.h>
#include <proto/diskfont.h>
struct Library* DiskfontBase;
struct Library* MUIMasterBase;
struct Library* AslBase; /* I1473h: open only around the Add Folder requester */
/* I719: graphics.library, opened by mui_open (see mui_gfxbase.h); the base symbol is renamed so libnix does not
 * auto-open it at program start. */
struct GfxBase* GfxBase;

static void mui_libs_close(void) {
    if (GfxBase != NULL) {
        CloseLibrary((struct Library*)GfxBase);
        GfxBase = NULL;
    }
    if (MUIMasterBase != NULL) {
        CloseLibrary(MUIMasterBase);
        MUIMasterBase = NULL;
    }
}
#include "mui_aawrap.h"
#define MUI_SRC_CHIPS 6 /* I1456: From source chips (design D4) */
#define MUI_SRC_LINES 3 /* I1463c: the From chips wrap onto more lines (the Mac flow); each line holds a twin of every chip. 3: two ~130 px chips fit any pane past ~270 px, so 6 chips never need a 4th */
#include "mui_text.h"
#include "mui_aatip.h"
#include "map/mui_aa.h"
#include "map/mui_log.h"
#include "mui_canvas_class.h"
#include "mui_cover_image.h"
#include "mui_vizarea_class.h"
#include <selecta/gui/gui_draw.h>
#include "mui_listview_class.h"
#include "mui_keys_class.h"
#include "mui_qrarea_class.h"
#include "mui_scrollgroup_class.h"
#include <selecta/uimodel/viewcmds.h>
#define SEL_MAKE_ID(a, b, c, d) (((ULONG)(a) << 24) | ((ULONG)(b) << 16) | ((ULONG)(c) << 8) | (ULONG)(d))

/* The SDK's sfdc inline MUI_NewObject is a function-like macro; the SDK's ApplicationObject/End idiom nests object-like
 * macros that end in an open call, which a function-like macro cannot span. So the varargs MUI_NewObject comes from
 * the toolchain's libmui.a (clib prototype, out-of-line stub that hands the caller's stacked tags to MUI_NewObjectA).
 * A local static varargs wrapper reading &tag1 is wrong: at -O3 gcc inlines it, &tag1 then points at a lone copy of
 * the first tag, the rest of the list is stack garbage, and the Window object never opens (I508). */
#undef MUI_NewObject
#endif
#include "boingcast/boingcast.h" /* outside the Amiga block: mui_state holds a bc_follow on every target (host stubs in boingcast.c) */

/* MUI-P1-4: a distinct error on stderr (the shell keeps the text UI) and, on the Amiga, an EasyRequest. */
static void mui_report(mui_fail why, const char* detail);
/* The view styles this UI offers: the View > Style menu, the SEL_UI_VIEW_STYLES tag and the style chooser read this one value (I1473g8b4
 * widens it for Cover Flow). */
static int g_screen_rtg; /* defined here so the style mask can read it; see I684b below */
static uint32_t mui_view_style_mask(void) { return mui_style_mask(g_screen_rtg); }

#ifdef SEL_MUI_NATIVE
static void mui_requester(const char* text); /* I1352b */
#endif

#define MUI_HELP_MAX 160 /* MUI-P4-14: most help rows shown (one per action table row) */
#define MUI_STATS_MAX 24u /* rows of the Statistics window; the engine's stats buffer holds far fewer */
#define CTL_JAM_TOGGLE 0x281EL /* I1544f: the Queue scope row Start Jam / End Jam button */
#define CTL_JAM_END 0x281FL    /* the Jam window's End Jam button */
#define CTL_JAM_KICK_BASE 0x2820L /* the Jam window's Kick buttons, CTL_JAM_KICK_BASE + guest row (MUI_JAM_ROWS) */
#define CTL_STATS_MORE 0x280AL /* I1181: the Statistics window's More / Less button */
#define CTL_SUPPORT_GET 0x281BL /* I1223f: the Download Support Files button of Settings */
#define CTL_PI_FIND 0x281CL     /* I1530c: the Find Raspberry Pi Helper button of Settings */
#define CTL_OFFER_NOTNOW 0x280BL /* I1182: the first-start sync offer, Not now */
#define CTL_OFFER_SYNC 0x280CL   /* its Sync now button */
#define CTL_OFFER_NEVER 0x280DL  /* I1308c: its Never button */
#define CTL_OFFER_ROW 0x2C00L    /* its per-source checks, CTL_OFFER_ROW + k (I1362: was 0x2900 = CTL_SIDE_BASE, so the offer branch swallowed the Your Library + and > presses; keep every base 0x100 apart) */
#define MUI_GRID_ART_SLOTS 24 /* I1473g6: grid covers kept decoded */
#define SEL_VIEW_WINDOW_DEFAULT_ROWS 20u /* the engine's default VIEW_WINDOW, restored on leaving Grid */
#define MUI_ROWS_MAX 64 /* most rows one window of the list holds (MUI-P3-1: only the engine window is inserted) */

/* One List entry. The title text comes first so that anything reading an entry as a string (the rig's gadget list) sees it. */
typedef struct mui_cells {
    char title[MUI_LIST_TEXT];
    char artist[64];
    mui_row_extra extra; /* album, length, format */
} mui_cells;

/* MUI-P4: the tool row gadgets and their counters in the ui_p4 sentinel. */
#define MUI_CRUMB_MAX 6u
enum { P4_SEARCH, P4_CMD, P4_LIKE, P4_RATING, P4_SUBSONG, P4_QREMOVE, P4_QCLEAR, P4_QUP, P4_QDOWN, P4_POPEN, P4_PRENAME, P4_PDELETE,
       P4_CLEARLIB, P4_PNEW, P4_HELP, P4_HOME, P4_TOAST, P4_CRUMB, P4_STATE, P4_SETTINGS, P4_SONGMENU, P4_NP, P4_SONGINFO, P4_PREF, P4_TRACKER,
       P4_VIZPICK, P4_VIZFRAMES, P4_DBLRACE, P4_NPPAGE, P4_PFOLDER, P4_SIWRONG, P4_SISKIP, P4_SINOTE, P4_SEARCHLIVE, P4_COUNT };
static const char* const p4_name[P4_COUNT] = {"search", "cmd", "like", "rating", "subsong", "qremove", "qclear", "qup", "qdown",
                                              "popen", "prename", "pdelete", "clearlib", "pnew", "help", "home", "toast", "crumb", "state", "settings",
                                              "songmenu", "np", "songinfo", "pref", "tracker", "vizpick", "vizframes", "dbl_race_injected", "nppage", "pfolder", "siwrong", "siskip", "sinote", "searchlive"};
#define MUI_PREF_MAX SEL_UIM_PREF_ROWS_MAX /* MUI-P4-10: Settings row capacity; the table is checked against it at compile time (MPS-1b) */
#define MUI_INFO_MAX 112u /* MUI-P4-9: most song info rows */
#define MUI_TRK_ROWS 16u   /* MUI-P4-16: pattern rows shown */
#define MUI_OFF_ROWS 6u    /* I1313d: most "Players Turned Off" rows */
#define MUI_TRK_CHANNELS 4u /* MUI-P4-16: channel columns shown */

typedef struct mui_shelf_ctx { /* I795: the row callback of a shelf list finds its mui_state and slot here */
    struct mui_state* s;
    uint32_t slot;
} mui_shelf_ctx;

/* I798 (O3): one persistent ShortHelp buffer per tipped control. */
enum { MUI_TS_BTN = 0, MUI_TS_DOOR = MUI_BTN_COUNT, MUI_TS_LIKE = MUI_TS_DOOR + MUI_SIDEBAR_DOORS, MUI_TS_NP, MUI_TS_SEARCH, MUI_TS_CMD, MUI_TS_PAL, MUI_TS_SEEK, MUI_TS_VOL, MUI_TS_COUNT };

#define MUI_JAM_ROWS 6 /* guests listed in the Jam window, as the Mac panel */

typedef struct mui_state {
    uint32_t opens; /* ui_open_mui sentinel (MUI-P1-5): windows opened */
    uint32_t wake_mask; /* engine wake signal (MUI-P1-7), 0 where there is none */
    uint32_t menu_sends; /* menu items that sent their action line to the engine (MUI-P2-4) */
    sel_engine* engine;
    uint32_t transport_hits; /* transport buttons and sliders that sent their line (MUI-P2-5): stat transport_hits */
    uint32_t row_plays;      /* list rows activated by double click (MUI-P3-1): stat row_plays */
    int dbl_race;            /* I724: ENV:Selecta/MUIDblRace was set at open: every double click first gets a forced list refresh (rig knob) */
    uint32_t drops;          /* AppWindow arguments sent to the engine (MUI-P5-6): stat drops */
    sel_tag stats[9];
    char slide_stat[64];     /* I1454c: cover_slide stat value (of, frame, switches), filled by mui_cover_tick */
    char p4_stat[480];       /* MUI-P4: the sentinel printed as ui_p4: how often each P4 gadget sent its line */
    uint32_t p4[P4_COUNT];
    sel_uim uim;             /* the frame model the controls are driven from (MUI-P2-6) */
    char list_stat[768];     /* the list sentinel printed as ui_list: back end, style, columns, rows (native List only) */
#ifdef SEL_MUI_NATIVE
    Object* app;
    struct MsgPort* tport;          /* timer.device reply port: bounds the native wait by timeout_ms */
    struct timerequest* treq;       /* NULL when timer.device failed: the wait then falls back to Delay(1) */
    Object* win;
    Object* root;                   /* window contents: its MUIA_Width drives the breakpoint (MUI-P2-2) */
    Object* slot[MUI_SLOT_COUNT];   /* the five layout regions and the top bar, created once, shown or hidden */
    Object* balance[2];             /* sidebar|main and main|detail */
    Object* close_spacer;           /* I1370: the Close row's spacer, shown while the top bar beside the button is hidden or empty */
    uint32_t open_layout_w; /* I973h: layout width of the ladder step that opened the window (cap for the resize check) */
    mui_layout_map_t lay;
    Object* canvas;                 /* MUI-P5-1 Selecta_Canvas, NULL when MUI refused the class */
    Object* btn[MUI_BTN_COUNT];     /* MUI-P2-5 transport buttons */
    const char* btn_label[MUI_BTN_COUNT];
    Object* seek;
    Object* vol;
    Object* txt[MUI_ATTR_COUNT];    /* MUI-P2-6 frame texts (NULL for the slider and button attributes) */
    char txt_buf[MUI_ATTR_COUNT][112];
    LONG seek_set, vol_set;         /* values last written by set(): a notify with another value is the user */
    Object* listview;               /* MUI-P3-1 */
    mui_route route;                /* I794: the shared route history (T1) and the handler that enters the pages (P2, P3) */
    Object* door_btn[MUI_SIDEBAR_DOORS]; /* I797 (S2): the sidebar door buttons, lit from the route history in mui_route_sync */
    mui_palette pal;                /* I798 (O1): the command palette model and its window */
    Object *pal_win, *pal_str, *pal_list, *np_btn, *pal_btn;
    char tip[MUI_TS_COUNT][96];     /* I798 (O3): the ShortHelp texts, kept alive for MUI */
    Object* nav_back;               /* I794: top bar Back / Forward, disabled from the route history */
    Object* nav_fwd;
    Object* col_page;               /* I794 (P3): album, artist or composer page: header, meta line and the song AAList; replaces the main list while shown */
    Object* col_list;
    Object* col_composer;           /* 8C4F: the Composer link of an artist page */
    Object* col_artist;             /* the Artist link of an album page (META_ARTIST) */
    Object* col_tag;                /* I1440n3: the Tag button, "Tag" or "Tag: <name>", shown when the page has DeepSID tags */
    char col_tag_buf[96];           /* the caption col_tag shows now */
    Object* col_sort;               /* I1388L-mui: the Sort button, cycles Custom Order, Title, Rating (desktop col_sort) */
    char col_sort_buf[32];          /* the caption col_sort shows now */
    Object* col_style_btn[3];       /* I1388L-MUIGRID: Grid / Cover Flow / List in the collection head, shown per mui_col_view_shown */
    uint32_t col_view;              /* 0 List, 1 Grid, 2 Cover Flow; the shared config ui.collection_view (desktop col_view) */
    uint32_t col_style_sig;         /* what the three buttons show now (shown bits, selected bits), writes only on a change */
    Object* col_lg;                 /* I1388L-MUIGRID: the song list group, hidden while the tiles show */
    int col_tiles_on;               /* the collection page shows Grid or Cover Flow tiles on the shared canvas */
    uint32_t col_cur, col_base, col_n; /* the cursor tile (shown index), the shown index of tile 0, tiles pushed */
    char col_page_key[128];         /* the page the cursor belongs to; a different key resets col_cur */
    mui_flag lg_show;
    int col_view_loaded;            /* the config value is read once, on the first collection page */
    Object* col_src_row;            /* I1482: a source page status row, the desktop draw_col_src: status text plus Sync */
    Object* col_src_text;
    Object* col_src_sync;
    Object* col_src_switch;         /* I1484: the source on/off check, the desktop src_toggle_rect switch */
    char col_src_buf[96];
    uint32_t col_src_gen;           /* srcs.gen the row shows */
    Object* col_title;
    Object* col_meta;
    Object* col_about_grp;          /* I1440q: the composer page's DeepSID header: one label / value row per about line, shown while it has a line */
    Object* col_about_row[MUI_ABOUT_MAX];
    Object* col_about_lab[MUI_ABOUT_MAX];
    Object* col_about_val[MUI_ABOUT_MAX];
    Object* col_about_open[MUI_ABOUT_MAX]; /* I1440q2: the Open button of a Link row (openurl.library) */
    char col_about_url[MUI_ABOUT_MAX][192];
    int8_t info_fk[MUI_INFO_MAX];   /* I774n R11b: the Found In kind index of a kind row, -1 for any other */
    uint32_t si_found_open;         /* I774n R11b: bit k set = Found In kind k shows its names (as the Mac) */
    int info_csdb[MUI_INFO_MAX];    /* I1440q2: the CSDb release id of an info row, 0 for any other */
    uint8_t info_url[MUI_INFO_MAX]; /* I1465m: 1 when the row carries a video URL a click opens (sel_uim_si_url) */
    /* I774n R11c (design I774 A3): list 0 = the tag / catalogue rows, 1..5 = Credits, Other Sources, Found In, Same Tune, Demozoo (sel_uim_si_sections).
     * si_ptr[L] holds the rows of list L, si_idx[L] their index in info_buf (so info_fk / info_csdb stay by buffer row); a section without rows hides. */
    Object* si_list[SEL_UIM_SI_SECTION_N + 1];
    Object* si_grp[SEL_UIM_SI_SECTION_N + 1];
    const char* si_ptr[SEL_UIM_SI_SECTION_N + 1][MUI_INFO_MAX + 1];
    uint8_t si_idx[SEL_UIM_SI_SECTION_N + 1][MUI_INFO_MAX];
    uint8_t info_sec[MUI_INFO_MAX]; /* the list (0..5) a buffer row belongs to */
    uint8_t si_shown;               /* bit L set = group L is shown */
    Object* fchip_btn[3];           /* I774n R11c: Format, Channels, Publisher chips (the Mac R9 chips 4-6) */
    uint32_t search_chan;           /* the Channels chip state: 0 Any, 1 four, 2 more than four, 3 fewer than four */
    char col_title_buf[160];
    char col_meta_buf[224];
    uint32_t col_serial;            /* the collection serial the list shows */
    int col_wait;                   /* I1396: the route is on a collection page the engine has not built yet; the list shows one "Loading..." entry */
    char drl_src[64];               /* I1442b: the drill page's source id, window skip and typed filter (parsed from the page key) */
    uint32_t drl_skip;
    char drl_find[64];
    uint32_t drl_ord[SEL_DRILL_WINDOW]; /* the group indexes the list shows (after the local filter), drl_vn of them */
    uint32_t drl_vn;
    Object* col_crumb_grp;          /* I1442b: crumb buttons (Source > Formats > Protracker), the last one disabled */
    Object* col_crumb[4];
    char col_crumb_buf[4][96];
    char drl_cpath[4][160];         /* the path each crumb reopens */
    uint32_t drl_cn;
    Object* col_find;               /* I1442b: the drill filter field; ShowMe per sel_uim_drill_filterable */
    char col_find_key[128];         /* LIST-FILTERS-D4F7c: the page key the list filter text belongs to; a new key clears the field */
    uint32_t drl_find_due;          /* mui_now_ms() when the typed filter is applied, 0 = none pending (debounce) */
    int drl_find_shown;
    sel_uim_briefs col_brf;         /* I1306b: the catalogued song titles of the page, one posted song_briefs read per page (shared model) */
    int col_shown;                  /* 1 while col_page replaces the list */
    Object* list;
    mui_list_entry entries[MUI_ROWS_MAX];
    const char* entry_ptr[MUI_ROWS_MAX + 1];
    mui_cells cell[MUI_ROWS_MAX];   /* MUI-P3-4: the List entries; the display hook reads the cells from them */
    mui_aalist_cols main_cols;       /* I667i2: weights and fixed-width samples of the shown columns */
    uint32_t style_kind, style_cols, tile_step; /* I1174: how the library style is shown (MUI_STYLE_*), Grid cells per row, the tile size step */
    int32_t style_cursor;            /* I1174: window position of the cursor row before packing */
    uint32_t cell_n;                 /* I1079d: how many of cell[] hold the rows now listed (the absent-column rule reads them) */
    char lyric_line[256];            /* I667i2: the lyrics line handed to the lyrics AAList */
    char col_fmt[128];               /* the shown column set as MUI format text (mui_columns_format), the rig read-back */
    uint32_t col_bp;                /* the breakpoint col_fmt was built for */
    Object* str_search;             /* MUI-P4-3 */
    Object* keys;                   /* I1171: Selecta_Keys, the window key handler */
    Object* str_cmd;                /* MUI-P4-13; I1337: lives in cmd_win, built on the first ':' */
    Object* name_win;               /* I1337b: the name prompt window */
    Object* str_name;
    uint32_t name_for;              /* the P4 action waiting for the name (MUI_NAME_LINK: the Add Online Link URL) */
    char link_key[512];             /* I285n2i: the local song key the Add Online Link prompt links */
    int name_go;                    /* set while the prompt's Return replays the action */
    Object* cmd_win;              /* I1337: the command line popup (the desktop OV_CMDLINE) */
    Object* cyc_rating;             /* MUI-P4-7 */
    Object* cyc_subsong;            /* MUI-P4-9 */
    Object* sub_grp;                /* I973c: the bar's subsong group (label + minus + plus), shown only when the song has subsongs */
    Object* sub_txt;                /* I973c: its "n/m" label */
    char sub_buf[24];
    uint32_t sub_shown;
    Object* status;                 /* the last line a P4 gadget sent (MUI-P4-11: the one-line toast) */
    mui_toast toast;                /* MUI-P4-11 */
    Object* help_win;               /* MUI-P4-14: created on the first Help click */
    Object* stats_win;              /* I1181: the Library Statistics window, created on the first stats_show */
    Object* stats_more;             /* its More / Less button */
    Object* stats_lbl[MUI_STATS_MAX];
    Object* stats_val[MUI_STATS_MAX];
    mui_stats_panel stats_panel;
    Object* jam_win;                /* I1544f: the Jam window (URL, code, guests, Kick, End Jam), built on the first JAM_START */
    Object* jam_btn;                /* the Queue scope row Start Jam / End Jam toggle */
    Object *jam_code, *jam_url, *jam_count, *jam_end;
    Object* jam_qr; /* the join QR (mui_qrarea_class.c), shown while the jam has an address */
    int jam_qr_on;
    Object *jam_row[MUI_JAM_ROWS], *jam_name[MUI_JAM_ROWS], *jam_kick[MUI_JAM_ROWS];
    Object* jam_root;
    int jam_want;                   /* the window should be open (JAM_START sent); cleared when its close button was used */
    uint32_t jam_shown;             /* guest rows visible now */
    char jam_buf[3][96];
    char jam_nbuf[MUI_JAM_ROWS][SEL_JAM_NAME_MAX];
    Object* offer_win;              /* I1182: the first-start sync offer, built when it opens */
    Object* offer_row[SEL_SOURCE_MAX];
    mui_offer_panel offer;
    int offer_asked;                /* SOURCES was requested once for the offer */
    /* I1469m: the account window (design doc 9.2, D-M3-12), the twin of the desktop DLG_ACCOUNT; built on first open. */
    Object *acct_win, *acct_btn, *acct_head, *acct_body, *acct_note, *acct_err, *acct_form, *acct_name, *acct_pass, *acct_toggle,
        *acct_cancel, *acct_submit;
    char acct_user[64]; /* the logged-in name; empty when logged out */
    char acct_head_buf[32], acct_body_buf[160], acct_err_buf[160];
    int acct_signup, acct_busy, acct_init;
    char help_buf[MUI_HELP_MAX][96];
    const char* help_ptr[MUI_HELP_MAX + 1];
    char status_buf[160];
    Object* set_win;                /* MUI-P4-10: the Settings window, created on the first click on Settings */
    Object* set_ctl[MUI_PREF_MAX];
    Object* sup_status;             /* I1223f: the Support Files row status text and button */
    Object* sup_btn;
    Object* pi_status; /* I1530c: the Raspberry Pi helper row status text */
    char set_choice[MUI_PREF_MAX][80];
    const char* set_entry[MUI_PREF_MAX][10];
    const sel_ui_art* art;          /* I1440q3: the library cover source, NULL without a library */
    Object* col_photo_box;          /* I1440q5: composer page photo panel (RTG and AGA, I1440q4) */
    Object* col_photo;              /* I1440q5: its cover canvas holding the photo words */
    int col_photo_have;             /* I1440q7: the photo panel holds a photo */
    uint32_t col_photo_lib;         /* I1440q7: library_serial the photo was last looked up for */
    char np_img_path[256];          /* I1440q3: the song whose real cover np_cover and bar_cover hold */
    sel_uim_slide slide;            /* I1454: the playing song's cover slide show clock */
    char slide_path[512];           /* I1454: the song slide_frames was counted for */
    char slide_video[256];          /* I1465m: its Demozoo/DeepSID video link (artwork kind dz_video, stored under the song's meta key), empty when none */
    uint32_t slide_frames;          /* I1454: stills of that song (1 = cover only) */
    uint32_t slide_kinds;           /* I1502b: the album kinds mask slide_frames came from (photo marker bit) */
    uint32_t slide_lib;             /* I1454: library_serial slide_frames was counted at */
    uint32_t wait_cap_ms;           /* I1454/I1455: the wait turn is at most this long while a spinner or slide show runs, 0 = no cap */
    Object* np_cover;               /* I1399d: Now Playing art canvas, detail slot (NULL: placeholder) */
    Object* bar_cover;              /* I1399d: the same cover in the player bar */
    Object* np_title;               /* MUI-P4-8 Now Playing group in the detail slot */
    Object* np_artist;
    Object* np_album;
    Object* np_chapter;             /* I285o8: "Chapter 3 of 12: Name" under the title, hidden without chapters */
    Object* np_prog;                /* I1415: progress bar + Cancel while a slow open runs, hidden otherwise */
    Object* np_gauge;
    uint32_t prog_on, prog_pct;     /* I1415: shown now / last percent written (also the list signature) */
    Object* sync_card;              /* I1328: sync card (text line, bar, Cancel) while a source sync runs, hidden otherwise */
    Object* sync_text;
    Object* sync_gauge;
    char sync_buf[112];
    uint32_t sync_on, sync_pct;     /* I1328: shown now / last bar value written */
    char prog_path[SEL_OPEN_PATH_MAX]; /* I1415: the OPEN path of the shown progress, the list row that gets the percent */
    Object* np_note;                /* I1127c: "Sample bank not found" under the album line */
    Object* np_tabs;                /* I960d: the Now Playing page's tab strip (Lyrics, Info, Tracks) */
    Object* viz_area;               /* I684: the Now Playing visualizer (Selecta_VizArea) and its plugin picker */
    Object* cyc_viz;
    mui_mainpane pane;              /* I735: the main-slot pane shown (list, Visualizer page, Pattern page) and its opening counters */
    Object* main_pages;             /* the main slot: a page group of the list, the Visualizer page and the Pattern page */
    Object* viz_page_area;          /* the Visualizer page: its own Selecta_VizArea over the same vizset (stepped only while shown) */
    Object* cyc_viz_page;
    Object* tabs_viz_page;          /* I918: the Visualizer page chooser as tabs (shown when every full name fits), else cyc_viz_page is shown */
    int viz_tabs_on;                /* 1 tabs shown, 0 cycle shown, -1 not decided yet */
    Object* trk_page_list;          /* the Pattern page rows, over the same trk_ptr as the detail tab */
    mui_vizset vizset;
    mui_find_plugin_fn find_plugin;
    Object* np_lyrics;
    Object* np_up[3];
    char np_buf[5][112]; /* title, artist, album, note, chapter */
    char np_lyric_buf[1024];
    char np_up_buf[3][96];
    Object* np_off_box;             /* I1313d: "Players Turned Off" heading + rows, shown only when the machine filter hid a player */
    Object* np_off[MUI_OFF_ROWS];
    char np_off_buf[MUI_OFF_ROWS][128];
    Object* info_list;              /* MUI-P4-9 song info rows */
    char fail_pending[160]; /* I1352b: a failed-open engine error to show; the event runs on the engine's pump, mui_refresh shows it */
    volatile uint32_t mode_pending; /* I1173: 1 + the SEL_UIM_LAYOUT_* a ui.desktop.mode change asked for; the event runs on the engine's pump, the window is touched by mui_refresh */
    uint32_t lib_filter;            /* I670: the library filter in force (sel_uim_lfilter_*), 0 All */
    int side_rail;                  /* I949c: the sidebar is the compact door rail, side_dyn stays NULL */
    Object* side_expand_btn;        /* I1166b: the Expand / Collapse Library button, its chevron turns with the layout */
    Object* side_dyn;               /* I669: the sidebar's S5 to S9 group, rebuilt from the model when the filter or the width moves */
    int side_top_bar, side_single;  /* the top bar flag of the build; the chips-or-label decision the dyn group was built with */
    sel_engine_library_item side_items[MUI_SIDEBAR_ROWS]; /* the rows the shared filter pass (sel_uim_lfilter_pass) returned for lib_filter */
    uint32_t side_item_n;
    char info_buf[MUI_INFO_MAX][192]; /* I1465m: a YouTube capture row is label + channel + URL, up to ~170 bytes */
    Object* trk_list;               /* MUI-P4-16 pattern rows, shown only when the engine answered with pattern data */
    Object* trk_group;
    char trk_buf[MUI_TRK_ROWS][160];
    const char* trk_ptr[MUI_TRK_ROWS + 1];
    uint32_t detail_sig, trk_sig;
    uint32_t pat_asked, pat_order, pat_row, pat_qid;
    uint32_t sm_playlist;           /* MUI-P4-6: the playlist last opened or seen, the target of Add to Playlist */
    uint32_t sm_on_queue;           /* the Song menu item 4 title follows the cursor row (Remove from Queue) */
    Object* crumb;                  /* MUI-P3-3: the drilldown breadcrumb line above the list */
    /* I1473g6: the Grid style on the canvas. The tile array stays put (the class keeps the pointer); list_base is "a list page is up",
     * grid_on "the view's style is Grid", list_show / canvas_show the last ShowMe written to each. */
    mui_tile grid_tiles[MUI_ROWS_MAX];
    mui_grid_art* grid_art;
    int32_t grid_edge;
    uint32_t grid_on, grid_win, grid_n, grid_cols, list_base;
    int flow_on;     /* I1473g8b4: the canvas is in Cover Flow mode (last mui_canvas_set_flow) */
    int flow_gliding; /* the last mui_canvas_flow_tick left a glide running: the wait turn is capped */
    mui_flag list_show, canvas_show;
    Object* addfolder_row;          /* I1473h2: the Add Folder button of the Folders page header (Mac desk_add_folder title button), shown on SEL_VIEW_FOLDERS */
    mui_flag addfolder_show;
    Object* lf_row;                 /* LIST-FILTERS-D4F7e: the Filter this list row of the Playlists list and the Queue (twin of the Mac pl_q / q_q fields) */
    Object* lf_find;                /* its field; notifies CTL_COL_FIND, applied with the same 250 ms debounce (drl_find_due) */
    mui_flag lf_show;
    char lf_text[160];              /* the filter in force; "" = none. The match is sel_uim_lfilter_match, as the Mac lists */
    uint32_t lf_src;                /* the view source lf_text belongs to; another source clears it */
    mui_flag crumb_show, nav_back_dis, nav_fwd_dis; /* I966: last ShowMe / Disabled written, so mui_refresh sets only on a change */
    char crumb_buf[128];
    Object* crumb_row;              /* MUI-P4-2: the Library breadcrumb buttons (browse path pieces), shown in the browse source */
    Object* crumb_btn[MUI_CRUMB_MAX];
    char crumb_lbl[MUI_CRUMB_MAX][48];
    char crumb_path[256];           /* the browse path the buttons were last labelled from */
    Object* state_txt;              /* MUI-P4-15: the empty-state line of the view (sel_uim_state_text) */
    char state_buf[96];
    char hint_buf[96];              /* I285c: the install hint drawn in place of an empty search result */
    uint32_t list_sig;
    LONG list_active_set;
    mui_list_pending list_pending;  /* the clicked row until the engine snapshot shows it */
    Object* home_page;              /* I795 (P1): quick tile row and shelves; replaces the main list on Home and on a Show all page */
    Object* quick_row;
    Object* quick_btn[MUI_HOME_QUICK_MAX];
    Object* shelf_grp[MUI_HOME_SHELF_MAX];
    Object* shelf_head[MUI_HOME_SHELF_MAX];
    Object* shelf_all[MUI_HOME_SHELF_MAX];
    Object* shelf_list[MUI_HOME_SHELF_MAX];
    char shelf_head_buf[MUI_HOME_SHELF_MAX][96];
    mui_shelf_ctx shelf_ctx[MUI_HOME_SHELF_MAX];
    uint32_t shelf_first[MUI_HOME_SHELF_MAX], shelf_id[MUI_HOME_SHELF_MAX]; /* window row of the first entry the slot lists, the shelf it shows */
    mui_home_page home;
    uint32_t home_sig;
    Object* browse_page;            /* I795 (P4): the Browse tile grid */
    Object* tile_btn[MUI_TILE_MAX];
    mui_btile tile[MUI_TILE_MAX];
    uint32_t tile_n, tile_sig;
    Object* facet_row;              /* I795 (P5): the Search facet chips above the results */
    Object* facet_btn[SEL_UIM_SEARCH_FACETS];
    uint32_t search_facet;
    uint32_t search_src;              /* I1456: From chips mask, bit k = source chip k */
    Object* src_btn[MUI_SRC_LINES][MUI_SRC_CHIPS]; /* I1463c: chip k on line l; only the twin on the chip's flow line shows */
    Object* src_line[MUI_SRC_LINES];
    int src_at[MUI_SRC_CHIPS];               /* I1463c: the line chip k shows on (sync cache) */
    Object* src_row;                  /* I1463: the From chips' own row above the facet chips (the Mac order); shown while a chip is labelled */
    char src_name[MUI_SRC_CHIPS][128]; /* I1456: caption each From chip shows (sync cache) */
    int src_on[MUI_SRC_CHIPS];
    int home_shown, browse_shown, facet_shown, modes_shown, scope_shown;
    uint32_t scope_in_mode_row;     /* I1350: compact screens: the scope Cycle sits inside the mode row */
    Object* scope_row;              /* I1176: the Queue scope Cycle (Library, Album, Playlist) above the queue list */
    Object* cyc_scope;
    const char* scope_ent[MUI_SCOPE_COUNT + 1u];
    uint32_t scope_seen;            /* the scope index the Cycle shows, from st->options[SEL_OPT_SCOPE] */
    uint32_t expand_seen;           /* I285v: engine expand_runs the UI has opened a playlist page for */
    sel_uim_sync_all sync_all;      /* I1486: the Sync Sources ask, waits for the whole SOURCES answer (shared with the text UI) */
    mui_srcs srcs;                  /* I1175: the Sources page rows (map/mui_sources.c), filled by mui_on_event on the engine pump */
    Object* src_page;               /* I1175: the Sources page: row list, Switch and Sync */
    Object* src_list;
    Object* src_switch;
    Object* src_sync;
    Object* src_open;               /* I1442b: opens the picked source's drill root */
    Object* mode_row;               /* I1175: the Library mode Cycle above the list */
    Object* style_btn[3];           /* I1473g8: the style chooser buttons in the mode row, hidden until a Library or Search list shows */
    const char* style_cmd[3];       /* the engine line each button sends */
    uint32_t style_sig;             /* shown bits | selected << 4 last written to the buttons */
    Object* cyc_libmode;
    const char* libmode_ent[MUI_LIBMODE_COUNT + 1u];
    int src_shown;
    uint32_t src_gen_seen;
    long src_pick;
    char src_rowbuf[128];
#endif
    bc_follow bc_f; /* BOINGCAST-AMIGA: last TITLE sent */
    int bc_on;      /* 1 after a successful Stream to connect, until Stop */
} mui_state;

#ifdef SEL_MUI_NATIVE
/* I1386m: the Cover Art visualizer's cover of the playing song, decoded at the drawn edge by the same loader as the Now Playing cover (size cap inside). */
static uint32_t* mui_viz_cover_px(void* ctx, int32_t edge) {
    mui_state* s = (mui_state*)ctx;
    return s->np_img_path[0] != '\0' ? mui_cover_image(s->art, s->np_img_path, edge, 0u) : NULL;
}
#endif

static mui_state g_state;
static sel_tag g_hooks[10];
static sel_tag g_desc[5];

#define MUI_THEME_ENV_PATH "ENV:Selecta/theme"

/* I676b/I676c: SEL_UI_THEME hook, called by the ARexx command THEME. 0: the file is valid, remembered for the next open and applied
 * to the open UI now (mui_theme_live_now: palette and AA classes repaint in place, no window close or open). Non-zero: refused,
 * nothing changed. */
static char g_theme_arg[256]; /* the launch --theme path, kept so a live THEME resolves the same way the open did */
static int mui_theme_live_now(void);
static int mui_theme_hook(void* state, const char* path) {
    (void)state;
    if (mui_theme_request(MUI_THEME_ENV_PATH, path) != 0) {
        return -1;
    }
    return mui_theme_live_now();
}

static void put_tag(sel_tag* t, uint32_t tag, uintptr_t value) {
    t->tag = tag;
    t->value = value;
}

#ifdef SEL_MUI_NATIVE
static uint32_t mui_now_ms(void);
/* The tool button order is the label order of mui_tool_labels (map/mui_layout.c, tested on the host): this lists each button's id. */
static const uint32_t g_tool_which[MUI_TOOL_BTNS] = {P4_LIKE, P4_QREMOVE, P4_QCLEAR, P4_QUP, P4_QDOWN, P4_HELP, P4_SETTINGS, P4_PNEW, P4_PFOLDER, P4_POPEN, P4_PRENAME, P4_PDELETE, P4_CLEARLIB};
/* MUI-P2-3: the Menustrip built from the action table (mui_menu_build). MUI keeps the title and shortcut pointers, so the
 * rows and the one-character shortcut strings are static. A Menuitem trigger is a ReturnID (MENU_ID_BASE + row) that the
 * wait loop turns into the row's protocol line for the engine (MUI-P2-4). */
#define MENU_MAX 160
#define MENU_ID_BASE 0x1000L
#define CTL_KEY_BASE 0x2B00L /* I1171: window action keys (Space, Enter, Home, End, M-*, C-*), CTL_KEY_BASE + mui_key_row index */
#define CTL_SM_BASE 0x2500L /* MUI-P4-6: Song menu items, CTL_SM_BASE + item */
#define MUI_NAME_LINK 0xFFFFu /* I285n2i: name_for value of the Add Online Link URL prompt (no P4 action uses it) */
#define CTL_PREF_BASE 0x2600L /* MUI-P4-10: Settings gadgets, CTL_PREF_BASE + pref row */
#define CTL_STREAM 0x2122L /* Output > Stream to... (BOINGCAST-AMIGA) */
#define CTL_ADD_FOLDER 0x2121L /* Library > Add Folder... (I1473h), outside the MENU_ID_BASE + row range */
#define CTL_CLIP_COPY 0x2120L /* Edit > Copy Song Title (MUI-P5-6), outside the MENU_ID_BASE + row range */
#define CTL_PANE_BASE 0x2130L /* I735: View > Visualizer Page, Pattern Page: CTL_PANE_BASE + mui_pane (MUI_PANE_VIZ, MUI_PANE_TRACKER) */
static mui_menu_item g_menu[MENU_MAX];

static char g_menu_sc[MENU_MAX][2];
static uint32_t g_menu_n;

/* MUI-P4-6: the five Song menu items (labels from sel_uim_song_menu_label, the desktop's set) under `parent`. They sit in the
 * window menu strip and in the Listview's context menu (right mouse). Both carry keys 1 to 5: while the pointer is over the Listview MUI
 * swaps the window strip for the context strip, so a strip without the keys leaves the shortcuts dead over the list. */
static Object* g_sm_item[2][SEL_UIM_SONG_MENU_ITEMS];
static Object* g_chap_item[2]; /* I285o8: Playback > Next Chapter, Previous Chapter */
static void mui_song_menu_items(Object* parent, uint32_t which) {
    static const char* const keys[SEL_UIM_SONG_MENU_ITEMS] = {"1", "2", "3", "4", "5"};
    uint32_t i;
    for (i = 0; i < SEL_UIM_SONG_MENU_ITEMS; i++) {
        Object* it = MUI_NewObject((char*)MUIC_Menuitem, MUIA_Menuitem_Title, (ULONG)mui_l1_keep(sel_uim_song_menu_label(i, 0)),
                                   MUIA_Menuitem_Shortcut, (ULONG)keys[i], TAG_DONE);
        g_sm_item[which][i] = it;
        if (it != NULL) {
            DoMethod(parent, OM_ADDMEMBER, it);
            DoMethod(it, MUIM_Notify, MUIA_Menuitem_Trigger, MUIV_EveryTime, MUIV_Notify_Application, 2, MUIM_Application_ReturnID,
                     (ULONG)(CTL_SM_BASE + (LONG)i));
        }
    }
}

/* I1179 (I799 C1, C2): the Listview's context strip. The five song items (item 4 reads Remove from Queue on a queue entry), then the
 * playlist items Rename and Delete (sel_uim_plmenu_label), firing the P4_PRENAME and P4_PDELETE handlers the tool buttons use. The strip
 * is built once; mui_ctx_sync enables what the cursor row offers (sel_uim_ctx_mask) and swaps item 4's title. Remove from Playlist
 * (SEL_UIM_CTX_PLREMOVE) has no row to act on: the MUI lists no playlist's songs (a playlist row plays on activate), so the item is
 * exempt until a playlist page exists; its line and label are the shared sel_uim_plremove_* the desktop uses. */
#define CTL_RATE_BASE 0x2D00L /* I1388L-mui: Rate > No Rating .. 5 Stars, CTL_RATE_BASE + stars */
/* I1388L-mui: the Rate item (desktop song menu step 7): No Rating, then 1 to 5 stars; rates the menu's song without playing it. */
static void mui_rate_menu(Object* parent) {
    static const char* const lab[6] = {"No Rating", "1 Star", "2 Stars", "3 Stars", "4 Stars", "5 Stars"};
    Object* rate = MUI_NewObject((char*)MUIC_Menuitem, MUIA_Menuitem_Title, (ULONG) "Rate", TAG_DONE);
    uint32_t k;
    if (rate == NULL) {
        return;
    }
    DoMethod(parent, OM_ADDMEMBER, rate);
    for (k = 0; k < 6u; k++) {
        Object* it = MUI_NewObject((char*)MUIC_Menuitem, MUIA_Menuitem_Title, (ULONG)lab[k], TAG_DONE);
        if (it != NULL) {
            DoMethod(rate, OM_ADDMEMBER, it);
            DoMethod(it, MUIM_Notify, MUIA_Menuitem_Trigger, MUIV_EveryTime, MUIV_Notify_Application, 2, MUIM_Application_ReturnID,
                     (ULONG)(CTL_RATE_BASE + (LONG)k));
        }
    }
}

/* I1388L-mui: the collection list's context strip: Rate on the selected row (the song items act on the view cursor, not this list). */
static Object* mui_col_context_menu(void) {
    Object* strip = MUI_NewObject((char*)MUIC_Menustrip, TAG_DONE);
    Object* menu = MUI_NewObject((char*)MUIC_Menu, MUIA_Menu_Title, (ULONG) "Song", TAG_DONE);
    if (strip == NULL || menu == NULL) {
        return NULL;
    }
    DoMethod(strip, OM_ADDMEMBER, menu);
    mui_rate_menu(menu);
    return strip;
}

#define CTL_P4_BASE_CTX 0x2300L /* same value as CTL_P4_BASE below */
static Object* g_ctx_pl[2];
static Object* mui_song_context_menu(void) {
    Object* strip = MUI_NewObject((char*)MUIC_Menustrip, TAG_DONE);
    Object* menu = MUI_NewObject((char*)MUIC_Menu, MUIA_Menu_Title, (ULONG) "Song", TAG_DONE);
    uint32_t k;
    if (strip == NULL || menu == NULL) {
        return NULL;
    }
    DoMethod(strip, OM_ADDMEMBER, menu);
    mui_song_menu_items(menu, 1u);
    for (k = 0; k < 3u; k++) { /* I285n2i (design section 8): Add / Remove Online Link on local rows, Save to Library on online rows */
        Object* it = MUI_NewObject((char*)MUIC_Menuitem, MUIA_Menuitem_Title,
                                   (ULONG)(k < 2u ? sel_uim_link_label(k) : "Save to Library"), TAG_DONE);
        if (it != NULL) {
            DoMethod(menu, OM_ADDMEMBER, it);
            DoMethod(it, MUIM_Notify, MUIA_Menuitem_Trigger, MUIV_EveryTime, MUIV_Notify_Application, 2, MUIM_Application_ReturnID,
                     (ULONG)(CTL_SM_BASE + (LONG)SEL_UIM_SONG_MENU_ITEMS + (LONG)k));
        }
    }
    for (k = 0; k < 2u; k++) {
        uint32_t act = sel_uim_plmenu_action(0u, k);
        Object* it = MUI_NewObject((char*)MUIC_Menuitem, MUIA_Menuitem_Title, (ULONG)sel_uim_plmenu_label(act), MUIA_Menuitem_Enabled,
                                   (ULONG)FALSE, TAG_DONE);
        g_ctx_pl[k] = it;
        if (it != NULL) {
            DoMethod(menu, OM_ADDMEMBER, it);
            DoMethod(it, MUIM_Notify, MUIA_Menuitem_Trigger, MUIV_EveryTime, MUIV_Notify_Application, 2, MUIM_Application_ReturnID,
                     (ULONG)(CTL_P4_BASE_CTX + (LONG)(act == SEL_UIM_PLACT_RENAME ? P4_PRENAME : P4_PDELETE)));
        }
    }
    mui_rate_menu(menu); /* I1388L-mui: last, as the desktop song menu */
    return strip;
}

static int mui_screen_compact(void); /* I949c, defined with the screen helpers; the View menu needs it (I960d) */
static int mui_screen_np_page(void); /* I1341: the screen has no detail column (mui_layout_np_page) */
/* I1179: the cursor row decides which context items work. Called after every list refresh. */
static void mui_ctx_sync(const sel_view_state* view) {
    uint32_t kind = SEL_UIM_CTXK_NONE, mask, i, w;
    if (view != NULL && view->cursor >= view->window_start && view->cursor - view->window_start < view->row_n) {
        kind = mui_ctx_kind((uint32_t)view->rows[view->cursor - view->window_start].kind);
    }
    mask = sel_uim_ctx_mask(kind);
    for (w = 0; w < 2u; w++) {
        for (i = 0; i < SEL_UIM_SONG_MENU_ITEMS; i++) {
            if (g_sm_item[w][i] != NULL) {
                SetAttrs(g_sm_item[w][i], MUIA_Menuitem_Enabled, (ULONG)(((mask >> i) & 1u) ? TRUE : FALSE), TAG_DONE);
                if (i == 4u) {
                    SetAttrs(g_sm_item[w][i], MUIA_Menuitem_Title, (ULONG)sel_uim_song_menu_label(4u, kind == SEL_UIM_CTXK_QUEUE), TAG_DONE);
                }
            }
        }
    }
    for (i = 0; i < 2u; i++) {
        if (g_ctx_pl[i] != NULL) {
            SetAttrs(g_ctx_pl[i], MUIA_Menuitem_Enabled,
                     (ULONG)((mask & (i == 0u ? SEL_UIM_CTX_RENAME : SEL_UIM_CTX_DELETE)) ? TRUE : FALSE), TAG_DONE);
        }
    }
}

static Object* menu_child(Object* parent, ULONG cls_is_menu, const char* title, Object** cache_key, const char** names, Object** objs,
                          uint32_t* count, const char* want) {
    uint32_t i;
    Object* o;
    (void)cls_is_menu;
    (void)cache_key;
    for (i = 0; i < *count; i++) {
        if (strcmp(names[i], want) == 0) {
            return objs[i];
        }
    }
    o = MUI_NewObject(cls_is_menu ? (char*)MUIC_Menu : (char*)MUIC_Menuitem,
                      cls_is_menu ? MUIA_Menu_Title : MUIA_Menuitem_Title, (ULONG)mui_l1_keep(title), TAG_DONE);
    if (o != NULL) {
        DoMethod(parent, OM_ADDMEMBER, o);
        names[*count] = want; /* the lookup key (the same one compared above), not the title: else every item of a sub menu made its own */
        objs[*count] = o;
        (*count)++;
    }
    return o;
}

static Object* mui_menu_strip(void) {
    static const char* t_name[48];
    static Object* t_obj[48];
    static const char* s_name[96];
    static Object* s_obj[96];
    uint32_t nt = 0, ns = 0, i;
    Object* strip = MUI_NewObject((char*)MUIC_Menustrip, TAG_DONE);
    if (strip == NULL) {
        return NULL;
    }
    g_menu_n = mui_menu_build_for(g_menu, MENU_MAX, mui_view_style_mask()); /* MUI-P3-8 */
    if (g_menu_n > MENU_MAX) {
        g_menu_n = MENU_MAX;
    }
    for (i = 0; i < g_menu_n; i++) {
        mui_menu_item* m = &g_menu[i];
        Object* menu = menu_child(strip, 1, m->title, NULL, t_name, t_obj, &nt, m->title);
        Object* parent = menu;
        Object* item;
        if (menu == NULL) {
            continue;
        }
        if (m->sub[0] != '\0') {
            static char key[96][80];
            char* k = key[ns < 96 ? ns : 95];
            snprintf(k, 80, "%s/%s", m->title, m->sub);
            parent = menu_child(menu, 0, m->sub, NULL, s_name, s_obj, &ns, k);
            if (parent == NULL) {
                continue;
            }
        }
        g_menu_sc[i][0] = m->shortcut;
        g_menu_sc[i][1] = '\0';
        item = MUI_NewObject((char*)MUIC_Menuitem, MUIA_Menuitem_Title, (ULONG)mui_l1_keep(m->item),
                             MUIA_Menuitem_Shortcut, (ULONG)(m->shortcut != '\0' ? g_menu_sc[i] : NULL), TAG_DONE);
        if (item == NULL) {
            continue;
        }
        DoMethod(parent, OM_ADDMEMBER, item);
        DoMethod(item, MUIM_Notify, MUIA_Menuitem_Trigger, MUIV_EveryTime, MUIV_Notify_Application, 2,
                 MUIM_Application_ReturnID, (ULONG)(MENU_ID_BASE + (LONG)i));
        if (strcmp(m->id, "chapter_next") == 0 || strcmp(m->id, "chapter_prev") == 0) { /* I285o8: enabled only while the song has chapters */
            g_chap_item[m->id[8] == 'n' ? 0 : 1] = item;
        }
    }
    {
        /* MUI-P5-6: Copy Song Title joins the Edit menu the table's undo and redo rows made. */
        Object* edit = menu_child(strip, 1, "Edit", NULL, t_name, t_obj, &nt, "Edit");
        Object* copy = MUI_NewObject((char*)MUIC_Menuitem, MUIA_Menuitem_Title, (ULONG) "Copy Song Title", MUIA_Menuitem_Shortcut,
                                     (ULONG) "C", TAG_DONE);
        if (edit != NULL && copy != NULL) {
            DoMethod(edit, OM_ADDMEMBER, copy);
            DoMethod(copy, MUIM_Notify, MUIA_Menuitem_Trigger, MUIV_EveryTime, MUIV_Notify_Application, 2,
                     MUIM_Application_ReturnID, (ULONG)CTL_CLIP_COPY);
        }
    }
    {
        /* I1473h: Library > Add Folder... (the Mac desk_add_folder) opens a drawer requester; mui_add_folder_ask scans the pick. */
        Object* lib = menu_child(strip, 1, "Library", NULL, t_name, t_obj, &nt, "Library");
        Object* add = MUI_NewObject((char*)MUIC_Menuitem, MUIA_Menuitem_Title, (ULONG) "Add Folder...", TAG_DONE);
        if (lib != NULL && add != NULL) {
            DoMethod(lib, OM_ADDMEMBER, add);
            DoMethod(add, MUIM_Notify, MUIA_Menuitem_Trigger, MUIV_EveryTime, MUIV_Notify_Application, 2,
                     MUIM_Application_ReturnID, (ULONG)CTL_ADD_FOLDER);
        }
    }
    if (bc_present()) {
        /* BOINGCAST-AMIGA: Output > Stream to... exists only while the BoingCast port is up (checked when the menu is built). */
        Object* out = menu_child(strip, 1, "Output", NULL, t_name, t_obj, &nt, "Output");
        Object* st = MUI_NewObject((char*)MUIC_Menuitem, MUIA_Menuitem_Title, (ULONG) "Stream to...", TAG_DONE);
        if (out != NULL && st != NULL) {
            DoMethod(out, OM_ADDMEMBER, st);
            DoMethod(st, MUIM_Notify, MUIA_Menuitem_Trigger, MUIV_EveryTime, MUIV_Notify_Application, 2,
                     MUIM_Application_ReturnID, (ULONG)CTL_STREAM);
        }
    }
    {
        /* I735: the Visualizer and Pattern pages open from View, with the Mac UI's keys (mui_pane_shortcut) as shortcuts. */
        static char pane_sc[MUI_PANE_COUNT][2];
        Object* view = menu_child(strip, 1, "View", NULL, t_name, t_obj, &nt, "View");
        uint32_t p;
        for (p = MUI_PANE_LIST + 1u; view != NULL && p < MUI_PANE_COUNT; p++) {
            Object* pi;
            if (p == MUI_PANE_NOWPLAYING && !mui_screen_np_page()) {
                continue; /* I960d, I1341: the Now Playing page exists only where the screen has no detail column */
            }
            pane_sc[p][0] = mui_pane_shortcut(p);
            pane_sc[p][1] = '\0';
            pi = MUI_NewObject((char*)MUIC_Menuitem, MUIA_Menuitem_Title, (ULONG)mui_l1_keep(mui_pane_title(p)), MUIA_Menuitem_Shortcut,
                               (ULONG)(pane_sc[p][0] != '\0' ? pane_sc[p] : NULL), TAG_DONE);
            if (pi != NULL) {
                DoMethod(view, OM_ADDMEMBER, pi);
                DoMethod(pi, MUIM_Notify, MUIA_Menuitem_Trigger, MUIV_EveryTime, MUIV_Notify_Application, 2,
                         MUIM_Application_ReturnID, (ULONG)(CTL_PANE_BASE + (LONG)p));
            }
        }
    }
    {
        Object* song = menu_child(strip, 1, "Song", NULL, t_name, t_obj, &nt, "Song");
        if (song != NULL) {
            mui_song_menu_items(song, 0u);
        }
    }
    return strip;
}

/* Sends one command line. The pool is decode scratch only: the engine copies string arguments into its command slot on
 * send (I1082b; before that a stack pool left "VIEW_SOURCE search" with an empty source, I569). */
/* I1368: the requester gadget string of a confirm, from the shared uimodel dialog table. */
static char* mui_dlg_gadgets(sel_uim_dlg_kind k, char* buf, size_t cap) {
    sel_uim_dlg_mui_gadgets(k, buf, cap);
    return buf;
}

static int mui_engine_line(mui_state* s, const char* line) {
    char pool[512];
    int ok = line != NULL && s->engine != NULL && sel_engine_send_line(s->engine, line, pool, sizeof pool) == SEL_CODEC_OK;
    if (line != NULL && !ok) {
        fprintf(stderr, "selecta mui: engine refused line \"%s\"\n", line); /* I791: a refused line is not silent */
    }
    return ok;
}

static int mui_p8_send(void* ctx, const char* line);

/* I1473g8: a style line (View > Style, the chooser) through the shared sequence; Grid and Cover Flow also put the Library mode Cycle on Composers. */
static int mui_style_line(mui_state* s, const char* line) {
    uint32_t mode = 0xFFFFFFFFu;
    int ok = (int)mui_style_fire(line, MUI_LIB_WINDOW_ROWS, mui_p8_send, s, &mode);
    if (mode != 0xFFFFFFFFu && s->cyc_libmode != NULL) {
        SetAttrs(s->cyc_libmode, MUIA_NoNotify, TRUE, UPA_Cycle_Active, (ULONG)mode, TAG_DONE);
    }
    return ok;
}

static void mui_stats_window(mui_state* s);
static void mui_stats_sync(mui_state* s);
static void mui_jam_open(mui_state* s);
static void mui_jam_sync(mui_state* s);
static void mui_support_sync(mui_state* s);
static void mui_offer_window(mui_state* s);
static void mui_acct_follow(mui_state* s);
static void mui_acct_open(mui_state* s, const char* why);
static int mui_route_send(void* ctx, const char* line);

/* A fired Menuitem: the same line the desktop sends for the action id (MUI-P2-4). */
static void mui_menu_fire(mui_state* s, uint32_t row) {
    const char* line = row < g_menu_n ? mui_menu_line(g_menu[row].id) : NULL;
    if (line != NULL && strncmp(line, "VIEW_STYLE ", 11) == 0 ? mui_style_line(s, line) : mui_engine_line(s, line)) {
        s->menu_sends++;
        if (mui_stats_menu(&s->stats_panel, g_menu[row].id)) {
            mui_stats_window(s);
        }
        if (strcmp(g_menu[row].id, "jam_start") == 0) { /* I1544f: File > Start Jam opens the Jam window, as the Mac panel opens on JAM_START */
            mui_jam_open(s);
        }
    }
}

/* MUI-P2-5/P2-6/P3-1: the controls. ReturnIDs: buttons, sliders and list events are turned into engine lines in
 * mui_control_fire, the same way a Menuitem is (mui_menu_fire). */
#define CTL_BTN_BASE 0x2000L
#define CTL_SEEK 0x2100L
#define CTL_VOLUME 0x2101L
#define CTL_LIST_DBL 0x2110L
#define CTL_LIST_SEL 0x2111L
#define CTL_ROW_ACT 0x2113L /* I1542: an action icon of the hovered song row (UPA_List_RowAct, order of sel_uim_row_act_label) */
#define CTL_GRID_IN 0x2112L /* I1473g7: a key, wheel notch or click on the cover canvas, queued by the canvas class */
#define CTL_NAV_BACK 0x2801L   /* I794: top bar Back */
#define CTL_NAV_FWD 0x2802L    /* I794: top bar Forward */
#define CTL_COL_LIST 0x2803L   /* I794: a song of the collection page was picked */
#define CTL_COL_ARTIST 0x2804L /* I794: the Artist link of an album page */
#define CTL_COL_COMPOSER 0x2AFBL /* 8C4F: the Composer link of an artist page whose name is also a composer */
#define CTL_COL_CRUMB_BASE 0x2AE0L /* I1442b: the drill page crumb buttons, CTL_COL_CRUMB_BASE + i (up to 4) */
#define CTL_COL_STYLE_BASE 0x2AE9L /* I1388L-MUIGRID: the collection page Grid / Cover Flow / List chooser, + slot (0..2) */
#define CTL_STYLE_BASE 0x2AECL     /* I1473g8: the Grid / Cover Flow / List chooser, CTL_STYLE_BASE + slot (0..2) */
#define CTL_COL_SRC_SYNC 0x2AE4L   /* I1482: the source page Sync button */
#define CTL_COL_SRC_SWITCH 0x2AE5L /* I1484: the source page on/off check */
#define CTL_COL_FIND 0x2AE8L       /* I1442b: the drill page find field changed (debounced in mui_drill_find_tick) */
#define CTL_SRC_OPEN 0x2AC7L       /* I1442b: the Sources page Open button (opens the picked source's drill root) */
#define CTL_ACCT_OPEN 0x2815L   /* I1469m: the top bar Log In / account button (the Mac avatar) */
#define CTL_ACCT_NAME 0x2816L   /* the account window's Username String (Return moves to Password) */
#define CTL_ACCT_PASS 0x2817L   /* its Password String (Return submits) */
#define CTL_ACCT_TOGGLE 0x2818L /* Create Account Instead / Log In Instead */
#define CTL_ACCT_SUBMIT 0x2819L /* Log In / Create Account / Log Out */
#define CTL_ACCT_CANCEL 0x281AL /* Cancel / Close */
#define CTL_COL_SORT 0x281DL  /* I1388L-mui: the Sort button of a collection page */
#define CTL_COL_TAG 0x2814L   /* I1440n3: the Tag button of a collection page cycles the DeepSID tag filter (All Tags first) */
#define CTL_NP_TOGGLE 0x2805L  /* I798 (T2, R3): Hide / Show Now Playing at the right end of the top bar */
#define CTL_PAL_BTN 0x2806L    /* I798 (O1): the Commands button opening the palette window */
#define CTL_PAL_STR 0x2807L    /* the palette window's query String */
#define CTL_PAL_LIST 0x2808L   /* the palette window's match list */
#define CTL_NAME_STR 0x280EL   /* I1337b: the name prompt's String (Rename, New Playlist, New Folder, Song Information notes) */
#define CTL_WIN_CLOSE 0x280FL /* I1366: the close button of the borderless main window (no gadget there); asks to quit like Esc */
#define CTL_DLG_CLOSE 0x2809L /* I730: the close button of a dialog header (the window closes itself; the id is a no-op) */
#define CTL_TOPBAR_BROWSE 0x2800L /* I615d: the top bar Browse button */
#define CTL_QUICK_BASE 0x2A00L      /* I795 (P1): the Home quick tiles, CTL_QUICK_BASE + slot */
#define CTL_SHELF_ALL_BASE 0x2A10L  /* I795 (P1): Show all of a shelf slot */
#define CTL_SHELF_LIST_BASE 0x2A20L /* I795 (P1): a row of a shelf slot was picked */
#define CTL_TILE_BASE 0x2A40L       /* I795 (P4): the Browse tiles, CTL_TILE_BASE + slot */
#define CTL_FACET_BASE 0x2A80L      /* I795 (P5): the Search facet chips, CTL_FACET_BASE + facet */
#define MUI_COL_PHOTO_PX 72 /* I1440q5: composer photo panel edge on the collection page header */
#define MUI_COVER_EDGE 128 /* I1440q3: real cover words, square (cover frames are square) */
#define CTL_LIBMODE 0x2AC0L         /* I1175: the Library mode Cycle (Composers, Tree, Columns, Files, History, Sources) */
#define CTL_SRC_LIST 0x2AC1L        /* I1175: a row of the Sources page was picked */
#define CTL_SRC_SWITCH 0x2AC2L      /* I1175: the Sources page Switch button (the per-source toggle) */
#define CTL_SCOPE 0x2AC4L           /* I1176: the Queue scope Cycle */
#define CTL_OPEN_CANCEL 0x2AC5L     /* I1415: the now-playing Cancel button, posts CANCEL_OPEN */
#define CTL_SYNC_CANCEL 0x2ADCL     /* I1328: the sync card Cancel button (sel_engine_sync_cancel, as the desktop card); off 0x2AD1, inside CTL_ABOUT_OPEN + 0..11 */
#define CTL_SRC_BASE 0x2AC8L        /* I1456: the From source chips, CTL_SRC_BASE + k; I1463b: off 0x2AD8, which CTL_ABOUT_OPEN + 0..11 swallowed */
#define CTL_SI_PICK_BASE 0x2AF0L    /* I774n R11c: CTL_SI_PICK_BASE + k, a row of Song Information section list k (1..5) was picked */
#define CTL_FCHIP_BASE 0x2AF8L      /* I774n R11c: CTL_FCHIP_BASE + 0..2: the Format, Channels, Publisher chips */
#define CTL_INFO_PICK 0x2AC6L       /* I1440q2: a Song Information row was picked (a CSDb release row opens csdb.dk) */
#define CTL_ABOUT_OPEN 0x2AD0L      /* I1440q2: CTL_ABOUT_OPEN + i, the Open button of composer header row i */
#define CTL_SRC_SYNC 0x2AC3L        /* I1175: the Sources page Sync button */
#define CTL_DOOR_BASE 0x2200L /* MUI-P4-0: one button per sidebar door */
#define MUI_DOOR_MAX 8u
#define CTL_SIDE_BASE 0x2900L /* I793: the Your Library sidebar presses, CTL_SIDE_BASE + MUI_SIDE_* */
enum { MUI_SIDE_TITLE = 0, MUI_SIDE_CREATE, MUI_SIDE_EXPAND, MUI_SIDE_CARD, MUI_SIDE_CHIP, MUI_SIDE_ROW = MUI_SIDE_CHIP + SEL_UIM_SIDE_CHIPS,
       MUI_SIDE_COUNT = MUI_SIDE_ROW + MUI_SIDEBAR_ROWS }; /* I1480: the S6 rows, 26 ids, inside SPAN_CTL_SIDE_BASE 256 */
#define CTL_CRUMB_BASE 0x2400L /* MUI-P4-2: one button per breadcrumb piece */
#define CTL_P4_BASE 0x2300L /* MUI-P4: CTL_P4_BASE + P4_* */
static const char* const p4_rating_entries[] = {"None", "1 star", "2 stars", "3 stars", "4 stars", "5 stars", NULL};
static const char* const p4_subsong_entries[] = {"Subsong 1", "Subsong 2", "Subsong 3", "Subsong 4", "Subsong 5", "Subsong 6", "Subsong 7", "Subsong 8", NULL};
#define CTL_LIB_PREV 0x2810L /* I670: the sidebar library filter, previous and next */
#define CTL_LIB_NEXT 0x2811L
#define CTL_SUB_PREV 0x2812L /* I973c: the bar's subsong minus and plus */
#define CTL_SUB_NEXT 0x2813L
#define CTL_EXTRA_BASE 0x2700L /* MUI-P8-1: album and speed buttons of the transport area */



/* I648: the Selecta look. g_look is filled once at open from the txt_theme tokens (the desktop UI's table); an entry with
 * on == 0 leaves the user's MUI background and frame alone. TH_TAGS expands to two tag pairs: MUIA_Background and
 * MUIA_Frame, each TAG_IGNORE when the look is off, so the same call works either way. */
static struct {
    mui_theme_look look;
    int on;
} g_th[MUI_TH_COUNT];
static const uint32_t* g_tokens; /* I667e: the theme tokens for the panel faces; = mui_theme_tokens(), set in mui_theme_init */
static uint32_t g_text_rgb; /* I665: the TEXT token, caption colour of the flat button */

#define TH_TAGS(role, frame_off) \
    g_th[role].on ? (ULONG)MUIA_Background : (ULONG)TAG_IGNORE, g_th[role].on ? (ULONG)g_th[role].look.background : 0UL, \
    (ULONG)MUIA_Frame, g_th[role].on ? (ULONG)g_th[role].look.frame : (ULONG)(frame_off),
#define TH_BG_OR(role, spec) MUIA_Background, g_th[role].on ? (ULONG)g_th[role].look.background : (ULONG)(spec),

/* I666: Selecta's own public screen. MUI maps every colour it is asked for to the nearest pen the screen already has; the
 * Workbench screen (4 colours on the RTG rig, 16 on AGA) holds no dark greys and no soft grey, so surfaces went black and text
 * white. mui_pens_plan_for decides the palette and DrawInfo pens from the desktop UI tokens; here the screen opens with exactly
 * that palette (SA_Colors32, SA_Pens) and every token colour is obtained at exact precision and held, so MUI's own pen requests
 * for the same RGB find them. Native planar modes get 16 colours (chip RAM bandwidth), RTG modes 256. If the screen cannot open,
 * the windows stay on the Workbench screen and the look degrades as before (g_scr stays NULL). */
#define MUI_PUB_NAME "SELECTA"
static struct Screen* g_scr;
static mui_pens_plan g_plan;
static LONG g_pen_held[MUI_PEN_TOTAL];
static int g_pixel_aspect_q8 = 256; /* I949a: pixel height over width x 256 of the opened screen mode, read once in mui_screen_open */
/* I684b: the Workbench mode is a foreign (RTG) one; the own screen keeps that kind, planar stays planar */

/* I972: the own screen's font follows the tier (up_screen_font). MUI's stock objects and the PLAIN AA backend (no
 * ttengine or no Inter) draw in the screen font; without SA_Font they kept the 8 px Workbench font at 800x600. */
static struct TextFont* g_scr_font;
static struct TextAttr g_scr_font_attr;
/* I972c: MUI 3.8 takes its Normal font from MUI prefs, not the screen font, so every label stayed 9 px at 800x600. The root group of each
 * window gets MUIA_Font = the tier TextFont (children inherit); g_scr_font stays open until mui_screen_close, after the app is disposed.
 * No tier font (256-row tier, font missing): TAG_IGNORE, the user's MUI font is untouched. g_font_applied counts the roots that got it. */
static int g_font_applied;
static ULONG mui_tier_font_tag(void) {
    if (g_scr_font == NULL) {
        return (ULONG)TAG_IGNORE;
    }
    g_font_applied++;
    return (ULONG)MUIA_Font;
}
#define TH_FONT mui_tier_font_tag(), (ULONG)g_scr_font,

static void mui_screen_font_close(void) {
    if (g_scr_font != NULL) {
        CloseFont(g_scr_font);
        g_scr_font = NULL;
    }
    if (DiskfontBase != NULL) {
        CloseLibrary(DiskfontBase);
        DiskfontBase = NULL;
    }
}

/* Opens the tier font for a screen of rows x cols; NULL keeps the Workbench font (256-row tier, or the font is missing). */
static struct TextAttr* mui_screen_font_open(int rows, int cols) {
    up_screen_font_t f;
    if (!up_screen_font(up_font_px(rows, cols), &f)) {
        return NULL;
    }
    DiskfontBase = OpenLibrary((CONST_STRPTR) "diskfont.library", 36);
    if (DiskfontBase == NULL) {
        fprintf(stderr, "selecta mui: diskfont.library missing, screen keeps the Workbench font\n");
        return NULL;
    }
    g_scr_font_attr.ta_Name = (STRPTR)f.name;
    g_scr_font_attr.ta_YSize = (UWORD)f.ysize;
    g_scr_font_attr.ta_Style = FS_NORMAL;
    g_scr_font_attr.ta_Flags = 0;
    g_scr_font = OpenDiskFont(&g_scr_font_attr);
    if (g_scr_font == NULL) {
        fprintf(stderr, "selecta mui: %s %d missing, screen keeps the Workbench font\n", f.name, f.ysize);
        mui_screen_font_close();
        return NULL;
    }
    g_scr_font_attr.ta_YSize = g_scr_font->tf_YSize; /* the size diskfont found */
    fprintf(stderr, "selecta mui: screen font %s %d\n", f.name, (int)g_scr_font->tf_YSize);
    return &g_scr_font_attr;
}

static void mui_screen_close(void) {
    int i;
    aatip_drop(NULL); /* I731: the tip window lives on the Selecta screen */
    if (g_scr == NULL) {
        return;
    }
    for (i = 0; i < MUI_PEN_TOTAL; i++) {
        if (g_pen_held[i] >= 0) {
            ReleasePen(g_scr->ViewPort.ColorMap, (ULONG)g_pen_held[i]);
            g_pen_held[i] = -1;
        }
    }
    PubScreenStatus(g_scr, PSNF_PRIVATE);
    if (!CloseScreen(g_scr)) {
        PubScreenStatus(g_scr, 0); /* visitor windows still open: leave the screen public rather than pull it away */
        fprintf(stderr, "selecta mui: screen %s still has visitor windows, left open\n", MUI_PUB_NAME);
        g_scr = NULL;
        return; /* the screen still uses g_scr_font: keep it and diskfont open */
    }
    g_scr = NULL;
    mui_screen_font_close();
}

/* I625a5: sub-phase lines of the UI open phase on the shell's trace clock (sel_ui_open_args.trace), so the --log shows where the
 * seconds inside "UI open returned" go. Silent when the shell gave no trace function or the run has neither --log nor --stats. */
static const sel_host* g_trace_host;
static void (*g_trace_fn)(const sel_host*, const char*);
static void mui_trace(const char* phase) {
    if (g_trace_fn != NULL) {
        g_trace_fn(g_trace_host, phase);
    }
}
/* I1490b S-b: the package's log lines reach mui_trace through a struct Hook (UP_SetLogHook), not a C function pointer. */
static struct Hook g_log_hook;
static ULONG mui_log_hook(struct Hook* hook, Object* obj, const char* line) {
    (void)hook;
    (void)obj;
    mui_trace(line);
    return 0;
}

static void mui_screen_open(const uint32_t* tokens) {
    struct Screen* wb;
    struct DisplayInfo di;
    ULONG mode = INVALID_ID;
    ULONG wb_w = 0, wb_h = 0;
    int foreign = 0;
    mui_screen_plan_t plan;
    struct TextAttr* font;
    ULONG pal[2 + MUI_PEN_TOTAL * 3];
    int i;
    for (i = 0; i < MUI_PEN_TOTAL; i++) {
        g_pen_held[i] = -1;
    }
    wb = LockPubScreen(NULL);
    if (wb != NULL) {
        mode = GetVPModeID(&wb->ViewPort);
        wb_w = (ULONG)wb->Width;
        wb_h = (ULONG)wb->Height;
        memset(&di, 0, sizeof di);
        /* I667n: uaegfx (Picasso96) modes leave DIPF_IS_FOREIGN clear, so the planar 16-pen plan ran on RTG; the bitmap decides too. */
        foreign = mui_screen_is_rtg(mode != (ULONG)INVALID_ID && GetDisplayInfoData(NULL, (UBYTE*)&di, sizeof di, DTAG_DISP, mode) > 0 &&
                                        (di.PropertyFlags & DIPF_IS_FOREIGN) != 0,
                                    (GetBitMapAttr(wb->RastPort.BitMap, BMA_FLAGS) & BMF_STANDARD) != 0,
                                    (uint32_t)GetBitMapAttr(wb->RastPort.BitMap, BMA_DEPTH));
        UnlockPubScreen(NULL, wb);
    }
    g_screen_rtg = foreign;
    if (!mui_pens_plan_for(tokens, &g_plan)) {
        return;
    }
    /* I671: MUI 3.8 refuses a window taller than its screen, and the layout is taller than a 640x256 AGA Workbench. The plan
     * (map/mui_screen.c) keeps the Workbench mode when the layout fits and takes its interlaced variant (height doubled) when
     * it does not; a laced mode the chipset cannot show keeps the Workbench mode and the window failure says why. */
    mui_screen_plan((uint32_t)mode, (uint32_t)wb_w, (uint32_t)wb_h, foreign, &plan);
    fprintf(stderr, "selecta mui: screen plan mode %08lx %lux%lu depth %lu\n", (unsigned long)plan.mode, (unsigned long)plan.width,
            (unsigned long)plan.height, (unsigned long)plan.depth);
    mode = plan.mode;
    /* I949a: the one aspect source; consumers (I949e) read g_pixel_aspect_q8 and never DisplayInfo. */
    g_pixel_aspect_q8 = 256;
    memset(&di, 0, sizeof di);
    if (mode != (ULONG)INVALID_ID && GetDisplayInfoData(NULL, (UBYTE*)&di, sizeof di, DTAG_DISP, mode) > 0) {
        g_pixel_aspect_q8 = up_pixel_aspect_q8((int)di.Resolution.x, (int)di.Resolution.y);
    }
    fprintf(stderr, "selecta mui: pixel aspect %d/256 (resolution %dx%d)\n", g_pixel_aspect_q8, (int)di.Resolution.x, (int)di.Resolution.y);
    pal[0] = ((ULONG)MUI_PEN_TOTAL << 16) | 0u;
    for (i = 0; i < MUI_PEN_TOTAL; i++) {
        pal[1 + i * 3] = g_plan.rgb32[i][0];
        pal[2 + i * 3] = g_plan.rgb32[i][1];
        pal[3 + i * 3] = g_plan.rgb32[i][2];
    }
    pal[1 + MUI_PEN_TOTAL * 3] = 0;
    font = mui_screen_font_open((int)plan.height, (int)plan.width);
    g_scr = OpenScreenTags(NULL, SA_DisplayID, mode, SA_Overscan, OSCAN_TEXT, SA_Depth, (ULONG)plan.depth, SA_Colors32, (ULONG)pal, SA_Pens,
                           (ULONG)g_plan.dri_pens, SA_SharePens, TRUE, SA_PubName, (ULONG)MUI_PUB_NAME, SA_Title, (ULONG) "Selecta",
                           SA_ShowTitle, FALSE, SA_Type, PUBLICSCREEN, font != NULL ? SA_Font : TAG_IGNORE, (ULONG)font, TAG_DONE);
    if (g_scr == NULL) {
        fprintf(stderr, "selecta mui: own screen did not open, using the Workbench screen\n");
        mui_screen_font_close();
        return;
    }
    for (i = 0; i < MUI_PEN_TOTAL; i++) {
        LONG pen = ObtainBestPen(g_scr->ViewPort.ColorMap, g_plan.rgb32[i][0], g_plan.rgb32[i][1], g_plan.rgb32[i][2], OBP_Precision,
                                 PRECISION_EXACT, OBP_FailIfBad, TRUE, TAG_DONE);
        g_pen_held[i] = pen;
        if (pen < 0) {
            fprintf(stderr, "selecta mui: no exact pen for %06x\n", (unsigned)g_plan.rgb[i]);
        }
    }
    /* I685e1 rig check: the package reads the screen's DrawInfo resolution, Selecta its display database entry; this reports both once per open, no fallback. */
    {
        struct DrawInfo* dri = GetScreenDrawInfo(g_scr);
        int dri_q8 = 256;
        if (dri != NULL) {
            dri_q8 = up_pixel_aspect_q8((int)dri->dri_Resolution.X, (int)dri->dri_Resolution.Y);
            FreeScreenDrawInfo(g_scr, dri);
        }
        fprintf(stderr, "mui aspect dri=%d displayinfo=%d mode=0x%08lx\n", dri_q8, g_pixel_aspect_q8, (unsigned long)GetVPModeID(&g_scr->ViewPort));
    }
    PubScreenStatus(g_scr, 0); /* from private to public: MUI windows find it by name */
}
#define TH_SCR (g_scr != NULL ? (ULONG)MUIA_Window_PublicScreen : (ULONG)TAG_IGNORE), (ULONG)MUI_PUB_NAME,

/* I659: MUI never closes a window by itself; the close gadget only sets MUIA_Window_CloseRequest. Every secondary window
 * closes itself on that request (the main window quits the application instead, see the notify in mui_open). */
static void mui_close_on_request(Object* win) {
    DoMethod(win, MUIM_Notify, MUIA_Window_CloseRequest, TRUE, MUIV_Notify_Self, 3, MUIM_Set, MUIA_Window_Open, FALSE);
}

/* Reads the colours of the screen DrawInfo pens and decides the look once for all roles. Runs at window open and again for a live
 * THEME (I676c): the same decision from the tokens in force, the screen already open. */
static void mui_theme_decide(const uint32_t* token) {
    uint32_t pen_rgb[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    int pen;
    struct Screen* scr;
    int i;
    scr = LockPubScreen(g_scr != NULL ? (CONST_STRPTR)MUI_PUB_NAME : NULL);
    if (scr != NULL) {
        struct DrawInfo* dri = GetScreenDrawInfo(scr);
        if (dri != NULL) {
            for (i = 0; i < 8; i++) {
                ULONG rgb[3] = {0, 0, 0};
                GetRGB32(scr->ViewPort.ColorMap, dri->dri_Pens[i], 1, rgb);
                pen_rgb[i] = ((rgb[0] >> 24) << 16) | ((rgb[1] >> 24) << 8) | (rgb[2] >> 24);
            }
            FreeScreenDrawInfo(scr, dri);
        }
        UnlockPubScreen(g_scr != NULL ? (CONST_STRPTR)MUI_PUB_NAME : NULL, scr);
    }
    /* I660: one decision for the whole look (mui_theme_pick_pen over DrawInfo pens 0..7). MUI 3.8 draws object text with
     * screen pens only; ESC plus a pen digit in PreParse picks one. No readable pen: every role stays off and the user's
     * MUI look is untouched. Otherwise all roles are on together and all text uses that pen. The string gadget (FIELD)
     * cannot take pen escapes, so it keeps the user's MUI look. */
    pen = mui_theme_pick_pen(pen_rgb, 8, token);
    g_text_rgb = token[SEL_GUI_TOKEN_TEXT];
    mui_theme_tokens_set(token);
    g_tokens = mui_theme_tokens();
    for (i = 0; i < MUI_TH_COUNT; i++) {
        g_th[i].on = mui_theme_look_for((mui_theme_role)i, token, &g_th[i].look) && pen >= 0 && i != MUI_TH_FIELD;
    }
}

static void mui_theme_init(const sel_ui_open_args* a) {
    txt_theme th;
    int i;
    const char* theme_arg = NULL;
    /* I676: ENV:Selecta/theme (Amarchy writes it), then --theme <file> over it, before any pen is allocated. */
    for (i = 0; a != NULL && i + 1 < a->argc; i++) {
        if (strcmp(a->argv[i], "--theme") == 0) {
            theme_arg = a->argv[i + 1];
        }
    }
    snprintf(g_theme_arg, sizeof g_theme_arg, "%s", theme_arg != NULL ? theme_arg : "");
    mui_font_file_add("Selecta:Fonts/Inter-Regular.ttf"); /* I685e2: Selecta's own font path; "RAM:Inter-Regular.ttf" was only the I665 spike's */
    mui_theme_resolve(&th, MUI_THEME_ENV_PATH, theme_arg); /* I676b: a THEME request made earlier wins over --theme */
    mui_screen_open(th.token);
    mui_trace("ui: screen, font, DrawInfo and pens done (mui_screen_open)");
    mui_theme_decide(th.token);
}

/* I676c: the live THEME. Same palette slots, new colours: the held pens of the own screen are re-loaded in place (SetRGB32), so
 * everything MUI and the stock objects drew with them follows; the AA classes then re-obtain their pens from the stored tokens
 * and redraw (aa_retheme_all). Pen numbers, the window tree, the lists and their rows are untouched: nothing is closed or opened. */
static void mui_live_palette(void* ctx, const uint32_t* tokens) {
    int i;
    (void)ctx;
    if (g_scr != NULL && mui_pens_plan_for(tokens, &g_plan)) {
        for (i = 0; i < MUI_PEN_TOTAL; i++) {
            if (g_pen_held[i] >= 0) {
                SetRGB32(&g_scr->ViewPort, (ULONG)g_pen_held[i], g_plan.rgb32[i][0], g_plan.rgb32[i][1], g_plan.rgb32[i][2]);
            }
        }
    }
    mui_theme_decide(tokens);
}

static void mui_live_classes(void* ctx) {
    (void)ctx;
    aa_retheme_all();
}

static int mui_theme_live_now(void) {
    mui_theme_live_ops ops;
    ops.palette = mui_live_palette;
    ops.classes = mui_live_classes;
    ops.ctx = NULL;
    /* I625a6a: a retheme re-probes the font files (the user may have installed one); the miss memory is otherwise kept per list. */
    mui_fontprobe_reset();
    return mui_theme_apply_live(&ops, MUI_THEME_ENV_PATH, g_theme_arg[0] != '\0' ? g_theme_arg : NULL);
}

/* I1139 (map/mui_text.h): uimodel text is UTF-8, MUI draws Latin-1. Selecta converts on its side of every handoff; the UP- classes
 * (plugins/shared/mcc) take Latin-1 untouched. These are the set calls and the read-back of a string gadget. */
/* I1440q2: opens a URL through openurl.library (URL_OpenA, LVO -30: url in a0, tag list in a1); without the library nothing happens. No SDK header
 * for it ships here, so the call is made by hand. */
static void mui_open_url(const char* url) {
    struct Library* b;
    if (url == NULL || *url == '\0' || (b = OpenLibrary((CONST_STRPTR) "openurl.library", 1)) == NULL) {
        return;
    }
    {
        register struct Library* a6 __asm("a6") = b;
        register const char* a0 __asm("a0") = url;
        register const void* a1 __asm("a1") = NULL;
        register LONG d0 __asm("d0");
        __asm volatile("jsr -30(%%a6)" : "=r"(d0), "+r"(a0), "+r"(a1) : "r"(a6) : "d1", "memory", "cc"); /* d0-d1/a0-a1 scratch per LVO ABI */
        (void)d0;
    }
    CloseLibrary(b);
}

/* I1490b S-b: the up-mcc public form of the old class setters (attributes through SetAttrs). */
static void mui_btn_on(Object* obj, int on) { SetAttrs(obj, UPA_Button_On, (ULONG)(on != 0), TAG_DONE); }
static void mui_btn_alt(Object* obj, int alt) { SetAttrs(obj, UPA_Button_Alt, (ULONG)(alt != 0), TAG_DONE); }
static void mui_btn_caption(Object* obj, const char* caption) { SetAttrs(obj, UPA_Button_Caption, (ULONG)caption, TAG_DONE); }
static void mui_text_raw(Object* obj, const char* contents) { SetAttrs(obj, UPA_Text_Contents, (ULONG)contents, TAG_DONE); }

static void mui_text_set(Object* obj, const char* utf8) {
    char b[MUI_L1_TEXT];
    mui_text_raw(obj, mui_l1(b, sizeof b, utf8));
}

static void mui_caption_set(Object* obj, const char* utf8) {
    char b[MUI_L1_TEXT];
    mui_btn_caption(obj, mui_l1(b, sizeof b, utf8));
}

/* The string gadget's contents (Latin-1 as typed) as UTF-8 in buf[cap]. */
static const char* mui_str_utf8(Object* str, char* buf, size_t cap) {
    ULONG v = 0;
    if (str != NULL) { /* I1337: the command String exists only once its popup was opened */
        GetAttr(MUIA_String_Contents, str, &v);
    }
    mui_l1_to_utf8(buf, cap, v != 0 ? (const char*)v : "");
    return buf;
}

/* I667b (design 2026-10-28-mui-custom-classes.md section 3.1): the one button constructor. Every Selecta button (transport,
 * extras, doors, toolbar, crumbs) is a Selecta_AAButton (mui_aabtn_class.c): flat rounded face in the role and state token
 * colour, baked Lucide icon, antialiased caption. alt_key names a second icon shown after UPA_Button_Alt (play/pause).
 * icon_only buttons (dense rows) draw no caption so their row fits the smallest screen; the label stays the ShortHelp.
 * weight 100 shares the row, 0 sizes the button to its contents. Sizes come from up_metrics. */
static Object* mui_make_button_ex(const char* label, const char* widest, const char* icon_key, const char* alt_key, LONG id, LONG weight, int icon_only, int role, int align, int fixed_w, int fixed_h) {
    mui_aabtn_spec sp;
    sp.caption = label;
    sp.widest = widest;
    sp.help = NULL;
    sp.icon = mui_icon_id(icon_key);
    sp.alt_icon = alt_key != NULL ? mui_icon_id(alt_key) : -1;
    sp.icon_only = icon_only;
    sp.role = role;
    sp.id = id;
    sp.weight = weight;
    sp.selected = 0;
    sp.align = align;
    sp.fixed_w = fixed_w;
    sp.fixed_h = fixed_h;
    return mui_aabtn_new(&sp);
}

/* I973b: an icon-only button of an exact size (the player bar's squares: band.btn_w x band.btn_px), weight 0. */
static Object* mui_make_button_fixed(const char* label, const char* icon_key, const char* alt_key, LONG id, int role, int w, int h) {
    return mui_make_button_ex(label, label, icon_key, alt_key, id, 0, 1, role, MUI_AA_ALIGN_CENTRE, w, h);
}

static Object* mui_make_button_i(const char* label, const char* widest, const char* icon_key, const char* alt_key, LONG id, LONG weight, int icon_only, int role) {
    return mui_make_button_ex(label, widest, icon_key, alt_key, id, weight, icon_only, role, MUI_AA_ALIGN_CENTRE, 0, 0);
}

static Object* mui_make_button_w(const char* label, const char* icon_key, LONG id, LONG weight) {
    return mui_make_button_i(label, NULL, icon_key, NULL, id, weight, 0, MUI_AA_ROLE_GHOST); /* fit: breadcrumb captions change */
}

static Object* mui_make_button_icon(const char* label, const char* icon_key, LONG id) {
    return mui_make_button_i(label, label, icon_key, NULL, id, 100, 1, MUI_AA_ROLE_NORMAL);
}

/* I667b4: a ghost button with icon and caption at the left (sidebar doors). */
static Object* mui_make_button_left(const char* label, const char* icon_key, LONG id) {
    return mui_make_button_ex(label, label, icon_key, NULL, id, 100, 0, MUI_AA_ROLE_GHOST, MUI_AA_ALIGN_LEFT, 0, 0);
}

/* I667b-2 (design 3.1, AACheck): the four prefs checkboxes are Selecta_AAButton objects with role toggle: a rounded box, ACCENT
 * with a check icon when on. MUIA_Selected is the value (mui_p4_pref reads it) and every change returns id. */
static Object* mui_make_check(const char* label, int on, LONG id) {
    mui_aabtn_spec sp;
    sp.caption = label;
    sp.widest = label;
    sp.help = NULL;
    sp.icon = mui_icon_id("check");
    sp.alt_icon = -1;
    sp.icon_only = 1;
    sp.role = MUI_AA_ROLE_TOGGLE;
    sp.id = id;
    sp.weight = 0;
    sp.selected = on;
    sp.align = MUI_AA_ALIGN_CENTRE;
    sp.fixed_w = sp.fixed_h = 0;
    return mui_aabtn_new(&sp);
}

/* I667d (design 3.7): the one text constructor. Every Selecta text line is a Selecta_AAText (mui_aatext_class.c): antialiased in the
 * tone colour (normal TEXT, muted TEXT_MUTED, title TEXT at font + 4 px), aligned and cut with "..." at the width. Labels carry no
 * frame and no field box (I740, like the Mac footer: muted text on the window); the tone of a label comes from mui_pens_label_tone. */
static Object* mui_aatext_cut(const char* contents, const char* widest, int tone, int align, int hidden, int ellipsis) {
    mui_aatext_spec sp;
    sp.contents = contents;
    sp.widest = widest;
    sp.fixed = widest != NULL;
    sp.tone = tone;
    sp.align = align;
    sp.ellipsis = ellipsis;
    sp.frame = (ULONG)MUIV_Frame_None;
    sp.background = 0UL;
    sp.hidden = hidden;
    return mui_aatext_new(&sp);
}

static Object* mui_aatext_sized(const char* contents, const char* widest, int tone, int align, int hidden) {
    return mui_aatext_cut(contents, widest, tone, align, hidden, 1);
}

/* I1357: a text that is never cut. Its minimum width is the whole text, so a dialog sized from its minimum (the sync offer) shows
 * every row in full; the "..." text's minimum is three dots wide and the offer rows opened as "never sy...", "Internet Archi...". */
static Object* mui_aatext_whole(const char* contents, int tone, int align) {
    return mui_aatext_cut(contents, NULL, tone, align, 0, 0);
}

static Object* mui_aatext(const char* contents, int tone, int align, int hidden) {
    return mui_aatext_sized(contents, NULL, tone, align, hidden);
}

/* I730: the one constructor of every dialog window (Settings, Help, the Commands palette). The attributes come from
 * mui_dialog_attrs: on the own screen the window is borderless, untitled, centred and fixed, and the root gets our flat header
 * row (title text + close button; the button takes Esc); on Workbench it keeps the normal borders and title. No per-dialog copy. */
/* I1365: the Commands palette takes this share of the screen width (the Mac palette is 560 px, 87% of a 640 px screen), so command names and hints are not cut. */
#define MUI_PALETTE_W_PCT 88

static Object* mui_dialog_window_w(const char* title, ULONG id, Object* root, int width_pct) {
    mui_window_attrs_t da;
    Object *win, *content = root;
    mui_dialog_attrs(g_scr != NULL, &da);
    if (da.header != 0u) {
        mui_aabtn_spec sp;
        Object *hdr, *close, *col;
        sp.caption = "Close";
        sp.widest = "Close";
        sp.help = "Close (Esc)";
        sp.icon = mui_icon_id("close");
        sp.alt_icon = -1;
        sp.icon_only = 1;
        sp.role = MUI_AA_ROLE_GHOST;
        sp.id = CTL_DLG_CLOSE;
        sp.selected = 0;
        sp.weight = 0;
        sp.align = MUI_AA_ALIGN_CENTRE;
        sp.fixed_w = sp.fixed_h = 0;
        close = mui_aabtn_new_key(&sp, 27UL);
        hdr = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, TAG_DONE);
        col = MUI_NewObject((char*)MUIC_Group, TH_FONT TAG_DONE);
        if (close == NULL || hdr == NULL || col == NULL) {
            return NULL;
        }
        DoMethod(hdr, OM_ADDMEMBER, mui_aatext_whole(title, MUI_AA_TONE_TITLE, MUI_AA_ALIGN_LEFT)); /* I1369: a headline is never cut; the ellipsis text opens at three dots wide */
        DoMethod(hdr, OM_ADDMEMBER, close);
        DoMethod(col, OM_ADDMEMBER, hdr);
        DoMethod(col, OM_ADDMEMBER, root);
        content = col;
        win = MUI_NewObject((char*)MUIC_Window, TH_SCR MUIA_Window_Title, (ULONG)NULL, MUIA_Window_ID, id, MUIA_Window_Borderless, (ULONG)da.borderless,
                            MUIA_Window_DragBar, (ULONG)da.dragbar, MUIA_Window_DepthGadget, (ULONG)da.depthgadget, MUIA_Window_SizeGadget, (ULONG)da.sizegadget,
                            MUIA_Window_CloseGadget, (ULONG)da.closegadget, MUIA_Window_LeftEdge, MUIV_Window_LeftEdge_Centered,
                            MUIA_Window_TopEdge, MUIV_Window_TopEdge_Centered, MUIA_Window_RootObject, (ULONG)content,
                            width_pct > 0 ? MUIA_Window_Width : TAG_IGNORE, (ULONG)MUIV_Window_Width_Screen(width_pct), TAG_DONE);
        if (win != NULL) {
            DoMethod(close, MUIM_Notify, MUIA_Pressed, FALSE, win, 3, MUIM_Set, MUIA_Window_Open, FALSE);
        }
        return win;
    }
    return MUI_NewObject((char*)MUIC_Window, TH_SCR MUIA_Window_Title, da.titled ? (ULONG)mui_l1_keep(title) : (ULONG)NULL, MUIA_Window_ID, id,
                         MUIA_Window_Borderless, (ULONG)da.borderless, MUIA_Window_DragBar, (ULONG)da.dragbar, MUIA_Window_DepthGadget, (ULONG)da.depthgadget,
                         MUIA_Window_SizeGadget, (ULONG)da.sizegadget, MUIA_Window_CloseGadget, (ULONG)da.closegadget, MUIA_Window_RootObject, (ULONG)content,
                         width_pct > 0 ? MUIA_Window_Width : TAG_IGNORE, (ULONG)MUIV_Window_Width_Screen(width_pct), TAG_DONE);
}

static Object* mui_dialog_window(const char* title, ULONG id, Object* root) {
    return mui_dialog_window_w(title, id, root, 0);
}

static Object* mui_make_text_al(mui_state* s, uint32_t attr, const char* initial, mui_label label, int align) {
    snprintf(s->txt_buf[attr], sizeof s->txt_buf[attr], "%s", initial);
    s->txt[attr] = mui_aatext_sized(s->txt_buf[attr], mui_attr_fixwidth(attr), mui_pens_label_tone(label), align, 0);
    return s->txt[attr];
}

static Object* mui_make_text(mui_state* s, uint32_t attr, const char* initial, mui_label label) {
    return mui_make_text_al(s, attr, initial, label, MUI_AA_ALIGN_LEFT);
}


/* I667f (design 3.2): the one slider constructor. Every Selecta slider (volume, seek, settings) is a Selecta_AASlider (mui_aaslider_class.c). */
static Object* mui_make_slider(long lo, long hi, long value, LONG id, long fix_w) {
    mui_aaslider_spec sp;
    sp.fix_w = fix_w;
    sp.lo = lo;
    sp.hi = hi;
    sp.value = value;
    sp.id = id;
    return mui_aaslider_new(&sp);
}

/* I798 (O3): give `obj` the ShortHelp from the one shared tip function (mui_tip) in the persistent buffer of `slot`. */
static void mui_set_tip(mui_state* s, uint32_t slot, Object* obj, uint32_t kind, uint32_t index, const sel_uim_frame* f, int flag) {
    if (s == NULL || obj == NULL || slot >= MUI_TS_COUNT) {
        return;
    }
    if (mui_tip(kind, index, f, flag, s->tip[slot], sizeof s->tip[slot]) > 0u) {
        char l1[sizeof s->tip[slot]];
        if (mui_l1(l1, sizeof l1, s->tip[slot]) == l1) { /* I1139: the tip buffer is rebuilt on every call, so convert it in place */
            memcpy(s->tip[slot], l1, sizeof l1);
        }
        SetAttrs(obj, MUIA_ShortHelp, (ULONG)s->tip[slot], TAG_DONE);
    }
}

/* I667e (design 3.8): the one panel constructor. Every Selecta panel group is a Selecta_AAPanel (mui_aapanel_class.c): a rounded face in
 * the role token colour (panel, surface, raised) over the window background. fixed_px > 0 is the square art frame. */
/* I671/I949b/I949c: the size of the screen the window opens on (the own SELECTA screen, else the default public screen) and whether
 * it is a user-chosen interlaced mode. 1280x720 when no screen can be locked. */
static void mui_screen_size(uint32_t* w, uint32_t* h, int* laced) {
    struct Screen* scr = g_scr != NULL ? g_scr : LockPubScreen(NULL);
    *w = 1280u;
    *h = 720u;
    *laced = 0;
    if (scr != NULL) {
        *w = (uint32_t)scr->Width;
        *h = (uint32_t)scr->Height;
        *laced = !g_screen_rtg && ((uint32_t)GetVPModeID(&scr->ViewPort) & MUI_MODE_LACE) != 0u;
        if (scr != g_scr) {
            UnlockPubScreen(NULL, scr);
        }
    }
}

/* I949c: the screen is the compact class (map/mui_layout.c mui_layout_compact): its sidebar is the door rail. */
static int mui_screen_compact(void) {
    uint32_t w, h;
    int laced;
    mui_screen_size(&w, &h, &laced);
    return mui_layout_compact(w, mui_layout_rows(h, laced), g_screen_rtg ? SEL_UIM_TIER_DEFAULT : SEL_UIM_TIER_BITMAP) != 0u;
}

/* I1341: the screen can never show the detail column, so Now Playing is a main page (map/mui_layout.c mui_layout_np_page). */
static int mui_screen_np_page(void) {
    uint32_t w, h;
    int laced;
    mui_screen_size(&w, &h, &laced);
    return mui_layout_np_page(w, mui_layout_rows(h, laced), g_screen_rtg ? SEL_UIM_TIER_DEFAULT : SEL_UIM_TIER_BITMAP) != 0u;
}

/* fixed_h 0: the fixed frame is square; I949d: the compact player's art frame has its own height (tall pixels). */
static Object* mui_aapanel_wh(int role, int fixed_px, int fixed_h) {
    mui_aapanel_spec sp;
    sp.tokens = g_tokens;
    sp.role = role;
    sp.fixed_px = fixed_px;
    sp.fixed_h = fixed_h;
    return mui_aapanel_new(&sp);
}

static Object* mui_aapanel(int role, int fixed_px) {
    return mui_aapanel_wh(role, fixed_px, 0);
}

/* I793 (drift doc S3 to S9): the sidebar slot content. Everything shown comes from mui_sidebar_build (map/mui_sidebar.c): the doors
 * (Browse Folders left out, the header opens that page), the Your Library header with Create Playlist and Expand, the kind chips,
 * the item rows, the empty state and the Create your first playlist card. CTL_SIDE_BASE + MUI_SIDE_* routes the presses. */
static void mui_side_add(Object* g, Object* o) {
    if (o != NULL) {
        DoMethod(g, OM_ADDMEMBER, o);
    }
}

/* One left aligned sidebar line (a text of the sidebar model) and one left aligned button; each is one construction site. */
static void mui_side_text(Object* g, const char* text, int tone) {
    mui_side_add(g, mui_aatext(text, tone, MUI_AA_ALIGN_LEFT, 0));
}

/* I1166b: one table line of the expanded sidebar, four cells; the title cell is twice as wide as the others. */
static void mui_side_cells(Object* g, const char* a, const char* b, const char* c, const char* d, int tone, LONG id) {
    Object* row = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, TAG_DONE);
    const char* txt[4];
    uint32_t k;
    txt[0] = a; txt[1] = b; txt[2] = c; txt[3] = d;
    if (row == NULL) {
        return;
    }
    for (k = 0; k < 4u; k++) {
        Object* t = k == 0u && id != 0 ? mui_make_button_left(txt[k], NULL, id) : mui_aatext(txt[k], tone, MUI_AA_ALIGN_LEFT, 0); /* I1480: the title cell is the row's click */
        if (t != NULL) {
            SetAttrs(t, MUIA_HorizWeight, k == 0u ? 200 : 100, TAG_DONE);
            DoMethod(row, OM_ADDMEMBER, t);
        }
    }
    DoMethod(g, OM_ADDMEMBER, row);
}

static void mui_side_button(Object* g, const char* label, LONG id) {
    mui_side_add(g, mui_make_button_left(label, NULL, id));
}
static void mui_lib_press(mui_state* s, int dir, int chip);
static Object* mui_sidebar_dyn(const mui_sidebar_model* m);

/* I669: the dynamic part of the sidebar, S5 to S9, built from the model alone. I1092c: the part is a scrolled virtual group: a plain
 * group asks for the height of every library row, so with a few playlists the sidebar alone pushed the full layout's minimum to
 * 638 rows and the 800x600 screen refused it (the open ladder fell to the mini layout). A scrolled group asks for scroll bars only. */
static Object* mui_sidebar_dyn(const mui_sidebar_model* m) {
    Object* d = MUI_NewObject((char*)MUIC_Group, TAG_DONE); /* I1351: mui_aa_scrollgroup_new adds the Virtgroup */
    uint32_t i;
    if (d == NULL) {
        return NULL;
    }
    if (m->chip_single) { /* S5, chips do not fit: one label naming the filter in force between Previous and Next, the label takes no click (I669) */
        Object* row = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, TAG_DONE);
        if (row != NULL) {
            DoMethod(row, OM_ADDMEMBER, mui_make_button_icon(m->chip_left_name, m->chip_left_clear ? "close" : "prev_album", CTL_LIB_PREV));
            mui_side_add(row, mui_aatext(m->chip_label, MUI_AA_TONE_NORMAL, MUI_AA_ALIGN_CENTRE, 0));
            DoMethod(row, OM_ADDMEMBER, mui_make_button_icon("Next Filter", "next_album", CTL_LIB_NEXT));
            DoMethod(d, OM_ADDMEMBER, row);
        }
    } else { /* S5, chips fit: one row, a click toggles the filter */
        Object* row = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, TAG_DONE);
        for (i = 0; row != NULL && i < SEL_UIM_SIDE_CHIPS; i++) {
            if (m->chip_shown[i]) {
                mui_side_button(row, m->chip[i], CTL_SIDE_BASE + MUI_SIDE_CHIP + (LONG)i);
            }
        }
        mui_side_add(d, row);
    }
    if (m->wide) {
        mui_side_cells(d, m->head[0], m->head[1], m->head[2], m->head[3], MUI_AA_TONE_MUTED, 0);
    }
    for (i = 0; i < m->row_n; i++) { /* S6: mark, title, subtitle; the model rows are the filtered rows, the only row list */
        char line[200];
        snprintf(line, sizeof line, "%s  %s  %s", m->row[i].mark, m->row[i].title, m->row[i].subtitle);
        if (m->wide) { /* I1166b: Expand Library, the table: Title | Type | Date Added | Played (the Mac side_table rows) */
            mui_side_cells(d, line, m->row[i].type, m->row[i].added, m->row[i].played, MUI_AA_TONE_NORMAL, CTL_SIDE_BASE + MUI_SIDE_ROW + (LONG)i);
        } else {
            mui_side_button(d, line, CTL_SIDE_BASE + MUI_SIDE_ROW + (LONG)i); /* I1480: a row opens its item page, desktop side_row_open */
        }
    }
    if (m->empty[0] != '\0') { /* S8 */
        mui_side_text(d, m->empty, MUI_AA_TONE_MUTED);
    }
    if (m->card) { /* S9 */
        mui_side_text(d, m->card_title, MUI_AA_TONE_TITLE);
        mui_side_text(d, m->card_body, MUI_AA_TONE_MUTED);
        mui_side_button(d, m->card_button, CTL_SIDE_BASE + MUI_SIDE_CARD);
    }
    DoMethod(d, OM_ADDMEMBER, MUI_NewObject((char*)MUIC_Rectangle, TAG_DONE));
    return mui_aa_scrollgroup_new(d, 0); /* I1351: our AAScroller, not the stock Scrollgroup bar */
}

/* The model of the sidebar for the filter in force: the rows are s->side_items, passed by sel_uim_lfilter_pass (mui_sidebar_fill). */
static void mui_sidebar_model_for(mui_state* s, int top_bar, mui_sidebar_model* m) {
    mui_sidebar_in in;
    memset(&in, 0, sizeof in);
    in.top_bar = top_bar;
    in.bitmap = 0;
    in.rail = s != NULL && s->side_rail; /* I949c */
    in.chip = s != NULL ? s->lib_filter : 0u;
    in.wide = s != NULL && s->lay.side_wide; /* I1166b: Expand Library */
    in.now = (int64_t)time(NULL);
    in.chips_single = mui_sidebar_chips_single(!g_screen_rtg, s != NULL && s->lay.weight_w[MUI_SLOT_SIDEBAR] > 0u ? s->lay.weight_w[MUI_SLOT_SIDEBAR] : 0u, g_pixel_aspect_q8);
    in.filter = "";
    in.item_n = s != NULL ? s->side_item_n : 0u;
    in.items = s != NULL ? s->side_items : NULL;
    mui_sidebar_build(&in, m);
    if (s != NULL) {
        s->side_single = m->chip_single;
    }
}

static Object* mui_sidebar_group(mui_state* s, int top_bar) {
    Object* g = mui_aapanel(MUI_AA_PANEL_PANEL, 0);
    mui_sidebar_model m;
    Object* hd;
    uint32_t i, k;
    if (g == NULL) {
        return NULL;
    }
    if (s != NULL) {
        s->side_top_bar = top_bar;
        s->side_rail = mui_screen_compact(); /* I949c: the compact class builds the door rail, not the Your Library block */
        s->side_item_n = s->side_rail ? 0u : sel_uim_lfilter_pass(s->engine, s->lib_filter, s->side_items, MUI_SIDEBAR_ROWS, NULL); /* the shared filter pass */
    }
    mui_sidebar_model_for(s, top_bar, &m);
    if (m.rail) { /* I949c: the rail packs the doors one pixel apart (the Mac layout is the structure reference, not the spacing) */
        SetAttrs(g, MUIA_Group_Spacing, MUI_RAIL_SPACING, TAG_DONE);
    }
    hd = m.rail ? NULL : MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, TAG_DONE); /* S1: the brand, an accent logo tile then the name (draw_sidebar) */
    if (hd != NULL) {
        if (m.brand_icon[0] != '\0') {
            mui_side_add(hd, mui_make_button_i(m.brand, m.brand, m.brand_icon, NULL, 0, 0, 1, MUI_AA_ROLE_ACCENT)); /* id 0: not a control */
        }
        mui_side_text(hd, m.brand, MUI_AA_TONE_TITLE);
        DoMethod(g, OM_ADDMEMBER, hd);
    }
    for (k = 0; k < m.door_n; k++) { /* S3 */
        i = m.door[k];
        Object* b = mui_make_button_left(mui_door_label(i), sel_uim_door_at(i)->page, CTL_DOOR_BASE + (LONG)i);
        if (s != NULL && i < MUI_SIDEBAR_DOORS) {
            s->door_btn[i] = b; /* S2: lit by mui_route_sync */
            mui_set_tip(s, MUI_TS_DOOR + i, b, MUI_TIP_DOOR, i, NULL, 0);
            SetAttrs(b, UPA_Shared_Side, MUI_AA_TIP_RIGHT, TAG_DONE); /* I731: the sidebar door tip opens beside the door, not over the next one */
        }
        mui_side_add(g, b);
    }
    if (m.rail) {
        /* I963: the doors have a bounded maximum height, and a horizontal MUI group takes the smallest maximum height of its
         * children: without a stretchable child the rail capped the whole body row (and the window) at the doors' height,
         * so the compact window stopped at 184 of 256 rows. The full sidebar ends in the same filler (mui_sidebar_dyn). */
        DoMethod(g, OM_ADDMEMBER, MUI_NewObject((char*)MUIC_Rectangle, TAG_DONE));
    }
    hd = m.rail ? NULL : MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, TAG_DONE); /* S4: title, Create Playlist, Expand */
    if (hd != NULL) {
        Object* t = mui_make_button_ex(m.title, m.title, "library", NULL, CTL_SIDE_BASE + MUI_SIDE_TITLE, 100, 0, MUI_AA_ROLE_GHOST, MUI_AA_ALIGN_LEFT, 0, 0);
        Object* c = mui_make_button_ex(m.create, m.create, "New Playlist", NULL, CTL_SIDE_BASE + MUI_SIDE_CREATE, 0, 1, MUI_AA_ROLE_GHOST, MUI_AA_ALIGN_CENTRE, 0, 0);
        Object* x = mui_make_button_ex(m.expand, m.expand, "nav_forward", "nav_back", CTL_SIDE_BASE + MUI_SIDE_EXPAND, 0, 1, MUI_AA_ROLE_GHOST, MUI_AA_ALIGN_CENTRE, 0, 0);
        if (t != NULL) { DoMethod(hd, OM_ADDMEMBER, t); }
        if (c != NULL) { DoMethod(hd, OM_ADDMEMBER, c); }
        if (x != NULL) { DoMethod(hd, OM_ADDMEMBER, x); }
        if (s != NULL) { s->side_expand_btn = x; if (x != NULL) { mui_btn_alt(x, s->lay.side_wide != 0u); } }
        DoMethod(g, OM_ADDMEMBER, hd);
    }
    if (s != NULL && !m.rail) {
        s->side_dyn = mui_sidebar_dyn(&m);
        mui_side_add(g, s->side_dyn);
    }
    return g;
}

/* MUI-P8-1: the album and speed buttons, one row under the transport row. Labels and help come from the action table
 * (mui_extra_*); a press goes through mui_action_fire in mui_control_fire. */
static int mui_p8_send(void* ctx, const char* line) {
    return mui_engine_line((mui_state*)ctx, line);
}

/* I973c (design 2026-11-02-I973-mui-player-bar-design.md sections 3, 4, 6a): the player bar is ONE row, for the bitmap screen and RTG alike.
 * Left to right: art and titles (only when the band says so), the subsong group (hidden until the song has subsongs), five square transport
 * icons (Random, Previous, Play, Next, Repeat; no Stop), the clock, the seek slider (the only child that stretches), the length, the speaker
 * and the volume slider. Every size comes from mui_player_band (map layer); the group height is fixed so every child sits on the centre line. */
static Object* mui_player_group(mui_state* s) {
    sel_uim_frame zero;
    Object *g, *bar, *tr, *art, *titles, *left, *sub, *sub_prev, *sub_next, *speaker;
    mui_player_band_t band;
    uint32_t k;
    memset(&zero, 0, sizeof zero);
    {
        uint32_t sw, sh;
        int laced;
        mui_screen_size(&sw, &sh, &laced);
        mui_player_band(&band, mui_screen_compact() ? 1u : 0u, g_pixel_aspect_q8, sw, (uint32_t)up_font_px((int)mui_layout_rows(sh, laced), (int)sw)); /* I949d, I973a */
    }
    g = mui_aapanel(MUI_AA_PANEL_SURFACE, 0);
    bar = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, MUIA_Group_Spacing, (ULONG)band.gap, TAG_DONE);
    tr = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, MUIA_Group_Spacing, (ULONG)band.btn_gap, MUIA_Weight, 0, TAG_DONE);
    sub = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, MUIA_Group_Spacing, (ULONG)band.btn_gap, MUIA_Weight, 0, MUIA_ShowMe, FALSE, TAG_DONE);
    if (g == NULL || bar == NULL || tr == NULL || sub == NULL) {
        return NULL;
    }
    SetAttrs(g, MUIA_FixHeight, (ULONG)band.height, TAG_DONE);
    if (band.show_left) {
        art = mui_aapanel_wh(MUI_AA_PANEL_RAISED, (int)band.art_w, (int)band.art_h);
        titles = MUI_NewObject((char*)MUIC_Group, MUIA_Weight, 0, MUIA_FixWidth, (ULONG)MUI_PLAYER_TITLES_W, TAG_DONE);
        left = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, MUIA_Group_Spacing, (ULONG)band.gap, MUIA_Weight, 0, TAG_DONE);
        if (art == NULL || titles == NULL || left == NULL) {
            return NULL;
        }
        s->bar_cover = mui_canvas_cover_new(g_screen_rtg); /* I1399d: a group needs one child; the cover canvas is the art */
        DoMethod(art, OM_ADDMEMBER, s->bar_cover != NULL ? s->bar_cover : MUI_NewObject((char*)MUIC_Rectangle, TAG_DONE));
        DoMethod(titles, OM_ADDMEMBER, mui_make_text(s, MUI_ATTR_TITLE, "No song", MUI_LBL_TITLE));
        DoMethod(titles, OM_ADDMEMBER, mui_make_text(s, MUI_ATTR_ARTIST, "", MUI_LBL_ARTIST));
        DoMethod(left, OM_ADDMEMBER, art);
        DoMethod(left, OM_ADDMEMBER, titles);
        DoMethod(bar, OM_ADDMEMBER, left);
    }
    sub_prev = mui_make_button_fixed("Previous Subsong", "minus", NULL, CTL_SUB_PREV, MUI_AA_ROLE_NORMAL, (int)band.btn_w, (int)band.btn_px);
    sub_next = mui_make_button_fixed("Next Subsong", "plus", NULL, CTL_SUB_NEXT, MUI_AA_ROLE_NORMAL, (int)band.btn_w, (int)band.btn_px);
    s->sub_buf[0] = '\0';
    s->sub_txt = mui_aatext_sized(s->sub_buf, "Subsong 00/00", /* I1464 */ mui_pens_label_tone(MUI_LBL_CLOCK), MUI_AA_ALIGN_CENTRE, 0);
    if (sub_prev == NULL || sub_next == NULL || s->sub_txt == NULL) {
        return NULL;
    }
    SetAttrs(sub_prev, MUIA_ShortHelp, (ULONG) "Previous subsong", TAG_DONE);
    SetAttrs(sub_next, MUIA_ShortHelp, (ULONG) "Next subsong", TAG_DONE);
    DoMethod(sub, OM_ADDMEMBER, sub_prev);
    DoMethod(sub, OM_ADDMEMBER, s->sub_txt);
    DoMethod(sub, OM_ADDMEMBER, sub_next);
    s->sub_grp = sub;
    s->sub_shown = 0u;
    DoMethod(bar, OM_ADDMEMBER, sub);
    for (k = 0; k < band.n_transport; k++) {
        uint32_t i = mui_player_transport_at(k);
        s->btn_label[i] = mui_transport_label(i, &zero);
        s->btn[i] = mui_make_button_fixed(s->btn_label[i], mui_transport_action(i, &zero), i == MUI_BTN_PLAY ? "pause" : NULL, CTL_BTN_BASE + (LONG)i,
                                          i == MUI_BTN_PLAY ? MUI_AA_ROLE_ACCENT : MUI_AA_ROLE_NORMAL, (int)band.btn_w, (int)band.btn_px);
        if (s->btn[i] != NULL) {
            mui_set_tip(s, MUI_TS_BTN + i, s->btn[i], MUI_TIP_TRANSPORT, i, &zero, 0);
            DoMethod(tr, OM_ADDMEMBER, s->btn[i]);
        }
    }
    DoMethod(bar, OM_ADDMEMBER, tr);
    s->seek = mui_make_slider(0, MUI_SEEK_MAX, 0, CTL_SEEK, 0);
    s->vol = mui_make_slider(0, MUI_VOLUME_MAX, 0, CTL_VOLUME, MUI_VOLUME_FIX_W);
    speaker = mui_make_button_fixed("Volume", "volume-2", NULL, 0, MUI_AA_ROLE_GHOST, (int)band.btn_w, (int)band.btn_px); /* an indicator: no mute action exists */
    if (s->seek == NULL || s->vol == NULL || speaker == NULL) {
        return NULL;
    }
    mui_set_tip(s, MUI_TS_SEEK, s->seek, MUI_TIP_SEEK, 0, NULL, 0);
    mui_set_tip(s, MUI_TS_VOL, s->vol, MUI_TIP_VOLUME, 0, NULL, 0);
    DoMethod(bar, OM_ADDMEMBER, mui_make_text_al(s, MUI_ATTR_CLOCK, "0:00 ", MUI_LBL_CLOCK, MUI_AA_ALIGN_RIGHT));
    DoMethod(bar, OM_ADDMEMBER, s->seek);
    DoMethod(bar, OM_ADDMEMBER, mui_make_text_al(s, MUI_ATTR_LENGTH, "0:00 ", MUI_LBL_LENGTH, MUI_AA_ALIGN_LEFT));
    DoMethod(bar, OM_ADDMEMBER, speaker);
    DoMethod(bar, OM_ADDMEMBER, s->vol); /* I717: volume at the right end of the bar, like the Mac player bar */
    DoMethod(g, OM_ADDMEMBER, bar);
    return g;
}

/* I973c: show or hide the bar's subsong group and keep its "Subsong n/m" label on the frame. The text is touched only when it changes. */
static void mui_subsong_sync(mui_state* s, const sel_uim_frame* f) {
    char label[sizeof s->sub_buf];
    uint32_t show = mui_subsong_label(f->subsong, f->subsong_count, label, sizeof label);
    if (s->sub_grp == NULL) {
        return;
    }
    if (show && strcmp(label, s->sub_buf) != 0) {
        snprintf(s->sub_buf, sizeof s->sub_buf, "%s", label);
        mui_text_set(s->sub_txt, s->sub_buf);
    }
    if (show != s->sub_shown) {
        s->sub_shown = show;
        set(s->sub_grp, MUIA_ShowMe, show ? TRUE : FALSE);
    }
}

/* MUI-P3-4: the List's display hook. The entry is the row's cell array; a NULL entry asks for the column titles
 * (title row on). The columns shown are mui_columns_for(breakpoint): the rest are hidden by width. */
static struct Hook g_list_hook;
static uint32_t g_list_hook_calls;
/* The text of column `col` of a row's cells. */
static const char* mui_cell_col(const mui_cells* cells, uint8_t col) {
    return col == MUI_COL_TITLE ? cells->title : col == MUI_COL_ARTIST ? cells->artist : col == MUI_COL_ALBUM ? cells->extra.album : col == MUI_COL_LENGTH ? cells->extra.length : cells->extra.format;
}

static ULONG mui_list_display(struct Hook* hook, char** array, mui_cells* cells) {
    static const char* const titles[MUI_COL_COUNT] = {"Title", "Artist", "Album", "Length", "Format"};
    uint8_t cols[MUI_COL_COUNT];
    uint32_t n = mui_columns_for(g_state.col_bp, cols), k;
    (void)hook;
    g_list_hook_calls++;
    for (k = 0; k < n; k++) {
        const char* t = cells == NULL ? titles[cols[k]] : mui_cell_col(cells, cols[k]);
        array[k] = (char*)t;
    }
    return 0;
}

/* The column titles the display hook returns (cells NULL), joined by '|': the rig's read-back of the header row (ui_list header=). */
static void mui_list_header(char* out, size_t cap) {
    char* arr[MUI_COL_COUNT];
    uint32_t k, n = mui_columns_for(g_state.col_bp, (uint8_t[MUI_COL_COUNT]){0});
    size_t used = 0;
    out[0] = '\0';
    for (k = 0; k < MUI_COL_COUNT; k++) {
        arr[k] = (char*)"";
    }
    (void)mui_list_display(&g_list_hook, arr, NULL);
    g_list_hook_calls--; /* a read-back is not a display call */
    for (k = 0; k < n && used + 1u < cap; k++) {
        used += (size_t)snprintf(out + used, cap - used, "%s%s", k > 0 ? "|" : "", arr[k]);
    }
}

/* I733: the search field hint, from the shared model; the top bar form on the RTG tier, else the facet form. */
static const char* mui_search_hint(void) {
    static char hint[48];
    sel_uim_search_hint(g_screen_rtg, sel_uim_search_facets, SEL_UIM_SEARCH_FACETS, hint, sizeof hint);
    return hint;
}

/* MUI-P3-1: the 3.8 Listview with its plain List (the back end mui_list_backend_pick gives without NList). */
/* I1337b: a field is a wrapper group; the window focus lives on its inner String (UPA_Field_String), so activating the wrapper does nothing. */
static void mui_field_activate(Object* win, Object* field) {
    ULONG str = 0;
    set(field, UPA_Field_EscClose, TRUE); /* I1360: Esc in a popup's field closes the popup (the String eats it before the Close button's key) */
    GetAttr(UPA_Field_String, field, &str);
    set(win, MUIA_Window_ActiveObject, str != 0 ? str : (ULONG)field);
}

static Object* mui_make_string_s(LONG id, int max_w, const char* placeholder, int secret) {
    /* I667h (design 3.4): every string gadget is a Selecta_AAField (mui_aafield_class.c). */
    mui_aafield_spec sp;
    sp.tokens = g_tokens;
    sp.maxlen = 159;
    sp.id = id;
    sp.max_w = max_w;
    sp.placeholder = placeholder;
    sp.secret = secret; /* I1469m: the account password shows dots */
    return mui_aafield_new(&sp);
}

static Object* mui_make_string(LONG id, int max_w, const char* placeholder) {
    return mui_make_string_s(id, max_w, placeholder, 0);
}

/* I684a: the initial entry goes in at OM_NEW. Setting the active entry before the object is in the application tree fires the
 * MUIV_Notify_Application notification with no global info yet; MUI then reads the application through a NULL pointer and
 * the Amiga crashed at start whenever the saved visualizer (or a settings cycle) was not the first entry. */
static Object* mui_make_cycle(const char* const* entries, LONG active, LONG id) {
    /* I667g (design 3.3): every cycle is a Selecta_AACycle (mui_aacycle_class.c). */
    mui_aacycle_spec sp;
    sp.entries = entries;
    sp.active = active;
    sp.id = id;
    return mui_aacycle_new(&sp);
}

/* I1336: the search field is a Selecta_AAField whose wrapper notifies Return only, so typing never reached the engine and the field looked dead.
 * A second ReturnID on the inner String contents (P4_SEARCHLIVE) sends the LOCAL search lines per change, as the desktop twin does; the online
 * From <source> sections stay on Return (I1019g: no library job thread on Amiga). */
static void mui_search_live_notify(Object* field) {
    ULONG str = 0;
    if (field == NULL) {
        return;
    }
    GetAttr(UPA_Field_String, field, &str);
    if (str != 0) {
        DoMethod((Object*)str, MUIM_Notify, MUIA_String_Contents, MUIV_EveryTime, MUIV_Notify_Application, 2, MUIM_Application_ReturnID,
                 (ULONG)(CTL_P4_BASE + P4_SEARCHLIVE));
    }
}

/* I1442b: the drill find field notifies per change (CTL_COL_FIND); mui_drill_find_tick applies it after a short pause. */
static void mui_find_live_notify(Object* field) {
    ULONG str = 0;
    if (field == NULL) {
        return;
    }
    GetAttr(UPA_Field_String, field, &str);
    if (str != 0) {
        DoMethod((Object*)str, MUIM_Notify, MUIA_String_Contents, MUIV_EveryTime, MUIV_Notify_Application, 2, MUIM_Application_ReturnID, (ULONG)CTL_COL_FIND);
    }
}

/* LIST-FILTERS-D4F7e: the Playlists list (SEL_VIEW_FOLDERS) and the Queue filter their window rows by the field text. The field row shows on those two
 * sources only; a source change clears the text. mui_lf_apply then drops the entries that do not match (sel_uim_lfilter_match on the row label) and
 * moves *active with them; each entry keeps its window index, so a click maps through mui_lf_row. Window rows only: the engine windows the view. */
static int mui_lf_on(uint32_t source) {
    return source == (uint32_t)SEL_VIEW_FOLDERS || source == (uint32_t)SEL_VIEW_QUEUE;
}
static void mui_lf_sync(mui_state* s, uint32_t source) {
    int on = mui_lf_on(source);
    if (s->lf_src != source) {
        s->lf_src = source;
        s->drl_find_due = 0u;
        if (s->lf_text[0] != '\0') {
            s->lf_text[0] = '\0';
            s->list_sig = 0u;
        }
        SetAttrs(s->lf_find, MUIA_String_Contents, (ULONG) "", TAG_DONE);
    }
    if (on && s->drl_find_due != 0u && (int32_t)(mui_now_ms() - s->drl_find_due) >= 0) {
        s->drl_find_due = 0u;
        mui_str_utf8(s->lf_find, s->lf_text, sizeof s->lf_text);
        s->list_sig = 0u;
    }
    if (mui_flag_commit(&s->lf_show, on)) {
        ULONG par = 0;
        GetAttr(MUIA_Parent, s->lf_row, &par);
        if (par != 0) {
            DoMethod((Object*)par, MUIM_Group_InitChange);
        }
        set(s->lf_row, MUIA_ShowMe, on ? TRUE : FALSE);
        if (par != 0) {
            DoMethod((Object*)par, MUIM_Group_ExitChange);
        }
    }
}
static uint32_t mui_lf_apply(const mui_state* s, uint32_t source, mui_list_entry* e, uint32_t n, int32_t* active) {
    uint32_t i, k = 0;
    int32_t act = -1;
    if (!mui_lf_on(source) || s->lf_text[0] == '\0') {
        return n;
    }
    for (i = 0; i < n; i++) {
        if (sel_uim_lfilter_match(e[i].label, s->lf_text)) {
            if ((int32_t)i == *active) {
                act = (int32_t)k;
            }
            if (k != i) {
                e[k] = e[i];
            }
            k++;
        }
    }
    *active = act;
    return k;
}

/* I615d (design 8.3): the window-wide top bar of the DEFAULT tier, centred like topbar_compute: Home (round icon button), the search field
 * and Browse joined to its right end by a 1 px divider. Built only on an RTG screen; on the bitmap tier the slot is an empty hidden group
 * (the search field then stays in the tool row). One search String and one control id (CTL_P4_BASE + P4_SEARCH) either way. */
static Object* mui_topbar_group(mui_state* s) {
    static char div_spec[40];
    Object* g = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, TAG_DONE);
    if (g == NULL || !g_screen_rtg) {
        return g;
    }
    s->str_search = mui_make_string(CTL_P4_BASE + P4_SEARCH, (int)SEL_UIM_TOPBAR_FIELD_MAX, mui_search_hint());
    mui_search_live_notify(s->str_search);
    mui_set_tip(s, MUI_TS_SEARCH, s->str_search, MUI_TIP_SEARCH, 0, NULL, 0);
    mui_theme_bg_spec(g_tokens[SEL_GUI_TOKEN_DIVIDER], div_spec, sizeof div_spec);
    DoMethod(g, OM_ADDMEMBER, MUI_NewObject((char*)MUIC_Rectangle, TAG_DONE));
    s->nav_back = mui_make_button_i("Back", "Back", "nav_back", NULL, CTL_NAV_BACK, 0, 1, MUI_AA_ROLE_NORMAL); /* I794 (T1): ahead of Home */
    s->nav_fwd = mui_make_button_i("Forward", "Forward", "nav_forward", NULL, CTL_NAV_FWD, 0, 1, MUI_AA_ROLE_NORMAL);
    if (s->nav_back != NULL && s->nav_fwd != NULL) {
        set(s->nav_back, MUIA_Disabled, TRUE);
        set(s->nav_fwd, MUIA_Disabled, TRUE);
        DoMethod(g, OM_ADDMEMBER, s->nav_back);
        DoMethod(g, OM_ADDMEMBER, s->nav_fwd);
    }
    DoMethod(g, OM_ADDMEMBER, mui_make_button_i("Home", "Home", "home", NULL, CTL_DOOR_BASE + 0, 0, 1, MUI_AA_ROLE_NORMAL));
    if (s->str_search != NULL) {
        DoMethod(g, OM_ADDMEMBER, s->str_search);
    }
    DoMethod(g, OM_ADDMEMBER, MUI_NewObject((char*)MUIC_Rectangle, MUIA_FixWidth, 1, MUIA_Background, (ULONG)div_spec, TAG_DONE));
    DoMethod(g, OM_ADDMEMBER, mui_make_button_i("Browse", "Browse", "library", NULL, CTL_TOPBAR_BROWSE, 0, 1, MUI_AA_ROLE_NORMAL));
    DoMethod(g, OM_ADDMEMBER, MUI_NewObject((char*)MUIC_Rectangle, TAG_DONE));
    s->acct_btn = mui_make_button_i("Log In", NULL, NULL, NULL, CTL_ACCT_OPEN, 0, 0, MUI_AA_ROLE_NORMAL); /* I1469m: the Mac avatar; the name once logged in */
    if (s->acct_btn != NULL) {
        DoMethod(g, OM_ADDMEMBER, s->acct_btn);
    }
    s->pal_btn = mui_make_button_i("Commands", "Commands", "Help", NULL, CTL_PAL_BTN, 0, 1, MUI_AA_ROLE_NORMAL); /* I798 (O1) */
    s->np_btn = mui_make_button_i(sel_uim_tip_np_panel(0), sel_uim_tip_np_panel(0), "nav_forward", "nav_back", CTL_NP_TOGGLE, 0, 1, MUI_AA_ROLE_NORMAL); /* I798 (T2, R3): the right end */
    if (s->pal_btn != NULL) {
        mui_set_tip(s, MUI_TS_PAL, s->pal_btn, MUI_TIP_PALETTE, 0, NULL, 0);
        DoMethod(g, OM_ADDMEMBER, s->pal_btn);
    }
    if (s->np_btn != NULL) {
        mui_set_tip(s, MUI_TS_NP, s->np_btn, MUI_TIP_NP_PANEL, 0, NULL, (int)s->lay.detail_hidden);
        DoMethod(g, OM_ADDMEMBER, s->np_btn);
    }
    return g;
}

/* I1366: the borderless main window (D-M4-3) has no close gadget, so a Close button sits in the upper left corner, left of the top bar.
 * One row with the top bar on RTG; on the bitmap tier the top bar is hidden and the row holds the button alone. A press asks the quit confirm
 * through the Esc requester (mui_io_new_input).
 * I1370: the row is a child of the root VGroup, and MUI caps a vertical group's maximum width at its children's smallest maximum, so the row
 * must stay unbounded or the window cannot open full width (D-M4-3). The top bar is unbounded only while it is shown and filled (RTG tier and
 * lay.show[TOPBAR]); otherwise the row holds the lone button, MUI sized the window to its minimum (519 of 800, rig 8) and centred the button.
 * The unbounded spacer after the top bar is shown exactly then (mui_close_spacer_sync), so a visible top bar keeps its own centring. */
static Object* mui_close_row(mui_state* s, Object* top) {
    Object* row = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, TAG_DONE);
    Object* b = mui_make_button_i("Close", "Close", "close", NULL, CTL_WIN_CLOSE, 0, 1, MUI_AA_ROLE_NORMAL);
    if (row == NULL || b == NULL) {
        return top;
    }
    DoMethod(row, OM_ADDMEMBER, b);
    DoMethod(row, OM_ADDMEMBER, top);
    s->close_spacer = MUI_NewObject((char*)MUIC_Rectangle, MUIA_ShowMe, (ULONG)!g_screen_rtg, TAG_DONE);
    if (s->close_spacer != NULL) {
        DoMethod(row, OM_ADDMEMBER, s->close_spacer);
    }
    return row;
}

/* I1370: show the Close row's spacer while the top bar beside the button is hidden or empty (see mui_close_row). */
static void mui_close_spacer_sync(mui_state* s) {
    if (s->close_spacer != NULL) {
        set(s->close_spacer, MUIA_ShowMe, (g_screen_rtg && s->lay.show[MUI_SLOT_TOPBAR]) ? FALSE : TRUE);
    }
}

/* I1371: the gap between the buttons of one tool row. A plain MUI group takes its spacing from the MUI preferences (16 px with the UP-MCC
 * theme), so the 7 buttons of a row were 96 px wider than the design: the main page asked 515 px and the open ladder refused step 0 on an
 * 800 px screen. Buttons inside a card sit one spacing unit apart (up_panel_gap, card level), the same rule the card layout hook applies
 * to the children it lays out itself. */
static LONG mui_tool_row_gap(void) {
    int gx, gy;
    up_panel_gap(mui_aa_panel_spacing(g_tokens), (int)g_pixel_aspect_q8, 0, &gx, &gy);
    return (LONG)gx;
}

/* MUI-P4: the tool rows above the list: the search String (the command line is a popup, I1337), the like button, the rating and subsong Cycles,
 * the queue and playlist actions of the cursor row, and Clear Library (confirmed by a MUI_Request). */
static Object* mui_tool_group(mui_state* s) {
    Object* g = MUI_NewObject((char*)MUIC_Group, TAG_DONE);
    /* I1337d: r1 holds only the search field, so it exists only on the DEFAULT tier. On RTG the search field is in the top bar and,
     * since I1337 moved the command line to a popup, r1 would be a Group with no children: MUI 3.8 cannot lay one out, the whole
     * window layout fails and every object keeps a 0x0 box at 0,0 (stray list header at the top left, empty panes). */
    Object* r1 = g_screen_rtg ? NULL : MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, TAG_DONE);
    Object* r2 = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, MUIA_Group_Spacing, (ULONG)mui_tool_row_gap(), MUIA_UserData, UPV_Panel_KeepSpacing, TAG_DONE);
    Object* r3 = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, MUIA_Group_Spacing, (ULONG)mui_tool_row_gap(), MUIA_UserData, UPV_Panel_KeepSpacing, TAG_DONE);
    uint32_t i;
    if (g == NULL || (!g_screen_rtg && r1 == NULL) || r2 == NULL || r3 == NULL) {
        return NULL;
    }
    if (!g_screen_rtg) { /* I615d: on the DEFAULT tier the search field lives in the top bar */
        s->str_search = mui_make_string(CTL_P4_BASE + P4_SEARCH, 0, mui_search_hint());
        mui_search_live_notify(s->str_search);
        mui_set_tip(s, MUI_TS_SEARCH, s->str_search, MUI_TIP_SEARCH, 0, NULL, 0);
    }
    s->cyc_rating = mui_make_cycle(p4_rating_entries, 0, CTL_P4_BASE + P4_RATING);
    if (s->cyc_rating != NULL) {
        SetAttrs(s->cyc_rating, MUIA_ShortHelp, (ULONG) "Rating. Log in to vote on DEViLBOX songs.", TAG_DONE); /* 8c4f */
    }
    s->cyc_subsong = mui_make_cycle(p4_subsong_entries, 0, CTL_P4_BASE + P4_SUBSONG);
    snprintf(s->status_buf, sizeof s->status_buf, "Ready");
    s->status = mui_aatext(s->status_buf, MUI_AA_TONE_NORMAL, MUI_AA_ALIGN_LEFT, 0);
    if ((!g_screen_rtg && s->str_search == NULL) || s->cyc_rating == NULL || s->cyc_subsong == NULL || s->status == NULL) {
        return NULL;
    }
    if (!g_screen_rtg) {
        DoMethod(r1, OM_ADDMEMBER, s->str_search);
    }
    for (i = 0; i < MUI_TOOL_BTNS; i++) {
        if (g_tool_which[i] == P4_LIKE) {
            continue; /* I1125: Like lives on the Now Playing panel (Mac location), not in the tool row */
        }
        /* New Playlist is the accent button of the row (design 3.1); the others are plain icon buttons. */
        Object* b = g_tool_which[i] == P4_PNEW
                        ? mui_make_button_i(mui_tool_labels[i], mui_tool_labels[i], mui_tool_labels[i], NULL, CTL_P4_BASE + (LONG)g_tool_which[i], 100, 1, MUI_AA_ROLE_ACCENT)
                        : mui_make_button_icon(mui_tool_labels[i], mui_tool_labels[i], CTL_P4_BASE + (LONG)g_tool_which[i]);
        if (b != NULL) {
            DoMethod(i < MUI_TOOL_ROW2 ? r2 : r3, OM_ADDMEMBER, b);
        }
    }
    DoMethod(r3, OM_ADDMEMBER, s->cyc_rating);
    DoMethod(r3, OM_ADDMEMBER, s->cyc_subsong);
    if (r1 != NULL) {
        DoMethod(g, OM_ADDMEMBER, r1);
    }
    DoMethod(g, OM_ADDMEMBER, r2);
    DoMethod(g, OM_ADDMEMBER, r3);
    DoMethod(g, OM_ADDMEMBER, s->status);
    return g;
}

/* I667i2: the main list's columns (weights and fixed-width samples) for a breakpoint. I1079d: a column no listed row has text for (the
 * Artist or Album of a podcast list) is absent, as in the desktop (design 2026-11-05-I1079 section 3.4): weight 0 and no sample, so the shared
 * splitter gives it width 0 and no gap. The Title column is never dropped, and an empty list keeps every column. */
static void mui_main_cols_fill(uint32_t bp, mui_aalist_cols* out, const mui_cells* cells, uint32_t cell_n) {
    static const char* const sample[MUI_COL_COUNT] = {NULL, NULL, NULL, "00:00:00", "Format"};
    uint8_t cols[MUI_COL_COUNT];
    uint32_t k, n;
    memset(out, 0, sizeof *out);
    n = mui_columns_for(bp, cols);
    out->n = (int)mui_columns_weights(bp, out->weight);
    for (k = 0; k < n && k < MUI_AALIST_COLS; k++) {
        uint32_t r, has = cell_n == 0u || cols[k] == MUI_COL_TITLE;
        for (r = 0; !has && r < cell_n; r++) {
            has = *mui_cell_col(&cells[r], cols[k]) != '\0';
        }
        out->sample[k] = has ? sample[cols[k]] : NULL;
        if (!has) {
            out->weight[k] = 0;
        }
    }
}

/* Refill the main list's columns from the rows now listed and hand them to the list (the only place the columns attribute is set). */
static void mui_main_cols_push(mui_state* s) {
    mui_main_cols_fill(s->col_bp, &s->main_cols, s->cell, s->cell_n);
    set(s->list, UPA_List_Columns, (ULONG)&s->main_cols);
}

/* I667i2: the AAList cell callback of the main list; the display hook stays the one source of the texts (row -1: the column titles). */
static const char* mui_main_cell(void* ctx, long row, int col) {
    mui_state* s = (mui_state*)ctx;
    char* arr[MUI_COL_COUNT];
    uint32_t k;
    if (col < 0 || col >= MUI_COL_COUNT || (row >= 0 && s->entry_ptr[row] == NULL)) {
        return "";
    }
    for (k = 0; k < MUI_COL_COUNT; k++) {
        arr[k] = (char*)"";
    }
    (void)mui_list_display(&g_list_hook, arr, row < 0 ? NULL : (mui_cells*)s->entry_ptr[row]);
    return arr[col];
}

/* I667i2: one row per string of a NULL-terminated pointer array (info, tracks, help). */
static const char* mui_ptr_row(void* ctx, long row) {
    return ((const char* const*)ctx)[row];
}

/* I667i2: the lyrics row callback: line row of np_lyric_buf. */
static const char* mui_lyric_row(void* ctx, long row) {
    mui_state* s = (mui_state*)ctx;
    mui_text_line(s->np_lyric_buf, (uint32_t)row, s->lyric_line, sizeof s->lyric_line);
    return s->lyric_line;
}

/* One AAList (list and flat AAScroller) over a string array; *list_out is the list object. */
static Object* mui_row_aalist(const char* (*row_fn)(void*, long), void* ctx, long count, int rows, Object** list_out) {
    mui_aalist_spec sp;
    memset(&sp, 0, sizeof sp);
    sp.count = count;
    sp.active = -1;
    sp.row = row_fn;
    sp.ctx = ctx;
    sp.max_rows = rows;
    return mui_aalist_new(&sp, list_out);
}

static Object* mui_string_aalist(void* ctx, long count, int rows, Object** list_out) {
    return mui_row_aalist(mui_ptr_row, ctx, count, rows, list_out);
}

/* I794 (P3): row `row` of the collection page (rows are "path\0plays\0" pairs): the song's catalogued title (I1306b), else the file name
 * of its path. */
/* I1440s: a source drill page whose rows are groups ("name\0count\0size\0" triples, DeepSID Charts, Compos, Tags ...), not songs. */
static int mui_col_groups(const sel_collection_page* pg) {
    return pg != NULL && (pg->drill == (uint32_t)SEL_DRILL_PAGE_ROOT || pg->drill == (uint32_t)SEL_DRILL_PAGE_GROUPS);
}

/* LIST-FILTERS-D4F7c: the COLLECTION_VIEW line of the Mac col_changed; a quote cannot be typed on the Mac field, so it is dropped here. */
static void mui_col_filter_line(const char* text, uint32_t sort, uint32_t desc, char* out, size_t cap) {
    char q[64];
    size_t n = 0;
    for (; text != NULL && *text != '\0' && n + 1u < sizeof q; text++) {
        if (*text != '"') {
            q[n++] = *text;
        }
    }
    q[n] = '\0';
    snprintf(out, cap, "COLLECTION_VIEW \"%s\" %u %u", q, (unsigned)sort, (unsigned)desc);
}

static const char* mui_col_row(void* ctx, long row) {
    mui_state* s = (mui_state*)ctx;
    const sel_collection_page* pg = sel_engine_state(s->engine)->collection;
    const char* r;
    const char* base;
    static char tidy[256]; /* I1387: the row text is read at once by the list callback, one row at a time */
    uint32_t stored;
    if (s->col_wait) { /* I1396: the page is still loading */
        return row == 0 ? "Loading..." : "";
    }
    if (pg != NULL && pg->rows != NULL && mui_col_groups(pg)) { /* I1442b: "label  count", Previous / Next rows (shared rules, map/mui_drill.c) */
        if (row < 0 || (uint32_t)row >= mui_drill_rows(pg, s->drl_skip, s->drl_vn)) {
            return "";
        }
        mui_drill_text(pg, s->drl_skip, s->drl_ord, s->drl_vn, row, tidy, sizeof tidy);
        return tidy;
    }
    if (pg == NULL || pg->rows == NULL || row < 0) {
        return "";
    }
    stored = mui_col_stored(pg, (uint32_t)row); /* I1388L-mui: the list shows the engine's sorted, filtered order */
    if (stored == UINT32_MAX) {
        return "";
    }
    r = sel_uim_briefs_title(&s->col_brf, pg, stored);
    if (r != NULL) {
        sel_uim_tidy_title(r, tidy, sizeof tidy);
    } else if ((r = mui_col_path(pg, stored)) != NULL) {
        base = strrchr(r, '/');
        if (base == NULL) {
            base = strrchr(r, ':');
        }
        sel_uim_tidy_title(base != NULL ? base + 1 : r, tidy, sizeof tidy);
    } else {
        tidy[0] = '\0';
    }
    if (pg->stars != NULL) { /* I1388L-mui: the stars column (desktop rate_row_draw), right of the title */
        char st[8];
        size_t n = strlen(tidy);
        mui_col_stars_text(pg->stars[stored], st, sizeof st);
        snprintf(tidy + n, sizeof tidy - n, "   %s", st);
    }
    return tidy;
}

/* I1329i (desk_rt_leave): what the page being left keeps: the first visible row of the collection list, the Search facet chip. */
static void mui_route_leave_cb(void* ctx, mui_route_leave_info* out) {
    mui_state* s = (mui_state*)ctx;
    long first = 0;
    if (s->col_list != NULL) {
        GetAttr(UPA_List_First, s->col_list, (ULONG*)&first);
    }
    out->scroll = (int32_t)first;
    out->facet = s->search_facet;
}

static int mui_route_send(void* ctx, const char* line) {
    mui_state* s = (mui_state*)ctx;
    if (line != NULL && strcmp(line, "SOURCES") == 0) {
        mui_srcs_asked(&s->srcs); /* I1175: the next SOURCES rows replace the Sources page rows */
    }
    return mui_engine_line(s, line);
}

/* I1172: a playlist row opens its collection page like the desktop sidebar row (SIDEBAR_ROW, key = the playlist id). */
static int mui_playlist_page(mui_state* s, const sel_view_row* row, const char* name) {
    char key[16];
    snprintf(key, sizeof key, "%u", (unsigned)row->id);
    return mui_route_click(&s->route, SEL_ROUTE_SIDEBAR_ROW, (uint32_t)SEL_LIB_ITEM_PLAYLIST, row->id, key, name, "", mui_route_send, s);
}

/* I285v: a playlist search hit became a playlist; open its page so the songs are listed (desk_expand_follow, tui_expand_follow). */
static void mui_expand_follow(mui_state* s) {
    sel_engine_stats es;
    sel_view_row row;
    sel_engine_stats_get(s->engine, &es);
    if (es.expand_runs == s->expand_seen) {
        return;
    }
    s->expand_seen = es.expand_runs;
    memset(&row, 0, sizeof row);
    row.id = es.expand_id;
    (void)mui_playlist_page(s, &row, "Playlist");
}

/* I1307: a page whose children are all bounded (buttons, Text) or hidden at runtime has a fixed maximum height; the page group takes
 * its pages' smallest maximum and the body row its columns', so the window stops short of the screen bottom. This stretchable
 * filler (weight 1: a visible list keeps nearly all the room) gives such a page an unbounded maximum height. */
static Object* mui_page_filler(void) {
    return MUI_NewObject((char*)MUIC_Rectangle, MUIA_Weight, 1, TAG_DONE); /* I1307: unbounded page height */
}

/* The shared style ui.collection_view, read once; the desktop and the text UI read the same key. Collection pages and the Queue use it. */
static void mui_col_view_load(mui_state* s) {
    if (!s->col_view_loaded) {
        const sel_host* host = sel_engine_plugin_host(s->engine);
        s->col_view_loaded = 1;
        s->col_view = sel_uim_col_view_parse(host != NULL && host->config_get != NULL ? host->config_get(host, "ui.collection_view", "0") : "0");
    }
}

/* VIEWSW-D4F7: the Queue page (the queue view on the list pane) takes the collection style col_view, as the desktop Queue does. */
static int mui_queue_page(const mui_state* s, const sel_view_state* v) {
    return v != NULL && v->source == (uint32_t)SEL_VIEW_QUEUE && s->list_base;
}

/* I1388L-MUIGRID: show the collection style chooser where the desktop does (mui_col_view_shown), mark the current style. Writes only on a change. */
static void mui_col_style_sync(mui_state* s, const sel_collection_page* pg) {
    uint32_t k, sig = 0;
    if (mui_col_view_shown(pg, pg != NULL && pg->drill != (uint32_t)SEL_DRILL_PAGE_NONE ? 1u : 0u)) {
        for (k = 0; k < 3u; k++) {
            sig |= (1u << k) | (mui_col_view_from_slot(k) == s->col_view ? 16u << k : 0u);
        }
    }
    if (sig == s->col_style_sig) {
        return;
    }
    s->col_style_sig = sig;
    for (k = 0; k < 3u; k++) {
        if (s->col_style_btn[k] != NULL) {
            set(s->col_style_btn[k], MUIA_ShowMe, (sig & (1u << k)) != 0u ? TRUE : FALSE);
            mui_btn_on(s->col_style_btn[k], (sig & (16u << k)) != 0u);
        }
    }
}

static Object* mui_col_page_group(mui_state* s) {
    mui_aalist_spec sp;
    Object* lg;
    Object* head = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, TAG_DONE);
    Object* g = MUI_NewObject((char*)MUIC_Group, MUIA_ShowMe, FALSE, TAG_DONE);
    uint32_t i;
    snprintf(s->col_title_buf, sizeof s->col_title_buf, " ");
    snprintf(s->col_meta_buf, sizeof s->col_meta_buf, " ");
    /* I1482: shown (4269a6a1 dropped the wrong argument and hid it). With photo, Artist and Tag hidden on a source page the head group had
     * no visible child; its negative minimum and maximum (-16) aborted the window relayout at the col page and left the window half drawn. */
    s->col_title = mui_aatext(s->col_title_buf, MUI_AA_TONE_NORMAL, MUI_AA_ALIGN_LEFT, 0);
    s->col_meta = mui_aatext(s->col_meta_buf, MUI_AA_TONE_NORMAL, MUI_AA_ALIGN_LEFT, 0);
    s->col_artist = mui_make_button_w("Artist", "Artist", CTL_COL_ARTIST, 0);
    s->col_composer = mui_make_button_w("Composer", "Composer", CTL_COL_COMPOSER, 0);
    s->col_tag = mui_make_button_w("Tag", "Tag", CTL_COL_TAG, 0);
    snprintf(s->col_tag_buf, sizeof s->col_tag_buf, "Tag");
    snprintf(s->col_sort_buf, sizeof s->col_sort_buf, "%s", mui_col_sort_label((uint32_t)SEL_COLL_SORT_CUSTOM));
    s->col_sort = mui_make_button_w(s->col_sort_buf, "Sort: Custom Order", CTL_COL_SORT, 0); /* I1388L-mui; widest caption sizes it */
    memset(&sp, 0, sizeof sp);
    sp.active = -1;
    sp.row = mui_col_row;
    sp.ctx = s;
    sp.max_rows = 12;
    sp.double_pick = 1;
    lg = mui_aalist_new(&sp, &s->col_list);
    s->col_lg = lg;
    if (g == NULL || head == NULL || s->col_title == NULL || s->col_meta == NULL || s->col_artist == NULL || s->col_composer == NULL || s->col_tag == NULL || s->col_sort == NULL || lg == NULL || s->col_list == NULL) {
        return NULL;
    }
    DoMethod(s->col_list, MUIM_Notify, UPA_List_Picked, MUIV_EveryTime, MUIV_Notify_Application, 2, MUIM_Application_ReturnID, (ULONG)CTL_COL_LIST);
    set(s->col_list, MUIA_ContextMenu, (ULONG)mui_col_context_menu()); /* I1388L-mui: right mouse: Rate the selected song */
    { /* I1440q5/q4: the composer photo (design 3.1), a canvas in a square panel on RTG and AGA; hidden until a photo decodes */
        s->col_photo_box = mui_aapanel_wh(MUI_AA_PANEL_RAISED, MUI_COL_PHOTO_PX, MUI_COL_PHOTO_PX);
        s->col_photo = mui_canvas_cover_new(g_screen_rtg);
        if (s->col_photo_box != NULL && s->col_photo != NULL) {
            DoMethod(s->col_photo_box, OM_ADDMEMBER, s->col_photo);
            set(s->col_photo_box, MUIA_ShowMe, FALSE);
            DoMethod(head, OM_ADDMEMBER, s->col_photo_box);
        } else {
            s->col_photo_box = s->col_photo = NULL;
        }
    }
    DoMethod(head, OM_ADDMEMBER, s->col_title);
    DoMethod(head, OM_ADDMEMBER, s->col_artist);
    DoMethod(head, OM_ADDMEMBER, s->col_composer);
    DoMethod(head, OM_ADDMEMBER, s->col_tag);
    set(s->col_tag, MUIA_ShowMe, FALSE);
    DoMethod(head, OM_ADDMEMBER, s->col_sort);
    set(s->col_sort, MUIA_ShowMe, FALSE);
    {
        uint32_t k;
        for (k = 0; k < 3u; k++) { /* I1388L-MUIGRID: the same three choices as the Library chooser, hidden until mui_col_style_sync */
            mui_style_choice c;
            if (!mui_style_choice_at(k, &c)) {
                return NULL;
            }
            s->col_style_btn[k] = mui_make_button_ex(c.label, c.label, c.icon_key, NULL, CTL_COL_STYLE_BASE + (LONG)k, 0, 0, MUI_AA_ROLE_TAB, MUI_AA_ALIGN_CENTRE, 0, 0);
            if (s->col_style_btn[k] == NULL) {
                return NULL;
            }
            set(s->col_style_btn[k], MUIA_ShowMe, FALSE);
            DoMethod(head, OM_ADDMEMBER, s->col_style_btn[k]);
        }
    }
    DoMethod(g, OM_ADDMEMBER, head);
    s->col_crumb_grp = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, MUIA_ShowMe, FALSE, TAG_DONE); /* I1442b */
    s->col_find = mui_make_string(CTL_COL_FIND, 0, "Filter this list");
    if (s->col_crumb_grp == NULL || s->col_find == NULL) {
        return NULL;
    }
    for (i = 0; i < 4u; i++) {
        s->col_crumb_buf[i][0] = '\0';
        s->col_crumb[i] = mui_make_button_w("-", "tile", CTL_COL_CRUMB_BASE + (LONG)i, 0);
        if (s->col_crumb[i] == NULL) {
            return NULL;
        }
        set(s->col_crumb[i], MUIA_ShowMe, FALSE);
        DoMethod(s->col_crumb_grp, OM_ADDMEMBER, s->col_crumb[i]);
    }
    DoMethod(s->col_crumb_grp, OM_ADDMEMBER, MUI_NewObject((char*)MUIC_Rectangle, TAG_DONE));
    DoMethod(s->col_crumb_grp, OM_ADDMEMBER, s->col_find);
    set(s->col_find, MUIA_ShowMe, FALSE);
    mui_find_live_notify(s->col_find);
    DoMethod(g, OM_ADDMEMBER, s->col_crumb_grp);
    DoMethod(g, OM_ADDMEMBER, s->col_meta);
    s->col_src_buf[0] = '\0';
    s->col_src_row = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, MUIA_ShowMe, FALSE, TAG_DONE); /* I1482 */
    s->col_src_text = mui_aatext(s->col_src_buf, MUI_AA_TONE_NORMAL, MUI_AA_ALIGN_LEFT, 0);
    s->col_src_sync = mui_make_button_w("Sync", "tile", CTL_COL_SRC_SYNC, 0);
    s->col_src_switch = mui_make_check("On", 1, CTL_COL_SRC_SWITCH); /* I1484: last in the row, as the desktop switch right of Sync */
    if (s->col_src_row == NULL || s->col_src_text == NULL || s->col_src_sync == NULL || s->col_src_switch == NULL) {
        return NULL;
    }
    DoMethod(s->col_src_row, OM_ADDMEMBER, s->col_src_text);
    DoMethod(s->col_src_row, OM_ADDMEMBER, s->col_src_sync);
    DoMethod(s->col_src_row, OM_ADDMEMBER, s->col_src_switch);
    DoMethod(g, OM_ADDMEMBER, s->col_src_row);
    s->col_about_grp = MUI_NewObject((char*)MUIC_Group, MUIA_ShowMe, FALSE, TAG_DONE);
    if (s->col_about_grp == NULL) {
        return NULL;
    }
    for (i = 0; i < MUI_ABOUT_MAX; i++) { /* I1440q: no photo (the MUI art object is the cover Canvas, no datatype image), no Compo Entries tab (no data) */
        Object* row = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, MUIA_ShowMe, FALSE, TAG_DONE);
        s->col_about_row[i] = row;
        s->col_about_lab[i] = mui_aatext_sized(" ", "Compo placings", MUI_AA_TONE_MUTED, MUI_AA_ALIGN_LEFT, 0);
        s->col_about_val[i] = mui_aatext(" ", MUI_AA_TONE_NORMAL, MUI_AA_ALIGN_LEFT, 0);
        if (row == NULL || s->col_about_lab[i] == NULL || s->col_about_val[i] == NULL) {
            return NULL;
        }
        DoMethod(row, OM_ADDMEMBER, s->col_about_lab[i]);
        DoMethod(row, OM_ADDMEMBER, s->col_about_val[i]);
        s->col_about_open[i] = mui_make_button_w("Open", "tile", CTL_ABOUT_OPEN + (LONG)i, 0);
        if (s->col_about_open[i] == NULL) {
            return NULL;
        }
        set(s->col_about_open[i], MUIA_ShowMe, FALSE);
        DoMethod(row, OM_ADDMEMBER, s->col_about_open[i]);
        DoMethod(s->col_about_grp, OM_ADDMEMBER, row);
    }
    DoMethod(g, OM_ADDMEMBER, s->col_about_grp);
    DoMethod(g, OM_ADDMEMBER, lg);
    return g;
}

/* I795 (P1): row `row` of a Home shelf list: the text of the engine view row the slot lists from (shelf_first). */
static const char* mui_shelf_row(void* ctx, long row) {
    mui_shelf_ctx* c = (mui_shelf_ctx*)ctx;
    const sel_view_state* v = sel_engine_state(c->s->engine)->view;
    uint32_t idx = c->s->shelf_first[c->slot] + (uint32_t)row;
    if (v == NULL || v->rows == NULL || row < 0 || idx >= v->row_n || v->rows[idx].text == NULL) {
        return "";
    }
    return v->rows[idx].text;
}

/* I1350: a page whose natural minimum height can exceed a 640x256 AGA screen goes in a vertical Scrollgroup (a Scrollgroup has no fixed
 * minimum height; MUI refused to open, or left a blank window after the page was shown, when the minimum passed the screen). The
 * contents sit in a Virtgroup. Only on a compact (short) screen, else the contents are returned as they are. hidden: the wrapper starts with MUIA_ShowMe FALSE. Takes `contents`; NULL on failure (contents disposed). */
static Object* mui_scroll_page(Object* contents, int hidden) {
    if (contents == NULL) {
        return NULL;
    }
    if (!mui_screen_compact()) { /* a tall screen (RTG, laced AGA) has the room: the page stays as it was */
        if (hidden) {
            set(contents, MUIA_ShowMe, FALSE);
        }
        return contents;
    }
    return mui_aa_scrollgroup_new(contents, hidden); /* I1351: AAScroller bar */
}

/* I795 (P1): the Home page group: the quick tile row, then up to MUI_HOME_SHELF_MAX shelves (header Text, Show all button, a short AAList).
 * Hidden until mui_route_sync shows it; the slots fill from the view (mui_home_split). I1341: the slots sit in a scrolled virtual group,
 * as the sidebar (I1092c): a plain group asks for the height of every shown shelf (each list brings its scroller's minimum), so with three
 * filled shelves Home alone pushed the window's minimum to 742 rows on the 800x600 screen and MUI closed the window. */
static Object* mui_home_page_group(mui_state* s) {
    Object* g = MUI_NewObject((char*)MUIC_Group, TAG_DONE); /* I1351: mui_aa_scrollgroup_new adds the Virtgroup */
    uint32_t k;
    s->quick_row = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, TAG_DONE);
    if (g == NULL || s->quick_row == NULL) {
        return NULL;
    }
    for (k = 0; k < MUI_HOME_QUICK_MAX; k++) {
        s->quick_btn[k] = mui_make_button_i(" ", MUI_HOME_QUICK_WIDEST, "tile", NULL, CTL_QUICK_BASE + (LONG)k, 100, 0, MUI_AA_ROLE_GHOST); /* I1341 */
        if (s->quick_btn[k] == NULL) {
            return NULL;
        }
        set(s->quick_btn[k], MUIA_ShowMe, FALSE);
        DoMethod(s->quick_row, OM_ADDMEMBER, s->quick_btn[k]);
    }
    DoMethod(g, OM_ADDMEMBER, s->quick_row);
    for (k = 0; k < MUI_HOME_SHELF_MAX; k++) {
        mui_aalist_spec sp;
        Object* lg;
        Object* head = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, TAG_DONE);
        s->shelf_grp[k] = MUI_NewObject((char*)MUIC_Group, MUIA_ShowMe, FALSE, TAG_DONE);
        snprintf(s->shelf_head_buf[k], sizeof s->shelf_head_buf[k], " ");
        s->shelf_head[k] = mui_aatext(s->shelf_head_buf[k], MUI_AA_TONE_NORMAL, MUI_AA_ALIGN_LEFT, 0);
        s->shelf_all[k] = mui_make_button_w("Show all", "tile", CTL_SHELF_ALL_BASE + (LONG)k, 0);
        s->shelf_ctx[k].s = s;
        s->shelf_ctx[k].slot = k;
        memset(&sp, 0, sizeof sp);
        sp.active = -1;
        sp.row = mui_shelf_row;
        sp.ctx = &s->shelf_ctx[k];
        sp.max_rows = (int)MUI_HOME_SHELF_ROWS;
        sp.double_pick = 1;
        lg = mui_aalist_new(&sp, &s->shelf_list[k]);
        if (s->shelf_grp[k] == NULL || head == NULL || s->shelf_head[k] == NULL || s->shelf_all[k] == NULL || lg == NULL || s->shelf_list[k] == NULL) {
            return NULL;
        }
        DoMethod(s->shelf_list[k], MUIM_Notify, UPA_List_Picked, MUIV_EveryTime, MUIV_Notify_Application, 2, MUIM_Application_ReturnID, (ULONG)(CTL_SHELF_LIST_BASE + (LONG)k));
        DoMethod(head, OM_ADDMEMBER, s->shelf_head[k]);
        DoMethod(head, OM_ADDMEMBER, s->shelf_all[k]);
        DoMethod(s->shelf_grp[k], OM_ADDMEMBER, head);
        DoMethod(s->shelf_grp[k], OM_ADDMEMBER, lg);
        DoMethod(g, OM_ADDMEMBER, s->shelf_grp[k]);
    }
    DoMethod(g, OM_ADDMEMBER, mui_page_filler()); /* I1307: Home with no shelves (library still scanning) is all hidden or bounded */
    return mui_aa_scrollgroup_new(g, 1); /* I1351: our AAScroller */
}

/* I795 (P4): the Browse page: the tiles of mui_browse_tiles in a two column grid (FORMATS_SHOW, COMPOSERS_SHOW, SOURCES). */
static Object* mui_browse_page_group(mui_state* s) {
    Object* g = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Columns, 2, MUIA_ShowMe, FALSE, TAG_DONE);
    uint32_t k;
    if (g == NULL) {
        return NULL;
    }
    for (k = 0; k < MUI_TILE_MAX; k++) {
        s->tile_btn[k] = mui_make_button_i(" ", MUI_HOME_QUICK_WIDEST, "tile", NULL, CTL_TILE_BASE + (LONG)k, 100, 0, MUI_AA_ROLE_GHOST); /* I1341: bounded, as the quick tiles */
        if (s->tile_btn[k] == NULL) {
            return NULL;
        }
        set(s->tile_btn[k], MUIA_ShowMe, FALSE);
        DoMethod(g, OM_ADDMEMBER, s->tile_btn[k]);
    }
    /* I1307: the tile buttons are bounded; two fillers fill the last grid row (two columns) */
    DoMethod(g, OM_ADDMEMBER, mui_page_filler()); /* I1307: Browse grid, column 1 */
    DoMethod(g, OM_ADDMEMBER, mui_page_filler()); /* I1307: Browse grid, column 2 */
    return g;
}

/* I1175: the text of Sources page row `row` (mui_srcs_row: name, On or Off, Local or the shared sync status). */
static const char* mui_src_row(void* ctx, long row) {
    mui_state* s = (mui_state*)ctx;
    if (row < 0 || (uint32_t)row >= s->srcs.n) {
        return "";
    }
    mui_srcs_row(&s->srcs, (uint32_t)row, s->src_rowbuf, sizeof s->src_rowbuf);
    return s->src_rowbuf;
}

/* I1175: the Sources page (desktop PG source page): one row per source with its switch and sync status, a Switch and a Sync button. */
static Object* mui_sources_page_group(mui_state* s) {
    mui_aalist_spec sp;
    Object* lg;
    Object* bar = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, TAG_DONE);
    Object* g = MUI_NewObject((char*)MUIC_Group, MUIA_ShowMe, FALSE, TAG_DONE);
    memset(&sp, 0, sizeof sp);
    sp.active = -1;
    sp.row = mui_src_row;
    sp.ctx = s;
    sp.max_rows = (int)SEL_SOURCE_MAX;
    sp.double_pick = 0;
    lg = mui_aalist_new(&sp, &s->src_list);
    s->src_switch = mui_make_button_w("Switch On or Off", "tile", CTL_SRC_SWITCH, 0);
    s->src_sync = mui_make_button_w("Sync", "tile", CTL_SRC_SYNC, 0);
    s->src_open = mui_make_button_w("Open", "tile", CTL_SRC_OPEN, 0);
    if (g == NULL || bar == NULL || lg == NULL || s->src_list == NULL || s->src_switch == NULL || s->src_sync == NULL || s->src_open == NULL) {
        return NULL;
    }
    DoMethod(bar, OM_ADDMEMBER, s->src_open);
    DoMethod(s->src_list, MUIM_Notify, UPA_List_Picked, MUIV_EveryTime, MUIV_Notify_Application, 2, MUIM_Application_ReturnID, (ULONG)CTL_SRC_LIST);
    DoMethod(bar, OM_ADDMEMBER, s->src_switch);
    DoMethod(bar, OM_ADDMEMBER, s->src_sync);
    DoMethod(bar, OM_ADDMEMBER, MUI_NewObject((char*)MUIC_Rectangle, TAG_DONE));
    DoMethod(g, OM_ADDMEMBER, lg);
    DoMethod(g, OM_ADDMEMBER, bar);
    return g;
}

/* I1175: the Library mode row: the shared mode names (Composers, Tree, Columns, Files, History, Sources) as one Cycle. */
static Object* mui_mode_row_group(mui_state* s) {
    uint32_t k;
    s->mode_row = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, MUIA_ShowMe, FALSE, TAG_DONE);
    for (k = 0; k < MUI_LIBMODE_COUNT; k++) {
        s->libmode_ent[k] = mui_libmode_label(k);
    }
    s->libmode_ent[MUI_LIBMODE_COUNT] = NULL;
    s->cyc_libmode = mui_make_cycle(s->libmode_ent, 0, CTL_LIBMODE);
    if (s->mode_row == NULL || s->cyc_libmode == NULL) {
        return NULL;
    }
    DoMethod(s->mode_row, OM_ADDMEMBER, s->cyc_libmode);
    if (mui_screen_compact() && s->scope_row != NULL) {
        /* I1350: on a 256-row screen the Queue scope Cycle shares the mode row; a separate row pushed the list page past the window height. */
        DoMethod(s->mode_row, OM_ADDMEMBER, s->scope_row);
        s->scope_in_mode_row = 1;
    }
    {
        mui_style_choice all[3];
        uint32_t n = mui_style_chooser(SEL_VIEW_QUERY, SEL_VIEW_STYLE_REGULAR, SEL_VIEW_STYLES_ALL, all); /* the fixed three, every slot */
        for (k = 0; k < n; k++) { /* I1473g8: Grid / Cover Flow / List, hidden until mui_style_chooser_sync shows them */
            s->style_cmd[all[k].slot] = all[k].cmd;
            s->style_btn[all[k].slot] = mui_make_button_ex(all[k].label, all[k].label, all[k].icon_key, NULL, CTL_STYLE_BASE + (LONG)all[k].slot, 0, 0, MUI_AA_ROLE_TAB, MUI_AA_ALIGN_CENTRE, 0, 0);
            if (s->style_btn[all[k].slot] == NULL) {
                return NULL;
            }
            set(s->style_btn[all[k].slot], MUIA_ShowMe, FALSE);
            DoMethod(s->mode_row, OM_ADDMEMBER, s->style_btn[all[k].slot]);
        }
    }
    DoMethod(s->mode_row, OM_ADDMEMBER, MUI_NewObject((char*)MUIC_Rectangle, TAG_DONE));
    return s->mode_row;
}

/* I1176: the Queue scope row (desktop queue page header): sel_uim_scope_label (Scope: Library, Scope: Album, Scope: Playlist, the desktop button text) as one Cycle, shown on the queue list. */
static Object* mui_scope_row_group(mui_state* s) {
    uint32_t k;
    s->scope_row = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, MUIA_ShowMe, FALSE, TAG_DONE);
    for (k = 0; k < MUI_SCOPE_COUNT; k++) {
        s->scope_ent[k] = sel_uim_scope_label(k);
    }
    s->scope_ent[MUI_SCOPE_COUNT] = NULL;
    s->cyc_scope = mui_make_cycle(s->scope_ent, 0, CTL_SCOPE);
    if (s->scope_row == NULL || s->cyc_scope == NULL) {
        return NULL;
    }
    DoMethod(s->scope_row, OM_ADDMEMBER, s->cyc_scope);
    s->jam_btn = mui_make_button_i("Start Jam", "Start Jam", NULL, NULL, CTL_JAM_TOGGLE, 0, 0, MUI_AA_ROLE_NORMAL); /* I1544f: caption follows the session (mui_jam_sync) */
    if (s->jam_btn != NULL) {
        DoMethod(s->scope_row, OM_ADDMEMBER, s->jam_btn);
    }
    if (!mui_screen_compact()) {
        DoMethod(s->scope_row, OM_ADDMEMBER, MUI_NewObject((char*)MUIC_Rectangle, TAG_DONE));
    }
    return s->scope_row;
}

/* I1456: a facet chip is on for All when no chip is, else when its bit (k-1) is set (the Mac rule). */
static int mui_facet_on(uint32_t mask, uint32_t k) {
    return k == 0u ? mask == 0u : (int)((mask >> (k - 1u)) & 1u);
}

/* I1456: a new search starts on All (the Mac and text UI rule); the From chips pick up search_src on the next refresh. */
static void mui_search_chips_reset(mui_state* s) {
    uint32_t k;
    s->search_facet = s->search_src = 0u;
    for (k = 0; k < SEL_UIM_SEARCH_FACETS; k++) {
        mui_btn_on(s->facet_btn[k], mui_facet_on(0u, k));
    }
}

/* I1456: the From chips follow the shown results: label and show one per source section, on-state from search_src.
 * I1463c: full names, wrapped by sel_uim_chips_flow (the Mac rule) in the pane width, so no line asks MUI for more than the pane. */
static void mui_src_chips_sync(mui_state* s) {
    const sel_view_state* v = sel_engine_state(s->engine)->view;
    uint32_t n = v != NULL && v->source == SEL_VIEW_SEARCH ? sel_uim_search_from_n(v->rows, v->row_n) : 0u;
    ULONG pv = 0;
    Object* pane;
    struct RastPort* rp;
    if (s->facet_row != NULL) {
        GetAttr(MUIA_Parent, s->facet_row, &pv); /* the list pane: shown while searching, so its width is current (MUI 3.8 has no _parent) */
    }
    pane = (Object*)pv;
    rp = pane != NULL ? _rp(pane) : NULL;
    char name[MUI_SRC_CHIPS][128];
    int32_t w[MUI_SRC_CHIPS], x[MUI_SRC_CHIPS], row[MUI_SRC_CHIPS];
    uint32_t k, l;
    int change = 0;
    if (n > MUI_SRC_CHIPS) {
        n = MUI_SRC_CHIPS;
    }
    for (k = 0; k < MUI_SRC_CHIPS; k++) {
        name[k][0] = 0;
        row[k] = 0;
        if (k < n) {
            sel_uim_search_from_name(v->rows, v->row_n, k, name[k], sizeof name[k]);
        }
        /* shortcut: window-font TextLength + 1/8 + 48 px chip padding (the AA font can run wider); measure the chip itself if a line still truncates */
        w[k] = rp != NULL ? (int32_t)TextLength(rp, (STRPTR)name[k], (ULONG)strlen(name[k])) : 0;
        w[k] += w[k] / 8 + 48;
    }
    if (rp != NULL && n > 0u && _mwidth(pane) > 0) {
        sel_uim_chips_flow(w, n, 8, (int32_t)_mwidth(pane), x, row);
    }
    for (k = 0; k < MUI_SRC_CHIPS; k++) {
        int on = (int)((s->search_src >> k) & 1u);
        int at = row[k] < MUI_SRC_LINES ? (int)row[k] : MUI_SRC_LINES - 1; /* past the last line: it shares that line (truncates) */
        if (strcmp(name[k], s->src_name[k]) != 0 || on != s->src_on[k] || at != s->src_at[k]) {
            if (!change) {
                DoMethod(s->facet_row, MUIM_Group_InitChange); /* I1463: one relayout for all chips, not one per ShowMe */
                change = 1;
            }
            snprintf(s->src_name[k], sizeof s->src_name[k], "%s", name[k]);
            s->src_on[k] = on;
            s->src_at[k] = at;
            for (l = 0; l < MUI_SRC_LINES; l++) {
                if (name[k][0] != 0) {
                    mui_btn_caption(s->src_btn[l][k], name[k]);
                }
                set(s->src_btn[l][k], MUIA_ShowMe, name[k][0] != 0 && (int)l == at ? TRUE : FALSE);
                mui_btn_on(s->src_btn[l][k], on);
            }
        }
    }
    if (change) {
        for (l = 0; l < MUI_SRC_LINES; l++) {
            int any = 0;
            for (k = 0; k < MUI_SRC_CHIPS; k++) {
                any |= s->src_name[k][0] != 0 && s->src_at[k] == (int)l;
            }
            set(s->src_line[l], MUIA_ShowMe, any ? TRUE : FALSE);
        }
        set(s->src_row, MUIA_ShowMe, s->src_name[0][0] != 0 ? TRUE : FALSE); /* chips fill from 0, so chip 0 says whether any shows */
        DoMethod(s->facet_row, MUIM_Group_ExitChange);
    }
}

/* I795 (P5): the Search facet chips (sel_uim_search_facets: All, Songs, Albums, Artists), shown while the list's source is Search. */
static Object* mui_facet_row_group(mui_state* s) {
    uint32_t k, l;
    Object *chip_row, *fchip_row;
    /* I1463: the From chips get their own row (the Mac puts source chips on a row above the facets): 4 facets + 6 From + 3 R11c chips in
     * one row asked for more than the 800 px RTG screen, and MUI closes a window whose minimum passes the screen (the first search keystroke
     * showed the row and the window vanished). The R11c chips get a third row: at 13 px each chip is ~44 px plus its caption, so the 4 facets
     * (~320) and Format/Channels/Publisher (~385, "Channels: More than 4" is the widest caption) together pass the ~450 px main pane too. */
    s->src_row = MUI_NewObject((char*)MUIC_Group, MUIA_ShowMe, FALSE, TAG_DONE); /* I1463c: the From lines, stacked */
    chip_row = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, TAG_DONE);
    fchip_row = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, TAG_DONE);
    s->facet_row = s->src_row != NULL && chip_row != NULL && fchip_row != NULL
                       ? MUI_NewObject((char*)MUIC_Group, MUIA_Group_Child, (ULONG)s->src_row, MUIA_Group_Child, (ULONG)chip_row, MUIA_Group_Child, (ULONG)fchip_row, MUIA_ShowMe, FALSE, TAG_DONE)
                       : NULL;
    if (s->facet_row == NULL) {
        return NULL;
    }
    for (k = 0; k < SEL_UIM_SEARCH_FACETS; k++) {
        s->facet_btn[k] = mui_make_button_ex(sel_uim_search_facets[k], sel_uim_search_facets[k], "tile", NULL, CTL_FACET_BASE + (LONG)k, 100, 0, MUI_AA_ROLE_TAB, MUI_AA_ALIGN_CENTRE, 0, 0); /* I1345: TAB is the captioned chip (the Mac filter chips); TOGGLE is the AACheck box and draws no caption */
        if (s->facet_btn[k] == NULL) {
            return NULL;
        }
        DoMethod(chip_row, OM_ADDMEMBER, s->facet_btn[k]);
    }
    for (l = 0; l < MUI_SRC_LINES; l++) { /* I1463c: each line has a twin of every From chip (same id); the sync shows chip k on its flow line */
        s->src_line[l] = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, MUIA_ShowMe, FALSE, TAG_DONE);
        if (s->src_line[l] == NULL) {
            return NULL;
        }
        for (k = 0; k < MUI_SRC_CHIPS; k++) { /* I1456: From source chips, labelled by mui_src_chips_sync; NULL widest: sized to the full name */
            s->src_btn[l][k] = mui_make_button_ex("From", NULL, "tile", NULL, CTL_SRC_BASE + (LONG)k, 100, 0, MUI_AA_ROLE_TAB, MUI_AA_ALIGN_CENTRE, 0, 0);
            if (s->src_btn[l][k] == NULL) {
                return NULL;
            }
            set(s->src_btn[l][k], MUIA_ShowMe, FALSE);
            DoMethod(s->src_line[l], OM_ADDMEMBER, s->src_btn[l][k]);
        }
        DoMethod(s->src_line[l], OM_ADDMEMBER, MUI_NewObject((char*)MUIC_Rectangle, TAG_DONE));
        DoMethod(s->src_row, OM_ADDMEMBER, s->src_line[l]);
    }
    DoMethod(chip_row, OM_ADDMEMBER, MUI_NewObject((char*)MUIC_Rectangle, TAG_DONE));
    for (k = 0; k < 3u; k++) { /* I774n R11c: the Mac R9 chips Format, Channels (cycles), Publisher; the same query terms (sel_uim_search_chan_apply) */
        const char* cap = k == 0u ? "Format" : k == 1u ? sel_uim_search_chan_label[0] : "Publisher";
        s->fchip_btn[k] = mui_make_button_ex(cap, k == 1u ? sel_uim_search_chan_label[2] : cap, "tile", NULL, CTL_FCHIP_BASE + (LONG)k, 100, 0, MUI_AA_ROLE_TAB, MUI_AA_ALIGN_CENTRE, 0, 0);
        if (s->fchip_btn[k] == NULL) {
            return NULL;
        }
        DoMethod(fchip_row, OM_ADDMEMBER, s->fchip_btn[k]);
    }
    DoMethod(fchip_row, OM_ADDMEMBER, MUI_NewObject((char*)MUIC_Rectangle, TAG_DONE));
    return s->facet_row;
}

static Object* mui_main_group(mui_state* s) {
    Object* g = mui_aapanel(MUI_AA_PANEL_PANEL, 0);
    s->col_bp = SEL_UIM_BP_COUNT;
    mui_columns_format(s->col_bp, s->col_fmt, sizeof s->col_fmt, g_pixel_aspect_q8);
    mui_main_cols_fill(s->col_bp, &s->main_cols, s->cell, s->cell_n);
    g_list_hook.h_Entry = (__typeof__(g_list_hook.h_Entry))(void (*)(void))HookEntry;
    g_list_hook.h_SubEntry = (__typeof__(g_list_hook.h_SubEntry))(void (*)(void))mui_list_display;
    s->crumb = mui_aatext(" ", MUI_AA_TONE_NORMAL, MUI_AA_ALIGN_LEFT, 1);
    {
        mui_aalist_spec sp;
        Object* lg;
        memset(&sp, 0, sizeof sp);
        sp.active = -1;
        sp.cell = mui_main_cell;
        sp.ctx = s;
        sp.cols = &s->main_cols;
        sp.title = 1;
        sp.double_pick = 1;
        sp.max_rows = 12;
        lg = mui_aalist_new(&sp, &s->list); /* I667i2: AAList with columns, title row and the display hook (design 3.6) */
        if (g == NULL || lg == NULL || s->list == NULL || s->crumb == NULL) {
            return NULL;
        }
        s->listview = mui_listview_new(lg, (ULONG)CTL_SM_BASE, (ULONG)SEL_UIM_SONG_MENU_ITEMS); /* Selecta_Listview: Amiga-1..5 over the list (I558) */
    }
    if (s->listview == NULL) {
        return NULL;
    }
    set(s->listview, MUIA_ContextMenu, (ULONG)mui_song_context_menu()); /* MUI-P4-6: right mouse button */
    DoMethod(s->list, MUIM_Notify, UPA_List_Picked, MUIV_EveryTime, MUIV_Notify_Application, 2, MUIM_Application_ReturnID, (ULONG)CTL_LIST_DBL);
    DoMethod(s->list, MUIM_Notify, UPA_List_Active, MUIV_EveryTime, MUIV_Notify_Application, 2, MUIM_Application_ReturnID, (ULONG)CTL_LIST_SEL);
    { /* I1542: the Mac hover row strip (desktop row_acts_draw), Lucide names in the order of sel_uim_row_act_label */
        static const char* const row_acts[SEL_UIM_ROW_ACTS + 1u] = {"play", "heart", "list", "plus", "ellipsis", NULL};
        SetAttrs(s->list, UPA_List_RowActs, (ULONG)row_acts, TAG_DONE);
        DoMethod(s->list, MUIM_Notify, UPA_List_RowAct, MUIV_EveryTime, MUIV_Notify_Application, 2, MUIM_Application_ReturnID, (ULONG)CTL_ROW_ACT);
    }
    s->tile_step = 2u; /* I1174: the desktop's TILE_STEP_DEFAULT; no pinch on the Amiga, so the step stays until a control moves it (mui_tile_step_move) */
    s->list_active_set = -1;
    {
        Object* tools = mui_tool_group(s);
        if (tools == NULL) {
            return NULL;
        }
        DoMethod(g, OM_ADDMEMBER, tools);
    }
    DoMethod(g, OM_ADDMEMBER, s->crumb);
    {
        /* I1473h2: the Folders page header button, not a toolbar slot (MUI_TOOL_BTNS stays 13); the same CTL_ADD_FOLDER path as Library > Add Folder... */
        Object* af = mui_make_button_w("Add Folder", "Add Folder", CTL_ADD_FOLDER, 0);
        s->addfolder_row = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, MUIA_ShowMe, FALSE, TAG_DONE);
        if (af == NULL || s->addfolder_row == NULL) {
            return NULL;
        }
        DoMethod(s->addfolder_row, OM_ADDMEMBER, af);
        DoMethod(s->addfolder_row, OM_ADDMEMBER, MUI_NewObject((char*)MUIC_Rectangle, TAG_DONE));
        DoMethod(g, OM_ADDMEMBER, s->addfolder_row);
    }
    {
        s->lf_row = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, MUIA_ShowMe, FALSE, TAG_DONE); /* LIST-FILTERS-D4F7e */
        s->lf_find = mui_make_string(CTL_COL_FIND, 0, "Filter this list");
        if (s->lf_row == NULL || s->lf_find == NULL) {
            return NULL;
        }
        DoMethod(s->lf_row, OM_ADDMEMBER, MUI_NewObject((char*)MUIC_Rectangle, TAG_DONE));
        DoMethod(s->lf_row, OM_ADDMEMBER, s->lf_find);
        mui_find_live_notify(s->lf_find);
        DoMethod(g, OM_ADDMEMBER, s->lf_row);
    }
    s->crumb_row = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, MUIA_ShowMe, FALSE, TAG_DONE);
    s->state_txt = mui_aatext(" ", MUI_AA_TONE_NORMAL, MUI_AA_ALIGN_LEFT, 1);
    if (s->crumb_row == NULL || s->state_txt == NULL) {
        return NULL;
    }
    {
        uint32_t k;
        for (k = 0; k < MUI_CRUMB_MAX; k++) {
            snprintf(s->crumb_lbl[k], sizeof s->crumb_lbl[k], " ");
            s->crumb_btn[k] = mui_make_button_w(s->crumb_lbl[k], "crumb", CTL_CRUMB_BASE + (LONG)k, 0);
            if (s->crumb_btn[k] == NULL) {
                return NULL;
            }
            set(s->crumb_btn[k], MUIA_ShowMe, FALSE);
            DoMethod(s->crumb_row, OM_ADDMEMBER, s->crumb_btn[k]);
        }
    }
    DoMethod(s->crumb_row, OM_ADDMEMBER, MUI_NewObject((char*)MUIC_Rectangle, TAG_DONE));
    DoMethod(g, OM_ADDMEMBER, s->crumb_row);
    DoMethod(g, OM_ADDMEMBER, s->state_txt);
    s->col_page = mui_col_page_group(s);
    if (s->col_page == NULL) {
        return NULL;
    }
    DoMethod(g, OM_ADDMEMBER, s->col_page);
    s->home_page = mui_home_page_group(s);
    s->browse_page = mui_browse_page_group(s);
    s->src_page = mui_sources_page_group(s);
    if (s->home_page == NULL || s->browse_page == NULL || s->src_page == NULL || mui_facet_row_group(s) == NULL || mui_scope_row_group(s) == NULL || mui_mode_row_group(s) == NULL) {
        return NULL;
    }
    DoMethod(g, OM_ADDMEMBER, s->home_page);
    DoMethod(g, OM_ADDMEMBER, s->browse_page);
    DoMethod(g, OM_ADDMEMBER, s->src_page);
    DoMethod(g, OM_ADDMEMBER, s->mode_row);
    if (!s->scope_in_mode_row) {
        DoMethod(g, OM_ADDMEMBER, s->scope_row);
    }
    DoMethod(g, OM_ADDMEMBER, s->facet_row);
    DoMethod(g, OM_ADDMEMBER, s->listview);
    /* MUI-P5-1: the canvas object sits beside the list, hidden until the style switch (MUI-P3-5) shows it. */
    {
        uint32_t sw = 0, sh = 0;
        int lc = 0;
        mui_screen_size(&sw, &sh, &lc);
        mui_grid_style grid = mui_grid_style_for((int32_t)sw, g_tokens[SEL_GUI_TOKEN_BACKGROUND] | 0xFF000000u, g_tokens[SEL_GUI_TOKEN_SURFACE] | 0xFF000000u, g_tokens[SEL_GUI_TOKEN_ACCENT] | 0xFF000000u);
        grid.scrim = g_tokens[SEL_GUI_TOKEN_SCRIM] | 0xFF000000u;
        s->grid_edge = grid.edge;
        s->list_base = 1u;
        s->canvas = mui_canvas_new(&grid, g_screen_rtg);
        if (s->canvas != NULL) {
            DoMethod(g, OM_ADDMEMBER, s->canvas);
            mui_canvas_input_set(s->canvas, (ULONG)CTL_GRID_IN);
            set(s->canvas, MUIA_ContextMenu, (ULONG)mui_song_context_menu()); /* right click on a tile: the Song menu on the cursor tile */
        }
    }
    return g;
}

/* One engine step into the controls: the frame through the dirty bits (mui_dirty_attrs) into set(), the button labels
 * (they depend on play, repeat and random state), and the list window when its rows changed. */
/* MUI-P4-8/9/16: the detail slot. Now Playing (artwork placeholder, title, artist, album, lyrics, next in queue), the song
 * information rows, and the tracker pattern rows. All text comes from the engine state; mui_detail_refresh refills it when the
 * signature of the shown values changes. */
static Object* mui_np_text(char* buf, size_t cap, const char* init, mui_label label) {
    snprintf(buf, cap, "%s", init);
    return mui_aatext(buf, mui_pens_label_tone(label), MUI_AA_ALIGN_LEFT, 0);
}

/* compact (I960c, design I949 section 6): the same text, Like, tabs and pages, built as the Now Playing main page: a heading, then the
 * art beside the four text rows and the heart, no visualizer strip (the Visualizer page owns the plugin). Full: the detail column. */
static Object* mui_detail_group(mui_state* s, int compact) {
    Object* g = mui_aapanel(MUI_AA_PANEL_PANEL, 0);
    Object* art = mui_aapanel_wh(MUI_AA_PANEL_RAISED, MUI_DETAIL_ART_PX, (int)mui_art_height(MUI_DETAIL_ART_PX, g_pixel_aspect_q8));
    Object* top = compact ? MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, (ULONG)TRUE, TAG_DONE) : NULL;
    Object* txt = compact ? MUI_NewObject((char*)MUIC_Group, TAG_DONE) : NULL;
    Object* like = NULL;
    Object* lyr_view;
    Object* info_g;
    Object* trk_g;
    uint32_t i;
    if (g == NULL) {
        return NULL;
    }
    s->np_lyric_buf[0] = '\0';
    s->np_title = mui_np_text(s->np_buf[0], sizeof s->np_buf[0], " ", MUI_LBL_TITLE);
    s->np_artist = mui_np_text(s->np_buf[1], sizeof s->np_buf[1], " ", MUI_LBL_ARTIST);
    s->np_album = mui_np_text(s->np_buf[2], sizeof s->np_buf[2], " ", MUI_LBL_ALBUM);
    s->np_note = mui_np_text(s->np_buf[3], sizeof s->np_buf[3], " ", MUI_LBL_UPCOMING);
    s->np_chapter = mui_np_text(s->np_buf[4], sizeof s->np_buf[4], " ", MUI_LBL_ALBUM);
    if (s->np_chapter != NULL) {
        set(s->np_chapter, MUIA_ShowMe, FALSE);
    }
    /* I1415: the load bar (Selecta_AAProgress) and its Cancel button, shown by mui_open_sync after 300 ms of loading. */
    s->np_gauge = mui_aaprogress_new(0, 100);
    s->np_prog = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, (ULONG)TRUE, MUIA_ShowMe, (ULONG)FALSE, TAG_DONE);
    if (s->np_prog != NULL && s->np_gauge != NULL) {
        DoMethod(s->np_prog, OM_ADDMEMBER, s->np_gauge);
        DoMethod(s->np_prog, OM_ADDMEMBER, mui_make_button_w("Cancel", NULL, CTL_OPEN_CANCEL, 0));
    }
    /* I1328: the sync card, the MUI twin of the desktop card (desktop_ui.c sync_card_draw): the shared line, a bar and Cancel. */
    s->sync_text = mui_np_text(s->sync_buf, sizeof s->sync_buf, " ", MUI_LBL_UPCOMING);
    s->sync_gauge = mui_aaprogress_new(0, 100);
    s->sync_card = MUI_NewObject((char*)MUIC_Group, MUIA_ShowMe, (ULONG)FALSE, TAG_DONE);
    if (s->sync_card != NULL && s->sync_text != NULL && s->sync_gauge != NULL) {
        Object* row = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, (ULONG)TRUE, TAG_DONE);
        DoMethod(s->sync_card, OM_ADDMEMBER, s->sync_text);
        if (row != NULL) {
            DoMethod(row, OM_ADDMEMBER, s->sync_gauge);
            DoMethod(row, OM_ADDMEMBER, mui_make_button_w("Cancel", NULL, CTL_SYNC_CANCEL, 0));
            DoMethod(s->sync_card, OM_ADDMEMBER, row);
        }
    }
    {
        mui_aalist_spec sp;
        memset(&sp, 0, sizeof sp);
        sp.active = -1;
        sp.row = mui_lyric_row;
        sp.ctx = s;
        sp.max_rows = 3;
        sp.no_select = 1; /* lyrics: one column, no selection, wheel only (design 3.6) */
        lyr_view = mui_aalist_new(&sp, &s->np_lyrics);
    }
    s->trk_ptr[0] = NULL;
    info_g = mui_string_aalist(s->si_ptr[0], 0, 6, &s->si_list[0]);
    s->info_list = s->si_list[0];
    s->si_ptr[0][0] = NULL;
    if (info_g != NULL) { /* I774n R11c: the five section lists under the tag rows, one scrolling page; empty sections hide */
        Object* contents = MUI_NewObject((char*)MUIC_Group, TAG_DONE);
        if (contents != NULL) {
            uint32_t k;
            DoMethod(contents, OM_ADDMEMBER, info_g);
            for (k = 1; k <= SEL_UIM_SI_SECTION_N; k++) {
                Object* lst;
                s->si_ptr[k][0] = NULL;
                lst = mui_string_aalist(s->si_ptr[k], 0, k == 3u ? 6 : 4, &s->si_list[k]);
                s->si_grp[k] = MUI_NewObject((char*)MUIC_Group, MUIA_ShowMe, (ULONG)FALSE, TAG_DONE);
                if (lst != NULL && s->si_grp[k] != NULL) {
                    DoMethod(s->si_grp[k], OM_ADDMEMBER, mui_aatext(sel_uim_si_sections[k - 1u], mui_pens_label_tone(MUI_LBL_SECTION), MUI_AA_ALIGN_LEFT, 0));
                    DoMethod(s->si_grp[k], OM_ADDMEMBER, lst);
                    DoMethod(s->si_list[k], MUIM_Notify, UPA_List_Picked, MUIV_EveryTime, MUIV_Notify_Application, 2, MUIM_Application_ReturnID, (ULONG)(CTL_SI_PICK_BASE + (LONG)k));
                    DoMethod(contents, OM_ADDMEMBER, s->si_grp[k]);
                }
            }
            info_g = mui_scroll_page(contents, 0);
        }
    }
    trk_g = mui_string_aalist(s->trk_ptr, 0, 8, &s->trk_list);
    if (s->info_list != NULL) {
        DoMethod(s->info_list, MUIM_Notify, UPA_List_Picked, MUIV_EveryTime, MUIV_Notify_Application, 2, MUIM_Application_ReturnID, (ULONG)CTL_INFO_PICK);
    }
    s->trk_group = MUI_NewObject((char*)MUIC_Group, MUIA_ShowMe, FALSE, TAG_DONE);
    /* I1125 (design I973 6a Q6): the Like heart sits on the Now Playing panel like the Mac np_like, not in the player bar. */
    like = mui_make_button_icon("Like", "Like", CTL_P4_BASE + (LONG)P4_LIKE);
    if (art != NULL) {
        s->np_cover = mui_canvas_cover_new(g_screen_rtg); /* I1399d */
        DoMethod(art, OM_ADDMEMBER, s->np_cover != NULL ? s->np_cover : MUI_NewObject((char*)MUIC_Rectangle, TAG_DONE)); /* a group needs one child */
    }
    if (compact && top != NULL && txt != NULL) {
        DoMethod(g, OM_ADDMEMBER, mui_aatext("Now Playing", mui_pens_label_tone(MUI_LBL_SECTION), MUI_AA_ALIGN_LEFT, 0));
        if (art != NULL) {
            DoMethod(top, OM_ADDMEMBER, art);
        }
        DoMethod(txt, OM_ADDMEMBER, s->np_title);
        if (s->np_chapter != NULL) {
            DoMethod(txt, OM_ADDMEMBER, s->np_chapter);
        }
        DoMethod(txt, OM_ADDMEMBER, s->np_artist);
        DoMethod(txt, OM_ADDMEMBER, s->np_album);
        DoMethod(txt, OM_ADDMEMBER, s->np_note);
        if (s->np_prog != NULL) {
            DoMethod(txt, OM_ADDMEMBER, s->np_prog);
        }
        if (s->sync_card != NULL) {
            DoMethod(txt, OM_ADDMEMBER, s->sync_card);
        }
        DoMethod(top, OM_ADDMEMBER, txt);
        if (like != NULL) {
            DoMethod(top, OM_ADDMEMBER, like);
        }
        DoMethod(g, OM_ADDMEMBER, top);
    } else {
        if (art != NULL) {
            DoMethod(g, OM_ADDMEMBER, art);
        }
        DoMethod(g, OM_ADDMEMBER, s->np_title);
        if (s->np_chapter != NULL) {
            DoMethod(g, OM_ADDMEMBER, s->np_chapter);
        }
        DoMethod(g, OM_ADDMEMBER, s->np_artist);
        DoMethod(g, OM_ADDMEMBER, s->np_album);
        DoMethod(g, OM_ADDMEMBER, s->np_note);
        if (s->np_prog != NULL) {
            DoMethod(g, OM_ADDMEMBER, s->np_prog);
        }
        if (s->sync_card != NULL) {
            DoMethod(g, OM_ADDMEMBER, s->sync_card);
        }
        if (like != NULL) {
            DoMethod(g, OM_ADDMEMBER, like);
        }
    }
    if (!compact && s->vizset.n > 0u) {
        s->cyc_viz = mui_make_cycle(s->vizset.name_, (LONG)s->vizset.sel, CTL_P4_BASE + P4_VIZPICK);
        s->viz_area = mui_vizarea_new(&s->vizset, g_tokens, g_screen_rtg, g_pixel_aspect_q8);
        mui_vizarea_set_cover(s->viz_area, mui_viz_cover_px, s); /* I1386m */
        if (s->cyc_viz != NULL && s->viz_area != NULL) {
            DoMethod(g, OM_ADDMEMBER, s->viz_area);
            DoMethod(g, OM_ADDMEMBER, s->cyc_viz);
        }
    }
    /* I667j (design 3.9): the detail tabs. Lyrics (with the upcoming queue), Info and Tracks are the pages of one page Group, switched
     * by an AATabs strip (a notification from UPA_Tabs_Active to MUIA_Group_ActivePage), instead of one tall stack. */
    {
        static const char* const tab_names[] = {"Lyrics", "Info", "Tracks", NULL};
        mui_aatabs_spec ts;
        Object* tabs;
        Object* pages = MUI_NewObject((char*)MUIC_Group, MUIA_Group_PageMode, (ULONG)TRUE, TAG_DONE);
        Object* page_lyr = MUI_NewObject((char*)MUIC_Group, TAG_DONE);
        Object* page_info = MUI_NewObject((char*)MUIC_Group, TAG_DONE);
        Object* page_trk = MUI_NewObject((char*)MUIC_Group, TAG_DONE);
        ts.captions = tab_names;
        ts.active = 0;
        tabs = mui_aatabs_new(&ts);
        s->np_tabs = tabs;
        if (pages != NULL && page_lyr != NULL && page_info != NULL && page_trk != NULL && tabs != NULL) {
            if (lyr_view != NULL) {
                DoMethod(page_lyr, OM_ADDMEMBER, lyr_view);
            }
            DoMethod(page_lyr, OM_ADDMEMBER, mui_aatext("Next in Queue", mui_pens_label_tone(MUI_LBL_SECTION), MUI_AA_ALIGN_CENTRE, 0));
            for (i = 0; i < 3; i++) {
                s->np_up[i] = mui_np_text(s->np_up_buf[i], sizeof s->np_up_buf[i], " ", MUI_LBL_UPCOMING);
                DoMethod(page_lyr, OM_ADDMEMBER, s->np_up[i]);
            }
            /* I1313d: players this machine cannot run, one row per line the registry filter wrote (st->players_off, never derived
             * here); the box stays hidden until a line arrives, as the text UI leaves the section out. */
            s->np_off_box = MUI_NewObject((char*)MUIC_Group, MUIA_ShowMe, FALSE, TAG_DONE);
            if (s->np_off_box != NULL) {
                DoMethod(s->np_off_box, OM_ADDMEMBER,
                         mui_aatext("Players Turned Off", mui_pens_label_tone(MUI_LBL_SECTION), MUI_AA_ALIGN_CENTRE, 0));
                for (i = 0; i < MUI_OFF_ROWS; i++) {
                    s->np_off[i] = mui_np_text(s->np_off_buf[i], sizeof s->np_off_buf[i], " ", MUI_LBL_UPCOMING);
                    DoMethod(s->np_off_box, OM_ADDMEMBER, s->np_off[i]);
                }
                DoMethod(page_lyr, OM_ADDMEMBER, s->np_off_box);
            }
            if (info_g != NULL) {
                DoMethod(page_info, OM_ADDMEMBER, info_g);
            } else {
                DoMethod(page_info, OM_ADDMEMBER, MUI_NewObject((char*)MUIC_Rectangle, TAG_DONE));
            }
            {
                /* I1178: the desktop Song Information flag buttons (Mark Wrong, Skip Song, Save Note); label and line from sel_uim_flag_*,
                 * the note comes from the command field as Rename's name does. */
                Object* fr = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, (ULONG)TRUE, TAG_DONE);
                uint32_t fk;
                for (fk = 0; fr != NULL && fk < 3u; fk++) {
                    const char* fl = mui_viewbtn_label(2u + fk);
                    Object* fb = mui_make_button_i(fl, fl, NULL, NULL, CTL_P4_BASE + (LONG)(P4_SIWRONG + fk), 100, 0, MUI_AA_ROLE_NORMAL);
                    if (fb != NULL) {
                        DoMethod(fr, OM_ADDMEMBER, fb);
                    }
                }
                if (fr != NULL) {
                    DoMethod(page_info, OM_ADDMEMBER, fr);
                }
            }
            if (s->trk_group != NULL && trk_g != NULL) {
                DoMethod(s->trk_group, OM_ADDMEMBER, trk_g);
                DoMethod(page_trk, OM_ADDMEMBER, s->trk_group);
                DoMethod(page_trk, OM_ADDMEMBER, mui_page_filler()); /* I1307: trk_group is hidden without rows */
            } else {
                DoMethod(page_trk, OM_ADDMEMBER, MUI_NewObject((char*)MUIC_Rectangle, TAG_DONE));
            }
            DoMethod(pages, OM_ADDMEMBER, page_lyr);
            DoMethod(pages, OM_ADDMEMBER, page_info);
            DoMethod(pages, OM_ADDMEMBER, page_trk);
            DoMethod(tabs, MUIM_Notify, UPA_Tabs_Active, MUIV_EveryTime, pages, 3, MUIM_Set, MUIA_Group_ActivePage, MUIV_TriggerValue);
            DoMethod(g, OM_ADDMEMBER, tabs);
            DoMethod(g, OM_ADDMEMBER, pages);
        }
    }
    return g;
}

/* I918: shows the tabs when every full plugin name fits the width of the page area (sel_uim_viz_tabs_fit, the rule the desktop UI uses),
 * else the cycle. Measured with the window font; called each wait turn while the page is shown, acts only on a change. */
static void mui_viz_chooser_update(mui_state* s) {
    int32_t w[MUI_VIZ_PLUGINS];
    uint32_t k;
    int on;
    if (s->tabs_viz_page == NULL || s->viz_page_area == NULL || _rp(s->viz_page_area) == NULL || _mwidth(s->viz_page_area) <= 0) {
        return;
    }
    for (k = 0; k < s->vizset.n && k < MUI_VIZ_PLUGINS; k++) {
        w[k] = (int32_t)TextLength(_rp(s->viz_page_area), (STRPTR)s->vizset.name_[k], (ULONG)strlen(s->vizset.name_[k])) + 24;
    }
    on = sel_uim_viz_tabs_fit(w, s->vizset.n, 4, (int32_t)_mwidth(s->viz_page_area));
    if (on != s->viz_tabs_on) {
        s->viz_tabs_on = on;
        DoMethod(s->main_pages, MUIM_Group_InitChange);
        set(s->tabs_viz_page, MUIA_ShowMe, (ULONG)on);
        set(s->cyc_viz_page, MUIA_ShowMe, (ULONG)!on);
        DoMethod(s->main_pages, MUIM_Group_ExitChange);
    }
}

/* I735: the main slot as a page group (MUI 3.8 Group_PageMode): page MUI_PANE_LIST is the song list group, MUI_PANE_VIZ the Visualizer
 * page, MUI_PANE_TRACKER the Pattern page. The Visualizer page reuses Selecta_VizArea (its own instance over the same vizset, so the
 * detail strip and the page both draw the one plugin) with the plugin picker; the Pattern page is an AAList over the rows
 * mui_detail_refresh fills for the detail tab. Both pages sit in the main slot, which mui_layout_map shows at every width. */
static Object* mui_main_pages(mui_state* s, Object* np_page) {
    Object* list_g = mui_main_group(s);
    Object* pages = MUI_NewObject((char*)MUIC_Group, MUIA_Group_PageMode, (ULONG)TRUE, TAG_DONE);
    Object* viz_g = MUI_NewObject((char*)MUIC_Group, TAG_DONE);
    Object* trk_g = MUI_NewObject((char*)MUIC_Group, TAG_DONE);
    Object* rows = mui_string_aalist(s->trk_ptr, 0, 16, &s->trk_page_list);
    if (list_g == NULL || pages == NULL || viz_g == NULL || trk_g == NULL) {
        return list_g;
    }
    if (s->vizset.n > 0u) {
        s->cyc_viz_page = mui_make_cycle(s->vizset.name_, (LONG)s->vizset.sel, CTL_P4_BASE + P4_VIZPICK);
        s->viz_page_area = mui_vizarea_new(&s->vizset, g_tokens, g_screen_rtg, g_pixel_aspect_q8);
        mui_vizarea_set_cover(s->viz_page_area, mui_viz_cover_px, s); /* I1386m */
        mui_vizarea_set_tall(s->viz_page_area);
    }
    if (s->cyc_viz_page != NULL && s->viz_page_area != NULL) {
        /* I918: one chooser above the one area. Tabs with the full names when they fit the page width, else the cycle; both exist and
         * mui_viz_chooser_update shows the one the measured width allows. A tab click sets the cycle, whose notification is the one
         * control id (P4_VIZPICK), so the pick runs the same handler either way. */
        mui_aatabs_spec ts;
        ts.captions = s->vizset.name_;
        ts.active = (int)s->vizset.sel;
        s->tabs_viz_page = s->vizset.n <= MUI_AATABS_MAX ? mui_aatabs_new(&ts) : NULL;
        s->viz_tabs_on = -1;
        if (s->tabs_viz_page != NULL) {
            set(s->tabs_viz_page, MUIA_ShowMe, FALSE);
            DoMethod(s->tabs_viz_page, MUIM_Notify, UPA_Tabs_Active, MUIV_EveryTime, s->cyc_viz_page, 3, MUIM_Set, UPA_Cycle_Active, MUIV_TriggerValue);
            DoMethod(viz_g, OM_ADDMEMBER, s->tabs_viz_page);
        }
        DoMethod(viz_g, OM_ADDMEMBER, s->cyc_viz_page);
        DoMethod(viz_g, OM_ADDMEMBER, s->viz_page_area);
    } else {
        DoMethod(viz_g, OM_ADDMEMBER, mui_aatext("No visualizer plugin is loaded", MUI_AA_TONE_NORMAL, MUI_AA_ALIGN_LEFT, 1));
        /* I1307: a lone text has a fixed maximum height; the page group takes its pages' smallest maximum and the body row
         * the smallest of its columns, so without this filler the window stops ~150 rows short of an 800x600 screen. */
        DoMethod(viz_g, OM_ADDMEMBER, MUI_NewObject((char*)MUIC_Rectangle, TAG_DONE)); /* I1307: unbounded page height */
    }
    DoMethod(trk_g, OM_ADDMEMBER, rows != NULL ? rows : MUI_NewObject((char*)MUIC_Rectangle, TAG_DONE));
    /* I1358: the list page stacks the toolbar, crumb row, state line, mode, scope and facet rows and the list, and each row shows once data
     * arrives (crumb row, facet row): its minimum grew 179 -> 207 -> 227 after the window opened, so on a 640x256 AGA screen the root minimum
     * passed the screen and MUI 3.8 closed the window. The ladder only checks the minimum at open time. The page scrolls on a compact
     * screen (mui_scroll_page, as the Now Playing page, I1350), so no later row can raise the window minimum. */
    {
        Object* list_wrap = mui_scroll_page(list_g, 0);
        DoMethod(pages, OM_ADDMEMBER, list_wrap != NULL ? list_wrap : list_g);
    }
    DoMethod(pages, OM_ADDMEMBER, viz_g);
    DoMethod(pages, OM_ADDMEMBER, trk_g);
    /* I960a/c: page MUI_PANE_NOWPLAYING is the compact Now Playing group; the full class keeps an empty page so the page index exists. */
    /* I1350: the Now Playing page alone needed 253 rows, so the window minimum (page group = max over pages) exceeded a 640x256 AGA
     * screen and the window refused to open; the page scrolls (mui_scroll_page). */
    {
        Object* np_wrap = np_page != NULL ? mui_scroll_page(np_page, 0) : NULL;
        DoMethod(pages, OM_ADDMEMBER, np_wrap != NULL ? np_wrap : MUI_NewObject((char*)MUIC_Rectangle, TAG_DONE));
    }
    s->main_pages = pages;
    return pages;
}

/* The page entry: shows the pane of `page` (mui_pane_open counts it), whatever opened it (the Mac UI's key, the View menu item). */
static void mui_pane_show(mui_state* s, uint32_t page) {
    uint32_t pane = mui_pane_open(&s->pane, page);
    if (pane == MUI_PANE_NOWPLAYING) {
        s->p4[P4_NPPAGE]++; /* I960d sentinel: the Now Playing page was shown */
    }
    if (s->main_pages != NULL) {
        set(s->main_pages, MUIA_Group_ActivePage, (ULONG)pane);
    }
}

static const char* mui_base_name(const char* path) {
    const char* b = path, *p;
    for (p = path; *p != '\0'; p++) {
        if (*p == '/' || *p == ':') {
            b = p + 1;
        }
    }
    return b;
}

static void mui_flat(char* d, size_t cap, const char* src) {
    size_t i = 0;
    for (; src != NULL && src[i] != '\0' && i + 1 < cap; i++) {
        d[i] = (unsigned char)src[i] < 32u ? ' ' : src[i];
    }
    d[i] = '\0';
}

/* I285o8 (design i285o section 6): chapter ticks on the seek slider and the chapter menu items follow the song. The marks are permille of
 * the bar (sel_uim_chapter_marks on width 1000), so a resize needs no new set; the slider class maps them to pixels. */
static void mui_chapter_sync(mui_state* s, const sel_state* st) {
    static uint16_t marks[SEL_CHAPTERS_MAX];
    static uint32_t n_set = 0xFFFFFFFFu;
    static uint16_t shown[SEL_CHAPTERS_MAX];
    uint32_t n = sel_uim_chapter_marks(&st->song, 1000u, marks, SEL_CHAPTERS_MAX), i;
    int changed = n != n_set;
    for (i = 0; i < n && !changed; i++) {
        changed = marks[i] != shown[i];
    }
    if (changed && s->seek != NULL) {
        memcpy(shown, marks, n * sizeof marks[0]);
        n_set = n;
#ifdef UPA_Slider_Marks /* the up-mcc attribute (S: UWORD* permille array, copied; UPA_Slider_MarkCount LONG), from <mcc/up.h> via mui_aawrap.h */
        SetAttrs(s->seek, UPA_Slider_Marks, (ULONG)shown, UPA_Slider_MarkCount, (ULONG)n, TAG_DONE);
#endif
        for (i = 0; i < 2u; i++) {
            if (g_chap_item[i] != NULL) {
                SetAttrs(g_chap_item[i], MUIA_Menuitem_Enabled, (ULONG)(sel_uim_chapter_actions_enabled(&st->song) ? TRUE : FALSE), TAG_DONE);
            }
        }
    }
}

static void mui_detail_refresh(mui_state* s, const sel_state* st) {
    const sel_song_state* so = &st->song;
    const sel_pattern_view* pv = st->pattern;
    uint32_t sig, i, n, k;
    const char* title, *artist, *album, *lyr;
    if (s->np_title == NULL) {
        return;
    }
    /* The pattern window follows the play position: ask again when the order or the row moved. */
    if (so->path != NULL && (so->pattern_pos.order != s->pat_order || so->pattern_pos.row != s->pat_row || s->pat_asked == 0u)) {
        s->pat_order = so->pattern_pos.order;
        s->pat_row = so->pattern_pos.row;
        s->pat_asked = 1u;
        sel_engine_pattern_request(s->engine, s->pat_order, s->pat_row, MUI_TRK_ROWS);
    }
    sig = 2166136261u;
#define MUI_SIG(v) (sig = (sig ^ (uint32_t)(v)) * 16777619u)
    for (k = 0; so->path != NULL && so->path[k] != '\0'; k++) {
        MUI_SIG(so->path[k]);
    }
    MUI_SIG(so->subsong);
    MUI_SIG(so->subsong_count);
    MUI_SIG(so->bank_missing);
    MUI_SIG(so->chapter_index); /* I285o8: the chapter row follows playback */
    MUI_SIG(so->chapter_count);
    MUI_SIG(st->lyric_line);
    MUI_SIG(st->lyric_lines);
    MUI_SIG(st->queue_playing);
    MUI_SIG(st->queue_count);
    MUI_SIG(pv != NULL ? pv->seq : 0u);
    {
        const char* off;
        for (off = st->players_off; off != NULL && *off != '\0'; off++) { /* each line's bytes, then its NUL, until the empty line */
            MUI_SIG(*off);
            if (off[1] == '\0') {
                MUI_SIG(0);
                off++;
            }
        }
    }
    MUI_SIG(s->si_found_open);
    for (k = 0; st->panel != NULL && st->panel[k] != '\0' && k < 8192u; k++) { /* the bake sections land after the song: a changed panel rebuilds the rows */
        MUI_SIG(st->panel[k]);
    }
    if (sig == s->detail_sig) {
        return;
    }
    s->detail_sig = sig;
    title = so->path != NULL ? (const char*)sel_tag_find(so->meta, SEL_META_TITLE, 0) : NULL;
    artist = so->path != NULL ? (const char*)sel_tag_find(so->meta, SEL_META_AUTHOR, 0) : NULL;
    album = so->path != NULL ? (const char*)sel_tag_find(so->meta, SEL_META_RELEASE, 0) : NULL;
    if ((title == NULL || title[0] == '\0') && so->path != NULL) {
        title = mui_base_name(so->path);
    }
    mui_flat(s->np_buf[0], sizeof s->np_buf[0], title != NULL && title[0] != '\0' ? title : " ");
    mui_flat(s->np_buf[1], sizeof s->np_buf[1], artist != NULL && artist[0] != '\0' ? artist : " ");
    if (s->np_buf[0][0] != ' ') { /* I1387b: a blank placeholder stays one space */
        sel_uim_tidy_info("Title", s->np_buf[0], sizeof s->np_buf[0]);
    }
    if (s->np_buf[1][0] != ' ') {
        sel_uim_tidy_info("Author", s->np_buf[1], sizeof s->np_buf[1]);
    }
    mui_flat(s->np_buf[2], sizeof s->np_buf[2], album != NULL && album[0] != '\0' ? album : " ");
    if (s->np_buf[2][0] != ' ') {
        sel_uim_tidy_info("Release", s->np_buf[2], sizeof s->np_buf[2]);
    }
    {   /* I1399d: the song's generated cover (kind FORMAT: its format family), label and title bottom left */
        const char* base = so->path != NULL ? mui_base_name(so->path) : NULL;
        const char* dot = base != NULL ? strrchr(base, '.') : NULL;
        const char* ttl = so->path != NULL ? s->np_buf[0] : "";
        uint32_t tint = g_tokens[sel_cover_kind_token(SEL_COVER_KIND_FORMAT)] & 0xFFFFFFu;
        if (s->np_cover != NULL) {
            mui_canvas_set_cover(s->np_cover, SEL_COVER_KIND_FORMAT, tint, dot != NULL ? dot + 1 : NULL, ttl);
        }
        if (s->bar_cover != NULL) {
            mui_canvas_set_cover(s->bar_cover, SEL_COVER_KIND_FORMAT, tint, dot != NULL ? dot + 1 : NULL, ttl);
        }
        /* I1440q3: the real cover (the DeepSID composer photo is a SID song's cover) over the generated one, once per song; RTG draws it */
        if (strcmp(s->np_img_path, so->path != NULL ? so->path : "") != 0) {
            uint32_t* px = so->path != NULL ? mui_cover_image(s->art, so->path, MUI_COVER_EDGE, 0u) : NULL;
            snprintf(s->np_img_path, sizeof s->np_img_path, "%s", so->path != NULL ? so->path : "");
            if (s->np_cover != NULL) {
                mui_canvas_set_image(s->np_cover, px, MUI_COVER_EDGE);
            }
            if (s->bar_cover != NULL) {
                mui_canvas_set_image(s->bar_cover, px, MUI_COVER_EDGE);
            }
            free(px);
            mui_vizarea_cover_changed(s->viz_area); /* I1386m: Cover Art redraws for the new song */
            mui_vizarea_cover_changed(s->viz_page_area);
        }
    }
    mui_text_set(s->np_title, s->np_buf[0]);
    mui_text_set(s->np_artist, s->np_buf[1]);
    mui_text_set(s->np_album, s->np_buf[2]);
    mui_flat(s->np_buf[3], sizeof s->np_buf[3], sel_uim_np_note(so) != NULL ? sel_uim_np_note(so) : " "); /* I1127c */
    mui_text_set(s->np_note, s->np_buf[3]);
    if (s->np_chapter != NULL) { /* I285o8: the nppanel chapter line; hidden when the song has none */
        char chap[sizeof s->np_buf[4]];
        int on = sel_uim_np_chapter(so, chap, sizeof chap);
        ULONG shown = 0;
        mui_flat(s->np_buf[4], sizeof s->np_buf[4], on ? chap : " ");
        mui_text_set(s->np_chapter, s->np_buf[4]);
        GetAttr(MUIA_ShowMe, s->np_chapter, &shown);
        if ((shown != 0) != (on != 0)) { /* a ShowMe set relayouts the window; only on a change (lyric lines also move the sig) */
            set(s->np_chapter, MUIA_ShowMe, on ? TRUE : FALSE);
        }
    }
    /* Lyrics: plain text whole; synced lyrics show the current line and the next. */
    lyr = st->lyric_text;
    if (lyr != NULL) {
        snprintf(s->np_lyric_buf, sizeof s->np_lyric_buf, "%s", lyr);
    } else if (st->lyric_current != NULL || st->lyric_next != NULL) {
        snprintf(s->np_lyric_buf, sizeof s->np_lyric_buf, "%s\n%s", st->lyric_current != NULL ? st->lyric_current : "",
                 st->lyric_next != NULL ? st->lyric_next : "");
    } else {
        s->np_lyric_buf[0] = '\0';
    }
    set(s->np_lyrics, UPA_List_Count, (ULONG)mui_text_lines(s->np_lyric_buf));
    /* Next in queue: the three entries after the playing one. */
    n = 0;
    for (i = 0; i < st->queue_count && st->queue != NULL; i++) {
        if (st->queue[i].id == st->queue_playing) {
            n = i + 1u;
            break;
        }
    }
    for (i = 0; i < 3u; i++) {
        const char* p = n + i < st->queue_count && st->queue != NULL ? st->queue_text + st->queue[n + i].path_offset : NULL;
        char name[128];
        if (p != NULL) {
            (void)sel_engine_queue_name(s->engine, p, name, sizeof name); /* I1522-YTNAME2: youtube:<id> shows its title */
        }
        mui_flat(s->np_up_buf[i], sizeof s->np_up_buf[i], p != NULL ? name : " ");
        mui_text_set(s->np_up[i], s->np_up_buf[i]);
    }
    /* I1313d: the registry's own "why off" lines, as the text UI shows them; rows past the last line stay blank. */
    if (s->np_off_box != NULL) {
        const char* line = st->players_off;
        for (i = 0; i < MUI_OFF_ROWS; i++) {
            int have = line != NULL && line[0] != '\0';
            mui_flat(s->np_off_buf[i], sizeof s->np_off_buf[i], have ? line : " ");
            mui_text_set(s->np_off[i], s->np_off_buf[i]);
            line = have ? line + strlen(line) + 1u : NULL;
        }
        set(s->np_off_box, MUIA_ShowMe, st->players_off != NULL && st->players_off[0] != '\0' ? TRUE : FALSE);
    }
    if (title != NULL && title[0] != '\0') {
        s->p4[P4_NP]++;
    }
    /* Song information: one "Label: value" row per meta tag the song carries, then the subsong line. */
    if (s->info_list != NULL) {
        uint32_t tag, rows = 0;
        for (tag = SEL_META_TITLE; so->path != NULL && sel_tag_name(tag) != NULL && rows < MUI_INFO_MAX - 1u; tag++) {
            sel_tag_type ty;
            char lab[48], val[96];
            uintptr_t v = sel_tag_find(so->meta, tag, 0);
            if (v == 0 || sel_tag_type_of(tag, &ty) == 0) {
                continue;
            }
            sel_uim_tag_label(tag, lab, sizeof lab);
            if (ty == SEL_TT_STR) {
                mui_flat(val, sizeof val, (const char*)v);
            } else if (ty == SEL_TT_INT) {
                snprintf(val, sizeof val, "%lu", (unsigned long)v);
            } else {
                continue;
            }
            sel_uim_tidy_info(lab, val, sizeof val); /* I1387b */
            snprintf(s->info_buf[rows], sizeof s->info_buf[rows], "%s: %s", lab, val);
            s->info_sec[rows] = 0u;
            s->info_csdb[rows] = 0;
            s->info_url[rows] = 0u;
            s->info_fk[rows] = -1;
            rows++;
        }
        if (s->slide_video[0] != '\0' && so->path != NULL && rows < MUI_INFO_MAX - 1u) { /* I1465m: the song's video link, as the text UI's "Demo" line */
            char vid[160];
            mui_flat(vid, sizeof vid, s->slide_video);
            snprintf(s->info_buf[rows], sizeof s->info_buf[rows], "Demo video: %s", vid);
            s->info_sec[rows] = 0u;
            s->info_csdb[rows] = 0;
            s->info_url[rows] = 1u;
            s->info_fk[rows] = -1;
            rows++;
        }
        /* I1440r: the catalogue and DeepSID rows the engine took from the library (label NUL value NUL pairs, the Mac and text order: after the
         * meta tags); CSDb releases are text rows, the thumbnails wait for a datatype image object. */
        if (st->panel != NULL) {
            const char* p = st->panel;
            uint32_t seen = 0u, in_sect = 0u, r; /* as the Mac walk: bit 0 Release, bit 1 Year already shown above the sections */
            int fk = -1;
            uint32_t sec = 0u; /* the list the following rows go to */
            for (r = 0; r < rows; r++) {
                seen |= (strncmp(s->info_buf[r], "Release:", 8) == 0 ? 1u : 0u) | (strncmp(s->info_buf[r], "Year:", 5) == 0 ? 2u : 0u);
            }
            while (*p != '\0' && rows < MUI_INFO_MAX - 1u) {
                const char* value = p + strlen(p) + 1;
                const char* text;
                int kind = (int)sel_uim_si_panel_kind(p, &text);
                char val[176];
                int8_t row_fk = -1;
                mui_flat(val, sizeof val, value);
                p = value + strlen(value) + 1;
                in_sect |= kind == (int)SEL_UIM_SI_HEADING;
                if (kind == (int)SEL_UIM_SI_CREDIT) {
                    uint32_t bit = strcmp(text, "Release") == 0 ? 1u : strcmp(text, "Year") == 0 ? 2u : 0u;
                    if (in_sect && (seen & bit) != 0u) { /* the tag or catalogue row above already shows it */
                        continue;
                    }
                    seen |= bit;
                }
                if (kind == (int)SEL_UIM_SI_FOUND_KIND) {
                    char cnt[176]; /* AMIGA16: as wide as val, which it copies */
                    fk = sel_uim_si_found_index(text);
                    row_fk = (int8_t)fk;
                    snprintf(cnt, sizeof cnt, "%s", val);
                    snprintf(val, sizeof val, "%s (%s names)", cnt, fk >= 0 && (s->si_found_open & (1u << fk)) != 0u ? "hide" : "show");
                } else if (kind == (int)SEL_UIM_SI_FOUND_NAME && (fk < 0 || (s->si_found_open & (1u << fk)) == 0u)) {
                    continue;
                } else if (kind == (int)SEL_UIM_SI_HEADING || kind == (int)SEL_UIM_SI_CREDIT) {
                    fk = -1;
                }
                sel_uim_tidy_info(text, val, sizeof val); /* I1387b */
                if (kind == (int)SEL_UIM_SI_HEADING) {
                    int si = sel_uim_si_section_index(text);
                    sec = si >= 0 ? (uint32_t)si + 1u : 0u;
                    if (si >= 0) { /* the section list has its own heading object */
                        continue;
                    }
                    snprintf(s->info_buf[rows], sizeof s->info_buf[rows], "%s", text);
                } else if (text[0] == '\0') {
                    snprintf(s->info_buf[rows], sizeof s->info_buf[rows], "    %s", val);
                } else {
                    snprintf(s->info_buf[rows], sizeof s->info_buf[rows], "%s: %s", text, val);
                }
                s->info_sec[rows] = (uint8_t)sec;
                s->info_csdb[rows] = sel_csdb_row_id(value); /* I1440q2: a click on the row opens the release page */
                s->info_url[rows] = kind == (int)SEL_UIM_SI_CREDIT && strstr(val, "https://") != NULL ? 1u : 0u; /* I1465m: a YouTube capture row opens its video */
                s->info_fk[rows] = row_fk;
                rows++;
            }
        }
        if (so->path != NULL && so->subsong_count > 1u) {
            snprintf(s->info_buf[rows], sizeof s->info_buf[rows], "Subsong: %lu of %lu", (unsigned long)so->subsong + 1ul,
                     (unsigned long)so->subsong_count);
            s->info_sec[rows] = 0u;
            s->info_csdb[rows] = 0;
            s->info_url[rows] = 0u;
            s->info_fk[rows] = -1;
            rows++;
        }
        {   /* I774n R11c: spread the buffer rows over the six lists; an empty section hides */
            uint32_t sec_n[SEL_UIM_SI_SECTION_N + 1] = {0}, r, L;
            for (r = 0; r < rows; r++) {
                L = s->info_sec[r];
                s->si_ptr[L][sec_n[L]] = s->info_buf[r];
                s->si_idx[L][sec_n[L]++] = (uint8_t)r;
            }
            for (L = 0; L <= SEL_UIM_SI_SECTION_N; L++) {
                s->si_ptr[L][sec_n[L]] = NULL;
                if (s->si_list[L] != NULL) {
                    set(s->si_list[L], UPA_List_Count, (ULONG)sec_n[L]);
                }
                if (L > 0u && s->si_grp[L] != NULL) {
                    set(s->si_grp[L], MUIA_ShowMe, sec_n[L] > 0u ? TRUE : FALSE);
                }
            }
        }
        if (rows > 0u) {
            s->p4[P4_SONGINFO]++;
        }
    }
    /* Tracker pattern rows, only when the engine answered with pattern data. */
    if (s->trk_list != NULL) {
        uint32_t rows = 0;
        s->trk_ptr[0] = NULL;
        if (pv != NULL && pv->valid != 0u) {
            uint32_t ch = pv->channels < MUI_TRK_CHANNELS ? pv->channels : MUI_TRK_CHANNELS;
            for (i = 0; i < pv->row_n && rows < MUI_TRK_ROWS; i++) {
                char* o = s->trk_buf[rows];
                size_t used;
                uint32_t c;
                snprintf(o, sizeof s->trk_buf[rows], "%02lX", (unsigned long)(pv->row_lo + i));
                for (c = 0; c < ch; c++) {
                    char cell[40];
                    used = strlen(o);
                    mui_tracker_cell_text(&pv->cell[i][c], cell, sizeof cell);
                    snprintf(o + used, sizeof s->trk_buf[rows] - used, " | %s", cell);
                }
                s->trk_ptr[rows] = o;
                rows++;
            }
            s->trk_ptr[rows] = NULL;
            if (rows > 0u) {
                s->p4[P4_TRACKER]++;
            }
        }
        set(s->trk_list, UPA_List_Count, (ULONG)rows);
        if (s->trk_page_list != NULL) { /* I735: the Pattern page shows the same rows */
            set(s->trk_page_list, UPA_List_Count, (ULONG)rows);
        }
        set(s->trk_group, MUIA_ShowMe, rows > 0u ? TRUE : FALSE);
    }
}

/* I795: the joined engine lines of the top bar Browse button; also the history key of the Browse page. */
static void mui_browse_key(char* out, size_t cap) {
    uint32_t k;
    out[0] = '\0';
    for (k = 0; k < MUI_TOPBAR_BROWSE_LINES; k++) {
        size_t n = strlen(out);
        snprintf(out + n, cap - n, "%s%s", k > 0 ? ";" : "", mui_topbar_browse_lines[k]);
    }
}

/* A cheap signature of the rows the Home page shows: when it is unchanged the controls keep their captions and counts. */
static uint32_t mui_home_signature(const sel_view_state* v, const sel_route_entry* cur) {
    uint32_t h = 2166136261u, k;
    const char* p;
    h = (h ^ (cur != NULL ? cur->id + 1u : 0u)) * 16777619u;
    for (k = 0; k < v->row_n; k++) {
        h = (h ^ (v->rows[k].kind + 1u)) * 16777619u;
        for (p = v->rows[k].text != NULL ? v->rows[k].text : ""; *p != '\0'; p++) {
            h = (h ^ (uint32_t)(unsigned char)*p) * 16777619u;
        }
    }
    return h;
}

/* I795 (P1): fill the quick tiles and the shelf slots from the Home view. On a Show all page only the chosen shelf shows, with all its rows. */
static void mui_home_fill(mui_state* s, const sel_view_state* v, const sel_route_entry* cur) {
    uint32_t k, sig = mui_home_signature(v, cur);
    int on_shelf = cur != NULL && cur->page == (uint32_t)SEL_ROUTE_PAGE_SHELF;
    if (sig == s->home_sig) {
        return;
    }
    s->home_sig = sig;
    mui_home_split(v, &s->home);
    set(s->quick_row, MUIA_ShowMe, !on_shelf && s->home.quick_n > 0u ? TRUE : FALSE);
    for (k = 0; k < MUI_HOME_QUICK_MAX; k++) {
        int on = !on_shelf && k < s->home.quick_n;
        if (on) {
            const char* text = v->rows[s->home.quick_first + k].text;
            mui_caption_set(s->quick_btn[k], text != NULL ? text : " ");
        }
        set(s->quick_btn[k], MUIA_ShowMe, on ? TRUE : FALSE);
    }
    for (k = 0; k < MUI_HOME_SHELF_MAX; k++) {
        mui_shelf sh;
        int on = 0;
        memset(&sh, 0, sizeof sh);
        if (on_shelf) {
            on = k == 0u && mui_shelf_find(v, cur->id, &sh) != 0u;
        } else if (k < s->home.shelf_n) {
            sh = s->home.shelf[k];
            sh.count = sh.count > MUI_HOME_SHELF_ROWS ? MUI_HOME_SHELF_ROWS : sh.count;
            on = 1;
        }
        if (on) {
            const char* text = v->rows[sh.heading].text;
            s->shelf_first[k] = sh.first;
            s->shelf_id[k] = sh.id;
            snprintf(s->shelf_head_buf[k], sizeof s->shelf_head_buf[k], "%s", text != NULL ? text : " ");
            mui_text_set(s->shelf_head[k], s->shelf_head_buf[k]);
            SetAttrs(s->shelf_list[k], UPA_List_Count, (ULONG)sh.count, UPA_List_Active, (ULONG)-1L, TAG_DONE);
        }
        set(s->shelf_all[k], MUIA_ShowMe, on && !on_shelf ? TRUE : FALSE);
        set(s->shelf_grp[k], MUIA_ShowMe, on ? TRUE : FALSE);
    }
}

/* I795 (P4): the Browse tiles from the engine's format and composer lists. */
static void mui_browse_fill(mui_state* s, const sel_state* st) {
    uint32_t k, sig = (uint32_t)(st->formats != NULL) + 2u * (uint32_t)(st->composers != NULL);
    mui_btile t[MUI_TILE_MAX];
    uint32_t n = mui_browse_tiles(st, t, MUI_TILE_MAX);
    for (k = 0; k < n; k++) {
        sig = sig * 31u + t[k].count + (uint32_t)(unsigned char)t[k].label[0];
    }
    if (sig == s->tile_sig && n == s->tile_n) {
        return;
    }
    s->tile_sig = sig;
    s->tile_n = n;
    memcpy(s->tile, t, sizeof s->tile);
    for (k = 0; k < MUI_TILE_MAX; k++) {
        if (k < n) {
            char cap[160];
            mui_tile_caption(&t[k], cap, sizeof cap);
            mui_caption_set(s->tile_btn[k], cap);
        }
        set(s->tile_btn[k], MUIA_ShowMe, k < n ? TRUE : FALSE);
    }
}

/* The page that shows in the main panel: the collection page (P3), the Home page and Show all page (P1), the Browse tile page (P4), else
 * the main list; and the Search facet chips (P5) above the list while its source is Search. */
static void mui_list_pane_set(mui_state* s);
static void mui_list_pane_sync(mui_state* s);
static void mui_col_tiles_sync(mui_state* s, const sel_collection_page* pg);
static void mui_pages_sync(mui_state* s, const sel_state* st, const sel_route_entry* cur, int col) {
    const sel_view_state* v = st->view;
    char key[128];
    int home = 0, browse = 0, facet = 0, srcp = 0, modes = 0, scope = 0;
    uint32_t scope_idx = sel_uim_scope_index(st->options[SEL_OPT_SCOPE]);
    if (v != NULL && v->source == SEL_VIEW_HOME && (cur == NULL || cur->page == (uint32_t)SEL_ROUTE_PAGE_HOME || cur->page == (uint32_t)SEL_ROUTE_PAGE_SHELF)) {
        home = 1;
    }
    mui_browse_key(key, sizeof key);
    if (cur != NULL && cur->page >= (uint32_t)SEL_ROUTE_PAGE_OTHER_BASE && strcmp(cur->key, key) == 0) {
        browse = 1;
    }
    if (cur != NULL && cur->page >= (uint32_t)SEL_ROUTE_PAGE_OTHER_BASE && strncmp(cur->key, "SOURCES", 7) == 0 && (cur->key[7] == '\0' || cur->key[7] == ';')) {
        srcp = 1; /* I1175: the Sources tile and the Sources mode both enter this page */
    }
    modes = !col && !home && !browse;
    if (v != NULL && v->source == SEL_VIEW_SEARCH && !col) {
        facet = 1;
    }
    scope = v != NULL && v->source == SEL_VIEW_QUEUE && !col && !home && !browse && !srcp; /* I1176 */
    if (scope && scope_idx != s->scope_seen) {
        s->scope_seen = scope_idx; /* the engine option is the truth; the Cycle follows it */
        set(s->cyc_scope, UPA_Cycle_Active, (ULONG)scope_idx);
    }
    if (home) {
        mui_home_fill(s, v, cur);
    }
    if (browse) {
        mui_browse_fill(s, st);
    }
    if (srcp && s->src_gen_seen != s->srcs.gen) {
        s->src_gen_seen = s->srcs.gen;
        SetAttrs(s->src_list, UPA_List_Count, (ULONG)s->srcs.n, TAG_DONE);
    }
    if (col != s->col_shown || home != s->home_shown || browse != s->browse_shown || facet != s->facet_shown || srcp != s->src_shown || modes != s->modes_shown || scope != s->scope_shown) {
        ULONG parent = 0;
        uint32_t k;
        s->col_shown = col;
        s->home_shown = home;
        s->browse_shown = browse;
        s->facet_shown = facet;
        s->src_shown = srcp;
        s->modes_shown = modes;
        s->scope_shown = scope;
        GetAttr(MUIA_Parent, s->col_page, &parent);
        if (parent != 0) {
            DoMethod((Object*)parent, MUIM_Group_InitChange);
        }
        set(s->col_page, MUIA_ShowMe, col ? TRUE : FALSE);
        set(s->home_page, MUIA_ShowMe, home ? TRUE : FALSE);
        set(s->browse_page, MUIA_ShowMe, browse ? TRUE : FALSE);
        set(s->facet_row, MUIA_ShowMe, facet ? TRUE : FALSE);
        set(s->src_page, MUIA_ShowMe, srcp ? TRUE : FALSE);
        set(s->mode_row, MUIA_ShowMe, modes ? TRUE : FALSE);
        set(s->scope_row, MUIA_ShowMe, scope ? TRUE : FALSE);
        s->list_base = col || home || browse || srcp ? 0u : 1u; /* I1473g6: the list or the canvas, mui_list_pane_set */
        if (!col) {
            s->col_tiles_on = 0; /* I1388L-MUIGRID: the tiles belong to the collection page */
        }
        mui_list_pane_set(s);
        for (k = 0; k < SEL_UIM_SEARCH_FACETS; k++) {
            mui_btn_on(s->facet_btn[k], mui_facet_on(s->search_facet, k));
        }
        if (parent != 0) {
            DoMethod((Object*)parent, MUIM_Group_ExitChange);
        }
    }
}

/* I1306b: the posted song_briefs read of the shown collection page (the text UI's model, uimodel/briefs.h). A landed answer redraws the
 * list (setting the count always redraws an AAList); a new page posts its read once. */
/* I1440q: the about block into the header rows, through the shared sel_uim_about_line (the text UI's reader; numbers the Link rows). */
static void mui_col_about_sync(mui_state* s, const sel_collection_page* pg) {
    const char* about = pg->kind == (uint32_t)SEL_LIB_ITEM_COMPOSER ? pg->about : "";
    char lab[48], val[192];
    uint32_t i;
    ULONG parent = 0;
    GetAttr(MUIA_Parent, s->col_about_grp, &parent);
    if (parent != 0) {
        DoMethod((Object*)parent, MUIM_Group_InitChange);
    }
    DoMethod(s->col_about_grp, MUIM_Group_InitChange);
    for (i = 0; i < MUI_ABOUT_MAX; i++) {
        int on = sel_uim_about_line(about, i, MUI_ABOUT_MAX, lab, sizeof lab, val, sizeof val);
        if (on) {
            mui_text_set(s->col_about_lab[i], lab);
            mui_text_set(s->col_about_val[i], val);
            snprintf(s->col_about_url[i], sizeof s->col_about_url[i], "%s", strncmp(lab, "Link", 4) == 0 ? val : "");
        } else {
            s->col_about_url[i][0] = '\0';
        }
        set(s->col_about_open[i], MUIA_ShowMe, s->col_about_url[i][0] != '\0' ? TRUE : FALSE);
        set(s->col_about_row[i], MUIA_ShowMe, on ? TRUE : FALSE);
    }
    set(s->col_about_grp, MUIA_ShowMe, *about != '\0' && !s->col_tiles_on ? TRUE : FALSE); /* the Mac hides the about block in tile mode */
    DoMethod(s->col_about_grp, MUIM_Group_ExitChange);
    if (parent != 0) {
        DoMethod((Object*)parent, MUIM_Group_ExitChange);
    }
}

static void mui_col_briefs(mui_state* s, const sel_collection_page* pg, int col) {
    if (sel_uim_briefs_take(&s->col_brf, s->engine) && col && pg != NULL && pg->serial == s->col_brf.serial) {
        SetAttrs(s->col_list, UPA_List_Count, (ULONG)mui_col_shown(pg), TAG_DONE);
    }
    if (!col || mui_col_groups(pg) || !sel_uim_briefs_due(&s->col_brf, s->engine, pg)) { /* I1440s: group rows are not songs */
        return;
    }
    free(s->col_brf.buf);
    s->col_brf.cap = sel_uim_briefs_cap(pg);
    s->col_brf.buf = (char*)malloc(s->col_brf.cap);
    (void)sel_uim_briefs_post(&s->col_brf, s->engine, pg);
}

/* I1440q5: as the desktop (col_round_art): a composer page with a DeepSID header shows the cover of its first song. I1440q7: the cover blob
 * may land after the page first synced (fetched on demand); every commit moves library_serial (the desktop's lib_serial_seen), so
 * mui_route_sync calls this again for a page still without a photo when that serial moved. */
static void mui_col_photo_sync(mui_state* s, const sel_collection_page* pg, uint32_t lib_serial) {
    uint32_t* px;
    ULONG par = 0;
    if (s->col_photo == NULL) {
        return;
    }
    s->col_photo_lib = lib_serial;
    px = pg->kind == (uint32_t)SEL_LIB_ITEM_COMPOSER && pg->about[0] != '\0' && pg->songs > 0u && pg->rows != NULL && !mui_col_groups(pg)
             ? mui_cover_image(s->art, pg->rows, MUI_COVER_EDGE, 0u) : NULL;
    s->col_photo_have = px != NULL;
    mui_canvas_set_image(s->col_photo, px, MUI_COVER_EDGE);
    free(px);
    GetAttr(MUIA_Parent, s->col_photo_box, &par);
    if (par != 0) {
        DoMethod((Object*)par, MUIM_Group_InitChange);
    }
    set(s->col_photo_box, MUIA_ShowMe, s->col_photo_have ? TRUE : FALSE);
    if (par != 0) {
        DoMethod((Object*)par, MUIM_Group_ExitChange);
    }
}

/* I794: the route history drives the top bar Back / Forward state and which of the two main views shows: the collection page (P3) when
 * the history is on an album, artist or composer page the engine has built, else the main list (Home, Show all, doors). */
static void mui_route_sync(mui_state* s, const sel_state* st) {
    const sel_collection_page* pg = st->collection;
    const sel_route_entry* cur = mui_route_cur(&s->route);
    int col = cur != NULL && mui_route_on_collection(&s->route) && pg != NULL && pg->kind == cur->kind &&
              strncmp(pg->key, cur->key, strcspn(cur->key, "\x1f\x1e")) == 0 && pg->key[strcspn(cur->key, "\x1f\x1e")] == '\0'; /* I1440s: a source drill key is the source, US, the level */
    int lit = mui_route_lit_door(&s->route); /* I797 (S2): the door of the current page takes the SELECTED face, the others none */
    uint32_t dk;
    for (dk = 0; dk < MUI_SIDEBAR_DOORS; dk++) {
        if (s->door_btn[dk] != NULL) {
            mui_btn_on(s->door_btn[dk], (int)dk == lit);
        }
    }
    if (s->nav_back != NULL) {
        int back_off = mui_route_can(&s->route, -1) ? FALSE : TRUE, fwd_off = mui_route_can(&s->route, 1) ? FALSE : TRUE;
        if (mui_flag_commit(&s->nav_back_dis, back_off)) { /* I966: only on a change */
            set(s->nav_back, MUIA_Disabled, back_off);
        }
        if (mui_flag_commit(&s->nav_fwd_dis, fwd_off)) {
            set(s->nav_fwd, MUIA_Disabled, fwd_off);
        }
    }
    int wait = !col && cur != NULL && mui_route_on_collection(&s->route); /* I1396: the asked page is not built yet */
    if (wait != s->col_wait) {
        s->col_wait = wait;
        if (wait) {
            s->col_serial = pg != NULL ? pg->serial - 1u : ~0u; /* an older serial never comes back, so the landed page always refills */
            snprintf(s->col_title_buf, sizeof s->col_title_buf, "%s", "Loading...");
            s->col_meta_buf[0] = '\0';
            mui_text_set(s->col_title, s->col_title_buf);
            mui_text_set(s->col_meta, s->col_meta_buf);
            SetAttrs(s->col_list, UPA_List_Count, (ULONG)1, UPA_List_Active, (ULONG)-1L, TAG_DONE);
        }
    }
    ULONG chg = 0;
    if (col && (pg->serial != s->col_serial || (pg->kind == (uint32_t)SEL_LIB_ITEM_SOURCE && s->srcs.gen != s->col_src_gen))) {
        /* I1482: one relayout for every ShowMe below; unbatched, each one relaid the scroll page and left areas blank until hover */
        GetAttr(MUIA_Parent, s->col_page, &chg);
        if (chg != 0) {
            DoMethod((Object*)chg, MUIM_Group_InitChange);
        }
        s->col_src_gen = s->srcs.gen;
        if (pg->kind == (uint32_t)SEL_LIB_ITEM_SOURCE) { /* the desktop col_src_status + Sync; no dialog on the row click */
            int on;
            uint32_t row = mui_srcs_page(&s->srcs, pg->key, s->col_src_buf, sizeof s->col_src_buf, &on);
            if (row < s->srcs.n) { /* I1484: the switch shows the source's state */
                SetAttrs(s->col_src_switch, MUIA_NoNotify, TRUE, MUIA_Selected, (ULONG)(s->srcs.it[row].enabled != 0), TAG_DONE);
            }
            mui_text_set(s->col_src_text, s->col_src_buf);
            set(s->col_src_sync, MUIA_ShowMe, on ? TRUE : FALSE);
        }
        set(s->col_src_row, MUIA_ShowMe, pg->kind == (uint32_t)SEL_LIB_ITEM_SOURCE ? TRUE : FALSE);
    }
    if (col && pg->serial != s->col_serial) {
        s->col_serial = pg->serial;
        snprintf(s->col_title_buf, sizeof s->col_title_buf, "%s", pg->title);
        snprintf(s->col_meta_buf, sizeof s->col_meta_buf, "%s%s%s%s%u songs", pg->sub, pg->sub[0] != '\0' ? " - " : "", pg->year != 0u ? "" : "",
                 pg->year != 0u ? "" : "", (unsigned)pg->songs);
        if (pg->year != 0u) {
            size_t n = strlen(s->col_meta_buf);
            snprintf(s->col_meta_buf + n, sizeof s->col_meta_buf - n, " - %u", (unsigned)pg->year);
        }
        mui_text_set(s->col_title, s->col_title_buf);
        mui_text_set(s->col_meta, s->col_meta_buf);
        mui_col_about_sync(s, pg);
        mui_col_photo_sync(s, pg, st->library_serial);
        set(s->col_artist, MUIA_ShowMe, pg->kind == (uint32_t)SEL_LIB_ITEM_ALBUM && pg->sub[0] != '\0' ? TRUE : FALSE);
        set(s->col_composer, MUIA_ShowMe, pg->kind == (uint32_t)SEL_LIB_ITEM_ARTIST && pg->composer_key[0] != '\0' ? TRUE : FALSE);
        if (mui_col_groups(pg)) { /* I1442b: skip, source and find come from the page key; the list shows the window plus Previous / Next */
            char dpath[160];
            sel_uim_drill_key_parse(pg->key, s->drl_src, sizeof s->drl_src, dpath, sizeof dpath, &s->drl_skip, s->drl_find, sizeof s->drl_find);
            s->drl_vn = mui_drill_filter(pg, "", s->drl_ord, (uint32_t)SEL_DRILL_WINDOW);
            s->drl_find_due = 0u;
            if (s->drl_find[0] == '\0') {
                SetAttrs(s->col_find, MUIA_String_Contents, (ULONG) "", TAG_DONE); /* a new level starts unfiltered */
            }
            {
                char cl[4][96];
                uint32_t k;
                s->drl_cn = sel_uim_drill_crumbs(pg->key, pg->title, pg->drill_path, cl, s->drl_cpath);
                for (k = 0; k < 4u; k++) {
                    if (k < s->drl_cn) {
                        snprintf(s->col_crumb_buf[k], sizeof s->col_crumb_buf[k], "%s", cl[k]);
                        mui_caption_set(s->col_crumb[k], s->col_crumb_buf[k]);
                        set(s->col_crumb[k], MUIA_Disabled, k + 1u == s->drl_cn ? TRUE : FALSE);
                    }
                    set(s->col_crumb[k], MUIA_ShowMe, k < s->drl_cn ? TRUE : FALSE);
                }
                set(s->col_crumb_grp, MUIA_ShowMe, TRUE);
            }
        } else {
            s->drl_skip = 0u;
            s->drl_vn = 0u;
            s->drl_cn = 0u;
            {
                uint32_t k;
                for (k = 0; k < 4u; k++) {
                    set(s->col_crumb[k], MUIA_ShowMe, FALSE);
                }
            }
            if (strcmp(pg->key, s->col_find_key) != 0) { /* LIST-FILTERS-D4F7c: a new page starts unfiltered (the engine resets its view on open) */
                snprintf(s->col_find_key, sizeof s->col_find_key, "%s", pg->key);
                s->drl_find_due = 0u;
                SetAttrs(s->col_find, MUIA_String_Contents, (ULONG) "", TAG_DONE);
            }
        }
        {
            int fshow;
            if (mui_col_groups(pg)) {
                fshow = sel_uim_drill_filterable(pg->drill, pg->drill_path, pg->songs, s->drl_skip, s->drl_find);
            } else { /* LIST-FILTERS-D4F7c: every page with rows and every source page; stays while an applied filter shows no rows (Mac col_tools_shown) */
                fshow = pg->songs > 0u || pg->kind == (uint32_t)SEL_LIB_ITEM_SOURCE || pg->filter[0] != '\0';
                set(s->col_crumb_grp, MUIA_ShowMe, fshow ? TRUE : FALSE); /* the field lives in the crumb row; its crumb buttons are hidden here */
            }
            set(s->col_find, MUIA_ShowMe, fshow ? TRUE : FALSE);
        }
        SetAttrs(s->col_list, UPA_List_Count, (ULONG)(mui_col_groups(pg) ? mui_drill_rows(pg, s->drl_skip, s->drl_vn) : mui_col_shown(pg)), UPA_List_Active, (ULONG)-1L, TAG_DONE);
        {
            int32_t first;
            if (mui_route_take_scroll(&s->route, &first)) { /* I1329i: Back or Forward: the list is where it was left */
                SetAttrs(s->col_list, UPA_List_First, (ULONG)first, TAG_DONE);
            }
        }
    }
    if (col && !s->col_photo_have && s->col_photo != NULL && st->library_serial != s->col_photo_lib) { /* I1440q7: a cover that landed later */
        mui_col_photo_sync(s, pg, st->library_serial);
    }
    if (col) { /* I1440n3: the Tag button follows the page's tags and the active tag; shown only when there is something to pick or clear */
        char tl[96];
        int show = pg->tag[0] != '\0' || sel_uim_tag_count(pg) > 0u;
        sel_uim_tagchip_label(pg->tag, tl, sizeof tl);
        if (strcmp(tl, s->col_tag_buf) != 0) {
            snprintf(s->col_tag_buf, sizeof s->col_tag_buf, "%s", tl);
            mui_caption_set(s->col_tag, s->col_tag_buf);
        }
        set(s->col_tag, MUIA_ShowMe, show ? TRUE : FALSE);
        if (strcmp(mui_col_sort_label(pg->sort), s->col_sort_buf) != 0) { /* I1388L-mui: the Sort caption follows the engine's sort */
            snprintf(s->col_sort_buf, sizeof s->col_sort_buf, "%s", mui_col_sort_label(pg->sort));
            mui_caption_set(s->col_sort, s->col_sort_buf);
        }
        set(s->col_sort, MUIA_ShowMe, !mui_col_groups(pg) && pg->songs > 1u ? TRUE : FALSE);
        mui_col_view_load(s);
        mui_col_style_sync(s, pg);
        mui_col_tiles_sync(s, pg);
    }
    if (chg != 0) {
        DoMethod((Object*)chg, MUIM_Group_ExitChange);
    }
    if (col && s->drl_find_due != 0u && (int32_t)(mui_now_ms() - s->drl_find_due) >= 0 && mui_col_groups(pg)) { /* I1442b: the debounced filter */
        char text[160];
        s->drl_find_due = 0u;
        mui_str_utf8(s->col_find, text, sizeof text);
        if (sel_uim_drill_engine_find(pg->drill_path)) { /* the engine narrows these levels: reopen in place, no route entry */
            char line[512];
            if (strcmp(text, s->drl_find) != 0 && mui_drill_find_line(s->drl_src, pg->drill_path, text, line, sizeof line) != 0u) {
                mui_engine_line(s, line);
            }
        } else { /* the level is one window: the shared local match narrows it */
            s->drl_vn = mui_drill_filter(pg, text, s->drl_ord, (uint32_t)SEL_DRILL_WINDOW);
            SetAttrs(s->col_list, UPA_List_Count, (ULONG)mui_drill_rows(pg, s->drl_skip, s->drl_vn), UPA_List_Active, (ULONG)-1L, TAG_DONE);
        }
    }
    if (col && s->drl_find_due != 0u && (int32_t)(mui_now_ms() - s->drl_find_due) >= 0 && !mui_col_groups(pg)) { /* LIST-FILTERS-D4F7c: the engine filters the rows, keeping the sort */
        char text[160], line[128];
        s->drl_find_due = 0u;
        mui_str_utf8(s->col_find, text, sizeof text);
        mui_col_filter_line(text, pg->sort, pg->descending, line, sizeof line);
        (void)mui_engine_line(s, line);
    }
    mui_col_briefs(s, pg, col);
    mui_pages_sync(s, st, cur, col || wait);
}

static void mui_palette_sync(mui_state* s);
static void mui_apply_layout(mui_state* s);

/* I1173: Full, Window, Mini, Visual (the actions layout_*; PREF_SET ui.desktop.mode). The map under the mode decides which regions show
 * (map/mui_layout.c); Visual shows the Visualizer pane in the main region and leaving it returns to the list. */
static void mui_mode_apply(mui_state* s, uint32_t mode) {
    uint32_t before = s->lay.mode;
    if (mode == before) {
        return;
    }
    s->uim.layout = mode;
    if (s->lay.width == 0u) {
        s->lay.mode = (uint8_t)mode; /* not sized yet: the first resize check builds the map under this mode */
    } else {
        mui_layout_map_wide(&s->lay, s->lay.width, s->lay.height, g_screen_rtg ? SEL_UIM_TIER_DEFAULT : SEL_UIM_TIER_BITMAP,
                            s->lay.detail_hidden, s->lay.side_wide, mode);
        mui_apply_layout(s);
    }
    if (mode == SEL_UIM_LAYOUT_VISUAL) {
        mui_pane_show(s, mui_pane_page(MUI_PANE_VIZ));
    } else if (before == SEL_UIM_LAYOUT_VISUAL) {
        mui_pane_show(s, mui_pane_page(MUI_PANE_LIST));
    }
}

/* UI_ON_EVENT: a layout change arrives as SEL_EVT_PREFS_CHANGED (key, value), like the desktop's desk_on_event. Only the request is
 * recorded here; mui_refresh applies it on the window's own turn. */
static void mui_on_event(void* state, const sel_message* evt) {
    mui_state* s = (mui_state*)state;
    uint32_t mode;
    if (s != NULL && evt != NULL && evt->id == SEL_EVT_PREFS_CHANGED && evt->argc > 1u && evt->args[0].type == SEL_ARG_STR &&
        evt->args[1].type == SEL_ARG_STR && mui_mode_from_pref(evt->args[0].v.s, evt->args[1].v.s, &mode)) {
        s->mode_pending = mode + 1u;
    }
    if (s != NULL && evt != NULL && evt->id == SEL_EVT_LOG && evt->argc > 0u && evt->args[0].type == SEL_ARG_STR &&
        sel_uim_log_toast_text(evt->args[0].v.s) != NULL) { /* I285n2j2: same words as the desktop toast, on the status bar */
        snprintf(s->fail_pending, sizeof s->fail_pending, "%s", sel_uim_log_toast_text(evt->args[0].v.s));
    }
    if (s != NULL && evt != NULL && evt->id == SEL_EVT_ERROR && evt->argc > 0u && evt->args[0].type == SEL_ARG_STR) {
        const char* code = evt->args[0].v.s;
        const char* detail = evt->argc > 1u && evt->args[1].type == SEL_ARG_STR ? evt->args[1].v.s : "";
        char text[96];
        if (sel_uim_open_fail_text(code, detail, text, sizeof text)) { /* I1383b: same words as the desktop toast */
            snprintf(s->fail_pending, sizeof s->fail_pending, "%s", text);
        }
    }
    if (s != NULL && evt != NULL) {
        if (s->sync_all.active && evt->id == SEL_EVT_LIBRARY_RESULT && evt->argc > 0u && evt->args[0].type == SEL_ARG_TAGS &&
            sel_tag_find(evt->args[0].v.t, SEL_SRC_KEY, 0) != 0) { /* I1486: a SOURCES row of the Sync Sources ask */
            sel_uim_src_row row;
            sel_uim_src_parse(evt->args[0].v.t, &row);
            sel_uim_sync_all_row(&s->sync_all, &row);
        }
        {
            uint32_t was = s->srcs.pending, i;
            mui_srcs_event(&s->srcs, evt); /* I1175: SOURCES rows, sync completion and sync errors */
            for (i = 0; i < s->srcs.n; i++) { /* I1555-VIS: a row this event settled feeds the Sync Sources run; its end names the failures */
                if ((was & ~s->srcs.pending & (1u << i)) != 0u &&
                    sel_uim_sync_all_outcome(&s->sync_all, s->srcs.it[i].key, (s->srcs.failed & (1u << i)) != 0u)) {
                    sel_uim_sync_all_summary(&s->sync_all, s->fail_pending, sizeof s->fail_pending); /* shown by mui_refresh */
                }
            }
        }
    }
}

/* I1415: poll the open progress on the refresh tick (a snapshot read, nothing blocks). Below 300 ms nothing shows. Shown: the phase
 * text in the note line, the progress bar (empty while the total is unknown) and Cancel; the list row of the OPEN path gets the percent
 * (mui_refresh reads prog_path and prog_pct). On the way out the note line is refilled by forcing mui_detail_refresh. */
static void mui_open_sync(mui_state* s) {
    sel_open_progress p;
    int on;
    if (s->np_prog == NULL) {
        return;
    }
    sel_engine_open_progress(s->engine, &p);
    on = p.active != 0u && p.elapsed_ms >= 300u;
    if (on) {
        char txt[sizeof s->np_buf[3]];
        int32_t fr = sel_open_progress_fraction(&p);
        uint32_t pct = fr < 0 ? 0u : (uint32_t)(((uint64_t)fr * 100u) >> 16);
        sel_open_progress_text(&p, txt, sizeof txt);
        if (strcmp(txt, s->np_buf[3]) != 0) {
            snprintf(s->np_buf[3], sizeof s->np_buf[3], "%s", txt);
            mui_text_set(s->np_note, s->np_buf[3]);
        }
        uint32_t key = fr < 0 ? 1000u : pct + 1u; /* 0 = none, 1000 = unknown total ("..." in the list) */
        if (key != s->prog_pct) {
            set(s->np_gauge, UPA_Progress_Value, (ULONG)pct);
        }
        s->prog_pct = key;
        snprintf(s->prog_path, sizeof s->prog_path, "%s", p.path);
    } else {
        s->prog_pct = 0u;
        s->prog_path[0] = '\0';
    }
    if (on != (int)s->prog_on) {
        ULONG parent = 0;
        s->prog_on = (uint32_t)on;
        GetAttr(MUIA_Parent, s->np_prog, &parent);
        if (parent != 0) {
            DoMethod((Object*)parent, MUIM_Group_InitChange);
        }
        set(s->np_prog, MUIA_ShowMe, on ? TRUE : FALSE);
        if (parent != 0) {
            DoMethod((Object*)parent, MUIM_Group_ExitChange);
        }
        if (!on) {
            s->detail_sig = ~s->detail_sig; /* mui_detail_refresh rewrites the note line */
        }
    }
}

/* I1328: poll the source sync on the refresh tick, as the desktop desk_sync_follow: a snapshot read under no lock, so it never waits
 * on the sync. Shown while a sync runs: the shared line (sel_sync_progress_text), the bar by done/total (empty while the source gave
 * no total) and Cancel; hidden when the engine reports the sync ended. */
static void mui_sync_card_sync(mui_state* s) {
    sel_sync_progress sp;
    int on;
    if (s->sync_card == NULL) {
        return;
    }
    sel_engine_sync_progress(s->engine, &sp);
    on = sp.active != 0u;
    if (on) {
        char txt[sizeof s->sync_buf];
        uint32_t pct = sp.total > 0u ? (uint32_t)(((uint64_t)(sp.done < sp.total ? sp.done : sp.total) * 100u) / sp.total) : 0u;
        sel_sync_progress_text(&sp, txt, sizeof txt);
        if (strcmp(txt, s->sync_buf) != 0) {
            snprintf(s->sync_buf, sizeof s->sync_buf, "%s", txt);
            mui_text_set(s->sync_text, s->sync_buf);
        }
        if (pct + 1u != s->sync_pct) {
            set(s->sync_gauge, UPA_Progress_Value, (ULONG)pct);
            s->sync_pct = pct + 1u;
        }
    } else {
        s->sync_pct = 0u;
    }
    if (on != (int)s->sync_on) {
        ULONG parent = 0;
        s->sync_on = (uint32_t)on;
        GetAttr(MUIA_Parent, s->sync_card, &parent);
        if (parent != 0) {
            DoMethod((Object*)parent, MUIM_Group_InitChange);
        }
        set(s->sync_card, MUIA_ShowMe, on ? TRUE : FALSE);
        if (parent != 0) {
            DoMethod((Object*)parent, MUIM_Group_ExitChange);
        }
    }
}

/* I1455 / I1454: the Now Playing cover's download spinner and cover slide show, once per refresh. The spinner turns
 * while a cover is fetched (the Mac draws the same ring); the slide show steps the playing song's stills (cover + dz<k>)
 * every art.slideshow_seconds, and a hard cut to the next still (the crossfade and side scroll are not built). Both cap the
 * wait turn so the clock is sampled. */
static void mui_cover_tick(mui_state* s, const sel_state* st) {
    const sel_song_state* so = &st->song;
    const sel_host* host = sel_engine_plugin_host(s->engine);
    int pend = so->path != NULL && sel_engine_cover_fetching(s->engine, so->path); /* NP-SPINNER-8C4F: this song's cover only */
    uint32_t shown = 0u;
    s->wait_cap_ms = 0u;
    if (s->np_cover != NULL) {
        mui_canvas_set_spin(s->np_cover, pend ? (int)sel_gui_spinner_lead(mui_now_ms()) : -1,
                            g_tokens[SEL_GUI_TOKEN_ACCENT] & 0xFFFFFFu, g_tokens[SEL_GUI_TOKEN_TEXT_MUTED] & 0xFFFFFFu);
    }
    if (pend) {
        s->wait_cap_ms = g_screen_rtg ? 100u : 250u;
    }
    if (so->path == NULL || s->art == NULL || s->art->find == NULL || s->art->get == NULL || s->np_cover == NULL) {
        if (s->np_cover != NULL) {
            mui_canvas_set_overlay(s->np_cover, NULL, NULL, 0u, 0u, 0u); /* I1502b: a stopped player shows none */
        }
        return;
    }
    if (strcmp(s->slide_path, so->path) != 0 || st->library_serial != s->slide_lib) {
        int64_t album = s->art->find(s->art->ctx, so->path);
        uint32_t kinds = album != 0 && s->art->kinds != NULL ? s->art->kinds(s->art->ctx, album) : 0u;
        char vid[sizeof s->slide_video];
        uint32_t vn = album != 0 && (kinds & SEL_ART_KIND_VIDEO) != 0u ? (s->art->get)(s->art->ctx, album, "dz_video", (uint8_t*)vid, sizeof vid - 1u) : 0u;
        snprintf(s->slide_path, sizeof s->slide_path, "%s", so->path);
        s->slide_frames = sel_uim_art_frames(kinds);
        s->slide_kinds = kinds;
        s->slide_lib = st->library_serial;
        vid[vn < sizeof vid ? vn : sizeof vid - 1u] = '\0';
        if (strcmp(vid, s->slide_video) != 0) {
            snprintf(s->slide_video, sizeof s->slide_video, "%s", vid);
            s->detail_sig = ~s->detail_sig; /* the Song Information rows pick the link up */
        }
    }
    if (s->slide_frames > 1u) {
        const char* secs = host != NULL && host->config_get != NULL ? host->config_get(host, "art.slideshow_seconds", "6") : "6";
        if (sel_uim_slide_step(&s->slide, so->path, s->slide_frames, st->play == SEL_PLAYING, mui_now_ms(), sel_uim_slide_period_ms(secs))) {
            uint32_t* px = mui_cover_image(s->art, so->path, MUI_COVER_EDGE, s->slide.idx);
            mui_canvas_set_image(s->np_cover, px, MUI_COVER_EDGE);
            if (s->bar_cover != NULL) {
                mui_canvas_set_image(s->bar_cover, px, MUI_COVER_EDGE);
            }
            free(px);
        }
        if (st->play == SEL_PLAYING && (s->wait_cap_ms == 0u || s->wait_cap_ms > 1000u)) {
            s->wait_cap_ms = 1000u;
        }
    }
    /* I1502b: the Mac rule (cover_overlay_text): the shown still is slide.idx only for the playing song with a slide show; the overlay
     * rides the portrait still. Reached with slide_frames <= 1 too (a photo cover without screenshots). A blank placeholder is empty. */
    if (s->slide_frames > 1u && strcmp(s->slide.key, so->path) == 0) {
        shown = s->slide.idx;
    }
    {
        int on = sel_uim_art_photo_shown(s->slide_kinds, shown) && s->np_buf[0][0] != ' ';
        mui_canvas_set_overlay(s->np_cover, on ? (s->np_buf[1][0] != ' ' ? s->np_buf[1] : "") : NULL, on ? s->np_buf[0] : NULL,
                               g_tokens[SEL_GUI_TOKEN_SCRIM] & 0xFFFFFFu, g_tokens[SEL_GUI_TOKEN_TEXT] & 0xFFFFFFu,
                               g_tokens[SEL_GUI_TOKEN_TEXT_MUTED] & 0xFFFFFFu);
    }
    snprintf(s->slide_stat, sizeof s->slide_stat, "of=%u frame=%u switches=%u overlay=%u", (unsigned)s->slide_frames, (unsigned)s->slide.idx,
             (unsigned)s->slide.switches, (unsigned)mui_canvas_overlay_shown(s->np_cover));
}

/* I1473g6: the list and the canvas share one slot; the list shows on a list page unless the style is Grid, the canvas on the opposite.
 * Sets only on a change (I966). The caller holds the parent's InitChange. */
static void mui_list_pane_set(mui_state* s) {
    if (mui_flag_commit(&s->list_show, s->list_base && !s->grid_on)) {
        set(s->listview, MUIA_ShowMe, s->list_base && !s->grid_on ? TRUE : FALSE);
    }
    if (s->canvas != NULL && mui_flag_commit(&s->canvas_show, (s->list_base && s->grid_on) || s->col_tiles_on)) {
        set(s->canvas, MUIA_ShowMe, (s->list_base && s->grid_on) || s->col_tiles_on ? TRUE : FALSE);
    }
    if (s->col_lg != NULL && mui_flag_commit(&s->lg_show, !s->col_tiles_on)) { /* I1388L-MUIGRID: tiles replace the song list */
        set(s->col_lg, MUIA_ShowMe, s->col_tiles_on ? FALSE : TRUE);
    }
}

static void mui_list_pane_sync(mui_state* s) {
    ULONG parent = 0;
    uint32_t list_on = s->list_base && !s->grid_on, canvas_on = (s->list_base && s->grid_on) || s->col_tiles_on, lg_on = !s->col_tiles_on;
    if (s->canvas == NULL || (s->list_show.known && s->list_show.value == list_on && s->canvas_show.known && s->canvas_show.value == canvas_on &&
                              s->lg_show.known && s->lg_show.value == lg_on)) {
        return;
    }
    GetAttr(MUIA_Parent, s->canvas, &parent);
    if (parent != 0) {
        DoMethod((Object*)parent, MUIM_Group_InitChange);
    }
    mui_list_pane_set(s);
    if (parent != 0) {
        DoMethod((Object*)parent, MUIM_Group_ExitChange);
    }
}

/* I1473g8: show the style chooser buttons the mask offers on a Library or Search list, mark the current style. Writes only on a change (I966). */
static void mui_style_chooser_sync(mui_state* s, const sel_view_state* v, int list_page) {
    mui_style_choice c[3];
    uint32_t k, n = list_page ? mui_style_chooser(v->source, v->style, mui_view_style_mask(), c) : 0u, sig = 0;
    for (k = 0; k < n; k++) {
        sig |= (1u << c[k].slot) | (c[k].selected ? 16u << c[k].slot : 0u);
    }
    if (mui_queue_page(s, v)) { /* VIEWSW-D4F7: the Queue offers the collection style (col_view), the styles the mask allows */
        mui_col_view_load(s);
        n = mui_style_chooser(SEL_VIEW_QUERY, SEL_VIEW_STYLE_REGULAR, mui_view_style_mask(), c);
        for (k = 0; k < n; k++) {
            sig |= (1u << c[k].slot) | (mui_col_view_from_slot(c[k].slot) == s->col_view ? 16u << c[k].slot : 0u);
        }
    }
    if (sig == s->style_sig || s->mode_row == NULL) {
        return;
    }
    s->style_sig = sig;
    DoMethod(s->mode_row, MUIM_Group_InitChange);
    for (k = 0; k < 3u; k++) {
        if (s->style_btn[k] != NULL) {
            set(s->style_btn[k], MUIA_ShowMe, (sig & (1u << k)) != 0u ? TRUE : FALSE);
            mui_btn_on(s->style_btn[k], (sig & (16u << k)) != 0u);
        }
    }
    DoMethod(s->mode_row, MUIM_Group_ExitChange);
}

/* I1473g6: one Grid frame. The engine window is columns x (visible rows + 1) so the row below the fold is on hand; the tiles come from
 * the window (headings skipped, so the cursor counts the non-heading rows before it); a cover that arrived redraws through
 * mui_canvas_invalidate (the tiles, hence the signature, did not change). */
/* The canvas setup both pages share: the art loader at the style's edge, the flow mode, the fit. Returns the tiles the window wants. */
static uint32_t mui_grid_prep(mui_state* s, int flow) {
    uint32_t cols = 0, rows = 0, want;
    if (s->grid_art != NULL && flow != s->flow_on) { /* I1473g8b6 D-F1: the one loader reopens at the style's edge (flow 144 / 12 slots) */
        mui_grid_art_close(s->grid_art);
        s->grid_art = NULL;
    }
    if (s->grid_art == NULL && s->art != NULL) {
        s->grid_art = mui_grid_art_open(s->art, mui_cover_album_image, mui_flow_art_edge(s->grid_edge, flow), mui_flow_art_slots(MUI_GRID_ART_SLOTS, flow));
    }
    mui_canvas_grid_fit(s->canvas, &cols, &rows);
    s->grid_cols = cols;
    if (flow != s->flow_on) { /* I1473g8b4: set_flow resets the glide, so only on a change */
        mui_canvas_set_flow(s->canvas, flow);
        s->flow_on = flow;
    }
    want = flow ? MUI_ROWS_MAX : cols * (rows + 1u); /* the flow shows a strip around the cursor: the Mac's 64-row window */
    return want > MUI_ROWS_MAX ? MUI_ROWS_MAX : want;
}

/* Tiles from a row array, art tick, one canvas frame. `sel` is the row index of the cursor, or >= row_n for none. */
static void mui_grid_push(mui_state* s, const sel_view_row* rows, uint32_t row_n, uint32_t sel, int sel_valid) {
    uint32_t n = mui_grid_tiles_rows(rows, row_n, s->grid_tiles, MUI_ROWS_MAX), cur = 0, k;
    for (k = 0; sel_valid && k < sel && k < row_n; k++) {
        cur += rows[k].kind != (uint32_t)SEL_ROW_HEADING;
    }
    if (!sel_valid || cur >= n) {
        cur = n; /* no tile selected */
    }
    if (s->grid_art != NULL && mui_grid_art_tick(s->grid_art, s->grid_tiles, n) != 0) {
        mui_canvas_invalidate(s->canvas);
    }
    mui_canvas_set_grid(s->canvas, s->grid_tiles, n, cur, s->grid_art != NULL ? mui_grid_art_get : NULL, s->grid_art);
    s->grid_n = n;
}

static void mui_grid_refresh(mui_state* s, const sel_view_state* v) {
    int flow = mui_queue_page(s, v) ? s->col_view == 2u : v->style == (uint32_t)SEL_VIEW_STYLE_COVERFLOW;
    uint32_t want = mui_grid_prep(s, flow);
    if ((s->grid_cols != 0u || flow) && want != s->grid_win) {
        char line[32];
        snprintf(line, sizeof line, "VIEW_WINDOW %u", (unsigned)want);
        mui_engine_line(s, line);
        s->grid_win = want;
    }
    mui_grid_push(s, v->rows, v->row_n, v->cursor - v->window_start, v->cursor >= v->window_start && v->cursor - v->window_start < v->row_n);
}

/* I1388L-MUIGRID rows 3-5 (design 2026-11-27-mui-collection-grid.md): the collection page's tiles. The window is a slice of the shown order
 * around col_cur, built by the shared sel_uim_col_tile_rows; col_base is the shown index of tile 0. */
static void mui_col_grid_refresh(mui_state* s, const sel_collection_page* pg) {
    static sel_view_row rows[MUI_ROWS_MAX];
    static char text[MUI_ROWS_MAX][128];
    uint32_t want = mui_grid_prep(s, s->col_view == 2u), shown = mui_col_shown(pg);
    if (s->col_cur >= shown) {
        s->col_cur = shown > 0u ? shown - 1u : 0u;
    }
    s->col_base = sel_uim_col_tile_base(s->col_cur, shown, want);
    s->col_n = (uint32_t)sel_uim_col_tile_rows(pg, &s->col_brf, s->col_base, want, rows, text);
    mui_grid_push(s, rows, s->col_n, s->col_cur - s->col_base, 1);
}

/* The collection page shows tiles while the chosen style is not List and the chooser is shown (the desktop col_tiles_on). Called every update
 * of a collection page; a change swaps the song list for the canvas and back (the list then lands on the tile cursor). */
static void mui_col_tiles_sync(mui_state* s, const sel_collection_page* pg) {
    int on = pg != NULL && s->canvas != NULL && s->col_view != 0u && mui_col_view_shown(pg, pg->drill != (uint32_t)SEL_DRILL_PAGE_NONE ? 1u : 0u);
    if (pg != NULL && strcmp(pg->key, s->col_page_key) != 0) {
        snprintf(s->col_page_key, sizeof s->col_page_key, "%s", pg->key);
        s->col_cur = 0u;
    }
    if (on != s->col_tiles_on) {
        s->col_tiles_on = on;
        if (!on && pg != NULL && s->col_list != NULL) {
            SetAttrs(s->col_list, UPA_List_Active, (ULONG)s->col_cur, TAG_DONE);
        }
        mui_list_pane_sync(s);
        if (pg != NULL) {
            mui_col_about_sync(s, pg);
        }
    }
    if (on) {
        mui_col_grid_refresh(s, pg);
    }
}

/* Canvas input on a collection page: MOVE and PICK move col_cur, OPEN and ACTIVATE play from that tile as a List double-click does. */
static void mui_col_grid_input(mui_state* s, const mui_grid_input* in) {
    const sel_collection_page* pg = sel_engine_state(s->engine)->collection;
    uint32_t shown = mui_col_shown(pg);
    char pl[640];
    if (shown == 0u) {
        return;
    }
    if (in->kind == MUI_GIN_MOVE) {
        int32_t c = (int32_t)s->col_cur + in->arg;
        s->col_cur = c < 0 ? 0u : (uint32_t)c >= shown ? shown - 1u : (uint32_t)c;
    } else if (in->kind == MUI_GIN_PICK || in->kind == MUI_GIN_OPEN) {
        if (in->arg < 0 || (uint32_t)in->arg >= s->col_n) {
            return;
        }
        s->col_cur = s->col_base + (uint32_t)in->arg;
    }
    if (in->kind == MUI_GIN_MOVE || in->kind == MUI_GIN_PICK) {
        mui_col_grid_refresh(s, pg);
        return;
    }
    if (mui_col_play_line(pg, mui_col_stored(pg, s->col_cur), pl, sizeof pl) != 0u) {
        (void)mui_engine_line(s, pl);
    }
}

static void mui_refresh(mui_state* s) {
    const sel_state* st = sel_engine_state(s->engine);
    const sel_uim_frame* f;
    if (s->bc_on) {
        (void)bc_title_follow(&s->bc_f, 1, s->uim.frame.artist, s->uim.frame.title); /* BOINGCAST-AMIGA */
    }
    uint32_t attrs, a, i;
    const sel_view_state* v;
    if (st == NULL) {
        return;
    }
    if (s->fail_pending[0] != '\0') {
        snprintf(s->status_buf, sizeof s->status_buf, "%s", s->fail_pending);
        s->fail_pending[0] = '\0';
        mui_toast_show(&s->toast, s->status_buf, 0, mui_now_ms());
        mui_text_set(s->status, s->status_buf);
    }
    if (s->mode_pending != 0u) {
        uint32_t want = s->mode_pending - 1u;
        s->mode_pending = 0u;
        mui_mode_apply(s, want);
    }
    mui_stats_sync(s); /* I1181 */
    mui_jam_sync(s); /* I1544f */
    mui_support_sync(s); /* I1223f */
    mui_offer_window(s); /* I1182 */
    if (sel_uim_sync_all_done(&s->sync_all, sel_engine_sources_pending(s->engine))) { /* I1486: the SOURCES answer is complete */
        uint32_t started = mui_srcs_sync_all(&s->srcs, mui_p8_send, s);
        snprintf(s->status_buf, sizeof s->status_buf, "%s", sel_uim_sync_all_status(started));
        mui_toast_show(&s->toast, s->status_buf, 0, mui_now_ms());
        mui_text_set(s->status, s->status_buf);
    }
    mui_acct_follow(s);  /* I1469m */
    mui_expand_follow(s); /* I285v */
    if (mui_toast_tick(&s->toast, mui_now_ms())) { /* MUI-P4-11: the toast went away after 3 s (6 s for an error) */
        snprintf(s->status_buf, sizeof s->status_buf, "Ready");
        mui_text_set(s->status, s->status_buf);
        s->p4[P4_TOAST]++;
    }
    mui_route_sync(s, st);
    s->uim.dirty |= sel_uim_update(&s->uim, st);
    if (s->viz_area != NULL || (s->viz_page_area != NULL && s->pane.pane == MUI_PANE_VIZ)) { /* I684: one visualizer step per wait turn, on the newest engine frame; I960c: the compact class has no strip area */
        sel_uim_budget vb;
        if (sel_uim_budget_for(&vb, "rgba32")) {
            /* I918: only the area on screen steps, the page area while the Visualizer page is shown, else the strip. Both stepped on
             * one turn shared one vizset tick, so the second never got a frame and the first drew behind the page. */
            Object* shown = s->viz_page_area != NULL && s->pane.pane == MUI_PANE_VIZ ? s->viz_page_area : s->viz_area;
            if (shown == s->viz_page_area) {
                mui_viz_chooser_update(s);
            }
            if (mui_vizarea_step(shown, st->viz, &vb, mui_now_ms()) != 0) {
                s->p4[P4_VIZFRAMES] = (s->viz_area != NULL ? mui_vizarea_frames(s->viz_area) : 0u) + (s->viz_page_area != NULL ? mui_vizarea_frames(s->viz_page_area) : 0u);
            }
        }
    }
    attrs = mui_dirty_attrs(sel_uim_take_dirty(&s->uim));
    f = &s->uim.frame;
    for (a = 0; a < MUI_ATTR_COUNT; a++) {
        if ((attrs & (1u << a)) == 0) {
            continue;
        }
        if (s->txt[a] != NULL) {
            const char* t = mui_attr_text(a, f);
            snprintf(s->txt_buf[a], sizeof s->txt_buf[a], "%s", t != NULL && t[0] != '\0' ? t : " ");
            mui_text_set(s->txt[a], s->txt_buf[a]);
        } else if (a == MUI_ATTR_SEEK) {
            s->seek_set = (LONG)f->progress_q16;
            set(s->seek, MUIA_Numeric_Value, s->seek_set);
        } else if (a == MUI_ATTR_VOLUME) {
            s->vol_set = (LONG)f->volume;
            set(s->vol, MUIA_Numeric_Value, s->vol_set);
        }
    }
    for (i = 0; i < MUI_BTN_COUNT; i++) {
        const char* label = mui_transport_label(i, f);
        if (label != NULL && label != s->btn_label[i]) {
            s->btn_label[i] = label;
            if (s->btn[i] != NULL) {
                const char* act = mui_transport_action(i, f);
                mui_caption_set(s->btn[i], label);
                mui_btn_on(s->btn[i], mui_transport_on((uint32_t)i, f));
                mui_btn_alt(s->btn[i], i == MUI_BTN_PLAY && act != NULL && strcmp(act, "pause") == 0);
                mui_set_tip(s, MUI_TS_BTN + i, s->btn[i], MUI_TIP_TRANSPORT, i, f, 0); /* set_caption replaced the ShortHelp */
            }
        }
    }
    mui_subsong_sync(s, f);
    mui_palette_sync(s);
    mui_open_sync(s);
    mui_sync_card_sync(s);
    mui_chapter_sync(s, st);
    mui_detail_refresh(s, st);
    mui_cover_tick(s, st);
    if (mui_vizset_offer(&s->vizset, st->song.sid_feed)) { /* 8c4f: a non-SID song started on SID Registers */
        if (s->cyc_viz != NULL) {
            set(s->cyc_viz, UPA_Cycle_Active, 0);
        }
        if (s->cyc_viz_page != NULL) {
            set(s->cyc_viz_page, UPA_Cycle_Active, 0);
        }
        if (s->tabs_viz_page != NULL) {
            set(s->tabs_viz_page, UPA_Tabs_Active, 0);
        }
    }
    mui_src_chips_sync(s);
    v = st->view;
    if (v != NULL) {
        int32_t active = -1;
        uint32_t n = mui_list_build(mui_list_backend_pick(0, 0), s->entries, MUI_ROWS_MAX, v, &active, s->search_facet, s->search_src);
        uint32_t packed = mui_style_packed(v->style); /* I1473g6: Grid is on the canvas, not packed */
        mui_lf_sync(s, v->source);
        if (!packed) {
            n = mui_lf_apply(s, v->source, s->entries, n, &active); /* LIST-FILTERS-D4F7e */
        }
        /* The pending click holds a window position (mui_control_fire maps a packed row back), so it resolves before packing. */
        active = mui_list_pending_resolve(&s->list_pending, active);
        if (packed) { /* I1174: Grid, Cover Flow, Compact: pack the window into List rows; a click maps back through mui_style_row_index */
            static mui_list_entry raw[MUI_ROWS_MAX];
            uint32_t chars = s->lay.width / 8u;
            if (s->lay.weight_w[MUI_SLOT_SIDEBAR] + s->lay.weight_w[MUI_SLOT_MAIN] + s->lay.weight_w[MUI_SLOT_DETAIL] > 0u) {
                chars = chars * s->lay.weight_w[MUI_SLOT_MAIN] /
                        (s->lay.weight_w[MUI_SLOT_SIDEBAR] + s->lay.weight_w[MUI_SLOT_MAIN] + s->lay.weight_w[MUI_SLOT_DETAIL]);
            }
            memcpy(raw, s->entries, n * sizeof raw[0]);
            s->style_kind = mui_style_kind(v->style);
            s->style_cursor = active;
            s->style_cols = mui_style_grid_cols(chars, s->tile_step);
            n = mui_style_pack(v->style, s->style_cols, mui_style_cell_chars(s->tile_step), raw, n, active, s->entries, MUI_ROWS_MAX);
            active = mui_style_packed_cursor(v->style, s->style_cols, active);
        } else {
            s->style_kind = MUI_STYLE_LIST;
        }
        /* VIEWSW-D4F7: the Queue draws Grid / Cover Flow from its window rows on the same canvas (VIEW_CURSOR / VIEW_ACTIVATE input) */
        s->grid_on = (mui_queue_page(s, v) ? s->col_view != 0u : mui_style_canvas(v->style)) && s->canvas != NULL;
        mui_list_pane_sync(s);
        mui_style_chooser_sync(s, v, s->list_base);
        if (s->col_tiles_on) {
            /* the collection tiles own the canvas (mui_col_tiles_sync) */
        } else if (s->grid_on) {
            mui_grid_refresh(s, v);
        } else if (s->grid_win != 0u) { /* left Grid: back to the default window */
            char line[32];
            snprintf(line, sizeof line, "VIEW_WINDOW %u", (unsigned)SEL_VIEW_WINDOW_DEFAULT_ROWS);
            mui_engine_line(s, line);
            s->grid_win = 0u;
        }
        const sel_jam* jam = sel_engine_jam(s->engine); /* I1544f */
        uint32_t sig = 2166136261u ^ v->window_start ^ (n << 20) ^ ((uint32_t)(active + 1) << 8) ^ (s->lay.breakpoint << 28) ^ (st->song.duration_ms * 2654435761u) ^ st->song.queue_id ^ (sel_engine_song_text_generation(s->engine) * 40503u) ^ (s->prog_pct * 2654435761u);
        const char* c;
        if (s->lay.breakpoint != s->col_bp && s->lay.breakpoint < SEL_UIM_BP_COUNT) { /* MUI-P3-4: another column set */
            s->col_bp = s->lay.breakpoint;
            mui_columns_format(s->col_bp, s->col_fmt, sizeof s->col_fmt, g_pixel_aspect_q8);
            mui_main_cols_push(s);
        }
        {
            uint32_t drill = v->style == SEL_VIEW_STYLE_DRILLDOWN; /* MUI-P3-3: the breadcrumb line, drilldown only */
            char crumb[sizeof s->crumb_buf];
            mui_list_breadcrumb(v, crumb, sizeof crumb);
            if (drill && strcmp(crumb, s->crumb_buf) != 0) {
                snprintf(s->crumb_buf, sizeof s->crumb_buf, "%s", crumb);
                mui_text_set(s->crumb, s->crumb_buf);
            }
            if (mui_flag_commit(&s->crumb_show, drill)) { /* I966: only on a change */
                ULONG cpar = 0;
                GetAttr(MUIA_Parent, s->crumb, &cpar); /* I1477: the ShowMe needs a relayout of the page group, as mui_pages_sync */
                if (cpar != 0) {
                    DoMethod((Object*)cpar, MUIM_Group_InitChange);
                }
                set(s->crumb, MUIA_ShowMe, drill ? TRUE : FALSE);
                if (cpar != 0) {
                    DoMethod((Object*)cpar, MUIM_Group_ExitChange);
                }
            }
        }
        if (mui_flag_commit(&s->addfolder_show, v->source == (uint32_t)SEL_VIEW_BROWSE)) { /* I1473h2: only on a change; I1473h3: browse is the Folders page (Mac SEL_UIM_PG_FOLDERS), folders is Playlists */
            ULONG apar = 0;
            GetAttr(MUIA_Parent, s->addfolder_row, &apar); /* I1477: relayout the page group on the ShowMe */
            if (apar != 0) {
                DoMethod((Object*)apar, MUIM_Group_InitChange);
            }
            set(s->addfolder_row, MUIA_ShowMe, v->source == (uint32_t)SEL_VIEW_BROWSE ? TRUE : FALSE);
            if (apar != 0) {
                DoMethod((Object*)apar, MUIM_Group_ExitChange);
            }
        }
        {
            /* MUI-P4-2: the browse path as clickable pieces; MUI-P4-15: the empty-state line of a view without rows. */
            mui_crumb pieces[MUI_CRUMB_MAX];
            const char* bp = v->source == SEL_VIEW_BROWSE && v->browse_path != NULL ? v->browse_path : "";
            uint32_t k, np;
            const char* stxt;
            ULONG parent = 0;
            GetAttr(MUIA_Parent, s->crumb_row, &parent);
            if (strcmp(bp, s->crumb_path) != 0 && parent != 0) {
                DoMethod((Object*)parent, MUIM_Group_InitChange);
                DoMethod(s->crumb_row, MUIM_Group_InitChange);
                snprintf(s->crumb_path, sizeof s->crumb_path, "%s", bp);
                np = mui_path_crumbs(bp, pieces, MUI_CRUMB_MAX);
                for (k = 0; k < MUI_CRUMB_MAX; k++) {
                    if (k < np) {
                        snprintf(s->crumb_lbl[k], sizeof s->crumb_lbl[k], "%s", pieces[k].name);
                        mui_caption_set(s->crumb_btn[k], s->crumb_lbl[k]);
                    }
                    set(s->crumb_btn[k], MUIA_ShowMe, k < np ? TRUE : FALSE);
                }
                set(s->crumb_row, MUIA_ShowMe, np > 0 ? TRUE : FALSE);
                DoMethod(s->crumb_row, MUIM_Group_ExitChange);
                DoMethod((Object*)parent, MUIM_Group_ExitChange);
            }
            stxt = mui_view_is_empty(v) ? sel_uim_state_text(mui_state_view_of(v->source), SEL_UIM_ST_EMPTY) : NULL;
            if (stxt != NULL && v->source == SEL_VIEW_SEARCH && sel_uim_src_hint_any(s->srcs.it, s->srcs.n, s->hint_buf, sizeof s->hint_buf) != 0u) {
                stxt = s->hint_buf; /* I285c: a source's missing helper explains the empty result (the desktop's scope_empty_text) */
            } else if (stxt != NULL && v->source == SEL_VIEW_SEARCH && s->srcs.relay_hint[0] != '\0') {
                stxt = s->srcs.relay_hint; /* I285p-P7: the yt-dlp sites are hidden without sources.ytdlp_relay; say which pref turns them on */
            }
            if (stxt == NULL) {
                stxt = "";
            }
            if (strcmp(stxt, s->state_buf) != 0) {
                ULONG sparent = 0;
                snprintf(s->state_buf, sizeof s->state_buf, "%s", stxt);
                GetAttr(MUIA_Parent, s->state_txt, &sparent);
                /* A ShowMe change needs the group's layout pass, like the crumb row above. */
                if (sparent != 0) {
                    DoMethod((Object*)sparent, MUIM_Group_InitChange);
                }
                mui_text_set(s->state_txt, (s->state_buf[0] != '\0' ? s->state_buf : " "));
                set(s->state_txt, MUIA_ShowMe, s->state_buf[0] != '\0' ? TRUE : FALSE);
                if (sparent != 0) {
                    DoMethod((Object*)sparent, MUIM_Group_ExitChange);
                }
                if (s->state_buf[0] != '\0') {
                    s->p4[P4_STATE]++;
                }
            }
        }
        for (i = 0; i < n; i++) {
            for (c = s->entries[i].text; *c != '\0'; c++) {
                sig = (sig ^ (uint8_t)*c) * 16777619u;
            }
            sig = (sig ^ 0xffu) * 16777619u;
        }
        if (jam != NULL && jam->active) {
            sig = (sig ^ (jam->added_count + 1u)) * 16777619u; /* the Added by suffix follows the jam map */
        }
        if (sig != s->list_sig) {
            long playing = -1; /* the row whose title draws in ACCENT */
            s->list_sig = sig;
            for (i = 0; i < n; i++) {
                uint32_t ri = packed ? i : s->entries[i].index - v->window_start; /* I1406: a folded search list skips rows, the entry knows its row */
                snprintf(s->cell[i].title, sizeof s->cell[i].title, "%s", s->entries[i].text);
                if (!packed && s->entries[i].kind == MUI_ROW_FOLD) { /* the Show all / Show less entry has no row */
                    s->cell[i].artist[0] = '\0';
                    memset(&s->cell[i].extra, 0, sizeof s->cell[i].extra);
                    s->entry_ptr[i] = (const char*)&s->cell[i];
                    continue;
                }
                snprintf(s->cell[i].artist, sizeof s->cell[i].artist, "%.63s", packed || v->source == SEL_VIEW_SEARCH ? "" : mui_row_cell(&v->rows[ri], MUI_COL_ARTIST)); /* I1412: a search row carries its author in the title cell */
                if (!packed && jam != NULL && jam->active && v->rows[ri].kind == SEL_ROW_QUEUE) { /* I1544f: the Mac queue row's "Added by <guest>" */
                    const sel_jam_guest* g = sel_jam_guest_find(jam, sel_jam_added_by(jam, v->rows[ri].id));
                    size_t tl = strlen(s->cell[i].title);
                    if (g != NULL) {
                        snprintf(s->cell[i].title + tl, sizeof s->cell[i].title - tl, "  -  Added by %s", g->name);
                    }
                }
                if (packed) {
                    memset(&s->cell[i].extra, 0, sizeof s->cell[i].extra);
                } else {
                    char rpath[256], grp[64];
                    grp[0] = rpath[0] = '\0';
                    if (sel_engine_view_row_path(s->engine, ri, rpath, sizeof rpath)) {
                        (void)sel_engine_song_text(s->engine, SEL_SONG_TEXT_GROUP, rpath, grp, sizeof grp); /* I1416e: cached, batched; -1 pending, the list redraws when the generation moves */
                    }
                    mui_row_extra_fill(st, &v->rows[ri], grp, &s->cell[i].extra);
                    if (s->prog_path[0] != '\0' && strcmp(rpath, s->prog_path) == 0) { /* I1415: the clicked row shows the percent in its Format cell */
                        if (s->prog_pct >= 1000u) {
                            snprintf(s->cell[i].extra.format, sizeof s->cell[i].extra.format, "...");
                        } else {
                            snprintf(s->cell[i].extra.format, sizeof s->cell[i].extra.format, "%u%%", (unsigned)(s->prog_pct - 1u));
                        }
                    }
                }
                if (!packed && v->rows[ri].kind == SEL_ROW_QUEUE && st->song.queue_id != 0u && v->rows[ri].id == st->song.queue_id) {
                    playing = (long)i;
                }
                s->entry_ptr[i] = (const char*)&s->cell[i];
            }
            s->entry_ptr[n] = NULL;
            s->cell_n = (uint32_t)n;
            mui_main_cols_push(s); /* I1079d: a column empty for the whole list drops out */
            s->list_active_set = active;
            SetAttrs(s->list, UPA_List_Count, (ULONG)n, UPA_List_Playing, (ULONG)playing, UPA_List_Active, (ULONG)(active < 0 ? -1L : (long)active), TAG_DONE);
            mui_ctx_sync(v); /* I1179: the context menu follows the cursor row */
        }
        /* The sentinel the exit stats print (ui_list): which back end, style and column set the List runs, and how often its display hook ran. */
        {
            char head[160], row0[320]; /* row0 lists all five cells of the first row, shown or hidden by width */
            mui_list_header(head, sizeof head);
            if (n > 0) {
                snprintf(row0, sizeof row0, "%s|%s|%s|%s|%s", s->cell[0].title, s->cell[0].artist, s->cell[0].extra.album, s->cell[0].extra.length, s->cell[0].extra.format);
            } else {
                row0[0] = '\0';
            }
            mui_flow_stats fs = {0u, 0u, 0u, 0u};
            if (s->canvas != NULL) {
                mui_canvas_flow_stats(s->canvas, &fs);
            }
            snprintf(s->list_stat, sizeof s->list_stat, "backend=%s style=%u cols=%u format=%s rows=%u grid_on=%u flow_on=%u grid_tiles=%u grid_cols=%u grid_win=%u grid_draws=%u mui_flow_draws=%u mui_flow_frames=%u mui_flow_ms_max=%u mui_flow_glide=%u art_decodes=%u canvas_shown=%u indent=%u hook_calls=%u song_qid=%u song_ms=%u row0_id=%u header={%s} row0={%s}",
                     mui_list_backend_pick(0, 0)->name, (unsigned)v->style, (unsigned)mui_columns_for(s->col_bp, (uint8_t[MUI_COL_COUNT]){0}),
                     s->col_fmt, (unsigned)n, (unsigned)s->grid_on, (unsigned)s->flow_on, (unsigned)s->grid_n, (unsigned)s->grid_cols, (unsigned)s->grid_win,
                     s->canvas != NULL ? (unsigned)mui_canvas_draws(s->canvas) : 0u, (unsigned)fs.draws, (unsigned)fs.frames, (unsigned)fs.ms_max, (unsigned)fs.glide, s->grid_art != NULL ? (unsigned)mui_grid_art_decodes(s->grid_art) : 0u, (unsigned)s->canvas_show.value, n > 1 ? (unsigned)(s->entries[n - 1].depth) : 0u, (unsigned)g_list_hook_calls, (unsigned)st->song.queue_id, (unsigned)st->song.duration_ms, n > 0 ? (unsigned)v->rows[0].id : 0u, head, row0);
        }
    }
}

/* MUI-P5-6: write one FTXT image to clipboard.device unit 0 (CMD_WRITE, then CMD_UPDATE to post it). 1 when it landed. */
static int mui_clip_write(const uint8_t* iff, uint32_t n) {
    struct MsgPort* port = CreateMsgPort();
    struct IOClipReq* io = port != NULL ? (struct IOClipReq*)CreateIORequest(port, sizeof(struct IOClipReq)) : NULL;
    int ok = 0;
    if (io != NULL && OpenDevice((STRPTR) "clipboard.device", 0, (struct IORequest*)io, 0) == 0) {
        io->io_Data = (STRPTR)iff;
        io->io_Length = n;
        io->io_Offset = 0;
        io->io_ClipID = 0;
        io->io_Command = CMD_WRITE;
        ok = DoIO((struct IORequest*)io) == 0;
        if (ok) {
            io->io_Command = CMD_UPDATE;
            ok = DoIO((struct IORequest*)io) == 0;
        }
        CloseDevice((struct IORequest*)io);
    }
    if (io != NULL) {
        DeleteIORequest((struct IORequest*)io);
    }
    if (port != NULL) {
        DeleteMsgPort(port);
    }
    return ok;
}

/* Edit > Copy Song Title: "Artist - Title" of the shown song as FTXT text. */
static void mui_clip_copy(mui_state* s) {
    char text[200];
    uint8_t iff[240];
    uint32_t n = mui_clip_text(s->uim.frame.artist, s->uim.frame.title, text, sizeof text);
    uint32_t len = n != 0 ? mui_clip_iff(text, n, iff, sizeof iff) : 0;
    if (len != 0 && !mui_clip_write(iff, len)) {
        mui_requester("The song title could not be copied: clipboard.device did not accept it. Check that the clipboard "
                      "device is available (Prefs, ClipUnit) and that memory is free, then try Copy Song Title again.");
    }
}

/* MUI-P5-6: the AppWindow drop. The window's MUIA_AppMessage notification calls this hook in the application task with
 * the AppMessage; each argument becomes QUEUE_ADD (file) or LIBRARY_SCAN (drawer), the lines the desktop's drop sends. */
static struct Hook g_drop_hook;
static mui_state* g_drop_state;

/* The one send of a dropped or picked path: QUEUE_ADD for a file, LIBRARY_SCAN for a drawer (the drop hook and Add Folder share it). */
static int mui_drop_send(mui_state* s, const char* path, int is_dir) {
    char line[320];
    if (mui_drop_line(path, is_dir, line, sizeof line) != 0 && mui_engine_line(s, line)) {
        s->drops++;
        return 1;
    }
    return 0;
}

/* BOINGCAST-AMIGA: Output > Stream to...: one requester with the status line and a button per BoingCast receiver (at most
 * BC_MAX_RECEIVERS), plus Stop while streaming and Cancel. Needs the AHI output; the UI task blocks for the ARexx replies. */
static void mui_stream_ask(mui_state* s) {
    bc_receivers r;
    bc_status st;
    struct EasyStruct es;
    char text[160], gad[BC_MAX_RECEIVERS * (BC_NAME_MAX + 1u) + 32u], l1[300];
    unsigned i, first = 0;
    LONG pick;
    if (!bc_present()) {
        mui_requester("BoingCast is not running");
        return;
    }
    if (!bc_output_ok(sel_engine_state(s->engine)->output)) { /* offer the OUTPUT verb swap (the engine applies it on its next pump) */
        struct EasyStruct sw;
        char l0[160];
        sw.es_StructSize = sizeof sw;
        sw.es_Flags = 0;
        sw.es_Title = (UBYTE*)"Selecta";
        sw.es_TextFormat = (UBYTE*)"%s";
        sw.es_GadgetFormat = (UBYTE*)"Switch to AHI and stream|Cancel";
        if (EasyRequest(NULL, &sw, NULL, (ULONG)mui_l1(l0, sizeof l0, "Streaming needs AHI output")) != 1 || !mui_engine_line(s, "OUTPUT ahi")) {
            return;
        }
    }
    if (!bc_list(&r)) {
        mui_requester("BoingCast found no receivers");
        return;
    }
    gad[0] = '\0';
    if (bc_get_status(&st) && st.state == BC_STREAMING) {
        snprintf(text, sizeof text, "Streaming to %s", st.receiver);
        strcat(gad, "Stop Streaming|");
        first = 1;
    } else {
        snprintf(text, sizeof text, "Stream to a receiver (%s)", bc_state_name(st.state));
    }
    for (i = 0; i < r.n; i++) {
        strcat(gad, r.name[i]);
        strcat(gad, "|");
    }
    strcat(gad, "Cancel");
    es.es_StructSize = sizeof es;
    es.es_Flags = 0;
    es.es_Title = (UBYTE*)"Selecta";
    es.es_TextFormat = (UBYTE*)"%s";
    es.es_GadgetFormat = (UBYTE*)gad;
    pick = EasyRequest(NULL, &es, NULL, (ULONG)mui_l1(l1, sizeof l1, text)); /* 1..n left to right, 0 = the last (Cancel) */
    if (pick <= 0) {
        return;
    }
    if (first == 1u && pick == 1) {
        s->bc_on = !bc_stop() && s->bc_on;
        snprintf(s->status_buf, sizeof s->status_buf, "%s", s->bc_on ? "Stop failed" : "Streaming stopped");
    } else {
        const char* name = r.name[(unsigned)pick - 1u - first];
        s->bc_on = bc_connect(name);
        s->bc_f.last[0] = '\0';
        snprintf(s->status_buf, sizeof s->status_buf, s->bc_on ? "Streaming to %s" : "Could not stream to %s", name);
    }
    mui_toast_show(&s->toast, s->status_buf, 0, mui_now_ms());
}

/* I1473h: Add Folder, the Mac desk_add_folder: an asl.library drawer requester, the pick is scanned like a drawer drop. */
static void mui_add_folder_ask(mui_state* s) {
    struct Library* asl = OpenLibrary((CONST_STRPTR) "asl.library", 37);
    struct FileRequester* fr;
    if (asl == NULL) {
        fprintf(stderr, "selecta mui: Add Folder needs asl.library 37\n");
        return;
    }
    AslBase = asl;
    fr = (struct FileRequester*)AllocAslRequestTags(ASL_FileRequest, ASLFR_TitleText, (ULONG) "Add Folder", ASLFR_DrawersOnly, TRUE,
                                                    ASLFR_RejectIcons, TRUE, TAG_DONE);
    if (fr != NULL) {
        if (AslRequest(fr, NULL) && fr->fr_Drawer != NULL && fr->fr_Drawer[0] != '\0') {
            mui_drop_send(s, (const char*)fr->fr_Drawer, 1);
        }
        FreeAslRequest(fr);
    }
    AslBase = NULL;
    CloseLibrary(asl);
}

/* I1481b: an action row of the empty-library search (sel_uim_search_action): Add Folder asks for a drawer, Sync Sources syncs every switched-on
 * syncable source the Sources rows hold (the Mac search_sync_start). 1 when the key was one of those. */
static int mui_search_action(mui_state* s, const char* key) {
    uint32_t act = sel_uim_search_action(key);
    if (act == 1u) {
        mui_add_folder_ask(s);
    } else if (act == 2u) {
        sel_uim_sync_all_start(&s->sync_all); /* I1486: ask SOURCES first; the rows fill s->srcs, then mui_sync_all_follow syncs them */
        (void)mui_route_send(s, "SOURCES");
    }
    return act != 0u;
}

static ULONG mui_drop_hook(struct Hook* hook, Object* obj, struct AppMessage** msgp) {
    struct AppMessage* am = msgp != NULL ? *msgp : NULL;
    struct FileInfoBlock* fib;
    LONG i;
    (void)hook;
    (void)obj;
    if (am == NULL || g_drop_state == NULL || am->am_Type != AMTYPE_APPWINDOW) {
        return 0;
    }
    fib = (struct FileInfoBlock*)AllocDosObject(DOS_FIB, NULL);
    for (i = 0; fib != NULL && i < am->am_NumArgs; i++) {
        struct WBArg* a = &am->am_ArgList[i];
        char path[256];
        int is_dir = 0;
        if (a->wa_Lock == 0 || !NameFromLock(a->wa_Lock, (STRPTR)path, sizeof path)) {
            continue;
        }
        if (a->wa_Name != NULL && a->wa_Name[0] != '\0') {
            if (!AddPart((STRPTR)path, a->wa_Name, sizeof path)) {
                continue;
            }
            {
                BPTR l = Lock((STRPTR)path, ACCESS_READ);
                if (l != 0) {
                    is_dir = Examine(l, fib) && fib->fib_DirEntryType > 0;
                    UnLock(l);
                }
            }
        } else {
            is_dir = 1; /* a drawer icon: the lock is the drawer itself */
        }
        mui_drop_send(g_drop_state, path, is_dir);
    }
    if (fib != NULL) {
        FreeDosObject(DOS_FIB, fib);
    }
    return 0;
}

/* A control's ReturnID: the line is the action table's (buttons, through mui_menu_line like the menu) or the shared
 * slider and list lines of the map layer. */
/* MUI-P4: one P4 gadget fired. The line comes from the shared mapping (map/mui_*.c); the count is the ui_p4 sentinel. */
static const sel_view_row* mui_cursor_row(mui_state* s, const sel_view_state** vout) {
    const sel_view_state* view = sel_engine_state(s->engine)->view;
    *vout = view;
    if (view == NULL || view->cursor < view->window_start || view->cursor - view->window_start >= view->row_n) {
        return NULL;
    }
    return &view->rows[view->cursor - view->window_start];
}

/* Milliseconds from dos DateStamp (wraps; the toast code compares differences only). */
static uint32_t mui_now_ms(void) {
    struct DateStamp ds;
    DateStamp(&ds);
    return (uint32_t)ds.ds_Minute * 60000u + (uint32_t)ds.ds_Tick * 20u + (uint32_t)ds.ds_Days * 86400000u;
}

static void mui_p4_note(mui_state* s, uint32_t which, const char* line) {
    s->p4[which]++;
    snprintf(s->status_buf, sizeof s->status_buf, "%s: %s", p4_name[which], line);
    mui_toast_show(&s->toast, s->status_buf, 0, mui_now_ms());
    mui_text_set(s->status, s->status_buf);
}

/* I1181: the Library Statistics window, label and value per row (the desktop panel's two columns) and a More / Less button. Built on
 * the first stats_show, then only opened or closed; mui_stats_sync fills the rows from the engine's stats (sel_state.stats). */
static void mui_stats_sync(mui_state* s) {
    const sel_state* st = sel_engine_state(s->engine);
    uint32_t i;
    ULONG open = 0;
    if (s->stats_win == NULL) {
        return;
    }
    GetAttr(MUIA_Window_Open, s->stats_win, &open);
    if (s->stats_panel.open && !open && mui_engine_line(s, mui_menu_line("stats_hide"))) {
        mui_stats_menu(&s->stats_panel, "stats_hide"); /* closed with its close button: tell the engine, as the desktop does on leaving */
    }
    for (i = 0; i < MUI_STATS_MAX; i++) {
        const char *l = "", *v = "";
        if (st == NULL || mui_stats_panel_row(&s->stats_panel, st->stats, i, &l, &v) == 0u) {
            l = v = "";
        }
        mui_text_raw(s->stats_lbl[i], l);
        mui_text_raw(s->stats_val[i], v);
    }
    mui_btn_caption(s->stats_more, mui_stats_more_label(&s->stats_panel));
}

static void mui_stats_window(mui_state* s) {
    uint32_t i;
    if (!s->stats_panel.open) {
        if (s->stats_win != NULL) {
            set(s->stats_win, MUIA_Window_Open, FALSE);
        }
        return;
    }
    if (s->stats_win == NULL) {
        Object *grid = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Columns, 2, TAG_DONE), *root = MUI_NewObject((char*)MUIC_Group, TAG_DONE);
        if (grid == NULL || root == NULL) {
            return;
        }
        for (i = 0; i < MUI_STATS_MAX; i++) {
            s->stats_lbl[i] = mui_aatext_sized("", "Total songs in the library", MUI_AA_TONE_MUTED, MUI_AA_ALIGN_LEFT, 0);
            s->stats_val[i] = mui_aatext_sized("", "0000000", MUI_AA_TONE_NORMAL, MUI_AA_ALIGN_RIGHT, 0);
            DoMethod(grid, OM_ADDMEMBER, s->stats_lbl[i]);
            DoMethod(grid, OM_ADDMEMBER, s->stats_val[i]);
        }
        s->stats_more = mui_make_button_i("More", "Less", NULL, NULL, CTL_STATS_MORE, 0, 0, MUI_AA_ROLE_NORMAL);
        DoMethod(root, OM_ADDMEMBER, grid);
        DoMethod(root, OM_ADDMEMBER, s->stats_more);
        s->stats_win = mui_dialog_window("Library Statistics", 0x53544154UL, root);
        if (s->stats_win == NULL) {
            return;
        }
        DoMethod(s->app, OM_ADDMEMBER, s->stats_win);
        mui_close_on_request(s->stats_win);
    }
    set(s->stats_win, MUIA_Window_Open, TRUE);
    mui_stats_sync(s);
}

/* I1544f: the Jam window (the Mac jam panel's twin): join code, URL, guest count, up to MUI_JAM_ROWS guests with a Kick button each
 * (JAM_KICK <id>) and End Jam (JAM_END). Built on the first JAM_START, then shown or hidden; mui_jam_sync fills it from the engine's
 * sel_jam. The QR is the Selecta_QrArea class (RectFill modules). */
static void mui_jam_window(mui_state* s) {
    uint32_t k;
    if (s->jam_win == NULL) {
        Object* root = MUI_NewObject((char*)MUIC_Group, TAG_DONE);
        if (root == NULL) {
            return;
        }
        s->jam_root = root;
        s->jam_code = mui_aatext_sized("", "Code XXXXXX", MUI_AA_TONE_NORMAL, MUI_AA_ALIGN_LEFT, 0);
        s->jam_url = mui_aatext_sized("", "http://192.168.100.100:65535/j/xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx" /* 8c4f: the token is 32 hex chars */, MUI_AA_TONE_MUTED, MUI_AA_ALIGN_LEFT, 0);
        s->jam_count = mui_aatext_sized("", "32 guests", MUI_AA_TONE_MUTED, MUI_AA_ALIGN_LEFT, 0);
        DoMethod(root, OM_ADDMEMBER, s->jam_code);
        DoMethod(root, OM_ADDMEMBER, s->jam_url);
        s->jam_qr = mui_qrarea_new(); /* the Mac panel's QR, same encoder; hidden until the jam has an address */
        if (s->jam_qr != NULL) {
            DoMethod(root, OM_ADDMEMBER, s->jam_qr);
        }
        DoMethod(root, OM_ADDMEMBER, s->jam_count);
        for (k = 0; k < MUI_JAM_ROWS; k++) {
            s->jam_row[k] = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, MUIA_ShowMe, FALSE, TAG_DONE);
            s->jam_name[k] = mui_aatext_sized("", "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW", MUI_AA_TONE_NORMAL, MUI_AA_ALIGN_LEFT, 0);
            s->jam_kick[k] = mui_make_button_i("Kick", "Kick", NULL, NULL, CTL_JAM_KICK_BASE + (LONG)k, 0, 0, MUI_AA_ROLE_NORMAL);
            DoMethod(s->jam_row[k], OM_ADDMEMBER, s->jam_name[k]);
            DoMethod(s->jam_row[k], OM_ADDMEMBER, s->jam_kick[k]);
            DoMethod(root, OM_ADDMEMBER, s->jam_row[k]);
        }
        s->jam_end = mui_make_button_i("End Jam", "End Jam", NULL, NULL, CTL_JAM_END, 0, 0, MUI_AA_ROLE_NORMAL);
        DoMethod(root, OM_ADDMEMBER, s->jam_end);
        s->jam_win = mui_dialog_window("Jam", 0x4A414D00UL, root);
        if (s->jam_win == NULL) {
            return;
        }
        DoMethod(s->app, OM_ADDMEMBER, s->jam_win);
        mui_close_on_request(s->jam_win);
    }
    set(s->jam_win, MUIA_Window_Open, TRUE);
}

static void mui_jam_open(mui_state* s) {
    s->jam_want = 1;
    mui_jam_window(s);
    mui_jam_sync(s);
}

static void mui_jam_sync(mui_state* s) {
    const sel_jam* jam = sel_engine_jam(s->engine);
    const char* url = sel_engine_jam_url(s->engine);
    uint32_t k, n;
    ULONG open = 0;
    if (jam == NULL) {
        return;
    }
    if (s->jam_btn != NULL) {
        mui_btn_caption(s->jam_btn, jam->active ? "End Jam" : "Start Jam");
    }
    if (s->jam_win == NULL) {
        return;
    }
    GetAttr(MUIA_Window_Open, s->jam_win, &open);
    if (s->jam_want && !open) {
        s->jam_want = 0; /* closed with its close button */
    }
    if (!open) {
        return;
    }
    if (jam->active) {
        snprintf(s->jam_buf[0], sizeof s->jam_buf[0], "Code %s", jam->code);
        snprintf(s->jam_buf[1], sizeof s->jam_buf[1], "%s", url != NULL && url[0] != '\0' ? url : "No network address");
        snprintf(s->jam_buf[2], sizeof s->jam_buf[2], jam->guest_count == 1u ? "%u guest" : "%u guests", (unsigned)jam->guest_count);
    } else {
        snprintf(s->jam_buf[0], sizeof s->jam_buf[0], "The jam has ended");
        s->jam_buf[1][0] = s->jam_buf[2][0] = '\0';
    }
    mui_text_raw(s->jam_code, s->jam_buf[0]);
    mui_text_raw(s->jam_url, s->jam_buf[1]);
    mui_text_raw(s->jam_count, s->jam_buf[2]);
    if (s->jam_qr != NULL) { /* re-encodes and redraws only when the URL changed; hidden when no URL (or the jam ended) */
        int now = mui_qrarea_set(s->jam_qr, jam->active ? url : NULL) > 0;
        if (now != s->jam_qr_on) {
            DoMethod(s->jam_root, MUIM_Group_InitChange);
            set(s->jam_qr, MUIA_ShowMe, now ? TRUE : FALSE);
            DoMethod(s->jam_root, MUIM_Group_ExitChange);
            s->jam_qr_on = now;
        }
    }
    n = jam->active ? (jam->guest_count < MUI_JAM_ROWS ? jam->guest_count : MUI_JAM_ROWS) : 0u;
    if (n != s->jam_shown) {
        DoMethod(s->jam_root, MUIM_Group_InitChange);
        for (k = 0; k < MUI_JAM_ROWS; k++) {
            set(s->jam_row[k], MUIA_ShowMe, k < n ? TRUE : FALSE);
        }
        DoMethod(s->jam_root, MUIM_Group_ExitChange);
        s->jam_shown = n;
    }
    for (k = 0; k < n; k++) {
        snprintf(s->jam_nbuf[k], sizeof s->jam_nbuf[k], "%s", jam->guests[k].name);
        mui_text_raw(s->jam_name[k], s->jam_nbuf[k]);
    }
    set(s->jam_end, MUIA_Disabled, jam->active ? FALSE : TRUE);
}

/* I1182: the first-start sync offer window. Opens once per launch when the engine marks a source due (mui_offer_panel_follow): the
 * title, one row per listed source, Never, Not now and Sync now (I1308c: the desktop's three). Built when it opens (once).
 * I1308: the content sits in a raised card (AAPanel RAISED, the SURFACE_RAISED face the desktop nag dialog draws), whose padding and
 * spacing keep the rows apart; each row is a real check (mui_make_check, the Settings AACheck) beside its label, as the desktop
 * nagdlg_draw tick box + label. The rows were ghost buttons captioned "[x] text": free-floating bordered buttons with a fake check. */
static void mui_offer_window(mui_state* s) {
    uint32_t k;
    char row[160];
    if (!s->offer_asked) {
        /* I1308e: asked on the first turn after open, never from the open's own first refresh. The shell's start-up lines after
         * the UIs open (LIBRARY_BROWSE, VIEW_SHOW, option-word PREF_SET; apps/selecta/main.c send_line) pump with no sink, so a
         * SOURCES reply queued during open was dropped, m->wait never cleared and the offer never opened. Same turn as the
         * desktop UI (desktop_ui.c, "asked on the first turn, when the engine answers UI events"). */
        if (s->opens == 0u) { /* I1308e: SOURCES waits for the first turn after open */
            return;
        }
        s->offer_asked = 1;
        (void)mui_route_send(s, "SOURCES");
        return;
    }
    if (s->offer_win == NULL && mui_offer_panel_follow(&s->offer, 0, &s->srcs)) {
        Object *root = mui_aapanel(MUI_AA_PANEL_RAISED, 0), *bar = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, TAG_DONE);
        if (root == NULL || bar == NULL) {
            return;
        }
        mui_offer_panel_title(&s->offer, row, sizeof row);
        DoMethod(root, OM_ADDMEMBER, mui_aatext_whole(row, MUI_AA_TONE_TITLE, MUI_AA_ALIGN_LEFT));
        for (k = 0; k < s->offer.o.n; k++) {
            Object* line = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, TAG_DONE);
            if (line == NULL) {
                return;
            }
            mui_offer_panel_row(&s->offer, &s->srcs, k, row, sizeof row);
            s->offer_row[k] = mui_make_check(row, sel_uim_offer_ticked(&s->offer.o, k), CTL_OFFER_ROW + (LONG)k);
            DoMethod(line, OM_ADDMEMBER, s->offer_row[k]);
            DoMethod(line, OM_ADDMEMBER, mui_aatext_whole(row, MUI_AA_TONE_NORMAL, MUI_AA_ALIGN_LEFT));
            DoMethod(root, OM_ADDMEMBER, line);
        }
        /* I1308c: Never / Not now / Sync now, the desktop nagdlg_draw buttons in its order, in the one bar (same gaps) */
        DoMethod(bar, OM_ADDMEMBER, mui_make_button_i("Never", "Never", NULL, NULL, CTL_OFFER_NEVER, 0, 0, MUI_AA_ROLE_NORMAL));
        DoMethod(bar, OM_ADDMEMBER, mui_make_button_i("Not now", "Not now", NULL, NULL, CTL_OFFER_NOTNOW, 0, 0, MUI_AA_ROLE_NORMAL));
        DoMethod(bar, OM_ADDMEMBER, mui_make_button_i("Sync now", "Sync now", NULL, NULL, CTL_OFFER_SYNC, 0, 0, MUI_AA_ROLE_NORMAL));
        DoMethod(root, OM_ADDMEMBER, bar);
        s->offer_win = mui_dialog_window("Sync your sources", 0x53594E43UL, root);
        if (s->offer_win == NULL) {
            return;
        }
        DoMethod(s->app, OM_ADDMEMBER, s->offer_win);
        mui_close_on_request(s->offer_win);
        set(s->offer_win, MUIA_Window_Open, TRUE);
    }
    if (s->offer_win == NULL) {
        return;
    }
    if (s->offer.open) {
        ULONG open = 0;
        GetAttr(MUIA_Window_Open, s->offer_win, &open);
        if (!open) { /* closed with its close gadget: the same as Not now */
            (void)mui_offer_panel_not_now(&s->offer, &s->srcs, (int64_t)time(NULL), mui_route_send, s);
            return;
        }
        for (k = 0; k < s->offer.o.n; k++) { /* the check follows the model; no notify, so the set does not return the row id again */
            ULONG on = 0;
            GetAttr(MUIA_Selected, s->offer_row[k], &on);
            if ((on != 0) != (sel_uim_offer_ticked(&s->offer.o, k) != 0)) {
                SetAttrs(s->offer_row[k], MUIA_NoNotify, TRUE, MUIA_Selected, (ULONG)(sel_uim_offer_ticked(&s->offer.o, k) != 0), TAG_DONE);
            }
        }
    } else {
        set(s->offer_win, MUIA_Window_Open, FALSE);
    }
}

/* MUI-P4-14: the Help window, one List row per action table row (mui_help_row). Built once, then only opened. */
static void mui_help_open(mui_state* s) {
    uint32_t i, n = mui_help_count();
    Object *lst, *lst_g;
    if (s->help_win == NULL) {
        if (n > MUI_HELP_MAX) {
            n = MUI_HELP_MAX;
        }
        for (i = 0; i < n; i++) {
            mui_help_row(i, s->help_buf[i], sizeof s->help_buf[i]);
            s->help_ptr[i] = s->help_buf[i];
        }
        s->help_ptr[n] = NULL;
        lst_g = mui_string_aalist(s->help_ptr, (long)n, 16, &lst);
        if (lst_g == NULL || lst == NULL) {
            return;
        }
        s->help_win = mui_dialog_window("Selecta Help", 0x48454C50UL, lst_g);
        if (s->help_win == NULL) {
            return;
        }
        DoMethod(s->app, OM_ADDMEMBER, s->help_win);
        mui_close_on_request(s->help_win);
    }
    set(s->help_win, MUIA_Window_Open, TRUE);
}

static int mui_cmd_send(void* ctx, const char* line) {
    return mui_engine_line((mui_state*)ctx, line);
}

/* I1337: the command line popup, opened by the desktop's ':' key (the @command binding); not a permanent tool-row field. Built on the
 * first use; Return fires P4_CMD (mui_p4_fire sends the line and closes it), Esc and the Close button close it. */
static void mui_cmd_popup_show(mui_state* s) {
    if (s->cmd_win == NULL) {
        Object* g = MUI_NewObject((char*)MUIC_Group, TAG_DONE);
        s->str_cmd = mui_make_string(CTL_P4_BASE + P4_CMD, 0, SEL_UIM_CMD_HINT);
        if (g == NULL || s->str_cmd == NULL) {
            s->str_cmd = NULL;
            return;
        }
        mui_set_tip(s, MUI_TS_CMD, s->str_cmd, MUI_TIP_CMD, 0, NULL, 0);
        DoMethod(g, OM_ADDMEMBER, s->str_cmd);
        s->cmd_win = mui_dialog_window("Selecta Command Line", 0x434D444CUL, g);
        if (s->cmd_win == NULL) {
            s->str_cmd = NULL;
            return;
        }
        DoMethod(s->app, OM_ADDMEMBER, s->cmd_win);
        mui_close_on_request(s->cmd_win);
    } else {
        set(s->str_cmd, MUIA_String_Contents, (ULONG) "");
    }
    set(s->cmd_win, MUIA_Window_Open, TRUE);
    mui_field_activate(s->cmd_win, s->str_cmd);
}

/* I1469m: the account window, the MUI twin of the desktop account dialog (desktop_ui.c acct_*; design doc 9.2, D-M3-12):
 * Log In or Create Account with Username and Password, the server's error text, Log Out once logged in, driven by the same
 * sel_engine_account_* calls. On Amiga there is no worker thread, so sel_engine_account_post answers before it returns and
 * the next mui_acct_follow takes the result. The typed password lives in the String only until submit or close. */
static Object* mui_acct_inner(Object* field) {
    ULONG str = 0;
    GetAttr(UPA_Field_String, field, &str);
    return str != 0 ? (Object*)str : field;
}

static void mui_acct_toast(mui_state* s, const char* line) {
    snprintf(s->status_buf, sizeof s->status_buf, "%s", line);
    mui_toast_show(&s->toast, s->status_buf, 0, mui_now_ms());
    mui_text_set(s->status, s->status_buf);
}

static void mui_acct_wipe(mui_state* s) {
    if (s->acct_pass != NULL) {
        set(s->acct_pass, MUIA_String_Contents, (ULONG) "");
    }
}

/* The window follows the state: the title, the body line, the form (logged out only), the captions and the error. */
static void mui_acct_sync(mui_state* s) {
    int in = s->acct_user[0] != '\0';
    if (s->acct_btn != NULL) {
        mui_caption_set(s->acct_btn, in ? s->acct_user : "Log In");
    }
    if (s->acct_win == NULL) {
        return;
    }
    snprintf(s->acct_head_buf, sizeof s->acct_head_buf, "%s", in ? "Account" : s->acct_signup ? "Create Account" : "Log In");
    if (in) {
        snprintf(s->acct_body_buf, sizeof s->acct_body_buf, "Logged in as %s. Your ratings and votes go to the DEViLBOX server.", s->acct_user);
    } else {
        snprintf(s->acct_body_buf, sizeof s->acct_body_buf, "%s", "Log in to send your ratings and votes to the DEViLBOX server.");
    }
    mui_text_set(s->acct_head, s->acct_head_buf);
    mui_text_set(s->acct_body, s->acct_body_buf);
    mui_text_set(s->acct_err, s->acct_err_buf);
    set(s->acct_form, MUIA_ShowMe, (ULONG)!in);
    set(s->acct_note, MUIA_ShowMe, (ULONG)!in);
    set(s->acct_toggle, MUIA_ShowMe, (ULONG)!in);
    mui_caption_set(s->acct_toggle, s->acct_signup ? "Log In Instead" : "Create Account Instead");
    mui_caption_set(s->acct_cancel, in ? "Close" : sel_uim_dlg_cancel_label());
    mui_caption_set(s->acct_submit, in ? "Log Out"
                                       : s->acct_busy ? "Logging In..."
                                                      : s->acct_signup ? "Open DEViLBOX" : "Log In");
}

static int mui_acct_build(mui_state* s) {
    Object *root = mui_aapanel(MUI_AA_PANEL_RAISED, 0), *bar = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, TAG_DONE);
    if (root == NULL || bar == NULL) {
        return 0;
    }
    s->acct_head = mui_aatext_whole(s->acct_head_buf, MUI_AA_TONE_TITLE, MUI_AA_ALIGN_LEFT);
    s->acct_body = mui_aatext_whole(s->acct_body_buf, MUI_AA_TONE_NORMAL, MUI_AA_ALIGN_LEFT);
    s->acct_form = MUI_NewObject((char*)MUIC_Group, TAG_DONE);
    s->acct_name = mui_make_string(CTL_ACCT_NAME, 0, "Username");
    s->acct_pass = mui_make_string_s(CTL_ACCT_PASS, 0, "Password", 1);
    s->acct_toggle = mui_make_button_i("Create Account Instead", "Create Account Instead", NULL, NULL, CTL_ACCT_TOGGLE, 0, 0, MUI_AA_ROLE_NORMAL);
    /* The library refuses to send a password over clear http (devilbox.c sel_devilbox_auth); say so before one is typed.
     * shortcut: the plugin cannot see the library's SEL_TLS_AMISSL, so the AmiSSL build must define it for this plugin too. */
#ifdef SEL_TLS_AMISSL
    s->acct_note = MUI_NewObject((char*)MUIC_Rectangle, MUIA_FixHeight, 1, TAG_DONE);
#else
    s->acct_note = mui_aatext_whole("This Amiga build has no secure connection yet, so it does not send your password. Logging in works once a build with AmiSSL ships.",
                                    MUI_AA_TONE_MUTED, MUI_AA_ALIGN_LEFT);
#endif
    s->acct_err = mui_aatext_whole(s->acct_err_buf, MUI_AA_TONE_NORMAL, MUI_AA_ALIGN_LEFT);
    s->acct_cancel = mui_make_button_i(sel_uim_dlg_cancel_label(), NULL, NULL, NULL, CTL_ACCT_CANCEL, 0, 0, MUI_AA_ROLE_NORMAL);
    s->acct_submit = mui_make_button_i("Log In", NULL, NULL, NULL, CTL_ACCT_SUBMIT, 0, 0, MUI_AA_ROLE_NORMAL);
    if (s->acct_head == NULL || s->acct_body == NULL || s->acct_form == NULL || s->acct_name == NULL || s->acct_pass == NULL || s->acct_toggle == NULL ||
        s->acct_note == NULL || s->acct_err == NULL || s->acct_cancel == NULL || s->acct_submit == NULL) {
        return 0;
    }
    DoMethod(root, OM_ADDMEMBER, s->acct_head);
    DoMethod(root, OM_ADDMEMBER, s->acct_body);
    DoMethod(s->acct_form, OM_ADDMEMBER, mui_aatext_whole("Username", MUI_AA_TONE_MUTED, MUI_AA_ALIGN_LEFT));
    DoMethod(s->acct_form, OM_ADDMEMBER, s->acct_name);
    DoMethod(s->acct_form, OM_ADDMEMBER, mui_aatext_whole("Password", MUI_AA_TONE_MUTED, MUI_AA_ALIGN_LEFT));
    DoMethod(s->acct_form, OM_ADDMEMBER, s->acct_pass);
    DoMethod(root, OM_ADDMEMBER, s->acct_form);
    DoMethod(root, OM_ADDMEMBER, s->acct_note);
    DoMethod(root, OM_ADDMEMBER, s->acct_err);
    /* the Mac bottom row: the form toggle at the left, Cancel and the submit button at the right */
    DoMethod(bar, OM_ADDMEMBER, s->acct_toggle);
    DoMethod(bar, OM_ADDMEMBER, MUI_NewObject((char*)MUIC_Rectangle, TAG_DONE));
    DoMethod(bar, OM_ADDMEMBER, s->acct_cancel);
    DoMethod(bar, OM_ADDMEMBER, s->acct_submit);
    DoMethod(root, OM_ADDMEMBER, bar);
    s->acct_win = mui_dialog_window("Selecta Account", 0x41434354UL, root); /* 'ACCT' */
    if (s->acct_win == NULL) {
        return 0;
    }
    DoMethod(s->app, OM_ADDMEMBER, s->acct_win);
    mui_close_on_request(s->acct_win);
    return 1;
}

static void mui_acct_open(mui_state* s, const char* why) {
    ULONG name = 0;
    if (s->acct_win == NULL && !mui_acct_build(s)) {
        s->acct_win = NULL;
        return;
    }
    s->acct_signup = 0;
    snprintf(s->acct_err_buf, sizeof s->acct_err_buf, "%s", why != NULL ? why : "");
    mui_acct_sync(s);
    set(s->acct_win, MUIA_Window_Open, TRUE);
    GetAttr(MUIA_String_Contents, s->acct_name, &name);
    if (s->acct_user[0] == '\0') { /* the Mac focus: Password once a name is typed, else Username */
        mui_field_activate(s->acct_win, name != 0 && ((const char*)name)[0] != '\0' ? s->acct_pass : s->acct_name);
    }
}

static void mui_acct_close(mui_state* s) {
    mui_acct_wipe(s);
    if (s->acct_win != NULL) {
        set(s->acct_win, MUIA_Window_Open, FALSE);
    }
}

static void mui_acct_submit(mui_state* s) {
    char name[64], pass[128];
    if (s->acct_busy || s->acct_win == NULL) {
        return;
    }
    if (s->acct_user[0] != '\0') {
        sel_engine_account_logout(s->engine);
        s->acct_user[0] = '\0';
        mui_acct_close(s);
        mui_acct_sync(s);
        mui_acct_toast(s, "Logged out");
        return;
    }
    if (s->acct_signup) { /* I1495: the server refuses signups; point to DEViLBOX instead of posting */
        sel_uim_signup_text(s->acct_err_buf, sizeof s->acct_err_buf);
        mui_open_url(sel_uim_signup_url());
        mui_acct_sync(s);
        return;
    }
    (void)mui_str_utf8(mui_acct_inner(s->acct_name), name, sizeof name);
    (void)mui_str_utf8(mui_acct_inner(s->acct_pass), pass, sizeof pass);
    if (name[0] == '\0' || pass[0] == '\0') {
        snprintf(s->acct_err_buf, sizeof s->acct_err_buf, "%s", "Type a username and a password.");
    } else if (sel_engine_account_post(s->engine, s->acct_signup, name, pass)) {
        s->acct_busy = 1;
        s->acct_err_buf[0] = '\0';
        mui_acct_wipe(s);
    } else {
        snprintf(s->acct_err_buf, sizeof s->acct_err_buf, "%s", "A request is already running.");
    }
    memset(pass, 0, sizeof pass);
    mui_acct_sync(s);
}

/* Once per turn: the stored login on the first turn, then the result of a running request (the desktop acct_follow). */
static void mui_acct_follow(mui_state* s) {
    int ok = 0;
    if (!s->acct_init) {
        s->acct_init = 1;
        (void)sel_engine_account_user(s->engine, s->acct_user, sizeof s->acct_user);
        mui_acct_sync(s);
    }
    if (s->acct_win != NULL) {
        ULONG open = 0, pass = 0;
        GetAttr(MUIA_Window_Open, s->acct_win, &open);
        GetAttr(MUIA_String_Contents, s->acct_pass, &pass);
        if (!open && pass != 0 && ((const char*)pass)[0] != '\0') { /* closed with its close gadget or Esc: the password goes */
            mui_acct_wipe(s);
        }
    }
    if (!s->acct_busy || !sel_engine_account_take(s->engine, &ok, s->acct_err_buf, sizeof s->acct_err_buf)) {
        return;
    }
    s->acct_busy = 0;
    if (ok) {
        (void)sel_engine_account_user(s->engine, s->acct_user, sizeof s->acct_user);
        s->acct_err_buf[0] = '\0';
        mui_acct_close(s);
        mui_acct_toast(s, "Logged in");
    }
    mui_acct_sync(s);
}

/* I1337b: the name prompt for Rename, New Playlist, New Folder and the Song Information notes (not read from the command line).
 * Return replays the waiting P4 action with the typed name (name_go). */
static void mui_name_prompt(mui_state* s, uint32_t which) {
    if (s->name_win == NULL) {
        Object* g = MUI_NewObject((char*)MUIC_Group, TAG_DONE);
        s->str_name = mui_make_string(CTL_NAME_STR, 0, "Name");
        if (g == NULL || s->str_name == NULL) {
            s->str_name = NULL;
            return;
        }
        DoMethod(g, OM_ADDMEMBER, s->str_name);
        s->name_win = mui_dialog_window("Selecta Name", 0x4E414D45UL, g);
        if (s->name_win == NULL) {
            s->str_name = NULL;
            return;
        }
        DoMethod(s->app, OM_ADDMEMBER, s->name_win);
        mui_close_on_request(s->name_win);
    } else {
        set(s->str_name, MUIA_String_Contents, (ULONG) "");
    }
    s->name_for = which;
    set(s->name_win, MUIA_Window_Open, TRUE);
    mui_field_activate(s->name_win, s->str_name);
}

/* I798 (O1): the command palette window: a String over an AAList of the shared txt_palette matches (the Mac palette rows). */
static void mui_palette_show(mui_state* s) {
    mui_palette_open(&s->pal);
    if (s->pal_win == NULL) {
        Object *lst_g, *str_g;
        lst_g = mui_row_aalist(mui_palette_row, &s->pal, (long)s->pal.count, 14, &s->pal_list);
        s->pal_str = mui_make_string(CTL_PAL_STR, 0, "Search commands");
        str_g = MUI_NewObject((char*)MUIC_Group, TAG_DONE);
        if (lst_g == NULL || s->pal_list == NULL || s->pal_str == NULL || str_g == NULL) {
            return;
        }
        DoMethod(str_g, OM_ADDMEMBER, s->pal_str);
        DoMethod(str_g, OM_ADDMEMBER, lst_g);
        s->pal_win = mui_dialog_window_w("Selecta Command Palette", 0x50414C54UL, str_g, MUI_PALETTE_W_PCT);
        if (s->pal_win == NULL) {
            return;
        }
        DoMethod(s->app, OM_ADDMEMBER, s->pal_win);
        mui_close_on_request(s->pal_win);
        DoMethod(s->pal_list, MUIM_Notify, UPA_List_Picked, MUIV_EveryTime, MUIV_Notify_Application, 2, MUIM_Application_ReturnID, (ULONG)CTL_PAL_LIST);
    } else {
        set(s->pal_str, MUIA_String_Contents, (ULONG) "");
        SetAttrs(s->pal_list, UPA_List_Count, (ULONG)s->pal.count, UPA_List_Active, (ULONG)0, TAG_DONE);
    }
    set(s->pal_win, MUIA_Window_Open, TRUE);
    mui_field_activate(s->pal_win, s->pal_str);
}

/* Live filter: the String text changed, so narrow the shared palette and redraw the list (called from mui_refresh). */
static void mui_palette_sync(mui_state* s) {
    ULONG open = 0;
    char text[160];
    if (s->pal_win == NULL || s->pal_str == NULL || s->pal_list == NULL) {
        return;
    }
    GetAttr(MUIA_Window_Open, s->pal_win, &open);
    mui_str_utf8(s->pal_str, text, sizeof text); /* I1139: typed Latin-1 to UTF-8 */
    if (open != 0 && strcmp(text, s->pal.query) != 0) {
        mui_palette_filter(&s->pal, text);
        SetAttrs(s->pal_list, UPA_List_Count, (ULONG)s->pal.count, UPA_List_Active, (ULONG)0, TAG_DONE);
    }
}

/* Row `row` chosen (click or Enter): a bare verb runs, a verb with arguments fills the command line (the Mac palette_pick). */
static void mui_palette_choose(mui_state* s, long row) {
    char fill[64];
    uint32_t r;
    fill[0] = '\0';
    r = mui_palette_pick(&s->pal, row, mui_cmd_send, s, fill, sizeof fill);
    if (r == MUI_PAL_RUN || r == MUI_PAL_FILL) {
        if (r == MUI_PAL_FILL) {
            {
                char l1[sizeof fill * 2]; /* I1139 */
                mui_cmd_popup_show(s); /* I1337: the verb is typed into the command line popup, as the desktop opens its overlay */
                if (s->str_cmd != NULL) {
                    set(s->str_cmd, MUIA_String_Contents, (ULONG)mui_l1(l1, sizeof l1, fill));
                }
            }
        }
        snprintf(s->status_buf, sizeof s->status_buf, r == MUI_PAL_RUN ? "Command sent: %s" : "Command needs arguments: %s", s->pal.last_verb);
        mui_toast_show(&s->toast, s->status_buf, 0, mui_now_ms());
        set(s->pal_win, MUIA_Window_Open, FALSE);
    }
}

/* I1473g7: one queued canvas input (arrows, wheel, Enter, click, double click) as the engine lines the desktop sends: VIEW_CURSOR
 * relative or absolute, VIEW_ACTIVATE, and an album, artist or composer tile routes to its page (sel_uim_tile_route, as the text UI). */
static void mui_grid_input_fire(mui_state* s, const mui_grid_input* in) {
    const sel_view_state* v = sel_engine_state(s->engine)->view;
    char line[32];
    int32_t row;
    if (s->col_tiles_on) { /* I1388L-MUIGRID: the canvas shows the collection page, never the Library view */
        mui_col_grid_input(s, in);
        return;
    }
    if (v == NULL) {
        return;
    }
    if (in->kind == MUI_GIN_MOVE) {
        snprintf(line, sizeof line, "VIEW_CURSOR %c%u", in->arg < 0 ? '-' : '+', (unsigned)(in->arg < 0 ? -in->arg : in->arg));
        mui_engine_line(s, line);
        return;
    }
    if (in->kind == MUI_GIN_PICK || in->kind == MUI_GIN_OPEN) {
        row = mui_grid_tile_row(v, (uint32_t)in->arg);
        if (row < 0) {
            return;
        }
        snprintf(line, sizeof line, "VIEW_CURSOR %u", (unsigned)(v->window_start + (uint32_t)row));
        mui_engine_line(s, line);
        if (in->kind == MUI_GIN_PICK) {
            return;
        }
    } else if (v->cursor < v->window_start || v->cursor - v->window_start >= v->row_n) {
        return;
    } else {
        row = (int32_t)(v->cursor - v->window_start);
    }
    {
        sel_uim_tile t;
        if (sel_uim_tile_route(&v->rows[row], &t) && mui_route_click(&s->route, SEL_ROUTE_HOME_TILE, t.kind, t.id, t.key, t.name, t.sub, mui_route_send, s)) {
            mui_list_pending_clear(&s->list_pending);
            return;
        }
    }
    mui_engine_line(s, "VIEW_ACTIVATE");
}

/* MUI-P4-6: one Song menu item fired, on the song under the list cursor. The lines come from the shared mapping. */
static void mui_song_menu_fire(mui_state* s, uint32_t item) {
    const sel_view_state* view;
    const sel_view_row* row = mui_cursor_row(s, &view);
    char path[512], line[640];
    const char* follow;
    uint32_t qid = 0, pl = s->sm_playlist, i;
    int on_queue;
    if (row == NULL || (row->kind != (uint32_t)SEL_ROW_FILE && row->kind != (uint32_t)SEL_ROW_QUEUE)) {
        return;
    }
    on_queue = row->kind == (uint32_t)SEL_ROW_QUEUE;
    qid = on_queue ? row->id : 0u;
    if (item >= (uint32_t)SEL_UIM_SONG_MENU_ITEMS) { /* I285n2i: the link items of the context strip */
        const char* key = sel_engine_view_cursor_key(s->engine);
        if (item == (uint32_t)SEL_UIM_SONG_MENU_ITEMS + 2u) { /* design section 11 row 9: the Amiga keeps no saved files */
            mui_acct_toast(s, sel_uim_key_saveable(key) ? "Saving needs the Mac or Pi" : "Not an online song");
        } else if (on_queue || !sel_uim_key_local(key)) {
            mui_acct_toast(s, "Online Links are for local songs");
        } else if (item == (uint32_t)SEL_UIM_SONG_MENU_ITEMS) {
            snprintf(s->link_key, sizeof s->link_key, "%s", key);
            mui_name_prompt(s, MUI_NAME_LINK);
        } else if (sel_uim_link_line(1u, key, NULL, line, sizeof line) > 0u && mui_engine_line(s, line)) {
            mui_acct_toast(s, "Online Link removed");
        }
        return;
    }
    if (sel_engine_view_row_path(s->engine, view->cursor - view->window_start, path, sizeof path) <= 0) {
        return;
    }
    for (i = 0; view->source == SEL_VIEW_FOLDERS && i < view->row_n; i++) {
        if (view->rows[i].kind == (uint32_t)SEL_ROW_PLAYLIST) {
            pl = view->rows[i].id;
            break;
        }
    }
    if (item == 4u && !on_queue) {
        char msg[200], gad[32];
        mui_confirm_text(0, mui_base_name(path), 0, 0, msg, sizeof msg);
        if (MUI_Request(s->app, s->win, 0, "Selecta", mui_dlg_gadgets(SEL_UIM_DLG_REMOVE, gad, sizeof gad), "%s", (ULONG)msg) != 1) {
            return;
        }
    }
    if (mui_song_menu_line(item, path, qid, pl, on_queue, line, sizeof line) == 0u || !mui_engine_line(s, line)) {
        return;
    }
    follow = mui_song_menu_follow(item);
    if (follow != NULL) {
        mui_engine_line(s, follow);
    }
    mui_p4_note(s, P4_SONGMENU, line);
}

/* MUI-P4-10: the Settings window, one row per sel_uim_pref_row. Built on the first open; each gadget change sends PREF_SET. */
static Object* mui_pref_gadget(mui_state* s, uint32_t i, const sel_uim_pref_row* r) {
    const sel_host* host = sel_engine_plugin_host(s->engine);
    const char* cur = host != NULL && host->config_get != NULL ? host->config_get(host, r->key, "") : "";
    Object* o = NULL;
    LONG id = CTL_PREF_BASE + (LONG)i;
    if (cur == NULL) {
        cur = "";
    }
    if (r->ui == (uint32_t)SEL_UIM_PREF_CYCLE) {
        uint32_t n = 0, act = 0;
        char* p;
        snprintf(s->set_choice[i], sizeof s->set_choice[i], "%s", r->choices);
        for (p = s->set_choice[i]; n < 9u;) {
            s->set_entry[i][n++] = p;
            p = strchr(p, ',');
            if (p == NULL) {
                break;
            }
            *p++ = '\0';
        }
        s->set_entry[i][n] = NULL;
        act = sel_uim_pref_choice_index(r->choices, cur); /* the desktop page and the text UI share this lookup (I1188) */
        o = mui_make_cycle(s->set_entry[i], act < n ? (LONG)act : 0, id);
    } else if (r->ui == (uint32_t)SEL_UIM_PREF_CHECK) {
        o = mui_make_check(r->label, cur[0] == '1', id);
    } else if (r->ui == (uint32_t)SEL_UIM_PREF_SLIDER) {
        long lo = 0, hi = 100;
        sscanf(r->choices, "%ld,%ld", &lo, &hi);
        long v = cur[0] != '\0' ? strtol(cur, NULL, 10) : lo;
        v = v < lo ? lo : (v > hi ? hi : v); /* the desktop page clamps a stored value the same way */
        o = mui_make_slider(lo, hi, v, id, 0);
    } else {
        o = mui_make_string(id, 0, r->label);
        if (o != NULL) {
            {
                char l1[256]; /* I1139 */
                set(o, MUIA_String_Contents, (ULONG)mui_l1(l1, sizeof l1, cur));
            }
        }
    }
    return o;
}

/* I1180: the About part the desktop Settings page draws under its rows (I706d): the heading, then one block per bundled module that
 * credits its upstream (title, copyright, licence). The scan is host only, so on the Amiga the list is empty and only the heading
 * shows, as on the desktop page. Returns the vertical group of the rows grid and the About group. */
static Object* mui_settings_with_about(Object* grid) {
    sel_uim_about about;
    Object *col = MUI_NewObject((char*)MUIC_Group, TAG_DONE), *ab;
    uint32_t i;
    if (col == NULL) {
        return NULL;
    }
    sel_uim_about_load(&about);
    DoMethod(col, OM_ADDMEMBER, grid);
    ab = MUI_NewObject((char*)MUIC_Group, TAG_DONE);
    if (ab == NULL) {
        return col;
    }
    DoMethod(ab, OM_ADDMEMBER, mui_aatext(sel_uim_about_heading(), MUI_AA_TONE_TITLE, MUI_AA_ALIGN_LEFT, 0));
    if (about.count > 0u) {
        DoMethod(ab, OM_ADDMEMBER, mui_aatext(sel_uim_about_credits_heading(), MUI_AA_TONE_MUTED, MUI_AA_ALIGN_LEFT, 0));
    }
    for (i = 0; i < about.count; i++) {
        DoMethod(ab, OM_ADDMEMBER, mui_aatext(about.credit[i].title, MUI_AA_TONE_NORMAL, MUI_AA_ALIGN_LEFT, 0));
        DoMethod(ab, OM_ADDMEMBER, mui_aatext(about.credit[i].copyright, MUI_AA_TONE_MUTED, MUI_AA_ALIGN_LEFT, 0));
        DoMethod(ab, OM_ADDMEMBER, mui_aatext(about.credit[i].licence, MUI_AA_TONE_MUTED, MUI_AA_ALIGN_LEFT, 0));
    }
    DoMethod(col, OM_ADDMEMBER, ab);
    return col;
}

/* I1223f: the Support Files row (the desktop Settings row): consent from library.support_downloads, have/total/result from the engine
 * state through the shared uimodel text; the button is disabled while consent is off or nothing is missing. */
static int mui_support_consent(mui_state* s) {
    const sel_host* host = sel_engine_plugin_host(s->engine);
    const char* v = host != NULL && host->config_get != NULL ? host->config_get(host, "library.support_downloads", "off") : "off";
    return v != NULL && strcmp(v, "on") == 0;
}

static void mui_support_sync(mui_state* s) {
    const sel_state* st = sel_engine_state(s->engine);
    char status[96];
    ULONG open = 0;
    int consent;
    if (s->set_win == NULL || s->sup_status == NULL || st == NULL) {
        return;
    }
    GetAttr(MUIA_Window_Open, s->set_win, &open);
    if (!open) {
        return;
    }
    consent = mui_support_consent(s);
    sel_uim_support_status(consent, st->support_have, st->support_total, (int)st->support_result, status, sizeof status);
    mui_text_raw(s->sup_status, status);
    if (s->pi_status != NULL) {
        const sel_host* ph = sel_engine_plugin_host(s->engine);
        mui_text_raw(s->pi_status, sel_uim_pi_status(st->pi_status, ph != NULL && ph->config_get != NULL ? ph->config_get(ph, "pi.address", "") : ""));
    }
    mui_btn_caption(s->sup_btn, sel_uim_support_label(st->support_have, st->support_total));
    set(s->sup_btn, MUIA_Disabled, sel_uim_support_enabled(consent, st->support_have, st->support_total) ? FALSE : TRUE);
}

static void mui_settings_open(mui_state* s) {
    uint32_t i, n = sel_uim_pref_row_count();
    Object* grid;
    if (s->set_win == NULL) {
        if (n > MUI_PREF_MAX) {
            n = MUI_PREF_MAX;
        }
        grid = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Columns, 2, TAG_DONE);
        if (grid == NULL) {
            return;
        }
        for (i = 0; i < n; i++) {
            const sel_uim_pref_row* r = sel_uim_pref_row_at(i);
            Object* g = r != NULL ? mui_pref_gadget(s, i, r) : NULL;
            if (g == NULL) {
                continue;
            }
            s->set_ctl[i] = g;
            DoMethod(grid, OM_ADDMEMBER, mui_aatext(r->label, MUI_AA_TONE_NORMAL, MUI_AA_ALIGN_RIGHT, 0));
            DoMethod(grid, OM_ADDMEMBER, g);
        }
        s->sup_status = mui_aatext_sized("", "Download failed: offline or server error", MUI_AA_TONE_MUTED, MUI_AA_ALIGN_LEFT, 0);
        s->sup_btn = mui_make_button_i("Download Support Files", "Download Missing Support Files", NULL, NULL, CTL_SUPPORT_GET, 0, 0, MUI_AA_ROLE_NORMAL);
        if (s->sup_status != NULL && s->sup_btn != NULL) {
            Object* g = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, TAG_DONE);
            if (g != NULL) {
                DoMethod(g, OM_ADDMEMBER, s->sup_status);
                DoMethod(g, OM_ADDMEMBER, s->sup_btn);
                DoMethod(grid, OM_ADDMEMBER, mui_aatext("Support Files", MUI_AA_TONE_NORMAL, MUI_AA_ALIGN_RIGHT, 0));
                DoMethod(grid, OM_ADDMEMBER, g);
            }
        }
        { /* I1530c: the Raspberry Pi helper row, the same shape as Support Files */
            Object* pb = mui_make_button_i(SEL_UIM_PI_FIND_LABEL, "Look for a Raspberry Pi helper on this network", NULL, NULL, CTL_PI_FIND, 0, 0, MUI_AA_ROLE_NORMAL);
            s->pi_status = mui_aatext_sized("", "No Raspberry Pi helper answered", MUI_AA_TONE_MUTED, MUI_AA_ALIGN_LEFT, 0);
            if (s->pi_status != NULL && pb != NULL) {
                Object* g = MUI_NewObject((char*)MUIC_Group, MUIA_Group_Horiz, TRUE, TAG_DONE);
                if (g != NULL) {
                    DoMethod(g, OM_ADDMEMBER, s->pi_status);
                    DoMethod(g, OM_ADDMEMBER, pb);
                    DoMethod(grid, OM_ADDMEMBER, mui_aatext(SEL_UIM_PI_ROW_LABEL, MUI_AA_TONE_NORMAL, MUI_AA_ALIGN_RIGHT, 0));
                    DoMethod(grid, OM_ADDMEMBER, g);
                }
            }
        }
        grid = mui_settings_with_about(grid);
        if (grid == NULL) {
            return;
        }
        s->set_win = mui_dialog_window("Selecta Settings", 0x53455453UL, grid);
        if (s->set_win == NULL) {
            return;
        }
        DoMethod(s->app, OM_ADDMEMBER, s->set_win);
        mui_close_on_request(s->set_win);
    }
    set(s->set_win, MUIA_Window_Open, TRUE);
    mui_engine_line(s, "SUPPORT_GET \"beepola\" \"count\""); /* the desktop asks again on each page open */
    mui_support_sync(s);
}

/* A Settings gadget changed: build the value the pref row expects and send PREF_SET key "value". */
static void mui_pref_fire(mui_state* s, uint32_t i) {
    const sel_uim_pref_row* r = i < MUI_PREF_MAX ? sel_uim_pref_row_at(i) : NULL;
    ULONG v = 0;
    char val[160], line[300];
    if (r == NULL || s->set_ctl[i] == NULL) {
        return;
    }
    val[0] = '\0';
    if (r->ui == (uint32_t)SEL_UIM_PREF_CYCLE) {
        GetAttr(UPA_Cycle_Active, s->set_ctl[i], &v);
        snprintf(val, sizeof val, "%s", v < 9u && s->set_entry[i][v] != NULL ? s->set_entry[i][v] : "");
    } else if (r->ui == (uint32_t)SEL_UIM_PREF_CHECK) {
        GetAttr(MUIA_Selected, s->set_ctl[i], &v);
        snprintf(val, sizeof val, "%d", v ? 1 : 0);
    } else if (r->ui == (uint32_t)SEL_UIM_PREF_SLIDER) {
        GetAttr(MUIA_Numeric_Value, s->set_ctl[i], &v);
        snprintf(val, sizeof val, "%ld", (long)v);
    } else {
        mui_str_utf8(s->set_ctl[i], val, sizeof val); /* I1139 */
    }
    sel_uim_pref_line(r->key, val, line, sizeof line);
    if (mui_engine_line(s, line)) {
        mui_p4_note(s, P4_PREF, line);
    }
}

/* I1177: the folder a new folder or playlist goes into: the engine view's cursor row on the folders source, else the root. */
static uint32_t mui_pl_target_folder(const sel_view_state* view) {
    if (view == NULL || view->source != (uint32_t)SEL_VIEW_FOLDERS || view->cursor < view->window_start) {
        return 0u;
    }
    return sel_uim_pl_target_folder(view->rows, view->row_n, (int32_t)(view->cursor - view->window_start));
}

static void mui_p4_fire(mui_state* s, uint32_t which) {
    char line[200], lines[3][160];
    const sel_view_state* view;
    const sel_view_row* row = mui_cursor_row(s, &view);
    ULONG act = 0;
    char text[160]; /* I1139: gadget contents as UTF-8 */
    uint32_t n, i;
    switch (which) {
    case P4_SEARCH:
        mui_str_utf8(s->str_search, text, sizeof text);
        n = mui_search_lines(text, lines);
        if (n > 0) {
            mui_pane_show(s, SEL_UIM_PG_HOME); /* I1481c: the results show in the list pane; from Queue or Now Playing it must be on screen (the Mac goes to the Search page) */
            mui_search_chips_reset(s);
        }
        for (i = 0; i < n; i++) {
            mui_engine_line(s, lines[i]);
        }
        if (n > 0 && mui_search_all_line(text, line, sizeof line)) {
            mui_engine_line(s, line); /* I1019g: the From <source> sections, on Return only */
        }
        if (n > 0) {
            mui_p4_note(s, which, lines[0]);
        }
        break;
    case P4_SEARCHLIVE:
        mui_str_utf8(s->str_search, text, sizeof text);
        n = mui_search_lines(text, lines); /* I1463: a keystroke refines the search, so the chips stay (the Mac and text UI reset on a new search only) */
        if (n > 0) {
            mui_pane_show(s, SEL_UIM_PG_HOME); /* I1481c: as P4_SEARCH */
        }
        for (i = 0; i < n; i++) {
            mui_engine_line(s, lines[i]);
        }
        break;
    case P4_CMD:
        mui_str_utf8(s->str_cmd, text, sizeof text);
        if (mui_cmdline_submit(mui_cmd_send, s, text)) {
            mui_p4_note(s, which, text);
        }
        if (s->cmd_win != NULL) {
            set(s->cmd_win, MUIA_Window_Open, FALSE); /* I1337: Return sends and closes, as the desktop overlay does */
        }
        break;
    case P4_LIKE:
        if (mui_engine_line(s, mui_like_line())) {
            mui_p4_note(s, which, mui_like_line());
        }
        break;
    case P4_RATING:
        GetAttr(UPA_Cycle_Active, s->cyc_rating, &act);
        if (s->acct_user[0] == '\0' && sel_engine_account_wanted(s->engine, sel_engine_state(s->engine)->song.path)) {
            /* 8c4f: logged out, a vote opens the login at once and sends nothing (no queued rating); the cycle goes back to None. */
            SetAttrs(s->cyc_rating, MUIA_NoNotify, TRUE, UPA_Cycle_Active, 0, TAG_DONE); /* no notify: no second P4_RATING */
            mui_acct_open(s, "Log in to vote.");
            break;
        }
        mui_rating_line((uint32_t)act, line, sizeof line);
        if (mui_engine_line(s, line)) {
            mui_p4_note(s, which, line);
        }
        break;
    case P4_VIZPICK:
        act = s->vizset.sel;
        if (s->cyc_viz != NULL) {
            GetAttr(UPA_Cycle_Active, s->cyc_viz, &act);
        }
        if (s->cyc_viz_page != NULL && (uint32_t)act == s->vizset.sel) { /* I735: the page picker fired when the strip one did not move */
            GetAttr(UPA_Cycle_Active, s->cyc_viz_page, &act);
        }
        if ((uint32_t)act < s->vizset.n && !sel_viz_offered(s->vizset.id[act], sel_engine_state(s->engine)->song.sid_feed)) {
            act = 0; /* 8c4f: SID Registers is offered only while a SID tune plays; every picker goes back to the scope */
        }
        if ((uint32_t)act < s->vizset.n) {
            s->vizset.sel = (uint32_t)act;
            if (s->cyc_viz != NULL) {
                set(s->cyc_viz, UPA_Cycle_Active, act); /* every picker shows the plugin the engine runs */
            }
            if (s->cyc_viz_page != NULL) {
                set(s->cyc_viz_page, UPA_Cycle_Active, act);
            }
            if (s->tabs_viz_page != NULL) {
                ULONG ta = 0;
                GetAttr(UPA_Tabs_Active, s->tabs_viz_page, &ta);
                if (ta != act) { /* only on a change: the tabs' own notification sets the cycle, which must not set the tabs back */
                    set(s->tabs_viz_page, UPA_Tabs_Active, act);
                }
            }
            s->vizset.seq = 0u; /* draw the new plugin on the very next frame */
            if (mui_vizset_line(&s->vizset) != NULL && mui_engine_line(s, mui_vizset_line(&s->vizset))) {
                mui_p4_note(s, which, mui_vizset_line(&s->vizset));
            }
        }
        break;
    case P4_SUBSONG:
        GetAttr(UPA_Cycle_Active, s->cyc_subsong, &act);
        if (mui_subsong_cycle_line((uint32_t)act, s->uim.frame.subsong_count, line, sizeof line) && mui_engine_line(s, line)) {
            mui_p4_note(s, which, line);
        }
        break;
    case P4_QCLEAR:
        mui_queue_line("clear", 0, 0, line, sizeof line);
        if (mui_engine_line(s, line)) {
            mui_p4_note(s, which, line);
        }
        break;
    case P4_QREMOVE:
    case P4_QUP:
    case P4_QDOWN:
        if (row != NULL && row->kind == (uint32_t)SEL_ROW_QUEUE) {
            uint32_t at = view->cursor - view->window_start;
            const sel_view_row* other = which == P4_QUP ? (at > 0 ? &view->rows[at - 1] : NULL) : (at + 1 < view->row_n ? &view->rows[at + 1] : NULL);
            if (which == P4_QREMOVE) {
                mui_queue_line("remove", row->id, 0, line, sizeof line);
            } else if (other != NULL) {
                mui_queue_line("move", row->id, other->id, line, sizeof line);
            } else {
                break;
            }
            if (mui_engine_line(s, line)) {
                mui_p4_note(s, which, line);
            }
        }
        break;
    case P4_POPEN:
    case P4_PRENAME:
    case P4_PDELETE:
        if (row != NULL && row->kind == (uint32_t)SEL_ROW_PLAYLIST) {
            text[0] = '\0';
            if (which == P4_PRENAME) {
                if (!s->name_go) {
                    mui_name_prompt(s, which); /* I1337b: the new name is asked, not read from the command line */
                    break;
                }
                mui_str_utf8(s->str_name, text, sizeof text);
            }
            s->sm_playlist = row->id;
            if (which == P4_POPEN && mui_playlist_page(s, row, row->text != NULL ? row->text : text)) {
                mui_p4_note(s, which, "COLLECTION_OPEN");
            } else if (mui_playlist_line(which == P4_POPEN ? "open" : which == P4_PRENAME ? "rename" : "delete", row->id, text, line, sizeof line)
                && mui_engine_line(s, line)) {
                mui_p4_note(s, which, line);
            }
        }
        break;
    case P4_PNEW:
        /* The name comes from the command field (as Rename does); empty gives the default "New Playlist" (mui_viewbtn_fire). */
        if (!s->name_go) {
            mui_name_prompt(s, which); /* I1337b */
            break;
        }
        mui_str_utf8(s->str_name, text, sizeof text);
        if (mui_viewbtn_fire(1, text, mui_pl_target_folder(view), mui_p8_send, s)) {
            mui_p4_note(s, which, "New Playlist");
        }
        break;
    case P4_PFOLDER:
        /* I1177: the desktop's New Folder (FOLDER_ADD), into the same target folder as New Playlist. */
        if (!s->name_go) {
            mui_name_prompt(s, which); /* I1337b */
            break;
        }
        mui_str_utf8(s->str_name, text, sizeof text);
        if (mui_viewbtn_fire(0, text, mui_pl_target_folder(view), mui_p8_send, s)) {
            mui_p4_note(s, which, "New Folder");
        }
        break;
    case P4_SIWRONG:
    case P4_SISKIP:
    case P4_SINOTE:
        /* I1178: button 2 + k of the shared view buttons = sel_uim_flag_line(k): FLAG wrong, FLAG skip, NOTE (the desktop si_button_label buttons). */
        text[0] = '\0';
        if (which == P4_SINOTE) {
            if (!s->name_go) {
                mui_name_prompt(s, which); /* I1337b: the note text is asked; Wrong and Skip carry no text */
                break;
            }
            mui_str_utf8(s->str_name, text, sizeof text);
        }
        if (mui_viewbtn_fire(2u + (which - P4_SIWRONG), text, 0, mui_p8_send, s)) {
            mui_p4_note(s, which, mui_viewbtn_label(2u + (which - P4_SIWRONG)));
        }
        break;
    case P4_SETTINGS:
        mui_settings_open(s);
        mui_p4_note(s, which, "Settings window");
        break;
    case P4_HELP:
        mui_help_open(s);
        mui_p4_note(s, which, "Help window");
        break;
    case P4_CLEARLIB: {
        /* MUI-P4-12: the confirm text is shared; MUI_Request returns 1 for the first (Clear) button. */
        char msg[200], gad[32];
        mui_confirm_text(1, "Clear Library", 0, 0, msg, sizeof msg);
        if (MUI_Request(s->app, s->win, 0, "Selecta", mui_dlg_gadgets(SEL_UIM_DLG_CLEAR, gad, sizeof gad), "%s", (ULONG)msg) == 1 && mui_engine_line(s, mui_confirm_line(1))) {
            mui_p4_note(s, which, mui_confirm_line(1));
        }
        break;
    }
    default:
        break;
    }
}

/* I1408: a Search Albums hit (album row with an albums.id) opens that album's page, the route a Home album tile takes (desk_item_open). */
static int mui_album_row_open(mui_state* s, const sel_view_state* view, uint32_t v) {
    sel_uim_tile t;
    if (v >= view->row_n || !view->rows[v].album || view->rows[v].art_id == 0u || !sel_uim_tile_route(&view->rows[v], &t)) {
        return 0;
    }
    mui_list_pending_clear(&s->list_pending);
    return mui_route_click(&s->route, SEL_ROUTE_HOME_TILE, t.kind, t.id, t.key, t.name, t.sub, mui_route_send, s);
}

/* A Home row of the engine view is activated (list double click, quick tile, shelf entry): a shelf heading opens its Show all page, a
 * library tile its collection page (I794), a song plays and an album opens (MUI-P4-1). 1 when it was one of those. */
static int mui_home_row_fire(mui_state* s, const sel_view_state* view, uint32_t v) {
    char hl[3][48];
    const sel_view_row* row = &view->rows[v];
    const char* text = row->text != NULL ? row->text : "";
    if (row->kind == SEL_ROW_HEADING && !row->quick) { /* I794 (P2): a shelf heading opens its Show all page */
        uint32_t shelf = 1, j;
        for (j = 0; j < v; j++) {
            if (view->rows[j].kind == SEL_ROW_HEADING && !view->rows[j].quick) {
                shelf++;
            }
        }
        if (mui_route_click(&s->route, SEL_ROUTE_SHOW_ALL, 0u, shelf, "", text, "", mui_route_send, s)) {
            return 1;
        }
    }
    if (row->item_kind != 0u && row->key != NULL) { /* I794 (P3): a library tile opens its collection page */
        mui_list_pending_clear(&s->list_pending);
        if (mui_route_click(&s->route, SEL_ROUTE_HOME_TILE, row->item_kind - 1u, 0u, row->key, text, "", mui_route_send, s)) {
            s->p4[P4_HOME]++;
            return 1;
        }
    }
    if (mui_home_lines(view, v, hl) == 3) {
        mui_list_pending_clear(&s->list_pending);
        mui_engine_line(s, hl[0]);
        mui_engine_line(s, hl[1]);
        mui_engine_line(s, hl[2]);
        s->p4[P4_HOME]++;
        return 1;
    }
    return 0;
}

/* I795 (P4): a Browse tile. A composer opens its collection page (BROWSE_TILE); a format searches "format:<name>"; Sources lists the sources. */
static void mui_tile_fire(mui_state* s, uint32_t k) {
    const mui_btile* t;
    if (k >= s->tile_n) {
        return;
    }
    t = &s->tile[k];
    if (t->kind == MUI_TILE_COMPOSER) {
        mui_route_click(&s->route, SEL_ROUTE_BROWSE_TILE, (uint32_t)SEL_LIB_ITEM_COMPOSER, 0u, t->arg, t->label, "", mui_route_send, s);
    } else if (t->kind == MUI_TILE_DEEPSID) { /* I1440s: a C64 SID tile opens the drill of the source "deepsid" */
        mui_route_click(&s->route, SEL_ROUTE_BROWSE_TILE, (uint32_t)SEL_LIB_ITEM_SOURCE, 0u, t->arg, t->label, "", mui_route_send, s);
    } else if (t->kind == MUI_TILE_FORMAT) {
        char q[120], lines[3][160], joined[512];
        uint32_t n, i;
        snprintf(q, sizeof q, "format:%s", t->arg);
        n = mui_search_lines(q, lines);
        joined[0] = '\0';
        for (i = 0; i < n; i++) {
            size_t len = strlen(joined);
            snprintf(joined + len, sizeof joined - len, "%s%s", i > 0u ? ";" : "", lines[i]);
        }
        mui_route_door(&s->route, (uint32_t)MUI_DOOR_MAX + 2u, joined, mui_route_send, s);
    } else {
        mui_route_door(&s->route, (uint32_t)MUI_DOOR_MAX + 3u, "SOURCES", mui_route_send, s);
    }
}

/* I669, I670: a press of a sidebar library filter control. dir -1 and +1 are the chevrons (mui_libfilter_press: the shared step and
 * clamp), dir 0 with `chip` >= 0 is a click on kind chip `chip` (clicking the one in force clears to All). Both run the shared filter pass
 * (sel_uim_lfilter_pass) into s->side_items and then rebuild S5 to S9 from the model: the model rows are the one row list. */
static void mui_sidebar_refresh(mui_state* s) {
    mui_sidebar_model m;
    Object* g = s->slot[MUI_SLOT_SIDEBAR];
    Object* fresh;
    if (s->side_rail) {
        return; /* I949c: the door rail has no Your Library block to refresh */
    }
    mui_sidebar_model_for(s, s->side_top_bar, &m);
    fresh = mui_sidebar_dyn(&m);
    if (g == NULL || fresh == NULL) {
        return;
    }
    DoMethod(g, MUIM_Group_InitChange);
    if (s->side_dyn != NULL) {
        DoMethod(g, OM_REMMEMBER, s->side_dyn);
        MUI_DisposeObject(s->side_dyn);
    }
    s->side_dyn = fresh;
    DoMethod(g, OM_ADDMEMBER, fresh);
    DoMethod(g, MUIM_Group_ExitChange);
}

static void mui_lib_press(mui_state* s, int dir, int chip) {
    char label[32];
    uint32_t n = 0u;
    if (chip >= 0) {
        uint32_t want = (uint32_t)chip + 1u == s->lib_filter ? 0u : (uint32_t)chip + 1u;
        s->lib_filter = mui_libfilter_set(want, s->engine, s->side_items, MUI_SIDEBAR_ROWS, &n, label, sizeof label);
    } else {
        s->lib_filter = mui_libfilter_press(s->lib_filter, dir, s->engine, s->side_items, MUI_SIDEBAR_ROWS, &n, label, sizeof label);
    }
    s->side_item_n = n;
    mui_sidebar_refresh(s);
}

static void mui_control_fire(mui_state* s, LONG id) {
    char line[64];
    LONG v = 0;
    if (id >= CTL_BTN_BASE && id < CTL_BTN_BASE + (LONG)MUI_BTN_COUNT) {
        /* I1339: the shared Play rule: stopped with a song row selected, Play starts that row (a single click selects, only a double click activates). */
        const char* ln = (uint32_t)(id - CTL_BTN_BASE) == MUI_BTN_PLAY && sel_uim_play_activates_cursor(s->uim.frame.play, sel_engine_state(s->engine)->view)
                             ? "VIEW_ACTIVATE" : mui_menu_line(mui_transport_action((uint32_t)(id - CTL_BTN_BASE), &s->uim.frame));
        if (mui_engine_line(s, ln)) {
            s->transport_hits++;
        }
    } else if (id == CTL_SUB_PREV || id == CTL_SUB_NEXT) {
        const sel_uim_frame* sf = &s->uim.frame;
        if (mui_subsong_step_line(sf->subsong, sf->subsong_count, id == CTL_SUB_PREV ? -1 : 1, line, sizeof line) && mui_engine_line(s, line)) {
            s->transport_hits++;
        }
    } else if (id >= CTL_EXTRA_BASE && id < CTL_EXTRA_BASE + (LONG)MUI_EXTRA_COUNT) {
        if (mui_action_fire(mui_extra_action((uint32_t)(id - CTL_EXTRA_BASE)), mui_p8_send, s)) {
            s->transport_hits++;
        }
    } else if (id == CTL_NAV_BACK || id == CTL_NAV_FWD) {
        mui_route_walk(&s->route, id == CTL_NAV_BACK ? -1 : 1, mui_route_send, s); /* I794 (T1) */
    } else if (id == CTL_COL_TAG) { /* I1440n3: All Tags, then each tag of the page, then All Tags again (MUI 3.8 has no popup; the button cycles) */
        const sel_collection_page* pg = sel_engine_state(s->engine)->collection;
        char tag[64], tag_line[128];
        if (pg != NULL && (pg->tag[0] != '\0' || sel_uim_tag_name(pg, 0u) != NULL)) { /* nothing to pick and nothing to clear: no line */
            sel_uim_tag_next(pg, pg->tag, tag, sizeof tag);
            sel_uim_tag_line(tag, tag_line, sizeof tag_line);
            (void)mui_engine_line(s, tag_line);
        }
    } else if (id == CTL_COL_SORT) { /* I1388L-mui: Custom Order, Title, Rating; the engine sorts, the list refills on the new serial */
        const sel_collection_page* pg = sel_engine_state(s->engine)->collection;
        char vl[128];
        if (pg != NULL && mui_col_view_line(pg->filter, mui_col_sort_next(pg->sort), vl, sizeof vl) != 0u) {
            (void)mui_engine_line(s, vl);
        }
    } else if (id >= CTL_RATE_BASE && id <= CTL_RATE_BASE + 5L) { /* I1388L-mui: rate the selected song; nothing plays */
        const sel_collection_page* pg = sel_engine_state(s->engine)->collection;
        const char* key = NULL;
        char rl[640];
        long act = -1;
        if (mui_route_on_collection(&s->route) && !s->list_base) {
            if (s->col_tiles_on) { /* the tile cursor is the selected song */
                act = (long)s->col_cur;
            } else {
                GetAttr(UPA_List_Active, s->col_list, (ULONG*)&act);
            }
            key = act >= 0 && !mui_col_groups(pg) ? mui_col_path(pg, mui_col_stored(pg, (uint32_t)act)) : NULL;
        } else {
            key = sel_engine_view_cursor_key(s->engine);
        }
        if (key != NULL && key[0] != '\0' && mui_rate_key_line((uint32_t)(id - CTL_RATE_BASE), key, rl, sizeof rl) != 0u && mui_engine_line(s, rl)) {
            mui_acct_toast(s, id == CTL_RATE_BASE ? "Rating removed" : "Rated");
        }
    } else if (id == CTL_COL_ARTIST) {
        const sel_collection_page* pg = sel_engine_state(s->engine)->collection; /* META_ARTIST: the album page's artist link */
        if (pg != NULL && pg->sub[0] != '\0') {
            mui_route_click(&s->route, SEL_ROUTE_META_ARTIST, (uint32_t)SEL_LIB_ITEM_ARTIST, 0u, pg->sub, pg->sub, "", mui_route_send, s);
        }
    } else if (id == CTL_COL_COMPOSER) { /* 8C4F: the artist page's Composer link */
        const sel_collection_page* pg = sel_engine_state(s->engine)->collection;
        if (pg != NULL && pg->kind == (uint32_t)SEL_LIB_ITEM_ARTIST && pg->composer_key[0] != '\0') {
            mui_route_click(&s->route, SEL_ROUTE_BROWSE_TILE, (uint32_t)SEL_LIB_ITEM_COMPOSER, 0u, pg->composer_key, pg->composer_key, "", mui_route_send, s);
        }
    } else if (id == CTL_COL_FIND) { /* I1442b: restart the pause; mui_sync applies the text when it has passed */
        s->drl_find_due = mui_now_ms() + 250u;
        if (s->drl_find_due == 0u) {
            s->drl_find_due = 1u;
        }
    } else if (id >= CTL_COL_CRUMB_BASE && id < CTL_COL_CRUMB_BASE + 4L) { /* I1442b: a crumb reopens that level of the source */
        uint32_t k = (uint32_t)(id - CTL_COL_CRUMB_BASE);
        const sel_collection_page* pg = sel_engine_state(s->engine)->collection;
        if (pg != NULL && k < s->drl_cn) {
            char key[SEL_ROUTE_KEY_MAX];
            sel_uim_drill_key(s->drl_src, s->drl_cpath[k], 0u, "", key, sizeof key);
            mui_route_click(&s->route, SEL_ROUTE_BROWSE_TILE, (uint32_t)SEL_LIB_ITEM_SOURCE, 0u, key, pg->title, "", mui_route_send, s);
        }
    } else if (id == CTL_COL_LIST) {
        const sel_collection_page* pg = sel_engine_state(s->engine)->collection;
        long picked = -1;
        char pl[512];
        GetAttr(UPA_List_Picked, s->col_list, (ULONG*)&picked);
        if (mui_col_groups(pg) && picked >= 0) { /* I1442b: a group row opens the next level; Previous / Next move the window */
            long g = mui_drill_pick(pg, s->drl_skip, s->drl_ord, s->drl_vn, picked);
            char key[SEL_ROUTE_KEY_MAX];
            if (g == MUI_DRILL_PREV || g == MUI_DRILL_NEXT) {
                uint32_t sk = g == MUI_DRILL_NEXT ? s->drl_skip + (uint32_t)SEL_DRILL_WINDOW : (s->drl_skip > (uint32_t)SEL_DRILL_WINDOW ? s->drl_skip - (uint32_t)SEL_DRILL_WINDOW : 0u);
                sel_uim_drill_key(s->drl_src, pg->drill_path, sk, s->drl_find, key, sizeof key);
                mui_route_click(&s->route, SEL_ROUTE_BROWSE_TILE, (uint32_t)SEL_LIB_ITEM_SOURCE, 0u, key, pg->title, "", mui_route_send, s);
            } else if (g >= 0) {
                const char* r = pg->rows;
                char child[160];
                long i;
                for (i = 0; i < g; i++) {
                    r += strlen(r) + 1u;
                    r += strlen(r) + 1u;
                    r += strlen(r) + 1u;
                }
                if (sel_uim_drill_child(s->drl_src, pg->drill_path, pg->drill, r, child, sizeof child) != 0) {
                    sel_uim_drill_key(s->drl_src, child, 0u, "", key, sizeof key);
                    mui_route_click(&s->route, SEL_ROUTE_BROWSE_TILE, (uint32_t)SEL_LIB_ITEM_SOURCE, 0u, key, pg->title, "", mui_route_send, s);
                }
            }
            return;
        }
        /* I1329h: PLAY_CONTEXT plays the row and queues the rest of the page behind it, named for the "Playing from" line (desk_play_context). */
        if (pg != NULL && picked >= 0 && mui_col_play_line(pg, mui_col_stored(pg, (uint32_t)picked), pl, sizeof pl) != 0u && mui_engine_line(s, pl)) {
            s->row_plays++;
        }
    } else if (id > CTL_PANE_BASE + (LONG)MUI_PANE_LIST && id < CTL_PANE_BASE + (LONG)MUI_PANE_COUNT) {
        mui_pane_show(s, mui_pane_page((uint32_t)(id - CTL_PANE_BASE))); /* I735: View > Visualizer Page / Pattern Page */
    } else if (id >= CTL_QUICK_BASE && id < CTL_QUICK_BASE + (LONG)MUI_HOME_QUICK_MAX) { /* I795 (P1): a Home quick tile */
        const sel_view_state* view = sel_engine_state(s->engine)->view;
        uint32_t idx = s->home.quick_first + (uint32_t)(id - CTL_QUICK_BASE);
        if (view != NULL && idx < view->row_n) {
            mui_home_row_fire(s, view, idx);
        }
    } else if (id >= CTL_SHELF_ALL_BASE && id < CTL_SHELF_ALL_BASE + (LONG)MUI_HOME_SHELF_MAX) { /* I795 (P1): Show all of a shelf */
        LONG k = id - CTL_SHELF_ALL_BASE;
        mui_route_click(&s->route, SEL_ROUTE_SHOW_ALL, 0u, s->shelf_id[k], "", s->shelf_head_buf[k], "", mui_route_send, s);
    } else if (id >= CTL_SHELF_LIST_BASE && id < CTL_SHELF_LIST_BASE + (LONG)MUI_HOME_SHELF_MAX) { /* I795 (P1): an entry of a shelf */
        const sel_view_state* view = sel_engine_state(s->engine)->view;
        LONG k = id - CTL_SHELF_LIST_BASE;
        long picked = -1;
        GetAttr(UPA_List_Picked, s->shelf_list[k], (ULONG*)&picked);
        if (view != NULL && picked >= 0 && s->shelf_first[k] + (uint32_t)picked < view->row_n) {
            mui_home_row_fire(s, view, s->shelf_first[k] + (uint32_t)picked);
        }
    } else if (id == CTL_LIBMODE) { /* I1175: the Library mode Cycle: the shared mode lines as one route entry */
        ULONG act = 0;
        char joined[512];
        GetAttr(UPA_Cycle_Active, s->cyc_libmode, &act);
        if (mui_libmode_joined((uint32_t)act, MUI_LIB_WINDOW_ROWS, joined, sizeof joined) > 0u) {
            mui_route_door(&s->route, (uint32_t)MUI_DOOR_MAX + 4u, joined, mui_route_send, s);
        }
    } else if (id == CTL_SCOPE) { /* I1176: SCOPE <name> then re-read the queue window (mui_scope_fire, the shared scope line) */
        ULONG act = 0;
        GetAttr(UPA_Cycle_Active, s->cyc_scope, &act);
        s->scope_seen = (uint32_t)act;
        (void)mui_scope_fire((uint32_t)act, mui_p8_send, s);
    } else if (id == CTL_SRC_LIST) {
        long picked = -1;
        GetAttr(UPA_List_Picked, s->src_list, (ULONG*)&picked);
        s->src_pick = picked;
    } else if (id == CTL_SRC_OPEN) { /* I1442b: Open (or a double pick) shows the source's drill root, as the Mac Sources page Open */
        char key[SEL_ROUTE_KEY_MAX], name[64];
        if (s->src_pick >= 0 && mui_srcs_open(&s->srcs, (uint32_t)s->src_pick, key, sizeof key, name, sizeof name) != 0u) {
            mui_route_click(&s->route, SEL_ROUTE_BROWSE_TILE, (uint32_t)SEL_LIB_ITEM_SOURCE, 0u, key, name, "", mui_route_send, s);
        }
    } else if (id == CTL_SRC_SWITCH) {
        if (s->src_pick >= 0) {
            mui_srcs_toggle(&s->srcs, (uint32_t)s->src_pick, mui_p8_send, s);
        }
    } else if (id >= CTL_ABOUT_OPEN && id < CTL_ABOUT_OPEN + (LONG)MUI_ABOUT_MAX) { /* I1440q2: a composer Link row */
        mui_open_url(s->col_about_url[id - CTL_ABOUT_OPEN]);
    } else if (id == CTL_INFO_PICK || (id > CTL_SI_PICK_BASE && id <= CTL_SI_PICK_BASE + (LONG)SEL_UIM_SI_SECTION_N)) { /* I1440q2: a CSDb release row of Song Information; I774n R11c: any of the six lists */
        uint32_t L = id == CTL_INFO_PICK ? 0u : (uint32_t)(id - CTL_SI_PICK_BASE);
        long picked = -1;
        GetAttr(UPA_List_Picked, s->si_list[L], (ULONG*)&picked);
        if (picked >= 0 && (uint32_t)picked < MUI_INFO_MAX && s->si_ptr[L][picked] != NULL) {
            uint32_t r = s->si_idx[L][picked];
            if (s->info_fk[r] >= 0) { /* I774n R11b: a Found In count line expands or folds its names */
                s->si_found_open ^= 1u << s->info_fk[r];
            } else if (s->info_csdb[r] > 0) {
                char url[64];
                sel_csdb_url(s->info_csdb[r], url, sizeof url);
                mui_open_url(url);
            } else if (s->info_url[r] != 0u) { /* I1465m: a video row (Demo video, YouTube capture) */
                char url[192];
                if (sel_uim_si_url(s->info_buf[r], url, sizeof url) > 0u) {
                    mui_open_url(url);
                }
            }
        }
    } else if (id == CTL_OPEN_CANCEL) { /* I1415 */
        (void)mui_engine_line(s, "CANCEL_OPEN");
    } else if (id == CTL_SYNC_CANCEL) { /* I1328: the sync stops at its next batch; the card hides when the engine reports it ended */
        sel_engine_sync_cancel(s->engine);
    } else if (id == CTL_COL_SRC_SWITCH) { /* I1484: the shared off-list line (mui_srcs_toggle), as the desktop src_toggle_send */
        const sel_collection_page* pg = sel_engine_state(s->engine)->collection;
        char tx[96];
        int on;
        if (pg != NULL) {
            mui_srcs_toggle(&s->srcs, mui_srcs_page(&s->srcs, pg->key, tx, sizeof tx, &on), mui_p8_send, s);
        }
    } else if (id == CTL_COL_SRC_SYNC) { /* I1482: the source page Sync, the desktop col_src_click */
        const sel_collection_page* pg = sel_engine_state(s->engine)->collection;
        char tx[96];
        int on;
        if (pg != NULL) {
            mui_srcs_sync(&s->srcs, mui_srcs_page(&s->srcs, pg->key, tx, sizeof tx, &on), mui_p8_send, s);
        }
    } else if (id == CTL_SRC_SYNC) {
        if (s->src_pick >= 0) {
            mui_srcs_sync(&s->srcs, (uint32_t)s->src_pick, mui_p8_send, s);
            SetAttrs(s->src_list, UPA_List_Count, (ULONG)s->srcs.n, TAG_DONE);
        }
    } else if (id >= CTL_TILE_BASE && id < CTL_TILE_BASE + (LONG)MUI_TILE_MAX) { /* I795 (P4): a Browse tile */
        mui_tile_fire(s, (uint32_t)(id - CTL_TILE_BASE));
    } else if (id >= CTL_FCHIP_BASE && id < CTL_FCHIP_BASE + 3L) { /* I774n R11c: a filter chip writes its term into the search field */
        uint32_t k = (uint32_t)(id - CTL_FCHIP_BASE);
        char q[160], b[200];
        mui_str_utf8(s->str_search, q, sizeof q);
        if (k == 1u) {
            s->search_chan = (s->search_chan + 1u) & 3u;
            sel_uim_search_chan_apply(q, sizeof q, s->search_chan);
            mui_btn_caption(s->fchip_btn[1], sel_uim_search_chan_label[s->search_chan]);
        } else {
            sel_uim_search_term_start(q, sizeof q, k == 0u ? "format" : "publisher");
        }
        set(s->str_search, MUIA_String_Contents, (ULONG)mui_l1(b, sizeof b, q));
        if (k == 1u) {
            mui_p4_fire(s, P4_SEARCH);
        } else if (s->win != NULL) {
            set(s->win, MUIA_Window_ActiveObject, (ULONG)s->str_search);
        }
    } else if ((id >= CTL_COL_STYLE_BASE && id < CTL_COL_STYLE_BASE + 3L) ||
               (id >= CTL_STYLE_BASE && id < CTL_STYLE_BASE + 3L && mui_queue_page(s, sel_engine_state(s->engine)->view))) {
        /* I1388L-MUIGRID: set the style, save it to the shared config; the next update redraws. VIEWSW-D4F7: the mode row chooser on the Queue too */
        char pl[64];
        s->col_view = mui_col_view_from_slot((uint32_t)(id - (id >= CTL_COL_STYLE_BASE && id < CTL_COL_STYLE_BASE + 3L ? CTL_COL_STYLE_BASE : CTL_STYLE_BASE)));
        snprintf(pl, sizeof pl, "PREF_SET ui.collection_view %u", (unsigned)s->col_view);
        (void)mui_engine_line(s, pl);
    } else if (id >= CTL_STYLE_BASE && id < CTL_STYLE_BASE + 3L && s->style_cmd[id - CTL_STYLE_BASE] != NULL) { /* I1473g8: the same line as View > Style */
        mui_style_line(s, s->style_cmd[id - CTL_STYLE_BASE]);
    } else if (id >= CTL_FACET_BASE && id < CTL_FACET_BASE + (LONG)SEL_UIM_SEARCH_FACETS) { /* I795 (P5): a Search facet chip */
        uint32_t k = (uint32_t)(id - CTL_FACET_BASE);
        s->search_facet = sel_uim_chip_toggle(s->search_facet, k); /* I1456: a chip toggles (All clears); the list filters on refresh */
        for (k = 0; k < SEL_UIM_SEARCH_FACETS; k++) {
            mui_btn_on(s->facet_btn[k], mui_facet_on(s->search_facet, k));
        }
    } else if (id >= CTL_SRC_BASE && id < CTL_SRC_BASE + (LONG)MUI_SRC_CHIPS) { /* I1456: a From chip toggles its source bit */
        s->search_src = sel_uim_chip_toggle(s->search_src, (uint32_t)(id - CTL_SRC_BASE) + 1u);
    } else if (id == CTL_JAM_TOGGLE) { /* I1544f: the same lines as the Mac panel and File > Start Jam / End Jam */
        const sel_jam* jam = sel_engine_jam(s->engine);
        int starting = jam == NULL || !jam->active;
        if (mui_engine_line(s, starting ? "JAM_START" : "JAM_END") && starting) {
            mui_jam_open(s);
        }
    } else if (id == CTL_JAM_END) {
        (void)mui_engine_line(s, "JAM_END");
    } else if (id >= CTL_JAM_KICK_BASE && id < CTL_JAM_KICK_BASE + (LONG)MUI_JAM_ROWS) {
        const sel_jam* jam = sel_engine_jam(s->engine);
        uint32_t k = (uint32_t)(id - CTL_JAM_KICK_BASE);
        if (jam != NULL && k < jam->guest_count) {
            char line[32];
            snprintf(line, sizeof line, "JAM_KICK %u", (unsigned)jam->guests[k].id);
            (void)mui_engine_line(s, line);
        }
    } else if (id == CTL_STATS_MORE) {
        mui_stats_more(&s->stats_panel);
    } else if (id == CTL_ACCT_OPEN) {
        mui_acct_open(s, NULL);
    } else if (id == CTL_ACCT_NAME) {
        if (s->acct_win != NULL) {
            set(s->acct_win, MUIA_Window_ActiveObject, (ULONG)mui_acct_inner(s->acct_pass));
        }
    } else if (id == CTL_ACCT_PASS || id == CTL_ACCT_SUBMIT) {
        mui_acct_submit(s);
    } else if (id == CTL_ACCT_TOGGLE) {
        s->acct_signup = !s->acct_signup;
        s->acct_err_buf[0] = '\0';
        if (s->acct_signup) sel_uim_signup_text(s->acct_err_buf, sizeof s->acct_err_buf);
        mui_acct_sync(s);
    } else if (id == CTL_ACCT_CANCEL) {
        mui_acct_close(s);
    } else if (id == CTL_OFFER_NOTNOW) {
        (void)mui_offer_panel_not_now(&s->offer, &s->srcs, (int64_t)time(NULL), mui_route_send, s);
    } else if (id == CTL_OFFER_NEVER) {
        (void)mui_offer_panel_never(&s->offer, &s->srcs, mui_route_send, s);
    } else if (id == CTL_OFFER_SYNC) {
        (void)mui_offer_panel_sync(&s->offer, &s->srcs, (int64_t)time(NULL), mui_route_send, s);
    } else if (id >= CTL_OFFER_ROW && id < CTL_OFFER_ROW + (LONG)SEL_SOURCE_MAX) {
        mui_offer_panel_tick(&s->offer, (uint32_t)(id - CTL_OFFER_ROW));
    } else if (id == CTL_PAL_BTN) {
        mui_palette_show(s);
    } else if (id == CTL_PAL_LIST) {
        ULONG picked = 0;
        GetAttr(UPA_List_Picked, s->pal_list, &picked);
        mui_palette_choose(s, (long)picked);
    } else if (id == CTL_PAL_STR) {
        ULONG active = 0;
        mui_palette_sync(s);
        GetAttr(UPA_List_Active, s->pal_list, &active);
        mui_palette_choose(s, (long)active);
    } else if (id == CTL_NAME_STR) {
        uint32_t which = s->name_for;
        if (s->name_win != NULL && which == MUI_NAME_LINK) { /* I285n2i: the typed URL links the armed local song */
            char url[512], lline[1200];
            mui_str_utf8(s->str_name, url, sizeof url);
            if (sel_uim_link_line(0u, s->link_key, url, lline, sizeof lline) > 0u && mui_engine_line(s, lline)) {
                mui_acct_toast(s, "Online Link added");
            } else {
                mui_acct_toast(s, "Not an online link");
            }
            set(s->name_win, MUIA_Window_Open, FALSE);
        } else if (s->name_win != NULL) {
            s->name_go = 1; /* I1337b: Return replays the waiting action with the typed name, then the prompt closes */
            mui_p4_fire(s, which);
            s->name_go = 0;
            set(s->name_win, MUIA_Window_Open, FALSE);
        }
    } else if (id == CTL_NP_TOGGLE) {
        uint32_t hidden = mui_np_toggle(&s->lay);
        mui_apply_layout(s);
        mui_btn_alt(s->np_btn, hidden != 0u);
        mui_set_tip(s, MUI_TS_NP, s->np_btn, MUI_TIP_NP_PANEL, 0, NULL, (int)hidden);
    } else if (id == CTL_LIB_PREV || id == CTL_LIB_NEXT) {
        mui_lib_press(s, id == CTL_LIB_NEXT ? 1 : -1, -1);
    } else if (id == CTL_TOPBAR_BROWSE) {
        char joined[128]; /* I615d: what the rich top bar Browse slice sends (desk_page_load PG_BROWSE), kept as one history entry (I794) */
        mui_browse_key(joined, sizeof joined);
        mui_pane_show(s, SEL_UIM_PG_HOME); /* a list source: back to the list pane */
        mui_route_door(&s->route, (uint32_t)MUI_DOOR_MAX + 1u, joined, mui_route_send, s);
    } else if (id >= CTL_SIDE_BASE && id < CTL_SIDE_BASE + (LONG)MUI_SIDE_COUNT) {
        LONG k = id - CTL_SIDE_BASE;
        if (k >= MUI_SIDE_ROW) { /* I1480: SIDEBAR_ROW like the desktop side_row_open; the model maps the row to its s->side_items entry */
            mui_sidebar_model m;
            uint32_t r = (uint32_t)(k - MUI_SIDE_ROW);
            mui_sidebar_model_for(s, s->side_top_bar, &m);
            if (r < m.row_n && m.row[r].item < s->side_item_n) {
                const sel_engine_library_item* it = &s->side_items[m.row[r].item];
                mui_pane_show(s, SEL_UIM_PG_HOME); /* from Queue or Now Playing the page must be on screen, as CTL_TOPBAR_BROWSE */
                mui_route_click(&s->route, SEL_ROUTE_SIDEBAR_ROW, it->kind, it->id, it->key, it->name, it->sub, mui_route_send, s);
            }
        } else if (k == MUI_SIDE_CREATE || k == MUI_SIDE_CARD) {
            /* I1335: show the playlists page first (as the desktop side_create_playlist goes to the collection page) so the click has a visible
             * effect, then PLAYLIST_CREATE as the Playlists page New button, then refresh the sidebar list so the new row appears. */
            mui_engine_line(s, mui_door_line(3));
            mui_viewbtn_fire(1, "", 0, mui_p8_send, s); /* S4, S9 */
            mui_sidebar_refresh(s);
        } else if (k >= MUI_SIDE_CHIP) {
            mui_lib_press(s, 0, (int)(k - MUI_SIDE_CHIP)); /* I669: a click on a fitting chip toggles the filter */
        } else if (k == MUI_SIDE_EXPAND) {
            mui_side_wide_toggle(&s->lay); /* I1166b: Expand / Collapse Library, the layout gives the sidebar its widened weight (desktop side_wide_toggle) */
            mui_apply_layout(s);
            mui_btn_alt(s->side_expand_btn, s->lay.side_wide != 0u);
            mui_sidebar_refresh(s);
        } else {
            mui_control_fire(s, CTL_DOOR_BASE + 3); /* the header opens the playlists page through the Playlists door (I673); I1362: also shows the list pane, the bare engine line changed nothing visible from Queue or Now Playing */
        }
    } else if (id >= CTL_DOOR_BASE && id < CTL_DOOR_BASE + (LONG)MUI_DOOR_MAX) {
        const char* dl = mui_door_line((uint32_t)(id - CTL_DOOR_BASE)); /* the page switch: the history entry is the door's lines (I794) */
        uint32_t np_tab = 0u;
        uint32_t np_pane = mui_door_pane((uint32_t)(id - CTL_DOOR_BASE), (uint32_t)mui_screen_np_page(), &np_tab);
        if (np_pane == MUI_PANE_NOWPLAYING) { /* I960d, I1341: a screen without the detail column opens its Now Playing page for the Now Playing and Song Information doors */
            mui_pane_show(s, mui_pane_page(np_pane));
            if (s->np_tabs != NULL) {
                set(s->np_tabs, UPA_Tabs_Active, (ULONG)np_tab);
            }
        } else if (mui_door_detail_tab((uint32_t)(id - CTL_DOOR_BASE), &np_tab)) {
            /* I1333: the full class shows Now Playing and Song Information in the detail column: reveal it when the top bar toggle hid it
             * (the same flip as CTL_NP_TOGGLE), then select the Lyrics or Info tab. */
            if (s->lay.detail_hidden != 0u) {
                mui_control_fire(s, CTL_NP_TOGGLE);
            }
            if (s->np_tabs != NULL) {
                set(s->np_tabs, UPA_Tabs_Active, (ULONG)np_tab);
            }
        } else if (dl != NULL) { /* NULL: an in-window page (Now Playing, Song Information); mui-doors checks every main-view door has a line */
            mui_pane_show(s, SEL_UIM_PG_HOME); /* the engine moves the list's source: the list pane shows it */
            mui_route_door(&s->route, (uint32_t)(id - CTL_DOOR_BASE), dl, mui_route_send, s);
        }
    } else if (id >= CTL_CRUMB_BASE && id < CTL_CRUMB_BASE + (LONG)MUI_CRUMB_MAX) {
        /* MUI-P4-2: a crumb opens the browse path up to and including that piece. */
        const sel_view_state* view = sel_engine_state(s->engine)->view;
        mui_crumb pieces[MUI_CRUMB_MAX];
        uint32_t k = (uint32_t)(id - CTL_CRUMB_BASE);
        if (view != NULL && view->source == SEL_VIEW_BROWSE && view->browse_path != NULL && k < mui_path_crumbs(view->browse_path, pieces, MUI_CRUMB_MAX)) {
            char cl[300];
            snprintf(cl, sizeof cl, "LIBRARY_BROWSE %.*s", (int)pieces[k].end, view->browse_path);
            if (mui_engine_line(s, cl)) {
                s->p4[P4_CRUMB]++;
            }
        }
    } else if (id >= CTL_KEY_BASE && id < CTL_KEY_BASE + (LONG)mui_key_row_count()) {
        const mui_key_row* kr = mui_key_row_at((uint32_t)(id - CTL_KEY_BASE)); /* I1171: the action rows; door and pane rows send their own ids */
        const sel_view_state* kv = sel_engine_state(s->engine)->view;
        if (kr != NULL && kr->kind == MUI_KEYROW_ACTION && strcmp(kr->id, "activate") == 0 && kv != NULL && kv->cursor >= kv->window_start &&
            mui_album_row_open(s, kv, kv->cursor - kv->window_start)) { /* I1408: Enter on an Albums hit */
            return;
        }
        if (kr != NULL && kr->kind == MUI_KEYROW_ACTION) {
            mui_action_fire(kr->id, mui_p8_send, s);
        } else if (kr != NULL && kr->kind == MUI_KEYROW_OVERLAY) {
            if (strcmp(kr->id, "@palette") == 0) {
                mui_palette_show(s); /* I1337: C-p */
            } else if (strcmp(kr->id, "@help") == 0) {
                mui_help_open(s); /* I1337: ? */
            } else {
                mui_cmd_popup_show(s); /* I1337: ':' (@command) */
            }
        }
    } else if (id >= CTL_SM_BASE && id < CTL_SM_BASE + (LONG)SEL_UIM_SONG_MENU_ITEMS + 3L) { /* + I285n2i's three link items */
        mui_song_menu_fire(s, (uint32_t)(id - CTL_SM_BASE));
    } else if (id == CTL_PI_FIND) {
        mui_engine_line(s, "PI_FIND"); /* I1530c */
    } else if (id == CTL_SUPPORT_GET) {
        const sel_state* sst = sel_engine_state(s->engine);
        if (sel_uim_support_enabled(mui_support_consent(s), sst->support_have, sst->support_total)) { /* disabled otherwise; the desktop also sends nothing */
            mui_engine_line(s, "SUPPORT_GET \"beepola\" \"get\"");
        }
    } else if (id >= CTL_PREF_BASE && id < CTL_PREF_BASE + (LONG)MUI_PREF_MAX) {
        mui_pref_fire(s, (uint32_t)(id - CTL_PREF_BASE));
    } else if (id >= CTL_P4_BASE && id < CTL_P4_BASE + (LONG)P4_COUNT) {
        mui_p4_fire(s, (uint32_t)(id - CTL_P4_BASE));
    } else if (id == CTL_STREAM) {
        mui_stream_ask(s);
    } else if (id == CTL_ADD_FOLDER) {
        mui_add_folder_ask(s);
    } else if (id == CTL_CLIP_COPY) {
        mui_clip_copy(s);
    } else if (id == CTL_SEEK) {
        GetAttr(MUIA_Numeric_Value, s->seek, (ULONG*)&v);
        if (v != s->seek_set && mui_seek_line((uint32_t)v, sel_engine_state(s->engine)->song.duration_ms, line, sizeof line)
            && mui_engine_line(s, line)) {
            s->transport_hits++;
        }
        s->seek_set = v;
    } else if (id == CTL_VOLUME) {
        GetAttr(MUIA_Numeric_Value, s->vol, (ULONG*)&v);
        if (v != s->vol_set) {
            mui_volume_line((int32_t)v, line, sizeof line);
            if (mui_engine_line(s, line)) {
                s->transport_hits++;
            }
        }
        s->vol_set = v;
    } else if (id == CTL_GRID_IN) {
        mui_grid_input gin;
        while (s->canvas != NULL && mui_canvas_input_take(s->canvas, &gin)) {
            mui_grid_input_fire(s, &gin);
        }
    } else if (id == CTL_ROW_ACT) { /* I1542: the row is already active (AAList sets it first); sync the view cursor, then act on it */
        long k = -1;
        GetAttr(UPA_List_RowAct, s->list, (ULONG*)&k);
        mui_control_fire(s, CTL_LIST_SEL);
        if (k == 1) {
            mui_control_fire(s, CTL_RATE_BASE + 5L);
        } else if (k == 4) { /* MUI 3.8 cannot open a context menu from code; the same Song menu is on the right mouse button */
            mui_acct_toast(s, "More Options: right-click the song");
        } else if (k == 0 || k == 2 || k == 3) {
            mui_song_menu_fire(s, (uint32_t)k); /* Play, Add to Queue, Add to Playlist: the Song menu items of the same index */
        }
    } else if (id == CTL_LIST_SEL || id == CTL_LIST_DBL) {
        const sel_view_state* view = sel_engine_state(s->engine)->view;
        GetAttr(UPA_List_Active, s->list, (ULONG*)&v);
        if (id == CTL_LIST_DBL) {
            long picked = -1;
            GetAttr(UPA_List_Picked, s->list, (ULONG*)&picked);
            v = mui_list_dbl_row((int32_t)picked, (int32_t)v);
        }
        if (view == NULL || v < 0 || (id == CTL_LIST_SEL && v == s->list_active_set)) {
            return;
        }
        s->list_active_set = v; /* the List's own row number, as mui_refresh stores it, so a repeat select of the same row is dropped */
        if (s->style_kind != MUI_STYLE_LIST) { /* I1174: a packed row stands for several window rows */
            v = mui_style_row_index(view->style, s->style_cols, (uint32_t)v, s->style_cursor);
            s->style_cursor = v;
        } else if (s->lf_text[0] != '\0' && mui_lf_on(view->source) && (uint32_t)v < s->cell_n) { /* LIST-FILTERS-D4F7e: a filtered row stands for its window row */
            v = (long)(s->entries[v].index - view->window_start);
        } else if (view->source == SEL_VIEW_SEARCH && (uint32_t)v < s->cell_n) { /* I1406: a folded search list skips rows; Show all toggles its category */
            const mui_list_entry* en = &s->entries[v];
            uint32_t ri = en->index - view->window_start;
            if (ri < view->row_n && (en->kind == MUI_ROW_FOLD || (id == CTL_LIST_DBL && en->kind == (uint32_t)SEL_ROW_HEADING &&
                                                                     sel_uim_search_section_rows(view->rows, view->row_n, ri) > SEL_UIM_SEARCH_FOLD_ROWS))) {
                sel_uim_search_fold_toggle(view->rows[ri].text);
                s->list_sig = 0u; /* the fold changed what the list shows */
                return;
            }
            if (id == CTL_LIST_DBL && ri < view->row_n && mui_search_action(s, view->rows[ri].key)) { /* I1481b: Add Folder / Sync Sources of the empty-library search */
                return;
            }
            v = (long)ri;
        }
        if (id == CTL_LIST_DBL && view->style == SEL_VIEW_STYLE_TREE && (uint32_t)v < view->row_n && view->rows[v].kind == SEL_ROW_NODE) {
            /* MUI-P3-2: a node row of the tree style toggles; the engine line is VIEW_EXPAND or VIEW_COLLAPSE <node id>. */
            mui_list_pending_clear(&s->list_pending);
            snprintf(line, sizeof line, "VIEW_CURSOR %u", (unsigned)(view->window_start + (uint32_t)v));
            mui_engine_line(s, line);
            mui_list_toggle_line(&view->rows[v], line, sizeof line);
            mui_engine_line(s, line);
            return;
        }
        if (id == CTL_LIST_DBL && mui_album_row_open(s, view, (uint32_t)v)) {
            return;
        }
        if (id == CTL_LIST_DBL && (uint32_t)v < view->row_n && mui_home_row_fire(s, view, (uint32_t)v)) {
            return;
        }
        if (id == CTL_LIST_DBL && (uint32_t)v < view->row_n && view->rows[v].kind == (uint32_t)SEL_ROW_PLAYLIST && view->rows[v].text != NULL &&
            mui_playlist_page(s, &view->rows[v], view->rows[v].text)) { /* I1172: the playlist's page, not the in-list open */
            return;
        }
        if (id == CTL_LIST_SEL) {
            int32_t shown = view->cursor >= view->window_start && view->cursor - view->window_start < view->window_rows
                                ? (int32_t)(view->cursor - view->window_start) : -1;
            mui_list_pending_arm(&s->list_pending, (int32_t)v, shown);
        } else {
            mui_list_pending_clear(&s->list_pending);
        }
        snprintf(line, sizeof line, "VIEW_CURSOR %u", (unsigned)(view->window_start + (uint32_t)v));
        if (mui_engine_line(s, line) && id == CTL_LIST_DBL && mui_engine_line(s, "VIEW_ACTIVATE")) {
            s->row_plays++;
        }
    }
}

/* MUI-P2-1/P2-2: apply a layout map to the fixed objects: weights follow the region sizes, ShowMe hides what the
 * breakpoint drops. No object is created or disposed here. */
static void mui_apply_layout(mui_state* s) {
    uint32_t i;
    DoMethod(s->root, MUIM_Group_InitChange); /* I1478: a weight change alone does not relayout the body group; one relayout for all slots */
    for (i = 0; i < MUI_SLOT_COUNT; i++) {
        set(s->slot[i], MUIA_ShowMe, s->lay.show[i] ? TRUE : FALSE);
        set(s->slot[i], MUIA_HorizWeight, s->lay.weight_w[i] > 0 ? s->lay.weight_w[i] : 1);
        /* I615d (design 8.2): the top bar takes the height of its children (VertWeight 0), the body the rest. */
        set(s->slot[i], MUIA_VertWeight, i == MUI_SLOT_TOPBAR ? 0 : s->lay.weight_h[i] > 0 ? s->lay.weight_h[i] : 1);
    }
    mui_close_spacer_sync(s);
    if (s->np_btn != NULL) {
        set(s->np_btn, MUIA_ShowMe, mui_np_toggle_shown(&s->lay) ? TRUE : FALSE); /* the panel exists only at three columns (Mac R3) */
    }
    set(s->balance[0], MUIA_ShowMe, s->lay.balance_sidebar_main ? TRUE : FALSE);
    set(s->balance[1], MUIA_ShowMe, s->lay.balance_main_detail ? TRUE : FALSE);
    DoMethod(s->root, MUIM_Group_ExitChange);
}

/* I671/I949b: the layout for the full screen the window asks for (D-M4-3), from the screen it opens on (the own SELECTA
 * screen, else the default public screen) and the open ladder step (map/mui_screen.c). Returns 0 when the ladder has no
 * step left. A user-chosen interlaced screen is laid out with the 256-row metrics. */
static uint32_t mui_layout_for_screen(mui_state* s, uint32_t step) {
    uint32_t w, h;
    int laced;
    mui_open_step_t st;
    mui_screen_size(&w, &h, &laced);
    if (!mui_open_ladder(step, w, h, laced, &st)) {
        return 0;
    }
    s->open_layout_w = st.layout_w;
    mui_layout_map_wide(&s->lay, st.layout_w, st.layout_h, g_screen_rtg ? SEL_UIM_TIER_DEFAULT : SEL_UIM_TIER_BITMAP,
                        s->lay.detail_hidden, s->lay.side_wide, s->lay.mode);
    mui_apply_layout(s);
    return 1;
}

/* The window size changed: recompute, and re-apply only when the breakpoint moved (weights are user-adjustable
 * through the Balance objects, so they are not forced back inside one breakpoint). */
static void mui_check_resize(mui_state* s) {
    ULONG w = 0, h = 0;
    uint32_t flips;
    if (s->root == NULL) {
        return;
    }
    GetAttr(MUIA_Width, s->root, &w);
    GetAttr(MUIA_Height, s->root, &h);
    w = mui_open_layout_width(s->open_layout_w, (uint32_t)w); /* I973h: never a layout larger than the ladder step that fit */
    if (w == 0 || (w == s->lay.width && h == s->lay.height)) {
        return;
    }
    if (mui_layout_relayout(&s->lay, (uint32_t)w, (uint32_t)h, g_screen_rtg ? SEL_UIM_TIER_DEFAULT : SEL_UIM_TIER_BITMAP, &flips)) {
        mui_apply_layout(s);
    }
    if (s->side_dyn != NULL && mui_sidebar_chips_single(!g_screen_rtg, s->lay.weight_w[MUI_SLOT_SIDEBAR], g_pixel_aspect_q8) != s->side_single) {
        mui_sidebar_refresh(s); /* I669: the chips now fit, or no longer fit, the sidebar width */
    }
}

/* MUI-P1-3: muimaster.library v19 (MUI 3.8), one Application with one Window. The sentinel counts after the window
 * is open (MUI-P1-5), so ui_open_mui=1 proves the window really opened. */
static void mui_timer_open(mui_state* s);
static void mui_timer_close(mui_state* s);

static void* mui_open(const sel_ui_open_args* a) {
    mui_state* s = &g_state;
    ULONG open = 0;
    uint32_t step;
    Object* strip;
    Object* np_detail;
    Object* np_page;
    int np_compact;
    mui_window_attrs_t wattr;
    s->engine = a != NULL ? a->engine : NULL;
    s->art = a != NULL ? a->art : NULL;
    s->np_img_path[0] = '\0';
    mui_route_init(&s->route);
    mui_route_set_leave(&s->route, mui_route_leave_cb, s); /* I1329i */
    s->find_plugin = a != NULL ? a->find_plugin : NULL;
    g_trace_host = a != NULL ? a->host : NULL;
    g_trace_fn = a != NULL && a->host != NULL ? a->trace : NULL;
    mui_trace("ui: mui_open begin");
    {
        char knob[8];
        s->dbl_race = GetVar((CONST_STRPTR)"Selecta/MUIDblRace", (STRPTR)knob, sizeof knob, 0) >= 0 && mui_list_dbl_race_on(knob);
    }
    MUIMasterBase = OpenLibrary((CONST_STRPTR)MUIMASTER_NAME, 19);
    if (MUIMasterBase == NULL) {
        mui_report(MUI_FAIL_NO_LIBRARY, "");
        return NULL;
    }
    GfxBase = (struct GfxBase*)OpenLibrary((CONST_STRPTR) "graphics.library", 37);
    if (GfxBase == NULL) {
        mui_libs_close();
        mui_report(MUI_FAIL_NO_GRAPHICS, "");
        return NULL;
    }
    mui_trace("ui: muimaster and graphics libraries open");
    mui_theme_init(a);
    mui_trace("ui: theme and screen setup done");
    {   /* I684: the viz plugins the desktop lists, the initial one from the same ui.desktop.viz pref */
        const sel_host* vh = s->engine != NULL ? sel_engine_plugin_host(s->engine) : NULL;
        const char* pref = vh != NULL && vh->config_get != NULL ? vh->config_get(vh, "ui.desktop.viz", "") : "";
        (void)mui_vizset_load(&s->vizset, s->find_plugin, pref);
    }
    strip = mui_menu_strip();
    mui_trace("ui: viz set and menu strip built");
    sel_uim_init(&s->uim);
    /* I675 (D-M4-3): borderless backdrop window on the own screen, normal borders on Workbench (g_scr == NULL). The borderless
     * window has no title: Intuition draws a title bar on any titled window, borderless or not. */
    mui_window_attrs(g_scr != NULL, &wattr);
    /* MUI-P4-17: MUIA_Application_Base is the settings identity only. The shell opened the one ARexx port SELECTA before this
     * UI (arexx_open, apps/selecta/main.c), so MUI takes SELECTA.1 for its own built-in commands and no MUIA_Application_Commands
     * table is given: PLAY and every other command reach the engine through the shell's port, one command set (plan section 5). */
    /* I960c: the detail group is built once (an MUI object has one parent); a screen that can never show the detail column (the compact
     * class, I1341 every screen below the three column breakpoint, e.g. 800x600) puts it in the main page group as the Now Playing page,
     * in its compact form (art beside the text, no visualizer strip: the Visualizer page is beside it), the full class in the detail slot. */
    np_compact = mui_screen_np_page();
    np_detail = mui_detail_group(s, np_compact);
    np_page = np_compact ? np_detail : NULL;
    s->app = ApplicationObject, MUIA_Application_Title, (ULONG) "Selecta", MUIA_Application_Base, (ULONG) "SELECTA",
        MUIA_Application_Version, (ULONG) "$VER: Selecta MUI 1.0",
        SubWindow, s->win = WindowObject, TH_SCR MUIA_Window_Title, wattr.titled ? (ULONG) "Selecta" : (ULONG)NULL, MUIA_Window_ID, wattr.remember ? SEL_MAKE_ID('S', 'E', 'L', 'M') : 0ul, MUIA_Window_AppWindow, TRUE,
            MUIA_Window_Borderless, (ULONG)wattr.borderless, MUIA_Window_Backdrop, (ULONG)wattr.backdrop, MUIA_Window_DragBar, (ULONG)wattr.dragbar,
            MUIA_Window_DepthGadget, (ULONG)wattr.depthgadget, MUIA_Window_SizeGadget, (ULONG)wattr.sizegadget,
            MUIA_Window_CloseGadget, (ULONG)wattr.closegadget,
            /* D-M4-3: full screen by default; width and height are 100 percent of the public screen area MUI can use.
             * MUI never sizes a window beyond its contents' maximum height, so every body column and every page of a
             * page group must have an unbounded maximum (a lone Text object is bounded; I1307 left 150 rows empty). */
            MUIA_Window_Width, MUIV_Window_Width_Screen(100), MUIA_Window_Height, MUIV_Window_Height_Screen(100),
            MUIA_Window_LeftEdge, MUIV_Window_LeftEdge_Centered, MUIA_Window_Menustrip, (ULONG)strip,
            WindowContents, s->root = VGroup, TH_FONT TH_TAGS(MUI_TH_WINDOW, MUI_FRAME_NONE)
                Child, (s->slot[MUI_SLOT_TOPBAR] = mui_topbar_group(s), wattr.borderless ? mui_close_row(s, s->slot[MUI_SLOT_TOPBAR]) : s->slot[MUI_SLOT_TOPBAR]),
                Child, s->slot[MUI_SLOT_SUGGESTION] = mui_aatext("Window is narrow: try the mini layout", MUI_AA_TONE_NORMAL, MUI_AA_ALIGN_LEFT, 1),
                Child, HGroup,
                    Child, s->slot[MUI_SLOT_SIDEBAR] = mui_sidebar_group(s, g_screen_rtg),
                    Child, s->balance[0] = UP_NewBalance(NULL),
                    Child, s->slot[MUI_SLOT_MAIN] = mui_main_pages(s, np_page),
                    Child, s->balance[1] = UP_NewBalance(NULL),
                    Child, s->slot[MUI_SLOT_DETAIL] = np_compact ? (Object*)MUI_NewObject((char*)MUIC_Rectangle, TAG_DONE) : np_detail,
                End,
                Child, s->slot[MUI_SLOT_PLAYER] = mui_player_group(s),
                Child, s->keys = mui_keys_new((ULONG)CTL_KEY_BASE, (ULONG)CTL_DOOR_BASE, (ULONG)CTL_PANE_BASE, (ULONG)CTL_NAV_BACK), /* I1165, I1171 */
            End, End, End;
    if (s->app == NULL) {
        if (strip != NULL) {
            MUI_DisposeObject(strip);
        }
        mui_screen_close();
        mui_libs_close();
        mui_report(MUI_FAIL_NO_OBJECTS, "");
        return NULL;
    }
    mui_keys_targets(s->str_search, s->list); /* I1165: Down from Search enters the results */
    mui_trace("ui: application and window object tree built (classes created)");
    fprintf(stderr, "selecta mui: tier font on %d window roots (%s)\n", g_font_applied, g_scr_font != NULL ? "applied" : "none");
    DoMethod(s->win, MUIM_Notify, MUIA_Window_CloseRequest, TRUE, s->app, 2, MUIM_Application_ReturnID,
             MUIV_Application_ReturnID_Quit);
    g_drop_state = s;
    g_drop_hook.h_Entry = (__typeof__(g_drop_hook.h_Entry))(void (*)(void))HookEntry;
    g_drop_hook.h_SubEntry = (__typeof__(g_drop_hook.h_SubEntry))(void (*)(void))mui_drop_hook;
    DoMethod(s->win, MUIM_Notify, MUIA_AppMessage, MUIV_EveryTime, s->app, 3, MUIM_CallHook, (ULONG)&g_drop_hook, MUIV_TriggerValue);
    /* I671: pick the breakpoint from the screen the window opens on BEFORE the open. The full three-column layout's
     * minimum height (seven 24 px sidebar doors plus the player rows) exceeds a 640x256 AGA screen, and MUI 3.8 refuses
     * a window whose minimum does not fit (MUIA_Window_Open stays 0). Applying the 1280x720 layout only after the open
     * never got that far. */
    /* I949b open ladder: the same window object is opened again after each refusal with the next more compact layout
     * (rig 2 proved MUI 3.8 reopens after ShowMe changes); the failure is reported only after the last step is refused. */
    g_log_hook.h_Entry = (__typeof__(g_log_hook.h_Entry))(void (*)(void))HookEntry;
    g_log_hook.h_SubEntry = (__typeof__(g_log_hook.h_SubEntry))(void (*)(void))mui_log_hook;
    UP_SetLogHook(&g_log_hook); /* I625a6: the package's method-level lines land in the same --log */
    for (step = 0; mui_layout_for_screen(s, step); step++) {
        {
            char tb[64];
            snprintf(tb, sizeof tb, "ui: ladder step %lu layout applied, MUIA_Window_Open set begins", (unsigned long)step);
            mui_trace(tb);
        }
        set(s->win, MUIA_Window_Open, TRUE);
        GetAttr(MUIA_Window_Open, s->win, &open); /* MUI opens the window inside the set; 0 here means it failed */
        mui_trace(open ? "ui: window open attempt returned, window open (ladder step)" : "ui: window open attempt returned, refused (ladder step)");
        {
            /* I671 measurement: the minimum the root group asked for (MUIM_AskMinMax ran inside the open attempt, the values
             * stay in the object after a refusal) next to the screen it had to fit. --log on the rig records one line per step. */
            struct Screen* scr = g_scr != NULL ? g_scr : LockPubScreen(NULL);
            /* I963: the maximum heights next to it; a body panel whose maximum is bounded caps the window height. */
            {   /* I625a6: what the step refused on, in the --log as well as on stderr */
                char tb[160];
                snprintf(tb, sizeof tb, "ui: ladder step %lu %s: window minimum %ldx%ld, screen %dx%d", (unsigned long)step,
                         open ? "opened" : "refused", (long)_minwidth(s->root), (long)_minheight(s->root),
                         scr != NULL ? (int)scr->Width : 0, scr != NULL ? (int)scr->Height : 0);
                mui_trace(tb);
            }
            fprintf(stderr, "selecta mui: ladder step %lu window minimum %ldx%ld max height %ld (sidebar %ld main %ld detail %ld), screen %dx%d, open %lu\n",
                    (unsigned long)step, (long)_minwidth(s->root), (long)_minheight(s->root), (long)_maxheight(s->root),
                    (long)_maxheight(s->slot[MUI_SLOT_SIDEBAR]), (long)_maxheight(s->slot[MUI_SLOT_MAIN]), (long)_maxheight(s->slot[MUI_SLOT_DETAIL]),
                    scr != NULL ? (int)scr->Width : 0, scr != NULL ? (int)scr->Height : 0, (unsigned long)open);
            {   /* I1092c: the minimum height of every slot at this step (a hidden slot must not count) */
                uint32_t sl;
                for (sl = 0; sl < MUI_SLOT_COUNT; sl++) {
                    fprintf(stderr, "selecta mui: ladder step %lu slot %lu show %lu min %ldx%ld\n", (unsigned long)step, (unsigned long)sl,
                            (unsigned long)s->lay.show[sl], (long)_minwidth(s->slot[sl]), (long)_minheight(s->slot[sl]));
                }
            }
            if (s->main_pages != NULL) {
                /* I963 (Johan: sidebar clicks redraw slowly at 640x256): each main page's min/max height next to the slot height, so
                 * a page whose minimum exceeds the slot (MUI relayouts on each switch) shows in the --log. */
                struct List* kids = NULL;
                Object* state;
                Object* kid;
                unsigned long pg = 0;
                get(s->main_pages, MUIA_Group_ChildList, &kids);
                state = kids != NULL ? (Object*)kids->lh_Head : NULL;
                while (state != NULL && (kid = NextObject(&state)) != NULL) {
                    fprintf(stderr, "selecta mui: ladder step %lu main page %lu min height %ld max height %ld, slot height %ld\n",
                            (unsigned long)step, pg++, (long)_minheight(kid), (long)_maxheight(kid),
                            open ? (long)_mheight(s->main_pages) : -1L);
                }
            }
            if (scr != NULL && scr != g_scr) {
                UnlockPubScreen(NULL, scr);
            }
        }
        if (open) {
            break;
        }
    }
    if (!open) {
        static char why[96];
        uint32_t sw, sh;
        int sl;
        mui_screen_size(&sw, &sh, &sl); /* I1350: name the screen size beside the size the layout needs */
        snprintf(why, sizeof why, "The layout needs at least %ldx%ld pixels; the screen is %lux%lu.", (long)_minwidth(s->root),
                 (long)_minheight(s->root), (unsigned long)sw, (unsigned long)sh);
        MUI_DisposeObject(s->app);
        s->app = NULL;
        s->win = NULL;
        mui_screen_close();
        mui_libs_close();
        mui_report(MUI_FAIL_SCREEN_SMALL, why);
        return NULL;
    }
    s->wake_mask = 0;
    mui_timer_open(s);
    s->lay.width = 0; /* mui_layout_for_screen applied the screen-size layout; the first resize check moves it to the real size */
    s->lay.breakpoint = SEL_UIM_BP_COUNT; /* no breakpoint yet: the first real size always applies */
    mui_trace("ui: window open done, timer open");
    mui_check_resize(s);
    mui_trace("ui: first resize check and layout done");
    mui_refresh(s);
    mui_trace("ui: first refresh (data into the lists, first draw) done");
    s->opens++;
    return s;
}

/* I724: the I716 race made deterministic. A list refresh between the click and its handling resets UPA_List_Active to the engine cursor
 * row (mui_refresh: SetAttrs UPA_List_Active). With the knob on, do exactly that SetAttrs before the handler runs, to the first window row
 * (".." in the rig step). A handler that reads UPA_List_Active then acts on that row, one that reads the picked row does not.
 * Not done through VIEW_CURSOR + mui_refresh: sel_engine_send_line only queues the line, the engine applies it in its next pump
 * (host loop), so the refresh in the same call still saw the old cursor and left UPA_List_Active on the clicked row (round 7 probe:
 * UPA_List_Active 6 before and after, picked row 6). The click-pending guard is disarmed as the real race happens after it caught up. */
static void mui_dbl_race_inject(mui_state* s) {
    mui_list_pending_clear(&s->list_pending);
    s->list_active_set = 0;
    SetAttrs(s->list, UPA_List_Active, (ULONG)0, TAG_DONE);
    s->p4[P4_DBLRACE]++;
}

static int mui_io_new_input(void* ctx, uint32_t* sigs) {
    ULONG got = 0;
    LONG id;
    (void)mui_keys_esc_seen();
    id = (LONG)DoMethod(((mui_state*)ctx)->app, MUIM_Application_NewInput, &got);
    if ((mui_keys_esc_seen() && id == (LONG)MUIV_Application_ReturnID_Quit) || id == CTL_WIN_CLOSE) {
        /* I1359: the Quit is MUI's Esc-to-CloseRequest on the main window. Esc asks before it quits, as the desktop UI does
         * (I623 dlg_open_quit, text from the uimodel dialog table). Cancel re-arms the close notify and drops the Quit.
         * I1366: the Close button (CTL_WIN_CLOSE) takes the same path; Quit turns its id into the application Quit. */
        LONG was_close = (id == CTL_WIN_CLOSE);
        char gad[32];
        mui_state* s = (mui_state*)ctx;
        if (!was_close && mui_route_can(&s->route, -1)) { /* I1423: Esc backs up one page; only the root reaches the quit question */
            SetAttrs(s->win, MUIA_NoNotify, TRUE, MUIA_Window_CloseRequest, FALSE, TAG_DONE);
            mui_route_walk(&s->route, -1, mui_route_send, s);
            id = 0;
        } else if (MUI_Request(s->app, s->win, 0, "Selecta", mui_dlg_gadgets(SEL_UIM_DLG_QUIT, gad, sizeof gad), "%s", (ULONG)sel_uim_dlg_text(SEL_UIM_DLG_QUIT)) != 1) {
            SetAttrs(s->win, MUIA_NoNotify, TRUE, MUIA_Window_CloseRequest, FALSE, TAG_DONE);
            id = 0;
        } else if (was_close) {
            id = (LONG)MUIV_Application_ReturnID_Quit;
        }
    }
    *sigs = (uint32_t)got;
    mui_check_resize((mui_state*)ctx);
    if (id >= MENU_ID_BASE && id < MENU_ID_BASE + (LONG)g_menu_n) {
        mui_menu_fire((mui_state*)ctx, (uint32_t)(id - MENU_ID_BASE));
    } else if (id >= CTL_BTN_BASE) {
        if (id == CTL_LIST_DBL && ((mui_state*)ctx)->dbl_race) {
            mui_dbl_race_inject((mui_state*)ctx);
        }
        mui_control_fire((mui_state*)ctx, id);
    }
    mui_refresh((mui_state*)ctx);
    return id == (LONG)MUIV_Application_ReturnID_Quit ? MUI_WAIT_ID_QUIT : (int)id;
}

/* Sleep until a MUI signal, the engine wake, Ctrl-C or timeout_ms (timer.device, same pattern as the AGA desktop backend).
 * Wait() clears the signals it returns; the former SetSignal(0,0) poll only read them, so once any MUI port signal was set
 * it stayed set, Delay(1) never ran again and the idle task spun at 100 percent CPU. */
static void mui_timer_open(mui_state* s) {
    s->tport = CreateMsgPort();
    s->treq = s->tport ? (struct timerequest*)CreateIORequest(s->tport, sizeof *s->treq) : NULL;
    if (s->treq != NULL && OpenDevice((CONST_STRPTR)TIMERNAME, UNIT_VBLANK, (struct IORequest*)s->treq, 0) != 0) {
        DeleteIORequest((struct IORequest*)s->treq);
        s->treq = NULL;
    }
    if (s->treq == NULL) {
        mui_requester("timer.device did not open, so Selecta waits by polling and will use more processor time. "
                      "Check that timer.device is in DEVS: or ROM and that memory is free, then start Selecta again.");
    }
}

static void mui_timer_close(mui_state* s) {
    if (s->treq != NULL) {
        CloseDevice((struct IORequest*)s->treq);
        DeleteIORequest((struct IORequest*)s->treq);
        s->treq = NULL;
    }
    if (s->tport != NULL) {
        DeleteMsgPort(s->tport);
        s->tport = NULL;
    }
}

static uint32_t mui_io_wait(void* ctx, uint32_t mask, uint32_t timeout_ms) {
    mui_state* s = (mui_state*)ctx;
    ULONG got;
    if (s->treq == NULL || timeout_ms == 0u) {
        got = SetSignal(0, (ULONG)mask) & mask; /* read and clear what is already pending */
        if (got == 0 && s->treq == NULL) {
            Delay(1);
            got = SetSignal(0, (ULONG)mask) & mask;
        }
        return (uint32_t)got;
    }
    s->treq->tr_node.io_Command = TR_ADDREQUEST;
    s->treq->tr_time.tv_secs = timeout_ms / 1000u;
    s->treq->tr_time.tv_micro = (timeout_ms % 1000u) * 1000u;
    SendIO((struct IORequest*)s->treq);
    got = Wait((ULONG)mask | (1UL << s->tport->mp_SigBit));
    if (!CheckIO((struct IORequest*)s->treq)) {
        AbortIO((struct IORequest*)s->treq);
    }
    WaitIO((struct IORequest*)s->treq);
    /* An aborted request is often already replied when WaitIO runs, so WaitIO never Waits and the port signal stays
     * set. The next Wait then returned at once, aborted its fresh request and left the bit set again: every 20 ms turn
     * shrank to about 1 ms once the output stopped pacing the loop (I1340: ~1900 false timeouts per 2 s). */
    SetSignal(0, 1UL << s->tport->mp_SigBit);
    return (uint32_t)(got & mask);
}

static int mui_wait(void* state, uint32_t timeout_ms) {
    mui_state* s = (mui_state*)state;
    mui_wait_io io;
    if (s->canvas != NULL && s->flow_on && s->grid_on) { /* I1473g8b4: a glide redraws every turn, so the turn is at most 40 ms while it runs; at rest the wait is untouched */
        s->flow_gliding = mui_canvas_flow_tick(s->canvas);
        if (s->flow_gliding && timeout_ms > 40u) {
            timeout_ms = 40u;
        }
    }
    if (s->wait_cap_ms != 0u && timeout_ms > s->wait_cap_ms) {
        timeout_ms = s->wait_cap_ms; /* I1454/I1455: a spinner or slide show must get its refresh */
    }
    io.new_input = mui_io_new_input;
    io.wait = mui_io_wait;
    io.break_mask = SIGBREAKF_CTRL_C;
    io.wake_mask = s->wake_mask;
    return mui_wait_step(&io, s, timeout_ms);
}

static void mui_close(void* state) {
    mui_state* s = (mui_state*)state;
    if (s->col_brf.inflight) { /* the engine still writes the answer into the buffer until it is taken */
        uint32_t done = 0;
        int ok = 0;
        while (s->engine != NULL && !sel_engine_song_briefs_take(s->engine, s->col_brf.buf, s->col_brf.cap, &done, &ok)) {
            Delay(1);
        }
    }
    free(s->col_brf.buf);
    s->col_brf.buf = NULL;
    if (s->app != NULL) {
        MUI_DisposeObject(s->app); /* closes the window and frees the children */
        s->app = NULL;
        s->win = NULL;
        mui_grid_art_close(s->grid_art); /* I1473g6: before the class goes */
        s->grid_art = NULL;
        s->canvas = NULL;
        s->np_cover = s->bar_cover = NULL;
        mui_canvas_class_free();
        mui_vizarea_class_free();
        mui_qrarea_class_free();
        mui_aawrap_free(); /* I685f: the list hooks, after the objects are gone */
        mui_aatext_class_free();
        mui_aapanel_class_free();
        mui_aatabs_class_free();
        mui_aabalance_class_free();
        mui_aaslider_class_free();
        mui_aacycle_class_free();
        mui_aalist_class_free(); /* I667i: also frees the AAScroller class */
        mui_aafield_class_free();
        mui_aabtn_class_free();
        mui_listview_class_free();
        mui_keys_class_free();
        mui_scrollgroup_class_free();
    }
    mui_timer_close(s);
    if (MUIMasterBase != NULL) {
        mui_screen_close();
        mui_libs_close();
    }
}

static int mui_native_probe(void) {
    struct Library* b = OpenLibrary((CONST_STRPTR)MUIMASTER_NAME, 19);
    if (b == NULL) {
        return 0;
    }
    CloseLibrary(b);
    return 1;
}

/* I1352b: the one requester of this plugin (title Selecta, one button); mui_report and every runtime failure use it. */
static void mui_requester(const char* text) {
    struct EasyStruct es;
    char l1[300]; /* I1139 */
    es.es_StructSize = sizeof es;
    es.es_Flags = 0;
    es.es_Title = (UBYTE*)"Selecta";
    es.es_TextFormat = (UBYTE*)"%s";
    es.es_GadgetFormat = (UBYTE*)"Continue";
    EasyRequest(NULL, &es, NULL, (ULONG)mui_l1(l1, sizeof l1, text));
}

static void mui_report(mui_fail why, const char* detail) {
    char text[300];
    snprintf(text, sizeof text, "%s %s", mui_fail_text(why), detail);
    fprintf(stderr, "%s\n", text);
    mui_requester(text);
}
#else
/* Host build: no window, so a layout change has nothing to apply (I1173). */
static void mui_on_event(void* state, const sel_message* evt) {
    (void)state;
    (void)evt;
}

static void mui_report(mui_fail why, const char* detail) {
    fprintf(stderr, "%s %s\n", mui_fail_text(why), detail);
}

static void* mui_open(const sel_ui_open_args* a) {
    (void)a;
    mui_report(mui_present() ? MUI_FAIL_NO_WINDOW : MUI_FAIL_NO_LIBRARY, "");
    return NULL; /* the host has no MUI: the shell keeps its current UI */
}

/* Host: no screen, no AA classes; the live THEME runs the same apply path with nothing to repaint (the contract test counts it). */
static void mui_live_none(void* ctx, const uint32_t* tokens) {
    (void)ctx;
    (void)tokens;
}
static void mui_live_none_classes(void* ctx) {
    (void)ctx;
}
static int mui_theme_live_now(void) {
    mui_theme_live_ops ops;
    ops.palette = mui_live_none;
    ops.classes = mui_live_none_classes;
    ops.ctx = NULL;
    return mui_theme_apply_live(&ops, MUI_THEME_ENV_PATH, g_theme_arg[0] != '\0' ? g_theme_arg : NULL);
}

static int mui_wait(void* state, uint32_t timeout_ms) {
    (void)state;
    (void)timeout_ms;
    return -1;
}

static void mui_close(void* state) {
    (void)state;
}
#endif

static const sel_tag* mui_stats(void* state) {
    mui_state* s = &g_state; /* one instance per process */
    (void)state;
    s->stats[0].tag = SEL_UI_STAT_OPEN_MUI;
    s->stats[0].value = s->opens;
    s->stats[1].tag = SEL_UI_STAT_MENUS;
    s->stats[1].value = s->menu_sends;
    s->stats[2].tag = SEL_UI_STAT_TRANSPORT_HITS;
    s->stats[2].value = s->transport_hits;
    s->stats[3].tag = SEL_UI_STAT_ROW_PLAYS;
    s->stats[3].value = s->row_plays;
    s->stats[4].tag = SEL_UI_STAT_DROPS;
    s->stats[4].value = s->drops;
    s->stats[5].tag = SEL_UI_STAT_LIST_VIEW;
    s->stats[5].value = (uintptr_t)s->list_stat;
    {
        uint32_t k, off = 0;
        s->p4_stat[0] = '\0';
        for (k = 0; k < P4_COUNT && off < sizeof s->p4_stat; k++) {
            off += (uint32_t)snprintf(s->p4_stat + off, sizeof s->p4_stat - off, "%s%s=%u", k ? " " : "", p4_name[k], (unsigned)s->p4[k]);
        }
    }
    s->stats[6].tag = SEL_UI_STAT_MUI_P4;
    s->stats[6].value = (uintptr_t)s->p4_stat;
    s->stats[7].tag = SEL_UI_STAT_COVER_SLIDE; /* I1454c: the cover slide show, Mac spelling */
    s->stats[7].value = (uintptr_t)s->slide_stat;
    s->stats[8].tag = SEL_TAG_END;
    s->stats[8].value = 0;
    return s->stats;
}

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {
    if (host_api < 1u) {
        return NULL;
    }
#ifdef SEL_MUI_NATIVE
    mui_set_probe(mui_native_probe);
#endif
    memset(&g_state, 0, sizeof g_state);
    put_tag(&g_hooks[0], SEL_UI_NAME, (uintptr_t) "MUI");
    put_tag(&g_hooks[1], SEL_UI_OPEN, SEL_TAG_FN(mui_open));
    put_tag(&g_hooks[2], SEL_UI_WAIT, SEL_TAG_FN(mui_wait));
    put_tag(&g_hooks[3], SEL_UI_CLOSE, SEL_TAG_FN(mui_close));
    put_tag(&g_hooks[4], SEL_UI_STATS, SEL_TAG_FN(mui_stats));
    /* Planar-safe mask: the descriptor is static, an RTG screen widens it when the window opens (MUI-P6). */
    put_tag(&g_hooks[5], SEL_UI_VIEW_STYLES, mui_view_style_mask());
    /* MUI 3.8 absent: still registered so an explicit --ui mui reaches mui_open and its requester, but not listed
     * or auto-picked (MUI-P1-6, Johan 2026-10-27). */
    put_tag(&g_hooks[6], SEL_UI_PRESENT, (uintptr_t)(mui_present() != 0));
    put_tag(&g_hooks[7], SEL_UI_THEME, SEL_TAG_FN(mui_theme_hook));
    put_tag(&g_hooks[8], SEL_UI_ON_EVENT, SEL_TAG_FN(mui_on_event));
    put_tag(&g_hooks[9], SEL_TAG_END, 0);

    put_tag(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_UI);
    put_tag(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "mui");
    put_tag(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    put_tag(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    put_tag(&g_desc[4], SEL_TAG_END, 0);
    return g_desc;
}
