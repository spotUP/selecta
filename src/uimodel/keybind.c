/* Key bindings of the text UI, plan M1.2 phase 5 (row I76). */
#include <selecta/uimodel/keybind.h>

#include <selecta/uimodel/keys.h>

#include <selecta/protocol.h>
#include <selecta/uimodel.h>

#include <stdio.h>
#include <string.h>

static const char* const k_actions[] = {
    "quit",       "info",       "command",      "palette",       "help",         "add_file",
    "remove_entry", "play_pause", "next_style",   "next_group",    "back",         "switch_view",   "focus_region",
    "subsong_prev", "subsong_next", "page_up",    "page_down",    "mark",       "like",       "add_playlist",
    "library",    "search",       "show_list",    "folders",     "home",
    "stats",      "c64_sid",    "sources",    "stream",    "forward",    "lib_mode",   "queue_scope", "settings", "account", "jam",
    "viz",        "pattern",    "solo",         "voice1",        "voice2",       "voice3",
    "voice4",     "voice5",     "voice6",       "voice7",        "voice8",       "voice9",
};

int txt_action_known(const char* name) {
    size_t i;
    for (i = 0; i < sizeof k_actions / sizeof k_actions[0]; i++) {
        if (strcmp(k_actions[i], name) == 0) {
            return 1;
        }
    }
    return 0;
}

static const struct {
    const char* name;
    uint32_t code;
} k_names[] = {
    {"Space", ' '},          {"Tab", 9},
    {"Enter", 13},           {"Escape", 27},
    {"Backspace", 127},      {"Up", TXT_KEY_UP},
    {"Down", TXT_KEY_DOWN},  {"Left", TXT_KEY_LEFT},
    {"Right", TXT_KEY_RIGHT}, {"Home", TXT_KEY_HOME},
    {"End", TXT_KEY_END},    {"PageUp", TXT_KEY_PAGE_UP},
    {"PageDown", TXT_KEY_PAGE_DOWN}, {"Insert", TXT_KEY_INSERT},
    {"Delete", TXT_KEY_DELETE},
};

int txt_key_parse(const char* name, uint32_t* code, uint32_t* mods) {
    size_t i;
    *mods = 0;
    for (;;) {
        if (strncmp(name, "C-", 2) == 0 && name[2] != '\0') {
            *mods |= TXT_MOD_CTRL;
            name += 2;
        } else if (strncmp(name, "M-", 2) == 0 && name[2] != '\0') {
            *mods |= TXT_MOD_ALT;
            name += 2;
        } else if (strncmp(name, "S-", 2) == 0 && name[2] != '\0') {
            *mods |= TXT_MOD_SHIFT;
            name += 2;
        } else {
            break;
        }
    }
    if (name[0] == '\0') {
        return 0;
    }
    for (i = 0; i < sizeof k_names / sizeof k_names[0]; i++) {
        if (strcmp(k_names[i].name, name) == 0) {
            *code = k_names[i].code;
            return 1;
        }
    }
    if (name[0] == 'F' && name[1] >= '1' && name[1] <= '9') {
        unsigned n = 0;
        const char* p = name + 1;
        while (*p >= '0' && *p <= '9' && n < 100u) {
            n = n * 10u + (unsigned)(*p++ - '0');
        }
        if (*p == '\0' && n >= 1u && n <= 12u) {
            *code = TXT_KEY_F1 + n - 1u;
            return 1;
        }
        return 0; /* "F13", "F1x": not a key name */
    }
    if (name[1] == '\0' && (unsigned char)name[0] >= 0x21 && (unsigned char)name[0] < 0x7F) {
        *code = (unsigned char)name[0];
        return 1;
    }
    return 0;
}

static const char* const k_ctx_prefix[] = {"", "list:", "player:", "page:"};

int txt_key_parse_ctx(const char* name, uint32_t* ctx, uint32_t* code, uint32_t* mods) {
    uint32_t c;
    *ctx = TXT_CTX_ANY;
    for (c = TXT_CTX_LIST; c <= TXT_CTX_PAGE; c++) {
        size_t n = strlen(k_ctx_prefix[c]);
        if (strncmp(name, k_ctx_prefix[c], n) == 0) {
            *ctx = c;
            name += n;
            break;
        }
    }
    return txt_key_parse(name, code, mods);
}

