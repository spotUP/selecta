/* Action table of the desktop UI (plan DUI-P1-6; M4-P2-3). One row per thing a menu item, toolbar button or
 * shortcut can do: label in full English words, tooltip, icon id (lucide names), menu path, default key (the
 * keybind.c key name) and the protocol line it sends. Every COMMANDS verb has a row or an exemption below. */
#include <selecta/protocol.h>
#include <selecta/uimodel.h>

#include <stdio.h>
#include <string.h>

static const sel_uim_action k_actions[] = {
    {"play", "Play", "Start or resume playback", "play", "Playback/Play", "C-Enter", "PLAY"},
    {"pause", "Pause", "Pause playback", "pause", "Playback/Pause", "Space", "PAUSE"},
    {"stop", "Stop", "Stop playback", "square", "Playback/Stop", "s", "STOP"},
    {"next", "Next Track", "Skip to the next track", "skip-forward", "Playback/Next Track", "n", "NEXT"},
    {"prev", "Previous Track", "Return to the previous track", "skip-back", "Playback/Previous Track", "p", "PREV"},
    {"replay", "Replay", "Replay", "rotate-ccw", "Playback/Replay", "", "SEEK 0"},
    {"random_on", "Turn Shuffle On", "Play the queue in random order", "shuffle", "Playback/Turn Shuffle On", "M-4",
     "OPTION random on"},
    {"random_off", "Turn Shuffle Off", "Play the queue in order", "shuffle", "Playback/Turn Shuffle Off", "M-5",
     "OPTION random off"},
    {"repeat_off", "Turn Repeat Off", "Stop repeating", "repeat", "Playback/Turn Repeat Off", "M-1", "REPEAT off"},
    {"repeat_all", "Repeat Queue", "Repeat the whole queue", "repeat", "Playback/Repeat Queue", "M-2", "REPEAT all"},
    {"repeat_one", "Repeat Song", "Repeat the current song", "repeat", "Playback/Repeat Song", "M-3", "REPEAT one"},
    {"subsong_prev", "Previous Subsong", "Go to the previous subsong", "minus", "Playback/Previous Subsong", "",
     "SUBSONG"},
    {"subsong_next", "Next Subsong", "Go to the next subsong", "plus", "Playback/Next Subsong", "", "SUBSONG"},
    {"chapter_next", "Next Chapter", "Jump to the next chapter", "skip-forward", "Playback/Next Chapter", "S-Right",
     "CHAPTER_NEXT"},
    {"chapter_prev", "Previous Chapter", "Jump to the start of this chapter, or the one before", "skip-back",
     "Playback/Previous Chapter", "S-Left", "CHAPTER_PREV"},
    {"next_album", "Next Album", "Skip to the next album", "chevrons-right", "Playback/Next Album", "M-n", "NEXT_ALBUM"},
    {"prev_album", "Previous Album", "Return to the previous album", "chevrons-left", "Playback/Previous Album", "M-p",
     "PREV_ALBUM"},
    {"seek_forward", "Seek Forward", "Jump five seconds ahead", "fast-forward", "Playback/Seek Forward", "M-Right",
     "SEEK +5000"},
    {"seek_back", "Seek Backward", "Jump five seconds back", "rewind", "Playback/Seek Backward", "M-Left", "SEEK -5000"},
    {"volume_up", "Volume Up", "Raise the volume by five", "volume-2", "Playback/Volume Up", "+", "VOLUME +5"},
    {"volume_down", "Volume Down", "Lower the volume by five", "volume-1", "Playback/Volume Down", "-", "VOLUME -5"},
    {"pitch_up", "Pitch Up", "Raise the pitch by one semitone", "arrow-up", "Playback/Pitch Up", ".", "PITCH +100"},
    {"pitch_down", "Pitch Down", "Lower the pitch by one semitone", "arrow-down", "Playback/Pitch Down", ",",
     "PITCH -100"},
    {"tempo_up", "Tempo Up", "Raise the tempo by five percent", "gauge", "Playback/Tempo Up", "C-Right", "TEMPO +5"},
    {"tempo_down", "Tempo Down", "Lower the tempo by five percent", "gauge", "Playback/Tempo Down", "C-Left",
     "TEMPO -5"},
    {"solo_clear", "Unsolo All Voices", "Play every voice again", "volume-x", "Playback/Unsolo All Voices", "0",
     "SOLO 0"},
    {"filter_led", "Toggle Filter Light", "Switch the Amiga filter LED on or off", "lightbulb", "Playback/Filter LED",
     "M-l", "FILTER_LED toggle"},
    {"queue_clear", "Clear Queue", "Remove every song from the queue", "trash-2", "Queue/Clear Queue", "M-Backspace",
     "QUEUE_CLEAR"},
    {"queue_shuffle", "Shuffle Queue", "Shuffle the queue", "shuffle", "Queue/Shuffle Queue", "M-s", "QUEUE_SHUFFLE"},
    {"queue_reshuffle", "Reshuffle Queue", "Shuffle the queue again", "refresh-cw", "Queue/Reshuffle Queue", "M-r",
     "RESHUFFLE"},
    {"undo", "Undo", "Undo the last queue change", "undo-2", "Edit/Undo", "u", "UNDO"},
    {"redo", "Redo", "Redo the undone queue change", "redo-2", "Edit/Redo", "C-r", "REDO"},
    {"like", "Rate 5 Stars", "Rate the playing song 5 stars (a song key names another song)", "heart", "Library/Rate 5 Stars", "M-h", "LIKE"},
    {"cursor_up", "Cursor Up", "Move the cursor up one row", "chevron-up", "View/Cursor Up", "k", "VIEW_CURSOR -1"},
    {"cursor_down", "Cursor Down", "Move the cursor down one row", "chevron-down", "View/Cursor Down", "j",
     "VIEW_CURSOR +1"},
    {"cursor_top", "Cursor to Top", "Move the cursor to the first row", "arrow-up-to-line", "View/Cursor to Top",
     "Home", "VIEW_CURSOR top"},
    {"cursor_bottom", "Cursor to Bottom", "Move the cursor to the last row", "arrow-down-to-line",
     "View/Cursor to Bottom", "End", "VIEW_CURSOR bottom"},
    {"activate", "Open Selection", "Open or play the row under the cursor", "corner-down-left", "View/Open Selection",
     "Enter", "VIEW_ACTIVATE"},
    {"style_regular", "Regular Style", "Show the list in the regular style", "layout-list", "View/Style/Regular", "M-6", "VIEW_STYLE regular"},
    {"style_tree", "Tree Style", "Show the list in the tree style", "layout-list", "View/Style/Tree", "M-7", "VIEW_STYLE tree"},
    {"style_drilldown", "Drilldown Style", "Show the list in the drilldown style", "layout-list", "View/Style/Drilldown", "M-8", "VIEW_STYLE drilldown"},
    {"style_grid", "Grid Style", "Show the list in the grid style", "layout-list", "View/Style/Grid", "M-9", "VIEW_STYLE grid"},
    {"style_coverflow", "Cover Flow Style", "Show the list in the coverflow style", "layout-list", "View/Style/Cover Flow", "M-0", "VIEW_STYLE coverflow"},
    {"style_compact", "Compact Style", "Show the list in the compact style", "layout-list", "View/Style/Compact", "M-c", "VIEW_STYLE compact"},
    {"stats_show", "Show Statistics", "Show the statistics screen", "bar-chart-3", "View/Show Statistics", "b",
     "STATS_SHOW"},
    {"stats_hide", "Hide Statistics", "Return from the statistics screen", "x", "View/Hide Statistics", "C-b",
     "STATS_HIDE"},
    {"tv_mode", "Fullscreen", "Show the TV screens full screen on this display", "tv", "View/Fullscreen", "C-0",
     "PREF_SET tv.mode on"},
    {"layout_full", "Full Layout", "Show the whole player window", "layout-dashboard", "View/Full Layout", "C-1",
     "PREF_SET ui.desktop.mode full"},
    {"layout_window", "Window Layout", "Show the player as a small window", "app-window", "View/Window Layout", "C-2",
     "PREF_SET ui.desktop.mode window"},
    {"layout_mini", "Mini Layout", "Show only the mini player", "minimize-2", "View/Mini Layout", "C-3",
     "PREF_SET ui.desktop.mode mini"},
    {"layout_visual", "Visual Layout", "Show the visualizer full screen with the signal path", "maximize", "View/Visual Layout",
     "C-4", "PREF_SET ui.desktop.mode visual"},
    {"viz_scope", "Oscilloscope Visualizer", "Draw the song as an oscilloscope trace", "activity",
     "View/Visualizer/Oscilloscope", "C-5", "PREF_SET ui.desktop.viz viz_scope"},
    {"viz_levels", "Levels Visualizer", "Draw one level bar per voice", "bar-chart", "View/Visualizer/Levels", "C-6",
     "PREF_SET ui.desktop.viz viz_levels"},
    {"viz_spectrum", "Spectrum Visualizer", "Draw the song as frequency bands", "audio-lines",
     "View/Visualizer/Spectrum", "C-7", "PREF_SET ui.desktop.viz viz_spectrum"},
    {"viz_sidregs", "SID PatternScope Visualizer", "Draw the SID chip registers of the playing tune", "cpu",
     "View/Visualizer/SID PatternScope", "C-8", "PREF_SET ui.desktop.viz viz_sidregs"},
    {"viz_krakatoa", "Krakatoa Smoke Visualizer", "Draw the song as simulated smoke", "wind",
     "View/Visualizer/Krakatoa Smoke", "C-9", "PREF_SET ui.desktop.viz viz_krakatoa"},
    {"viz_lanes", "Voice Lanes Visualizer", "Draw each voice as a lane of notes, like a piano roll", "piano",
     "View/Visualizer/Voice Lanes", "", "PREF_SET ui.desktop.viz viz_lanes"},
    {"viz_cover", "Cover Art Visualizer", "Show the cover of the playing song as large as it fits", "image",
     "View/Visualizer/Cover Art", "C-k", "PREF_SET ui.desktop.viz viz_cover"},
    {"ui_text", "Switch to Text Interface", "Hand the session to the text interface", "terminal",
     "View/Switch to Text Interface", "C-t", "UI_SWITCH text"},
    {"ui_desktop", "Switch to Desktop Interface", "Hand the session to the desktop interface", "monitor",
     "View/Switch to Desktop Interface", "C-d", "UI_SWITCH desktop"},
    {"jam_start", "Start Jam", "Let guests on this network add songs from their phones", "users",
     "File/Start Jam", "", "JAM_START"},
    {"jam_end", "End Jam", "Stop the jam and close the guest page", "users",
     "File/End Jam", "", "JAM_END"},
    {"quit", "Quit", "Close Selecta", "x", "File/Quit", "", "QUIT"},
};

