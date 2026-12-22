import struct, bisect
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

opt = e_lfanew + 24
exc_rva, exc_size = struct.unpack_from('<II', pe, opt+112+3*8)
fodata = rva_to_file(exc_rva)
data = pe[fodata:fodata+exc_size]
n = exc_size // 12
funcs = []
for i in range(n):
    s, e, u = struct.unpack_from('<III', data, i*12)
    funcs.append((s, e))
funcs.sort()
starts = [f[0] for f in funcs]

def func_range(va):
    rva = va - image_base
    idx = bisect.bisect_right(starts, rva) - 1
    if idx >= 0 and funcs[idx][0] <= rva < funcs[idx][1]:
        return image_base + funcs[idx][0], image_base + funcs[idx][1]
    return None, None

tsec = next(s for s in sections if s[0] == b'.text')
GS = 0x1432a5670
base_va = image_base + tsec[1]
code = pe[tsec[3]:tsec[3] + min(tsec[2], tsec[4])]

md = Cs(CS_ARCH_X86, CS_MODE_64)
md.detail = False
refs = []
# desassembla linearmente em blocos (rapido o bastante e pega todos os rip-rel)
CHUNK = 1 << 20
for off0 in range(0, len(code), CHUNK):
    block = code[off0:off0 + CHUNK + 16]
    for ins in md.disasm(block, base_va + off0):
        if 'rip' in ins.op_str:
            # calcula o alvo: next_ip + disp — extrai o disp do op_str
            try:
                seg = ins.op_str.split('rip')[1]
                disp = int(seg.split(']')[0].replace('+', ' ').replace('-', ' -').split()[0], 16) if False else None
            except Exception:
                disp = None
    # capstone sem detail nao da o disp facilmente; usa varredura de bytes em vez disso

# varredura de bytes: qualquer instrução com disp32 que resolva pra GS.
# percorre todos os offsets e testa os comprimentos de instrução prováveis
# (mov/cmp/lea com mod=00 rm=101): procuramos o padrão disp32 cujo alvo == GS
# para TODAS as posições onde os bytes [i+1..i+4] (ou [i+2..i+5]) formam o disp.
target_rva = GS - image_base
hits = []
tb_vaddr = tsec[1]
for i in range(len(code) - 8):
    # disp32 em i+2 (instr de 2 bytes de opcode) ou i+3 (3 bytes)
    for dpos, ilen in ((i+2, 6), (i+3, 7), (i+4, 8)):
        if dpos + 4 > len(code):
            continue
        disp = struct.unpack_from('<i', code, dpos)[0]
        va = image_base + tb_vaddr + dpos - (dpos - i)  # não usado
        instr_va = image_base + tb_vaddr + i
        if instr_va + ilen + disp == GS:
            hits.append((instr_va, ilen))
print('possiveis refs (heuristico):', len(hits))
seen = set()
for va, ilen in hits:
    if va in seen:
        continue
    seen.add(va)
    fs, fe = func_range(va)
    # desassembla a instrução em va
    fo = rva_to_file(va - image_base)
    md2 = Cs(CS_ARCH_X86, CS_MODE_64)
    try:
        ins = next(md2.disasm(pe[fo:fo+ilen+4], va))
        print(f'  {hex(va)}: {ins.mnemonic} {ins.op_str}   func {hex(fs) if fs else "?"}')
    except StopIteration:
        print(f'  {hex(va)}: ? func {hex(fs) if fs else "?"}')
