---
date: 2026-11-22
author: spot
row: I1490b-S2
status: draft (awaiting Johan veto)
parent: thoughts/shared/design/2026-11-22-selecta-consumes-up-mcc.md (section S2)
tags: [mui, mcc, up-mcc, api, amiga]
---

# up-mcc public API cut (I1490b-S2)

Decides, for every internal `plugins/shared/mcc` symbol that `plugins/ui/mui/**/*.c` uses, whether it
becomes public up-mcc API, moves into Selecta, or is dropped. Design only; no code changed.

## Constraints

- Selecta opens classes by name (`MUI_NewObjectA("UP-Button.mcc", tags)`) from `MUI:Libs/mui`.
- Selecta reaches `up-mcc.library` only through its SFD LVOs (`dist/sfd/up-mcc_lib.sfd`, bias 30) and
  the public headers `include/mcc/up.h` + `up_lib.h`. No `INST_DATA`, no class globals, no static link.
- 68020 baseline, integer math in hot paths (metrics already integer; Q8 aspect).
- Host builds (mui_map, contract tests) have no Amiga runtime: anything mui_map needs on host must be
  plain C that Selecta compiles itself.

## Method

The symbol list comes from the `#include` list of `plugins/ui/mui/**` against `plugins/shared/mcc`
headers (13 headers: 9 class headers, `map/mui_theme.h`, `mui_fontprobe.h`, `mui_log.h`,
`map/mui_icons.h`, `map/mui_aa.h`, `mui_aa_draw.h`, `mui_aatip.h`, `mui_gfxbase.h`,
`class/mui_aa_class.h`), then each header's declarations were matched against call sites, then
definition sites were checked so symbols Selecta already defines itself are excluded.

Excluded because Selecta already defines them (no change): `mui_theme_decide/live_now/hook/init`
(static in mui_ui.c), `mui_icon_id/name/resolved` (map/mui_iconmap.c), `mui_aa_scrollgroup_new`,
the `mui_aa*_new` wrappers (mui_aawrap.c), `mui_*_tags` (map/mui_aatagmap.c), `*_spec_l1`
(map/mui_text.c), `mui_aapanel`, `mui_aatext*` helpers in mui_ui.c.

## Decision table

Legend: PUB = public up-mcc API; SEL = Selecta-owned (moves into plugins/ui/mui); DROP = removed.

