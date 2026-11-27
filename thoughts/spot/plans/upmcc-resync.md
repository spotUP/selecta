---
date: 2026-11-28
status: draft
implements: UPMCC-DECIDE (thoughts/spot/todos.md, ## Now)
supersedes-in-part: thoughts/shared/design/2026-11-22-selecta-consumes-up-mcc.md section 2.2 / Q1 (see 1.3)
related:
  - thoughts/shared/design/2026-11-22-up-mcc-api-cut.md
  - thoughts/shared/design/2026-11-06-mui-mcc-package.md
  - agent-reports/d4f7-upmcc.md
---

# Full resync: replace plugins/shared/mcc with spotUP/up-mcc

Johan 2026-11-28 chose "Full resync". The in-tree fork `plugins/shared/mcc` (11 class files, the I685 package)
plus `cmake/mcc_dist.cmake` and the duplicated `cmake/mcc_check_*.cmake` / `tools/mcc_autodoc.py` go away.
Selecta consumes spotUP/up-mcc main, pinned at **a4ec955** (main HEAD 2026-11-28, trace off).

Facts from the makerelease session (2026-11-28):
- Pin a4ec955. Layout like makerelease's `amiga/vendor/up-mcc` (git submodule).
- The Cycle popup reopen bug (fork: `aacycle_open_popup` returns early while `d->popup` is set, so a second
  open is a no-op) is fixed upstream in fedcd4f / 1a415ab, `src/class/mui_aacycle_class.c:202-215`; popup
  open/close moved out of event dispatch.
- Open caveat: the Popimage / Imageadjust / Poppen / Floattext / ByteRun1 demo rig checks on a4ec955 are not
  done yet. Selecta does not use those classes today, so this caveat does not block Selecta's rig check, but
  the pin should move forward if makerelease finds a defect there.

## 1. Method

### 1.1 Options

| Method | Drift risk | Host build (headers, tests) | Amiga cross build | Update cost |
|---|---|---|---|---|
| git submodule (recommended) | none: Selecta cannot hold local edits without a visible dirty submodule | source present | source present | `git -C third_party/up-mcc checkout <sha>` + commit the pointer |
| vendored copy | high: this is exactly how the fork drifted (4 local commits, 0 upstream) | yes | yes | manual copy per update |
| git subtree | medium: local edits are possible and silent, `subtree push` rarely happens | yes | yes | `subtree pull` merges, conflicts land in Selecta |

### 1.2 Recommendation: git submodule at `third_party/up-mcc`, pinned at a4ec955

Reasons:
- RULES.md rule 5 "Adapt, never fork": third-party code sits in `third_party/`, Selecta adapts at the edge,
  fixes go upstream. `third_party/libopenmpt` and nuade already follow the submodule pattern.
- makerelease uses the same layout (`amiga/vendor/up-mcc`), so both consumers pin the same tree and one fix
  serves both.
- A submodule makes every local edit visible (`git status` shows ` M third_party/up-mcc`), so a Selecta patch
  cannot hide. Rule for the submodule: no commits inside it from Selecta; a change goes to a branch on
  spotUP/up-mcc, a PR, merge, then Selecta moves the pin.
- Path name: `third_party/up-mcc` (Selecta convention) rather than `amiga/vendor/up-mcc`, because the host
  build and host tests use it too, not only Amiga. The inner layout is identical to makerelease's checkout.

### 1.3 Conflict with the 2026-11-22 decisions (flag for Johan)

The consumer design `thoughts/shared/design/2026-11-22-selecta-consumes-up-mcc.md` (Q1, section 2.2) and the
I1490 row say: "Selecta fetches built .mcc (no source in Selecta)", via GitHub release `UP-MCC-<ver>.lha`
pinned by sha256, and section 2.2 rejects both FetchContent of source and a submodule. The new instruction
(submodule, source) reverses that. Reconciliation used by this plan:
- Now: the submodule is the source of truth. No up-mcc release exists (release.yml never ran, U6 tag v1.1.0
  still needs Johan's go), so the release path cannot be used today.
- Later (optional, row R9): when v1.1.0 ships, the Amiga release package may take the .mcc files from the
  release .lha instead of building them; the submodule stays for headers and host tests. This keeps Q2
  (classes load by name from `MUI:Libs/mui`) intact.
Johan must confirm this reversal; see the open decision at the end.

## 2. Inventory

Fork point: Selecta d14c8c0a0 (I1479, 2026-11-20) = up-mcc f01d951; the merge commit = up-mcc 472f9b0.
up-mcc a4ec955 has 287 commits; the fork has 4 Selecta-only commits since the fork point (subject match, 86
commits on the path checked).

### 2.1 Classes (fork `src/class` to up-mcc `src/class`)

| Fork file | MUI name | up-mcc counterpart | Note |
|---|---|---|---|
| mui_aabtn_class.c | UP-Button | btn | same tags |
| mui_aatext_class.c | UP-Text | text (+ mui_text_float, mui_text_lines, mui_ftxt) | upstream split helpers |
| mui_aapanel_class.c | UP-Panel | panel | |
| mui_aatabs_class.c | UP-Tabs | tabs | |
| mui_aabalance_class.c | UP-Balance | balance | |
| mui_aaslider_class.c | UP-Slider, UP-Progress | slider | one source, two libraries, as before |
| mui_aacycle_class.c | UP-Cycle | cycle | reopen fix fedcd4f/1a415ab; Selecta local change 5bdb708da missing upstream (2.3) |
| mui_aalist_class.c | UP-List | list (+ map/mui_aalistsel) | I1542 action strip in progress locally (2.3) |
| mui_aascroller_class.c | UP-Scroller | scroller (+ mui_aasbar) | |
| mui_aafield_class.c | UP-Field | field (+ mui_aaedit) | |
| mui_aa_class.h | (class switch) | mui_aa_class.h | same macro scheme, plus UP_MCC_STATIC_CTORS |

up-mcc-only classes Selecta does not use yet (21): aa, checkmark, colorfield, dial (Knob), dirlist, floattext,
image, imageadjust, imagedisplay, menu, menustrip, numeric, palette, penadjust, pendisplay, popstring
(Popstring + Poplist), radio, rect, scale, scrollgroup, textarea, virtgroup. `scrollgroup` is the planned
replacement for Selecta's private `plugins/ui/mui/mui_scrollgroup_class.c` (consumer design row S-b list;
not part of this resync, row R8 tracks it).

### 2.2 Other fork files

| Fork path | up-mcc counterpart | Action |
|---|---|---|
| src/mui_aa_draw.c/h, mui_aatip.c/h, mui_aa_rtg.h | same paths | take upstream |
| src/mui_gfxbase.h | same | take upstream; Selecta's private classes include it from the submodule |
| src/map/mui_aa.c/h, mui_aa_paint, mui_aatip | same + include/mcc/up_metrics.h, src/up_metrics.c | metrics renamed (section 3.2) |
| src/map/mui_theme, mui_icons | up_mcc_vendor copies + map/mui_theme_pure | symbol clash risk (section 4.3) |
| src/map/mui_fontprobe, mui_log | same; UP_SetLogHook now in up_lib.h | section 3.3 |
| src/map/up_prefs_map, up_origin, up_store, up_store_client | same + up_penspec, up_specs, mui_aasel, mui_aascr | take upstream |
| lib/classheader, libheader, up_libinit, support_lib, support_libheader, spike_class | same + support_draw*, classlib_shims, classlib_draw_shims | take upstream |
| include/mcc/up.h, up_lib.h | same + up_metrics.h | client ctor split (section 3.1) |
| prefs/up_prefs.c, docs/up.autodoc, demo/*, dist/ themes | same | take upstream |
| CMakeLists.txt | standalone `project(up_mcc C)` | needs consumer mode (section 4.1) |
| cmake/mcc_dist.cmake, mcc_check_classlibs/demo/includes.cmake (Selecta root cmake/) | up-mcc cmake/ | delete Selecta copies |
| tools/mcc_autodoc.py (Selecta root tools/) | up-mcc tools/ | delete Selecta copy |

### 2.3 Selecta-local changes and where each goes

| Change | Upstream state at a4ec955 | Decision |
|---|---|---|
| f8a0843c4 (2026-11-27) host log hook called through memcpy so GCC -Wpedantic builds mui_log.c | not present | **Carry upstream**: PR to spotUP/up-mcc (makerelease owner). Small, generic. Row R1. |
| 5bdb708da (2026-11-25) UP-Cycle answers stock MUIA_Cycle_Active / MUIA_Cycle_Entries | not present (grep for MUIA_Cycle_Active/Entries in src/class/mui_aacycle_class.c: no hit) | **Carry upstream**: PR. It is a MUI-compat feature, makerelease benefits. Row R1. Rebase onto the new popup state machine. |
| b1b33af66 (2026-11-23) UPA_Cycle_Entries optional + n==0 audit (I1496) | up-mcc d88dec0 adds a host test for empty entries | Probably covered. Row R1 verifies the doc line and the n==0 paths; carry the autodoc line upstream if missing. |
| 1931a04b0 (2026-11-23) Selecta side of API cut (SetAttrs, UP_SetLogHook, listview live flag, dead includes, I1490b S-b) | covered by up-mcc 69f1bbb / 2b82ae7 / 5c3851e | Nothing to carry. |
| I1542 AAList action strip (uncommitted, agent a6e1e77c) | not present | **Carry upstream** after I1542 merges: port to up-mcc `src/class/mui_aalist_class.c` + map/mui_aalistsel as a PR before the pointer move that drops the fork. Row R2. |
| No Selecta patch is kept inside the submodule. | | Anything Selecta-only lives in plugins/ui/mui (adapter side). |

## 3. API, tag and method differences that break callers outside plugins/shared/mcc

### 3.1 Tags and methods

All 58 `UPA_*` / `UPM_*` defines the fork has exist in up-mcc a4ec955 with the same names and values
(up-mcc has 179). No tag or method renumbering. No caller change for tags.

### 3.2 Client constructors (`include/mcc/up.h`)

up-mcc up.h:461-505: `UP_New*` (UP_NewButton, UP_NewSlider, ...) are real functions only under
`UP_MCC_LIBRARY` or `UP_MCC_STATIC_CTORS`; otherwise `UP_CLIENT_CTOR(fn, cls)` makes a static inline over
`MUI_NewObjectA(MUIC_UP_*, tags)` (UP_NewList inline at :518; `MUIC_UP_Button` = "UP-Button.mcc" at :424).
Callers: `plugins/ui/mui/mui_aawrap.c` (9 uses), `plugins/ui/mui/mui_ui.c` (2), `plugins/ui/mui/mui_scrollgroup_class.c` (1).
- Phase A (this resync): compile the MUI plugin TUs with `UP_MCC_STATIC_CTORS` (target_compile_definitions on
  `mui_map` / the MUI plugin target) so the calls still hit the statically linked classes. No source change.
- Phase B (row R9, consumer design S-d): drop the define, classes load by name from `MUI:Libs/mui`.

`mui_ui.c:6614-6622` calls `mui_aa*_class_free()`; those getters/frees still exist in up-mcc headers. In
Phase B they go away with the static link.

### 3.3 Metrics rename (`include/mcc/up_metrics.h`)

up-mcc moved the layout metrics out of `map/mui_aa.h` into `include/mcc/up_metrics.h` with `up_*` names:
`up_font_px`, `up_screen_font`, `up_metrics`, `up_metrics_aspect`, `up_rows`, `up_pixel_aspect_q8`,
`up_pixel_aspect_calls`, `up_scroller_metrics`, `up_slider_metrics`, `up_panel_gap`, `up_list_metrics`,
`up_list_delta`, type `up_metrics_t`. `map/mui_aa.h` now includes `<mcc/up_metrics.h>`.
Signature change: `up_panel_gap(int spacing, int aspect_q8, int page, ...)` replaces
`mui_aa_panel_gap(const uint32_t* token, int aspect_q8, int role, ...)`; the caller now passes the spacing
value read from the token itself and the page/role enum.

Fork symbols used outside plugins/shared/mcc that do not exist in up-mcc (18, from a word-level scan of
fork headers vs up-mcc include/src/lib; count = uses across the fork + callers): mui_aa_metrics_t,
mui_aa_font_px, mui_aa_metrics_aspect, mui_aa_rows, mui_aa_metrics, mui_aa_slider_metrics, mui_aa_list_metrics,
mui_aa_slider_t, mui_aa_screen_font, mui_aa_panel_gap, mui_aa_scroller_metrics, mui_aa_field_string_gadget,
mui_aa_list_t, mui_aa_cycle_resolve, mui_aa_scroller_t, mui_aa_list_delta, mui_aa_field_string_bg,
mui_aa_screen_font_t. The remaining mui_aa_* prototypes in map/mui_aa.h (check_plan, list_col_x/title_h/
visible/row_at/col_widths, scroller_geom/first_at, slider_plan) exist with changed types (`up_metrics_t`).

Callers (file: number of lines that hit one of those names):
- plugins/ui/mui/mui_ui.c: 7, including :942 `mui_aa_screen_font(mui_aa_font_px(rows, cols), &f)`, :1646
  `mui_aa_font_px(...)`, :1976 `mui_aa_panel_gap(g_tokens, (int)g_pixel_aspect_q8, MUI_AA_PANEL_RAISED, &gx, &gy)`
- plugins/ui/mui/map/mui_layout.c: 6
- plugins/ui/mui/map/mui_map.h: 4
- plugins/ui/mui/map/mui_icons.c: 4, map/mui_icons.h: 1
- plugins/ui/mui/map/mui_viz.c: 3, map/mui_list.c: 3, map/mui_screen.c: 1
- tests/ui/mui_aa_test.c: 71, tests/ui/mui_contract_test.c: 30, tests/ui/mui_truecolour_test.c: 2
Change: mechanical rename to the `up_*` names and types; `mui_aa_panel_gap` call sites pass the spacing
token value and the new page argument; `mui_aa_cycle_resolve` and `mui_aa_field_string_*` callers move to
the up-mcc equivalents (check each in R4 against up-mcc `src/map/mui_aa.h`). Per the api-cut design the
metrics are SDK source compiled into Selecta (row S-c); with the submodule this means Selecta compiles
`third_party/up-mcc/src/up_metrics.c` into the MUI plugin, it does not copy it.

### 3.4 Log hook

`UP_SetLogHook` moved from `map/mui_log.h` (`void*`) to `include/mcc/up_lib.h` (`APTR`).
Caller: `plugins/ui/mui/mui_ui.c:6384 UP_SetLogHook(&g_log_hook);`. Change: include `<mcc/up_lib.h>`, cast
stays implicit (`struct Hook*` to `APTR`). The host stub in Selecta tests that defines `UP_SetLogHook` must
match the `APTR` prototype.

### 3.5 Theme and icons

up-mcc's `up_mcc_vendor` target compiles its own copies of theme.c, tokens.c, cols.c, style.c and
gui_icon_pack.c. Selecta links the same names from `selecta_uimodel` / `selecta_gui`. Linking both gives
duplicate symbols (or, worse on Amiga with static archives, silent first-wins). Selecta keeps its theme logic
(api-cut decision: theme logic stays in Selecta; copies in plugins/ui/mui/map/mui_theme.c and mui_icons.c,
row S-a). Fix in section 4.1.

## 4. Build changes

### 4.1 CMake consumer mode (upstream PR, row R1)

up-mcc's root CMakeLists is a standalone project: `project(up_mcc C)`, option `SEL_AMIGA`, targets
`up_mcc_vendor`, `mui` (INTERFACE), `sel_mcc_static` (PRIVATE `UP_MCC_STATIC_CTORS`, PUBLIC `up_mcc_vendor`),
`mcc-include-check`, `check` (ALL), `up_mcc_header_check`, plus `add_subdirectory(tests)`.
`add_subdirectory(third_party/up-mcc)` as-is collides with Selecta (`check`, `mui`, test names, vendor
symbols). Add to up-mcc, as a PR:
- `option(UP_MCC_CONSUMER "built inside a consumer project" OFF)`; auto ON when
  `NOT CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR`.
- In consumer mode: no `add_subdirectory(tests)`, no `check` ALL target, no `mui` INTERFACE target when the
  consumer already has one (`if(NOT TARGET mui)`), no `up_mcc_header_check`.
- `UP_MCC_VENDOR_TARGET` cache variable: the consumer names the target that provides theme/tokens/icons
  (Selecta: `selecta_uimodel selecta_gui`); when set, `up_mcc_vendor` is not built and `sel_mcc_static`
  links the named targets instead.
- Keep target names `sel_mcc_static` and `up_mcc_dist` so Selecta callers do not change.
makerelease's consumer gets the same switch; ask its owner whether it already carries a local equivalent.

### 4.2 Selecta CMake

- `plugins/shared/CMakeLists.txt:88-89` `add_subdirectory(mcc)`: replace with
  `set(UP_MCC_VENDOR_TARGET "selecta_uimodel;selecta_gui")` + `add_subdirectory(${PROJECT_SOURCE_DIR}/third_party/up-mcc ${CMAKE_BINARY_DIR}/third_party/up-mcc)`.
- `plugins/ui/mui/CMakeLists.txt`: `mui_map` keeps linking `sel_mcc_static`; add
  `target_compile_definitions(... UP_MCC_STATIC_CTORS)` (Phase A); lines 18-19 (`sel_sdkcheck_mui_ui` include
  paths into plugins/shared/mcc) point to `third_party/up-mcc/include` and `.../src`.
- `tests/CMakeLists.txt:630` `set(MCC_DIR ...)` and its ~68 uses (631, 647-656, 789-864): the `mcc_*` host
  tests that test the package itself are deleted (up-mcc runs them in its own CI); the Selecta tests that
  test Selecta's use (`mui_contract_test`, `mui_aa_test`, `mui_tagmap_test`, `mui_truecolour_test`) point
  `MCC_DIR` at `third_party/up-mcc`. The `mcc-dist-layout` test (870-871) moves upstream or reads the
  submodule's `cmake/mcc_dist.cmake`.
- Delete Selecta `cmake/mcc_dist.cmake` (MCC_ROOT at line 7), `cmake/mcc_check_classlibs.cmake`,
  `cmake/mcc_check_demo.cmake`, `cmake/mcc_check_includes.cmake`, `tools/mcc_autodoc.py`; their up-mcc copies
  run inside the submodule.
- `.github/workflows/ci.yml:108-130`: the `up_mcc_dist` target name stays; the dist path changes from
  `build/amiga/plugins/shared/mcc/dist` to `build/amiga/third_party/up-mcc/dist`; checkout step adds
  `submodules: recursive` (check whether it already does for libopenmpt).

### 4.3 Amiga dist layout

The release package keeps the current layout: `MUI:Libs/mui/UP-<Name>.mcc` (11 classes today, plus any
new ones up-mcc builds), `Libs:up-mcc.library`, the UP prefs program, themes from `dist/`. Built by up-mcc's
own `cmake/mcc_dist.cmake` through the `up_mcc_dist` target. Phase A still links the classes statically into
the MUI plugin, so the .mcc files are shipped but not yet required at run time (same as today). Phase B
(R9) makes them required and adds the start-up probe with requester from the consumer design.

### 4.4 MUI 3.8 only

up-mcc targets MUI 3.8 (same class scheme as the fork, `mui.h` from the MUI 3.8 SDK). R3 checks that no
up-mcc class Selecta links calls a MUI 4/5-only tag or method (grep `MUIA_`/`MUIM_` in the 11 classes against
the 3.8 `mui.h`). No MUI 4/5 dependency enters Selecta.

### 4.5 Players loaded on demand

Unaffected. The MCC package is UI code linked into the MUI UI plugin; it contains no replayer and links no
player. Players keep loading as LoadSeg plugins (I427e). The resync changes no player target, no plugin
loader and no executable's link line apart from the MUI plugin's include paths.

### 4.6 Build rule for every row

Every build runs through the queue, and only after Johan gives a go:
`~/.claude/bin/buildq --purpose "<session>: <task>" --result <scratchpad>/<task>.rc -- nice -n 19 cmake --build <dir> -- -j3`.
One build per app in the queue: Mac and Amiga builds of the MUI plugin are folded into one owner per row.

## 5. Ordered implementation rows

Each row is one agent. Rows R1-R2 are on spotUP/up-mcc (PR, merge by its owner); R3-R7 on Selecta main.
R4+ start after I1542's MUI twin merges (same folder).

| Row | Model | Work | Done when |
|---|---|---|---|
| R1 upstream prep | sonnet | PRs to spotUP/up-mcc: (a) CMake consumer mode (4.1); (b) f8a0843c4 memcpy log hook; (c) 5bdb708da stock MUIA_Cycle_* on the new popup code; (d) b1b33af66 doc line if missing. Host tests in up-mcc. | PRs merged; new pin sha recorded in ledger |
| R2 I1542 upstream | sonnet | Port the merged I1542 AAList action strip to up-mcc list class + host test, PR. | merged; pin sha updated |
| R3 MUI 3.8 audit | sonnet | Grep the 11 used classes for non-3.8 MUIA_/MUIM_; report. Read-only. | report in agent-reports/ |
| R4 submodule + metrics rename | opus | Add submodule `third_party/up-mcc` at the pin; CMake 4.2; `UP_MCC_STATIC_CTORS`; rename callers of section 3.3 (mui_ui.c, map/mui_layout.c, mui_map.h, mui_icons.c/h, mui_viz.c, mui_list.c, mui_screen.c); log hook 3.4; theme vendor switch 3.5. Switch the add_subdirectory to the submodule; leave the fork files in place until R6. Host build + type-check through buildq after Johan's go. | Mac host build green, MUI plugin builds for 68020 |
| R5 tests | sonnet | tests/CMakeLists.txt MCC_DIR; rename in mui_aa_test.c (71), mui_contract_test.c (30), mui_truecolour_test.c (2); delete package-only mcc_* tests. Affected tests only, 2 workers, nice 19. | affected ctest green |
| R6 remove fork | sonnet | `git rm -r plugins/shared/mcc cmake/mcc_dist.cmake cmake/mcc_check_*.cmake tools/mcc_autodoc.py`; CI path 4.2; grep for any leftover `plugins/shared/mcc` reference (code, cmake, CI, docs). | grep clean; CI config updated |
| R7 rig check | opus | Rig check list below. | all PASS, findings in ledger |
| R8 private scrollgroup | sonnet | Replace plugins/ui/mui/mui_scrollgroup_class.c with UP-Scrollgroup (consumer design). Separate row, after R7. | rig check of scrolling windows |
| R9 by-name (Phase B) | opus | Drop UP_MCC_STATIC_CTORS, by-name load, start-up probe + requester, optional release .lha source (1.3). Needs Johan go and v1.1.0 decision. | rig check with .mcc in MUI:Libs/mui only |

### Rig check (R7)

Rig 2, `rig.py start --emu amiberry --ram 256 --purpose "<session>: upmcc resync rig check"` (check the rig
memory note on fs-uae vs amiberry before starting), silent (no `--sound`), real song
`virgill-that_meme_again.mod`. Stop the rig and delete its build dir at the end. Every MUI window:
1. Main window, full screen default: player band (buttons, sliders, progress), tabs, list, balance drag.
2. Play virgill-that_meme_again.mod: progress moves, time text updates, pause/next/previous.
3. Every UP-Cycle in every window: open, pick, close, **open again** (the reopen fix), keyboard pick.
4. Library / playlist list: scroll (scroller), select, I1542 action strip buttons, column titles.
5. Search field (UP-Field): type, delete, enter.
6. Preferences window(s): every tab, every cycle/slider/field, save, reopen.
7. About / info / requester windows; tooltips (mui_aatip) on hover.
8. Compact modes (D-M4-3) switch and back.
9. Theme change: every window repaints (retheme list), no stale colours.
10. RTG and AGA screen modes per the RTG note (rig 2 UAE).
11. Quit: no Enforcer/MuForce hit, up-mcc.library open count back to 0.
PASS = every step works with no visual regression against a pre-resync shot of the same window; FAIL shots stay
until the fix lands.

## Open decisions for Johan

- Confirm the reversal of 2026-11-22 Q1 / section 2.2 (source submodule now, release .lha optional later).
- Go for every build (R4, R5, R7).
- R9 timing and the v1.1.0 tag (U6).
