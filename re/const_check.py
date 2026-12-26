import struct
pe = open('D:/Steam/steamapps/common/Euro Truck Simulator 2/bin/win_x64/eurotrucks2.exe','rb').read()
image_base = 0x140000000
e_lfanew = struct.unpack_from('<I', pe, 0x3c)[0]
num_sec = struct.unpack_from('<H', pe, e_lfanew+6)[0]
opt_size = struct.unpack_from('<H', pe, e_lfanew+20)[0]
sec_off = e_lfanew + 24 + opt_size
sections = []
for i in range(num_sec):
    off = sec_off + i*40
    vsize, vaddr, rsize, raddr = struct.unpack_from('<IIII', pe, off+8)
    sections.append((vaddr, max(vsize,rsize), raddr))
def va_to_fo(va):
    rva = va - image_base
    for v, vs, ra in sections:
        if v <= rva < v+vs: return ra + (rva-v)

# mulss xmm6, [rip+0x202647d] @0x14054e887: operand addr = insn_end + disp
# insn len: F3 0F 10 B4? need exact decode; rip-relative disp after modrm+disp32 => +8 bytes typical
for va, disp in [(0x14054e887, 0x202647d), (0x1405e3b7b, 0x1f91189), (0x1405e3b9f, 0x1f917b1)]:
    # assume 9-byte insn: F3 0F 10 modrm disp32 -> end = va+8? compute end as va+8? disp is at +4..+8
    # addr = (va + insn_len) + disp; try len 8 and 9
    for ln in (8, 9):
        a = va + ln + disp
        fo = va_to_fo(a)
        if fo:
            v = struct.unpack_from('<f', pe, fo)[0]
            print(hex(va), 'len', ln, '-> const @', hex(a), '=', v)
