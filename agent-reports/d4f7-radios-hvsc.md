# d4f7 radios list + HVSC category filter (agent a825cd6c, 2026-11-27)

## RADIOLIST-D4F7 (commit c03d7e4e9)
- Root cause 1: `sel_library_song_briefs` (src/library/db/folders.c) gave an empty title for a stream URL key, since a URL has no songs row. The UIs fell back to the file name, so every row read "listen.pls".
- Root cause 2: items.c PART_RADIO kept the playlist owner "You" as the sub line of the Radios and Streams rows.
- Fix: new `sel_radio_stream_title` (src/library/radio.c, db.h) returns the station table name, else the URL host. song_briefs uses it for empty titles. PART_RADIO sub is "Radio"; browse.c prints "Radio - N station(s)" (bullet separator).
- Tests: tests/library/radios_seed_test.c (ctest library-radios-seed), tests/uimodel/library_subtitle_test.c (ctest uim-library-subtitle, name not checked in tests/CMakeLists.txt).

## HVSCFILTER-D4F7 (commit 6823efa89)
- Root cause 1: `sel_uim_drill_filterable` (src/uimodel/drill.c) allowed only GROUPS pages, so the field on the ROOT category page ignored typing. ROOT now filters like a one-window group page. Desktop (drl_filterable) and MUI (mui_ui.c:3770) use this rule. The text UI does not call it: unchecked.
- Root cause 2: the engine root builder (src/engine/engine.c ~9503) always added Platforms. It now adds Platforms only for 2 or more platform families. This applies to every source.
- Tests: tests/uimodel/drill_test.c (ctest uim-drill), tests/engine/source_drill_engine_test.c (ctest engine-source-drill). The modland fixture now uses .mod/.xm/.it paths so it keeps 2 families; noart (one family) asserts no Platforms row.

## Unverified
- Nothing built or run; clang -fsyntax-only OK on every changed file.
- The desktop/MUI drl_filter matching ROOT row labels is not read through.
- Mac retest of both FAILs is pending.
