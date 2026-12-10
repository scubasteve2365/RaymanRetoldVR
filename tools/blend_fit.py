"""Fit which frame's logic count (a) and blend (b) Rayman is drawn with, from rayman_track.py output files.
    py -3.12 blend_fit.py <track.txt> [...]
Model: shown_k = n_(k-a) - (1 - D8_(k-b)); move_k = shown_k - shown_(k-1), in ticks; px per tick fitted."""
import re, sys
import numpy as np
for f in sys.argv[1:]:
    rows = []
    for l in open(f):
        m = re.match(r"\s*(\d+)\s+(-?\d+)\s+([\d.]+)\s+[\d.]+\s+\S+\s+\S+\s+(\S+)", l)
        if m: rows.append((int(m[2]), float(m[3]), float(m[4])))
    st = np.array([r[0] for r in rows]); d8 = np.array([r[1] for r in rows]); rel = np.array([r[2] for r in rows])
    n = np.cumsum(st)
    out = []
    for a in range(3):
        for b in range(3):
            k0 = 3
            shown = np.array([n[k - a] - (1 - d8[k - b]) for k in range(k0 - 1, len(rows))])
            mv = np.diff(shown); y = rel[k0:]
            s = float(np.dot(mv, y) / np.dot(mv, mv)); res = float(np.sqrt(np.mean((y - s * mv) ** 2)))
            out.append((res, a, b, s))
    print(f)
    for res, a, b, s in sorted(out)[:4]: print(f"  a {a} b {b}: px/tick {s:7.2f} residual {res:.2f} px")
