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
t = rd64(truck + 0x1580)
chain = []
while t and len(chain) < 5:
    chain.append(t); t = rd64(t + 0x1058)

def pose(v):
    b = rd64(v+0x30); ib = rd64(b+0xF8) if b else None
    if not ib: return None
    return (rdf(ib+0xA0), rdf(ib+0xA4), rdf(ib+0xA8))

for i,t in enumerate(chain):
    ps = rd64(t+0x1158)
    parked = rd8(t+0x1168)
    reg = rd8(t+0x1228)
    joint = rd64(t+0xFB0)
    p = pose(t)
    print(f'T{i} joint={joint or 0:x} parked={parked} reg={reg} state={ps or 0:x} y={p[1] if p else 0:.3f}')
    if ps:
        # scan the parked record for pose-looking floats matching trailer pose
        b = rq(ps, 0x200)
        if b and p:
            for off in range(0, 0x200-4, 4):
                v = struct.unpack_from('<f', b, off)[0]
                if abs(v - p[0]) < 0.05 or abs(v - p[1]) < 0.05 or abs(v - p[2]) < 0.05:
                    print(f'    state+{off:03X} = {v:.4f} (match trailer pos)')
