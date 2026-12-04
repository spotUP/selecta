/* The `sdl` backend of the desktop UI (DUI-P2-7, plan section 2.4): a window with one streaming texture holding the
 * RGBA32 canvas. A present uploads only the canvas dirty rectangles (SDL_UpdateTexture per rectangle), renders the
 * texture and presents. No SDL type leaks out of this header, so desktop_ui.c stays buildable without SDL. */
#ifndef SELECTA_DESKTOP_BACKEND_SDL_H
#define SELECTA_DESKTOP_BACKEND_SDL_H

#include <selecta/gui/gui_draw.h>
#include <selecta/gui/gui_input.h>
#include <stddef.h>
#include <stdint.h>

typedef struct desk_sdl desk_sdl;

enum { DESK_SDL_NONE = 0, DESK_SDL_QUIT = 1, DESK_SDL_RESIZE = 2, DESK_SDL_ACTIVITY = 3 };

/* The canvas size used when --canvas is not given: 1280x800, or WxH from SELECTA_SDL_SCREEN (a test hook for a small
 * screen, like SELECTA_SDL_TEST_EVENTS). */
void desk_sdl_default_size(int32_t* w, int32_t* h);
/* Window of w x h pixels; NULL (with a message on stderr) when SDL or the video driver fails. */
desk_sdl* desk_sdl_open(int32_t w, int32_t h);
void desk_sdl_close(desk_sdl* b);
/* I1390b3: the TV screen. desk_sdl_tv_display names a display other than the main window's (0: none);
 * desk_sdl_tv_open makes a borderless full-screen window there with a w x h texture (1: open); desk_sdl_tv_present shows
 * a canvas in it; desk_sdl_tv_events returns and clears the DESK_SDL_TV_* bits desk_sdl_poll saw. Closing the TV window
 * never quits the app. */
enum { DESK_SDL_TV_CLOSE = 1, DESK_SDL_TV_DISPLAYS = 2 };
uint32_t desk_sdl_tv_display(desk_sdl* b);
int desk_sdl_tv_open(desk_sdl* b, uint32_t display, int32_t w, int32_t h);
void desk_sdl_tv_close(desk_sdl* b);
int desk_sdl_tv_is_open(const desk_sdl* b);
void desk_sdl_tv_present(desk_sdl* b, const sel_gui_canvas* c);
uint32_t desk_sdl_tv_events(desk_sdl* b);
/* I1522 T20: the last key pressed on the TV window (SDL keycode, 0 for none) and the main window full screen on or off. */
uint32_t desk_sdl_tv_key(desk_sdl* b);
void desk_sdl_set_fullscreen(desk_sdl* b, int on);
void desk_sdl_test_ready(desk_sdl* b); /* arms SELECTA_SDL_TEST_TIMED after the first frame when SELECTA_SDL_TEST_READY is set (I1164a) */
/* True for the offscreen and dummy drivers: no human can close or resize the window. */
int desk_sdl_headless(const desk_sdl* b);
/* The integer pixel scale 1 to 3 of the window: its pixel density rounded up (DUI-P2-8). */
int32_t desk_sdl_scale(const desk_sdl* b);
/* New canvas size: window and texture follow. 0 on failure. */
int desk_sdl_resize(desk_sdl* b, int32_t w, int32_t h);
/* Uploads canvas->dirty (call before sel_gui_present empties the list), renders and presents. */
void desk_sdl_present(desk_sdl* b, const sel_gui_canvas* c);
/* Renders the last presented canvas again, reads it back and hashes it (sel_gui_hash). A GPU readback stalls the
 * frame, so only a report calls it, never the frame loop; a call with no new present since the last one reuses that
 * hash. desk_sdl_readbacks counts the readbacks (I401). */
uint64_t desk_sdl_present_hash(desk_sdl* b);
uint32_t desk_sdl_readbacks(const desk_sdl* b);
/* I501: SDL_RaiseWindow calls made when the window opened (one per open). */
uint32_t desk_sdl_raises(const desk_sdl* b);
uint32_t desk_sdl_upload_pixels(const desk_sdl* b);
uint32_t desk_sdl_presents(const desk_sdl* b);
/* I291: input-to-present latency of click, key and wheel events (SDL event timestamp to the end of the present that shows
 * the result) and the cost of a wheel notch (route, draw, present), in microseconds. */
