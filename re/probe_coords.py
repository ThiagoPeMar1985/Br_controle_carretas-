import struct, time, subprocess
from mem import open_proc, mod_base, rpm, u64

pid = int(subprocess.check_output(['powershell','-c','(Get-Process eurotrucks2).Id']).strip())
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
    b = rd64(v + 0x30); ib = rd64(b + 0xF8) if b else None
    return (rdf(ib+0xA0), rdf(ib+0xA4), rdf(ib+0xA8)) if ib else (0,0,0)

names = ['TRK','T0','T1','T2']
vs = [truck]+chain
print('t | ' + ' | '.join(names))
for i in range(10):
    ps = [pos(v) for v in vs]
    print(f'{i*5:3d}s | ' + ' | '.join(f'({p[0]:.2f},{p[1]:.2f},{p[2]:.2f})' for p in ps))
    time.sleep(5)