/* Verbs that no menu item, button or shortcut sends as they stand. Each carries the reason. */
#define ARG "needs a typed argument from a dialog"
#define PROTO "protocol plumbing, never user visible"
#define CTX "reached through a context row, not a menu item"
#define COV "covered by the rows with a fixed argument"
static const struct {
    const char* verb;
    const char* reason;
} k_exempt[] = {
    {"OPEN", ARG},           {"PAUSE_PLAYBACK", COV}, 
              {"MUTE", CTX},                         
               {"OUTPUT", ARG},
    {"SLEEP_TIMER", ARG},    {"ALARM", ARG},          {"QUEUE_ADD", ARG},       {"QUEUE_ADD_QUERY", ARG},
    {"QUEUE_REMOVE", CTX}, {"JAM_KICK", CTX},   {"QUEUE_PLAY_NEXT", CTX}, {"QUEUE_MOVE", CTX},     {"QUEUE_SWAP", CTX},
    {"QUEUE_CHANGES", PROTO}, {"SNAPSHOT_QUEUE", PROTO}, {"PLAY_QUERY", ARG},    {"SHUFFLE", ARG},
    {"SCOPE", ARG},          {"PLAYLIST_LOAD", ARG},  {"PLAYLIST_SAVE", ARG},   {"SAMPLE_LIST", CTX},
    {"COMPOSERS_SHOW", CTX}, {"FORMATS_SHOW", PROTO}, {"COMPOSERS_HIDE", CTX}, {"COMPOSERS_VIEW", CTX},
    {"SAMPLE_EXPORT", CTX},  {"SAMPLE_PLAY", CTX},  {"PLAYLIST_PUBLISH", ARG}, {"LIBRARY_BROWSE", ARG}, {"LIBRARY_SEARCH", ARG},
    {"LIBRARY_FETCH", ARG},  {"LIBRARY_SCAN", ARG},   {"LIBRARY_SYNC", ARG},    {"SOURCES", PROTO},    {"KEEP", CTX},
    {"FLAG", CTX},           {"NOTE", ARG},           {"RATE", ARG},            {"VOTE", CTX},
    {"ANALYSE", CTX},        {"CUE_SET", CTX},        {"CUE_GOTO", CTX},        {"SHARE", ARG},
    {"RADIO", ARG},          {"STICKER_SET", PROTO},  {"STICKER_GET", PROTO},   {"STICKER_DEL", PROTO},
    {"FOLDER_ADD", ARG},     {"FOLDER_MOVE", CTX},    {"FOLDER_DEL", CTX},      {"PLAYLIST_MOVE", CTX},
    {"PLAYLIST_CREATE", ARG}, {"STREAM_ADD", ARG}, {"SOURCE_SEARCH", ARG}, {"SOURCE_PIN", CTX}, {"SOURCE_SAVE", CTX}, {"SOURCE_LINK", ARG}, {"SOURCE_UNLINK", CTX}, {"PLAYLIST_ADD_SONG", CTX}, {"PLAYLIST_IMPORT", CTX}, {"PLAYLIST_ADD_FOLDER", CTX}, {"PLAYLIST_REMOVE_SONG", CTX}, {"PLAYLIST_PLAY", CTX}, {"PLAYLIST_RENAME", ARG}, {"PLAYLIST_DEL", CTX}, {"LIBRARY_TOUCH", CTX}, {"COLLECTION_OPEN", CTX}, {"COLLECTION_VIEW", CTX}, {"COLLECTION_TAG", CTX}, {"COLLECTION_GENRE", CTX}, {"DRILL_RADIO", CTX},{"LIBRARY_REMOVE", CTX}, {"LIBRARY_CLEAR", CTX}, {"SONGS_RANGES", CTX}, {"SONGS_PLAY", CTX}, {"SONGS_PLAY_NEXT", CTX}, {"PLAY_CONTEXT", CTX}, {"SONGS_QUEUE_ADD", CTX}, {"SONGS_PLAYLIST_ADD", CTX}, {"SONGS_REMOVE", CTX}, {"STICKER_LIST", PROTO}, {"PREF_GET", PROTO},     
    {"VIEW_SHOW", CTX},      {"VIEW_SAVE", ARG},       {"VIEW_SOURCE", CTX},
    {"VIEW_WINDOW", PROTO},  {"VIEW_GROUP", CTX},     {"VIEW_EXPAND", CTX},     {"VIEW_COLLAPSE", CTX},
    {"VIEW_DRILL", CTX},     {"MIX_STEREO_WIDTH", ARG}, {"DSP", ARG},           {"BEGIN", PROTO},
    {"END", PROTO},          {"COMMANDS", PROTO},     {"EVENTS", PROTO},        {"TAGTYPES", PROTO},
    {"IDLE", PROTO},         {"STATUS", PROTO},       {"AUTH", PROTO},         {"DEVICE_LIST", PROTO},   {"DEVICE_TRANSFER", ARG},
    {"DEVICE_FOLLOW", ARG},
    {"CANCEL_OPEN", "sent by the Cancel button on the loading now-playing bar (I1415), shown only while an open runs"},
    {"SYSFILE_INSTALL", "sent by the Get File button and the system file dialog (I710ga6), which pick the file name and path"},
    {"SYSFILE_RETRY", "sent by the Retry Download button of the system file dialog (I710ga6), which names the waiting file"},
    {"PI_FIND", "sent by the Find Raspberry Pi Helper button of Settings (I1530c)"},
    {"SUPPORT_GET", "sent by the Download Support Files button of Settings (I1223f), which names the plugin and the mode (get or count)"},
};
#undef ARG
#undef PROTO
#undef CTX
#undef COV

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

