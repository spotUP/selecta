# 8c4f-xmp-tile: xmp-decode and dui-tile-dblclick failures

Branch fix/8c4f-xmp-tile. Code only, not compiled, no tests run (diagnosis used the existing build/sdl selecta-cli binary).

## 1. xmp-decode: fixed (root cause in the probe, not 1832c511b)
- Cause: plugins/replayers/xmp/probe.c:51 checked the Megatracker signature as `00 'MGT'` at offset 0 and `BD 'MCS'` at
  offset 5. The file (and libxmp mgt_test, third_party/libxmp/src/loaders/mgt_load.c:43-46) is `'MGT'`, a version byte,
  `BD 'MCS'` at offset 4. So the probe answered NO for every .mgt and the engine reported `no_replayer format=mgt`
  (reproduced with and without SELECTA_NO_MANIFEST). Wrong since 4d806d0aa (2026-11-24, engine-free probe); neither the
  Voice Lanes adapter change nor the script change in 1832c511b is involved (the script fails on its first render).
- Fix: `memcmp(data, "MGT", 3) == 0 && be32(data + 4) == 0xbd4d4353u`.
- Unverified: the viz_voices=4 / viz_dots>0 lines the script now checks were never reached; they run for the first time after this fix.

## 2. dui-tile-dblclick: not fixed, cause is outside the tile click
- The click path works: log ct20 shows double_clicks=1 row_plays=1 tilecur 2. Playback fails: toast "That song cannot be played"
  and `song=` empty. dui-mouse fails the same way in ct20.
- `selecta-cli render build/sdl/tests/songs/selecta-test.mod` with the manifest: openmpt is opened and rejects the file
  (`openmpt_module_ext_create_from_memory: ERROR: error loading file`, error open_failed). With SELECTA_NO_MANIFEST=1 the same
  render plays (VOICE kind, voice_ops=412). So the manifest path (I1193b-M4, 1b7ce5eea: src/engine/loader_dl.c,
  src/core/manifest_dump.c, src/core/plugin_resolve.c sel_plugin_probe) ranks/probes the .mod differently than the loaded
  modules (likely a missing priority/probe in the manifest entry of the native .mod player, so openmpt wins). Not fixed here.
- ct21.log (dui-mouse passed) still fails dui-tile-dblclick but was run without --output-on-failure, so the failing assertion
  there is unknown. Next step: `ctest -R dui-tile-dblclick --output-on-failure` with SELECTA_NO_MANIFEST=1.
- song_tile_click (desktop_ui.c:7675) and its forward declaration (:907) look right; no code change made.
