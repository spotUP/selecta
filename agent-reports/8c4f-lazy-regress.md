# 8c4f lazy-load regression (dlna, dui-mouse)

Design doc: thoughts/shared/plans/2026-11-13-I1193b-plugin-manifest.md, row M4. Branch fix/8c4f-lazy-regress. Code only, NOT compiled, NOT tested.

## Cause

- src/core/plugin_resolve.c `sel_plugin_probe` (old lines 122-143): a manifest entry without SEL_RP_PROBE opens its module only when `sel_hooks_claim_name` matches the song name (extension or Amiga prefix). Names nothing claims are never content-probed.
- On desktop no manifest carries a probe: `MANIFEST probe.c` sits only in the `if(SEL_AMIGA)` branch of plugin CMakeLists (e.g. plugins/replayers/minimp3/CMakeLists.txt). build/sdl/build.ninja has 0 `sel_manifestunit_` targets; generated manifest_gen.c has 0 `sel_manifest_entry_`.
- Result: `selecta-cli render <mp3 without extension>` gives `no_replayer format=unknown` (the dlna log: `last_play_error=no_replayer format=unknown dlna:.../http://127.0.0.1:59130`); `render xmp_test.mgt` gives `no_replayer format=mgt`. `render sine.mp3` works (name claim).

## Fix

- New `sel_plugin_probe_deep` (include/selecta/registry.h, src/core/plugin_resolve.c): a probe-less manifest always resolves its module and asks the real probe, as the Amiga resolver (src/engine/loader_seg.c) does.
- src/engine/engine.c `find_replayer`: first pass name-gated as before; when no owner is found, a second pass with `sel_plugin_probe_deep`. Only the play path pays; library scans (local.c, duplicates.c) stay name-gated.

## Test

- tests/CMakeLists.txt `lazy-probe-no-extension` (inside `if(TARGET sel_manifest)`): plays a copy of tests/m3/stream/sine.mp3 named `sine` with null output, expects frames=44100.
- Main thread to run: lazy-probe-no-extension registry-opens-nothing dlna dui-mouse xmp-decode dui-tile-dblclick.

## Unverified

- Not compiled.
- dui-mouse (banana.mod, a .mod name that is claimed) cause not proven; it may be the same no-owner path (e.g. a claimed module whose probe says NO for that file) or another lazy path. Re-run after this fix.
- A no-owner file now opens every module once (~119 dlopens) before failing; acceptable for play, not for scans.
- Wider option not done: enable `MANIFEST probe.c` for desktop builds in the 82 plugin CMakeLists (the plan's M6 direction).