uint32_t sel_uim_action_count(void) { return (uint32_t)COUNT(k_actions); }

const sel_uim_action* sel_uim_action_at(uint32_t i) { return i < COUNT(k_actions) ? &k_actions[i] : NULL; }

int sel_uim_action_desktop_only(const sel_uim_action* a) { return a != NULL && strncmp(a->line, "PREF_SET tv.", 12) == 0; }

uint32_t sel_uim_exemption_count(void) { return (uint32_t)COUNT(k_exempt); }

const char* sel_uim_exemption_at(uint32_t i, const char** reason) {
    if (i >= COUNT(k_exempt)) {
        return NULL;
    }
    if (reason != NULL) {
        *reason = k_exempt[i].reason;
    }
    return k_exempt[i].verb;
}

void sel_uim_help_row(uint32_t i, char* out, size_t cap) {
    const sel_uim_action* a = sel_uim_action_at(i);
    if (cap == 0u) {
        return;
    }
    if (a == NULL) {
        out[0] = '\0';
        return;
    }
    snprintf(out, cap, "%s  %s", a->menu, a->key[0] != '\0' ? a->key : "-");
}

const char* sel_uim_tip_like(int liked) {
    return liked ? "Rated 5 stars" : "Rate 5 stars"; /* I1432 */
}

