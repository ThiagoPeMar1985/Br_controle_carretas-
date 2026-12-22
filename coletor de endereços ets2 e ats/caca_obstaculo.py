import ctypes, sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from coletor import achar_pid, Proc

TRAILERS = {
    'c0': 0x25c9c08d408,
    'c1': 0x25c9c08e6d8,
    'c2': 0x25c9c08f9a8,
}
LANE_LO, LANE_HI = 0x259e0000000, 0x25a0000000
OWNERS = [0x259e1282500, 0x259e12a0a60, 0x259e1281980,
          0x259e1281800, 0x259e1281880, 0x259e12a0e20, 0x259e1281a00]
ELEMENTS = [0x259e124fe00, 0x259e125a0a0, 0x259e124dc40, 0x259e1259d80,
            0x259e124d100, 0x259e124cb60, 0x259e126b0a8, 0x259e124f860,
            0x259e124f2c0, 0x259e124e780, 0x259e126b2f8]

pid, _ = achar_pid('eurotrucks2.exe')
if pid is None:
    print('jogo nao encontrado'); sys.exit(1)
p = Proc(pid)
print('jogo pid=%d base=0x%X' % (pid, p.base))

def ptrs_em(data, base, lo, hi):
    out = []
    for off in range(0, len(data) - 8, 8):
        v = int.from_bytes(data[off:off+8], 'little')
        if lo <= v < hi:
            out.append((base + off, v))
    return out

print('\n=== campos das carretas que apontam para a regiao de lane ===')
for nome, t in TRAILERS.items():
    data = p.read(t, 0x2800)
    if not data:
        print('%s: leitura falhou' % nome); continue
    hits = ptrs_em(data, t, LANE_LO, LANE_HI)
    print('%s (0x%X): %d campo(s)' % (nome, t, len(hits)))
    for a, v in hits[:20]:
        print('   +0x%04X -> 0x%X' % (a - t, v))

print('\n=== donos/elementos apontando de volta para as carretas ===')
alvos = {v: k for k, v in TRAILERS.items()}
for obj in OWNERS + ELEMENTS:
    data = p.read(obj, 0x300)
    if not data:
        print('0x%X: leitura falhou' % obj); continue
    hits = ptrs_em(data, obj, 0x25c9c000000, 0x25c9d000000)
    marcam = [(a, v) for a, v in hits if v in alvos]
    if marcam:
        for a, v in marcam:
            print('0x%X +0x%03X -> %s (0x%X)' % (obj, a - obj, alvos[v], v))
    else:
        print('0x%X: sem ponteiro para as carretas (0x300 bytes)' % obj)
