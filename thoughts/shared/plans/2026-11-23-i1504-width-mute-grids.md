# I1504 survey: stereo width, channel mute, pattern grids (2026-11-23)

Research only. Branch i1504 (worktree ../MusicPlayer-i1504). Nothing built, no rig run, no audio.

## Counting method

Replayer set counted from the replayer plugin directories: `plugins/replayers/*` = 77 dirs. Kind counted from the
`SEL_RP_KIND_*` tag in each dir's sources (the kind the engine dispatches on at engine.c:3164, 2096): 74 RENDER,
1 VOICE (nuade), 2 HW (kplayer, playsid). Mute and grid counted from the hook tags each adapter registers
(`SEL_RP_MUTE`, `SEL_RP_TRACKER_CELLS`), which is what engine.c:3153-3156 looks up. Grep of spelling alone was not
used for completeness; the per-dir kind table was generated with a loop over all 77 dirs.
Not counted: how many file extensions each of openmpt/nuade covers (so "which formats" below is per replayer, not per extension).

## 1. Matrix (Selecta)

| Replayer(s) | Kind | Width | Channel mute | Pattern grid |
|---|---|---|---|---|
| 74 RENDER replayers (all except below) | RENDER | YES via engine stage (engine.c:13790 -> stage.c:86-95) | no, except openmpt, sid | no, except openmpt |
| openmpt (mod/xm/s3m/it/...) | RENDER | yes | yes (openmpt/adapter.c:418) | yes (openmpt/adapter.c:417) |
| sid | RENDER | yes | yes (sid/adapter.c:329) | no |
| nuade | VOICE | yes (mixer pan, then stage) | yes, engine mixer mutes voices (mixer.c:102, engine.c:13513) | yes (nuade/adapter.c:567) |
| kplayer (ProTracker M.K., Amiga only) | HW | NO | NO (no RP_MUTE hook) | yes (kplayer/adapter.c:317) |
| playsid | HW | NO | yes (playsid/adapter.c:441) | no |
| everything else (bbmp_*, gme, furnace, libvgm, xmp, ...) | RENDER | yes | no | no |

Totals from the dir/tag count: width reaches 75 of 77 (RENDER+VOICE); mute 4 of 77 (openmpt, sid, playsid, plus nuade through the engine mixer);
grid 3 of 77 (openmpt, nuade, kplayer). xmp and the bbmp_* replayers (46 dirs incl. bbmp_ptk, bbmp_playerpro) have no grid or mute hook.
Width is also bypassed for every format when the real Paula output is open (stage.c:64, `paula_output`, set at engine.c:13117 from `SEL_OUT_PAULA_HW`).

DEViLBOX (read-only, ~/Code/DEViLBOX/src; counts approximate, NOT verified from a registry):
- Width: a post-mix mid/side node, `engine/StereoSeparationNode.ts` (OpenMPT ApplyStereoSeparation matrix, 0-200%), plus
  `engine/stereoSeparationPolicy.ts`. Its header documents our exact bug: per-channel pan scaling is a no-op for pre-mixed
  native output (libopenmpt, UADE, Hively), so the shared post-mix node does the work. 9 engines reference stereoSeparation directly.
- Mute: `useMixerStore.setChannelMute`, applied in about 129 engine/lib files (per-engine mute masks); universal at the mixer, per-engine in the synths.
- Grids: about 45 `lib/import/formats/*Grid*.ts` modules plus 230 `*Parser.ts`; tracker UI in `components/tracker/`.

## 2. Root cause: ProTracker width does nothing

- Violated invariant: "every audio sample the user hears passes the engine stage". The width stage is ONE shared mid/side
  stage in the engine (`sel_mix_stage_process`, engine.c:13790), correct for RENDER and VOICE replayers. It cannot see audio
  from a HW-kind replayer.
- ProTracker `.mod` on Amiga is `kplayer`, HW kind (kplayer/probe.c:37, priority 10 so it outranks nuade). It writes Paula from
  its own CIA interrupt; the engine hands the output over (SEL_ROUTE_HANDOVER, engine.c:2101) and renders silence for the slot
  (engine.c:13535). The stage multiplies silence. Width is only reachable by changing Paula's panning, i.e. the hardware channel
  to speaker routing (Paula is hard-panned LRRL; real width means mixing the 4 voices, which the HW kind never exposes).
