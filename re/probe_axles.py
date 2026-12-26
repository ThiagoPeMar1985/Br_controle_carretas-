import struct
from mem import open_proc, mod_base, rpm, u64

pid = 16684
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
ga = rd64(bc + 0x31B0) if bc else None
truck = rd64(ga + 0x18)
t0 = rd64(ga + 0xC8)
print('truck', hex(truck), 't0', hex(t0) if t0 else t0)

for name, veh in [('truck', truck), ('t0', t0)]:
    if not veh: continue
    lc = rd64(veh + 0x6C8)
    print(f'--- {name}: lift_ctl(+0x6C8)={hex(lc) if lc else lc}')
    if lc:
        print(f'    lc+0x08 count={rd32(lc+0x08)} lc+0x38 mask={rd32(lc+0x38):#x} lc+0x3C state={rq(lc+0x3C,1)[0] if rq(lc+0x3C,1) else None}')
    cd = rd64(veh + 0x200)
    if cd:
        # scan cd for small values 2..8 in the 0x500-0x700 range
        b = rq(cd + 0x500, 0x200)
        vals = []
        for off in range(0, 0x200, 4):
            v = struct.unpack_from('<I', b, off)[0]
            if v in (2,3,4,5,6,7,8):
                vals.append(hex(0x500+off) + '=' + str(v))
        print(f'    cd small dwords in +0x500..0x700:', vals)
        print(f'    cd+0x628 hook_type =', rd32(cd + 0x628))
