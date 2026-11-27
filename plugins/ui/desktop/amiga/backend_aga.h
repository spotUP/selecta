/* The `aga` backend of the desktop UI (I439, M4-P6-1, design thoughts/shared/plans/2026-10-26-aga-c2p-backend.md):
 * a system-friendly Intuition screen of 8 bitplanes in chip RAM, double buffered with AllocScreenBuffer /
 * ChangeScreenBuffer. The UI draws an INDEX8 canvas in fast RAM; a present converts only the rows of the canvas dirty
 * rectangles (plus the rows the other buffer still lacks) with Kalms' c2p1x1_8_c5_040 on 68040/68060, else with the
 * C reference of aga_planar.c. The canvas palette is loaded with LoadRGB32 when it changed. The OS, AHI and Wasabi
 * keep running: no LoadView(NULL), no Forbid, no input handler.
 *
 * Same interface as backend_rtg.h (desktop_ui.c knows only the desk_sdl_* names). No Amiga type leaks out. */
#ifndef SELECTA_DESKTOP_BACKEND_AGA_H
#define SELECTA_DESKTOP_BACKEND_AGA_H

#include <selecta/gui/gui_draw.h>
#include <selecta/gui/gui_input.h>
#include <stddef.h>
#include <stdint.h>

typedef struct desk_aga desk_aga;

enum { DESK_AGA_NONE = 0, DESK_AGA_QUIT = 1, DESK_AGA_RESIZE = 2, DESK_AGA_ACTIVITY = 3 };
enum { DESK_AGA_C2P_REF = 0, DESK_AGA_C2P_KALMS_040 = 1, DESK_AGA_C2P_KALMS_030 = 2 };

/* The canvas size when none is asked for: the Workbench size when Workbench runs on a native mode that allows 8
 * bitplanes, else 640x256 (PAL) or 640x200 (NTSC) (M4-P6-8). */
void desk_aga_default_size(int32_t* w, int32_t* h);
/* The pref ui.desktop.overscan (I566): 1 = the screen fills the overscan area, 0 (default) = 640x256, black border. Call before desk_aga_default_size and desk_aga_open. */
void desk_aga_set_overscan(int on);
/* Opens the screen, the two chip RAM buffers and the backdrop window. index8 must be non-zero (an AGA screen shows
 * an INDEX8 canvas only); w must be a multiple of 32. NULL with a message on stdout when the chip RAM free is below
 * desk_aga_chip_bytes(w, h), the mode is missing or a library does not open. */
desk_aga* desk_aga_open(int32_t w, int32_t h, int index8);
void desk_aga_close(desk_aga* b);
int32_t desk_aga_width(const desk_aga* b);
int32_t desk_aga_height(const desk_aga* b);
/* Bitplanes of the screen (8): the sentinel that the screen is AGA planar. */
int32_t desk_aga_depth(const desk_aga* b);
/* Converts the dirty rows of the INDEX8 canvas into the back buffer and shows it (call before sel_gui_present empties
 * the dirty list). */
void desk_aga_present(desk_aga* b, const sel_gui_canvas* c);
/* Copper gradients (I441): present also loads a UCopList that sets the reserved gradient pens (sel_gui_copper_changes)
 * per scanline, AGA 24-bit through the BPLCON3 LOCT bank trick. Changes in the list since open / lines in it / lists
 * installed (RethinkDisplay runs only when the changes differ). */
uint32_t desk_aga_copper_changes(const desk_aga* b);
uint32_t desk_aga_copper_installs(const desk_aga* b);
/* Pixels converted (rows x width), presents, c2p calls, the c2p in use, chip RAM bytes held by the two buffers. */
uint32_t desk_aga_upload_pixels(const desk_aga* b);
uint32_t desk_aga_presents(const desk_aga* b);
uint32_t desk_aga_c2p_calls(const desk_aga* b);
uint32_t desk_aga_c2p_kind(const desk_aga* b);
size_t desk_aga_chip_held(const desk_aga* b);
/* The effect screen (I1260, design thoughts/shared/research/2026-10-27-krakatoa-port-design.md 3.4): shows a viz plugin's
 * own index image (w = 160, h rows) through its own 256 colours (0xRRGGBB, one continuous ramp) on a second screen,
 * 320 pixels wide, 8 bitplanes, double buffered, opened in front of the desk screen at the first call. The image is
 * scaled 2x with the in-between pixels interpolated in index space, then converted whole: no desk canvas, no RGBA32,
 * no dirty bands. Returns 0 (nothing shown) when the screen cannot open; the caller then draws the desk way. The next
 * desk_aga_present closes the effect screen again. Keys stay with the desk window. */
