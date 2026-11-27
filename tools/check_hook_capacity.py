#!/usr/bin/env python3
"""PI-EXIT-SEGV: every replayer adapter's g_hooks array holds the tags its entry point writes.

An adapter that fills NAME..MEMORY through <x>_static_hooks(g_hooks) (probe.c) and then appends its runtime hooks plus END
must size g_hooks to static + runtime + 1. bbmp_ay held 13 for 14 tags: the END tag clobbered the next .bss object
(ay::g_data_dir, a std::string), so its destructor freed a bad pointer inside exit() and every Pi render exited 139.
sid held 16 for 18 (over the libsidplayfp NullSid guard). The count is static: adapters whose static count this cannot
read (no plain `return Nu;`) are skipped, so this proves only the adapters it lists.
usage: check_hook_capacity.py [repo root]
"""
import glob
import os
import re
import sys


def main(root: str) -> int:
    bad = checked = 0
    for adapter in sorted(glob.glob(os.path.join(root, "plugins", "*", "*", "adapter.c*"))):
        src = open(adapter, encoding="utf-8", errors="replace").read()
        call = re.search(r"(\w+_static_hooks)\(g_hooks\)", src)
        arr = re.search(r"static sel_tag g_hooks\[(\d+)\]", src)
        probe = os.path.join(os.path.dirname(adapter), "probe.c")
        if not call or not arr or not os.path.exists(probe):
            continue
        body = re.search(call.group(1) + r"\s*\(sel_tag\s*\*\s*\w+\)\s*\{(.*?)\n\}", open(probe, encoding="utf-8").read(), re.S)
        ret = re.findall(r"return\s+(\d+)u?\s*;", body.group(1)) if body else []
        if len(ret) != 1:
            continue
        entry = src[call.end():]
        entry = entry[:entry.find("\n}")]
        writes = len(re.findall(r"g_hooks\[\w+\+\+\]", entry)) + len(re.findall(r"g_hooks\[\w+\]\s*,\s*SEL_TAG_END", entry))
        need, have = int(ret[0]) + writes, int(arr.group(1))
        checked += 1
        if need > have:
            bad += 1
            print(f"FAIL {os.path.relpath(adapter, root)}: g_hooks[{have}] but the entry writes {need} tags")
    print(f"hook_capacity checked={checked} bad={bad}")
    return 1 if bad or checked == 0 else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..")))
