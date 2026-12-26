import struct, subprocess
from mem import open_proc, mod_base, rpm, u64
pid = int(subprocess.check_output(['powershell','-c','(Get-Process eurotrucks2).Id']).strip())
h = open_proc(pid)
base = mod_base(pid)
def rq(a,n=8): return rpm(h,a,n)
def rd64(a):
    b=rq(a,8); return u64(b,0) if b else None
def rdf(a):
    b=rq(a,4); return struct.unpack('<f',b)[0] if b else None
def rd8(a):
    b=rq(a,1); return b[0] if b else None
bc = rd64(base + 0x3717168)
ga = rd64(bc + 0x31B0)
truck = rd64(ga + 0x18)
def pose(v):
    b = rd64(v+0x30); ib = rd64(b+0xF8) if b else None
    if not ib: return None
    return (rdf(ib+0xA0), rdf(ib+0xA4), rdf(ib+0xA8))
t = rd64(truck + 0x1580)
chain=[]
while t and len(chain)<5: chain.append(t); t=rd64(t+0x1058)
print('chain len', len(chain))
for i,t in enumerate(chain):
    j=rd64(t+0xFB0); pk=rd8(t+0x1168); p=pose(t)
    m4b8=rdf(t+0x4B8)
    ch=rd64(t+0x1F8); m18c=rdf(ch+0x18C) if ch else None
    print(f'T{i} jnt={j or 0:x} pk={pk} pos={p} 4B8={m4b8} 18C={m18c}')