/* I1127c: the one-line note under the open song's metadata, shared by both Now Playing panels. NULL: no note. */
const char* sel_uim_np_note(const sel_song_state* song) {
    static char needed[96]; /* I710ga6: "<label> needed"; one UI thread reads it, the caller uses it before the next call */
    if (song != NULL && song->path != NULL && song->bank_missing != 0u) {
        return "Sample bank not found";
    }
    if (sel_uim_np_note_action(song) != NULL) {
        snprintf(needed, sizeof needed, "%s needed", song->sysfile_label);
        return needed;
    }
    return NULL;
}

const char* sel_uim_np_note_action(const sel_song_state* song) {
    return song != NULL && song->sysfile_state == SEL_SYSF_ST_FAILED && song->sysfile_label != NULL ? "Get File..." : NULL;
}

void sel_uim_sysfile_text(const char* label, const char* reason, char* out, size_t cap) {
    const char* why = reason != NULL && strcmp(reason, "no_match") == 0 ? "No download address matched."
                      : reason != NULL && strcmp(reason, "all_urls_failed") == 0 ? "Every download address failed."
                      : "The file could not be installed.";
    snprintf(out, cap, "%s is needed to play this song. %s Pick the file from disk, or retry the download.", label != NULL ? label : "A system file", why);
}

