/* I182a: golden cases for the composer canonical key and display name (src/library/composer.c). The composer query,
 * the stored song_composers rows and the composer page header all go through these two functions. */
#include "composer.h"

#include <stdio.h>
#include <string.h>

static int g_fail;

static void canon_is(int line, const char* name, const char* want) {
    char out[SEL_COMPOSER_MAX];
    int r = sel_composer_canon(name, out, sizeof out);

    if (strcmp(out, want) != 0 || r != (want[0] != '\0')) {
        printf("FAIL line %d: canon('%s') = '%s' (r=%d), want '%s'\n", line, name ? name : "(null)", out, r, want);
        g_fail++;
    }
}

/* 8C4F: the person key folds artist spellings of one person */
static void person_is(int line, const char* name, const char* want) {
    char out[SEL_COMPOSER_MAX];
    int r = sel_person_key(name, out, sizeof out);

    if (strcmp(out, want) != 0 || r != (want[0] != '\0')) {
        printf("FAIL line %d: person('%s') = '%s' (r=%d), want '%s'\n", line, name ? name : "(null)", out, r, want);
        g_fail++;
    }
}

static void display_is(int line, const char* name, const char* want) {
    char out[SEL_COMPOSER_MAX];
    int r = sel_composer_display(name, out, sizeof out);

    if (strcmp(out, want) != 0 || r != (want[0] != '\0')) {
        printf("FAIL line %d: display('%s') = '%s' (r=%d), want '%s'\n", line, name ? name : "(null)", out, r, want);
        g_fail++;
    }
}

#define CANON(n, w) canon_is(__LINE__, n, w)
#define DISPLAY(n, w) display_is(__LINE__, n, w)

