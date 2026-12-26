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
def rd32(a):
    b = rq(a, 4); return struct.unpack('<I', b)[0] if b else None

bc = rd64(base + 0x3717168)
ga = rd64(bc + 0x31B0) if bc else None
print('base_ctrl', hex(bc) if bc else bc, 'game_actor', hex(ga) if ga else ga)
truck = rd64(ga + 0x18) if ga else None
print('truck', hex(truck) if truck else truck)

t0a = rd64(ga + 0xC8) if ga else None
t0b = rd64(truck + 0x1580) if truck else None
print('ga+0xC8', hex(t0a) if t0a else t0a, ' truck+0x1580', hex(t0b) if t0b else t0b)

t = t0a or t0b
i = 0
while t and i < 6:
    jnt = rd64(t + 0xFB0)
    slave = rd64(t + 0x1058)
    mass = rdf(t + 0x4B8)
    u = rd64(t + 0x148)
    cm = rdf(u + 0x164) if u else None
    print(f'T{i} {hex(t)} jnt={hex(jnt) if jnt else jnt} slave={hex(slave) if slave else slave} mass4b8={mass} u={hex(u) if u else u} u+0x164={cm}')
    if u:
        b = rq(u, 0x400)
        if b:
            vals = []
            for off in range(0x100, 0x400, 4):
                v = struct.unpack_from('<f', b, off)[0]
                if 100 < v < 60000:
                    vals.append((hex(off), round(v,1)))
            print('   u floats 100-60000:', vals[:30])
    t = slave; i += 1
