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
targets = [0x14054e87f, 0x1405d792e, 0x1405d83bc, 0x1405db9f2, 0x1405e3b73]
for tva in targets:
    fo = va_to_fo(tva)
    if fo is None: print(hex(tva),'NO FO'); continue
    print('=== reader @', hex(tva))
    start = va_to_fo(tva - 0x50)
    end = va_to_fo(tva + 0x80)
    for ins in md.disasm(pe[start:end], tva - 0x50):
        mark = ' <==' if ins.address == tva else ''
        print(f'{ins.address:x}: {ins.mnemonic} {ins.op_str}{mark}')
