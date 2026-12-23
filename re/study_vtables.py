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

def file_to_va(fo):
    for name, va, vs, ra, rs in sections:
        if ra <= fo < ra+rs:
            return image_base + va + (fo-ra)
    return None

# procura os qwords-alvo no .rdata (as vtables moram la)
for name, va, vs, ra, rs in sections:
    if b'.rdata' not in name and b'.data' not in name:
        continue
    blob = pe[ra:ra+rs]
    for target, label in ((0x1407755D0, 'a funcao que crashou'), (0x140789C20, 'a funcao com gancho')):
        pat = struct.pack('<Q', target)
        pos = 0
        hits = 0
        while True:
            i = blob.find(pat, pos)
            if i < 0 or hits > 6:
                break
            hits += 1
            slot_va = image_base + va + i
            # o comeco da vtable, se esse qword for o slot 99 (0x318 bytes antes)
            vt = slot_va - 0x318
            fv = rva_to_file(vt - image_base)
            ok = False
            if fv is not None and fv >= ra:
                viz = struct.unpack_from('<Q', pe, fv)[0]
                viz2 = struct.unpack_from('<Q', pe, fv+8)[0]
                ok = (image_base <= viz < image_base+0x3000000 and
                      image_base <= viz2 < image_base+0x3000000)
            print(f'{label}: qword em {hex(slot_va)}  slot99-vtable em {hex(vt)} vtable-plausivel={ok}')
            pos = i + 8