typedef struct {
    uint32_t n, med_us, p95_us, max_us;
    uint32_t cost_n, cost_med_us, cost_p95_us, cost_max_us;
} desk_sdl_lat;
void desk_sdl_latency(const desk_sdl* b, desk_sdl_lat* out);
uint64_t desk_sdl_now_ns(void);
void desk_sdl_note_cost(desk_sdl* b, uint64_t start_ns);
/* Waits up to timeout_ms for an event (0 = poll) and handles every queued one. Returns DESK_SDL_QUIT, DESK_SDL_RESIZE
 * (window pixel size changed by the user or by a scale change; *w and *h are the new size), DESK_SDL_ACTIVITY or
 * DESK_SDL_NONE. */
int desk_sdl_poll(desk_sdl* b, uint32_t timeout_ms, int32_t* w, int32_t* h);
/* RESIZE-STRETCH-8C4F: fn lays out and presents at w x h pixels (the DESK_SDL_RESIZE path). It runs from an SDL event watch
 * while the OS holds the main thread in a live window resize, so the window follows the drag instead of stretching the old
 * frame. NULL turns it off. */
typedef void (*desk_sdl_redraw_fn)(void* userdata, int32_t w, int32_t h);
void desk_sdl_set_live_redraw(desk_sdl* b, desk_sdl_redraw_fn fn, void* userdata);
uint32_t desk_sdl_ticks(void);
/* Live input (I242, I268): desk_sdl_poll maps SDL mouse button, motion, wheel and pinch events (and the
 * back and forward buttons as a swipe), key presses and typed text through sel_gui_input_map and queues the result. This pops the oldest queued
 * event into *ev; returns 0 when the queue is empty. The queue holds 64 events and drops the newest beyond that. */
/* Add Folder: opens the native folder dialog (SDL_ShowOpenFolderDialog); the chosen folder arrives later through
 * desk_sdl_next_input as a SEL_GUI_IN_DROP. Returns 0 when there is no window to attach it to. */
int desk_sdl_open_folder_dialog(desk_sdl* b);
/* I1039: hosts the system AirPlay picker (AVRoutePickerView) over the canvas rect x, y, w, h (canvas pixels) while show is
 * set; a click there opens macOS's own route menu. 0 when this window cannot host it (headless, not macOS). */
int desk_sdl_route_picker(desk_sdl* b, int32_t x, int32_t y, int32_t w, int32_t h, int show);
/* Times macOS began presenting the route menu from that picker. */
uint32_t desk_sdl_route_picker_presents(const desk_sdl* b);
/* I1390d: the AirPlay video picker (an AVRoutePickerView bound to an AVPlayer) over a canvas rect, its route menu
 * presentations, and the stream URL its player plays (NULL stops). desk_sdl_tv_stream returns the player state: -1 failed,
 * 0 none or no picker yet, 1 playing on the Mac, 2 playing on the AirPlay receiver. macOS only; elsewhere 0. */
int desk_sdl_tv_picker(desk_sdl* b, int32_t x, int32_t y, int32_t w, int32_t h, int show);
uint32_t desk_sdl_tv_picker_presents(const desk_sdl* b);
int desk_sdl_tv_stream(desk_sdl* b, const char* url);
/* I285g-3: the song video decoder (Mac only, else always "no frame"). open: url NULL closes. frame: engine position in ms,
 * fills px (w*h BGRA) and returns 1 when a frame exists; call every drawn frame, it also keeps the player alive (2 s idle close). */
void desk_sdl_video_open(desk_sdl* b, const char* url);
int desk_sdl_video_frame(desk_sdl* b, uint32_t target_ms, int playing, uint32_t w, uint32_t h, uint32_t* px);
int desk_sdl_open_file_dialog(desk_sdl* b);
/* I999: copies the first line of the system clipboard text into out (NUL-terminated, at most cap - 1 bytes). Returns the
 * byte count, 0 when the clipboard holds no text. */
size_t desk_sdl_clipboard(desk_sdl* b, char* out, size_t cap);
/* I1243: puts text on the system clipboard (Copy and Cut in a text field). */
void desk_sdl_set_clipboard(desk_sdl* b, const char* text);
int desk_sdl_next_input(desk_sdl* b, sel_gui_input* ev);

#endif
