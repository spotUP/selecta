/* One row kind of the Your Library list (design doc 2026-10-29-desktop-library-architecture.md section 2, I678a). Public so the
 * library store, the engine and the UI model agree on the numbers without including each other. A kind mask has bit
 * (1u << kind) set for every kind wanted. */
#ifndef SELECTA_LIBRARY_ITEM_H
#define SELECTA_LIBRARY_ITEM_H

enum {
    SEL_LIB_ITEM_LIKED = 0,  /* pinned: Liked Songs */
    SEL_LIB_ITEM_RECENT = 1, /* pinned: Recently Played */
    SEL_LIB_ITEM_LOCAL = 2,  /* pinned: Local Files */
    SEL_LIB_ITEM_PLAYLIST = 3,
    SEL_LIB_ITEM_ALBUM = 4,
    SEL_LIB_ITEM_ARTIST = 5,
    SEL_LIB_ITEM_COMPOSER = 6,
    SEL_LIB_ITEM_SOURCE = 7,
    SEL_LIB_ITEM_FORMAT = 8, /* I1394: one song format of the whole library (key and name = songs.format, songs = its count) */
    SEL_LIB_ITEM_RADIO = 9,  /* RADIO-CHIP-D4F7: a mask bit only, no row kind; lists the radio lists as playlist and source rows */
    SEL_LIB_ITEM_GENRE = 10, /* I1392d: one genre of the whole library (key and name = songs.genre, songs = its count); not in ALL */
    SEL_LIB_ITEM_KINDS = 11
};
#define SEL_LIB_ITEM_BIT(kind) (1u << (kind))
/* The kinds the All chip lists. I1394: Formats is left out (a long list of format rows would bury the playlists); only its own
 * chip asks for it. SEL_LIB_ITEM_EVERY is every kind the library call can list. */
#define SEL_LIB_ITEM_ALL ((1u << SEL_LIB_ITEM_FORMAT) - 1u)
#define SEL_LIB_ITEM_EVERY ((1u << SEL_LIB_ITEM_KINDS) - 1u)
#define SEL_LIB_ITEM_PINNED_MASK \
    (SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_LIKED) | SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_RECENT) | SEL_LIB_ITEM_BIT(SEL_LIB_ITEM_LOCAL))

/* The lists of a collection page (design doc 2026-10-29-desktop-library-architecture.md section 8), shared by the library and the engine. */
enum {
    SEL_COLL_SONGS = 0, /* the songs in page order: song key, name, artist, album, plays (an album in scan order, an artist or composer by plays; Liked Songs newest like first, Recently Played newest play first with the last play time in the number column, Local Files and a source in scan order) */
    SEL_COLL_ALBUMS,    /* artist page "Albums": album id, name, artist, year, songs (newest first) */
    SEL_COLL_APPEARS,   /* artist page "Appears On": albums of other artists that hold a song by the artist */
    SEL_COLL_MORE,      /* album page "More by": the other albums of the album's artist */
    SEL_COLL_SPELLINGS, /* composer page "Spellings": display, "", "", 0, songs written under that spelling */
    SEL_COLL_HEAD,      /* album page header: the album's own row (id, name, artist, year, songs) */
    SEL_COLL_DRILL      /* I790: one level of a source page (SEL_DRILL_*), key = source US level US a US b; row: name, count, size ('' unknown), "", "" for a group level, song key, name, artist, album, 0 for a song level; windowed by op.at (skip) and op.after (limit) */
};

/* The levels of a source page drill (design doc 2026-10-22-architecture-design.md section 9b). */
enum {
    SEL_DRILL_FORMATS = 0, /* every format of the source: name, songs, SUM(size) */
    SEL_DRILL_FORMAT_ARTISTS, /* artists of format a */
    SEL_DRILL_FORMAT_SONGS,   /* songs of artist b in format a */
    SEL_DRILL_ARTISTS,        /* every artist of the source, A-Z */
    SEL_DRILL_ARTIST_SONGS,   /* songs of artist a */
    SEL_DRILL_NEW,            /* source_new: day, songs added that day, newest day first */
    SEL_DRILL_FORMAT_SAMPLE,  /* one song path of format a (the Platforms fold resolves its family from it) */
    SEL_DRILL_ARTIST_COUNT,   /* I1244: one row, count = distinct non-empty artists of the source (the root page's Artists value) */
    /* I1521a (design 2026-11-25-i1521-source-browse sections 3-5). Source "*" + comma list ("*modland,hvsc") = every listed
     * source at once (All sources). */
    SEL_DRILL_YEARS,          /* years with songs, newest first: year, songs, SUM(size) */
    SEL_DRILL_YEAR_ARTISTS,   /* artists of year a */
    SEL_DRILL_YEAR_SONGS,     /* songs of artist b in year a */
    SEL_DRILL_GROUPS,         /* groups (songs.publisher), A-Z */
    SEL_DRILL_GROUP_SONGS,    /* songs of group a */
    SEL_DRILL_ALBUMS,         /* albums, A-Z */
    SEL_DRILL_ALBUM_SONGS,    /* songs of album a */
    SEL_DRILL_LETTERS,        /* first letters of the artists ("#" = not A-Z, first), count = songs */
    SEL_DRILL_LETTER_ARTISTS, /* artists starting with letter a (either case; "#" = not A-Z) */
    SEL_DRILL_CHIPS,          /* sound chips (SID 6581/8580, VGM chips) */
    SEL_DRILL_CHIP_ARTISTS,   /* artists of chip a */
    SEL_DRILL_CHIP_SONGS,     /* songs of artist b on chip a */
    SEL_DRILL_FACETS          /* root page: rows "years", "groups", "albums", "chips" with their distinct value count (0 = hide the entry) */
};

/* One row of the list. `key` is the stable id a click routes on (playlist id, album id, artist name, composer canon, source id,
 * or the pinned key). `sub` is raw subtitle data (album artist); the display text is built by sel_uim_library_item_subtitle. */
typedef struct sel_library_item {
    unsigned kind;
    char key[96];
    char name[96];
    char sub[96];
    unsigned songs;
    unsigned added;
    unsigned last_played;
    unsigned opened; /* I678c: epoch seconds the item was last opened (opened table), 0 never */
    unsigned art_id;
    int pinned;
    char format[16]; /* I691c: majority format of the songs inside (representative extension), "" none */
} sel_library_item;

#endif
