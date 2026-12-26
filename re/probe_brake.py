import struct
from mem import open_proc, mod_base, rpm, u64

pid = 7604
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
t = rd64(ga + 0xC8)
print('truck', hex(truck), 'chain head', hex(t) if t else t)

ws = rd64(truck + 0x150)
ch = rd64(truck + 0x1F8)
print(f'TRUCK brake(+0x760)={rdf(truck+0x760)} parked(+0x764)={rq(truck+0x764,1)[0] if rq(truck+0x764,1) else None} '
      f'wheels={rd64(ws+0x178) if ws else None} grip={rdf(ws+0x2A8) if ws else None} '
      f'mass ch+0x18C={rdf(ch+0x18C) if ch else None}')
# truck velocity from body
body = rd64(truck + 0x30)
if body:
    ib = rd64(body + 0xF8)
    if ib:
        vx,vy,vz = rdf(ib+0xD0), rdf(ib+0xD4), rdf(ib+0xD8)
        print(f'  truck vel = {vx:.3f} {vy:.3f} {vz:.3f}')

i = 0
while t and i < 5:
    ws = rd64(t + 0x150)
    ch = rd64(t + 0x1F8)
    jnt = rd64(t + 0xFB0)
    print(f'T{i} brake(+0x760)={rdf(t+0x760)} jnt={hex(jnt) if jnt else jnt} '
          f'push(+0x4B8)={rdf(t+0x4B8)} grip={rdf(ws+0x2A8) if ws else None} '
          f'mass18C={rdf(ch+0x18C) if ch else None}')
    body = rd64(t + 0x30)
    if body:
        ib = rd64(body + 0xF8)
        if ib:
            vx,vy,vz = rdf(ib+0xD0), rdf(ib+0xD4), rdf(ib+0xD8)
            print(f'     vel = {vx:.3f} {vy:.3f} {vz:.3f}')
    t = rd64(t + 0x1058); i += 1
