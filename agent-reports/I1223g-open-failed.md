# I1223g: Beepola PLAY open_failed on rig 2 (code read only, rig NOT run)

## Where open_failed comes from
- Detail = song path comes from report_open_failed(e, err_detail) (src/engine/engine.c:2867) at two sites in prepare_slot:
  read_song()==NULL (engine.c:3118-3121) or rp_open()==NULL (engine.c:3191-3195).
- Players load is PROGDIR:Players/ (src/engine/loader_seg.c:108, after $SELECTA_PLUGIN_PATH). A failed load reports
  replayer_load_failed / no_replayer, not open_failed, so the Players dir is NOT the cause.
- So open_failed = read_song NULL or bbmp_ay rp_open NULL (plugins/replayers/bbmp_ay/adapter.c:72-98: returns NULL when
  open_engine/bbay_open refuses the song).

## Most likely root cause (unverified on rig)
third_party/bbmp_ay/beepola_engine.cpp:119 builds `std::string(dir) + "/" + f.name`. With BBMP_BEEPOLA_DATA=SYS:bp/ (trailing slash,
as set on the rig) the path is `SYS:bp//zx48.rom`. In AmigaDOS "//" means parent directory, so it resolves to SYS:zx48.rom: fopen fails,
load_data returns false (line 121), Beepola engine refuses the song, rp_open returns NULL, open_failed. Same for the other two files.
Also getenv (line 116) on libnix is not the AmigaDOS var, so the value comes from rp_config_get GetVar (engine.c:2519) -> bbay_set_data_dir.
Fix proposal (not applied): in load_data join with "/" only when dir does not end in ':' or '/'
(same rule as loader_seg.c load_from, line ~80), or trim in beepola_set_data_dir.
Rig quick test without a build: set ENV:BBMP_BEEPOLA_DATA to `SYS:bp` (no trailing slash) and PLAY again; with the bug, that variant plays.

## Why Snoop showed no file call (open gap)
Not explained by code. Candidates: Snoop filter missed fopen from the plugin path; Snoop window started after the first PLAY (first PLAY
took ~19 s = probe render attempt); pm entry (play_meta) already held the file. Only a Snoop from Selecta start answers it. The
~15/s OpenLibrary("dos.library") is NOT from rp_config_get (GetVar does not open libraries); grep of src/apps/plugins finds no
OpenLibrary(dos) poll in Selecta itself (only classheader.c / support_libheader.c in the MCC lib). Source unfound.

## Johan's hang report
Old build hang vs new fast failure: consistent with the earlier I1223e-beepola-support.md note (probe render inside rp_open); with the
data files unreachable the probe fails fast instead of rendering, so the hang is masked, not fixed.
