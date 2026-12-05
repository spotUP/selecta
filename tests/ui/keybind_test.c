/* T34: key bindings table (plugins/ui/text/keybind.c). Defaults, keys.conf
 * lines, unbind, rejected verbs with line numbers, key names. */
#include <selecta/uimodel/keybind.h>
#include <selecta/uimodel/keys.h>

#include <stdio.h>
#include <string.h>

static int g_fail;
#define CHECK(c)                                          \
    do {                                                  \
        if (!(c)) {                                       \
            printf("FAIL line %d: %s\n", __LINE__, #c);   \
            g_fail++;                                     \
        }                                                 \
    } while (0)

static const char* look(const txt_bindings* b, uint32_t code, uint32_t mods) {
    return txt_bindings_lookup(b, TXT_CTX_LIST, code, mods);
}

static int is(const char* got, const char* want) {
    return got != NULL && strcmp(got, want) == 0;
}

int main(void) {
    static txt_bindings b;
    uint32_t code, mods, bad = 0;
    char name[32];

    txt_bindings_default(&b);
    /* one row per key the M1.1 switch handled, plus ':' and Ctrl-P */
    CHECK(is(look(&b, 'k', 0), "VIEW_CURSOR -1"));
    CHECK(is(look(&b, 'j', 0), "VIEW_CURSOR +1"));
    CHECK(is(look(&b, TXT_KEY_UP, 0), "VIEW_CURSOR -1"));
    CHECK(is(look(&b, TXT_KEY_DOWN, 0), "VIEW_CURSOR +1"));
    CHECK(is(look(&b, 's', 0), "STOP"));
    CHECK(is(look(&b, 'n', 0), "NEXT"));
    CHECK(is(look(&b, 'p', 0), "PREV"));
    /* Left and Right page the list instead of seeking (seek with no song loaded failed) */
    CHECK(is(look(&b, TXT_KEY_LEFT, 0), "@page_up"));
    CHECK(is(look(&b, TXT_KEY_RIGHT, 0), "@page_down"));
    CHECK(is(look(&b, TXT_KEY_LEFT, TXT_MOD_ALT), "SEEK -5000"));
    CHECK(is(look(&b, TXT_KEY_RIGHT, TXT_MOD_ALT), "SEEK +5000"));
    CHECK(is(look(&b, 'b', TXT_MOD_ALT), "SEEK -5000"));
    CHECK(is(look(&b, 'f', TXT_MOD_ALT), "SEEK +5000"));
    /* the player context (pattern or viz panel up) seeks with plain arrows */
    CHECK(is(txt_bindings_lookup(&b, TXT_CTX_PLAYER, TXT_KEY_LEFT, 0), "SEEK -5000"));
    CHECK(is(txt_bindings_lookup(&b, TXT_CTX_PLAYER, TXT_KEY_RIGHT, 0), "SEEK +5000"));
    CHECK(is(txt_bindings_lookup(&b, TXT_CTX_PLAYER, TXT_KEY_UP, 0), "VOLUME +5"));
    CHECK(is(txt_bindings_lookup(&b, TXT_CTX_PLAYER, 27, 0), "@show_list"));
    CHECK(is(txt_bindings_lookup(&b, TXT_CTX_PLAYER, 'n', 0), "NEXT")); /* falls back to any context */
    CHECK(txt_bindings_lookup(&b, TXT_CTX_LIST, 27, 0) == NULL);
    {
        txt_bindings c;
        uint32_t cbad;
        char cname[24];
        txt_bindings_default(&c);
        CHECK(txt_bindings_load(&c, "list:Right NEXT\nunbind player:Left\nplayer:x PREV\nbogus:x PREV\n", &cbad) == 1);
        CHECK(cbad == 4);
        CHECK(is(txt_bindings_lookup(&c, TXT_CTX_LIST, TXT_KEY_RIGHT, 0), "NEXT"));
        CHECK(is(txt_bindings_lookup(&c, TXT_CTX_PLAYER, TXT_KEY_RIGHT, 0), "SEEK +5000"));
        CHECK(is(txt_bindings_lookup(&c, TXT_CTX_PLAYER, TXT_KEY_LEFT, 0), "@page_up")); /* the any-context row */
        CHECK(txt_bindings_lookup(&c, TXT_CTX_LIST, 'Z', 0) == NULL); /* x is the queue scope key since I1187; Z stays unbound */
        CHECK(txt_bindings_key_for(&c, "@show_list", cname, sizeof cname) != NULL && strcmp(cname, "player:Backspace") == 0);
    }
    CHECK(is(look(&b, 'a', 0), "@add_file"));
    CHECK(is(look(&b, 'd', 0), "@remove_entry"));
    CHECK(is(look(&b, 'i', 0), "@info"));
    CHECK(is(look(&b, 'q', 0), "@quit"));
    CHECK(is(look(&b, 13, 0), "VIEW_ACTIVATE"));
    CHECK(is(look(&b, ':', 0), "@command"));
    CHECK(is(look(&b, 'p', TXT_MOD_CTRL), "@palette"));
    CHECK(is(look(&b, 'v', 0), "@viz"));
    CHECK(is(look(&b, 'y', 0), "@next_style"));
    CHECK(is(look(&b, 't', 0), "@pattern"));
    CHECK(is(look(&b, 'o', 0), "@solo"));
    CHECK(is(look(&b, 'l', 0), "@library"));
    CHECK(is(look(&b, '.', 0), "PITCH +100"));
    CHECK(is(look(&b, ',', 0), "PITCH -100"));
    CHECK(is(look(&b, TXT_KEY_RIGHT, TXT_MOD_CTRL), "TEMPO +5"));
    CHECK(is(look(&b, TXT_KEY_LEFT, TXT_MOD_CTRL), "TEMPO -5"));
    CHECK(is(look(&b, 'V', 0), "@switch_view")); /* I1222i */
    CHECK(is(look(&b, 'x', 0), "@queue_scope")); /* I1187 */
    CHECK(is(look(&b, 'c', 0), "@lib_mode"));
    CHECK(look(&b, 'Z', 0) == NULL);

    /* a file line overrides or adds */
    CHECK(txt_bindings_load(&b, "# comment\n\nx QUEUE_SWAP 1 2\nn QUEUE_CLEAR\n", &bad) == 0);
    CHECK(is(look(&b, 'x', 0), "QUEUE_SWAP 1 2"));
    CHECK(is(look(&b, 'n', 0), "QUEUE_CLEAR"));

    /* unbind removes */
    CHECK(txt_bindings_load(&b, "unbind n\nunbind Left\n", &bad) == 0);
    CHECK(look(&b, 'n', 0) == NULL);
    CHECK(look(&b, TXT_KEY_LEFT, 0) == NULL);

    /* a verb not in COMMANDS is rejected with its line number; others still apply */
    bad = 0;
    CHECK(txt_bindings_load(&b, "y NEXT\nz NO_SUCH_VERB 1\nw PREV\n", &bad) == 1);
    CHECK(bad == 2);
    CHECK(look(&b, 'z', 0) == NULL);
    CHECK(is(look(&b, 'y', 0), "NEXT"));
    CHECK(is(look(&b, 'w', 0), "PREV"));
    bad = 0;
    CHECK(txt_bindings_load(&b, "y @no_such_action\n", &bad) == 1 && bad == 1);
    CHECK(txt_bindings_load(&b, "NotAKeyName NEXT\n", &bad) == 1);

    /* key names */
    CHECK(txt_key_parse("F1", &code, &mods) && code == TXT_KEY_F1 && mods == 0);
    CHECK(txt_key_parse("F12", &code, &mods) && code == TXT_KEY_F1 + 11u);
    CHECK(txt_key_parse("C-a", &code, &mods) && code == 'a' && mods == TXT_MOD_CTRL);
    CHECK(txt_key_parse("M-x", &code, &mods) && code == 'x' && mods == TXT_MOD_ALT);
    CHECK(txt_key_parse("Space", &code, &mods) && code == ' ');
    CHECK(txt_key_parse("Tab", &code, &mods) && code == 9);
    CHECK(txt_key_parse("Enter", &code, &mods) && code == 13);
    CHECK(txt_key_parse("Backspace", &code, &mods) && code == 127);
    CHECK(!txt_key_parse("F13", &code, &mods));
    CHECK(!txt_key_parse("", &code, &mods));
    CHECK(txt_key_name('a', TXT_MOD_CTRL, name, sizeof name) && strcmp(name, "C-a") == 0);
    CHECK(txt_key_name(TXT_KEY_F1 + 2u, 0, name, sizeof name) && strcmp(name, "F3") == 0);
    /* I218b: S- names Shift; an unbound Shift+key acts as the plain key, a bound one wins */
    CHECK(txt_key_parse("S-Up", &code, &mods) && code == TXT_KEY_UP && mods == TXT_MOD_SHIFT);
    CHECK(txt_key_parse("C-S-F2", &code, &mods) && code == TXT_KEY_F1 + 1u && mods == (TXT_MOD_CTRL | TXT_MOD_SHIFT));
    CHECK(txt_key_name(TXT_KEY_DOWN, TXT_MOD_SHIFT, name, sizeof name) && strcmp(name, "S-Down") == 0);
    CHECK(is(look(&b, TXT_KEY_UP, TXT_MOD_SHIFT), "VIEW_CURSOR -1"));
    CHECK(is(txt_bindings_lookup(&b, TXT_CTX_PLAYER, TXT_KEY_UP, TXT_MOD_SHIFT), "VOLUME +5"));
    /* I285o7: Shift+Left is bound (Previous Chapter), so the bound row wins over plain Left's seek */
    CHECK(is(txt_bindings_lookup(&b, TXT_CTX_PLAYER, TXT_KEY_LEFT, TXT_MOD_SHIFT), "CHAPTER_PREV"));
    CHECK(look(&b, TXT_KEY_F1, TXT_MOD_SHIFT) == NULL);
    {
        static txt_bindings sb;
        uint32_t sbad = 0;
        txt_bindings_default(&sb);
        CHECK(txt_bindings_load(&sb, "S-Down NEXT\n", &sbad) == 0);
        CHECK(is(txt_bindings_lookup(&sb, TXT_CTX_LIST, TXT_KEY_DOWN, TXT_MOD_SHIFT), "NEXT"));
        CHECK(is(txt_bindings_lookup(&sb, TXT_CTX_LIST, TXT_KEY_DOWN, 0), "VIEW_CURSOR +1"));
    }
    CHECK(txt_bindings_load(&b, "F5 NEXT\nM-x PREV\nC-a STOP\n", &bad) == 0);
    CHECK(is(look(&b, TXT_KEY_F1 + 4u, 0), "NEXT"));
    CHECK(is(look(&b, 'x', TXT_MOD_ALT), "PREV"));
    CHECK(is(look(&b, 'a', TXT_MOD_CTRL), "STOP"));

    /* reverse lookup for the palette */
    txt_bindings_default(&b);
    CHECK(txt_bindings_key_for(&b, "NEXT", name, sizeof name) != NULL && strcmp(name, "n") == 0);
    CHECK(txt_bindings_key_for(&b, "NO_BINDING_FOR_THIS", name, sizeof name) == NULL);

    /* Amiga raw keys shared by the desktop and MUI front ends */
    CHECK(txt_key_from_amiga_raw(0x4C) == TXT_KEY_UP && txt_key_from_amiga_raw(0x71) == TXT_KEY_END);
    CHECK(txt_key_from_amiga_raw(0x44) == 13u && txt_key_from_amiga_raw(0x42) == 9u);
    CHECK(txt_key_from_amiga_raw(0x50) == TXT_KEY_F1 && txt_key_from_amiga_raw(0x6F) == TXT_KEY_F1 + 11u);
    CHECK(txt_key_from_amiga_raw(0x45) == 27u); /* Esc: the MUI popup field close (I1360) relies on it */
    CHECK(txt_key_from_amiga_raw(0x20) == 0u);
    CHECK(txt_mods_from_amiga_qual(0x0002u) == TXT_MOD_SHIFT && txt_mods_from_amiga_qual(0x0008u) == TXT_MOD_CTRL);
    CHECK(txt_mods_from_amiga_qual(0x0020u | 0x0001u) == (TXT_MOD_ALT | TXT_MOD_SHIFT));

    printf("keybind_test failures=%d\n", g_fail);
    return g_fail != 0;
}
