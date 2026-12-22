import ctypes, sys, os, struct
from collections import deque
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from coletor import achar_pid, Proc

TRAILERS = {'c0': 0x25c9c08d408, 'c1': 0x25c9c08e6d8, 'c2': 0x25c9c08f9a8}
EXE_BASE = 0x7FF6A4F90000
HEAP_LO, HEAP_HI = 0x25000000000, 0x26000000000
FAM_LO, FAM_HI = 0x2410000, 0x2430000
CONHECIDOS = {
    0x259E126B0A8: 'ELEMENTO_T0', 0x259E126AF80: 'NO', 0x25D6477D3A0: 'LIGACAO_T0',
    0x25DD9E51AC0: 'IRMA_LIGACAO',
}

pid, _ = achar_pid('eurotrucks2.exe')
p = Proc(pid)
print('jogo pid=%d' % pid)

def le8(a):
    d = p.read(a, 8)
    return int.from_bytes(d, 'little') if d else 0

def vtbl_de(a):
    v = le8(a)
    if EXE_BASE <= v < EXE_BASE + 0x4000000:
        return v - EXE_BASE
    return None

def ponteiros_de(a, tamanho=0x800):
    data = p.read(a, tamanho)
    if not data: return []
    out = []
    for off in range(0, len(data) - 8, 8):
        v = int.from_bytes(data[off:off+8], 'little')
        if HEAP_LO <= v < HEAP_HI and v != a:
            out.append((off, v))
    return out

for nome, t in TRAILERS.items():
    print('\n=== %s (0x%X): cadeias ate a familia de obstaculo ===' % (nome, t))
    visitados = {t}
    fila = deque([(t, '')])
    achados = 0
    expandidos = 0
    while fila and expandidos < 2500 and achados < 12:
        obj, caminho = fila.popleft()
        expandidos += 1
        for off, alvo in ponteiros_de(obj):
            if alvo in visitados: continue
            visitados.add(alvo)
            novo_caminho = '%s+0x%X -> 0x%X' % (caminho, off, alvo) if caminho else '+0x%X -> 0x%X' % (off, alvo)
            rotulo = CONHECIDOS.get(alvo)
            if rotulo is None:
                rv = vtbl_de(alvo)
                if rv is not None and FAM_LO <= rv < FAM_HI:
                    rotulo = 'FAMILIA vtbl=exe+0x%X' % rv
            if rotulo is not None:
                achados += 1
                print('  %s  [%s]' % (novo_caminho, rotulo))
                continue
            rv = vtbl_de(alvo)
            if rv is not None and expandidos < 2500:
                fila.append((alvo, novo_caminho))
    if achados == 0:
        print('  (nenhuma cadeia ate 3 niveis / limite de expansao)')
