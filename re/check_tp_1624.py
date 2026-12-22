import sys, struct, bisect
from capstone import *

def load(path):
    pe = open(path,'rb').read()
    e_lfanew = struct.unpack_from('<I', pe, 0x3c)[0]
    num_sec = struct.unpack_from('<H', pe, e_lfanew+6)[0]
    opt_size = struct.unpack_from('<H', pe, e_lfanew+20)[0]
    sec_off = e_lfanew + 24 + opt_size
    image_base = struct.unpack_from('<Q', pe, e_lfanew+24+24)[0]
    sections = []
    for i in range(num_sec):
        off = sec_off + i*40
        name = pe[off:off+8].rstrip(b'\x00')
        vsize, vaddr, rsize, raddr = struct.unpack_from('<IIII', pe, off+8)
        sections.append((name, vaddr, vsize, raddr, rsize))
    opt = e_lfanew + 24
    exc_rva, exc_size = struct.unpack_from('<II', pe, opt+112+3*8)
    fo = None
    for name, va, vs, ra, rs in sections:
        if va <= exc_rva < va+max(vs,rs):
            fo = ra + (exc_rva-va)
    data = pe[fo:fo+exc_size]
    n = exc_size // 12
    funcs = []
    for i in range(n):
        s, e, u = struct.unpack_from('<III', data, i*12)
        funcs.append((s, e))
    funcs.sort()
    return pe, image_base, sections, funcs, [f[0] for f in funcs]

def rva_to_file(sections, rva):
    for name, va, vs, ra, rs in sections:
        if va <= rva < va+max(vs,rs):
            return ra + (rva-va)
    return None

def func_range(funcs, starts, image_base, va):
    rva = va - image_base
    idx = bisect.bisect_right(starts, rva) - 1
    if idx >= 0 and funcs[idx][0] <= rva < funcs[idx][1]:
        return image_base + funcs[idx][0], image_base + funcs[idx][1]
    return None, None

def disas(pe, image_base, sections, va, size):
    fo = rva_to_file(sections, va - image_base)
    md = Cs(CS_ARCH_X86, CS_MODE_64)
    out = []
    for i in md.disasm(pe[fo:fo+size], va):
        out.append(f"  {hex(i.address)}: {i.mnemonic} {i.op_str}")
    return out

print("=== ETS2 1.62.4.2: actor_teleport @ 0x1405dce30 ===")
pe, base, secs, funcs, starts = load('D:/Steam/steamapps/common/Euro Truck Simulator 2/bin/win_x64/eurotrucks2.exe')
s, e = func_range(funcs, starts, base, 0x1405dce30)
print('range', hex(s), hex(e), 'size', e-s)
for line in disas(pe, base, secs, s, e-s): print(line)

print()
print("=== ATS 1.62.3.2: actor_teleport @ 0x1405ddb70 ===")
pe2, base2, secs2, funcs2, starts2 = load('D:/Steam/steamapps/common/American Truck Simulator/bin/win_x64/amtrucks.exe')
s2, e2 = func_range(funcs2, starts2, base2, 0x1405ddb70)
print('range', hex(s2) if s2 else None, hex(e2) if e2 else None, 'size', (e2-s2) if e2 else None)
if s2:
    for line in disas(pe2, base2, secs2, s2, min(e2-s2, 160)): print(line)
