/* Selecta's wrappers around the UP- classes (design 8.3): the Selecta side of the class API. S-a (I1490b, api-cut row 27): the spec
 * structs and constructor/setter declarations of the nine classes the Selecta MUI plugin builds live here; they were in the class
 * headers of plugins/shared/mcc/src/class (frozen copy until S-e, which the plugin no longer includes). Also frees what the wrappers
 * own (the list hooks): call mui_aawrap_free after the application is disposed. */
#ifndef MUI_AAWRAP_H
#define MUI_AAWRAP_H

#include <mcc/up.h>
#include <stdint.h>

void mui_aawrap_free(void);

/* Selecta_AAButton (I665 spike, I667a base, I667b rollout; design 2026-10-28-mui-custom-classes.md section 3.1): MUI 3.8 Area
 * subclass that draws EVERY Selecta button: a rounded rectangle in ONE flat colour (theme token by role and state, picked by
 * mui_aa_button_rgb), an optional baked Lucide icon and an antialiased caption (mui_aa_draw). Amiga only; the colour, ramp and
 * metric maths are in map/mui_aa.c and tested on the host. */

typedef struct mui_aabtn_spec {
    const char* caption;  /* shown text; also the ShortHelp unless help is set */
    const char* widest;   /* longest caption the button will show (sets the minimum width); NULL = fit: the width follows
                           * every caption mui_aabtn_set_caption gives it */
    const char* help;     /* ShortHelp, NULL = caption */
    int icon;             /* sel_gui_icon id of the icon, -1 none */
    int alt_icon;         /* icon swapped in by mui_aabtn_set_icon, -1 none (kept for the page-group buttons: play/pause) */
    int icon_only;        /* no caption drawn (dense rows); the caption stays the ShortHelp */
    int role;             /* MUI_AA_ROLE_NORMAL, _ACCENT or _GHOST */
    LONG id;              /* MUIM_Application_ReturnID on release (the wrapper adds the notify; the class never sees it) */
    int selected;         /* role toggle: initial checked state */
    LONG weight;          /* MUIA_Weight: 100 shares the row, 0 sizes to the contents */
    int fixed_w;          /* I973b: exact width in px, 0 = from the contents (the player bar's square icon buttons) */
    int fixed_h;          /* I973b: exact height in px, 0 = from the contents */
    int align;            /* MUI_AA_ALIGN_*: where icon+caption sit in the button (I667b4); MUI_AA_ALIGN_CENTRE for every button but the sidebar doors */
} mui_aabtn_spec;

Object* mui_aabtn_new(const mui_aabtn_spec* spec);
/* I730: the same button with a MUIA_ControlChar key (0 = none); a dialog close button takes 27 (Esc). */
Object* mui_aabtn_new_key(const mui_aabtn_spec* spec, ULONG key);
/* New caption (state labels); redraws. */
void mui_aabtn_set_caption(Object* obj, const char* caption);
/* Which of the spec's two icons is shown (0 icon, 1 alt_icon); redraws. */
void mui_aabtn_set_alt(Object* obj, int alt);
/* Lit state of a momentary button (Repeat on, Shuffle on): drawn with the SELECTED face; redraws. */
void mui_aabtn_set_on(Object* obj, int on);
/* Which backend drew the last frame: 0 none yet, 1 plain MUI text (fallback), 2 ttengine truecolour, 3 ttengine palette ramp. */
int mui_aabtn_backend(Object* obj);
/* Buttons constructed since start (sentinel: equals the number of buttons the window build made). */
uint32_t mui_aabtn_made(void);
void mui_aabtn_class_free(void);

/* Selecta_AACycle (I667g, design 2026-10-28-mui-custom-classes.md section 3.3). MUI 3.8 Area subclass replacing MUIC_Cycle: a rounded
 * SURFACE_RAISED face with the active entry in TEXT and a TEXT_MUTED chevron, drawn through aa_round_fill and held pens. A click opens
 * a borderless popup window under the object holding the entries; a pick closes it. Up and Down step the active entry with wrap while
 * the object is the active one. UPA_Cycle_Active notifies like MUIA_Cycle_Active. Amiga only; colours, sizes and the step maths are in
 * map/mui_aa.c. */

typedef struct mui_aacycle_spec {
    const char* const* entries; /* NULL terminated */
    long active;
    long id; /* MUIM_Application_ReturnID on every UPA_Cycle_Active change; 0 = none (the wrapper adds the notify) */
} mui_aacycle_spec;

Object* mui_aacycle_new(const mui_aacycle_spec* spec);
/* Cycles constructed since start (sentinel: the number of cycle sites the window build made). */
uint32_t mui_aacycle_made(void);
void mui_aacycle_class_free(void);

