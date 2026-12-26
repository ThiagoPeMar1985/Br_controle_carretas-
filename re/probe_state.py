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
phys = rd64(truck + 0x18)
ib = inner(truck)
p = struct.unpack('<4f', rq(ib+0xA0,16)) if ib else (0,0,0,0)
print(f'TRUCK pos=({p[0]:.2f},{p[1]:.4f},{p[2]:.2f}) 4B8={rdf(truck+0x4B8)} 4C4={rdf(truck+0x4C4)}')
if phys:
    print(f'  phys {phys:x}: +0x14B8={rd32(phys+0x14B8)} +0x4B8={rdf(phys+0x4B8)} +0x4C4={rdf(phys+0x4C4)}')
for off in [0x4B0,0x4B4,0x4BC,0x4C0,0x4C8,0x4CC,0x4D0,0x4D4]:
    print(f'  truck+{off:X}={rdf(truck+off)}  phys+{off:X}={rdf(phys+off) if phys else None}')
t = rd64(truck + 0x1580)
i = 0
while t and i < 5:
    ch = rd64(t + 0x1F8)
    ib2 = inner(t); py = struct.unpack('<f', rq(ib2+0xA4,4))[0] if ib2 else None
    print(f'T{i} posY={py:.4f} mass18C={rdf(ch+0x18C) if ch else None} 4B8={rdf(t+0x4B8)} 4C4={rdf(t+0x4C4)} joint={rd64(t+0xFE0) or 0:x}')
    t = rd64(t + 0x1058); i += 1