int main(void) {
    static const char* const same[] = {"Rob Hubbard", "Hubbard, Rob", "  ROB   HUBBARD ", "rob.hubbard",
                                       "Rob Hubbard (RH)", "Hubbard,Rob", "rob\thubbard"};
    size_t i;

    for (i = 0; i < sizeof same / sizeof same[0]; i++) CANON(same[i], "rob hubbard");
    CANON("Jeroen Tel (JT)", "jeroen tel");
    CANON("(Luca Pirovano) Lizardking", "lizardking");
    CANON("Laxity/Vibrants", "laxity vibrants");
    CANON("4-Mat", "4 mat");
    CANON("a, b, c", "a b c");                 /* two commas: no swap */
    CANON("J\xc3\xb6rg Stra\xc3\x9f", "j\xc3\xb6rg stra\xc3\x9f"); /* UTF-8 bytes pass through, ASCII folds */
    CANON("\xc3\x96RJAN", "\xc3\xb6rjan");     /* I182b: Latin-1 capitals fold in UTF-8 */
    CANON("\xc3\x85SA \xc3\x84NG", "\xc3\xa5sa \xc3\xa4ng");
    CANON("\xc3\xb6rjan", "\xc3\xb6rjan");     /* lowercase stays */
    CANON("A\xc3\x97" "B", "a\xc3\x97" "b");    /* U+00D7 multiplication sign is not a letter pair */
    CANON("\xc3\x96 \xc3\xb6", "\xc3\xb6 \xc3\xb6");
    CANON("", "");
    CANON("(handle)", "");
    CANON(" -- ", "");
    CANON(NULL, "");

    /* A short output buffer truncates on a word boundary without a trailing space. */
    {
        char out[5];

        sel_composer_canon("Rob Hubbard", out, sizeof out);
        if (strcmp(out, "rob") != 0) {
            printf("FAIL line %d: canon cap 5 = '%s', want 'rob'\n", __LINE__, out);
            g_fail++;
        }
    }

    DISPLAY("LILJEDAHL, ANDERS", "Anders Liljedahl");
    DISPLAY("Rob HUBBARD (RH)", "Rob Hubbard");
    DISPLAY("JT", "JT");                       /* fewer than four letters stay as written */
    DISPLAY("  Jeroen   Tel ", "Jeroen Tel");
    DISPLAY("", "");
    DISPLAY(NULL, "");

    /* The display of a name has the same canonical key as the name. */
    {
        static const char* const names[] = {"LILJEDAHL, ANDERS", "Rob HUBBARD (RH)", "4-Mat", "Hubbard,Rob"};

        for (i = 0; i < sizeof names / sizeof names[0]; i++) {
            char d[SEL_COMPOSER_MAX], a[SEL_COMPOSER_MAX], b[SEL_COMPOSER_MAX];

            sel_composer_display(names[i], d, sizeof d);
            sel_composer_canon(names[i], a, sizeof a);
            sel_composer_canon(d, b, sizeof b);
            if (strcmp(a, b) != 0) {
                printf("FAIL line %d: canon('%s') = '%s' but canon(display) = '%s'\n", __LINE__, names[i], a, b);
                g_fail++;
            }
        }
    }
    /* I1443: a SID header's author/released fields -> artist, year, group (the playsid player reports them as AUTHOR and RELEASE) */
    {
        static const struct {
            const char *format, *author, *released, *artist, *group;
            int32_t year;
        } sc[] = {
            {"SID", "<?>", "1988 Fairlight", "Fairlight", "Fairlight", 1988},
            {"SID 2SID", "Rob Hubbard", "1985 Gremlin Graphics", "Rob Hubbard", "Gremlin Graphics", 1985},
            {"SID", "", "198? Censor Design ", "Censor Design", "Censor Design", 0},
            {"SID", "<?>", "1990", "", "", 1990},
        };
        char artist[64], group[64];
        int32_t year;

        for (i = 0; i < sizeof sc / sizeof sc[0]; i++) {
            int r = sel_sid_credit(sc[i].format, sc[i].author, sc[i].released, artist, sizeof artist, group, sizeof group, &year);
            if (!r || strcmp(artist, sc[i].artist) != 0 || strcmp(group, sc[i].group) != 0 || year != sc[i].year) {
                printf("FAIL line %d: sid credit %zu = '%s' '%s' %d\n", __LINE__, i, artist, group, (int)year);
                g_fail++;
            }
        }
        if (sel_sid_credit("MOD", "x", "1988 y", artist, sizeof artist, group, sizeof group, &year)) {
            printf("FAIL line %d: sid credit accepted a non-SID format\n", __LINE__);
            g_fail++;
        }
    }
    /* COVER-FUZZY-8C4F: album and artist match keys for the cover lookups. */
    {
        static const struct { const char* in; const char* clean; const char* canon; } tc[] = {
            {"Oxyg\xc3\xa8ne", "Oxyg\xc3\xa8ne", "oxygene"},
            {"Abbey Road (Remastered)", "Abbey Road", "abbey road"},
            {"The Dark Side of the Moon [2011 Remaster]", "The Dark Side of the Moon", "dark side of the moon"},
            {"Fever - Remastered 2011", "Fever", "fever"},
            {"Live - At Leeds", "Live - At Leeds", "live at leeds"},
            {"Daft Punk feat. Pharrell Williams", "Daft Punk", "daft punk"},
            {"Simon & Garfunkel", "Simon & Garfunkel", "simon and garfunkel"},
            {"Guns N' Roses", "Guns N' Roses", "guns n roses"},
            {"\xc3\x81g\xc3\xa6tis byrjun", "\xc3\x81g\xc3\xa6tis byrjun", "agaetis byrjun"},
            {"Mot\xc3\xb6rhead", "Mot\xc3\xb6rhead", "motorhead"},
            {"(Untitled)", "(Untitled)", "untitled"},
            {"AC/DC", "AC/DC", "ac dc"},
        };
        char a[512], b[512];

        for (i = 0; i < sizeof tc / sizeof tc[0]; i++) {
            sel_title_clean(tc[i].in, a, sizeof a);
            sel_title_canon(tc[i].in, b, sizeof b);
            if (strcmp(a, tc[i].clean) != 0 || strcmp(b, tc[i].canon) != 0) {
                printf("FAIL line %d: title '%s' clean '%s' canon '%s', want '%s' '%s'\n", __LINE__, tc[i].in, a, b, tc[i].clean, tc[i].canon);
                g_fail++;
            }
        }
        if (!sel_title_words_in("dark side of the moon", "dark side of the moon") || !sel_title_words_in("best of air", "air") ||
            sel_title_words_in("airbag", "air") || sel_title_words_in("x", "")) {
            printf("FAIL line %d: sel_title_words_in\n", __LINE__);
            g_fail++;
        }
    }
    person_is(__LINE__, "allister brimble", "allister brimble");
    person_is(__LINE__, "Allister Brimble", "allister brimble");
    person_is(__LINE__, "allister, brimble", "allister brimble");
    person_is(__LINE__, "Brimble, Allister", "allister brimble");
    person_is(__LINE__, "brimble_allister", "allister brimble");
    person_is(__LINE__, "Allister Brimble (AB)", "allister brimble");
    person_is(__LINE__, "Jeroen Tel", "jeroen tel");
    person_is(__LINE__, "", "");
    person_is(__LINE__, NULL, "");
    person_is(__LINE__, "?!", "");
    {
        char small[8]; /* a word that does not fit is dropped whole, never cut */
        if (sel_person_key("Brimble Ab", small, sizeof small) != 1 || strcmp(small, "ab") != 0) {
            printf("FAIL line %d: person key into a small buffer = '%s'\n", __LINE__, small);
            g_fail++;
        }
    }
    if (g_fail == 0) printf("composer_ok\n");
    return g_fail != 0;
}
