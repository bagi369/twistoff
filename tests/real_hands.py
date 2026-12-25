"""Turns ChromeOS touchpad logs into the format that replay.c reads.

usage: python3 real_hands.py FOLDER > recordings.csv
"""
import collections
import glob
import math
import os
import re
import sys

SLOT, X, Y, ID, PRESSURE = 0x2F, 0x35, 0x36, 0x39, 0x3A
MICE = ("logitech", "magicmouse", "ms-precision-mouse")  # the folder has a few of those too
EVENT = re.compile(r"E: (\d+\.\d+) ([0-9a-fA-F]{4}) ([0-9a-fA-F]{4}) (-?\d+)")


def read(path):
    """Returns [(time, {id: (x_mm, y_mm)}, button)], or None if it cannot be measured."""
    axes, slots, slot, button, frames = {}, collections.defaultdict(dict), 0, 0, []
    for line in open(path, errors="replace"):
        if line.startswith("# absinfo:"):
            axis, *info = [int(v) for v in line.split(":")[1].split()]
            axes[axis] = info
            continue
        event = EVENT.match(line)
        if not event:
            continue
        time, kind, code, value = float(event[1]), int(event[2], 16), int(event[3], 16), int(event[4])
        if kind == 1 and code == 0x110:
            button = value
        elif kind == 3 and code == SLOT:
            slot = value
        elif kind == 3:
            slots[slot][code] = value
        elif kind == 0 and code == 0:
            down = {s[ID]: (s[X], s[Y]) for s in slots.values() if s.get(ID, -1) >= 0 and X in s and Y in s}
            frames.append((time, down, button))
    if X not in axes or Y not in axes or not frames:
        return None
    (left, right), (top, bottom) = axes[X][:2], axes[Y][:2]
    per_x, per_y = (axes[a][4] if len(axes[a]) > 4 else 0 for a in (X, Y))
    if not per_x or not per_y:  # older logs do not say how big the touchpad was; assume 100 mm wide
        per_x = (right - left) / 100
        per_y = per_x if (bottom - top) / per_x < 90 else (bottom - top) / 60
    return [(t, {i: ((x - left) / per_x, (bottom - y) / per_y) for i, (x, y) in down.items()}, b)
            for t, down, b in frames]


def with_rests(frames):
    """The logs say nothing while fingers lie still. A trackpad does, so repeat the last frame."""
    for (t, down, button), after in zip(frames, frames[1:] + [None]):
        yield t, down, button
        if after and down:
            for i in range(1, 600):
                if t + i * 0.01 >= after[0] - 0.004:
                    break
                yield t + i * 0.01, down, button


def main():
    out = sys.stdout
    folder = os.path.join(sys.argv[1], "tests")
    for path in sorted(glob.glob(os.path.join(folder, "**", "*.log"), recursive=True)):
        name = os.path.relpath(path, folder)
        frames = None if name.startswith(MICE) else read(path)
        if not frames:
            continue
        out.write(f"# recording {name}\n")
        recent = collections.deque()
        for t, down, button in with_rests(frames):
            # Would macOS be moving the pointer? One finger moves while the others lie still.
            while recent and recent[0][0] < t - 0.12:
                recent.popleft()
            moving = still = 0
            for i, (x, y) in down.items():
                was = next((d[i] for _, d in recent if i in d), None)
                if was:
                    far = math.hypot(x - was[0], y - was[1]) > 1.2
                    moving += far
                    still += not far
            pointing = int(moving == 1 and (still > 0 or len(down) == 1))
            recent.append((t, down))
            if not down:
                out.write(f"0,{t:.4f},0,,,,,,,,,-\n")
            for i, (x, y) in down.items():
                out.write(f"0,{t:.4f},{len(down)},{x:.2f},{y:.2f},1,4,{i},0,{button},{pointing},-\n")


main()
