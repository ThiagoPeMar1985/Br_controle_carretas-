import struct, time
from mem import open_proc, mod_base, rpm, wpm, u64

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
t1 = rd64(rd64(truck + 0x1580) + 0x1058)  # T1
ws = rd64(t1 + 0x150)
arr = rd64(ws + 0x260)
print('array', hex(arr), 'antes:', [rdf(arr+i*4) for i in range(6)])

# massa real da T1 = 21650 -> por roda carregada (4) = 21650*9.81/4
alvo = 21650 * 9.81 / 4
ok = wpm(h, arr, struct.pack('<4f', alvo, alvo, alvo, alvo))
print('escrita', ok, '->', alvo)
time.sleep(1.0)
print('depois:', [rdf(arr+i*4) for i in range(6)])