int desk_aga_direct_show(desk_aga* b, const uint8_t* idx, uint32_t w, uint32_t h, const uint32_t* rgb);
/* Effect screen frames shown / times it opened (sentinels); desk_aga_close prints them with the stage times. */
uint32_t desk_aga_direct_presents(const desk_aga* b);
uint32_t desk_aga_direct_opens(const desk_aga* b);
/* Waits up to timeout_ms for window input, a timer or Ctrl-C (0 = poll). Returns DESK_AGA_QUIT on Ctrl-C,
 * DESK_AGA_ACTIVITY when input was queued, else DESK_AGA_NONE. The IDCMP translation is the shared amiga/input.c. */
int desk_aga_poll(desk_aga* b, uint32_t timeout_ms);
uint32_t desk_aga_ticks(void);
int desk_aga_next_input(desk_aga* b, sel_gui_input* ev);
/* Add folder (I531): an asl.library drawers-only requester on this screen; the chosen drawer is queued as a drop. */
int desk_aga_open_folder_dialog(desk_aga* b);

/* The sdl names desktop_ui.c uses, served by this backend. */
#define desk_sdl desk_aga
#define DESK_SDL_NONE DESK_AGA_NONE
#define DESK_SDL_QUIT DESK_AGA_QUIT
#define DESK_SDL_RESIZE DESK_AGA_RESIZE
#define DESK_SDL_ACTIVITY DESK_AGA_ACTIVITY
#define desk_sdl_default_size desk_aga_default_size
#define desk_sdl_close desk_aga_close
#define desk_sdl_headless(b) ((void)(b), 0)
#define desk_sdl_scale(b) ((void)(b), 1)
#define desk_sdl_resize(b, w, h) ((void)(b), (w) == desk_aga_width(b) && (h) == desk_aga_height(b))
#define desk_sdl_present desk_aga_present
#define desk_sdl_test_ready(b) ((void)(b)) /* I1164a SDL test hook; no timed test events on the Amiga backends */
#define desk_sdl_present_hash(b) ((void)(b), 0u)
#define desk_sdl_readbacks(b) ((void)(b), 0u)
#define desk_sdl_raises(b) ((void)(b), 0u) /* a new Amiga screen opens in front; nothing raises it (I501) */
#define desk_sdl_upload_pixels desk_aga_upload_pixels
#define desk_sdl_presents desk_aga_presents
#define desk_sdl_poll(b, ms, w, h) ((void)(w), (void)(h), desk_aga_poll((b), (ms)))
#define desk_sdl_ticks desk_aga_ticks
#define desk_sdl_open_file_dialog(b) ((void)(b), 0) /* I652c: no playlist file dialog on the Amiga yet */
#define desk_sdl_clipboard(b, out, cap) ((void)(b), (void)(out), (void)(cap), (size_t)0) /* I999: no Amiga clipboard read yet */
#define desk_sdl_route_picker(b, x, y, w, h, show) ((void)(b), (void)(x), (void)(y), (void)(w), (void)(h), (void)(show)) /* I1039: AirPlay route picker is macOS only */
#define desk_sdl_route_picker_presents(b) ((void)(b), (uint32_t)0)
/* I1390b3/I1390d: the TV screen window and the AirPlay video picker are SDL/macOS only; the Amiga has no second display. */
enum { DESK_SDL_TV_CLOSE = 1, DESK_SDL_TV_DISPLAYS = 2 };
#define desk_sdl_tv_display(b) ((void)(b), (uint32_t)0)
#define desk_sdl_tv_open(b, display, w, h) ((void)(b), (void)(display), (void)(w), (void)(h), 0)
#define desk_sdl_tv_close(b) ((void)(b))
#define desk_sdl_tv_is_open(b) ((void)(b), 0)
#define desk_sdl_tv_present(b, c) ((void)(b), (void)(c))
#define desk_sdl_tv_events(b) ((void)(b), (uint32_t)0)
#define desk_sdl_tv_key(b) ((void)(b), (uint32_t)0)
#define desk_sdl_tv_picker(b, x, y, w, h, show) ((void)(b), (void)(x), (void)(y), (void)(w), (void)(h), (void)(show))
#define desk_sdl_tv_picker_presents(b) ((void)(b), (uint32_t)0)
#define desk_sdl_tv_stream(b, url) ((void)(b), (void)(url), -1)
#define desk_sdl_set_fullscreen(b, on) ((void)(b), (void)(on)) /* I1522: the Amiga screen is always full screen */
#define desk_sdl_open_folder_dialog desk_aga_open_folder_dialog
#define desk_sdl_next_input desk_aga_next_input
#define desk_sdl_now_ns() ((uint64_t)0u)
#define desk_sdl_note_cost(b, t0) ((void)(b), (void)(t0))

#endif
