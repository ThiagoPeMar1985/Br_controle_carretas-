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

# all movss [reg+0x18C] reads
hits=[]
i=0
while True:
    i = pe.find(bytes([0xF3,0x0F,0x10]), i)
    if i<0: break
    m=pe[i+3]
    if (m&0xC0)==0x80 and struct.unpack_from('<i',pe,i+4)[0]==0x18C: hits.append(i)
    i+=1
print('movss [r+18C] reads:', len(hits))
for f in hits:
    va=fo_to_va(f)
    if va is None: continue
    # print context: find surrounding instructions
    fo=va_to_fo(va); start=va_to_fo(va-0x30)
    lines=[]
    for ins in md.disasm(pe[start:fo+0x30], va-0x30):
        mark=' <==' if ins.address==va else ''
        lines.append(f"{ins.address:#x}: {ins.mnemonic} {ins.op_str}{mark}")
    print('\n'.join(lines[-8:]))
    print('---')
