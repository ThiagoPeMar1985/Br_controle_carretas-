import re
pe = open('D:/Steam/steamapps/common/Euro Truck Simulator 2/bin/win_x64/eurotrucks2.exe','rb').read()
pats = [b'map_change', b'relocat', b'invalid_pos', b'position_invalid', b'choose_city', b'city_choose', b'teleport', b'recovery']
for p in pats:
    idxs = [m.start() for m in re.finditer(re.escape(p), pe, re.IGNORECASE)]
    print(p.decode(), len(idxs))
    for i in idxs[:12]:
        s = max(0, i-40); e = min(len(pe), i+60)
        chunk = pe[s:e]
        txt = ''.join(chr(c) if 32 <= c < 127 else '.' for c in chunk)
        print('   ', hex(i), txt)