| # | Internal symbol (call sites) | Decision | Replacement / public form | Release |
|---|---|---|---|---|
| 1 | `UP_New{Button,Text,Slider,Progress,Cycle,Tabs,Scroller,Field,Panel,Balance}` (mui_aawrap.c; `UP_NewBalance` mui_ui.c:5799,5801) | PUB (re-shaped) | `#define MUIC_UP_Button "UP-Button.mcc"` etc. in up.h; `UP_NewX(tags)` becomes a client inline `MUI_NewObjectA(MUIC_UP_X, tags)` | v1.1.0 |
| 2 | `UP_NewList(tags, Object** list_out)` (mui_aawrap.c) | PUB (re-shaped) | Same name and signature, client inline in up.h that builds `MUIC_UP_List` + `MUIC_UP_Scroller` group | v1.1.0 |
| 3 | 9 `*_class_free()` calls (mui_ui.c:6061-6069) | DROP | MUI closes by-name classes itself at `MUI_DisposeObject(app)` | - |
| 4 | `mui_aabtn_set_caption(obj, s)` (~16 sites, mui_ui.c) | PUB (attribute) | `UPA_Button_Caption` becomes ISG; `SetAttrs(obj, UPA_Button_Caption, s, TAG_DONE)`. Class keeps InitChange/ExitChange relayout on set | v1.1.0 |
| 5 | `mui_aabtn_set_on(obj, on)` | PUB (attribute) | New `UPA_Button_On` (IS, BOOL) | v1.1.0 |
| 6 | `mui_aabtn_set_alt(obj, alt)` | PUB (attribute) | New `UPA_Button_Alt` (IS, BOOL; shows AltIcon) | v1.1.0 |
| 7 | `mui_aatext_set(obj, s)` (4 sites) | DROP | Inline `SetAttrs(obj, UPA_Text_Contents, s, TAG_DONE)` (attribute already public, ISG) | - |
| 8 | `mui_font_file_add(path)` (mui_ui.c:1064) | PUB (exists) | `UP_SetFontFile(STRPTR)` LVO | v1.0 (exists) |
| 9 | `mui_theme_tokens_set(tokens)` (mui_ui.c:1046) | PUB (exists) | `UP_ThemeSetTokens(const ULONG*, ULONG n)` LVO | v1.0 (exists) |
| 10 | `mui_theme_tokens()` (mui_ui.c:1047) | DROP in Selecta | Selecta keeps its own token array it pushed in row 9 (single source: Selecta's txt_theme). `UP_ThemeTokens()` LVO remains for other clients | - |
| 11 | `aa_retheme_all()` (mui_ui.c:1089) | DROP | `UP_ThemeSetTokens` must retheme all live objects (`UP_ThemeAttach` registry). Unverified: current lib behaviour not confirmed; up-mcc row U4 makes it so | v1.1.0 (behaviour) |
| 12 | `mui_fontprobe_reset()` (mui_ui.c:1098) | DROP | Same: `UP_ThemeSetTokens` / `UP_SetFontFile` reset the font probe inside the library | v1.1.0 (behaviour) |
| 13 | `aa_trace_set(void (*)(const char*))` (mui_ui.c:5831) | PUB (new LVO) | `VOID UP_SetLogHook(struct Hook* hook)` (hook gets `STRPTR` in A1; NULL = off). Hook, not a C function pointer, so it is register-ABI safe across the library boundary | v1.1.0 |
| 14 | `aatip_drop(NULL)` (mui_ui.c:901, screen close) | DROP | Classes already call `aatip_drop(obj)` on MUIM_Cleanup/Hide (aabtn:91,374; aafield:87,311; aaslider:89), and Cleanup runs before screen close. Rig check in S4a; fallback LVO `VOID UP_TipDrop(VOID)` | - (fallback v1.1.x) |
| 15 | `aa_live(obj)` (mui_listview_class.c:38, Selecta private class) | SEL | listview tracks its own setup flag (set in MUIM_Setup, clear in MUIM_Cleanup) | - |
| 16 | `mui_theme_resolve(txt_theme*, env, arg)` (mui_ui.c:1065) | SEL | Move map/mui_theme.c logic into `plugins/ui/mui/map/mui_theme.c` (Selecta look from desktop tokens / txt_theme) | - |
| 17 | `mui_theme_request(env, path)` (mui_ui.c:479) | SEL | Same move | - |
| 18 | `mui_theme_apply_live(ops, env, arg)` (mui_ui.c:1099, 6138) | SEL | Same move; its body ends in `UP_ThemeSetTokens` (row 9) | - |
| 19 | `mui_theme_look_for(role, tokens, look*)` (mui_ui.c:1049) | SEL | Same move | - |
| 20 | `mui_theme_pick_pen(rgb, n, tokens)` (mui_ui.c:1044) | SEL | Same move | - |
| 21 | `mui_theme_bg_spec(rgb, out, cap)` (mui_ui.c:1772) | SEL (copy) | Selecta copy of the 10-line MUI spec formatter; classes keep theirs. Duplication accepted: it is a boundary, not shared logic | - |
| 22 | `mui_icon_palette(tokens, themed, out[12])` (pens) | SEL | Move to `plugins/ui/mui/map/mui_icons.c` (no class uses it) | - |
| 23 | `mui_model_icon_h(aspect)` (screen) | SEL | Same move | - |
| 24 | `mui_button_width(label, icon_only, aspect)` (sidebar, layout) | PUB (SDK source) | Must match aabtn sizing: ships in the metrics source unit (row 25) | v1.1.0 |
| 25 | Metrics: `mui_aa_font_px`, `mui_aa_screen_font`, `mui_aa_metrics_aspect`, `mui_aa_rows`, `mui_pixel_aspect_q8`, `mui_aa_panel_gap`, `mui_aa_slider_metrics`, `mui_aa_list_metrics`, `mui_aa_list_delta` (mui_ui.c:876,973,1005,1566,1841; layout, list, viz, screen) | PUB (SDK source) | `Developer/include/mcc/up_metrics.h` + `Developer/src/up_metrics.c` (integer only, no Amiga deps) in the up-mcc SDK archive; Selecta compiles it for host and Amiga; classes compile the same file. Names keep `mui_aa_*` prefix renamed to `up_*` | v1.1.0 |
| 26 | `mui_aabtn_minmax` (only named in a mui_map.h comment) | DROP | Comment fix only | - |
| 27 | Spec/hook types `mui_aa*_spec`, `mui_aalist_hooks/cell_hook/row_hook/cols` | SEL (spec structs) / PUB (list hooks) | Spec structs are Selecta's tag-building input: move to mui_aawrap.h. List hook types already have UPA_List_* hook attributes in up.h; Selecta uses those | v1.0 (exists) |
| 28 | Metric types `mui_aa_metrics_t/slider_t/list_t/screen_font_t` | PUB (SDK source) | In up_metrics.h with row 25 | v1.1.0 |
| 29 | Theme types `mui_theme_role/look/live_ops` | SEL | Move with rows 16-20 | - |
| 30 | `mui_gfxbase.h` (GfxBase macro to sel_mui_GfxBase; mui_ui.c, canvas, vizarea) | SEL | Copy into plugins/ui/mui | - |
| 31 | `class/mui_aa_class.h` (AA_CLASS_CREATE shim for Selecta private classes) | SEL | Replace with direct `MUI_CreateCustomClass` in the 3 private classes (shim is 31 lines; no copy needed) | - |
| 32 | `mui_aa_draw.h` include in mui_scrollgroup_class.c | DROP | Include unused; delete it | - |
| 33 | `mui_aa_draw.h` in mui_ui.c, listview | DROP / SEL | Whatever survives after rows 11, 15 (expect nothing); if a draw helper remains, copy it into Selecta | - |

Count: 33 rows. 10 PUB (3 existing, 7 new or re-shaped), 14 SEL, 9 DROP.

## Implementation order

### up-mcc side (repo github.com/spotUP/up-mcc), ships as v1.1.0

- U1. up.h: add `MUIC_UP_*` name macros for all 11 classes; turn `UP_New*` into client inlines over
  `MUI_NewObjectA` (rows 1, 2). Keep the static constructors only inside the class build.
- U2. Button: `UPA_Button_Caption` ISG, new `UPA_Button_On` and `UPA_Button_Alt` (IS), with relayout on
  set (rows 4-6). Add tests to the class contract test.
- U3. New LVO `UP_SetLogHook(struct Hook*)` appended to the SFD (row 13). Appending keeps v1.0 LVOs
  stable.
- U4. `UP_ThemeSetTokens` and `UP_SetFontFile` retheme every attached object and reset the font probe
  (rows 11, 12). First verify what v1.0 already does; this row may be only a test.
- U5. Split metrics into `include/mcc/up_metrics.h` + `src/up_metrics.c` with `up_*` names, integer
  only, no Intuition/MUI includes; classes use it; ship both in the SDK archive (rows 24, 25, 28).
  Host test: same outputs as today's `mui_aa_*` for the existing ctest vectors.
- U6. Version bump to 1.1 in SFD and lib, tag `up-mcc-1.1.0`, release archive (classes, library,
  Developer/include, Developer/src/up_metrics.c, SFD, fd, protos).

### Selecta side (this repo), after v1.1.0 exists

- S-a. Move theme logic (rows 16-20, 29), icon helpers (rows 22, 23), bg_spec copy (row 21),
  gfxbase (row 30), spec structs (row 27) into plugins/ui/mui. Pure moves; host tests must stay green
  while still linking sel_mcc_static.
- S-b. Replace setters with SetAttrs (rows 4-7), aa_trace_set with UP_SetLogHook (row 13),
  listview own setup flag (row 15), AA_CLASS_CREATE with MUI_CreateCustomClass (row 31), delete dead
  includes and comment (rows 26, 32, 33).
- S-c. Switch metrics to the fetched `up_metrics.c` (rows 24, 25, 28) for host and Amiga.
- S-d. (= S4a in the parent doc) By-name creation via up.h inlines (rows 1, 2), delete the 9
  class_free calls (row 3), drop aa_retheme_all / fontprobe_reset / aatip_drop(NULL) (rows 11, 12, 14),
  start-up probe of `up-mcc.library` >= 1.1, unlink sel_mcc_static. Rig check: retheme, tip at screen
  close, button on/alt states.
- S-e. Remove plugins/shared/mcc from Selecta (parent doc order; only after S-d passes on rig).

S-a and S-b need no release and can start before U6; S-c and S-d need v1.1.0.

## Dependencies

- I1491a (slim up-mcc) lands first: U1-U6 build on the slimmed tree; per parent doc section 8 Q5 the
  first release follows the slim. So the first public release is v1.1.0, cut at U6, not the existing
  `up-mcc-1.0` tag (that tag stays as history; Selecta never consumes it).
- Parent S1 (CI that builds the release archive) must exist before U6 can publish.
- S-d depends on U6 and on the fetch step (parent S3).

## Risks

- Metrics as source (row 25): if a user installs newer classes than the up_metrics.c Selecta was built
  with, Selecta's layout math can be off by a pixel. Mitigation: metric changes require a minor bump
  and Selecta's start-up probe checks the library minor. Alternative (veto Q1): an LVO
  `UP_GetMetrics` for runtime truth, plus the source for host only.
- Row 14 relies on Cleanup always running before CloseScreen; unverified until the S4a rig check.
- Row 11/12 behaviour of v1.0 `UP_ThemeSetTokens` is unverified (grep of up-mcc src found no
  matching implementation lines in this pass).
