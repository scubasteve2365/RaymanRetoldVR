"""Stereo check by script for Rayman Legends Retold VR.

    py -3.12 stereo_check.py <side_by_side.png>            left half = left eye, right half = right eye
    py -3.12 stereo_check.py <left.png> <right.png>
    py -3.12 stereo_check.py --same <a.png> <b.png>         count differing pixels (zero-difference control)

For a pair it matches textured tiles of the left eye in the right eye (dx, dy search) and prints:
  tiles used, dx median / spread (left x - right x, positive = crossed), dy median and mean |dy|, and a per-row dx table.
Pass: |dy| median 0 and mean |dy| under about 1 px; dx varying with depth.
"""
import sys
import numpy as np
from PIL import Image


def load(p):
    return np.asarray(Image.open(p).convert("L")).astype(np.float32)


def same(a, b):
    A = np.asarray(Image.open(a).convert("RGB")).astype(np.int16)
    B = np.asarray(Image.open(b).convert("RGB")).astype(np.int16)
    if A.shape != B.shape:
        print(f"SAME sizes differ {A.shape} {B.shape}")
        return 1
    d = np.abs(A - B).max(axis=2)
    n = int((d > 0).sum())
    print(f"SAME differing pixels {n} of {d.size} (max channel difference {int(d.max())}, >8: {int((d > 8).sum())})")
    return 0 if n == 0 else 1


def pair(L, R, tile=32, maxdx=None, maxdy=6):
    h, w = L.shape
    maxdx = maxdx or w // 10
    res = []
    for y in range(maxdy + tile, h - tile - maxdy, tile):
        for x in range(maxdx + tile, w - tile - maxdx, tile):
            t = L[y:y + tile, x:x + tile]
            if t.std() < 8:
                continue
            tz = (t - t.mean()) / (t.std() + 1e-6)
            best = (-2, 0, 0)
            for dy in range(-maxdy, maxdy + 1):
                strip = R[y + dy:y + dy + tile, x - maxdx:x + maxdx + tile]
                # normalised cross correlation along x
                for dx in range(-maxdx, maxdx + 1, 1):
                    c0 = maxdx - dx
                    r = strip[:, c0:c0 + tile]
                    if r.shape != t.shape:
                        continue
                    rs = r.std()
                    if rs < 1e-3:
                        continue
                    c = float((tz * ((r - r.mean()) / rs)).mean())
                    if c > best[0]:
                        best = (c, dx, dy)
            if best[0] > 0.8:
                res.append((y, x, best[1], best[2], best[0]))
    return res


def main():
    a = sys.argv[1:]
    if not a:
        print(__doc__)
        return 2
    if a[0] == "--same":
        return same(a[1], a[2])
    if len(a) == 1:
        img = load(a[0])
        w = img.shape[1] // 2
        L, R = img[:, :w], img[:, w:2 * w]
    else:
        L, R = load(a[0]), load(a[1])
    # Work at reduced size for speed.
    scale = max(1, L.shape[1] // 640)
    Ls, Rs = L[::scale, ::scale], R[::scale, ::scale]
    res = pair(Ls, Rs, maxdx=max(8, Ls.shape[1] // 12))
    if not res:
        print("STEREO no textured tiles matched")
        return 1
    dx = np.array([r[2] for r in res]) * scale
    dy = np.array([r[3] for r in res]) * scale
    print(f"STEREO tiles {len(res)} (scale {scale}) | dx median {np.median(dx):.1f} px, 10..90% {np.percentile(dx, 10):.1f}..{np.percentile(dx, 90):.1f} | "
          f"dy median {np.median(dy):.1f} px, mean |dy| {np.abs(dy).mean():.2f} px, max |dy| {np.abs(dy).max():.0f}")
    rows = sorted(set(r[0] for r in res))
    for y in rows[:: max(1, len(rows) // 8)]:
        d = [r[2] * scale for r in res if r[0] == y]
        print(f"  row y={y * scale:5d}: dx median {np.median(d):6.1f} over {len(d)} tiles")
    return 0


if __name__ == "__main__":
    sys.exit(main())
