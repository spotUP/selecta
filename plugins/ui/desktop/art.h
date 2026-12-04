/* Album artwork of the desktop UI (design doc 2.7, DUI-P2-4): a worker thread decodes covers (stb_image) into the
 * artwork cache and writes thumbnails back to the library through the shell's sel_ui_art table. */
#ifndef DESKTOP_ART_H
#define DESKTOP_ART_H

#include <selecta/gui/gui_image.h>
#include <selecta/ui.h>

#include <stdint.h>

#define DESK_ART_TILE_EDGE 144 /* the tile artwork size token, pixels */

typedef struct desk_art desk_art;

/* NULL when `src` is NULL (no library) or out of memory. */
desk_art* art_open(const sel_ui_art* src);
void art_close(desk_art* a);
/* Resolves the albums of the songs at the queue paths `titles[0..n)` that are not resolved yet and loads their tile artwork on the worker
 * thread: from the thumb row when the library has one (no decode), else by decoding the cover and writing the
 * thumb row back. I906c: returns at once. The titles are copied and queued; a batch of at most 32 runs on a background thread that never
 * touches the entry table or the cache, and art_pump (called once per UI turn) merges a finished batch. Until then art_tile has no tile. */
void art_load(desk_art* a, const char* const* titles, uint32_t n);
/* I906c: merges a finished batch and starts the next one. Returns 1 when tiles arrived (the caller repaints), else 0. Never blocks. */
int art_pump(desk_art* a);
/* 1 while a batch runs or titles wait for one. */
int art_busy(const desk_art* a);
/* NP-SPINNER-8C4F: 1 while the tile of `title` is queued or decoding (art_busy is any title). */
int art_pending(const desk_art* a, const char* title);
/* Batches merged since open (the sentinel that a background batch ran and landed). */
uint32_t art_batches(const desk_art* a);
/* I692: 1 when art_load has queued or resolved `title` already (or cannot hold it: table full, key too long), so a caller loads a single title only once. */
int art_known(desk_art* a, const char* title);
/* I689: drops the entries that resolved to no album and the failed-cover marks, so the next art_load looks them up again. Called when the
 * library changes: a lookup that missed before the scan created the albums row must not outlive it. Entries with a cover stay. */
void art_forget_misses(desk_art* a);
/* I1454: reads the stills and video link of a loaded `title` again on the worker, entry kept meanwhile, so stills a scrape stores
 * during the play join the rotation without a restart. No-op for a title not loaded or already queued. */
void art_recheck(desk_art* a, const char* title);
/* The tile pixels (DESK_ART_TILE_EDGE squared) of the album of the song at queue path `title`, NULL when it has no artwork. */
const uint32_t* art_tile(desk_art* a, const char* title);
/* I1384d: the cover of the album of `title` decoded from the stored full image into edge x edge pixels (aspect kept, black bars), for views
 * that draw bigger than the tile. NULL until the background decode lands (art_pump repaints); the caller draws art_tile meanwhile. */
const uint32_t* art_big(desk_art* a, const char* title, int32_t edge);
/* I1384b: slide show. art_frames = stills the song's album holds (0 = no cover yet, 1 = just the cover); art_big_frame is art_big for the n-th
 * still (n < art_frames, in cover, dz1..dz7 order); art_video = the Demozoo video link or NULL. All answer from the batch that loaded the title. */
uint32_t art_frames(desk_art* a, const char* title);
const uint32_t* art_big_frame(desk_art* a, const char* title, int32_t edge, uint32_t n);
const char* art_video(desk_art* a, const char* title);
/* I1488: 1 when still `frame` of the album of `title` is its cover and that cover is an artist/composer photo (I1488d: the slide show's
 * screenshots of a photo-cover album are not). */
int art_is_photo(desk_art* a, const char* title, uint32_t frame);
/* I678e: the dominant colour (0xAARRGGBB) of the cover of the album of the song at `title`; 0 when it has no artwork. Computed once per art
 * entry and cached; art_dominants counts the computations. */
int art_dominant(desk_art* a, const char* title, uint32_t* argb);
uint32_t art_dominants(const desk_art* a);
/* Covers decoded since open (STAT_ART_DECODES). */
uint32_t art_decodes(const desk_art* a);

/* stb_impl.c: decodes a PNG or JPEG into malloc'd 0xAARRGGBB words; NULL on failure. */
uint32_t* desk_image_decode(const uint8_t* data, uint32_t len, int32_t* w, int32_t* h);

/* posix/art_thread.c: runs fn(ctx) on a new thread. Returns a handle for art_thread_join, or NULL when no thread
 * could start (fn has run inline then). */
void* art_thread_start(void (*fn)(void*), void* ctx);
void art_thread_join(void* handle);
/* I906c: 1 when fn has returned on the thread of `handle` (art_thread_join then returns at once); never blocks. */
int art_thread_done(void* handle);
/* I1416f: 1 when art_thread_start runs fn on a real thread; 0 on the Amiga, where it runs inline and art.c decodes one cover per art_pump turn. */
int art_threaded(void);

#endif /* DESKTOP_ART_H */