/* Selecta_AAField (I667h, design 2026-10-28-mui-custom-classes.md section 3.4): MUI 3.8 Group subclass holding one stock MUIC_String with
 * no frame. The group paints the flat rounded field (face SURFACE, 1 px outline DIVIDER, FOCUS_RING while the string is the active
 * object) before the children, so every string gadget of the Selecta MUI UI loses the stock string frame and background. MUIA_String_Contents
 * set and get are forwarded to the inner string, so callers treat the field as the string. Amiga only; the maths is in map/mui_aa.c. */

typedef struct mui_aafield_spec {
    const uint32_t* tokens; /* theme token array (SEL_GUI_TOKEN_*) */
    int maxlen;
    int max_w; /* I615d: cap the field's MaxWidth in px (the top bar field); 0 = unbounded */
    const char* placeholder; /* I733: hint drawn in TEXT_MUTED while the field is empty and not active; NULL = none; must outlive the field */
    long id; /* MUIM_Application_ReturnID on MUIA_String_Acknowledge; 0 = no notification */
    int secret; /* I1469m: 1 = the inner String shows dots (MUIA_String_Secret, MUI 3.8 has it), for the account password */
} mui_aafield_spec;

Object* mui_aafield_new(const mui_aafield_spec* spec);
/* Fields constructed since start (sentinel: the number of string sites the window build made). */
uint32_t mui_aafield_made(void);
void mui_aafield_class_free(void);

/* Selecta_AAList (I667i, design 2026-10-28-mui-custom-classes.md section 3.6, popup look 3.3). MUI 3.8 Area subclass with its own row model
 * (a count and a row callback): SURFACE face, TEXT rows, SURFACE_HOVER hover row, SURFACE_PRESSED selected row, a vertical pad above the first
 * and below the last row, text at the left pad, wheel and keys. UP_NewList returns a horizontal group of the list and its AAScroller
 * (3.5), notifications wired both ways, so no stock Prop gadget is drawn. UPA_List_Picked notifies on a click press over a row or Return (the
 * row). Amiga only; the maths is in map/mui_aa.c (mui_aa_list_*). */

#define MUI_AALIST_COLS UP_LIST_COLS
typedef UP_ListColumns mui_aalist_cols;
typedef UP_ListGetRow mui_aalist_getrow;

typedef const char* (*mui_aalist_row_fn)(void* ctx, long row);
/* Cell text of a multi-column list; row -1 asks the column title (the title row). */
typedef const char* (*mui_aalist_cell_fn)(void* ctx, long row, int col);

typedef struct mui_aalist_spec {
    long count, active;
    mui_aalist_row_fn row;
    void* ctx;
    int max_rows; /* default height in rows (0 = 8) */
    mui_aalist_cell_fn cell; /* I667i2: multi-column rows (used instead of row) */
    const mui_aalist_cols* cols;
    int title;       /* a title row above the rows (cell asked for row -1) */
    int double_pick; /* UPA_List_Picked only on a double click or Return (a single click just selects) */
    int no_select;   /* lyrics: no hover, no selection, wheel only */
} mui_aalist_spec;

/* Selecta wrapper (design 8.3): builds the UPA_List_* tag list from the spec (mui_aalist_tags), owns the two hook structs, calls UP_NewList.
 * The group is list + scroller; *list_out receives the list object (the one that carries the UPA_List_* attributes). */
Object* mui_aalist_new(const mui_aalist_spec* spec, Object** list_out);
/* Lists constructed since start (sentinel). */
uint32_t mui_aalist_made(void);
void mui_aalist_class_free(void);

/* Selecta_AAPanel (I667e, design 2026-10-28-mui-custom-classes.md section 3.8): MUI 3.8 Group subclass that paints the rounded face
 * of every Selecta panel (sidebar, player, main, detail, art frame) in a theme token colour by role (PANEL, SURFACE, SURFACE_RAISED),
 * corner radius RADIUS_LARGE (half on tier S), over the window BACKGROUND, then lets the super class draw the children. Inner
 * padding and spacing are the SPACING token. Replaces the MUI_TH_PANEL groups. Amiga only; the role/radius maths is in map/mui_aa.c. */

typedef struct mui_aapanel_spec {
    const uint32_t* tokens; /* theme token array (SEL_GUI_TOKEN_*) */
    int role;               /* MUI_AA_PANEL_PANEL, _SURFACE or _RAISED */
    int fixed_px;           /* > 0: fixed width and height with no inner padding (the art frame) */
    int fixed_h;            /* I949d: > 0 with fixed_px: the fixed height when it differs from the width (tall pixels) */
} mui_aapanel_spec;

/* A panel; children are added with OM_ADDMEMBER. */
Object* mui_aapanel_new(const mui_aapanel_spec* spec);
/* Panels constructed since start (sentinel: equals the number of panel sites the window build made). */
uint32_t mui_aapanel_made(void);
void mui_aapanel_class_free(void);

