#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Build Psycle's native plugins as shared libraries for bbmp-psycle.

    build_plugins.py <root> <out> <compat>

<root> has psycle-plugins, psycle-helpers, universalis, diversalis and
external-packages/stk-4.5.0 of Psycle's sources. What a plugin is made of is read
from its Visual Studio project (psycle-plugins/msvc/*.msvc-2022.vcxproj): the name of
the project is the name of the DLL that songs ask for, and its list of sources and
definitions is the one the Windows plugins are built from. The libraries go to <out>
as <name>.so, the name in lower case.

Plugins that can't be built are told on stderr and left out; the helper then treats
them as it treats a plugin that doesn't exist. The exit status is 0 when at least
the plugins in REQUIRED were built.

Amiga (BBMP_PSYCLE_AMIGA=<binutils prefix>, BBMP_PSYCLE_CXX=<cross compiler and its flags>):
AmigaOS has no shared libraries and its hunk objects cannot be partially linked, so the
plugins are linked into the psycle module instead. Every global a plugin's objects define
is renamed with objcopy to bbpsy<n>_<name>, the same in all of that plugin's objects, so
that the 64 plugins (each with its GetInfo, its class mi, its copy of STK) don't collide;
what they use from outside (libstdc++, the helpers in the module) is left as it is. The
objects go to <out>/libbbpsy_machines.a and the table of their entries, by the name of
the library a song asks for, to <out>/bbpsy_machines.cpp (compat.hpp's LoadLibrary).
"""

import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

# Not plugins, or not for here: the SoundFont player needs FluidSynth and a SoundFont
# file that no song brings along, and the MIDI output plugin sends to MIDI devices.
SKIP = {"fluidsynth", "fs-sf2-player", "ymidi", "dsp", "blwtbl"}
# Projects that are libraries of other plugins: their sources become part of those.
LIBRARIES = {"dsp", "blwtbl"}
REQUIRED = {"arguru-synth-2f", "blitz12", "jmdrum", "pooplog-fm-laboratory"}
# Plugins that are built a second time as they were before Psycle's revision of its
# plugins in 2010, for the songs of before: <folder>/<name>.so, from the project
# <name> with a definition more.
BEFORE = {"before-2010/eq3": ("eq3", "BBMP_EQ3_BEFORE_2010")}
# What a plugin exports (plugin_interface.hpp PSYCLE__PLUGIN__INSTANTIATOR); on Amiga, the entries of the table.
ENTRIES = ("GetInfo", "CreateMachine", "DeleteMachine")


def project(path):
    text = open(path, encoding="utf-8-sig", errors="replace").read()
    if path.endswith(".vcproj"):        # Visual Studio 2008 and older
        sources = [s.replace("\\", "/") for s in re.findall(r'RelativePath="([^"]+\.(?:cpp|c|cc))"', text, re.I)]
        found_defines = re.findall(r'PreprocessorDefinitions="([^"]*)"', text)
        uses = [os.path.basename(r.replace("\\", "/")).split(".")[0].lower()
                for r in re.findall(r'RelativePathToProject="([^"]+)"', text)]
    else:
        sources = [s.replace("\\", "/") for s in re.findall(r'<ClCompile Include="([^"]+)"', text)]
        found_defines = re.findall(r"<PreprocessorDefinitions>([^<]*)</PreprocessorDefinitions>", text)
        uses = [os.path.basename(r.replace("\\", "/")).split(".msvc")[0].lower()
                for r in re.findall(r'<ProjectReference Include="([^"]+)"', text)]
    defines = set()
    for found in found_defines:
        for d in found.split(";"):
            if d and not d.startswith("%") and d not in ("NDEBUG", "_DEBUG", "WIN32", "_WINDOWS", "_USRDLL"):
                defines.add(d)
    return sources, sorted(defines), uses


def main():
    root, out, compat = (os.path.abspath(a) for a in sys.argv[1:4])
    suffix = sys.argv[4] if len(sys.argv) > 4 else ".msvc-2022.vcxproj"
    msvc = os.path.join(root, "psycle-plugins", "msvc")
    obj = os.path.join(out, ".obj")
    os.makedirs(obj, exist_ok=True)
    stk = os.path.join(root, "external-packages", "stk-4.5.0")
    flags = ["-std=gnu++14", "-O2", "-fPIC", "-w", "-fpermissive", "-fno-gnu-unique", "-DNDEBUG",
             "-D__LITTLE_ENDIAN__", "-include", os.path.join(compat, "plugin.hpp"), "-I" + compat,
             "-I" + os.path.join(root, "psycle-plugins", "src"),
             "-I" + os.path.join(root, "psycle-helpers", "src"),
             "-I" + os.path.join(root, "universalis", "src"),
             "-I" + os.path.join(root, "diversalis", "src"),
             "-I" + os.path.join(stk, "include"), "-I" + os.path.join(stk, "modland")]
    if sys.platform == "darwin":    # clang: no GNU unique symbols, narrowing let by, Apple's sincos
        flags.remove("-fno-gnu-unique")
        flags += ["-Wno-c++11-narrowing", "-include", os.path.join(compat, "darwin.h")]
    flags += os.environ.get("BBMP_PSYCLE_CXXFLAGS", "").split()
    amiga = os.environ.get("BBMP_PSYCLE_AMIGA")
    cxx = ["g++"]
    if amiga:   # big endian, no PIC, no GNU unique, not Apple
        cxx = os.environ["BBMP_PSYCLE_CXX"].split()
        flags = [f for f in flags if f not in ("-fPIC", "-fno-gnu-unique", "-D__LITTLE_ENDIAN__", "-Wno-c++11-narrowing")]
        if os.path.join(compat, "darwin.h") in flags:
            at = flags.index(os.path.join(compat, "darwin.h"))
            del flags[at - 1:at + 1]    # the pair, not the first -include (plugin.hpp's)
        # diversalis can't detect AmigaOS: the same prelude the engine gets (CMakeLists.txt), before plugin.hpp
        flags = ["-include", os.path.join(compat, "amiga.hpp")] + flags
    # <stk/Stk.h> is what the plugins include
    os.makedirs(os.path.join(stk, "modland"), exist_ok=True)
    link = os.path.join(stk, "modland", "stk")
    if not os.path.islink(link):
        os.symlink(os.path.join(stk, "include"), link)

    projects = {}
    for name in sorted(os.listdir(msvc)):
        if name.endswith(suffix):
            projects[name.split(".msvc")[0].lower()] = project(os.path.join(msvc, name))

    def place(source):
        path = os.path.normpath(os.path.join(msvc, source))
        # the projects have STK's sources next to its headers, and older ones an older STK
        path = re.sub(r"/stk-[0-9.]+/(?:stk|src)/", "/stk-4.5.0/src/", path)
        return path

    helpers = os.path.join(out, ".obj", "libhelpers.a")

    for variant, (name, define) in BEFORE.items():
        if name in projects:
            sources, defines, uses = projects[name]
            projects[variant] = (sources, defines + [define], uses)
            os.makedirs(os.path.join(out, os.path.dirname(variant)), exist_ok=True)

    def build(name):
        sources, defines, uses = projects[name]
        sources = list(sources)
        for lib in uses:
            if lib in LIBRARIES:
                sources += projects[lib][0]
                # a library of a library: the wave tables use the dsp library
                for lib2 in projects[lib][2]:
                    if lib2 in LIBRARIES:
                        sources += projects[lib2][0]
        seen, objects = set(), []
        where = os.path.join(obj, name)
        os.makedirs(where, exist_ok=True)
        for source in sources:
            path = place(source)
            if path in seen:
                continue
            seen.add(path)
            o = os.path.join(where, re.sub(r"[^A-Za-z0-9]+", "_", os.path.relpath(path, root)) + ".o")
            done = subprocess.run([*cxx, *flags, *("-D" + d for d in defines), "-c", path, "-o", o],
                                  capture_output=True, text=True, errors="replace")
            if done.returncode:
                errors = [l for l in done.stderr.splitlines() if "error" in l][:3]
                return name, "\n    ".join([os.path.relpath(path, root)] + errors)
            objects.append(o)
        if amiga:
            return name, rename(name, objects)
        target = os.path.join(out, name + ".so")
        own = [] if sys.platform == "darwin" else ["-Wl,-Bsymbolic", "-Wl,--no-undefined"]
        done = subprocess.run(["g++", "-shared", "-o", target, *objects, helpers,
                               *own, "-lm", "-lpthread"],
                              capture_output=True, text=True, errors="replace")
        if done.returncode:
            errors = [l for l in done.stderr.splitlines() if "undefined" in l or "error" in l][:3]
            return name, "\n    ".join(["linking"] + errors)
        return name, ""

    def rename(name, objects):
        # every global the plugin defines, in all its objects (hunk names have a leading _)
        prefix = "bbpsy%d_" % names.index(name)
        defined = set()
        for o in objects:
            listed = subprocess.run([amiga + "nm", o], capture_output=True, text=True, errors="replace").stdout
            for line in listed.splitlines():
                f = line.split()
                if len(f) == 3 and f[1].isupper() and f[1] != "U" and f[2].startswith("_"):
                    defined.add(f[2])
        for entry in ENTRIES:
            if "_" + entry not in defined:
                return "no " + entry
        table = os.path.join(obj, name, "renames")
        with open(table, "w") as t:
            t.writelines("%s _%s%s\n" % (d, prefix, d[1:]) for d in sorted(defined))
        for o in objects:
            # The hunk section of an inline function or vtable is named after its symbol
            # (.text._ZN2mi4WorkEPfS0_ii, .rodata._ZTV2mi), and the Amiga ld keeps only the
            # first section of a name, whatever its symbols are called. Renaming the symbol
            # alone left every plugin's class mi on one plugin's vtable (PSY-AMIGA-SILENCE),
            # so the sections get the plugin's prefix too.
            sections = section_renames(o, prefix, defined)
            done = subprocess.run([amiga + "objcopy", "--redefine-syms=" + table, *sections, o],
                                  capture_output=True, text=True, errors="replace")
            if done.returncode:
                return "objcopy: " + done.stderr.strip()[:200]
        return ""

    def sections_of(o):
        listed = subprocess.run([amiga + "objdump", "-h", o], capture_output=True, text=True, errors="replace").stdout
        return [f[1] for f in (l.split() for l in listed.splitlines()) if len(f) >= 7 and f[0].isdigit()]

    def section_renames(o, prefix, defined):
        out = []
        for sec in sections_of(o):
            kind, dot, sym = sec[1:].partition(".")
            if dot and "_" + sym in defined:
                out.append("--rename-section=%s=.%s.%s%s" % (sec, kind, prefix, sym))
        return out

    def shared_sections(built):
        # a named section (.kind.symbol) in the objects of two plugins is merged by the linker;
        # not the per-object exception frame list, nor gcc's local clones (.isra., .constprop.,
        # .part.), which ld keeps apart (no "duplicate section" warning for them)
        local = re.compile(r"__EH_FRAME_OBJECT__|\.(isra|constprop|part|cold)\.?")
        owners = {}
        for n in built:
            for dp, _, fs in os.walk(os.path.join(obj, n)):
                for f in fs:
                    if f.endswith(".o"):
                        for sec in sections_of(os.path.join(dp, f)):
                            if sec.count(".") >= 2 and not local.search(sec):
                                owners.setdefault(sec, set()).add(n)
        return sorted(s for s, o in owners.items() if len(o) > 1)

    names = [n for n in projects if n not in SKIP]
    # at most JOBS compilers at once (default 4; one per core filled the memory once)
    with ThreadPoolExecutor(max_workers=int(os.environ.get("JOBS") or 4)) as pool:
        results = list(pool.map(build, names))
    built = [n for n, why in results if not why]
    for n, why in results:
        if why:
            print(f"not built: {n}: {why}", file=sys.stderr)
    print(f"{len(built)} of {len(names)} plugins built", file=sys.stderr)
    if amiga:
        shared = shared_sections(built)
        if shared:
            print("%d sections shared by plugins, the linker would merge them: %s" % (len(shared), ", ".join(shared[:5])), file=sys.stderr)
            sys.exit(1)
        lib = os.path.join(out, "libbbpsy_machines.a")
        if os.path.exists(lib):
            os.remove(lib)
        objects = sorted(os.path.join(dp, f) for n in built for dp, _, fs in os.walk(os.path.join(obj, n)) for f in fs if f.endswith(".o"))
        subprocess.run([amiga + "ar", "rcs", lib, *objects], check=True)
        with open(os.path.join(out, "bbpsy_machines.cpp"), "w") as c:
            c.write("// Generated by build_plugins.py: the plugins linked into the Amiga psycle module.\n")
            c.write('#include "compat.hpp"\nextern "C" {\n')
            for n in built:
                c.writelines("void bbpsy%d_%s();\n" % (names.index(n), e) for e in ENTRIES)
            c.write("const bbpsy_machine bbpsy_machines[] = {\n")
            for n in built:
                i = names.index(n)
                c.write('  {"%s", (void*)&bbpsy%d_%s, (void*)&bbpsy%d_%s, (void*)&bbpsy%d_%s},\n' % (n, i, ENTRIES[0], i, ENTRIES[1], i, ENTRIES[2]))
            c.write("  {nullptr, nullptr, nullptr, nullptr}};\n}\n")
    return 0 if REQUIRED <= set(built) else 1


if __name__ == "__main__":
    sys.exit(main())
