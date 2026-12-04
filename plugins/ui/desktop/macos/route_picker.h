/* I1039: AVRoutePickerView hosted in the SDL window's content view (route_picker.m). Plain C interface for backend_sdl.c. */
#ifndef SELECTA_DESKTOP_ROUTE_PICKER_H
#define SELECTA_DESKTOP_ROUTE_PICKER_H

void* sel_route_picker_new(void);
void sel_route_picker_free(void* picker);
/* Window points from the top left of the content view; show = 0 hides (deferred while the route menu is open). */
void sel_route_picker_place(void* picker, void* nswindow, double x, double y, double w, double h, int show);
/* Times macOS began presenting the route menu (the delegate's routePickerViewWillBeginPresentingRoutes). */
unsigned sel_route_picker_presents(void* picker);
int sel_route_picker_visible(void* picker);

/* I1390d (design 2026-11-25-i1390d-airplay-video.md section 3): a second picker bound to an AVPlayer with external playback,
 * so its route menu lists AirPlay video receivers and the pick sends the player to the Apple TV. The player plays the
 * Selecta live HLS playlist URL (sel_route_picker_video_url; NULL stops it), muted unless externalPlaybackActive (the Mac speakers
 * stay silent). Mac only: AVKit has no AmigaOS path (RULES 4a exemption). */
void* sel_route_picker_new_video(void);
void sel_route_picker_video_url(void* picker, const char* url);
/* -1: the stream item failed; 0: no stream; 1: playing on the Mac (no route picked yet); 2: playing on the AirPlay receiver. */
int sel_route_picker_video_state(void* picker);

/* RESIZE-STRETCH-8C4F: layer is the renderer's CAMetalLayer (SDL_GetRenderMetalLayer; NULL is ignored). A CAMetalLayer scales
 * its last presented frame to the layer bounds by default, and during a window drag-resize the bounds change before the next
 * frame can arrive, so every step showed the old frame stretched. Pinned, the old frame stays unscaled at the top left over
 * black until the frame laid out for the new size is presented. Returns 1 when the layer was pinned. */
int sel_metal_layer_pin(void* layer);

#endif