const char* sel_uim_tip_viz_close(void) {
    return "Close Visualizer";
}

const char* sel_uim_tip_np_panel(int hidden) {
    return hidden ? "Show Now Playing Panel" : "Hide Now Playing Panel";
}

/* The tooltip text of an action: its tooltip field (the label when that is empty), then the default key in brackets
 * the Spotify way (returns the length the full text needs, like snprintf): "C-Right" becomes "(Ctrl+Right)", a single letter is upper case, "M-" is "Alt+", "S-" is "Shift+". */
size_t sel_uim_action_tip_text(const sel_uim_action* a, char* out, size_t cap) {
    const char* body = a->tooltip != NULL && a->tooltip[0] != '\0' ? a->tooltip : a->label;
    char key[48];
    const char* k = a->key;
    size_t n = 0;
    key[0] = '\0';
    while (k[0] != '\0' && k[1] == '-' && n + 8u < sizeof key) {
        const char* mod = k[0] == 'C' ? "Ctrl+" : k[0] == 'M' ? "Alt+" : k[0] == 'S' ? "Shift+" : NULL;
        if (mod == NULL) {
            break;
        }
        strcpy(key + n, mod);
        n += strlen(mod);
        k += 2;
    }
    snprintf(key + n, sizeof key - n, "%s", k);
    if (k[0] >= 'a' && k[0] <= 'z' && k[1] == '\0') {
        key[n] = (char)(k[0] - 'a' + 'A');
    }
    if (key[0] != '\0') {
        return (size_t)snprintf(out, cap, "%s (%s)", body, key);
    } else {
        return (size_t)snprintf(out, cap, "%s", body);
    }
}

