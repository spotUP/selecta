/* Artwork scaling, thumbnail packing and the artwork cache of the desktop UI (design doc 2.7, DUI-P2-4).
 * Integer code only. Decoding (stb_image) lives in the desktop plugin; this module takes decoded 0xAARRGGBB
 * words. */
#ifndef SELECTA_GUI_IMAGE_H
#define SELECTA_GUI_IMAGE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Scales sw x sh words into dw x dh words with an integer box filter (nearest when enlarging). */
void sel_gui_image_scale(const uint32_t* src, int32_t sw, int32_t sh, uint32_t* dst, int32_t dw, int32_t dh);

/* I1384c: fits the whole w x h picture into the edge x edge square `px`, aspect kept, centred. I1473n: the bars on the short side are
 * transparent (0x00000000), so sel_gui_blit_image_round draws only the picture, at its own aspect. 0 on out of memory. */
int sel_gui_image_fit_square(const uint32_t* img, int32_t w, int32_t h, uint32_t* px, int32_t edge);

/* I1473n: where fit_square puts a w x h picture in the edge square: offset x0, y0 and size fw x fh (each at least 1). */
void sel_gui_image_fit_rect(int32_t w, int32_t h, int32_t edge, int32_t* x0, int32_t* y0, int32_t* fw, int32_t* fh);

/* I285o4b: the centred square cut of a w x h picture: side = the short side; `video` also cuts it to the 16:9 picture (a YouTube
 * hqdefault is 4:3 with black bars baked in), so a video thumbnail fills the square, never squashed or barred. */
void sel_gui_image_square_crop(int32_t w, int32_t h, int video, int32_t* x0, int32_t* y0, int32_t* side);
/* I285o4b: aspect fill: scales that cut into the edge x edge square `px`. 0 on out of memory. */
int sel_gui_image_fill_square(const uint32_t* img, int32_t w, int32_t h, uint32_t* px, int32_t edge, int video);

/* Thumbnail blob written back to the library: "THM1", width and height as little-endian u16, then the pixel
 * words little-endian. Pack returns the byte count, 0 when `cap` is too small. Unpack returns 1 and fills
 * px/w/h, 0 on a malformed blob or when the pixels do not fit `cap_px`. */
#define SEL_GUI_THUMB_HEAD 8u
uint32_t sel_gui_thumb_pack(const uint32_t* px, int32_t w, int32_t h, uint8_t* out, uint32_t cap);
int sel_gui_thumb_unpack(const uint8_t* in, uint32_t len, uint32_t* px, uint32_t cap_px, int32_t* w, int32_t* h);

/* Median-cut quantiser (DUI-P6-4): reduces `n` words (n <= SEL_GUI_QUANT_MAX, alpha ignored) to at most `slots`
 * 0xRRGGBB colours in `out`, the average of each box. Boxes split along the channel with the widest range at the
 * median, the box with most pixels first; deterministic, integer only. Returns the colour count (0 for n = 0). */
#define SEL_GUI_QUANT_MAX 1024u
uint32_t sel_gui_quantise(const uint32_t* px, uint32_t n, uint32_t* out, uint32_t slots);

/* Artwork cache: a fixed pool of square slots per size token, allocated at open; the least recently used
 * slot of a size is reused. Not thread safe: the UI thread owns it. */
enum { SEL_GUI_ART_TILE = 0, SEL_GUI_ART_PANEL, SEL_GUI_ART_FLOW, SEL_GUI_ART_TINT, SEL_GUI_ART_SIZES };

typedef struct sel_gui_art_cache sel_gui_art_cache;

/* edge[i] = side in pixels of size token i, slots[i] = slot count. NULL when out of memory. */
sel_gui_art_cache* sel_gui_art_cache_open(const uint16_t edge[SEL_GUI_ART_SIZES], const uint8_t slots[SEL_GUI_ART_SIZES]);
void sel_gui_art_cache_close(sel_gui_art_cache* c);
/* Pixels of (size, key) or NULL on a miss; a hit becomes the most recently used. */
const uint32_t* sel_gui_art_cache_get(sel_gui_art_cache* c, int size, int64_t key);
/* Claims a slot for (size, key), evicting the least recently used one, and returns its edge x edge pixels. */
uint32_t* sel_gui_art_cache_put(sel_gui_art_cache* c, int size, int64_t key);
uint32_t sel_gui_art_cache_hits(const sel_gui_art_cache* c);
uint32_t sel_gui_art_cache_misses(const sel_gui_art_cache* c);

/* 1-bit artwork cache for planar screens (MUI-P5-7, I509): the Atkinson-dithered bitmap of an edge x edge cover, kept
 * in memory (LRU slots) and as `<dir>/<key hex>.bit` beside the art cache directory (dir NULL: memory only). A hit in
 * either place does no dither. Row pitch is (edge + 7) / 8 bytes. Not thread safe: the UI thread owns it. */
typedef struct sel_gui_bitart sel_gui_bitart;
sel_gui_bitart* sel_gui_bitart_open(uint16_t edge, uint8_t slots, const char* dir);
void sel_gui_bitart_close(sel_gui_bitart* c);
/* Bitmap of cover `key`: memory, then disk, then (when `px` is not NULL) dithered from px (edge x edge words) and
 * stored in both. NULL when it is nowhere and px is NULL. */
const uint8_t* sel_gui_bitart_get(sel_gui_bitart* c, int64_t key, const uint32_t* px);
uint32_t sel_gui_bitart_dithers(const sel_gui_bitart* c); /* dither runs so far: the cache sentinel */
uint32_t sel_gui_bitart_pitch(const sel_gui_bitart* c);

#ifdef __cplusplus
}
#endif

#endif /* SELECTA_GUI_IMAGE_H */
