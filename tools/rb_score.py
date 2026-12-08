"""Rebuilt Stereo scoring (lab, RigB). Compares a rebuilt eye with the real eye drawn for the same tick, and the plain
alternate eye (the held picture, not moved) with the same real eye, as PSNR in dB (higher is better) over the whole
picture and over a 3 px inner margin cut.

  py -3.12 tools\\rb_score.py <rebuilt.bmp> <real.bmp> [<held.bmp>]
"""
import sys
import numpy as np
from PIL import Image


def load(p):
    return np.asarray(Image.open(p).convert("RGB"), dtype=np.float64)


def psnr(a, b):
    m = np.mean((a - b) ** 2)
    return 99.0 if m == 0 else 10 * np.log10(255.0 ** 2 / m)


def main():
    rb, real = load(sys.argv[1]), load(sys.argv[2])
    held = load(sys.argv[3]) if len(sys.argv) > 3 else None
    c = slice(8, -8)
    print("rebuilt vs real: %.2f dB (inner %.2f dB)" % (psnr(rb, real), psnr(rb[c, c], real[c, c])))
    if held is not None:
        print("held  vs real: %.2f dB (inner %.2f dB)" % (psnr(held, real), psnr(held[c, c], real[c, c])))
    err = np.abs(rb - real).mean(2)
    print("pixels off by more than 32: %.2f %%, more than 64: %.2f %%" % (100 * (err > 32).mean(), 100 * (err > 64).mean()))


if __name__ == "__main__":
    main()
