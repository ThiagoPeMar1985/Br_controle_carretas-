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

def strings_in(buf, baseoff=0):
    out=[]
    for m in re.finditer(rb'[\x20-\x7e]{4,}', buf):
        out.append((baseoff+m.start(), m.group().decode()))
    return out

# walk ptrs from trailer, find 'vehicle.*' unit-name-like strings
def hunt(t, label):
    print(f'=== {label} {t:x}')
    seen=set()
    # pointers directly in trailer object
    for off in range(0, 0x600, 8):
        p = rd64(t+off)
        if not p or p in seen or not (0x10000000000 < p < 0x80000000000): continue
        seen.add(p)
        b = rq(p, 0x1200)
        if not b: continue
        for soff, s in strings_in(b):
            if 'vehicle' in s and ('.' in s) and 'flare' not in s and 'model' not in s:
                print(f'  trailer+{off:03X} -> {p:x} +{soff:03X}: {s}')
for i,t in enumerate(chain): hunt(t, f'T{i}')
