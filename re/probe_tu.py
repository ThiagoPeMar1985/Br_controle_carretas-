import struct, sys
from mem import open_proc, mod_base, rpm, u64

pid = 21216
h = open_proc(pid)
base = mod_base(pid)

def rq(a, n=8): return rpm(h, a, n)
def rd64(a):
    b = rq(a, 8); return u64(b, 0) if b else None
def rdf(a):
    b = rq(a, 4); return struct.unpack('<f', b)[0] if b else None
def ok(a):
    return a is not None and a > 0x10000 and a < 0x7fff00000000 and rq(a, 8) is not None

bc = rd64(base + 0x3717168)
ga = rd64(bc + 0x31B0) if bc else None
truck = rd64(ga + 0x18) if ga else None
t = rd64(ga + 0xC8) if ga else None
if not t: t = rd64(truck + 0x1580) if truck else None
phys = []
while t and len(phys) < 6:
    phys.append(t)
    t = rd64(t + 0x1058)
print('phys chain:', [hex(p) for p in phys])
if not phys: sys.exit(1)

for idx, T in enumerate(phys[:3]):
    print(f'--- T{idx} {hex(T)} mass4b8={rdf(T+0x4B8)}')
    b = rq(T, 0x1600)
    if not b: print('  unreadable'); continue
    cands = []
    for off in range(0, 0x1600, 8):
        p = u64(b, off)
        if ok(p):
            s1 = rd64(p + 0x170)
            if ok(s1):
                s2 = rd64(s1 + 0x170)
                cands.append((hex(off), hex(p), hex(s1), hex(s2) if s2 else None))
    print('  candidates (ptr -> +0x170 chain):', cands[:20])
