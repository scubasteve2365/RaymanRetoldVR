"""Read-only scan of the running game's exe image (and optionally heap) for float values. Lab use.

    py -3.12 memscan.py <lo> <hi> [--heap]      prints rva/addr and value of every 4-byte float in [lo, hi]
"""
import ctypes, ctypes.wintypes as W, struct, sys, subprocess
k = ctypes.WinDLL("kernel32", use_last_error=True)
pid = int([l for l in subprocess.run(["tasklist", "/fi", "imagename eq RaymanLegendsRetold_steam.exe", "/fo", "csv", "/nh"], capture_output=True, text=True).stdout.splitlines() if l][0].split('","')[1])
h = k.OpenProcess(0x0410, False, pid)
class MBI(ctypes.Structure):
    _fields_ = [("BaseAddress", ctypes.c_void_p), ("AllocationBase", ctypes.c_void_p), ("AllocationProtect", W.DWORD), ("PartitionId", W.WORD),
                ("RegionSize", ctypes.c_size_t), ("State", W.DWORD), ("Protect", W.DWORD), ("Type", W.DWORD)]
lo, hi = float(sys.argv[1]), float(sys.argv[2]); heap = "--heap" in sys.argv
import numpy as np
# image base: first MEM_IMAGE region whose allocation base holds MZ and is large
addr, base = 0, None
out = []
m = MBI()
while k.VirtualQueryEx(h, ctypes.c_void_p(addr), ctypes.byref(m), ctypes.sizeof(m)):
    a, size = m.BaseAddress or 0, m.RegionSize
    ok = m.State == 0x1000 and (m.Protect & 0x04 or m.Protect & 0x08) and not (m.Protect & 0x100)
    isimg = m.Type == 0x1000000
    if ok and (isimg or heap) and size < 512 << 20:
        buf = ctypes.create_string_buffer(size); n = ctypes.c_size_t()
        if k.ReadProcessMemory(h, ctypes.c_void_p(a), buf, size, ctypes.byref(n)):
            f = np.frombuffer(buf.raw[: n.value // 4 * 4], dtype="<f4")
            idx = np.nonzero((f >= lo) & (f <= hi))[0]
            for i in idx[:2000]: out.append((a + 4 * int(i), float(f[i]), m.AllocationBase or 0, isimg))
    addr = a + size
    if addr >= 0x7FFFFFFFFFFF: break
for a, v, ab, img in out[:5000]:
    print(("img rva %X" % (a - ab)) if img else ("heap %X" % a), "%.6f" % v, "alloc %X" % ab)
print("count", len(out), file=sys.stderr)
