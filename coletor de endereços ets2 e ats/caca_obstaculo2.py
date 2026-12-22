import ctypes, sys, os, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from coletor import achar_pid, Proc

T0 = 0x25c9c08d408
LANE_LO, LANE_HI = 0x259e0000000, 0x25a0000000
HEAP_LO, HEAP_HI = 0x25000000000, 0x26000000000
EXE_LO, EXE_HI = 0x7FF6A4F90000, 0x7FF6A4F90000 + 0x4000000
OWNERS = [0x259e1282500, 0x259e12a0a60, 0x259e1281980,
          0x259e1281800, 0x259e1281880, 0x259e12a0e20, 0x259e1281a00]
ELEMENTS = [0x259e124fe00, 0x259e125a0a0, 0x259e124dc40, 0x259e1259d80,
            0x259e124d100, 0x259e124cb60, 0x259e126b0a8, 0x259e124f860,
            0x259e124f2c0, 0x259e124e780, 0x259e126b2f8]

pid, _ = achar_pid('eurotrucks2.exe')
p = Proc(pid)
print('jogo pid=%d base=0x%X' % (pid, p.base))

def eh_heap(v): return HEAP_LO <= v < HEAP_HI
def eh_exe(v): return EXE_LO <= v < EXE_HI

# 1) o record de estacionado da T0
rec = int.from_bytes(p.read(T0 + 0x1158, 8) or b'\x00'*8, 'little')
print('\nT0+0x1158 (record) = 0x%X' % rec)
if eh_heap(rec):
    data = p.read(rec, 0x400)
    if data:
        print('record vtbl = 0x%X' % int.from_bytes(data[0:8], 'little'))
        for off in range(0, len(data) - 8, 8):
            v = int.from_bytes(data[off:off+8], 'little')
            if LANE_LO <= v < LANE_HI:
                print('  record+0x%03X -> LANE 0x%X' % (off, v))
            elif eh_heap(v) and off >= 8:
                tv = p.read(v, 8)
                if tv:
                    tvv = int.from_bytes(tv, 'little')
                    if eh_exe(tvv):
                        print('  record+0x%03X -> heap 0x%X (vtbl exe 0x%X)' % (off, v, tvv))

# 2) grafo de um salto: donos e elementos -> ponteiros de heap -> vtbl do alvo
print('\n=== grafo de um salto (donos e elementos) ===')
vistos = set()
for obj in OWNERS + ELEMENTS:
    data = p.read(obj, 0x300)
    if not data: continue
    vt = int.from_bytes(data[0:8], 'little')
    print('obj 0x%X vtbl=0x%X (exe+0x%X)' % (obj, vt, vt - 0x7FF6A4F90000 if eh_exe(vt) else -1))
    for off in range(8, len(data) - 8, 8):
        v = int.from_bytes(data[off:off+8], 'little')
        if not eh_heap(v) or v in (obj,): continue
        tv = p.read(v, 8)
        if not tv: continue
        tvv = int.from_bytes(tv, 'little')
        tag = 'EXE' if eh_exe(tvv) else ('LANE' if LANE_LO <= v < LANE_HI else 'heap')
        if tag == 'EXE':
            print('   +0x%03X -> 0x%X vtbl=exe+0x%X' % (off, v, tvv - 0x7FF6A4F90000))