int txt_key_name(uint32_t code, uint32_t mods, char* out, size_t cap) {
    char base[16];
    size_t i;
    int n;
    base[0] = '\0';
    for (i = 0; i < sizeof k_names / sizeof k_names[0]; i++) {
        if (k_names[i].code == code) {
            snprintf(base, sizeof base, "%s", k_names[i].name);
        }
    }
    if (base[0] == '\0' && code >= TXT_KEY_F1 && code < TXT_KEY_F1 + 12u) {
        snprintf(base, sizeof base, "F%u", (unsigned)(code - TXT_KEY_F1 + 1u));
    }
    if (base[0] == '\0' && code > 0x20u && code < 0x7Fu) {
        snprintf(base, sizeof base, "%c", (char)code);
    }
    if (base[0] == '\0') {
        return 0;
    }
    n = snprintf(out, cap, "%s%s%s%s", (mods & TXT_MOD_CTRL) ? "C-" : "", (mods & TXT_MOD_ALT) ? "M-" : "",
                 (mods & TXT_MOD_SHIFT) ? "S-" : "", base);
    return n > 0 && (size_t)n < cap;
}

static const struct {
    const char* key;
    const char* action;
} k_defaults[] = {
    {"k", "VIEW_CURSOR -1"},   {"j", "VIEW_CURSOR +1"},
    {"Up", "VIEW_CURSOR -1"},  {"Down", "VIEW_CURSOR +1"},
    {"PageUp", "@page_up"},    {"PageDown", "@page_down"},
    {"Home", "VIEW_CURSOR top"}, {"End", "VIEW_CURSOR bottom"},
    {"Enter", "VIEW_ACTIVATE"}, {"y", "@next_style"},
    {"g", "@next_group"},      {"Backspace", "@back"},
    {"Tab", "@focus_region"}, {"V", "@switch_view"},   {"Space", "@play_pause"},
    {"s", "STOP"},             {"n", "NEXT"},
    {"p", "PREV"},             {"Left", "@page_up"},
    {"Right", "@page_down"},   {"[", "@subsong_prev"},
    {"]", "@subsong_next"},    {"+", "VOLUME +5"},
    {"=", "VOLUME +5"},        {"-", "VOLUME -5"},
    {"a", "@add_file"},        {"d", "@remove_entry"},
    {"i", "@info"},            {"q", "@quit"},
    {":", "@command"},         {"C-p", "@palette"},
    {"?", "@help"},            {"u", "UNDO"},
    {"C-r", "REDO"},           {"m", "@mark"},
    /* M1.3 I101. No default needs Shift: comma and period move pitch a semitone, Ctrl+arrows
       move tempo, stereo width lives in the palette and command line only. */
    {"v", "@viz"},             {"t", "@pattern"},
    {"1", "@voice1"},          {"2", "@voice2"},
    {"3", "@voice3"},          {"4", "@voice4"},
    {"5", "@voice5"},          {"6", "@voice6"},
    {"7", "@voice7"},          {"8", "@voice8"},
    {"9", "@voice9"},          {"0", "SOLO 0"},
    {"o", "@solo"},            {".", "PITCH +100"},
    {",", "PITCH -100"},       {"C-Right", "TEMPO +5"},
    {"C-Left", "TEMPO -5"},
    /* I1205: a terminal sends Ctrl-8 as 0x7F (Backspace), so the shared table's C-8 never arrives; Ctrl-V does. */
    {"C-v", "PREF_SET ui.desktop.viz viz_sidregs"},
    {"l", "@library"},          {"/", "@search"},
    {"f", "@folders"},         {"b", "@stats"},
    {"H", "@home"},          {"c", "@lib_mode"},
    {"x", "@queue_scope"},    {"S", "@settings"},   {"A", "@account"}, /* I1469t: Log In, Create Account, Log Out */
    {"e", "@artist_page"},   {"r", "@album_page"},
    {"w", "@menu"},         {"C", "@c64_sid"},   {"O", "@sources"},   {"B", "@stream"},
    {"L", "@like"},         {"P", "@add_playlist"}, /* I1542: the song row actions; Enter Play, a Add to Queue, w More Options */
    {"J", "@jam"}, /* I1544e: Start Jam / the Jam panel */
    {"M-l", "FILTER_LED toggle"},
    /* Context rows. Left and Right page a list and seek when the pattern or viz panel fills the
       main pane; Alt+arrows seek everywhere. Terminal.app sends Option+Left and Option+Right as
       ESC b and ESC f, so the readline word keys seek too. With a panel up the list is hidden,
       so the list keys drive the song instead of a cursor nobody sees. */
    {"M-Left", "SEEK -5000"},  {"M-Right", "SEEK +5000"},
    {"M-b", "SEEK -5000"},     {"M-f", "SEEK +5000"},
    {"player:Left", "SEEK -5000"}, {"player:Right", "SEEK +5000"},
    {"player:Up", "VOLUME +5"},  {"player:Down", "VOLUME -5"},
    {"player:PageUp", "@subsong_prev"}, {"player:PageDown", "@subsong_next"},
    {"player:Home", "SEEK 0"},   {"player:Enter", "@play_pause"},
    {"player:Backspace", "@show_list"}, {"player:Escape", "@show_list"},
    /* I1191: the Now Playing (N) and Song Information (I) pages. On Song Information w marks the song as sounding
       wrong, x skips it, e edits the note and Enter saves it, as the desktop buttons do. */
    {"I", "@songinfo"},        {"N", "@nowplaying"},
    {"page:Escape", "@page_close"}, {"page:Backspace", "@page_close"},
    {"page:w", "@si_wrong"},   {"page:x", "@si_skip"},
    {"page:e", "@si_edit"},    {"page:Enter", "@si_save"},
    /* I774n R10: n shows the Found In names; f c p search the song's Format, Channels, Publisher (query terms format: channels: publisher:) */
    {"page:n", "@si_names"},   {"page:f", "@si_format"},
    {"page:c", "@si_channels"}, {"page:p", "@si_publisher"},
    /* I774s: line and page scrolling of the song info page */
    {"page:Up", "@si_sup"},    {"page:Down", "@si_sdown"},
    {"page:PageUp", "@si_spgup"}, {"page:PageDown", "@si_spgdn"},
    {"page:Home", "@si_stop"}, {"page:End", "@si_send"},
};

