import struct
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

def file_to_va(fo):
    for name, va, vs, ra, rs in sections:
        if ra <= fo < ra+rs:
            return image_base + va + (fo - ra)
    return None

# dump das strings ao redor de invalid_position (0x142434d28)
fo = None
for name, va, vs, ra, rs in sections:
    rva = 0x142434d28 - image_base
    if va <= rva < va+max(vs,rs):
        fo = ra + (rva - va)
print('regiao ao redor de invalid_position:')
start = fo - 0x400
chunk = pe[start:fo + 0x400]
# extrai strings ascii >= 4 chars
cur = b''
cur_off = 0
for k, b in enumerate(chunk):
    if 32 <= b < 127:
        if not cur:
            cur_off = k
        cur += bytes([b])
    else:
        if len(cur) >= 4:
            va = file_to_va(start + cur_off)
            print(f'  {va:#x}  {cur.decode()}')
        cur = b''
