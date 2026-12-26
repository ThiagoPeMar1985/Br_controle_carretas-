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

bc = rd64(base + 0x3717168)
ga = rd64(bc + 0x31B0)
truck = rd64(ga + 0x18)
t = rd64(truck + 0x1580)
ps = rd64(t + 0x1158)
b = rd64(t+0x30); ib = rd64(b+0xF8)
pos = (rdf(ib+0xA0), rdf(ib+0xA4), rdf(ib+0xA8))
print('T0 pos:', pos, 'record:', hex(ps))
# dump the parked record floats looking for the stored pose
data = rq(ps, 0x300)
for off in range(0, 0x300-12, 4):
    f = struct.unpack_from('<f', data, off)[0]
    if abs(f) > 0.001 and abs(f) < 1e6 and abs(f) > 1e-38:
        mark = ''
        if abs(f-pos[0])<0.5 or abs(f-pos[1])<0.5 or abs(f-pos[2])<0.5: mark=' <~ pos'
        print(f'  +{off:03X}: {f:.4f}{mark}')
