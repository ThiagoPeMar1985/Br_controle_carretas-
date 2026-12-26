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
truck = rd64(ga + 0x18) if ga else None
print('base_ctrl', hex(bc) if bc else bc, 'ga', hex(ga) if ga else ga, 'truck', hex(truck) if truck else truck)

cd = rd64(truck + 0x200) if truck else None
ch = rd64(truck + 0x1F8) if truck else None
print('chassis_data(+0x200)', hex(cd) if cd else cd, 'chassis(+0x1F8)', hex(ch) if ch else ch)
if cd:
    print('axles cd+0x5D0 u64 =', rd64(cd + 0x5D0), ' u32 =', rd32(cd + 0x5D0))
if ch:
    print('mass ch+0x18C =', rdf(ch + 0x18C), ' ch+0x190 =', rdf(ch + 0x190))
ws = rd64(truck + 0x150) if truck else None
if ws:
    print('wheelset', hex(ws), 'wheels ws+0x178 =', rd64(ws + 0x178), 'grip ws+0x2A8 =', rdf(ws + 0x2A8))
