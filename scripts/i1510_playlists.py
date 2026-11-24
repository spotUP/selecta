#!/usr/bin/env python3
"""I1510: one HippoPlayer .prg (HiPPrg) per ~/Downloads/mods directory, entries = Modland URLs.
Match = same file size + same basename (case-insensitive) in Modland's allmods.txt ("size<TAB>path").
Resumable: results.json in OUT records each finished directory; rerun skips them (--redo to force).
Read-only on the mods tree. Writer format: thoughts/shared/research/2026-10-22_playlist-formats-and-hippoplayer-server.md
(`HiPPrg\\n\\n`, then `url#name=<text>` per line; src/library/playlist/formats/hippo.c reads it)."""
import json, os, re, sys, urllib.parse
MODS = os.path.expanduser("~/Downloads/mods")
OUT = "/private/tmp/claude-501/-Users-spot-Code-MusicPlayer/375295a2-178b-4574-9a64-0f98b1f4546d/scratchpad/i1510"
BASE = "https://ftp.modland.com/pub/modules/"
EXT = {"mod","xm","it","med","mptm","s3m","mo3","dbm","dmf","669","stm","ult","mtm","okt","ahx","far","amf","ams","mdl","psm","j2b","umx","digi","fst"}

def load_index():
    idx = {}
    with open(os.path.join(OUT, "allmods.txt"), encoding="utf-8", errors="replace") as f:
        for line in f:
            size, _, path = line.rstrip("\n").partition("\t")
            if size.isdigit():
                idx.setdefault(int(size), []).append(path)
    return idx

def norm(fn):
    stem = fn.rsplit(".", 1)[0].lower()
    stem = stem.split(" - ", 1)[-1]  # Modland names drop the "artist - " prefix
    return re.sub(r"[^a-z0-9]", "", stem)

def match(cands, fn, dirname):
    """Same size is required; then the title must match, or (weaker) the Modland folder matches the directory."""
    ext = fn.rsplit(".", 1)[-1].lower()
    n = norm(fn)
    cands = [p for p in cands if p.rsplit(".", 1)[-1].lower() == ext or p.endswith("." + ext)]
    for p in cands:
        if norm(p.rsplit("/", 1)[-1]) == n:
            return p
    d = re.sub(r"[^a-z0-9]", "", dirname.lower())
    for p in cands:
        if d and d in re.sub(r"[^a-z0-9]", "", p.split("/", 1)[-1].lower()):
            return p
    return None

def pick(paths, dirname):
    d = dirname.lower()
    for p in paths:  # prefer the Modland artist folder that matches the directory name
        if d in p.lower():
            return p
    return paths[0]

def main():
    redo = "--redo" in sys.argv
    rpath = os.path.join(OUT, "results.json")
    res = json.load(open(rpath)) if os.path.exists(rpath) else {}
    idx = None
    dirs = sorted(os.path.join(c, d) for c in ("artists", "netlabels", "various")
                  for d in (sorted(os.listdir(os.path.join(MODS, c))) if c != "various" else [""])
                  if os.path.isdir(os.path.join(MODS, c, d)))
    for rel in dirs:
        if rel in res and not redo:
            continue
        idx = idx or load_index()
        root = os.path.join(MODS, rel)
        found, missing = [], []
        for dp, _, fs in os.walk(root):
            for fn in sorted(fs):
                if fn.rsplit(".", 1)[-1].lower() not in EXT:
                    continue
                p = match(idx.get(os.path.getsize(os.path.join(dp, fn)), []), fn, os.path.basename(rel))
                if p:
                    found.append((BASE + urllib.parse.quote(p), fn))
                else:
                    missing.append(fn)
        name = rel.replace("/", "_").replace(" ", "_")
        if found:
            with open(os.path.join(OUT, "prg", name + ".prg"), "w", encoding="latin-1", errors="replace", newline="\n") as f:
                f.write("HiPPrg\n\n")
                for u, fn in found:
                    f.write("%s#name=%s\n" % (u, fn.replace("#", " ")))
        res[rel] = {"found": len(found), "missing": missing}
        json.dump(res, open(rpath, "w"), indent=1)  # recorded per directory
        print(rel, len(found), len(missing))

if __name__ == "__main__":
    main()
