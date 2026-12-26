import struct
from mem import open_proc, mod_base, rpm, u64

pid = 16684
h = open_proc(pid)
base = mod_base(pid)

def rq(a, n=8): return rpm(h, a, n)
def rd64(a):
    b = rq(a, 8); return u64(b, 0) if b else None
def rd32(a):
    b = rq(a, 4); return struct.unpack('<I', b)[0] if b else None
def rdf(a):
    b = rq(a, 4); return struct.unpack('<f', b)[0] if b else None

bc = rd64(base + 0x3717168)
ga = rd64(bc + 0x31B0)
truck = rd64(ga + 0x18)
t = rd64(ga + 0xC8)

print('--- truck')
lc = rd64(truck + 0x6C8)
print('  lc', hex(lc) if lc else lc, 'lc+0x08 =', rd32(lc+0x08) if lc else '-')
ws = rd64(truck + 0x150)
print('  wheels ws+0x178 =', rd64(ws+0x178) if ws else '-')
cd = rd64(truck + 0x200)
b = rq(cd, 0x700)
print('  cd+0x530..0x600:', [(hex(0x500+o), struct.unpack_from('<I',b,0x500+o)[0]) for o in range(0x30,0x110,8)])

i = 0
while t and i < 5:
    print(f'--- T{i} {hex(t)}')
    lc = rd64(t + 0x6C8)
    print('  lc', hex(lc) if lc else lc, 'lc+0x08 count =', rd32(lc+0x08) if lc else '-')
    ws = rd64(t + 0x150)
    print('  wheels ws+0x178 =', rd64(ws+0x178) if ws else '-')
    cd = rd64(t + 0x200)
    print('  cd+0x5D0 =', rd64(cd+0x5D0) if cd else '-')
    t = rd64(t + 0x1058); i += 1
