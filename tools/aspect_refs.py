"""Read-only: find 16/9 float constants in the running exe image and the code that loads them (rip-relative).

    py -3.12 -I aspect_refs.py
"""
import ctypes, ctypes.wintypes as W, struct, subprocess, sys
import numpy as np
k = ctypes.WinDLL("kernel32", use_last_error=True)
pid = int([l for l in subprocess.run(["tasklist", "/fi", "imagename eq RaymanLegendsRetold_steam.exe", "/fo", "csv", "/nh"], capture_output=True, text=True).stdout.splitlines() if l][0].split('","')[1])
h = k.OpenProcess(0x0410, False, pid)
class MBI(ctypes.Structure):
    _fields_ = [("BaseAddress", ctypes.c_void_p), ("AllocationBase", ctypes.c_void_p), ("AllocationProtect", W.DWORD), ("PartitionId", W.WORD),
                ("RegionSize", ctypes.c_size_t), ("State", W.DWORD), ("Protect", W.DWORD), ("Type", W.DWORD)]
# find the exe image: the MEM_IMAGE allocation of size ~0x1B224000
regions = []
addr = 0; m = MBI()
while k.VirtualQueryEx(h, ctypes.c_void_p(addr), ctypes.byref(m), ctypes.sizeof(m)):
    a = m.BaseAddress or 0
    if m.Type == 0x1000000 and m.State == 0x1000: regions.append((a, m.RegionSize, m.AllocationBase or 0, m.Protect))
    addr = a + m.RegionSize
    if addr >= 0x7FFFFFFFFFFF: break
from collections import defaultdict
tot = defaultdict(int)
for a, s, ab, p in regions: tot[ab] += s
base = max(tot, key=lambda b: tot[b])
img = [(a, s, p) for a, s, ab, p in regions if ab == base]
print("base %X size %X" % (base, tot[base]))
def read(a, s):
    buf = ctypes.create_string_buffer(s); n = ctypes.c_size_t()
    if not k.ReadProcessMemory(h, ctypes.c_void_p(a), buf, s, ctypes.byref(n)): return b""
    return buf.raw[:n.value]
mem = {}
for a, s, p in img:
    if p & 0x100 or p == 0x01: continue
    mem[a] = (read(a, s), p)
targets = {}
for a, (b, p) in mem.items():
    for val, name in ((16 / 9, "16/9"), (9 / 16, "9/16")):
        pat = struct.pack("<f", val)
        i = b.find(pat)
        while i >= 0:
            if i % 4 == 0: targets[a + i] = (name, p)
            i = b.find(pat, i + 1)
print("constants:", ", ".join("%s rva %X prot %X" % (n, t - base, p) for t, (n, p) in sorted(targets.items())))
# code refs: any 4-byte disp at position j such that j+4+disp (+0..) == target, in executable regions
exe = [(a, b) for a, (b, p) in mem.items() if p & 0xF0]
tset = set(targets)
for a, b in exe:
    arr = np.frombuffer(b[: len(b) // 4 * 4 + 0], dtype=np.uint8)
    if len(b) < 8: continue
    d = np.frombuffer(b, dtype="<i4", count=(len(b) - 4) // 1 // 4)  # placeholder
    # brute force all offsets with numpy: build int32 at every byte offset
    bb = np.frombuffer(b, dtype=np.uint8).astype(np.int64)
    n = len(b) - 8
    disp = bb[0:n] | (bb[1:n + 1] << 8) | (bb[2:n + 2] << 16) | (bb[3:n + 3] << 24)
    disp = np.where(disp >= 2 ** 31, disp - 2 ** 32, disp)
    pos = np.arange(n, dtype=np.int64) + a
    for extra in (0, 1):  # rip after disp, or after disp + imm8
        tgt = pos + 4 + extra + disp
        hit = np.nonzero(np.isin(tgt, np.array(sorted(tset), dtype=np.int64)))[0]
        for i in hit[:400]:
            ctx = b[max(0, i - 4):i + 4]
            print("ref at rva %X -> %X (%s) bytes %s" % (a + i - base, int(tgt[i]) - base, targets[int(tgt[i])][0], ctx.hex()))
