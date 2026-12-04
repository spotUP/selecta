#!/usr/bin/env python3
"""Drag-resize the Selecta window by its bottom-right corner with real mouse events (RESIZE-STRETCH-8C4F).

Mac only. Grows the window by --dx/--dy in --steps moves, then drags back, so the window ends at its old size.
Needs Accessibility permission for the terminal that runs it (System Settings > Privacy & Security > Accessibility).
Exits 1 when the window did not change size at the far end of the drag.

    SELECTA_RESIZE_TRACE=1 <selecta> 2> trace.log &   then   python3 scripts/dev/drag_resize.py
"""
import argparse
import ctypes
import ctypes.util
import subprocess
import sys
import time


class CGPoint(ctypes.Structure):
    _fields_ = [("x", ctypes.c_double), ("y", ctypes.c_double)]


cg = ctypes.CDLL(ctypes.util.find_library("CoreGraphics"))
cf = ctypes.CDLL(ctypes.util.find_library("CoreFoundation"))
cg.CGEventCreateMouseEvent.restype = ctypes.c_void_p
cg.CGEventCreateMouseEvent.argtypes = [ctypes.c_void_p, ctypes.c_uint32, CGPoint, ctypes.c_uint32]
cg.CGEventPost.argtypes = [ctypes.c_uint32, ctypes.c_void_p]
cf.CFRelease.argtypes = [ctypes.c_void_p]
MOUSE_DOWN, MOUSE_UP, MOUSE_MOVED, MOUSE_DRAGGED = 1, 2, 5, 6


def mouse(kind, x, y):
    ev = cg.CGEventCreateMouseEvent(None, kind, CGPoint(x, y), 0)
    cg.CGEventPost(0, ev)  # kCGHIDEventTap
    cf.CFRelease(ev)


def bounds(name):
    """x, y, w, h of the process's first window, in screen points from the top left."""
    script = ('tell application "System Events" to tell (first process whose name contains "%s") '
              'to get (position of window 1) & (size of window 1)' % name)
    out = subprocess.run(["osascript", "-e", script], capture_output=True, text=True)
    if out.returncode != 0:
        sys.exit("drag_resize: no window of a process named like '%s': %s" % (name, out.stderr.strip()))
    return [int(v) for v in out.stdout.split(",")]


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--name", default="selecta", help="part of the process name (case ignored)")
    ap.add_argument("--dx", type=int, default=240)
    ap.add_argument("--dy", type=int, default=160)
    ap.add_argument("--steps", type=int, default=20)
    ap.add_argument("--step-ms", type=int, default=40)
    a = ap.parse_args()

    x, y, w, h = bounds(a.name)
    cx, cy = x + w - 2, y + h - 2  # inside the corner resize zone
    print("drag_resize: window %dx%d at %d,%d; dragging corner %d,%d by %+d,%+d and back" % (w, h, x, y, cx, cy, a.dx, a.dy))
    mouse(MOUSE_MOVED, cx, cy)
    time.sleep(0.2)
    mouse(MOUSE_DOWN, cx, cy)
    time.sleep(0.1)
    try:
        for i in range(1, a.steps + 1):
            mouse(MOUSE_DRAGGED, cx + a.dx * i / a.steps, cy + a.dy * i / a.steps)
            time.sleep(a.step_ms / 1000)
        time.sleep(0.3)
        far = bounds(a.name)
        for i in range(a.steps - 1, -1, -1):
            mouse(MOUSE_DRAGGED, cx + a.dx * i / a.steps, cy + a.dy * i / a.steps)
            time.sleep(a.step_ms / 1000)
    finally:
        mouse(MOUSE_UP, cx, cy)
    print("drag_resize: far end %dx%d, now %dx%d" % (far[2], far[3], *bounds(a.name)[2:]))
    if far[2:] == [w, h]:
        sys.exit("drag_resize: FAIL, the window did not resize (Accessibility permission? corner covered?)")


if __name__ == "__main__":
    main()
