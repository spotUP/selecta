---
date: 2026-11-22
author: spotUP
status: draft
implements: I1490b (design only)
related:
  - thoughts/shared/design/2026-11-06-mui-mcc-package.md (section 0 "One class source, two consumers", 8.2-8.5, 9)
  - thoughts/shared/design/2026-11-22-up-mcc-full-component-set.md (I1491; 2.4 Scrollgroup, 2.6 Listview)
  - agent-reports/I1490a-mcc-standalone.md (up-mcc main 54abbf9)
  - cmake/amissl_sdk.cmake (the fetch pattern this design reuses)
  - thoughts/spot/todos.md rows I1490, I1491
---

# Selecta consumes UP-MCC as built libraries (I1490b)

Johan's decision (2026-11-22): Selecta fetches built `.mcc`, no MCC source in Selecta. This document says how, and when
`plugins/shared/mcc` leaves Selecta.

Notation: "verified" = read in this session from Selecta main e2f8aa3c or the up-mcc repo via `gh api`. "unverified" =
from memory or another doc.

## 0. What changes in the invariant

The 2026-11-06 invariant "one class source, two consumers" (Selecta links `sel_mcc_static`, the `.mcc` files ship from
the same object list) is replaced by:

**One class source, one artefact, every consumer opens it by name.** The class code lives only in up-mcc. Selecta,
like any third-party MUI program, creates objects with `MUI_NewObject(MUIC_UP_Button, ...)` and MUI loads
`UP-Button.mcc` from disk on first use. This is also the "players loaded on demand, never linked into executables" rule
applied to UI classes. The test coverage argument of the old invariant moves with it: class tests run in up-mcc against
the code users run; Selecta tests only its own use of the public API.

## 1. Facts this design rests on (verified)

- Selecta coupling today: `mui_map` links `sel_mcc_static` (plugins/ui/mui/CMakeLists.txt:7). `mui_ui.c` calls the 11
  in-process class getters `mui_aa*_class()` / `mui_aa*_class_free()` and `UP_NewBalance`; the other constructors go
  through `mui_aawrap.c` -> `UP_New*` (defined in the class sources, e.g. mui_aabtn_class.c:404).
- Beyond the classes, Selecta calls about 30 internal mcc functions: `mui_theme_*` (decide, resolve, live_now,
  apply_live, token, tokens_set, init, request, pick_pen, look_for, hook, bg_spec), `mui_icon_*` (id, name, resolved,
  palette), `mui_aa_*` metrics (row, font_px, slider_metric, panel_gap, list_metric, list_delta, metrics_aspect,
  screen_font, scrollgroup_new), `mui_fontprobe_reset`, `mui_font_file_add`, `aatip_drop`, `aa_trace_set`,
  `aa_retheme_all`, `aa_live`, plus `mui_aa_draw.h` paint helpers (listview, scrollgroup) and `mui_gfxbase.h`
  (canvas, vizarea). None of these is in the public `mcc/up.h` / `up_lib.h` API today.
- up-mcc already has: SFD-generated `proto/up-mcc.h` + inline stubs, `up-mcc.library` with `UP_ThemeLoad/Reload/
  SetTokens/Tokens/Attach/Detach/Objects`, `UP_IconFind`, `UP_SetFontFile` (package doc 8.4); `$VER` and
  `MUIA_Version` per class (8.5).
- up-mcc has no releases, no CI workflow (gh api: releases = 0, `.github/workflows` 404), and no Amiga build has been
  run there yet (I1490a: configure only).
- Selecta CI has a host job and an `amiga-68020` job in `liv2/amiga-gcc@sha256:5704...` (.github/workflows/ci.yml).
- Selecta already fetches a pinned Amiga SDK at configure time: `cmake/amissl_sdk.cmake` (pinned URL + SHA256,
  `file(DOWNLOAD ... EXPECTED_HASH)`, `file(ARCHIVE_EXTRACT)` of an `.lha`, offline overrides `-DAMISSL_SDK_LHA=` and
  `-DAMISSL_SDK=`). Reuse it; do not invent a new mechanism.

## 2. Answer (1): what Selecta needs, and where it comes from

### 2.1 The artefact

up-mcc publishes one GitHub release per version: `UP-MCC-<x.y.z>.lha`, Aminet-style layout:

