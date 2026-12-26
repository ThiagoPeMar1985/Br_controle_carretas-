import struct, subprocess, time, sys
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
    return (rdf(ib+0xA0), rdf(ib+0xA4), rdf(ib+0xA8),
            rdf(ib+0xB0), rdf(ib+0xB4), rdf(ib+0xB8), rdf(ib+0xBC))

start = time.time()
last=None
while time.time()-start < 120:
    t0 = rd64(truck + 0x1580)
    j = rd64(t0+0xFB0) if t0 else None
    pk = rd8(t0+0x1168) if t0 else None
    p = pose(t0) if t0 else None
    line = f'{time.time()-start:5.1f} jnt={j or 0:x} pk={pk} '
    if p:
        line += f'pos=({p[0]:.2f},{p[1]:.3f},{p[2]:.2f}) rot=({p[3]:.2f},{p[4]:.2f},{p[5]:.2f},{p[6]:.2f})'
    if line != last:
        print(line, flush=True); last = line
    time.sleep(0.2)
