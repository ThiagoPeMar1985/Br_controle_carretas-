import struct, subprocess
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

for i,t in enumerate(chain):
    j = rd64(t + 0xFB0)
    vt = rd64(j) if j else 0
    d = rq(j, 0x60) if j else b''
    words = [hex(struct.unpack_from('<Q', d, o)[0]) for o in range(0, len(d)//8*8, 8)]
    print(f'T{i} joint={j:x} vtbl={vt:x}')
    print('   ', words)
