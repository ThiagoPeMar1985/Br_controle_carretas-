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
    print(name, hex(vaddr), hex(vsize), hex(rsize))

def rva_to_file(rva):
    for name, va, vs, ra, rs in sections:
        if va <= rva < va+max(vs,rs):
            return ra + (rva-va)
    return None

opt = e_lfanew + 24
exc_rva, exc_size = struct.unpack_from('<II', pe, opt+112+3*8)
print('pdata', hex(exc_rva), hex(exc_size))
fo = rva_to_file(exc_rva)
data = pe[fo:fo+exc_size]
n = exc_size // 12
funcs = []
for i in range(n):
    s, e, u = struct.unpack_from('<III', data, i*12)
    funcs.append((s, e))
funcs.sort()
starts = [f[0] for f in funcs]

rva = 0x55A0F4
i = bisect.bisect_right(starts, rva) - 1
print('5 funcs antes:', [(hex(image_base+s), hex(image_base+e)) for s,e in funcs[max(0,i-4):i+1]])
print('imediato anterior:', hex(image_base+funcs[i][0]), hex(image_base+funcs[i][1]))

# check if between funcs i covers
s,e = funcs[i]
print('cobre?', s <= rva < e)

fo = rva_to_file(rva)
print('file off', hex(fo) if fo else fo)
md = Cs(CS_ARCH_X86, CS_MODE_64)
for ins in md.disasm(pe[fo-0x40:fo+0x120], image_base+rva-0x40):
    mark = ' <==' if ins.address == image_base+rva else ''
    print(f"{ins.address:#x}: {ins.mnemonic} {ins.op_str}{mark}")
    if ins.address > image_base+rva+0x90: break
