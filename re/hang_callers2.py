import struct, bisect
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
        if va <= rva < va+max(vs,rs): return ra + (rva-va)
opt = e_lfanew + 24
exc_rva, exc_size = struct.unpack_from('<II', pe, opt+112+3*8)
data = pe[rva_to_file(exc_rva):rva_to_file(exc_rva)+exc_size]
funcs = sorted((struct.unpack_from('<III', data, i*12)[:2]) for i in range(exc_size//12))
starts = [f[0] for f in funcs]
def func_of(va):
    rva = va - image_base
    i = bisect.bisect_right(starts, rva) - 1
    while i >= 0:
        s, e = funcs[i]
        if s <= rva < e: return image_base + s
        i -= 1
    return 0
# call sites for the up-walker
for cs in [0x140563fbb,0x141288656,0x141288696,0x1412886d6,0x141288a29,0x141288a69,0x141288ab9,0x141288b0e,0x1412936aa,0x14131889b]:
    print(f'callsite {cs:#x} -> func {func_of(cs):#x}')
