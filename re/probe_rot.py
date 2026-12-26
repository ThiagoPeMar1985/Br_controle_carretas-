import struct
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
t = rd64(truck + 0x1580)
chain = []
while t and len(chain) < 5:
    chain.append(t); t = rd64(t + 0x1058)

for n, v in [('TRK',truck)]+[(f'T{i}',c) for i,c in enumerate(chain)]:
    b = rd64(v + 0x30); ib = rd64(b + 0xF8) if b else None
    if not ib: continue
    vals = [rdf(ib+off) for off in range(0xA0, 0x100, 4)]
    print(n, ' '.join(f'{i*4+0xA0:#x}:{x:.3f}' for i,x in enumerate(vals)))
    q = vals[4:8]  # +0xB0..0xBC
    print('   norm(+0xB0..BC) =', (q[0]**2+q[1]**2+q[2]**2+q[3]**2)**0.5)
