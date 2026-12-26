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

def cstr(a):
    b = rq(a, 96)
    if not b: return None
    e = b.find(b'\x00')
    s = b[:e]
    if e > 3 and all(31 < c < 127 for c in s): return s.decode()
    return None

# T0's +0xE0 obj had unit name at +0x138. Scan +0xE0 obj across a range of offsets for 'vehicle.' strings
for i,t in enumerate(chain):
    e0 = rd64(t + 0xE0)
    print(f'=== T{i} +0xE0 -> {e0:x}')
    if not e0: continue
    # scan e0 object's pointers for a string pointer that yields 'vehicle.*'
    hits = set()
    for off in range(0, 0x600, 8):
        p = rd64(e0 + off)
        if p and 0x10000000000 < p < 0x80000000000:
            s = cstr(p)
            if s and ('vehicle' in s or 'dolly' in s): hits.add(s)
            # one more level: p may be a small struct with str ptr at +0
            q = rd64(p)
            if q and 0x10000000000 < q < 0x80000000000:
                s = cstr(q)
                if s and ('vehicle' in s or 'dolly' in s): hits.add(s)
    print('   unit names:', hits)
