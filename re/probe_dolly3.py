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
def rd32(a):
    b=rq(a,4); return struct.unpack('<I',b)[0] if b else None

bc = rd64(base + 0x3717168)
ga = rd64(bc + 0x31B0)
truck = rd64(ga + 0x18)
t = rd64(truck + 0x1580)
chain = []
while t and len(chain) < 5:
    chain.append(t); t = rd64(t + 0x1058)

for i, t in enumerate(chain):
    ws = rd64(t + 0x150)
    nw = rd32(ws + 0x178) if ws else None
    cd = rd64(t + 0x200)
    print(f'=== T{i} ptr={t:x} wheels={nw}')
    if cd:
        # dump +0x5F0..+0x680 as u32
        raw = rq(cd + 0x5F0, 0xA0)
        for off in range(0, 0xA0, 4):
            v = struct.unpack_from('<I', raw, off)[0]
            f = struct.unpack_from('<f', raw, off)[0]
            if v not in (0,) and (v < 0x10000 or abs(f) < 1e6):
                print(f'  cd+{0x5F0+off:03X} = {v} ({f:.2f})')
