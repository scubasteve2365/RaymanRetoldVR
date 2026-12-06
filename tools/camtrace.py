"""Reads CAMTRACE lines (lab command camtrace n) from a mod log: how smoothly the game camera moves per frame.

    py -3.12 camtrace.py <log>

Prints per frame: time step, logic steps, interp, camera move (game units), turn (degrees), and a summary:
frames where the camera did not move while the frames around it did (a camera that is not interpolated jumps on
logic ticks only), and how much the camera's rotation changes (the world turning around the player).
"""
import math, re, sys
rows = []
for l in open(sys.argv[1], encoding="utf-8", errors="replace"):
    m = re.search(r"CAMTRACE t ([\d.]+) frame (\d+) steps (-?\d+) interp ([-\d.]+) \| C (\S+) (\S+) (\S+) \| R (\S+) (\S+) (\S+) \| U (\S+) (\S+) (\S+) \| B (\S+) (\S+) (\S+)", l)
    if m:
        v = [float(x) for x in m.groups()]
        rows.append(v)
if len(rows) < 3: sys.exit("no CAMTRACE lines")
def ang(a, b):
    c = [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]
    return math.degrees(math.atan2(math.sqrt(sum(x * x for x in c)), sum(x * y for x, y in zip(a, b))))
moves, turns, dts = [], [], []
for p, q in zip(rows, rows[1:]):
    dt = q[0] - p[0]
    mv = math.dist(p[4:7], q[4:7])
    tr = max(ang(p[13:16], q[13:16]), ang(p[10:13], q[10:13]))
    moves.append(mv); turns.append(tr); dts.append(dt)
    if len(moves) <= 40 or "-a" in sys.argv: print(f"dt {dt:6.2f} ms steps {int(q[2])} interp {q[3]:.3f} move {mv:.4f} turn {tr:.4f} deg")
n = len(moves)
mov = [m for m in moves if m > 1e-4]
avg = sum(mov) / len(mov) if mov else 0
still = sum(1 for i in range(1, n - 1) if moves[i] < 0.2 * avg and moves[i - 1] > 0.5 * avg and moves[i + 1] > 0.5 * avg) if avg else 0
uneven = (sum((m - avg) ** 2 for m in mov) / len(mov)) ** 0.5 / avg if avg else 0
span = (rows[-1][0] - rows[0][0]) / 1000
print(f"SUMMARY frames {n} over {span:.2f} s | camera moving in {len(mov)} | mean move {avg:.4f} per frame, spread {uneven*100:.0f}% | "
      f"frames stalled between moving ones {still} | turn total {sum(turns):.2f} deg, max {max(turns):.3f} deg per frame, mean {sum(turns)/n:.4f}")
