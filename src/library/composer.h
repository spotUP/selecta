/* Composer name normalisation (plan 2026-10-25-m3-library.md I182, T85; design doc 6/9 "author normalisation via
 * DEViLBOX songdb"). ONE function turns every spelling of a composer into a canonical key: the composer query, the
 * stored song_composers rows and the composer page header all go through it, so a display and a query never
 * disagree.
 *
 * Steps: drop "(handle)" groups, turn "Last, First" into "First Last", fold case and punctuation to single spaces,
 * There is no built-in handle table: a handle and a real name merge only when DEViLBOX songdb data links them
 * (I182a; the songdb reply shape for aliases is not yet known). Only ASCII is case-folded; bytes
 * >= 0x80 pass through unchanged (UTF-8 names compare byte-exact). */
#ifndef SELECTA_LIBRARY_COMPOSER_H
#define SELECTA_LIBRARY_COMPOSER_H

#include <stddef.h>
#include <stdint.h>
#include <selecta/engine.h> /* SEL_COMPOSER_MAX (I488): one public definition */

/* I353: songs with no song_composers row form one group, listed last. Its key is a canon that sel_composer_canon can never
 * produce (it drops "(handle)" groups and folds punctuation), so no real composer collides with it. */
#define SEL_COMPOSER_UNKNOWN_CANON "(unknown)"
#define SEL_COMPOSER_UNKNOWN_DISPLAY "Unknown composer"

/* Canonical key of `name` (lowercase words joined by one space). Returns 1 when non-empty. */
int sel_composer_canon(const char* name, char* out, size_t cap);

/* Display name for `name`: the cleaned spelling with all-caps words capitalised. Same canon <=> same display after this call on the canonical entry. Returns 1 when non-empty. */
int sel_composer_display(const char* name, char* out, size_t cap);
/* 8C4F: the person key of an artist or composer name: the sel_composer_canon words sorted, so "Allister Brimble",
 * "Brimble, Allister" and "brimble_allister" are one person ("allister brimble"). Returns 1 when non-empty. */
int sel_person_key(const char* name, char* out, size_t cap);
/* ARTIST-ONLINE-SONGS-8C4F: 1 when the artist credit `credit` names person key `key` (a sel_person_key result): the whole credit
 * folds to it, or one comma-separated part does. Online sources write co-credits as "Mortimer Twang,Ganja" (amp) or "A, B & C"
 * (catrave "A, B, C"); such a song belongs on every named person's page. One comma followed by a space is "Last, First" (the
 * clean() swap), so "Brimble, Allister" stays Allister Brimble only. Empty key never matches. */
int sel_person_credited(const char* credit, const char* key);

/* I1443: the credit of a SID file from the header's author and released fields (the player reports them as SEL_META_AUTHOR and
 * SEL_META_RELEASE, format label "SID..."). artist = the author when it names someone, else (empty or "<?>") the releasing group;
 * *year = the leading 4 digits of released (0 when absent or "198?"); group = the rest of released, trimmed ("1988 Fairlight" ->
 * 1988, "Fairlight"). Returns 0 and writes nothing when `format` is not a SID label. */
int sel_sid_credit(const char* format, const char* author, const char* released, char* artist, size_t acap, char* group, size_t gcap,
                   int32_t* year);

/* COVER-FUZZY-8C4F: album and artist names for the online cover lookups (art_scrape.c). Every source's query and name check goes
 * through these two, so a query and its match never disagree.
 * sel_title_clean: the query form. Drops "(...)" and "[...]" groups ("(Remastered)", "[Deluxe Edition]"), a " - " tail that names an
 * edition ("- Remastered 2011") and a "feat." / "ft." / "featuring" tail; collapses whitespace. Accents and case are kept (the
 * services fold them). The cleaned text is empty only when the name is; a name that is all groups stays as it was. Returns 1 when non-empty. */
int sel_title_clean(const char* name, char* out, size_t cap);

/* sel_title_canon: the match key. sel_title_clean, then Latin-1 letters folded to ASCII ("Oxyg\xc3\xa8ne" -> "oxygene"), "&" read as "and",
 * case and punctuation folded like sel_composer_canon, a leading "the" dropped. Returns 1 when non-empty. */
int sel_title_canon(const char* name, char* out, size_t cap);

/* 1 when the words of key `want` appear as whole, adjacent words of key `have` (both sel_title_canon keys). Empty want never matches. */
int sel_title_words_in(const char* have, const char* want);

#endif
