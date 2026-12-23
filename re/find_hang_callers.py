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
def rva_to_file(rva):
    for name, va, vs, ra, rs in sections:
        if va <= rva < va+max(vs,rs):
            return ra + (rva-va)
    return None
def file_to_rva(fo):
    for name, va, vs, ra, rs in sections:
        if ra <= fo < ra+rs:
            return va + (fo-ra)
    return None

# .text
for name, va, vs, ra, rs in sections:
    if name == b'.text': tva, tra, trs = va, ra, rs
text = pe[tra:tra+trs]

# scan for E8 call to helper 0x14055A0F0 and the sibling 0x14055A110
for tgt in (0x14055A0F0, 0x14055A110, 0x14055A130, 0x14055A160):
    trva = tgt - image_base
    hits = []
    for i in range(len(text)-5):
        if text[i] == 0xE8:
            rel = struct.unpack_from('<i', text, i+1)[0]
            call_rva = tva + i
            dest = (call_rva + 5 + rel) & 0xFFFFFFFFFF
            if dest == trva:
                hits.append(image_base + call_rva)
    print(f'call {tgt:#x}:', [f'{h:#x}' for h in hits])

# RTTI: vtable-8 = COL ptr; COL+0x14 = TypeDescriptor rva; TD+0x10 = name
def q(rva):
    fo = rva_to_file(rva)
    return struct.unpack_from('<Q', pe, fo)[0] if fo else None
for vtbl_rva in (0x23188A0, 0x23189C9):
    col_va = q(vtbl_rva - 8)
    print(f'vtable {image_base+vtbl_rva:#x}: col={col_va:#x}' if col_va else f'vtable {vtbl_rva:#x}: col none')
    if col_va:
        col_rva = col_va - image_base
        td_rva = struct.unpack_from('<I', pe, rva_to_file(col_rva)+0x14)[0]
        fo = rva_to_file(td_rva + 0x10)
        name = pe[fo:fo+120].split(b'\x00')[0]
        print('   classe:', name)
