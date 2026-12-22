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

def disas(va, size, label):
    print(f'=== {label} {hex(va)} ({size} bytes) ===')
    f = rva_to_file(va - image_base)
    md = Cs(CS_ARCH_X86, CS_MODE_64)
    for i in md.disasm(pe[f:f+size], va):
        tgt = ''
        if i.mnemonic in ('call', 'jmp') and i.op_str.startswith('0x'):
            t = int(i.op_str, 16)
            fs, fe = func_range(t)
            tgt = f'   ; -> {hex(t)}' + (f' (func {hex(fs)}..{hex(fe)})' if fs else '')
        print(f'  {hex(i.address)}: {i.mnemonic} {i.op_str}{tgt}')

# full hooked function
disas(0x1405dce30, 0x1405dce7f-0x1405dce30, 'HOOKED actor_teleport')

# callers of the teleport executor 0x1405dda10
tva, tvs, tra, trs = [ (va, vs, ra, rs) for name, va, vs, ra, rs in sections if name == b'.text' ][0]
blob = pe[tra:tra+trs]
def callers_of(target):
    out = []
    for i in range(len(blob)-5):
        if blob[i] == 0xE8:
            rel = struct.unpack_from('<i', blob, i+1)[0]
            if image_base + tva + i + 5 + rel == target:
                out.append(image_base + tva + i)
    return out

print()
print('callers of teleport executor 0x1405dda10:')
for c in callers_of(0x1405dda10):
    fs, fe = func_range(c)
    print('  call at', hex(c), 'inside func', hex(fs) if fs else '?', '..', hex(fe) if fe else '?')
