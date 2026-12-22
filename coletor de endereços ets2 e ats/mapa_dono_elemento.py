import ctypes, sys, os, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from coletor import achar_pid, Proc

TRAILERS = {0x25c9c08d408: 'c0', 0x25c9c08e6d8: 'c1', 0x25c9c08f9a8: 'c2'}
EXE_BASE = 0x7FF6A4F90000
HEAP_LO, HEAP_HI = 0x25000000000, 0x26000000000
CLUSTER_LO, CLUSTER_HI = 0x259E1200000, 0x259E1300000
VT_DONA1, VT_DONA2 = EXE_BASE + 0x2416650, EXE_BASE + 0x2417300
VT_EL = {EXE_BASE + 0x24130B8, EXE_BASE + 0x2415D88}
VT_NO = EXE_BASE + 0x2415990
VT_LIG = EXE_BASE + 0x241A230

pid, _ = achar_pid('eurotrucks2.exe')
p = Proc(pid)
print('jogo pid=%d' % pid)

def le8(a):
    d = p.read(a, 8)
    return int.from_bytes(d, 'little') if d else 0

# 1) enumerar as donos no cluster pela vtable
data = p.read(CLUSTER_LO, CLUSTER_HI - CLUSTER_LO)
donas = []
pat1, pat2 = struct.pack('<Q', VT_DONA1), struct.pack('<Q', VT_DONA2)
for pat in (pat1, pat2):
    pos = 0
    while True:
        pos = data.find(pat, pos)
        if pos < 0: break
        if pos % 8 == 0:
            donas.append(CLUSTER_LO + pos)
        pos += 1
donas = sorted(set(donas))
print('donos na regiao de lane: %d' % len(donas))

# 2) para cada dono: elementos -> nos -> ligacoes -> carreta
achados = 0
for dona in donas:
    ddata = p.read(dona, 0x300)
    if not ddata: continue
    for off1 in range(8, len(ddata) - 8, 8):
        el = int.from_bytes(ddata[off1:off1+8], 'little')
        if not (HEAP_LO <= el < HEAP_HI): continue
        if le8(el) not in VT_EL: continue
        edata = p.read(el, 0x300)
        if not edata: continue
        for off2 in range(8, len(edata) - 8, 8):
            no = int.from_bytes(edata[off2:off2+8], 'little')
            if not (HEAP_LO <= no < HEAP_HI): continue
            if le8(no) != VT_NO: continue
            ndata = p.read(no, 0x400)
            if not ndata: continue
            for off3 in range(8, len(ndata) - 8, 8):
                lig = int.from_bytes(ndata[off3:off3+8], 'little')
                if not (HEAP_LO <= lig < HEAP_HI): continue
                if le8(lig) != VT_LIG: continue
                tr = le8(lig + 8)
                if tr in TRAILERS:
                    achados += 1
                    print('DONO 0x%X +0x%03X -> EL 0x%X +0x%03X -> NO 0x%X +0x%03X -> LIG 0x%X -> %s' % (
                        dona, off1, el, off2, no, off3, lig, TRAILERS[tr]))
print('\ncadeias dono->elemento->no->ligacao->carreta: %d' % achados)
