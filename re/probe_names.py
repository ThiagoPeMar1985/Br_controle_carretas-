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

for i,t in enumerate(chain):
    buf = rq(t, 0x600)
    strs = strings_in(buf)
    print(f'=== T{i} {t:x}')
    for off,s in strs[:25]:
        print(f'  +{off:03X}: {s}')
    # also follow pointers at 0xE0,0x130,0x160,0x1F8,0x200 for embedded names
    for poff in (0xE0,0x130,0x160,0x1F8,0x200):
        p = rd64(t+poff)
        if p:
            b2 = rq(p, 0x800)
            if b2:
                ss = strings_in(b2)
                if ss:
                    print(f'  ptr+{poff:03X} -> {p:x}:')
                    for off,s in ss[:12]:
                        print(f'    +{off:03X}: {s}')
