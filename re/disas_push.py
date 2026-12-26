import re
# find all reads of +0x4B8 in the exe (movss/mov xmm, [reg+0x4B8])
data = open(r'D:\Steam\steamapps\common\Euro Truck Simulator 2\bin\win_x64\eurotrucks2.exe','rb').read()
import struct
# pattern: F3 0F 10 xx xx 4B 08  (movss xmm, [reg+0x4B8])
hits = []
i = 0
while True:
    i = data.find(bytes([0xF3,0x0F,0x10]), i)
    if i < 0: break
    modrm = data[i+3]
    # modrm with disp32: mod=10
    if (modrm & 0xC0) == 0x80:
        disp = struct.unpack_from('<i', data, i+4)[0]
        if disp == 0x4B8:
            hits.append(i)
    i += 1
print('movss [r+4B8] reads at file offsets:', [hex(x) for x in hits])
# also mov xmm (non-ss): F3 0F 10 is movss; 66 0F 6E? skip
