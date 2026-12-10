"""Rayman against the ground, frame by frame, from grabseq strips (build 26).

    py -3.12 rayman_track.py <folder> <name> <mod log>

For each pair of consecutive strips: Rayman's screen move (2D block match of a box around him, found by his red
body colour) and the ground's screen move (block match of a ground box beside him, same depth roughly). Rayman's
move through the world per frame = his screen move minus the ground's. Printed per frame with the logic steps of
that frame (CAMTRACE line before each GSEQ line) and the frame time, then grouped by position in the 6-frame cycle.
"""
import re
import statistics as st
import sys
from pathlib import Path

import numpy as np
from PIL import Image

folder, name, log = Path(sys.argv[1]), sys.argv[2], sys.argv[3]
files = sorted(folder.glob(f"{name}_*.bmp"))
rgb = [np.asarray(Image.open(f).convert("RGB")).astype(np.float32) for f in files]
gray = [a.mean(2) for a in rgb]

steps, times, last = [], [], None
for l in open(log, encoding="utf-8", errors="replace"):
    m = re.search(r"CAMTRACE t [\d.]+ frame \d+ steps (-?\d+) interp ([-\d.]+)", l)
    if m:
        last = (int(m[1]), float(m[2]))
    m = re.search(r"GSEQ (\d+) t ([\d.]+)", l)
    if m:
        steps.append(last)
        times.append(float(m[2]))
steps, times = steps[-len(files):], times[-len(files):]


def find_rayman(a):
    m = (a[:, :, 0] > 140) & (a[:, :, 1] < 50) & (a[:, :, 2] < 70)
    ys, xs = np.nonzero(m)
    return (int(np.median(xs)), int(np.median(ys))) if len(xs) > 20 else None


def match(a, b, x, y, hw, hh, r=40, ry=12):
    """Shift (dx, dy) so that b at (x+dx, y+dy) matches a's box at (x, y); subpixel in x by parabola."""
    t = a[y - hh:y + hh, x - hw:x + hw]
    best, sc = None, {}
    for dy in range(-ry, ry + 1):
        for dx in range(-r, r + 1):
            c = b[y + dy - hh:y + dy + hh, x + dx - hw:x + dx + hw]
            if c.shape != t.shape:
                continue
            s = float(np.abs(c - t).mean())
            sc[(dx, dy)] = s
            if best is None or s < sc[best]:
                best = (dx, dy)
    dx, dy = best
    fx = float(dx)
    if (dx - 1, dy) in sc and (dx + 1, dy) in sc:
        y0, y1, y2 = sc[(dx - 1, dy)], sc[best], sc[(dx + 1, dy)]
        d = y0 - 2 * y1 + y2
        if d > 0:
            fx = dx + 0.5 * (y0 - y2) / d
    return fx, dy, sc[best]


H = gray[0].shape[0]
rows = []
for i in range(1, len(files)):
    p = find_rayman(rgb[i - 1])
    if not p:
        rows.append(None)
        continue
    x, y = p
    y = min(max(y, 60), H - 60)
    rx, ry_, rq = match(gray[i - 1], gray[i], x, y + 10, 40, 45)
    gx, gy, gq = match(gray[i - 1], gray[i], x - 420, H - 70, 260, 50)
    rows.append((i, steps[i], times[i] - times[i - 1], rx, gx, rx - gx, rq, gq))

print(" i  steps interp   dt    rayman  ground  rel   (match err r/g)")
phase, last0 = [], None
for k, r in enumerate(rows):
    if r and r[1] and r[1][0] == 0:
        last0 = k
    phase.append(None if last0 is None else k - last0)
    if r:
        s = r[1] or (None, None)
        print(f"{r[0]:3d} {s[0]!s:>3} {s[1]!s:>6} {r[2]:6.2f} {r[3]:7.2f} {r[4]:7.2f} {r[5]:6.2f}  ({r[6]:.1f}/{r[7]:.1f})")
ok = [r for r in rows if r]
for k, lab in ((3, "rayman"), (4, "ground"), (5, "rel")):
    v = [r[k] for r in ok]
    print(f"{lab}: mean {st.mean(v):.2f} px/frame, sd {st.pstdev(v):.2f}")
byp = {}
for r, p in zip(rows, phase):
    if r and p is not None:
        byp.setdefault(p % 6, []).append(r)
print("cycle pos (frames after the 0-step frame): rayman / ground / rel mean px")
for p in sorted(byp):
    g = byp[p]
    print(f"  {p}: {st.mean(r[3] for r in g):6.2f} {st.mean(r[4] for r in g):6.2f} {st.mean(r[5] for r in g):6.2f}  n={len(g)}")
