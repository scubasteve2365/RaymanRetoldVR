"""Sums a pixtool event list by the engine's GPU markers (lab probe "MARKER", mod perf.cpp).

    py -3.12 pix_markers.py <events.csv> [depth 3] [min ms 0.05]

Every event's EOP to EOP duration goes to the chain of markers it sits in. Prints the marker tree in timeline order,
merged by path, with ms, draws, dispatches and pixel shader invocations (millions), then the waits on other queues.
"""
import csv, sys, collections
path = sys.argv[1]; depth = int(sys.argv[2]) if len(sys.argv) > 2 else 3; minms = float(sys.argv[3]) if len(sys.argv) > 3 else 0.05
rows = [[x.strip() for x in r] for r in list(csv.reader(open(path, encoding="utf-8-sig")))[1:]]
num = lambda x: float(x) if x else 0.0
PRE = "<deprecated - use pix3.h instead>"
ismark = {}; parent = {}; name = {}
for r in rows:
    i = int(r[0]); parent[i] = int(r[1]); n = r[2].strip('"')
    ismark[i] = n.startswith(PRE); name[i] = n.replace(PRE, "").strip()
def chain(i):
    c = []; p = i if ismark[i] else parent[i]
    while p >= 0:
        if ismark[p]: c.append(name[p])
        p = parent[p]
    return tuple(reversed(c))
tot = collections.OrderedDict(); total = 0.0; waits = 0.0; nw = 0; first = None; last = 0
for r in rows:
    i = int(r[0])
    if ismark[i] or r[4] == "": continue
    d = num(r[5]) / 1e6; s = num(r[4]) / 1e6
    if first is None: first = s
    last = max(last, s + d)
    if r[2].startswith("Wait"): waits += d; nw += d > 0
    total += d
    c = chain(i) or ("(no marker)",)
    for k in range(1, min(len(c), depth) + 1):
        t = tot.setdefault(c[:k], [0.0, 0, 0, 0.0])
        t[0] += d; t[1] += r[2].startswith(("Draw", "ExecuteIndirect")); t[2] += r[2].startswith("Dispatch"); t[3] += num(r[12]) / 1e6
print(f"span {last - first:.2f} ms, summed event time {total:.2f} ms, waits on other queues {waits:.2f} ms ({nw} waits with time)")
for k, t in tot.items():
    if t[0] >= minms: print(f"{'  ' * (len(k) - 1)}{t[0]:7.3f} ms  draws {t[1]:5d} disp {t[2]:3d} ps {t[3]:7.2f} M  {k[-1][:90]}")
