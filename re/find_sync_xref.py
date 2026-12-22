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

def file_to_va(fo):
    for name, va, vs, ra, rs in sections:
        if ra <= fo < ra+rs:
            return image_base + va + (fo - ra)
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

tva, tvs, tra, trs = [ (va, vs, ra, rs) for name, va, vs, ra, rs in sections if name == b'.text' ][0]
blob = pe[tra:tra+trs]

def lea_xrefs(str_va):
    out = []
    for i in range(len(blob)-7):
        if blob[i] in (0x48, 0x4c) and blob[i+1] == 0x8d and (blob[i+2] & 0xC7) == 0x05:
            disp = struct.unpack_from('<i', blob, i+3)[0]
            if image_base + tva + i + 7 + disp == str_va:
                out.append(image_base + tva + i)
    return out

# the token strings
for needle in [b'@@sync_invalid_position_t@@', b'@@sync_invalid_position@@', b'invalid_position\x00', b'map_version_mismatch']:
    fo = pe.find(needle)
    if fo < 0:
        print(needle, 'not found'); continue
    va = file_to_va(fo)
    xr = lea_xrefs(va)
    print(needle.decode().rstrip('\x00'), hex(va), 'lea xrefs:', len(xr))
    for x in xr[:8]:
        fs, fe = func_range(x)
        print('   at', hex(x), 'in func', hex(fs) if fs else '?', '..', hex(fe) if fe else '?')
