import struct, time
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
t = rd64(truck + 0x1580)
chain = []
while t and len(chain) < 5:
    chain.append(t); t = rd64(t + 0x1058)

def pos(v):
    body = rd64(v + 0x30)
    ib = rd64(body + 0xF8) if body else None
    if not ib: return None
    return (rdf(ib+0xA0), rdf(ib+0xA4), rdf(ib+0xA8))

names = ['TRK','T0','T1','T2']
vs = [truck] + chain
start = [pos(v) for v in vs]
t0 = time.time()
for i in range(7):
    time.sleep(2)
    now = [pos(v) for v in vs]
    el = time.time()-t0
    out = []
    for n, s, p in zip(names, start, now):
        d = ((p[0]-s[0])**2+(p[1]-s[1])**2+(p[2]-s[2])**2)**0.5
        out.append(f'{n}: {d*100:.0f}cm')
    print(f't={el:.0f}s  ' + '  '.join(out))
