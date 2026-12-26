import struct
from mem import open_proc, mod_base, rpm, u64

pid = 7604
h = open_proc(pid)
base = mod_base(pid)

def rq(a, n=8): return rpm(h, a, n)
def rd64(a):
    b = rq(a, 8); return u64(b, 0) if b else None
def rdf(a):
    b = rq(a, 4); return struct.unpack('<f', b)[0] if b else None
def rd32(a):
    b = rq(a, 4); return struct.unpack('<I', b)[0] if b else None

bc = rd64(base + 0x3717168)
ga = rd64(bc + 0x31B0)
truck = rd64(ga + 0x18)
t = rd64(ga + 0xC8)

print(f'TRUCK coupling_state(+0x14B8)={rd32(truck+0x14B8)}')
# scan truck around brake channels for nonzero demands
b = rq(truck + 0x700, 0x100)
for off in range(0, 0x100, 4):
    v = struct.unpack_from('<f', b, off)[0]
    if 0.05 < v <= 3.0:
        print(f'   truck+{hex(0x700+off)} = {v}')

i = 0
while t and i < 5:
    print(f'T{i}: +0x730={rdf(t+0x730)} +0x760={rdf(t+0x760)} +0x764={rq(t+0x764,1)[0] if rq(t+0x764,1) else None} +0x738={rdf(t+0x738)} +0x73C={rdf(t+0x73C)}')
    ws = rd64(t + 0x150)
    if ws:
        b = rq(ws + 0x250, 0x80)
        vals = [round(struct.unpack_from('<f',b,o)[0],3) for o in range(0,0x80,4)]
        print(f'    ws+0x250..0x2D0 = {vals}')
    t = rd64(t + 0x1058); i += 1
