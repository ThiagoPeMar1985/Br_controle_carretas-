import ctypes, sys, os, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from coletor import achar_pid, Proc

TRAILERS = {'c0': 0x25c9c08d408, 'c1': 0x25c9c08e6d8, 'c2': 0x25c9c08f9a8}
EXE_BASE = 0x7FF6A4F90000
HEAP_LO, HEAP_HI = 0x25000000000, 0x26000000000
FAM_LO, FAM_HI = 0x2400000, 0x2430000   # faixa de vtables da familia obstaculo/pista

pid, _ = achar_pid('eurotrucks2.exe')
p = Proc(pid)
print('jogo pid=%d base=0x%X' % (pid, p.base))

for nome, t in TRAILERS.items():
    data = p.read(t, 0x2800)
    if not data:
        print('%s: leitura falhou' % nome); continue
    print('\n=== %s (0x%X) — acoplados da familia obstaculo/pista ===' % (nome, t))
    n = 0
    for off in range(0, len(data) - 8, 8):
        v = int.from_bytes(data[off:off+8], 'little')
        if not (HEAP_LO <= v < HEAP_HI): continue
        tv = p.read(v, 8)
        if not tv: continue
        vt = int.from_bytes(tv, 'little')
        if not (EXE_BASE <= vt < EXE_BASE + 0x4000000): continue
        rva = vt - EXE_BASE
        if not (FAM_LO <= rva < FAM_HI): continue
        print('  +0x%04X -> 0x%X  vtbl=exe+0x%X' % (off, v, rva))
        n += 1
    print('  total: %d' % n)
