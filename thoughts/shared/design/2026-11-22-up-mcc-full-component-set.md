---
date: 2026-11-22
author: spotUP
status: draft
implements: I1491 (step 1, design only)
related:
  - thoughts/shared/design/2026-11-06-mui-mcc-package.md (sections 1, 2, 3.3, 5, 8.2-8.5; this doc extends them)
  - github.com/spotUP/up-mcc (I1490, history of plugins/shared/mcc)
  - ~/opt/amiga/m68k-amigaos/ndk-include/libraries/mui.h (MUI 3.8 header, MUIMASTER_VLATEST 19)
  - plugins/ui/mui/mui_scrollgroup_class.c, plugins/ui/mui/mui_listview_class.c (Selecta private classes)
---

# UP-MCC: the full MUI 3.8 component set

Goal (Johan 2026-11-22): UP-MCC gives a flat, anti-aliased twin for every visual MUI 3.8 class, generic (no Selecta
names, no Selecta data), so any MUI 3.8 program can look flat by swapping class names. This doc decides which classes
get a twin, how each is built, in what order, and how each is tested. No code changes in this step.

Paths below are relative to the up-mcc repo root (same tree as `plugins/shared/mcc/` today). The rows assume I1490(a)
(repo standalone) has landed or lands first; until then they build in `plugins/shared/mcc/`.

---

## 0. Facts this design rests on

- **Class list source (verified).** `libraries/mui.h` in the bebbo toolchain NDK (`~/opt/amiga/m68k-amigaos/ndk-include/libraries/mui.h`,
  "(c) 1993-1997 Stefan Stuntz", `MUIMASTER_VLATEST 19`) defines **65 `MUIC_` names** (counted with
  `grep -c '^#define MUIC_'`, cross-checked against the class tree comment at the top of the header, 63 names, plus
  `Cclist` and `Dtpic` which the tree omits). The MUI 3.8 runtime tree `~/Downloads/testbbs/MUI/Libs/mui/` holds the
  external ones (Dtpic, Knob, Levelmeter, Numericbutton, Palette, Popasl, Scale, Scrollgroup, Virtgroup, Volumelist and
  others); the rest are built into muimaster.library.
- **Checkmark and Radio images are not classes.** `CheckMark()` (mui.h:805) is an `Image` object with
  `MUII_CheckMark` and toggle input; `MUII_RadioButton` (mui.h:346) is the image Radio draws. There is no Process class
  in this header (that is MUI 4+).
- **Checkmark is already covered (verified).** `UPV_Button_Role_Toggle` in UP-Button draws the flat check box through
  `mui_aa_check_plan` (`src/map/mui_aa.c`, `src/class/mui_aabtn_class.c:48,224`). No new library.
- **Register is only half covered (verified).** UP-Tabs is a Group of tab buttons with an accent underline; it has no
  page group (`grep Page` in `mui_aatabs_class.c` finds nothing). MUI Register = titles + pages.
- **Per-library size today (verified, measured with `m68k-amigaos-size` on `build/amiga/plugins/shared/mcc/`).**
  `UP-Balance.mcc` text 51380 bytes for a class whose own object is 992 bytes; `UP-Tabs.mcc` 87536. Every class
  library links its own theme parser and writer (`txt_theme_parse`, `txt_theme_write`), libnix `vfprintf` and the draw
  code. The 2026-11-06 estimate of 2-7 KB per `.mcc` (section 2 there) does not hold. Files on disk 64-103 KB each,
  `up-mcc.library` 94 KB.
- **No floating point** in 68k objects (`cmake/no_float.cmake`, rule 4). Arcs and circles use integer tables.
- **Draw API to reuse:** `src/mui_aa_draw.h`: `aa_setup/aa_cleanup`, `aa_hold`, `aa_rect`, `aa_round_fill(_hole[s])`,
  `aa_round_frame`, `aa_round_corners`, `aa_runs` (coverage runs, the AA primitive), `aa_text/aa_text_width`, `aa_erase`.
  Pure-C geometry and colour picking live in `src/map/mui_aa.c` (`mui_aa_<class>_*`), host tested. Every new class
  follows that split: plan in `map/`, paint in `class/`.
- **Tag space:** `UP_TAG(cls, n)` with a class byte; 0x00-0x09 used, 0x0F shared. New classes take 0x10 upward
  (table in section 2). Prefixes stay `UPA_<Class>_<Name>`, `UPM_`, `UPV_`, all written only in `include/mcc/up.h`.

---

## 1. Verified class list (65 MUIC names)

