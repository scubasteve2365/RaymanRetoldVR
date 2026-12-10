"""Motion cadence from grabseq strips (lab `grabseq n y0 h name`, build 26).

    py -3.12 strip_motion.py <folder> <name> <mod log> [x0 x1]

Each strip is a band of rows of the left eye on consecutive frames. For each frame pair it finds the horizontal
shift that best lines up the band (background, from the whole width or x0..x1), and separately the shift of the
part that differs most from the background-aligned previous frame (the moving character). Prints shift per frame
and the mean by position in the game's 6-frame cycle (frames since the last frame with 0 logic steps, from the
CAMTRACE line just before each GSEQ line in the log). Even shifts at every position = smooth.
"""
import re
import statistics as st
import sys
from pathlib import Path

import numpy as np
from PIL import Image

folder, name, log = Path(sys.argv[1]), sys.argv[2], sys.argv[3]
files = sorted(folder.glob(f"{name}_*.bmp"))
imgs = [np.asarray(Image.open(f).convert("L"), dtype=np.float32) for f in files]
w = imgs[0].shape[1]
x0, x1 = (int(sys.argv[4]), int(sys.argv[5])) if len(sys.argv) > 5 else (0, w)

steps = []  # steps of the frame each strip belongs to
last_steps = None
for l in open(log, encoding="utf-8", errors="replace"):
    m = re.search(r"CAMTRACE t [\d.]+ frame \d+ steps (-?\d+)", l)
    if m:
        last_steps = int(m[1])
    m = re.search(r"GSEQ (\d+) t", l)
    if m:
        steps.append(last_steps)
steps = steps[-len(imgs):]


def shift(a, b, lo, hi, maxs=120):
    """Subpixel shift s so b[x] ~ a[x - s], by column profiles (mean over rows), parabola peak."""
    pa = a[:, lo:hi].mean(0)
    pb = b[:, lo:hi].mean(0)
    pa = pa - pa.mean()
    pb = pb - pb.mean()
    best, scores = None, {}
    for s in range(-maxs, maxs + 1):
        if s >= 0:
            x, y = pa[: len(pa) - s], pb[s:]
        else:
            x, y = pa[-s:], pb[: len(pb) + s]
        if len(x) < 50:
            continue
        sc = float(np.dot(x, y) / (np.linalg.norm(x) * np.linalg.norm(y) + 1e-6))
        scores[s] = sc
        if best is None or sc > scores[best]:
            best = s
    if best - 1 in scores and best + 1 in scores:
        y0, y1, y2 = scores[best - 1], scores[best], scores[best + 1]
        d = y0 - 2 * y1 + y2
        return best + (0.5 * (y0 - y2) / d if d else 0), scores[best]
    return float(best), scores[best]


rows = []
for i in range(1, len(imgs)):
    s, q = shift(imgs[i - 1], imgs[i], x0, x1)
    rows.append((i, steps[i] if i < len(steps) else None, s, q))
phase, last0 = [], None
for k, r in enumerate(rows):
    if r[1] == 0:
        last0 = k
    phase.append(None if last0 is None else k - last0)
print("frame steps shift(px) match phase")
for r, p in zip(rows, phase):
    print(f"{r[0]:4d} {str(r[1]):>4} {r[2]:8.2f} {r[3]:.3f} {p}")
sh = [r[2] for r in rows]
print(f"mean shift {st.mean(sh):.2f} px, sd {st.pstdev(sh):.2f} ({st.pstdev(sh) / abs(st.mean(sh)) * 100 if st.mean(sh) else 0:.1f} %)")
byp = {}
for r, p in zip(rows, phase):
    if p is not None:
        byp.setdefault(p % 6, []).append(r[2])
for p in sorted(byp):
    print(f"cycle pos {p}: mean {st.mean(byp[p]):.2f} px over {len(byp[p])}")
