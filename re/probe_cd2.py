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

cd0 = rd64(chain[0] + 0x200)
for off in (0x178, 0x180, 0x1A8):
    p = rd64(cd0 + off)
    print(f'cd+{off:03X} = {p:x}')
    if p:
        b = rq(p, 0x400)
        for so,s in strings_in(b)[:15]:
            print(f'    +{so:03X}: {s}')
        # also list pointer entries (looks like array)
        for i in range(0, 0x100, 8):
            q = rd64(p + i)
            if q and 0x10000000000 < q < 0x80000000000:
                b2 = rq(q, 0x400)
                ss = strings_in(b2)
                nm = next((s for _,s in ss if '.' in s and '/' not in s), None)
                print(f'    elem+{i:02X} -> {q:x} name={nm}')
