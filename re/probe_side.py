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

def info(v):
    body = rd64(v + 0x30)
    ib = rd64(body + 0xF8) if body else None
    vel = (rdf(ib+0xD0), rdf(ib+0xD4), rdf(ib+0xD8)) if ib else None
    ch = rd64(v + 0x1F8)
    mass = rdf(ch + 0x18C) if ch else None
    push = rdf(v + 0x4B8)
    brk = rdf(v + 0x760)
    return vel, mass, push, brk

for rnd in range(4):
    print(f'--- t={rnd}')
    for name, v in [('TRK', truck)] + [(f'T{i}', c) for i, c in enumerate(chain)]:
        vel, mass, push, brk = info(v)
        vmag = (vel[0]**2+vel[1]**2+vel[2]**2)**0.5 if vel else 0
        print(f'  {name} |v|={vmag:.3f} vel=({vel[0]:.3f},{vel[1]:.3f},{vel[2]:.3f}) massa={mass:.0f} empuxo={push:.0f} freio={brk:.2f}' if vel else f'  {name} sem corpo')
    time.sleep(1.5)
