import struct, time
from mem import open_proc, mod_base, rpm, u64

pid = 11516
h = open_proc(pid)
base = mod_base(pid)
def rq(a, n=8): return rpm(h, a, n)
def rd64(a):
    b = rq(a, 8); return u64(b, 0) if b else None
def rdf(a):
    b = rq(a, 4); return struct.unpack('<f', b)[0] if b else None

bc = rd64(base + 0x3717168)
ga = rd64(bc + 0x31B0)
truck = rd64(ga + 0x18)
def vel(v):
    b = rd64(v + 0x30); ib = rd64(b + 0xF8) if b else None
    return (rdf(ib+0xD0), rdf(ib+0xD4), rdf(ib+0xD8)) if ib else None
for i in range(6):
    v = vel(truck)
    print(f'{i}: {v}')
    time.sleep(3)
