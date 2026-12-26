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
    return [(baseoff+m.start(), m.group().decode()) for m in re.finditer(rb'[\x20-\x7e]{4,}', buf)]

# two-level pointer walk on T1, looking for any 'vehicle.'-like unit id
t = chain[1]
seen = set()
def walk(p, depth, path):
    if depth > 2 or not p or p in seen or not (0x10000000000 < p < 0x80000000000): return
    seen.add(p)
    b = rq(p, 0x400)
    if not b: return
    for so, s in strings_in(b):
        if ('vehicle' in s or 'dolly' in s.lower() or 'trailer' in s.lower()) and '/' not in s:
            print(f'  {path}+{so:03X}: {s}')
    for i in range(0, 0x400, 8):
        q = struct.unpack_from('<Q', b, i)[0]
        if 0x10000000000 < q < 0x80000000000:
            walk(q, depth+1, f'{path}+{i:03X}')

for off in range(0, 0x600, 8):
    p = rd64(t + off)
    if p and 0x10000000000 < p < 0x80000000000:
        walk(p, 0, f'+{off:03X}')
