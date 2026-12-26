import struct, subprocess
from mem import open_proc, mod_base, rpm, u64
pid = int(subprocess.check_output(['powershell','-c','(Get-Process eurotrucks2).Id']).strip())
h = open_proc(pid); base = mod_base(pid)
def rq(a,n=8): return rpm(h,a,n)
def rd64(a):
    b=rq(a,8); return u64(b,0) if b else None
def rdf(a):
    b=rq(a,4); return struct.unpack('<f',b)[0] if b else None
def rd32(a):
    b=rq(a,4); return struct.unpack('<I',b)[0] if b else None

bc = rd64(base + 0x3717168)
ga = rd64(bc + 0x31B0)
truck = rd64(ga + 0x18)

def inner(veh):
    body = rd64(veh + 0x30)
    return rd64(body + 0xF8) if body else None
def pose(veh):
    ib = inner(veh)
    if not ib: return None
    b = rq(ib + 0xA0, 16)
    return struct.unpack('<4f', b) if b else None
def wloads(veh):
    ws = rd64(veh + 0x150)
    if not ws: return []
    n = rd32(ws + 0x178) or 8
    out = []
    for w in range(min(n,10)):
        v = rdf(ws + 0x260 + w*4)
        out.append(v)
    return out

p = pose(truck)
print(f'TRUCK ptr={truck:x} pos=({p[0]:.2f},{p[1]:.3f},{p[2]:.2f})' if p else 'TRUCK no pose')
print(f'  truck wheel loads (N): {["%.0f"%x for x in wloads(truck)]}')
print(f'  truck chassis18C={rdf(rd64(truck+0x1F8)+0x18C) if rd64(truck+0x1F8) else None} 4B8={rdf(truck+0x4B8)}')

t = rd64(truck + 0x1580)
i = 0
while t and i < 5:
    cd = rd64(t + 0x200)
    ch = rd64(t + 0x1F8)
    p = pose(t)
    print(f'T{i} ptr={t:x} posY={p[1]:.3f} mass18C={rdf(ch+0x18C) if ch else None} push4B8={rdf(t+0x4B8)} joint={rd64(t+0xFE0) or 0:x}')
    print(f'    wheel loads: {["%.0f"%x for x in wloads(t)]}')
    t = rd64(t + 0x1058); i += 1
