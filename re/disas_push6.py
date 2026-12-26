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

# VEX movss store: C5 FA 11 modrm ; plain dword store: 89 modrm with disp32==4B8
hits=[]
i=0
while True:
    i = pe.find(bytes([0xC5,0xFA,0x11]), i)
    if i<0: break
    m=pe[i+3]
    if (m&0xC0)==0x80 and struct.unpack_from('<i',pe,i+4)[0]==0x4B8: hits.append(i)
    i+=1
print('VEX movss writes:', [hex(fo_to_va(x) or 0) for x in hits])
# mov dword [r+disp],r32: 89 /r
hits2=[]
i=0
while True:
    i = pe.find(bytes([0x89]), i)
    if i<0: break
    m=pe[i+1]
    if (m&0xC0)==0x80 and struct.unpack_from('<i',pe,i+2)[0]==0x4B8: hits2.append(i)
    i+=1
print('mov dword writes:', [hex(fo_to_va(x) or 0) for x in hits2])
# movss xmm,[r+4B8] then later stored - also check addss/mulss target writes? check writes via 0x11 with disp8? disp8 form:
hits3=[]
i=0
while True:
    i = pe.find(bytes([0xF3,0x0F,0x11]), i)
    if i<0: break
    m=pe[i+3]
    if (m&0xC0)==0x40 and pe[i+4]==0xB8 and (pe[i+3]&7)!=4:
        hits3.append(i)
    i+=1
print('movss [r+8bB8?]:', [hex(fo_to_va(x) or 0) for x in hits3][:10])
for f in hits:
    va=fo_to_va(f)
    print(f'=== VEX writer @ {va:#x} ==='); disas(va,0x50,0x20); print()
for f in hits2:
    va=fo_to_va(f)
    print(f'=== dword writer @ {va:#x} ==='); disas(va,0x50,0x20); print()
