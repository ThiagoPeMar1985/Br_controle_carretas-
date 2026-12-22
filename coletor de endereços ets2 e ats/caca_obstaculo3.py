import ctypes, sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from coletor import achar_pid, Proc

TRAILERS = {0x25c9c08d408: 'c0', 0x25c9c08e6d8: 'c1', 0x25c9c08f9a8: 'c2'}
EXE_BASE = 0x7FF6A4F90000
ELEMENTS = [0x259e124fe00, 0x259e125a0a0, 0x259e124dc40, 0x259e1259d80,
            0x259e124d100, 0x259e124cb60, 0x259e126b0a8, 0x259e124f860,
            0x259e124f2c0, 0x259e124e780, 0x259e126b2f8]
OWNERS = {0x259e1282500, 0x259e12a0a60, 0x259e1281980,
          0x259e1281800, 0x259e1281880, 0x259e12a0e20, 0x259e1281a00}
CAMPOS = [0x0F8, 0x110, 0x120, 0x210, 0x228, 0x238, 0x2F0, 0x60, 0x68]

pid, _ = achar_pid('eurotrucks2.exe')
p = Proc(pid)
print('jogo pid=%d' % pid)

def scan_trailer(data, base):
    hits = []
    for off in range(0, len(data) - 8, 8):
        v = int.from_bytes(data[off:off+8], 'little')
        if v in TRAILERS:
            hits.append((base + off, TRAILERS[v]))
    return hits

achados = 0
for el in ELEMENTS:
    data = p.read(el, 0x300)
    if not data: continue
    for off in CAMPOS:
        if off + 8 > len(data): continue
        v = int.from_bytes(data[off:off+8], 'little')
        if not (0x25000000000 <= v < 0x26000000000): continue
        if v in OWNERS or v in ELEMENTS: continue
        tdata = p.read(v, 0x400)
        if not tdata: continue
        hits = scan_trailer(tdata, v)
        vt = int.from_bytes(tdata[0:8], 'little')
        if hits:
            achados += 1
            print('EL 0x%X +0x%03X -> 0x%X (vtbl exe+0x%X):' % (el, off, v, vt - EXE_BASE))
            for a, nome in hits:
                print('    +0x%03X -> %s' % (a - v, nome))
        else:
            # um salto a mais: os ponteiros de heap do alvo
            for o2 in range(8, 0x400 - 8, 8):
                v2 = int.from_bytes(tdata[o2:o2+8], 'little')
                if not (0x25000000000 <= v2 < 0x26000000000): continue
                d3 = p.read(v2, 0x200)
                if not d3: continue
                h3 = scan_trailer(d3, v2)
                if h3:
                    achados += 1
                    print('EL 0x%X +0x%03X -> 0x%X (vtbl exe+0x%X) +0x%03X -> 0x%X (vtbl exe+0x%X):' % (
                        el, off, v, vt - EXE_BASE, o2, v2,
                        int.from_bytes(d3[0:8], 'little') - EXE_BASE))
                    for a, nome in h3:
                        print('        +0x%03X -> %s' % (a - v2, nome))
print('\ntotal de amarracoes achadas: %d' % achados)
