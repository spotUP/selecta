/* Web: the browser page has no home directory, and the MEMFS root is lost on every reload. Mount a WASMFS OPFS backend at
 * /persist and point XDG_CONFIG_HOME there, so the config dir (prefs.conf, keys.conf, library.db) lives in the origin's OPFS
 * and survives a reload. Must run on the app thread, not the browser main thread (OPFS sync handles need a worker).
 * Returns 0 when OPFS is unavailable; the app then runs as before, on memory only. */
#include <stdlib.h>
#include <sys/stat.h>

#ifdef __EMSCRIPTEN__
#include <emscripten/wasmfs.h>
#endif

int sel_web_mount_storage(void) {
#ifdef __EMSCRIPTEN__
    backend_t opfs = wasmfs_create_opfs_backend();
    if (opfs == NULL || wasmfs_create_directory("/persist", 0755, opfs) != 0) {
        return 0;
    }
    return setenv("XDG_CONFIG_HOME", "/persist", 1) == 0;
#else
    return 0;
#endif
}