static int find(const txt_bindings* b, uint32_t ctx, uint32_t code, uint32_t mods) {
    uint32_t i;
    for (i = 0; i < b->count; i++) {
        if (b->rows[i].ctx == ctx && b->rows[i].code == code && b->rows[i].mods == mods) {
            return (int)i;
        }
    }
    return -1;
}

static int set(txt_bindings* b, uint32_t ctx, uint32_t code, uint32_t mods, const char* action) {
    int at = find(b, ctx, code, mods);
    if (strlen(action) >= TXT_BIND_ACTION) {
        return 0;
    }
    if (at < 0) {
        if (b->count >= TXT_BIND_MAX) {
            return 0;
        }
        at = (int)b->count++;
        b->rows[at].ctx = ctx;
        b->rows[at].code = code;
        b->rows[at].mods = mods;
    }
    strcpy(b->rows[at].action, action);
    return 1;
}

static void unset(txt_bindings* b, uint32_t ctx, uint32_t code, uint32_t mods) {
    int at = find(b, ctx, code, mods);
    if (at >= 0) {
        /* shift, not swap: the row order is the order the palette shows */
        memmove(&b->rows[at], &b->rows[at + 1], (b->count - (uint32_t)at - 1u) * sizeof b->rows[0]);
        b->count--;
    }
}

void txt_bindings_default(txt_bindings* b) {
    size_t i;
    uint32_t ctx, code, mods, n = sel_uim_action_count();
    memset(b, 0, sizeof *b);
    for (i = 0; i < sizeof k_defaults / sizeof k_defaults[0]; i++) {
        if (txt_key_parse_ctx(k_defaults[i].key, &ctx, &code, &mods)) {
            (void)set(b, ctx, code, mods, k_defaults[i].action);
        }
    }
    /* I1184: the shared action table (actions.c) is the source of every other key, the one the desktop UI binds
     * through too. A key the text table named above keeps its own meaning; The ui.desktop.mode / viz rows (I1185) are
     * the layouts and visualizers, which the text UI answers with its own panels (tui_pref_local). */
    for (i = 0; i < n; i++) {
        const sel_uim_action* a = sel_uim_action_at((uint32_t)i);
        if (a->key[0] != '\0' && (strncmp(a->line, "PREF_SET", 8) != 0 || strncmp(a->line, "PREF_SET ui.desktop.", 20) == 0) && txt_key_parse(a->key, &code, &mods) &&
            find(b, TXT_CTX_ANY, code, mods) < 0) {
            (void)set(b, TXT_CTX_ANY, code, mods, a->line);
        }
    }
}

static int action_valid(const char* action) {
    char verb[48];
    size_t n = strcspn(action, " \t");
    if (n == 0 || n >= sizeof verb) {
        return 0;
    }
    memcpy(verb, action, n);
    verb[n] = '\0';
    if (verb[0] == '@') {
        return txt_action_known(verb + 1);
    }
    return sel_cmd_by_name(verb, NULL);
}

