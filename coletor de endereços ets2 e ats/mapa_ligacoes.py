import ctypes, sys, os, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from coletor import achar_pid, Proc

TRAILERS = {0x25c9c08d408: 'c0', 0x25c9c08e6d8: 'c1', 0x25c9c08f9a8: 'c2'}
EXE_BASE = 0x7FF6A4F90000
HEAP_LO, HEAP_HI = 0x25000000000, 0x26000000000
CLUSTER_LO, CLUSTER_HI = 0x259E1200000, 0x259E1300000
VT_LIG = EXE_BASE + 0x241A230

pid, _ = achar_pid('eurotrucks2.exe')
p = Proc(pid)
print('jogo pid=%d' % pid)

def le8(a):
    d = p.read(a, 8)
    return int.from_bytes(d, 'little') if d else 0

data = p.read(CLUSTER_LO, CLUSTER_HI - CLUSTER_LO)
pat = struct.pack('<Q', VT_LIG)
ligs = []
pos = 0
while True:
    pos = data.find(pat, pos)
    if pos < 0: break
    if pos % 8 == 0:
        ligs.append(CLUSTER_LO + pos)
    pos += 1
print('ligacoes no cluster: %d' % len(ligs))

for lig in ligs:
    tr = le8(lig + 8)
    nome = TRAILERS.get(tr, 'outra(0x%X)' % tr if 0x25000000000 <= tr < 0x26000000000 else 'nula/garbage')
    # detentores da ligacao no cluster
    det = []
    pat2 = struct.pack('<Q', lig)
    pos = 0
    while True:
        pos = data.find(pat2, pos)
        if pos < 0: break
        if pos % 8 == 0:
            det.append(CLUSTER_LO + pos)
        pos += 1
    print('LIG 0x%X -> %s | detentores: %s' % (
        lig, nome, ', '.join('0x%X' % d for d in det[:6]) or 'nenhum no cluster'))
