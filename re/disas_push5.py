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
def fo_to_va(fo):
    for va, vs, ra in sections:
        if ra <= fo < ra+vs: return image_base + va + (fo-ra)
def va_to_fo(va):
    rva = va - image_base
    for v, vs, ra in sections:
        if v <= rva < v+vs: return ra + (rva-v)
md = Cs(CS_ARCH_X86, CS_MODE_64)
def disas(va, before, after):
    fo = va_to_fo(va); start = va_to_fo(va - before)
    for ins in md.disasm(pe[start:fo+after], va - before):
        mark = ' <==' if ins.address == va else ''
        print(f"{ins.address:#x}: {ins.mnemonic} {ins.op_str}{mark}")

for fo in [0x5d6d2e, 0x5d77bc, 0x5dadf2, 0x5daf0a]:
    va = fo_to_va(fo)
    print(f'=== reader @ {va:#x} ===')
    disas(va, 0x60, 0x50)
    print()