uint32_t txt_bindings_load(txt_bindings* b, const char* text, uint32_t* first_bad_line) {
    uint32_t line_no = 0, bad = 0;
    const char* p = text;
    if (first_bad_line != NULL) {
        *first_bad_line = 0;
    }
    while (*p != '\0') {
        char line[TXT_BIND_ACTION + 32];
        size_t n = strcspn(p, "\n"), len = n;
        char* key;
        char* rest;
        uint32_t ctx, code, mods;
        int ok = 1;
        line_no++;
        if (len >= sizeof line) {
            len = sizeof line - 1u;
            ok = 0;
        }
        memcpy(line, p, len);
        line[len] = '\0';
        p += n;
        if (*p == '\n') {
            p++;
        }
        while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == ' ' || line[len - 1] == '\t')) {
            line[--len] = '\0';
        }
        key = line + strspn(line, " \t");
        if (*key == '\0' || *key == '#') {
            continue;
        }
        rest = key + strcspn(key, " \t");
        if (*rest != '\0') {
            *rest++ = '\0';
            rest += strspn(rest, " \t");
        }
        if (ok && strcmp(key, "unbind") == 0) {
            ok = txt_key_parse_ctx(rest, &ctx, &code, &mods);
            if (ok) {
                unset(b, ctx, code, mods);
            }
        } else if (ok) {
            ok = txt_key_parse_ctx(key, &ctx, &code, &mods) && action_valid(rest) && set(b, ctx, code, mods, rest);
        }
        if (!ok) {
            if (bad == 0 && first_bad_line != NULL) {
                *first_bad_line = line_no;
            }
            bad++;
        }
    }
    return bad;
}

static const char* lookup_exact(const txt_bindings* b, uint32_t ctx, uint32_t code, uint32_t mods) {
    int at = ctx != TXT_CTX_ANY ? find(b, ctx, code, mods) : -1;
    if (at < 0) {
        at = find(b, TXT_CTX_ANY, code, mods);
    }
    return at < 0 ? NULL : b->rows[at].action;
}

const char* txt_bindings_lookup(const txt_bindings* b, uint32_t ctx, uint32_t code, uint32_t mods) {
    const char* action = lookup_exact(b, ctx, code, mods);
    /* Row I218b: a Shift+key nobody bound acts as the key without Shift, so Shift+Up on the
       Amiga console moves the cursor like Up. */
    if (action == NULL && (mods & TXT_MOD_SHIFT) != 0u) {
        action = lookup_exact(b, ctx, code, mods & ~TXT_MOD_SHIFT);
    }
    return action;
}

static const char* row_name(const txt_bind* r, char* out, size_t cap) {
    const char* pre = r->ctx <= TXT_CTX_PAGE ? k_ctx_prefix[r->ctx] : "";
    size_t n = strlen(pre);
    if (n >= cap || !txt_key_name(r->code, r->mods, out + n, cap - n)) {
        return NULL;
    }
    memcpy(out, pre, n);
    return out;
}

const char* txt_bindings_key_for(const txt_bindings* b, const char* action, char* out, size_t cap) {
    uint32_t i;
    /* Only a binding that runs exactly this action names its key. A verb listed bare (the palette) never borrows the key of a
       binding that carries arguments ("PREF_SET ui.desktop.viz viz_sidregs" runs one case of PREF_SET), I1210. */
    for (i = 0; i < b->count; i++) {
        if (strcmp(b->rows[i].action, action) == 0) {
            return row_name(&b->rows[i], out, cap);
        }
    }
    return NULL;
}

uint32_t txt_key_from_amiga_raw(unsigned raw) {
    switch (raw) {
    case 0x4C: return TXT_KEY_UP;
    case 0x4D: return TXT_KEY_DOWN;
    case 0x4E: return TXT_KEY_RIGHT;
    case 0x4F: return TXT_KEY_LEFT;
    case 0x46: return TXT_KEY_DELETE;
    case 0x47: return TXT_KEY_INSERT;
    case 0x48: return TXT_KEY_PAGE_UP;
    case 0x49: return TXT_KEY_PAGE_DOWN;
    case 0x70: return TXT_KEY_HOME;
    case 0x71: return TXT_KEY_END;
    case 0x4B: return TXT_KEY_F1 + 10;
    case 0x6F: return TXT_KEY_F1 + 11;
    case 0x44: case 0x43: return 13;
    case 0x45: return 27;
    case 0x42: return 9;
    case 0x41: return 127;
    default: break;
    }
    if (raw >= 0x50 && raw <= 0x59) {
        return TXT_KEY_F1 + (uint32_t)(raw - 0x50);
    }
    return 0;
}

uint32_t txt_mods_from_amiga_qual(unsigned qual) {
    uint32_t m = 0;
    if (qual & 0x0003u) { /* IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT */
        m |= TXT_MOD_SHIFT;
    }
    if (qual & 0x0008u) { /* IEQUALIFIER_CONTROL */
        m |= TXT_MOD_CTRL;
    }
    if (qual & 0x0030u) { /* IEQUALIFIER_LALT | IEQUALIFIER_RALT */
        m |= TXT_MOD_ALT;
    }
    return m;
}
