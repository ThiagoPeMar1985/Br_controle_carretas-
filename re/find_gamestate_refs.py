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
fo = rva_to_file(exc_rva)
data = pe[fo:fo+exc_size]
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

tva, tvs, tra, trs = [ (va, vs, ra, rs) for name, va, vs, ra, rs in sections if name == b'.text' ][0]
blob = pe[tra:tra+trs]

# o global do estado do jogo (sentinela 24): 0x1432a5670
GS = 0x1432a5670
refs = []
for i in range(len(blob)-7):
    # rip-relative: 48 8b 05/0d/15/1d/25/2d/35/3d (mov r64, [rip+disp]) e 48 89 05/0d/... (mov [rip+disp], r64)
    # e tambem 44 8b / 44 89 variantes; e cmp: 83 3d / 39 05 ...
    if blob[i] in (0x48, 0x44) and blob[i+1] in (0x8b, 0x89) and (blob[i+2] & 0xC7) == 0x05:
        disp = struct.unpack_from('<i', blob, i+3)[0]
        if image_base + tva + i + 7 + disp == GS:
            refs.append((image_base + tva + i, 'mov', blob[i+1] == 0x89))
    elif blob[i] in (0x83, 0x39, 0x3b) and blob[i+1] == 0x3d:
        disp = struct.unpack_from('<i', blob, i+2)[0]
        if image_base + tva + i + 6 + disp == GS:
            refs.append((image_base + tva + i, 'cmp', None))
    elif blob[i] in (0xc7,) and blob[i+1] == 0x05:
        disp = struct.unpack_from('<i', blob, i+2)[0]
        if image_base + tva + i + 10 + disp == GS:
            imm = struct.unpack_from('<I', blob, i+6)[0]
            refs.append((image_base + tva + i, f'mov-imm={imm}', True))

print('referencias ao estado do jogo', hex(GS), ':', len(refs))
for va, kind, is_write in refs[:40]:
    fs, fe = func_range(va)
    print(f'  {hex(va)} {kind:14s} {"WRITE" if is_write else "READ "} func {hex(fs) if fs else "?"}')
