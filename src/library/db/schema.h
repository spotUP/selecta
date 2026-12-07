/* Schema v1 and migrations (plan Phase 1, I146). */
#ifndef SELECTA_LIBRARY_SCHEMA_H
#define SELECTA_LIBRARY_SCHEMA_H

#include <selecta/host.h>
#include <sqlite3.h>

/* PRAGMA user_version, or -1 on error. */
int sel_schema_version(sqlite3* db);

/* Deletes the albums row (and its artwork) for album ?1, artist ?2 when no song is left in it (a retag moved the last one away). */
extern const char SEL_SQL_ALBUM_DROP[];
/* Fills the person key (sel_person) of new artist_spellings and composers rows, which the songs triggers leave NULL so a connection
 * without sel_person can still write songs; the artist_spellings triggers then fold them into artist_items. Run before a person read. */
extern const char SEL_SQL_SETTLE_PERSONS[];
/* Applies every missing migration; 1 on success, 0 on failure or a DB newer than this build. A failure is logged through
 * host->log (stderr when host or its log is NULL) with the failing version and sqlite3_errmsg (I787a). */
int sel_schema_migrate(sqlite3* db, const sel_host* host);

/* The migration chain alone, also on a user_version 0 database (reference for the schema_final invariant test). */
int sel_schema_migrate_chain(sqlite3* db, const sel_host* host);

#endif
