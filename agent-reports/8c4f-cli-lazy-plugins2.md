# 8c4f: selecta-cli lazy plugin load (I1193b-M4)

Branch fix/8c4f-cli-lazy-plugins, commit 1b7ce5eea on top of f38451b4a. NOT compiled or run (brief: code only).
M3 (manifest module sel_manifest) was already merged as b57cb48b9; this commit is M4 plus a test.

## What changed
- src/engine/loader_dl.c: manifest_open() finds sel_manifest.<suffix> (app plugin dir, then SELECTA_BUILTIN_MODULES_DIR
  or the build-tree builtin dir), indexes entries by module file name (suffix added for hand-split probe.c units).
  load_module() registers a listed module from its manifest entry with no dlopen when the file sits in the manifest
  dir or the app plugin dir. resolve()/manifest_of() follow loader_seg.c: registry walk by TAGS pointer, dlopen the
  origin path, check id + version against the manifest, cache under a pthread mutex, no unloader. Eager dlopens now
  call sel_registry_note_module_load. SELECTA_NO_MANIFEST=1 or no manifest: old open-all path.
- src/core/manifest_dump.c: HOOKS_PRESENT also emitted inside the TAGS list; src/engine/claims.c sel_hooks_has reads
  it (else OUT_VOICES at engine.c:1495/2141 and RP_CONTENT_COMPANIONS at cache.c:554 read 0 on manifests).
- src/engine/registry.c: module_loads/unloads survive re-init; manifest_entries stat; lint and output_rate resolve.
- include/selecta/registry.h, apps/selecta-cli/plugins.c: manifest_entries field, printed by plugins --stats.
- tests/CMakeLists.txt: registry-opens-nothing (plugins --stats, module_loads=0, manifest_entries>0, empty
  XDG_CONFIG_HOME), inside if(TARGET sel_manifest).

## Main thread runs
Build the sdl tree via buildq, then ctest -R 'registry-opens-nothing|registry-tags|plugin-manifest-dump-unit|plugin_manifest_matches|cli-default-plugin-path|dlna'
plus a play/render smoke check and the Amiga module_loads==1 tests (they rely on module_loads not counting scan loads).

## Skipped / risks
- No test that a play run opens only its replayer (count small); only the zero-at-start test.
- Desktop-only code reading PTR hooks without sel_plugin_resolve would now get NULL; grep of SEL_PLUGIN_TAGS readers
  found all resolved or STR-only, but .m/.mm and plugin-to-plugin paths were not audited deeply.
- Manifest dump runs without SELECTA_NO_APP_PLUGINS, so standalone modules are in it (handled: same build copies).
- Stale manifest vs rebuilt module: id/version check rejects, other drift (formats, claims) is not detected.
- Registry re-init while another thread resolves is not locked against (same as Amiga).
- Magic-only formats no longer probed by content without a name claim (accepted plan change, row M6).
- M5/M6 rows of the plan remain.