```
UP-MCC/Libs/mui/UP-*.mcc          the class libraries (11 now, I1491 adds the rest)
UP-MCC/Libs/up-mcc.library        support library (token store, icons, fonts, retheme)
UP-MCC/Prefs/...                   .mcp / prefs (package doc 9)
UP-MCC/Developer/include/mcc/      up.h, up_lib.h, per-class headers
UP-MCC/Developer/include/proto/    sfdc output (proto, inline, clib, pragmas)
UP-MCC/Developer/sfd/up-mcc_lib.sfd
UP-MCC/Docs/                       AutoDocs
UP-MCC/VERSION                     x.y.z + git sha
```

The release workflow in up-mcc builds it in the same `liv2/amiga-gcc` image digest Selecta pins, and attaches the
`.lha` plus its sha256.

### 2.2 Build time

New `cmake/up_mcc_sdk.cmake`, a copy of the `amissl_sdk.cmake` shape:

- `UP_MCC_VERSION`, `UP_MCC_SHA256`, `UP_MCC_URL` (release asset). Pin bump = one commit changing two lines.
- Extracts to `${CMAKE_BINARY_DIR}/third_party/up-mcc/` (build tree, never committed, git-ignored by being in build/).
- Overrides: `-DUP_MCC_LHA=<file>` (offline, hash still checked) and `-DUP_MCC_SDK=<dir>` (an up-mcc local build's
  dist dir, for working on a class and Selecta at once; no hash check, prints a warning).
- Exposes `up_mcc_sdk` INTERFACE target: include dir `Developer/include` only. Host and Amiga both use it; the host
  build needs headers only (section 3).
- Exposes `UP_MCC_LIBS_DIR` for packaging (2.3).

Not chosen: CMake FetchContent/ExternalProject of up-mcc source (puts class source back into Selecta's build and keeps
static linking, the thing the decision removes); git submodule of built artefacts (binaries in git, a second repo
to keep in step, no hash pin beyond the commit).

### 2.3 Run time (Amiga)

- Selecta opens `up-mcc.library` (version >= pinned major) at start and creates every UP object by name.
- A start-up probe creates one object per class it uses and reads `MUIA_Version`; on failure Selecta opens a plain
  MUI requester naming the missing or too-old file and exits cleanly (no crash, no partial UI). Text UI is unaffected.
- Packaging: Selecta's Amiga archive carries the pinned `Libs/mui/UP-*.mcc` and `Libs/up-mcc.library` (MIT, may be
  redistributed) plus an Installer step that copies them to `MUI:Libs/mui/` and `LIBS:` only when the installed
  `$VER` is older. Rig staging copies the same files.
- Unverified, checked in row S7: whether MUI 3.8 also searches `PROGDIR:Libs/mui/` (would allow a no-install drawer
  run), and that `MUI_CreateCustomClass(NULL, MUIC_UP_Listview, ...)` subclassing an external class by name works on
  3.8 (it is documented MUI behaviour; not yet seen on the rig).
- RAM: 11+ separately loaded libraries cost more than one static archive. I1491a (slim, ~51 KB -> ~2 KB per class) is
  what makes this acceptable on the 68020 tier; S1 waits for it (decision Q5).

### 2.4 Theme tokens

Selecta's `src/uimodel` tokens are the source of truth for Selecta's look; up-mcc vendored copies only give
standalone defaults. Selecta pushes its token values with `UP_ThemeSetTokens` at start and on theme change (the
function exists). The token ID list is a contract: a host test in Selecta asserts `UPTOK_END_` and each
`UPTOK_<id>` in the fetched `up.h` equals `SEL_GUI_TOKENS`. Adding a token in Selecta therefore needs an up-mcc
release first; the test fails loudly otherwise.

## 3. Answer (2): the three tests that read class sources

| Test | Reads | Fate |
|---|---|---|
| `mui_tagmap_test` (372 lines, 4 MCC refs) | Selecta's `map/mui_aatagmap.c` against `mcc/up.h`; includes `src/class`, `src/map`, `include/mcc` | **Stays in Selecta, headers only.** It is the consumer contract test (spec -> tags). Include dir becomes `up_mcc_sdk`; drop `src/class` and `src/map`; the path probes at :343-349 go. |
| `mui_contract_test` (4743 lines, 27 MCC refs) | `mui_ui.c` + `MCC_SRC` / `MCC_CLASS` source greps | **Split.** Cases that assert on `mui_ui.c` stay. Cases that grep class sources move to up-mcc's tests as checks of its own sources (or are dropped where up-mcc already has an equivalent). Cases that need tag names read the fetched headers. |
| `mui_aa_test` (1305 lines, 35 MCC refs) | `AA*_SOURCE` (11 class files), `AADRAW_SOURCE`, `MUI_CMAKE` plus Selecta `UI_SOURCE`, `DESKTOP_SOURCE`, `TEXT_UI_SOURCE`, `UIMODEL_FEATURES_SOURCE`, `LISTVIEW_SOURCE` | **Split** the same way: class-source cases move to up-mcc; UI parity cases (mui_ui vs desktop vs text, listview) stay. `MUI_CMAKE` cases go. |

