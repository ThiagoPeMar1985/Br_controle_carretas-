import struct
from mem import open_proc, mod_base, rpm, u64

pid = 20024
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
t1 = rd64(rd64(truck + 0x1580) + 0x1058)  # T1 (a que desliza)

body = rd64(t1 + 0x30)
ib = rd64(body + 0xF8)
print(f'ib={ib:#x}')
for off in range(0x90, 0x100, 4):
    print(f'  +{off:#05x} = {rdf(ib+off):.4f}')
