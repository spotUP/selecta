/* Engine lines of the view buttons and the Amiga runtime prefs (lifted out of plugins/ui/desktop for MUI-P8-5, P8-14): one model
 * for every UI. Pure C99. */
#ifndef SELECTA_UIMODEL_VIEWCMDS_H
#define SELECTA_UIMODEL_VIEWCMDS_H

#include <selecta/engine.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SEL_UIM_CMD_MAX 160u

/* I1339: the Play button's one rule for every UI. With nothing playing (play state stopped) and the view cursor on a song row (a file,
 * a queue entry or a Home song tile), Play starts that row: the caller sends VIEW_ACTIVATE (the cursor is already on the clicked row)
 * instead of PLAY. Returns 1 for that case, 0 when Play keeps its plain PLAY line. */
uint32_t sel_uim_play_activates_cursor(sel_play_state play, const sel_view_state* view);

/* Playlists view buttons: 0 New Folder, 1 New Playlist. `name` empty or NULL uses the default name. Returns the line length, 0
 * for a bad button. */
uint32_t sel_uim_plbtn_line(uint32_t button, const char* name, uint32_t folder, char* out, uint32_t cap);

/* Label of the Playlists view button k: 0 New Folder, 1 New Playlist, 2 Play (NULL beyond). */
const char* sel_uim_plbtn_label(uint32_t k);

/* The folder a new folder or playlist goes into (Playlists page, folders source): the selected folder row, the folder above a
 * selected playlist row (nearest earlier folder row of lesser depth), 0 (the root) when `sel` is -1 or out of range. */
uint32_t sel_uim_pl_target_folder(const sel_view_row* rows, uint32_t row_n, int32_t sel);

/* Playlist rename and delete (the opened playlist page's More menu, the row context menu). The rename line needs a non-empty
 * name (0 otherwise). `folder` selects FOLDER_DEL over PLAYLIST_DEL. Returns the line length, 0 on a bad argument. */
uint32_t sel_uim_plrename_line(uint32_t id, const char* name, char* out, uint32_t cap);
uint32_t sel_uim_pldel_line(uint32_t folder, uint32_t id, char* out, uint32_t cap);

/* The context menu of a playlist (folder = 0: Rename, Delete) or a folder (Delete only): item k's action, and its label. */
enum { SEL_UIM_PLACT_NONE = 0, SEL_UIM_PLACT_RENAME = 1, SEL_UIM_PLACT_DELETE = 2 };
uint32_t sel_uim_plmenu_action(uint32_t folder, uint32_t k);
const char* sel_uim_plmenu_label(uint32_t action);

/* I1179: the row context menu, one rule for both UIs (C1, C2 of the I799 review). A row is one of the SEL_UIM_CTXK_* kinds; the mask names
 * what its menu offers: bits 0..4 are the song items (sel_uim_song_menu_label, item 4 reads Remove from Queue on a queue entry), bit 5
 * Remove from Playlist (a playlist page's song row), bits 6 and 7 the playlist items Rename and Delete (sel_uim_plmenu_action). */
enum { SEL_UIM_CTXK_NONE = 0, SEL_UIM_CTXK_SONG, SEL_UIM_CTXK_QUEUE, SEL_UIM_CTXK_PLSONG, SEL_UIM_CTXK_PLAYLIST, SEL_UIM_CTXK_FOLDER };
#define SEL_UIM_CTX_PLREMOVE (1u << 5)
#define SEL_UIM_CTX_RENAME (1u << 6)
#define SEL_UIM_CTX_DELETE (1u << 7)
uint32_t sel_uim_ctx_mask(uint32_t kind);
/* Items on the song menu of a song row: the five song items, plus Remove from Playlist when the row is a playlist page's. */
uint32_t sel_uim_song_menu_n(int in_playlist);
/* Remove from Playlist: the label and the PLAYLIST_REMOVE_SONG line (playlist id, entry position). 0 when playlist_id is 0. */
const char* sel_uim_plremove_label(void);
uint32_t sel_uim_plremove_line(uint32_t playlist_id, uint32_t index, char* out, uint32_t cap);
/* I285n2i: k 0 "Add Online Link...", 1 "Remove Online Link", else NULL; the line is SOURCE_LINK "<key>" "<url>" / SOURCE_UNLINK "<key>", 0 when invalid. */
int sel_uim_key_saveable(const char* key); /* 1 for an online site key SOURCE_SAVE takes (youtube, soundcloud, bandcamp, mixcloud, vimeo) */
int sel_uim_key_local(const char* key);    /* 1 for a local file key ("local:<path>"), the rows that take an Online Link */
const char* sel_uim_link_label(uint32_t k);
uint32_t sel_uim_link_line(uint32_t k, const char* key, const char* url, char* out, uint32_t cap);

/* The question of the Delete confirm dialog. */
uint32_t sel_uim_pldel_text(uint32_t folder, const char* name, char* out, uint32_t cap);

/* Song Information buttons: 0 Mark Wrong, 1 Skip Song, 2 Save Note (`note` may be empty or NULL). */
const char* sel_uim_flag_label(uint32_t button);
uint32_t sel_uim_flag_line(uint32_t button, const char* note, char* out, uint32_t cap);

/* Library statistics (MUI-P8-6): sel_state.stats is "label\0value\0" pairs ended by "\0"; NULL when closed. */
#define SEL_UIM_STATS_LESS 4u /* rows the collapsed panel shows */
uint32_t sel_uim_stats_rows(const char* stats);
/* Row i's label and value (NULL pointers allowed); 0 past the count. */
uint32_t sel_uim_stats_row(const char* stats, uint32_t i, const char** label, const char** value);
/* Rows shown: all when `more`, else at most SEL_UIM_STATS_LESS. */
uint32_t sel_uim_stats_shown(const char* stats, int more);

/* Amiga runtime prefs (MUI-P8-14). */
#define SEL_UIM_PRIORITY_MIN (-5)
#define SEL_UIM_PRIORITY_MAX 5
int32_t sel_uim_priority_clamp(int32_t v);
uint32_t sel_uim_hotkeys_line(int enabled, char* out, uint32_t cap);
uint32_t sel_uim_priority_line(int32_t v, char* out, uint32_t cap);
uint32_t sel_uim_groupfile_line(const char* path, char* out, uint32_t cap);

#ifdef __cplusplus
}
#endif

#endif
