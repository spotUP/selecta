#!/usr/bin/env python3
"""Generates plugins/replayers/<name>/{CMakeLists.txt,adapter.c,probe.c,probe.h} for the I1503H batch B wrappers and
copies the Hippo sources into third_party/<name>/. Run from the repo root: python3 plugins/replayers/hippo_native/gen.py"""
import os, shutil
HIP = os.path.expanduser("~/Code/HippoPlayer-68k/code")
# name, source, exts, probe C expression (uses d, n), basis, init register roles, offsets (init, play, end, stop)
P = [
 ("bpsm", "bpsm.S", "bp", 'hn_magic_at(d, n, 26, "BPSM")', "magic BPSM at 26 (nuade signatures.c row)", "WC--MSPNV-", (0,4,None,None)),
 ("soundmon3", "SoundMon3.s", "bp3", 'hn_magic_at(d, n, 26, "V.3")', "magic V.3 at 26 (nuade signatures.c row)", "----------", (0,4,None,None)),
 ("bendaglish", "Benn Daglishv3.s", "bd", None, "name only (bd): no magic", "0---MVS---", (0,4,8,None)),
 ("davelowe", "Dave Lowe_v3.asm", "dl", None, "name only (dl): no magic", "----MVS---", (0,4,8,None)),
 ("custommade", "CustomMade_v1.s", "cm", None, "name only (cm): no magic", "----MVS---", (0,4,None,None)),
 ("gmc", "GameMusicCreator_v1.0.s", "gmc", None, "name only (gmc); Hippo has its own check routine near source line 75", "N---MVSPPC", (0,4,None,8)),
 ("gluemon", "gluemon13.s", "glue,gm", 'hn_magic_at(d, n, 0, "GLUE")', "magic GLUE at 0 (nuade signatures.c row)", "----MVS---", (0,4,8,None)),
 ("medley", "imploder.s", "mso", 'hn_magic_at(d, n, 0, "MSOB")', "magic MSOB at 0 (nuade signatures.c row)", "0---M-----", (0,4,8,None)),
 ("vss", "vss.s", "vss", None, "name only (vss): footer VSS0 in the last bytes is unverified", "L---MS----", (0,4,8,None)),
 ("jamcracker", "jamcrackerproreplay.asm", "jam,jc", 'hn_magic_at(d, n, 0, "BeEp")', "magic BeEp at 0 (nuade signatures.c row)", "----MWSVNC", (0,4,None,None)),
 ("aon4", "aon4channel.s", "aon,aon4", 'hn_magic_at(d, n, 0, "AON4")', "magic AON4 at 0 (UNVERIFIED against a file)", "----MVS-C-", (0,4,8,None)),
 # I1503H-C: same init/play/end/stop/continue table and a0..a4 contract as aon4 (read from aon8_player8ch_18feb19953.s lines 85-110). 68020 and Paula 8-voice mix per HippoPlayer design doc.
 ("aon8", "aon8_player8ch_18feb19953.s", "aon8", 'hn_magic_at(d, n, 0, "AON8")', "magic AON8 at 0 (UNVERIFIED against a file; same family as AON4)", "----MVS-C-", (0,4,8,None), 68020),
 # I1503H-C2 (AHI-style players). Row 9 is a dict: cont = continue entry, ahi = SEL_RP_NEEDS_AHI value. Roles: A AHI flag, R rate, D AHI mode, U run byte, X dmawait.
 # xmaplay060: entry table read from xmaplay060.s (init 0, end 4, stop 8, cont 12); init d0 AHI flag, d1 rate, d2 mode id, d3 length, a0 module, a1 songend; self-driven (no play entry).
 ("xmaplay060", "xmaplay060.s", "xm", 'hn_magic_at(d, n, 0, "Extended Module:")', "magic 'Extended Module:' at 0 (FastTracker 2 XM header; not in nuade signatures.c, UNVERIFIED against a file)", "ARDLMS----", (0,None,4,8), 68020, {"cont": 12, "ahi": 1, "needinc": ["devices/ahi.i", "devices/ahi_lib.i", "libraries/amigus.i", "libraries/amigus_lib.i", "libraries/timer_lib.i", "devices/timer.i", "libraries/expansion_lib.i"]}),
 # DigiBooster16: table init 0, db_end 4; init a0 module, a1 songover, a2 byte (non-zero = playing); self-driven via CIA, no AHI, pause through the run byte.
 ("digibooster16", "DigiBooster16.s", "digi", 'hn_magic_at(d, n, 0, "DIGI Booster")', "magic 'DIGI Booster' at 0 (UNVERIFIED against a file)", "----MSU---", (0,None,4,None), 68000, {"asm": 68020}),
 # Hippelcoso_ahi5 in Paula mode: init d0 song 0, d1 length, d2 use-AHI 0, a0 module, a1 songend, a2 dmawait routine, a3 scope data; entries ini 0, Int 4, end 8. AHI mode would be d2=1, d3=mode id, d4=rate: d4 is now the 11th role slot (R); d2 stays 0 (Paula) so no AHI is needed.
 ("hippelcoso", "Hippelcoso_ahi5.s", "hip,hipc,soc,coso", 'hn_magic_at(d, n, 0, "COSO") && hn_magic_at(d, n, 0x20, "TFMX")', "magic COSO at 0 and TFMX at $20 (from the source's own check comment, line 701)", "0L--MSXC--R", (0,4,8,None), 68000, {"needinc": ["devices/ahi.i", "devices/ahi_lib.i"]}),
]
ROOT = os.getcwd()
CPU = 68000
def off(v): return "HN_NONE" if v is None else str(v)
ONLY = set(os.environ.get("HN_ONLY", "").split(",")) - {""}
for row in P:
    name, src, exts, expr, why, regs, offs = row[:7]
    CPU = row[7] if len(row) > 7 else 68000
    X = row[8] if len(row) > 8 else {}
    ASM = X.get('asm', CPU)
    CONT = X.get('cont', 0); AHI = X.get('ahi', 0)
    NH = 9 if AHI else 8   # I1503H-C: per-row min CPU, also the vasm -m flag
    if ONLY and name not in ONLY: continue
    assert len(regs) in (10, 11), (name, regs)
    s = src.replace(" ", "_")
    tp = f"{ROOT}/third_party/{name}"; os.makedirs(tp, exist_ok=True)
    shutil.copy(f"{HIP}/pl/{src}", f"{tp}/{s}")
    open(f"{tp}/LICENSE-NOTE.txt", "w").write(f"{src} is from HippoPlayer-68k (code/pl/), MIT licence (code/LICENSE.md). Copied unmodified by plugins/replayers/hippo_native/gen.py (I1503H).\n")
    NEEDINC = ''.join(f'if(NOT EXISTS "${{PROJECT_SOURCE_DIR}}/third_party/hippo_native_include/{i}")\n  message(WARNING "{name} replayer not built: third_party/hippo_native_include/{i} is missing (AHI SDK headers, not in the repo)")\n  return()\nendif()\n' for i in X.get('needinc', []))
    AHI_LINE = f'    set(&t[8], SEL_RP_NEEDS_AHI, {AHI}); /* hidden where SEL_MACHINE_AUDIO has no ahi */\n' if AHI else ''
    d = f"{ROOT}/plugins/replayers/{name}"; os.makedirs(d, exist_ok=True)
    body = f"    return {expr} ? SEL_PROBE_YES : SEL_PROBE_NO;" if expr else \
           "    return " + " || ".join(f'hn_name_is(name, "{e}")' for e in exts.split(",")) + " ? SEL_PROBE_UNSURE : SEL_PROBE_NO;"
    open(f"{d}/probe.h", "w").write(f"""/* {name} probe and static hook facts (I1503H). Probe basis: {why}. */
#ifndef SEL_HN_{name.upper()}_PROBE_H
#define SEL_HN_{name.upper()}_PROBE_H
#include <selecta/plugin.h>
#include <stddef.h>
#include <stdint.h>
int hn_{name}_probe(const uint8_t* data, size_t size, const char* name);
size_t hn_{name}_static_hooks(sel_tag* t);
#endif
""")
    open(f"{d}/probe.c", "w").write(f"""/* {name}: probe and static hook facts, also the Amiga manifest unit the registry links (kplayer pattern, I427e4).
 * Probe basis: {why}. The Hippo native player outranks nuade (priority 10). */
#include "probe.h"
#include "../hippo_native/hn_probe.h"
#include <selecta/replayer.h>

int hn_{name}_probe(const uint8_t* data, size_t size, const char* name) {{
    const uint8_t* d = data;
    size_t n = size;
    (void)d; (void)n; (void)name;
{body}
}}

static void set(sel_tag* t, uint32_t tag, uintptr_t value) {{
    t->tag = tag;
    t->value = value;
}}

size_t hn_{name}_static_hooks(sel_tag* t) {{
    set(&t[0], SEL_RP_NAME, (uintptr_t) "{name}");
    set(&t[1], SEL_RP_VERSION, 0x00010000);
    set(&t[2], SEL_RP_KIND, SEL_RP_KIND_HW);
    set(&t[3], SEL_RP_EXTENSIONS, (uintptr_t) "{exts}");
    set(&t[4], SEL_RP_PROBE, SEL_TAG_FN(hn_{name}_probe));
    set(&t[5], SEL_RP_MIN_CPU, {CPU});
    set(&t[6], SEL_RP_PRIORITY, 10);
    set(&t[7], SEL_RP_MEMORY, 131072); /* UNMEASURED guess: no build or rig run yet (I1503H) */
{AHI_LINE}    return {NH}u;
}}

#ifdef SEL_PLUGIN_MANIFEST
static sel_tag g_hooks[{NH+1}];
static sel_tag g_desc[6];

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {{
    if (host_api < 1u) {{
        return NULL;
    }}
    set(&g_hooks[hn_{name}_static_hooks(g_hooks)], SEL_TAG_END, 0);
    set(&g_desc[0], SEL_PLUGIN_KIND, SEL_PLUGIN_KIND_REPLAYER);
    set(&g_desc[1], SEL_PLUGIN_ID, (uintptr_t) "{name}");
    set(&g_desc[2], SEL_PLUGIN_VERSION, 1);
    set(&g_desc[3], SEL_PLUGIN_TAGS, (uintptr_t)g_hooks);
    set(&g_desc[4], SEL_PLUGIN_MODULE, (uintptr_t) "sel_{name}");
    set(&g_desc[5], SEL_TAG_END, 0);
    return g_desc;
}}
#endif
""")
    open(f"{d}/adapter.c", "w").write(f"""/* {name} adapter (I1503H): third_party/{name}/{s} through the shared hippo_native adapter.
 * Init register roles "{regs}" come from the source's init comments and moves; tempo and song end conventions are
 * UNVERIFIED (no build or rig run was allowed in this batch). */
#include "../hippo_native/hn_common.h"
#include "probe.h"

extern uint8_t sel_hn_{name}_code[];
extern const uint32_t sel_hn_{name}_size;

static const hn_desc g_hn = {{"{name}", "{exts}", sel_hn_{name}_code, &sel_hn_{name}_size,
                             {off(offs[0])}, {off(offs[1])}, {off(offs[2])}, {off(offs[3])}, "{regs}", 4, {CPU},
                             131072, hn_{name}_probe, 0, {CONT}}};

const sel_tag* SEL_PLUGIN_ENTRY(uint32_t host_api) {{
    return hn_entry(&g_hn, host_api);
}}
""")
    open(f"{d}/CMakeLists.txt", "w").write(f"""# {name}: HippoPlayer-68k {src} (MIT) as the Amiga LoadSeg module Players/sel_{name} (I1503H, kplayer pattern).
# Assembled the way HippoPlayer's Makefile does (vasm -m68000 -no-opt -Fbin); the flat binary is embedded and jumped into
# by ../hippo_native/hn_common.c. The source includes misc/eagleplayer.i, exec_lib.i and friends: put HippoPlayer's
# include tree in third_party/hippo_native_include (added in I1503H-INC; vasm needs -ldots -DTEST=0 like HippoPlayer's Makefile).
find_program(SEL_VASM vasmm68k_mot HINTS "${{AMIGA_GCC_ROOT}}/bin" "$ENV{{HOME}}/opt/amiga16/bin" /opt/homebrew/bin /usr/local/bin NO_CMAKE_FIND_ROOT_PATH)
if(NOT SEL_VASM)
  message(WARNING "vasmm68k_mot not found: the {name} replayer is not built")
  return()
endif()
{NEEDINC}set(HN_DIR "${{PROJECT_SOURCE_DIR}}/third_party/{name}")
set(HN_BIN "${{CMAKE_CURRENT_BINARY_DIR}}/{name}.bin")
set(HN_C "${{CMAKE_CURRENT_BINARY_DIR}}/{name}_blob.c")
add_custom_command(OUTPUT "${{HN_BIN}}"
  COMMAND "${{SEL_VASM}}" -quiet -m{ASM} -no-opt -Fbin -ldots -DTEST=0 -I "${{HN_DIR}}" -I "${{PROJECT_SOURCE_DIR}}/third_party/hippo_native_include"
    -I "${{CMAKE_CURRENT_SOURCE_DIR}}/../kplayer/asm-include" -I "${{AMIGA_GCC_ROOT}}/m68k-amigaos/ndk-include"
    -o "${{HN_BIN}}" "${{HN_DIR}}/{s}"
  DEPENDS "${{HN_DIR}}/{s}"
  COMMENT "Assembling {name}")
add_custom_command(OUTPUT "${{HN_C}}"
  COMMAND "${{CMAKE_COMMAND}}" -DIN="${{HN_BIN}}" -DOUT="${{HN_C}}" -DNAME={name} -P "${{CMAKE_CURRENT_SOURCE_DIR}}/../hippo_native/bin2c.cmake"
  DEPENDS "${{HN_BIN}}" "${{CMAKE_CURRENT_SOURCE_DIR}}/../hippo_native/bin2c.cmake"
  COMMENT "Embedding {name}")
sel_add_plugin({name} 1 adapter.c ../hippo_native/hn_common.c probe.c "${{HN_C}}" AMIGA_MANIFEST probe.c)
""")
gate = "\n# Hippo native players wrapped for the Amiga (I1503H batch B): LoadSeg modules, HW kind, kplayer pattern.\nif(SEL_AMIGA)\n" + \
       "".join(f"  add_subdirectory(replayers/{p[0]})\n" for p in P) + "endif()\n"
f = f"{ROOT}/plugins/CMakeLists.txt"; t = open(f).read()
if "I1503H batch B" not in t:
    anchor = "  add_subdirectory(replayers/kplayer)\nendif()\n"
    assert anchor in t
    open(f, "w").write(t.replace(anchor, anchor + gate))
