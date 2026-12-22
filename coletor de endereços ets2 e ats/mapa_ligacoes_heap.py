import ctypes, sys, os, time, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from coletor import achar_pid, Proc

TRAILERS = {0x25c9c08d408: 'c0', 0x25c9c08e6d8: 'c1', 0x25c9c08f9a8: 'c2'}
EXE_BASE = 0x7FF6A4F90000
HEAP_LO, HEAP_HI = 0x25000000000, 0x26000000000
VT_LIG = EXE_BASE + 0x241A230

pid, _ = achar_pid('eurotrucks2.exe')
p = Proc(pid)
print('jogo pid=%d' % pid)

def le8(a):
    d = p.read(a, 8)
    return int.from_bytes(d, 'little') if d else 0

class MBI(ctypes.Structure):
    _fields_ = [("BaseAddress", ctypes.c_void_p), ("AllocationBase", ctypes.c_void_p),
                ("AllocationProtect", ctypes.c_uint32), ("RegionSize", ctypes.c_size_t),
                ("State", ctypes.c_uint32), ("Protect", ctypes.c_uint32), ("Type", ctypes.c_uint32)]

k32 = ctypes.windll.kernel32
regioes = []
mbi = MBI()
addr = 0
while addr < 0x7FFFFFFEFFFF:
    if not k32.VirtualQueryEx(p.h, ctypes.c_void_p(addr), ctypes.byref(mbi), ctypes.sizeof(mbi)):
        break
    base = mbi.BaseAddress or 0
    if mbi.State == 0x1000 and mbi.Type == 0x20000 and mbi.Protect in (0x04, 0x40, 0x08):
        if HEAP_LO <= base < HEAP_HI or (base < HEAP_HI and base + mbi.RegionSize > HEAP_LO):
            regioes.append((max(base, HEAP_LO), min(base + mbi.RegionSize, HEAP_HI)))
    addr = base + mbi.RegionSize
    if addr <= base: break
print('regioes de heap no intervalo: %d' % len(regioes))

CHUNK = 64 * 1024 * 1024
pat_vt = struct.pack('<Q', VT_LIG)
ligs = []
t0 = time.time()
for lo, hi in regioes:
    off = 0
    while off < hi - lo:
        n = min(CHUNK, hi - lo - off)
        data = p.read(lo + off, n)
        if data:
            pos = 0
            while True:
                pos = data.find(pat_vt, pos)
                if pos < 0: break
                if pos % 8 == 0:
                    ligs.append(lo + off + pos)
                pos += 1
        off += n
print('passada 1 (%.1fs): ligacoes = %d' % (time.time() - t0, len(ligs)))
mapa = {}
for lig in ligs:
    tr = le8(lig + 8)
    nome = TRAILERS.get(tr)
    if nome:
        mapa[lig] = nome
        print('  LIG 0x%X -> %s' % (lig, nome))

if mapa:
    print('\npassada 2: detentores de cada ligacao')
    pats = [(struct.pack('<Q', lig), lig) for lig in mapa]
    for lo, hi in regioes:
        off = 0
        while off < hi - lo:
            n = min(CHUNK, hi - lo - off)
            data = p.read(lo + off, n)
            if data:
                for pat, lig in pats:
                    pos = 0
                    while True:
                        pos = data.find(pat, pos)
                        if pos < 0: break
                        if pos % 8 == 0 and lo + off + pos != lig:
                            print('  LIG 0x%X (%s) detida em 0x%X' % (lig, mapa[lig], lo + off + pos))
                        pos += 1
            off += n
print('\nfim do mapa')
