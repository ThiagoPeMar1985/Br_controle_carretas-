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

def va_to_file(va):
    return rva_to_file(va - image_base)

# find VA of the strings
def find_str_va(needle):
    i = pe.find(needle)
    # convert file offset to VA
    for name, va, vs, ra, rs in sections:
        if ra <= i < ra+rs:
            return image_base + va + (i - ra)
    return None

for s in [b'[actor] Teleported from', b'[actor] Teleport position is occupied', b'@@sync_invalid_position@@']:
    print(s.decode(), '->', hex(find_str_va(s) or 0))

# find LEA xrefs (rip-relative) to the "Teleported from" string in .text
tva, tvs, tra, trs = [ (va, vs, ra, rs) for name, va, vs, ra, rs in sections if name == b'.text' ][0]
blob = pe[tra:tra+trs]

str_va = find_str_va(b'[actor] Teleported from')
xrefs = []
for i in range(len(blob)-7):
    # lea reg, [rip+disp32]: 48 8d xx xx or 4c 8d xx xx
    if blob[i] in (0x48, 0x4c) and blob[i+1] == 0x8d and (blob[i+2] & 0xC7) == 0x05:
        disp = struct.unpack_from('<i', blob, i+3)[0]
        if image_base + tva + i + 7 + disp == str_va:
            xrefs.append(image_base + tva + i)
print('lea xrefs to Teleported-from string:', [hex(x) for x in xrefs])
for x in xrefs:
    fs, fe = func_range(x)
    print('  inside func', hex(fs) if fs else '?', '-', hex(fe) if fe else '?', 'size', (fe-fs) if fe else '?')
