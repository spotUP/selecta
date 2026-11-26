/* I285n2i: online/local song key tests from include/selecta/uimodel/viewcmds.h. Built into selecta_core too (like title.c),
   because the engine asks the same site list as the UI menus. */
#include <selecta/uimodel/viewcmds.h>

#include <string.h>

/* I285n2i: the online sites whose songs SOURCE_SAVE keeps as local files (I285p, I285n2c); the engine and every UI menu ask here. */
int sel_uim_key_saveable(const char* key) {
    return key != NULL && (strncmp(key, "youtube:", 8) == 0 || strncmp(key, "soundcloud:", 11) == 0 || strncmp(key, "bandcamp:", 9) == 0 ||
                           strncmp(key, "mixcloud:", 9) == 0 || strncmp(key, "vimeo:", 6) == 0);
}

int sel_uim_key_local(const char* key) { return key != NULL && strncmp(key, "local:", 6) == 0; }
