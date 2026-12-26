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
t = rd64(ga + 0xC8)
chain = []
while t and len(chain) < 5:
    chain.append(t); t = rd64(t + 0x1058)

def pos(v):
    body = rd64(v + 0x30)
    ib = rd64(body + 0xF8) if body else None
    if not ib: return None
    return (rdf(ib+0xA0), rdf(ib+0xA4), rdf(ib+0xA8)), (rdf(ib+0xD0), rdf(ib+0xD4), rdf(ib+0xD8))

for rnd in range(4):
    out = []
    allv = [('TRK', truck)] + [(f'T{i}', c) for i, c in enumerate(chain)]
    for name, v in allv:
        r = pos(v)
        if r:
            p, vel = r
            out.append(f'{name} pos=({p[0]:.2f},{p[1]:.2f},{p[2]:.2f}) vel=({vel[0]:.3f},{vel[1]:.3f},{vel[2]:.3f})')
    print(f'--- t={rnd}')
    for o in out: print('  ', o)
    time.sleep(1.5)
