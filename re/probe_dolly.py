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

def st(v):
    b = rd64(v + 0x30); ib = rd64(b + 0xF8) if b else None
    if not ib: return None
    return ((rdf(ib+0xA0), rdf(ib+0xA4), rdf(ib+0xA8)),
            (rdf(ib+0xD0), rdf(ib+0xD4), rdf(ib+0xD8)),
            (rdf(ib+0xE0), rdf(ib+0xE4), rdf(ib+0xE8)))

names = ['TRK','T0','T1','T2']
vs = [truck] + chain
s0 = [st(v) for v in vs]
for i in range(5):
    time.sleep(2)
    s1 = [st(v) for v in vs]
    for n,a,b in zip(names,s0,s1):
        if a and b:
            d = ((b[0][0]-a[0][0])**2+(b[0][1]-a[0][1])**2+(b[0][2]-a[0][2])**2)**0.5*100
            if d > 0.3 or abs(b[2][2]) > 0.01 or abs(b[1][0])+abs(b[1][1])+abs(b[1][2]) > 0.01:
                print(f'{n} drift={d:.1f}cm v=({b[1][0]:.2f},{b[1][1]:.2f},{b[1][2]:.2f}) w=({b[2][0]:.2f},{b[2][1]:.2f},{b[2][2]:.2f})')
    print('---')
    s0 = s1
