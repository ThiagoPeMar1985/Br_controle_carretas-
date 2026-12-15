import sys, struct
from capstone import *

pe = open('D:/Steam/steamapps/common/Euro Truck Simulator 2/bin/win_x64/eurotrucks2.exe','rb').read()
e_lfanew = struct.unpack_from('<I', pe, 0x3c)[0]
num_sec = struct.unpack_from('<H', pe, e_lfanew+6)[0]
opt_size = struct.unpack_from('<H', pe, e_lfanew+20)[0]
sec_off = e_lfanew + 24 + opt_size
image_base = struct.unpack_from('<Q', pe, e_lfanew+48)[0]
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

# exception dir from data directories (index 3)
dd_off = e_lfanew + 24 + 96
exc_rva, exc_size = struct.unpack_from('<II', pe, dd_off + 3*8)
exc_fo = rva_to_file(exc_rva)

target = int(sys.argv[1], 16)
best = None
n = exc_size // 12
for i in range(n):
    b, e, u = struct.unpack_from('<III', pe, exc_fo + i*12)
    if b <= target < e:
        best = (b, e)
        break
print('func range:', [hex(x) for x in best] if best else None)

start = best[0] - 0x40  # include some context before? no - start at func start
start = best[0]
fo = rva_to_file(start)
code = pe[fo:fo + min(0x400, best[1]-start)]
md = Cs(CS_ARCH_X86, CS_MODE_64)
md.detail = True
count = 0
for ins in md.disasm(code, image_base+start):
    mark = ''
    if ins.address <= image_base+target < ins.address+ins.size:
        mark = ' <==='
    print(hex(ins.address - image_base), ins.mnemonic, ins.op_str, mark)
    count += 1
    if count > 120:
        break
