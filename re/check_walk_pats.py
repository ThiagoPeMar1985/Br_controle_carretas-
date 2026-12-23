import struct
pe = open('D:/Steam/steamapps/common/Euro Truck Simulator 2/bin/win_x64/eurotrucks2.exe','rb').read()
pats = {
 'walk_up   (55a0f0)': bytes.fromhex('48 8B 41 60 48 85 C0 74 08 48 8B C8 E9'),
 'walk_down (55a110)': bytes.fromhex('48 8B 41 68 48 85 C0 74 08 48 8B C8 E9'),
 'up_has    (55a130)': bytes.fromhex('48 8B 41 60 48 85 C0 74 18 0F 1F 00 48 39 D0'),
 'down_has  (55a160)': bytes.fromhex('48 8B 41 68 48 85 C0 74 18 0F 1F 00 48 39 D0'),
}
for name, p in pats.items():
    hits = []
    i = 0
    while True:
        j = pe.find(p, i)
        if j < 0: break
        hits.append(j); i = j+1
    print(name, len(hits), [hex(h) for h in hits])
