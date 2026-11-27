/* Row handling of the `turran` source (row I1407): the Turran FTP index of the UHC service. A UHC row is {"path":
 * "Collection/Music/...", "filename": "<name>.<ext>", ...}; the song key is "<path>/<filename>" and the file sits at
 * https://uhc.megaburken.net/turran/<key> (HippoPlayer.js, UhcSearches; the base is the "turran" row of src/library/net/mirrors.c).
 * Many rows are archives, images or directories: only a file name whose extension is in the player's extension table
 * (sel_platform_ext_known) becomes a row. */
#ifndef SELECTA_TURRAN_ROW_H
#define SELECTA_TURRAN_ROW_H

#include <selecta/source.h>

#include <stddef.h>

/* Row callback for sel_uhc_search: ctx is a sel_search_sink*. -1 (skipped) for a row outside "Collection/", without a known
 * extension, or whose key holds "..", a control character, '|', '"', '\\', '?' (the index shows non-ASCII as '?') or '#'. */
int sel_turran_row(void* ctx, const char* dir, const char* file, const char* title, const char* artist, const char* format);

/* The sel_source.parse hook: format column "Turran FTP", display name the file name. 0 for a malformed key. */
int sel_turran_parse(const char* path, char* scratch, size_t n, sel_tag* out);

/* TURRAN-YEAR-D4F7: the composer of a listed file. The music tree names it in the file ("Artist - Title.mp3", Remix.Kwed.Org's
 * "Artist_-_Title.mp3", ModP3's "ARTIST - Title.mdz"); Remix.Kwed.Org files sit in "<year> - Complete Year/First Half Year",
 * so the parent directory is the composer only below Collection/Music/<category> and when it is not such a year folder
 * (Scena/<artist>/ is). Writes the artist and, when split from the name, the title; returns 1 when a title was split. */
int sel_turran_credit(const char* dir, const char* file, char* artist, size_t an, char* title, size_t tn);

#endif
