import struct, bisect
pe = open('D:/Steam/steamapps/common/Euro Truck Simulator 2/bin/win_x64/eurotrucks2.exe','rb').read()
e_lfanew = struct.unpack_from('<I', pe, 0x3c)[0]
num_sec = struct.unpack_from('<H', pe, e_lfanew+6)[0]
opt_size = struct.unpack_from('<H', pe, e_lfanew+20)[0]
sec_off = e_lfanew + 24 + opt_size
image_base = 0x140000000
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
for name, va, vs, ra, rs in sections:
    if name == b'.text': tva, tra, trs = va, ra, rs
text = pe[tra:tra+trs]
targets = {'insert':0x14094DFC0}
for tn, tgt in targets.items():
    trva = tgt - image_base
    hits = []
    for i in range(len(text)-5):
        if text[i] == 0xE8:
            rel = struct.unpack_from('<i', text, i+1)[0]
            crva = tva + i
            if (crva + 5 + rel) & 0xFFFFFFFFFF == trva:
                hits.append(image_base + crva)
    for h in hits:
        print(f'{tn} callsite {h:#x} -> func {func_of(h):#x}')
