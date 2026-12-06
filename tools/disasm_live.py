"""Read-only: disassemble the running exe at an rva. py -3.12 -I disasm_live.py <rva hex> <bytes>"""
import ctypes, subprocess, sys, capstone
k = ctypes.WinDLL("kernel32")
pid = int([l for l in subprocess.run(["tasklist", "/fi", "imagename eq RaymanLegendsRetold_steam.exe", "/fo", "csv", "/nh"], capture_output=True, text=True).stdout.splitlines() if l][0].split('","')[1])
h = k.OpenProcess(0x0410, False, pid)
base = 0x7FF715E00000 if len(sys.argv) < 4 else int(sys.argv[3], 16)
rva, n = int(sys.argv[1], 16), int(sys.argv[2])
buf = ctypes.create_string_buffer(n); r = ctypes.c_size_t()
k.ReadProcessMemory(h, ctypes.c_void_p(base + rva), buf, n, ctypes.byref(r))
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
for i in md.disasm(buf.raw[:r.value], rva):
    s = i.op_str
    if "rip" in s:
        import re
        m = re.search(r"rip ([+-]) 0x([0-9a-f]+)", s)
        if m: s += "   ; -> %X" % (i.address + i.size + (1 if m[1] == "+" else -1) * int(m[2], 16))
    print("%X  %-8s %s" % (i.address, i.mnemonic, s))
