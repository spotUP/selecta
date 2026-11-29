# 8c4f: psycle native machines linked into the Amiga module

Date 2026-11-29. Ledger row PSY-START-FAILED. Cause: agent-reports/8c4f-psy-start.md.

## Done (commit 99690a626)
- third_party/bbmp_psycle/bbmp/build_plugins.py: Amiga mode (env BBMP_PSYCLE_AMIGA = binutils prefix,
  BBMP_PSYCLE_CXX = compiler + flags). Same plugin list as the host build, before-2010 included.
  Drops -fPIC, -fno-gnu-unique, -D__LITTLE_ENDIAN__, darwin.h. Per plugin, every defined global
  (W included) is renamed `_bbpsy<n>_<name>` with `objcopy --redefine-syms` in all of that plugin's
  objects. Output: libbbpsy_machines.a + bbpsy_machines.cpp (table name -> GetInfo/CreateMachine/DeleteMachine).
- Why rename, not ld -r: bebbo ld cannot partial-link hunk objects ("final link failed: bad value").
  Plugins share `mi`, `_pParameters`, `filter`, `voice` etc.
- compat.hpp (SEL_AMIGA): LoadLibrary looks the basename (minus .so, before-2010/ aware) up in the
  table; GetProcAddress returns the entry fields; FreeLibrary no-op.
- host.cpp: lookupDllName uses TestFilename; on SEL_AMIGA TestFilename asks the table, else stat.
- plugins/replayers/bbmp_psycle/CMakeLists.txt: custom command builds the archive + table into
  build/amiga/.../machines, table cpp added to sel_seg_bbmp_psycle, archive linked before stdc++.

## Measurements
- Module size before: build/amiga/Players/sel_bbmp_psycle 2319672 bytes.
- After: pending the Amiga build (scratchpad 8c4f7aaa/amiga-psy.rc).
- Host: acidate.psy rendered to file with the existing host binary, 9576744 bytes, non-silent.
  The host binary was not rebuilt; host.cpp non-Amiga path is unchanged in behaviour (stat).

## Not done / unverified
- Error-text channel (adapter.c:313, engine.c:3645): skipped, needs API change in more than one
  file per layer. Plugin start failure still shows as a generic error.
- Unverified until the build: which plugins fail to compile for m68k (script reports them on stderr
  and skips them), whether renamed weak symbols link cleanly across archive members, whether plugin
  references to psycle::helpers resolve against the engine's helper objects.
- Endian risk: song PutData blobs are little-endian; plugins that memcpy them may read wrong values
  on big-endian Amiga.
- No rig run (main thread holds the rig turn).
