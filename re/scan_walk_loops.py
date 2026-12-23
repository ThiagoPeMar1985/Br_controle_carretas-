from capstone import *
pe = open('D:/Steam/steamapps/common/Euro Truck Simulator 2/bin/win_x64/eurotrucks2.exe','rb').read()
image_base = 0x140000000

def classify(rva):
    fo = rva - 0xC00
    md = Cs(CS_ARCH_X86, CS_MODE_64)
    insns = list(md.disasm(pe[fo:fo+48], image_base+rva))[:8]
    text = ' | '.join(f'{i.mnemonic} {i.op_str}' for i in insns)
    loop = False
    for i in insns:
        if i.mnemonic.startswith('j') and i.op_str.startswith('0x'):
            tgt = int(i.op_str, 16)
            if tgt < i.address: loop = True
    return ('LOOP' if loop else 'step'), text

for rva in [0x49dcd8,0x55a0f0,0x55a130,0x5a73e0,0x60148a,0x622f5a,0x622fb8,0x7d6204,0x7d6251,0x886254,
            0xfd7a9f,0xfdcbdc,0xfe00c3,0x10f4e94,0x11bece3,0x11fcb64,0x1288a1d,0x1288a5d,0x1288aad,0x1288b02]:
    k, t = classify(rva)
    print(f'+60 {rva:#x} {k}: {t[:115]}')
print()
for rva in [0x55a110,0x55a160,0x7b93d8,0x7ba1d5,0x7d9dd9,0x9305ed,0xee8170,0x1288b9f,0x12b6c9b,0x12bfbf2,0x194cde6,0x19837b3]:
    k, t = classify(rva)
    print(f'+68 {rva:#x} {k}: {t[:115]}')
