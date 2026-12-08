"""Rebuilt Stereo step 2 check (lab, RigB). Reads an `rbdump <path>` capture (each eye's DLSS depth and Streamline
constants) and tests whether the cameras are right: every left depth texel is put back in the world with the left
camera, seen from the right camera, and its depth compared with the right eye's own depth where it lands. Correct
cameras: most texels agree within a few percent. The same with the eyes swapped is the control (should be worse).

  py -3.12 tools\\rb_check.py <path> [extent_w extent_h]

Streamline constants (sl_consts.h, 2.x): matrices row-major with row vectors, cameraViewToClip at +32, clipToCameraView
at +96, jitter +352, mvec scale +360, cameraPos +376, up +388, right +400, fwd +412, near/far/fov/aspect +424.
"""
import struct, sys
import numpy as np

FMT_BYTES = {19: 8, 20: 8, 39: 4, 40: 4, 41: 4, 44: 4, 45: 4}


def load_depth(path):
    w, h, pitch, fmt = map(int, open(path + ".txt").read().split()[:4])
    raw = np.fromfile(path + ".raw", dtype=np.uint8)
    raw = np.concatenate([raw, np.zeros(max(0, pitch * h - len(raw)), np.uint8)])
    rows = raw[: pitch * h].reshape(h, pitch)
    if fmt in (44, 45):  # R24G8: depth in the low 24 bits, unorm
        v = rows[:, : w * 4].copy().view(np.uint32) & 0xFFFFFF
        return (v.astype(np.float64) / 0xFFFFFF).astype(np.float32), fmt
    bpp = FMT_BYTES.get(fmt, 4)
    return rows[:, : w * bpp].copy().view(np.float32)[:, :: bpp // 4], fmt


def load_const(path):
    b = open(path, "rb").read()
    f = lambda o, n: np.array(struct.unpack_from("<%df" % n, b, o), dtype=np.float64)
    c = {
        "v2c": f(32, 16).reshape(4, 4), "c2v": f(96, 16).reshape(4, 4), "c2p": f(224, 16).reshape(4, 4),
        "jit": f(352, 2), "mvs": f(360, 2), "pos": f(376, 3), "up": f(388, 3), "right": f(400, 3), "fwd": f(412, 3),
        "nffa": f(424, 4), "flags": b[444:451],
    }
    return c


def view_basis(c, s):
    return np.stack([c["right"], c["up"], s * c["fwd"]])  # rows: view x, y, z axes in world


def reproject(dA, cA, cB, dB, s, W, H):
    ys, xs = np.mgrid[0:H, 0:W]
    d = dA[:H, :W]
    ok = d > 0
    xs, ys, d = xs[ok], ys[ok], d[ok].astype(np.float64)
    nx = (xs + 0.5) / W * 2 - 1; ny = -((ys + 0.5) / H * 2 - 1)
    clip = np.stack([nx, ny, d, np.ones_like(d)], 1)
    v = clip @ cA["c2v"]; v = v[:, :3] / v[:, 3:4]
    world = cA["pos"] + v @ view_basis(cA, s)
    vb = (world - cB["pos"]) @ view_basis(cB, s).T
    cb = np.concatenate([vb, np.ones((len(vb), 1))], 1) @ cB["v2c"]
    front = cb[:, 3] > 0
    q = cb[:, :3] / cb[:, 3:4]
    px = (q[:, 0] * 0.5 + 0.5) * W; py = (-q[:, 1] * 0.5 + 0.5) * H
    inside = front & (px >= 0) & (px < W) & (py >= 0) & (py < H)
    px, py, z = px[inside].astype(int), py[inside].astype(int), q[inside, 2]
    real = dB[py, px].astype(np.float64)
    good = real > 0
    err = np.abs(real[good] - z[good]) / np.maximum(z[good], 1e-9)
    shift = px - xs[inside]
    return err, inside.mean(), shift


def main():
    p = sys.argv[1]
    d0, fmt = load_depth(p + "_d0"); d1, _ = load_depth(p + "_d1")
    c0 = load_const(p + "_c0.bin"); c1 = load_const(p + "_c1.bin")
    H, W = d0.shape
    if len(sys.argv) >= 4: W, H = int(sys.argv[2]), int(sys.argv[3])
    print("depth %dx%d format %d, using %dx%d; nonzero left %.1f%% right %.1f%%" % (d0.shape[1], d0.shape[0], fmt, W, H, 100 * (d0 > 0).mean(), 100 * (d1 > 0).mean()))
    for n, c in (("left", c0), ("right", c1)):
        print("%s pos %s right %s fwd %s near/far/fov/aspect %s jitter %s mvscale %s flags %s" % (n, np.round(c["pos"], 3), np.round(c["right"], 3), np.round(c["fwd"], 3), np.round(c["nffa"], 4), np.round(c["jit"], 3), np.round(c["mvs"], 5), list(c["flags"])))
    dp = c1["pos"] - c0["pos"]
    print("right camera minus left: %.4f along left right axis, %.4f apart" % (dp @ c0["right"], np.linalg.norm(dp)))
    print("viewToClip left:\n%s" % np.round(c0["v2c"], 4))
    for s in (1, -1):
        for name, a, ca, b, cb in (("left->right", d0, c0, d1, c1), ("right->left", d1, c1, d0, c0), ("control left->right, cameras swapped", d0, c1, d1, c0)):
            err, frac, shift = reproject(a, ca, cb, b, s, W, H)
            if len(err) == 0: print("s %+d %s: nothing landed" % (s, name)); continue
            print("s %+d %-38s landed %.1f%% | rel depth error median %.4f, within 1%% %.1f%%, within 5%% %.1f%% | shift px median %+.1f (p5 %+.1f p95 %+.1f)" % (
                s, name, 100 * frac, np.median(err), 100 * (err < 0.01).mean(), 100 * (err < 0.05).mean(), np.median(shift), np.percentile(shift, 5), np.percentile(shift, 95)))


if __name__ == "__main__":
    main()
