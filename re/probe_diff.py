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

# scan pointer fields in trailer objects; follow to find ascii strings (names/defs)
def try_str(p):
    if not p or p < 0x10000: return None
    for off in (0, 8, 0x10, 0x18):
        s = rq(p + off, 64)
        if not s: continue
        if s[:1] in (b'_',) or (s[0:1].isalpha()):
            end = s.find(b'\x00')
            txt = s[:end].decode('ascii','replace')
            if 3 < len(txt) < 60 and all(31 < c < 127 for c in s[:end]):
                return f'+{off:x}: {txt}'
    return None

for i,t in enumerate(chain):
    print(f'=== T{i} {t:x}')
    for off in range(0, 0x400, 8):
        p = rd64(t + off)
        s = try_str(p) if p and 0x100000000000 < p < 0x800000000000 else None
        if s: print(f'  +{off:03X} -> {s}')
