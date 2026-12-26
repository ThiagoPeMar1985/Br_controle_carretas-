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

for i,t in enumerate(chain):
    e0 = rd64(t + 0xE0)
    print(f'=== T{i} +0xE0 -> {e0:x}')
    if not e0: continue
    b = rq(e0, 0x2000)
    if not b: continue
    for m in re.finditer(rb'vehicle[.\x2f][\x20-\x7e]{2,60}', b):
        print(f'    +{m.start():04X}: {m.group().decode()}')
