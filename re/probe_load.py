import struct
from mem import open_proc, mod_base, rpm, u64

pid = 17984
h = open_proc(pid)
base = mod_base(pid)
def rq(a, n=8): return rpm(h, a, n)
def rd64(a):
    b = rq(a, 8); return u64(b, 0) if b else None
def rdf(a):
    b = rq(a, 4); return struct.unpack('<f', b)[0] if b else None

bc = rd64(base + 0x3717168)
ga = rd64(bc + 0x31B0)
truck = rd64(ga + 0x18)
t = rd64(truck + 0x1580)
chain = []
while t and len(chain) < 5:
    chain.append(t); t = rd64(t + 0x1058)

for n, v in [('TRK',truck)]+[(f'T{i}',c) for i,c in enumerate(chain)]:
    ws = rd64(v + 0x150)
    if not ws: continue
    nw = rdf(ws+0x178)
    print(f'{n} wheelset={ws:#x} rodas~{nw:.0f}')
    # dump floats 0x240..0x300 procurando carga por roda
    vals = [rdf(ws+off) for off in range(0x240, 0x300, 4)]
    for i,x in enumerate(vals):
        if x is not None and 200 < abs(x) < 30000:
            print(f'    +{0x240+i*4:#x} = {x:.1f}')
    # e o array por roda +0x260/+0x268
    for off in (0x260, 0x268):
        a = rd64(ws+off)
        if a:
            arr = [rdf(a+i*4) for i in range(8)]
            print(f'    +{off:#x} -> {[f"{x:.1f}" if x is not None else "?" for x in arr]}')
