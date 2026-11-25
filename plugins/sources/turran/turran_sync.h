/* The Turran file-list sync (row I1521b, design 2026-11-25-i1521-source-browse.md section 9, D5 as revised). */
#ifndef SELECTA_TURRAN_SYNC_H
#define SELECTA_TURRAN_SYNC_H

#include <selecta/host.h>

#include "source/uhc_sync.h"

#include <stdio.h>

/* Feeds the lines of a Turran file list (`date|size|path|md5`) to `s`: rows under the music tree that sel_turran_row takes
 * become songs (artist = parent directory, format = extension). Returns the lines read, -1 when `f` is NULL. */
int sel_turran_list_parse(FILE* f, sel_uhc_sync_sink* s);

/* Full sync from <base>/filelist.zip when the catalogue has no full list under 30 days old, else <base>/lastfiles.zip (the
 * newest files; added, never removed). At most daily. `arg` is an http(s) base or ignored; SELECTA_TURRAN_FILES replaces
 * the base (tests). 1 on success (also when fresh). */
int sel_turran_sync(const sel_host* host, const char* arg, int64_t now, sel_uhc_sync_stats* st);

#endif
