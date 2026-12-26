import struct
from capstone import *
from capstone.x86 import X86_REG_RIP, X86_OP_MEM
f = open(r'D:\plugins para ets\BR_controle_de_carretas\build\Release\br_controle_de_carretas.dll','rb').read()
image_base = 0x180000000
e_lfanew = struct.unpack_from('<I', f, 0x3c)[0]
num_sec = struct.unpack_from('<H', f, e_lfanew+6)[0]
opt_size = struct.unpack_from('<H', f, e_lfanew+20)[0]
sec_off = e_lfanew + 24 + opt_size
secs = []
for i in range(num_sec):
    off = sec_off + i*40
    name = f[off:off+8].rstrip(b'\0')
    vsize, vaddr, rsize, raddr = struct.unpack_from('<IIII', f, off+8)
    secs.append((name, vaddr, max(vsize,rsize), raddr))
def va_to_fo(va):
    rva = va - image_base
    for n,v,vs,ra in secs:
        if v <= rva < v+vs: return ra + (rva-v)
md = Cs(CS_ARCH_X86, CS_MODE_64); md.detail = True
str_va = 0x180108c46
# xref: lea reg, [rip+X] apontando pra str_va
text = None
for n,v,vs,ra in secs:
    if n == b'.text': text = (v, vs, ra)
tv, tvs, tra = text
code = f[tra:tra+tvs]
xrefs = []
for ins in md.disasm(code, image_base + tv):
    if ins.mnemonic == 'lea' and ins.operands[1].type == X86_OP_MEM and ins.operands[1].mem.base == X86_REG_RIP:
        tgt = ins.address + ins.size + ins.operands[1].mem.disp
        if tgt == str_va: xrefs.append(ins.address)
print('xrefs pra "empurra":', [hex(x) for x in xrefs])
# disasm ao redor do primeiro xref pra achar o load do canon
if xrefs:
    a = xrefs[0]
    fo = va_to_fo(a - 0x600)
    end = va_to_fo(a + 0x40)
    for ins in md.disasm(f[fo:end], a - 0x600):
        extra=''
        if ins.operands and ins.operands[-1].type == X86_OP_MEM and ins.operands[-1].mem.base == X86_REG_RIP:
            tgt = ins.address + ins.size + ins.operands[-1].mem.disp
            extra = f'  -> [{tgt:x}]'
        print(f'{ins.address:x}: {ins.mnemonic} {ins.op_str}{extra}')
