"""Frame cadence check from CAMTRACE lines (lab `camtrace n` while Rayman runs at steady speed).

    py -3.12 cadence.py <camtrace.txt> [skip_frames]

At 72 Hz with 60 logic steps a second, 1 frame in 6 runs no step. If the picture follows the logic steps instead of
time, the camera's move per frame wobbles in a 6-frame pattern. This prints the move per frame (game units, and
divided by that frame's time), the mean move by position after the last zero-step frame, and the frame-to-frame
spread. A smooth camera has the same move at every position (spread only from noise).
"""
import math
import re
import statistics as st
import sys

rows = []
for l in open(sys.argv[1], encoding="utf-8", errors="replace"):
    m = re.search(r"CAMTRACE t ([\d.]+) frame (\d+) steps (-?\d+) interp ([-\d.]+) \| C (\S+) (\S+) (\S+)", l)
    if m:
        rows.append((float(m[1]), int(m[2]), int(m[3]), float(m[4]), float(m[5]), float(m[6]), float(m[7])))
skip = int(sys.argv[2]) if len(sys.argv) > 2 else 40
rows = rows[skip:]
moves = []
for a, b in zip(rows, rows[1:]):
    d = math.dist(a[4:7], b[4:7])
    dt = b[0] - a[0]
    moves.append((b[2], b[3], d, dt, d / dt if dt > 0 else 0))
if not moves:
    sys.exit("no CAMTRACE rows")
mean = st.mean(m[2] for m in moves)
print(f"frames {len(moves)}, mean move {mean:.5f}, spread (sd/mean) {st.pstdev(m[2] for m in moves) / mean * 100:.1f} %")
print(f"time per frame mean {st.mean(m[3] for m in moves):.3f} ms, sd {st.pstdev(m[3] for m in moves):.3f} ms")
# position in the 6-frame cycle: frames since the last zero-step frame
phase, last0 = [], None
for i, m in enumerate(moves):
    if m[0] == 0:
        last0 = i
    phase.append(None if last0 is None else i - last0)
byp = {}
for p, m in zip(phase, moves):
    if p is not None:
        byp.setdefault(min(p, 6), []).append(m)
print("frames after a no-step frame: mean move / mean speed (units per ms) / count")
for p in sorted(byp):
    v = byp[p]
    print(f"  {p}: {st.mean(x[2] for x in v) / mean * 100:6.1f} % of mean move, speed {st.mean(x[4] for x in v):.6f}, interp {st.mean(x[1] for x in v):.3f}, n {len(v)}")
diffs = [abs(b[2] - a[2]) / mean for a, b in zip(moves, moves[1:])]
print(f"frame-to-frame change in move: mean {st.mean(diffs) * 100:.1f} %, max {max(diffs) * 100:.1f} %")
