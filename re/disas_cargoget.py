import struct
from capstone import *
pe = open(r'D:\Steam\steamapps\common\Euro Truck Simulator 2\bin\win_x64\eurotrucks2.exe','rb').read()
image_base = 0x140000000
e_lfanew = struct.unpack_from('<I', pe, 0x3c)[0]
num_sec = struct.unpack_from('<H', pe, e_lfanew+6)[0]
opt_size = struct.unpack_from('<H', pe, e_lfanew+20)[0]
sec_off = e_lfanew + 24 + opt_size
sections = []
for i in range(num_sec):
    off = sec_off + i*40
    vsize, vaddr, rsize, raddr = struct.unpack_from('<IIII', pe, off+8)
    sections.append((vaddr, max(vsize,rsize), raddr))
def va_to_fo(va):
    rva = va - image_base
    for v, vs, ra in sections:
        if v <= rva < v+vs: return ra + (rva-v)
md = Cs(CS_ARCH_X86, CS_MODE_64)
def disas(va, n):
    fo = va_to_fo(va)
    for ins in md.disasm(pe[fo:fo+n], va):
        print(f"{ins.address:#x}: {ins.mnemonic} {ins.op_str}")
disas(0x14064CFC0, 0x90)
