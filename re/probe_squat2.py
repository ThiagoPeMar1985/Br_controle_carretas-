import struct, subprocess, time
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

print('=== TRUCK')
ib = inner(truck)
p = struct.unpack('<4f', rq(ib+0xA0,16))
print(f'  pos=({p[0]:.2f},{p[1]:.4f},{p[2]:.2f})')
print(f'  +0x4B8={rdf(truck+0x4B8)}  +0x4C4(ramp)={rdf(truck+0x4C4)}')
phys = rd64(truck + 0x18)
print(f'  phys(+0x18)={phys:x}  [phys+0x14B8]={rd32(phys+0x14B8) if phys else None}  [phys+0x4C4]={rdf(phys+0x4C4) if phys else None}')
for off in [0x4B0,0x4B4,0x4BC,0x4C0,0x4C8,0x4CC,0x4D0,0x4D4,0x4D8]:
    print(f'  truck+{off:X} = {rdf(truck+off)}')
for off in [0x4B0,0x4B4,0x4BC,0x4C0,0x4C8,0x4CC,0x4D0,0x4D4,0x4D8]:
    print(f'  phys +{off:X} = {rdf(phys+off) if phys else None}')

t = rd64(truck + 0x1580)
i = 0
while t and i < 5:
    ch = rd64(t + 0x1F8)
    ib2 = inner(t); py = struct.unpack('<f', rq(ib2+0xA4,4))[0] if ib2 else None
    print(f'T{i} posY={py:.4f} mass18C={rdf(ch+0x18C) if ch else None} 4B8={rdf(t+0x4B8)} 4C4={rdf(t+0x4C4)}')
    t = rd64(t + 0x1058); i += 1

# watch truck pose Y over 12s
print('=== truck posY over 12s')
for k in range(24):
    ib = inner(truck)
    if ib:
        y = struct.unpack('<f', rq(ib+0xA4,4))[0]
        print(f'  t={k*0.5:4.1f}s y={y:.4f} 4C4={rdf(truck+0x4C4)}')
    time.sleep(0.5)