Everything else in tests/CMakeLists.txt that links `sel_mcc_static` or uses `MCC_DIR` (`mcc_log_test`,
`mcc_link_test`, `mcc_font_list_test`, `mcc_support_api_test`, `mcc_shared_store_test`, `mcc_origin_test`,
`mcc_lib_init_test`, `mcc_prefs_test`, `mui_fontprobe_test`, `mui_truecolour_test`, `mcc-classlibs-source`, the demo
check) is already vendored in up-mcc (10 test files, verified) and is deleted from Selecta in S8.
`mcc-include-check` is replaced by a Selecta consumer check: files under `plugins/ui/mui` may include only
`mcc/*.h` and `proto/up-mcc.h` from the SDK, nothing from up-mcc internals.

Host build of `mui_ui.c` (contract test compiles it): a small Selecta test shim implements the `up_lib.h` functions
and by-name creation against the existing host MUI fakes. This is test glue, not class source.

## 4. Answer (3): Selecta's private classes

Five private classes are compiled into `sel_plugin_mui_ui` (plugins/ui/mui/CMakeLists.txt:22), not three:

| Class | Lines | Fate |
|---|---|---|
| `mui_scrollgroup_class.c` | 163 | **Replaced** by `UP-Scrollgroup.mcc` (I1491d promotes it, adds horizontal scroller). Selecta deletes its copy in S4b; `mui_aa_scrollgroup_new` callers (4) switch to `MUI_NewObject(MUIC_UP_Scrollgroup, ...)`. |
| `mui_listview_class.c` | 84 | **Stays private** (Song menu RAWKEY is Selecta behaviour, I1491 2.6) but becomes a by-name subclass of `UP-Listview.mcc` (I1491d) and loses its `mui_aa_draw.h` use. |
| `mui_canvas_class.c` | 873 | Stays private (cover / art painting). Uses only `mui_gfxbase.h`, which moves into Selecta (it is a 1-symbol GfxBase shim). |
| `mui_vizarea_class.c` | 256 | Stays private (visualiser). Its `map/mui_aa.h` metric use goes through the public API chosen in S2. |
| `mui_keys_class.c` | 176 | Stays private; no mcc dependency. |

No I1491 class replaces canvas, vizarea or keys: they are Selecta behaviour, not stock MUI 3.8 components.

## 5. Answer (4): CI and offline

- up-mcc gets CI: host ctest (exists, 22/22) plus an Amiga build in the same container digest, and a release job on
  tag that uploads `UP-MCC-<ver>.lha` + sha256.
- Selecta host CI job: configure downloads the pinned `.lha` (headers only used). Selecta amiga-68020 job: same
  download; builds `sel_plugin_mui_ui` against the headers; vamos rows unchanged.
- GitHub release outage or offline laptop: `-DUP_MCC_LHA=<cached file>` (hash checked). Once downloaded, the
  build-tree copy is reused by every reconfigure (same as AmiSSL), so offline work after the first configure needs
  nothing.
- Working on a class and Selecta together: build up-mcc locally, configure Selecta with `-DUP_MCC_SDK=<up-mcc
  build>/dist`. CI never uses this path.

## 6. Answer (5): migration rows

Rule until S8: `plugins/shared/mcc` in Selecta is frozen (decision Q3). A class fix lands in up-mcc first; if Selecta
needs it before S8, the same commit is cherry-picked into the frozen copy and named as such.

