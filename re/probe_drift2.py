import struct, time
from mem import open_proc, mod_base, rpm, u64

pid = 20484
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

print('truck coupling_state +0x14B8 =', rd32(truck+0x14B8))
print('truck brake +0x760 =', rdf(truck+0x760), ' forced +0x764 =', rq(truck+0x764,1)[0] if rq(truck+0x764,1) else None)
# truck throttle/engine channels nearby? scan 0x700-0x800 floats
b = rq(truck + 0x700, 0x100)
print('truck +0x700..0x800 nonzero floats:', [(hex(0x700+o), round(struct.unpack_from('<f',b,o)[0],3)) for o in range(0,0x100,4) if abs(struct.unpack_from('<f',b,o)[0]) > 0.01])

for rnd in range(3):
    p0 = rd64(truck + 0x30); ib = rd64(p0 + 0xF8) if p0 else None
    if ib:
        pos = (rdf(ib+0xA0), rdf(ib+0xA4), rdf(ib+0xA8))
        vel = (rdf(ib+0xD0), rdf(ib+0xD4), rdf(ib+0xD8))
        print(f't={rnd} TRK pos=({pos[0]:.2f},{pos[1]:.2f},{pos[2]:.2f}) vel=({vel[0]:.3f},{vel[1]:.3f},{vel[2]:.3f}) brake={rdf(truck+0x760)}')
    tt = t
    i = 0
    while tt and i < 3:
        print(f'    T{i} brake={rdf(tt+0x760)} push={rdf(tt+0x4B8):.0f}')
        tt = rd64(tt + 0x1058); i += 1
    time.sleep(1.5)
