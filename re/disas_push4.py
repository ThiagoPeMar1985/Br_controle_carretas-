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

# writes to +0x4B8: movss [reg+0x4B8], xmm  = F3 0F 11 modrm(disp32)
hits = []
i = 0
while True:
    i = pe.find(bytes([0xF3,0x0F,0x11]), i)
    if i < 0: break
    modrm = pe[i+3]
    if (modrm & 0xC0) == 0x80:
        disp = struct.unpack_from('<i', pe, i+4)[0]
        if disp == 0x4B8: hits.append(i)
    i += 1
print('movss [r+4B8] WRITES:', [hex(fo_to_va(x)) for x in hits])
for f in hits:
    va = fo_to_va(f)
    if va is None: continue
    print(f'=== writer @ {va:#x} ===')
    disas(va, 0x40, 0x30)
    print()