| Row | Repo | Model | Work | Depends |
|---|---|---|---|---|
| S1 | up-mcc | sonnet | First Amiga build in up-mcc, CI workflow (host + amiga container), release job producing `UP-MCC-<ver>.lha` + sha256 with the 2.1 layout; tag v1.0.0. | I1490a (done), I1491a (Q5) |
| S2 | up-mcc + Selecta | Opus design, sonnet build | API cut: classify each of the ~30 internal symbols in section 1 as (a) public support-library function (add to SFD + `up_lib.h`), (b) class attribute (`get()` on the object), (c) Selecta-owned (moves into `plugins/ui/mui/map`, e.g. theme decide/resolve if only Selecta uses it), or (d) dropped. Add client macros so `UP_New*` are `MUI_NewObjectA(MUIC_UP_*, tags)` for by-name users. Release v1.1.0. | S1 |
| S3 | Selecta | sonnet | `cmake/up_mcc_sdk.cmake` (amissl pattern), `up_mcc_sdk` target, token contract test (2.4). | S1 |
| S4a | Selecta | sonnet | `mui_ui.c`, `mui_aawrap.c`, vizarea, listview: by-name creation, drop the 11 `mui_aa*_class()/_free()` calls, start-up probe + requester (2.3), `UP_ThemeSetTokens` push, `mui_gfxbase.h` into Selecta. Link `up_mcc_sdk` instead of `sel_mcc_static` in `mui_map` and the plugin. | S2, S3 |
| S4b | Selecta | sonnet | Delete `mui_scrollgroup_class.c`, use `UP-Scrollgroup.mcc`; listview subclasses `UP-Listview.mcc`. | S4a, I1491d released |
| S5 | Selecta (+ up-mcc for moved cases) | sonnet | Test split per section 3: host shim, tagmap headers-only, contract/aa cases split, consumer include check replaces `mcc-include-check`. | S3; lands with S4a |
| S6 | Selecta | sonnet | Packaging: Amiga archive + Installer step + rig staging copy the pinned libs (2.3). | S3 |
| S7 | Selecta | sonnet, one rig run | Rig 2 `--ram 256`, silent, purpose `"Selecta I1490b: UI from fetched UP-MCC"`, real song: full UI opens with classes loaded from `MUI:Libs/mui`; remove one `.mcc` -> requester, no crash; older `$VER` -> requester; check the two unverified MUI 3.8 points in 2.3. Rig stopped after. | S4a, S5, S6 (S4b may follow in its own batch) |
| S8 | Selecta | sonnet | Remove `plugins/shared/mcc`, `sel_mcc_static`, the mcc tests and `cmake/mcc_*` scripts that only served it. Gate: `grep -rn "plugins/shared/mcc\|sel_mcc_static\|MCC_DIR"` over CMake files is empty AND `cmake --build --target help` lists no `sel_mcc_static` / `up_mcc_*` target (count from the target list, not grep alone). | S7 PASS, both Selecta CI jobs green on main |

**Removal point:** S8, i.e. after S4a + S5 + S6 are merged, the S7 rig run passes, and Selecta's host and amiga-68020
CI jobs are green on main with the fetched SDK. Not before.

Builds in every row go through `~/.claude/bin/buildq --purpose "<session>: <row>" -- nice -n 19 <build>` and only
after Johan's go.

## 7. Risks

- The S2 API cut is the real work: 30 internal symbols, some of which are Selecta logic living in mcc by accident. Wrong
  classification puts Selecta behaviour into a public API that is hard to remove later (major bump).
- Token ID coupling makes every new Selecta token an up-mcc release. Acceptable at current rate; the contract test
  makes it visible.
- Another program may install an older `UP-*.mcc` into `MUI:Libs/mui`; the version probe turns that into a clear
  message, not a crash.
- The frozen copy can still drift if a fix is made only in Selecta; the freeze rule plus S8 bounds the window.

## 8. Decisions for Johan (veto)

- Q1 Fetch mechanism: pinned release `.lha` + sha256 at configure time, AmiSSL pattern (recommended) / FetchContent of
  up-mcc source at a pinned tag / git submodule of built artefacts.
- Q2 Runtime: classes opened by name from disk (recommended, matches "loaded on demand") / a fetched static link
  library linked into Selecta.
- Q3 Freeze Selecta's `plugins/shared/mcc` now, fixes go to up-mcc first (recommended) / keep editing it until S8.
- Q4 Install: Selecta archive bundles the libs and its Installer copies them when newer (recommended) / user installs
  UP-MCC separately / drawer-local `PROGDIR:Libs/mui` (only if S7 shows MUI 3.8 searches it).
- Q5 First release after I1491a slim lands (recommended, RAM on 68020) / release the current 11 classes now.
