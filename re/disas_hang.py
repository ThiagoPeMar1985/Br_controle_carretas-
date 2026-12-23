import struct, bisect
from capstone import *

pe = open('D:/Steam/steamapps/common/Euro Truck Simulator 2/bin/win_x64/eurotrucks2.exe','rb').read()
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

def rva_to_file(rva):
    for name, va, vs, ra, rs in sections:
        if va <= rva < va+max(vs,rs):
            return ra + (rva-va)
    return None

opt = e_lfanew + 24
exc_rva, exc_size = struct.unpack_from('<II', pe, opt+112+3*8)
fo = rva_to_file(exc_rva)
data = pe[fo:fo+exc_size]
n = exc_size // 12
funcs = []
for i in range(n):
    s, e, u = struct.unpack_from('<III', data, i*12)
    funcs.append((s, e))
funcs.sort()
starts = [f[0] for f in funcs]

def func_of(rva):
    i = bisect.bisect_right(starts, rva) - 1
    while i >= 0:
        s, e = funcs[i]
        if s <= rva < e: return s, e
        i -= 1
    return None

def disas(va, count):
    rva = va - image_base
    fo = rva_to_file(rva)
    md = Cs(CS_ARCH_X86, CS_MODE_64)
    md.detail = True
    got = 0
    for ins in md.disasm(pe[fo:fo+400], va):
        print(f"{ins.address:#x}: {ins.mnemonic} {ins.op_str}")
        got += 1
        if got >= count: break

target = 0x14055A0F4
f = func_of(target - image_base)
print(f"funcao contendo {target:#x}: {image_base+f[0]:#x} .. {image_base+f[1]:#x}  (tamanho {f[1]-f[0]:#x})")
print("--- loop ---")
disas(target - 0x30, 40)