- Second layer: with the real Paula output open `paula_output` bypasses the stage for all formats (stage.c:64), by design
  ("real Paula, both stages bypassed", stage.h:4). Johan on the Amiga with Paula out hears no width for any format, not only mods.
- Mac: .mod goes to openmpt/nuade (kplayer is Amiga-only, plugins/replayers/kplayer/CMakeLists.txt:1), both pass the stage,
  so a Mac report of "nothing" would be a different cause. UNVERIFIED which machine Johan used; UNVERIFIED that the Mac path works
  (no run was made). Check first.
- Same defect class on `playsid` (HW).

## 3. Recommended design

Keep the ONE shared stage (it is already DEViLBOX's technique, and DEViLBOX's header names why: per-replayer pan fails for
pre-mixed output). It covers 75 of 77 replayers with no patch, so per-replayer width patches would be duplication.
Only the HW kinds need a different route, and no engine-level stage can reach them. Options, best first:
1. Route kplayer through the engine mixer when width != 100 on a mixed path (re-render the 4 Paula voices through the VOICE route; the
   kplayer source is 68k code writing hardware, so this means the engine-side voice emulation, larger). Not recommended as first step.
2. Amiga: for HW slots use a Paula-compatible emulation of width: mix pairs of channels (0+3 left, 1+2 right) is already what Paula
   does; real width = cross-feed of the two output sides, which an AHI/mixed output can do but real Paula cannot. So on real
   Paula output width is physically impossible; the control must be disabled with a visible reason instead of silently doing nothing.
3. Mixed Amiga output (AHI/RTG audio, not Paula direct): `paula_output` stays 0, the stage works for RENDER/VOICE; only HW
   kinds remain (kplayer, playsid), which could fall back to the nuade/openmpt replayer when width != 100 (route choice, cheap).
Recommended: (a) verify the stage on Mac for a .mod with a real song; (b) disable-with-reason (greyed slider, tooltip) when the active
slot is HW or `paula_output`=1; (c) a mixed-output fallback to a RENDER/VOICE replayer for .mod when width != 100 is the
pragmatic fix, to be decided by Johan (it changes which player is used).

Mute: engine already has the shared mechanism for VOICE kind (mixer mute_mask). RENDER/HW need a per-replayer RP_MUTE hook, which
is per-library work: no shared stage can split a premixed stereo buffer. Grid: needs RP_TRACKER_INFO/CELLS per replayer; the
format knowledge lives in the replayer, so this cannot be shared either.

## 4. Ordered fix plan (sub-rows)

- I1504a width. Size: small (one agent). Model: sonnet for the disable-with-reason UI + route fallback; Opus only for the
  decision on the fallback route. Steps: (1) host test: stage width 50 on openmpt .mod and nuade .mod, assert side energy halves
  (stage test exists via `width_frames`/`width_mono`, engine.h:687; reuse it); (2) expose `width_effective` (stage active for this slot)
  in the snapshot; (3) all three UIs grey the slider when it is 0; (4) decide fallback. Test: Mac (real song, slider 0 gives mono) and Amiga
  (rig, mixed output; HW .mod). Amiga twin: MUI slider must grey the same (RULES 4a, no exemption).
- I1504b mute. Size: one agent per batch of formats, sonnet. Order by library capability: gme, libvgm, furnace, xmp (have per-channel
  mute APIs, unverified, not checked in this survey), then bbmp_*; kplayer HW mute via Paula DMACON channel bit (68k, Amiga-only: rig check).
  Test: host test counts `rp_mute_calls` (engine.h:672, existing MPS-2 sentinel) per format. Amiga twin: same engine verb, MUI shows channel
  strip; exemption only for replayers that have no channel concept (named per row).
- I1504c grids. Size: largest, several agents, sonnet each, one replayer per row, Opus design first for the cell scale (replayer.h:111
  says one scale for every adapter). Order by demand: xmp, bbmp_ptk/bbmp_playerpro (PT-family), goattracker, hively, furnace, klystron. Test: host test
  comparing cells with the source file's pattern dump; Mac visual check by Johan; Amiga twin MUI grid exists (mui_ui.c) via the same hooks.
- Needs Johan: which machine reported the PT width bug; choice among 3.(c); Mac and Amiga visual checks.

## Unverified

- Which machine/output Johan used; that the Mac stage works for .mod; DEViLBOX per-format counts; whether gme/libvgm/furnace/xmp expose
  mute APIs; per-extension coverage of openmpt/nuade.