/* Selecta_AASlider and Selecta_AAProgress (I667f, design 2026-10-28-mui-custom-classes.md section 3.2). MUI 3.8.
 * AASlider: Numeric subclass (keeps MUIA_Numeric_Value/Min/Max, the key handling and the notifications of the stock slider). Draws
 * a rounded TRACK, the ACCENT filled part and a round knob (TEXT, HOVER_LIGHT on hover) through aa_round_fill; a click on the track
 * jumps, a drag moves the knob. AAProgress: Area subclass with UPA_Progress_Value and UPA_Progress_Max (the gauge). Amiga only; the sizes, colours
 * and value <-> position maths are in map/mui_aa.c. */

typedef struct mui_aaslider_spec {
    long lo, hi, value;
    long fix_w; /* fixed width in pixels; 0 = takes the free width of its row (I717: the volume slider is fixed, the seek slider flexes) */
    long id; /* MUIM_Application_ReturnID on every value change; 0 = no notification (the wrapper adds it; the class never sees it) */
} mui_aaslider_spec;

Object* mui_aaslider_new(const mui_aaslider_spec* spec);
Object* mui_aaprogress_new(long value, long max);
/* Sliders and progress bars constructed since start (sentinels: the number of sites the window build made). */
uint32_t mui_aaslider_made(void);
uint32_t mui_aaprogress_made(void);
void mui_aaslider_class_free(void);

/* Selecta_AATabs (I667j, design 2026-10-28-mui-custom-classes.md section 3.9): MUI 3.8 Group subclass, a row of AAButton tab captions
 * (role TAB: TEXT_MUTED idle, TEXT active) with a 2 px ACCENT underline under the active one. Replaces a stock Register group:
 * the pages are a plain page Group the caller switches with a notification on UPA_Tabs_Active. Amiga only; click, key and underline
 * maths are in map/mui_aa.c and tested on the host (mui-tabs). */

#define MUI_AATABS_MAX 8

typedef struct mui_aatabs_spec {
    const char* const* captions; /* NULL terminated, at most MUI_AATABS_MAX; the strings must outlive the object */
    int active;                  /* initially active tab */
} mui_aatabs_spec;

Object* mui_aatabs_new(const mui_aatabs_spec* spec);
/* Tab strips constructed since start (sentinel: equals the number of tab sites the window build made). */
uint32_t mui_aatabs_made(void);
void mui_aatabs_class_free(void);

/* Selecta_AAText (I667d, design 2026-10-28-mui-custom-classes.md section 3.7): MUI 3.8 Area subclass that draws EVERY Selecta text
 * line (title, artist, album, clock, status, crumb, hints, settings labels) through mui_aa_draw: antialiased, in a theme token
 * colour by tone (TEXT, TEXT_MUTED, title = TEXT at font + 4 px), left, centre or right aligned, cut with "..." at the width.
 * Replaces MUIC_Text and its PreParse pen escapes. Amiga only; tone, alignment and the ellipsis cut are in map/mui_aa.c. */

typedef struct mui_aatext_spec {
    const char* contents; /* first text */
    const char* widest;   /* longest text the line will show (default width); NULL = contents */
    int tone;             /* MUI_AA_TONE_NORMAL, _MUTED or _TITLE */
    int align;            /* MUI_AA_ALIGN_LEFT, _CENTRE or _RIGHT */
    int ellipsis;         /* cut with "..." when wider than the box; the minimum width is then the dots */
    ULONG frame;          /* MUIA_Frame value, 0 = MUIV_Frame_None */
    ULONG background;     /* MUIA_Background value (spec string pointer), 0 = none */
    int fixed;            /* nonzero: never wider than the default width of widest (mui_aa_text_maxw) */
    int hidden;           /* start with MUIA_ShowMe FALSE */
} mui_aatext_spec;

Object* mui_aatext_new(const mui_aatext_spec* spec);
/* New text (UPA_Text_Contents); redraws only on change. */
void mui_aatext_set(Object* obj, const char* contents);
/* Texts constructed since start (sentinel: equals the number of text lines the window build made). */
uint32_t mui_aatext_made(void);
void mui_aatext_class_free(void);

/* Selecta_AABalance (I667l, design 2026-10-28-mui-custom-classes.md section 3.10): MUI 3.8 Balance subclass, the pane divider as a flat
 * line in the panel gap (BACKGROUND box, 1 px DIVIDER line). Dragging stays MUI's. Amiga only; width and line maths are in map/mui_aa.c
 * and tested on the host (mui-balance-geom). */

/* Dividers constructed since start (sentinel: equals the number of balance sites the window build made, 2). */
uint32_t mui_aabalance_made(void);
void mui_aabalance_class_free(void);

#endif
