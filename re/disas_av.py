from capstone import *
import struct
pe = open('D:/Steam/steamapps/common/Euro Truck Simulator 2/bin/win_x64/eurotrucks2.exe','rb').read()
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
def rva_to_file(rva):
    for va, vs, ra in sections:
        if va <= rva < va+vs: return ra + (rva-va)
md = Cs(CS_ARCH_X86, CS_MODE_64)
def disas(va, before=0x40, after=0x60):
    rva = va - image_base
    fo = rva_to_file(rva)
    start = rva_to_file(rva - before)
    for ins in md.disasm(pe[start:fo+after], va - before):
        mark = ' <==' if ins.address == va else ''
        print(f"{ins.address:#x}: {ins.mnemonic} {ins.op_str}{mark}")
        if ins.address > va + after - 8: break
print('=== exe+0x864982 (falha) ===')
disas(0x140864982)
print()
print('=== exe+0x5DC0D8 (chamador) ===')
disas(0x1405DC0D8 - 0x40, 0, 0x90)
print()
print('=== exe+0x6244FC ===')
disas(0x1406244FC - 0x20, 0, 0x60)
