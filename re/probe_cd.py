import struct, subprocess, re
from mem import open_proc, mod_base, rpm, u64

pid = int(subprocess.check_output(['powershell','-c','(Get-Process eurotrucks2).Id']).strip())
h = open_proc(pid)
base = mod_base(pid)
def rq(a,n=8): return rpm(h,a,n)
def rd64(a):
    b=rq(a,8); return u64(b,0) if b else None

bc = rd64(base + 0x3717168)
ga = rd64(bc + 0x31B0)
truck = rd64(ga + 0x18)
t = rd64(truck + 0x1580)
chain = []
while t and len(chain) < 5:
    chain.append(t); t = rd64(t + 0x1058)

cds = [rd64(t + 0x200) for t in chain]
sz = 0x780
bufs = [rq(c, sz) for c in cds]
# diff T0 vs T1 and T2 vs T1 over chassis data
for (i,j) in ((0,1),(2,1)):
    print(f'--- cd T{i} vs cd T{j}')
    for off in range(0, sz, 4):
        a = struct.unpack_from('<I', bufs[i], off)[0]
        b = struct.unpack_from('<I', bufs[j], off)[0]
        if a != b:
            fa = struct.unpack_from('<f', bufs[i], off)[0]
            fb = struct.unpack_from('<f', bufs[j], off)[0]
            print(f'  +{off:03X}: {a:#010x} ({fa:.4g}) vs {b:#010x} ({fb:.4g})')