static int pref_known(const char* key, size_t n) {
#define SEL_PREF(id, k, def, kind)                     \
    if (strlen(k) == n && strncmp(k, key, n) == 0) {   \
        return 1;                                      \
    }
#include <selecta/prefs.def>
#undef SEL_PREF
    return 0;
}

/* Every protocol line starts with a COMMANDS verb, or is PREF_SET of a prefs.def key; every verb has a row or one
 * exemption, never both. Returns 0 and an empty message when the table is sound. */
int sel_uim_actions_check(char* msg, size_t cap) {
    uint32_t i, v;
    msg[0] = '\0';
    for (i = 0; i < COUNT(k_actions); i++) {
        const char* line = k_actions[i].line;
        size_t n = strcspn(line, " ");
        char verb[40], tip[SEL_UIM_TIP_MAX];
        if (sel_uim_action_tip_text(&k_actions[i], tip, sizeof tip) >= sizeof tip) {
            snprintf(msg, cap, "action %s: tooltip text longer than %u", k_actions[i].id, (unsigned)(SEL_UIM_TIP_MAX - 1));
            return 1;
        }
        uint32_t id;
        if (n >= sizeof verb) {
            snprintf(msg, cap, "line too long: %s", line);
            return 1;
        }
        memcpy(verb, line, n);
        verb[n] = '\0';
        if (!sel_cmd_by_name(verb, &id)) {
            snprintf(msg, cap, "action %s: %s is not a COMMANDS verb", k_actions[i].id, verb);
            return 1;
        }
        if (strcmp(verb, "PREF_SET") == 0) {
            const char* key = line[n] != '\0' ? line + n + 1 : line + n; /* bare PREF_SET: empty key, no read past the end */
            if (!pref_known(key, strcspn(key, " "))) {
                snprintf(msg, cap, "action %s: unknown pref in %s", k_actions[i].id, line);
                return 1;
            }
        }
    }
    for (v = 0; v < SEL_CMD_COUNT; v++) {
        const char* name = sel_cmd_name(v);
        uint32_t rows = 0, ex = 0;
        for (i = 0; i < COUNT(k_actions); i++) {
            size_t n = strcspn(k_actions[i].line, " ");
            rows += strlen(name) == n && strncmp(name, k_actions[i].line, n) == 0;
        }
        for (i = 0; i < COUNT(k_exempt); i++) {
            ex += strcmp(k_exempt[i].verb, name) == 0;
        }
        if (rows == 0u ? ex != 1u : ex != 0u) {
            snprintf(msg, cap, "verb %s has %u rows and %u exemptions", name, (unsigned)rows, (unsigned)ex);
            return 1;
        }
    }
    return 0;
}
