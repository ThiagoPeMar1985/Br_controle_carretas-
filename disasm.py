import sys, struct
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

target = int(sys.argv[1], 16) if len(sys.argv) > 1 else 0x1D930BD
fo = rva_to_file(target)
print('target VA', hex(image_base+target), 'file off', hex(fo) if fo else None)
code = pe[fo-64:fo+128]
md = Cs(CS_ARCH_X86, CS_MODE_64)
md.detail = True
for i in md.disasm(code, image_base+target-64):
    mark = ' <===' if i.address == image_base+target else ''
    print(hex(i.address - image_base), i.mnemonic, i.op_str, mark)