Legend: **C** covered today, **P** partly covered (new class below), **M** missing (new class below),
**X** visual but not worth shipping (section 3), **E** exempt: non-visual, abstract, Intuition-drawn or MUI-private.

| # | MUI class | Super | State | UP class / reason |
|---|---|---|---|---|
| 1 | Notify | rootclass | E | non-visual |
| 2 | Family | Notify | E | non-visual |
| 3 | Menustrip | Family | E | menus drawn by Intuition |
| 4 | Menu | Family | E | Intuition |
| 5 | Menuitem | Family | E | Intuition |
| 6 | Application | Notify | E | non-visual |
| 7 | Window | Notify | E | border drawn by Intuition; inside themed by UP-Panel |
| 8 | Aboutmui | Window | E | MUI prefs private |
| 9 | Area | Notify | E | abstract base |
| 10 | Rectangle | Area | M | UP-Rectangle (spacer, HBar/VBar divider with title) |
| 11 | Balance | Area | C | UP-Balance |
| 12 | Image | Area | M | UP-Image (standard images MUII_* and Lucide icons) |
| 13 | Bitmap | Area | X | raw bitmap blit, nothing to flatten |
| 14 | Bodychunk | Bitmap | X | same |
| 15 | Text | Area | C | UP-Text (and UP-Button for button-like Text) |
| 16 | Gadget | Area | E | abstract base |
| 17 | String | Gadget | C | UP-Field (wraps stock String) |
| 18 | Boopsi | Gadget | E | foreign BOOPSI gadget draws itself |
| 19 | Prop | Gadget | C | UP-Scroller |
| 20 | Gauge | Area | C | UP-Progress |
| 21 | Scale | Area | M | UP-Scale |
| 22 | Colorfield | Area | M | UP-Colorfield |
| 23 | List | Area | C | UP-List |
| 24 | Floattext | List | M | UP-Floattext |
| 25 | Volumelist | List | M | UP-Volumelist |
| 26 | Scrmodelist | List | M | UP-Scrmodelist |
| 27 | Dirlist | List | M | UP-Dirlist |
| 28 | Numeric | Area | E | abstract base (UP-Slider already subclasses it) |
| 29 | Knob | Numeric | M | UP-Knob |
| 30 | Levelmeter | Numeric | M | UP-Levelmeter |
| 31 | Numericbutton | Numeric | M | UP-Numericbutton |
| 32 | Slider | Numeric | C | UP-Slider |
| 33 | Framedisplay | Area | E | private (MUI prefs) |
| 34 | Popframe | Framedisplay | E | private |
| 35 | Imagedisplay | Area | E | private |
| 36 | Popimage | Imagedisplay | E | private |
| 37 | Pendisplay | Area | M | UP-Pendisplay |
| 38 | Poppen | Pendisplay | M | UP-Poppen |
| 39 | Group | Area | C | UP-Panel |
| 40 | Mccprefs | Group | E | private; UP-MCC.mcp already subclasses it |
| 41 | Register | Group | P | UP-Tabs is the title strip only; new UP-Register |
| 42 | Penadjust | Register | X | edits MUI pen spec strings (prefs concept); UP-Coloradjust covers RGB |
| 43 | Settingsgroup | Group | E | private |
| 44 | Settings | Group | E | private |
| 45 | Frameadjust | Group | E | private |
| 46 | Imageadjust | Group | E | private |
| 47 | Virtgroup | Group | M | UP-Virtgroup |
| 48 | Scrollgroup | Group | M | UP-Scrollgroup (promote Selecta's mui_scrollgroup_class.c) |
| 49 | Scrollbar | Group | C | UP-Scroller |
| 50 | Listview | Group | M | UP-Listview (today only the constructor UP_NewList) |
| 51 | Radio | Group | M | UP-Radio |
| 52 | Cycle | Group | C | UP-Cycle |
| 53 | Coloradjust | Group | M | UP-Coloradjust |
| 54 | Palette | Group | M | UP-Palette |
| 55 | Popstring | Group | M | UP-Popstring |
| 56 | Popobject | Popstring | M | UP-Popobject |
| 57 | Poplist | Popobject | M | UP-Poplist |
| 58 | Popscreen | Popobject | M | UP-Popscreen |
| 59 | Popasl | Popstring | M | UP-Popasl |
| 60 | Semaphore | rootclass | E | non-visual |
| 61 | Applist | Semaphore | E | private |
| 62 | Cclist | (not in tree) | E | private |
| 63 | Dataspace | Semaphore | E | non-visual |
| 64 | Configdata | Dataspace | E | private |
| 65 | Dtpic | (not in tree; Area) | X | datatype picture, nothing to flatten |

Totals (counted from the table rows): C 10, P 1, M 24, X 4, E 26 = 65. New classes: 24 M + UP-Register = 25. Checkmark (macro) covered by
UP-Button. After this plan: **36 public UP classes** (11 today + 25).

---

## 2. Per new class

Rules for every class below:
- Generic: no Selecta header, no Selecta token outside the general set, no ReturnID ids. Notifications are MUI
  attributes; the stock `MUIA_*` attributes of the twin keep working where the super is the stock class.
- **No new theme tokens.** Every colour below is an existing general token (ACCENT, ACCENT_TEXT, SURFACE,
  SURFACE_RAISED/HOVER/PRESSED, TEXT, TEXT_MUTED, TEXT_DISABLED, DIVIDER, FOCUS_RING, FRAME, TRACK, SCRIM, ERROR,
  WARNING, SUCCESS, BACKGROUND, RADIUS/_SMALL/_LARGE, SPACING). If a batch finds one is needed it goes into
  `tokens.h` X-macro plus both shipped themes plus `mcc-theme-complete`.
- Geometry and colour choice in `src/map/mui_aa.c` (or a new `src/map/mui_aa_<family>.c` when the file passes ~1500
  lines), host tested; the class file only paints through `mui_aa_draw`.
- One public class per `.mcc` (MUI opens a class by file name, `MCC_Query(0)` returns one class). Several classes
  share one **source file** (the Slider/Progress pattern: two rows in `MCC_CLASS_LIBS` naming the same file), which
  keeps sources at 10 new files for 25 classes.
- Size: "obj" is the class object (text+data+bss) estimated from the nearest existing class (measured sizes in the
  2026-11-06 doc section 2: balance 992, aatext 1672, aatabs 1636, aacycle 3144, aaslider 3368, aalist 5580). Library
  file size = obj + the per-library base, which is ~51 KB today and ~2 KB after row I1491a (section 4). Instance data
  per object 40-200 bytes. All estimates UNVERIFIED until the row builds.

Class bytes: 0x10 Rectangle, 0x11 Image, 0x12 Colorfield, 0x13 Radio, 0x14 Scale, 0x15 Knob, 0x16 Levelmeter,
0x17 Numericbutton, 0x18 Virtgroup, 0x19 Scrollgroup, 0x1A Listview, 0x1B Register, 0x1C Popstring, 0x1D Popobject,
0x1E Poplist, 0x1F Popasl, 0x20 Floattext, 0x21 Dirlist, 0x22 Volumelist, 0x23 Scrmodelist, 0x24 Popscreen,
0x25 Coloradjust, 0x26 Palette, 0x27 Pendisplay, 0x28 Poppen.

### 2.1 Family "shapes": `src/class/mui_aashape_class.c`

| Class | MUI super | Attributes (beyond the stock ones of the super) | Tokens | Drawing | obj |
|---|---|---|---|---|---|
| UP-Rectangle.mcc | Rectangle | stock `MUIA_Rectangle_HBar/VBar/BarTitle` honoured; `UPA_Rectangle_Inset` (I LONG px) | DIVIDER, TEXT_MUTED | 1 px DIVIDER line via `aa_rect` (the Balance line helper `mui_aa_balance_line` generalised), title with `aa_text` on BACKGROUND | ~0.9 KB |
| UP-Image.mcc | Area | `UPA_Image_Icon` (I STRPTR Lucide name), `UPA_Image_IconData` (I `struct UP_IconData*`), `UPA_Image_Spec` (I LONG, a `MUII_*` number mapped to an icon: ArrowUp/Down/Left/Right, PopUp, PopFile, PopDrawer, Disk, Drawer, Assign, TapePlay/Stop/Pause/Record/Up/Down...), `UPA_Image_Tone` (I UPV_Text_Tone_*) | TEXT, TEXT_MUTED, ACCENT | the baked icon path UP-Button already uses (`UP_IconFind`, icon draw in `mui_aabtn_class.c`), extracted to one shared helper in `mui_aa_draw.c` so Button and Image call the same code | ~1.5 KB |
| UP-Colorfield.mcc | Area | stock `MUIA_Colorfield_RGB/Red/Green/Blue` (ISG); `UPA_Colorfield_Round` (I BOOL circle swatch) | FRAME, BACKGROUND | `aa_round_fill` with the RGB (truecolour exact, `aa_hold` pen otherwise), `aa_round_frame` FRAME | ~0.8 KB |

`MUII_*` with no Lucide match (fill patterns, `MUII_BACKGROUND` family) draw nothing and leave the background:
documented in the AutoDoc.

### 2.2 Radio: `src/class/mui_aaradio_class.c`

| Class | MUI super | Attributes | Tokens | Drawing | obj |
|---|---|---|---|---|---|
| UP-Radio.mcc | Group | `MUIA_Radio_Entries` (I STRPTR*), `MUIA_Radio_Active` (ISG, notifies), `MUIA_Group_Horiz` honoured | ACCENT, ACCENT_TEXT, TEXT_MUTED, TEXT, FOCUS_RING | children are UP-Button with a **new role `UPV_Button_Role_Radio`**: `mui_aa_check_plan` with radius = half the box (round), the selected state an ACCENT disc with an ACCENT_TEXT dot. The group is the UP-Tabs pattern (child buttons, one active, cursor keys move it) | ~1.4 KB + ~0.3 KB in UP-Button |

The Radio role sits in UP-Button so UP-Radio opens `UP-Button.mcc` by name (the Tabs to Button pattern, section 2 of
the 2026-11-06 doc).

### 2.3 Family "numeric": `src/class/mui_aanumeric_class.c`

| Class | MUI super | Attributes | Tokens | Drawing | obj |
|---|---|---|---|---|---|
| UP-Scale.mcc | Area | stock `MUIA_Scale_Horiz` | DIVIDER, TEXT_MUTED | tick lines `aa_rect`, labels `aa_text` small font (`aa_set_font_px`), 0/25/50/75/100 % like MUI | ~1.2 KB |
| UP-Knob.mcc | Numeric | stock `MUIA_Numeric_*`; `UPA_Knob_Size` (I LONG px, default from font) | TRACK, ACCENT, SURFACE_RAISED, TEXT | round body `aa_round_fill` radius = size/2; 270 degree arc: TRACK ring, ACCENT ring up to the value; ring drawn with `aa_runs` from an integer coverage table built once per radius (a quarter-circle table of 16.16 fixed values, no float); value text centred | ~2.6 KB (shared with Levelmeter) |
| UP-Levelmeter.mcc | Numeric | stock `MUIA_Levelmeter_Label`, `MUIA_Numeric_*`; `UPA_Levelmeter_Zones` (I BOOL colour zones) | TRACK, SUCCESS, WARNING, ERROR, TEXT_MUTED | same arc code as Knob without the body, zones SUCCESS < 70 % < WARNING < 90 % < ERROR, label below | ~0.8 KB on top of the shared code |
| UP-Numericbutton.mcc | Numeric | stock `MUIA_Numeric_*`, `MUIA_Numeric_Format` | SURFACE, SURFACE_HOVER, TEXT, ACCENT | face like UP-Cycle (rounded SURFACE, value text, chevron icon); click opens a borderless popup window holding one UP-Slider (UP-Cycle's popup window code reused, it opens an AAList today) | ~2.5 KB |

Knob and Levelmeter: one arc plan `mui_aa_arc_plan(radius, from_q, to_q, out_runs)` in `map/`, host tested against a
golden run list.

### 2.4 Family "scroll": `src/class/mui_aascroll_class.c`

| Class | MUI super | Attributes | Tokens | Drawing | obj |
|---|---|---|---|---|---|
| UP-Virtgroup.mcc | Virtgroup | stock `MUIA_Virtgroup_*` | BACKGROUND or the parent panel role | no frame; background through the UP-Panel role mechanism (`UPA_Panel_Role` value reused as `UPA_Virtgroup_Role`) | ~0.8 KB |
| UP-Scrollgroup.mcc | Group | stock `MUIA_Scrollgroup_Contents` (I, a Virtgroup), `MUIA_Scrollgroup_FreeHoriz/FreeVert` | (UP-Scroller's) | **promotes** `plugins/ui/mui/mui_scrollgroup_class.c` (163 lines, Group with Virtgroup + AAScroller, wheel, pixel units); adds the horizontal scroller. Selecta later deletes its copy and opens UP-Scrollgroup (Selecta row, not here) | ~2.2 KB |
| UP-Listview.mcc | Group | stock `MUIA_Listview_List` (I, a UP-List), `MUIA_Listview_DoubleClick`, `MUIA_Listview_MultiSelect` reported as unsupported (UP-List has single selection), `MUIA_Listview_Input` | (UP-List, UP-Scroller) | no paint of its own: the list + scroller pairing `UP_NewList` does today moves into this class; `UP_NewList` becomes a one-call wrapper on it. Selecta's private `mui_listview_class.c` (Song menu RAWKEY) stays private: it is Selecta behaviour | ~1.5 KB |
| UP-Register.mcc | Group | stock `MUIA_Register_Titles` (I), `MUIA_Group_ActivePage` (ISG) | (UP-Tabs) | vertical Group: UP-Tabs strip + a page-mode Group of the children; `UPA_Tabs_Active` notifies `MUIA_Group_ActivePage` | ~1.2 KB |

### 2.5 Family "pop": `src/class/mui_aapop_class.c`

| Class | MUI super | Attributes | Tokens | Drawing | obj |
|---|---|---|---|---|---|
| UP-Popstring.mcc | Group | stock `MUIA_Popstring_String` (I, default a UP-Field), `MUIA_Popstring_Button` (I, default a UP-Button icon "chevron-down"), `MUIA_Popstring_OpenHook/CloseHook`, `MUIA_Popstring_Toggle`; methods `MUIM_Popstring_Open/Close` | (children) | no paint: the 4 px SPACING gap and alignment only | ~1.8 KB |
| UP-Popobject.mcc | Popstring (private copy, see below) | stock `MUIA_Popobject_Object`, `_StrObjHook`, `_ObjStrHook`, `_WindowHook`, `_Follow`, `_Light`, `_Volatile` | SURFACE_RAISED, FRAME, SCRIM | opens a borderless window under the string, the object inside a UP-Panel of role Raised with an `aa_round_frame` FRAME; the window code is the UP-Cycle popup code, extracted to one helper `aa_popup_open/close` in `src/mui_aa_popup.c` used by Cycle, Numericbutton and the pop family | ~3 KB |
| UP-Poplist.mcc | Popobject | stock `MUIA_Poplist_Array` | (UP-List) | Popobject holding a UP-Listview; double click or Return copies the row to the string | ~1.2 KB |
| UP-Popasl.mcc | Popstring | stock `MUIA_Popasl_Type`, `MUIA_Popasl_StartHook/StopHook`, `MUIA_Popasl_Active` | (children) | Popstring whose button opens the ASL requester (asl.library draws it, stock look: noted in the AutoDoc); icon "folder" or "file" by type | ~1.5 KB |

**Superclass across libraries.** A pop subclass needs the Popstring (or Popobject) class as its super. Two options:
(a) `MUI_CreateCustomClass(base, "UP-Popobject.mcc", NULL, ...)` letting MUI open the super library by name; whether
MUI 3.8 opens an external `.mcc` as a superclass by name is UNVERIFIED. (b) Each pop library builds a private,
unregistered copy of its super from the same source (`aapopstring_class_desc` linked statically, created with
`MUI_CreateCustomClass(NULL, MUIC_Group, ...)`). Decision: **spike (a) first in I1491e; fall back to (b)**. (b) costs
~2-3 KB per pop library, same source, so no logic is duplicated.

### 2.6 Family "lists": `src/class/mui_aalists_class.c`

All four are a Group like UP-Listview (UP-List + UP-Scroller) that fills its own rows; UP-List draws them.

| Class | MUI super | Attributes | Tokens | Data source | obj |
|---|---|---|---|---|---|
| UP-Floattext.mcc | Group | stock `MUIA_Floattext_Text` (ISG), `_Justify`, `_SkipChars`, `_TabSize` | TEXT, SURFACE | word wrap in `map/` (`mui_aa_wrap_lines(text, width_px, measure_fn, out)`), rewrap on AskMinMax/Show width change; rows served by the list row hook, no selection (`UPA_List_NoSelect`) | ~2.4 KB |
| UP-Dirlist.mcc | Group | stock `MUIA_Dirlist_Directory`, `_AcceptPattern`, `_RejectIcons`, `_DrawersOnly`, `_FilesOnly`, `_SortDirs`, `_SortHighLow`, `_SortType`, `_Status`, `_Path`, `_NumEntries`, `_NumBytes`; `MUIM_Dirlist_ReRead` | TEXT, TEXT_MUTED, ACCENT (drawers) | `Lock`/`ExAll` into a pooled array, sorted in `map/` (pure C, host tested); columns name / size / date via the cell hook; drawers with the "folder" icon | ~3.2 KB |
| UP-Volumelist.mcc | Group | (stock has none beyond List) | TEXT, TEXT_MUTED | `LockDosList(LDF_VOLUMES|LDF_ASSIGNS|LDF_DEVICES)`; icons "hard-drive", "folder" | ~1.8 KB |
| UP-Scrmodelist.mcc | Group | stock has none; `UPA_Scrmodelist_ModeID` (ISG ULONG) | TEXT | `NextDisplayInfo` + `GetDisplayInfoData` (graphics.library), name and size columns | ~1.8 KB |

### 2.7 Popscreen

| Class | MUI super | Attributes | Tokens | Drawing | obj |
|---|---|---|---|---|---|
| UP-Popscreen.mcc | Popobject | stock (none beyond Popobject) | (UP-Poplist) | Poplist filled from `LockPubScreenList` | ~1 KB, source `mui_aapop_class.c` |

### 2.8 Family "colour": `src/class/mui_aacolor_class.c`

| Class | MUI super | Attributes | Tokens | Drawing | obj |
|---|---|---|---|---|---|
| UP-Coloradjust.mcc | Group | stock `MUIA_Coloradjust_RGB/Red/Green/Blue/ModeID` | (children) | three UP-Slider (R, G, B, full words "Red", "Green", "Blue") + a UP-Colorfield preview + a hex UP-Field; no paint of its own | ~2 KB |
| UP-Palette.mcc | Group | stock `MUIA_Palette_Entries`, `_Names`, `_Groupable` | (children) | UP-Listview of swatch rows (cell hook draws a small UP-Colorfield style swatch via `aa_round_fill`) + UP-Coloradjust | ~2.4 KB |
| UP-Pendisplay.mcc | Area | `UPA_Pendisplay_RGB` (ISG ULONG 0xRRGGBB); stock `MUIA_Pendisplay_Spec` accepted for `rgb` pen specs only | FRAME | Colorfield paint (shared function) | ~0.6 KB |
| UP-Poppen.mcc | Pendisplay | `UPA_Pendisplay_RGB`; stock `MUIA_Window_Title` for the popup | SURFACE_RAISED, FRAME | click opens the shared popup helper holding UP-Coloradjust | ~1.2 KB |

Pen specs (`MUIA_Pendisplay_Spec` with `MUIV_PenSpec` shine/shadow/pen numbers) map to the nearest token only for
the MUI pen names `shine`, `shadow`, `fill`, `text`, `background`; other specs show grey. Documented, not fixed.

### 2.9 Size summary (UNVERIFIED estimates)

- 25 new class objects: ~45 KB total.
- After I1491a (per-library base ~2 KB): 25 new files ~95 KB on disk; whole package (36 libraries + up-mcc.library
  ~100 KB) ~240 KB on disk. RAM: a program opens only the classes it names; a typical window (Button, Text, Panel, List,
  Field, Cycle, Pop) is ~120 KB including the support library. Fine on the 68020 baseline (16 MB minimum, memory note).
- **Without I1491a:** 25 x ~52 KB = ~1.3 MB on disk for the new files alone, ~2 MB for the package, and every class
  opened costs another ~52 KB of RAM. That is why I1491a goes first.

---

## 3. Not worth shipping

| Class | Why no flat twin |
|---|---|
| Bitmap, Bodychunk | They blit caller pixels; there is no chrome to flatten. Use them inside a UP-Panel. |
| Dtpic | Same: a datatype picture. A rounded-corner mask option would be the only change; not worth a library. Revisit if a cover-art use appears outside Selecta. |
| Penadjust | A Register of MUI pen-spec editors (MUI palette pens, system pens, RGB). UP themes are tokens and RGB, so UP-Coloradjust / UP-Poppen cover the use; the MUI pen numbers have no meaning in a token theme. |
| Window border, menus, ASL and other requesters | Drawn by Intuition / asl.library, not MUI. The flat look stops at the window border. |
| Private prefs classes (Aboutmui, Framedisplay, Popframe, Imagedisplay, Popimage, Settings, Settingsgroup, Frameadjust, Imageadjust, Applist, Cclist, Configdata) | Private in mui.h; only the MUI prefs program uses them. |

---

## 4. Build order (batches of 3-4 classes)

Batch 0 removes the per-library base before 25 more libraries copy it.

**I1491a (base, no new class).** Every class library stops linking the theme parser/writer and libnix stdio: the
theme store already lives in `up-mcc.library` (I685n); move the remaining draw code (`mui_aa_draw.c`, `map/mui_aa.c`
colour/geometry, icon blit) behind the support library function table (SFD + ADDTABL, the I685h pattern), or, if the
call overhead on 68020 measures too high for `aa_runs`, keep only `aa_runs`/`aa_rect` static and move the rest.
Target: `UP-Balance.mcc` text under 4 KB. Extend the nm check in `cmake/mcc_check_classlibs.cmake` to fail on
`_txt_theme_parse`, `_txt_theme_write`, `___vfprintf_total_size` in a class library.

| Row | Classes | Files (new or touched) | Host test | Rig step | Depends on |
|---|---|---|---|---|---|
| I1491a | (base) | `lib/classheader.c`, `lib/support_lib.c`, `lib/support_libheader.c`, `dist/sfd/up-mcc_lib.sfd`, `src/mui_aa_draw.c`, `CMakeLists.txt`, `cmake/mcc_check_classlibs.cmake` | `mcc-classlibs-nm` (new symbols banned), `mcc-support-api` (new entries), size gate: a post-build check that each class library text < 8 KB | updemo opens all 11 classes from `MUI:Libs/mui/`, window draws as before (shot compared to the I685k shot) | I1490(a) |
| I1491b | Rectangle, Image, Colorfield, Radio (+ Button Radio role) | `src/class/mui_aashape_class.c/.h`, `src/class/mui_aaradio_class.c/.h`, `mui_aabtn_class.c` (role), `map/mui_aa.c`, `include/mcc/up.h`, `CMakeLists.txt` (4 rows) | `mcc-shape-plan` (divider/title geometry, MUII to icon map complete for the listed images), `mcc-radio-plan` (round check plan, active index keys) | updemo page "Shapes": HBar with title, 6 MUII images, 3 swatches, 3-entry radio; click radio 2, cursor down | I1491a |
| I1491c | Scale, Knob, Levelmeter, Numericbutton | `src/class/mui_aanumeric_class.c/.h`, `src/mui_aa_popup.c/.h` (helper extracted from Cycle), `mui_aacycle_class.c` (uses helper), `map/mui_aa.c` (`mui_aa_arc_plan`) | `mcc-arc-plan` (golden run lists r=8,16,24 at 0/50/100 %), `mcc-scale-plan`, `mcc-cycle-popup` (Cycle still opens its list through the helper) | updemo page "Numeric": knob drag 0->100, levelmeter driven by a timer, numericbutton popup slider | I1491a |
| I1491d | Virtgroup, Scrollgroup, Listview, Register | `src/class/mui_aascroll_class.c/.h` (Scrollgroup code moved from Selecta's file, Selecta copy untouched in this row), `src/class/mui_aalist_class.c` (`UP_NewList` wraps UP-Listview), `mui_aatabs_class.c` (none expected) | `mcc-scroll-plan` (scroller values from total/visible/top), existing `mui-` list tests unchanged | updemo page "Scroll": 40 buttons in a Scrollgroup, wheel and drag; Listview 100 rows; Register of 3 pages, click page 3 | I1491a |
| I1491e | Popstring, Popobject, Poplist, Popasl | `src/class/mui_aapop_class.c/.h`, `src/mui_aa_popup.c` | `mcc-pop-hooks` (StrObj/ObjStr hook order, toggle), `mcc-classlibs-source` (4 rows sharing one source) | updemo page "Pop": poplist pick "Two" into the string; popasl opens and returns a path; popobject with a Radio inside. Spike line first: does `MUI_CreateCustomClass` take `"UP-Popstring.mcc"` as super | I1491c (popup helper), I1491d (Listview) |
| I1491f | Floattext, Dirlist, Volumelist, Scrmodelist | `src/class/mui_aalists_class.c/.h`, `map/mui_aa_wrap.c`, `map/mui_aa_dirsort.c` | `mcc-wrap` (wrap at widths 80/200/640 px with a fixed-width measure, justify, tabs), `mcc-dirsort` (sort types, drawers first, high/low) | updemo page "Lists": Floattext of the licence text, resize the window; Dirlist of `SYS:`, double click a drawer; Volumelist; Scrmodelist | I1491d |
| I1491g | Coloradjust, Palette, Pendisplay, Poppen | `src/class/mui_aacolor_class.c/.h` | `mcc-color-map` (hex field <-> RGB, 8 bit to 32 bit MUI channel scaling, pen spec names to token) | updemo page "Colour": drag Red to 255, swatch follows; palette pick row 3; poppen opens and sets a colour | I1491b (Colorfield), I1491d (Listview), I1491e (Popobject) |
| I1491h | Popscreen + package close | `src/class/mui_aapop_class.c` (row), `docs/up.autodoc` (25 new class sections), `cmake/mcc_dist.cmake` (36 libraries), `demo/updemo.c` (page index) | `mcc-autodoc check` (every `UPA_`/`UPM_` documented), `mcc-demo-headers-only`, dist listing test | updemo page "Pop": popscreen lists Workbench; then one full pass of all demo pages | I1491e, I1491f, I1491g |

I1491b, c and d depend only on I1491a and can run in parallel in separate worktrees (they touch different class files;
shared touch points are `up.h`, `map/mui_aa.c` and the `MCC_CLASS_LIBS` list: merge conflicts are line additions,
rebased in order b, c, d).

---

## 5. Test plan

Per class, three parts:

1. **Host ctest (pure C, `map/`):** the class's geometry or data plan, named `mcc-<family>-*`, label `mui`, added in
   `tests/CMakeLists.txt` next to the existing `mcc-` entries. Colours are asserted as token ids, never literals
   (`mui_aa_state_calls` sentinel pattern). Every new `MCC_CLASS_LIBS` row is covered automatically by
   `mcc-classlibs-source` and the nm check; every new tag by `mcc-include-check` and `mcc-autodoc`.
2. **68k build gate:** `-Wall -Wextra -Werror -pedantic`, no-float check, nm check, size gate (I1491a). Builds through
   `~/.claude/bin/buildq --purpose "<session>: I1491x" -- ...` and only after Johan's go (memory: ask before every build).
3. **Rig step (one per class, one rig run per batch at the end):** `demo/RIGSTEPS-I1491x.txt`, one line per class:
   the demo page, the action, what PASS looks like. Rig 2 with `--ram 256`, silent, purpose text
   `"Selecta I1491x: UP-MCC <batch> classes"`, stopped after the last step. Shots judged by a subagent, deleted
   after the verdict is recorded.
4. **Demo entry:** `demo/updemo.c` gets one page per batch (Register of pages, which also exercises UP-Register once
   d lands). The demo uses only public headers (`mcc-demo-headers-only`).

---

## 6. Risks

| Id | Risk | Mitigation |
|---|---|---|
| R1 | Per-library base (~51 KB measured) multiplied by 25 more files | I1491a first, with a size gate that fails the build |
| R2 | Moving draw code behind a library call slows `aa_runs` on 68020 (JSR through the jump table per run) | keep the innermost primitives static (~2 KB per library) if a measured frame time on the demo rises over 10 % |
| R3 | MUI 3.8 may not accept an external `.mcc` as superclass by name | spike in I1491e; fallback private static super from the same source |
| R4 | Popup windows: MUI 3.8 borderless window timing on AGA, focus return to the parent window | one helper (`mui_aa_popup.c`) shared with UP-Cycle, which already works on the rig |
| R5 | Stock attribute compatibility: programs swapping `MUIC_Dirlist` for `UP-Dirlist.mcc` expect every `MUIA_Dirlist_*`; a missing one fails silently | each AutoDoc lists supported and unsupported stock attributes; unsupported I attributes log once through `mui_log` |
| R6 | MultiSelect lists (Listview, Dirlist) are common in file tools; UP-List is single-select | out of scope here; a later UP-List row (`UPA_List_MultiSelect`) if a user asks |
| R7 | Arc and circle AA on 8-colour screens look muddy | the existing `aa_low_outline` path (I1349) applies to Knob, Levelmeter, Radio |
| R8 | Repo split (I1490) not standalone yet; Selecta static build reads class sources by path | rows build in `plugins/shared/mcc/` until I1490(a) lands; no Selecta code changes in any I1491 row |

---

## 7. Decisions for Johan (veto)

- **D1:** Batch 0 (I1491a) slims the class libraries before any new class (measured ~51 KB per library today). Without
  it the package grows by ~1.3 MB. Recommended.
- **D2:** No flat twin for Bitmap, Bodychunk, Dtpic, Penadjust, window borders/menus/requesters and the 12 private
  prefs classes (section 3).
- **D3:** No new library for classes already covered: Checkmark stays a UP-Button role, Gauge = UP-Progress,
  Prop/Scrollbar = UP-Scroller, String = UP-Field. A program porting from stock MUI changes the constructor, not just
  the class name, for those five. Alias `.mcc` files (UP-Checkmark.mcc etc.) would add 5 files for name parity only.


---

## 8. Johan's veto answers (2026-11-22)

- **D1 accepted:** slim first. I1491a before any new class.
- **D2 overruled: twin everything visible.** Bitmap, Bodychunk and Dtpic get flat twins (UP-Bitmap, UP-Bodychunk, UP-Dtpic): same pixels, flat chrome (themed frame, optional rounded-corner mask, token background). Section 3 rows for them are void. New row **I1491i** (after I1491a; batch with I1491b-sized work). Penadjust, window borders, menus, requesters and the 12 private prefs classes stay exempt (not visible product UI, or not MUI classes); Penadjust is the one borderline case, revisit only if Johan asks.
- **D3 accepted:** no alias libraries.
