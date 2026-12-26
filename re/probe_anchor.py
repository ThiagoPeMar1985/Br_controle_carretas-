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
t = rd64(truck + 0x1580)
chain = []
while t and len(chain) < 5:
    chain.append(t); t = rd64(t + 0x1058)

def st(v):
    body = rd64(v + 0x30)
    ib = rd64(body + 0xF8) if body else None
    if not ib: return None, None
    p = (rdf(ib+0xA0), rdf(ib+0xA4), rdf(ib+0xA8))
    vel = (rdf(ib+0xD0), rdf(ib+0xD4), rdf(ib+0xD8))
    return p, vel

names = ['TRK','T0','T1','T2']
vs = [truck] + chain
p0, _ = st(truck)
print('amostrando 10s...')
time.sleep(10)
for n, v in zip(names, vs):
    p, vel = st(v)
    if p:
        print(f'{n} pos=({p[0]:.2f},{p[1]:.2f},{p[2]:.2f}) vel=({vel[0]:.3f},{vel[1]:.3f},{vel[2]:.3f})')
p1, _ = st(truck)
if p0 and p1:
    d = ((p1[0]-p0[0])**2+(p1[1]-p0[1])**2+(p1[2]-p0[2])**2)**0.5
    print(f'TRK deslocou {d*100:.0f}cm em 10s')
