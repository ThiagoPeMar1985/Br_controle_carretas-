import ctypes, sys, os, time, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from coletor import achar_pid, Proc

TRAILERS = {0x1fc1e41d8a8: 'c0', 0x1fc1e41eb78: 'c1', 0x1fc1e41fe48: 'c2'}
EXE_BASE = 0x7ff6ba6c0000
VT_LIG = EXE_BASE + 0x241A230

pid, _ = achar_pid('eurotrucks2.exe')
p = Proc(pid)
print('jogo pid=%d base=0x%X' % (pid, p.base))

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
        regioes.append((base, base + mbi.RegionSize))
    addr = base + mbi.RegionSize
    if addr <= base: break
print('regioes privadas commitadas: %d' % len(regioes))

CHUNK = 64 * 1024 * 1024
def varre(pats):
    achados = {pat: [] for pat in pats}
    for lo, hi in regioes:
        off = 0
        while off < hi - lo:
            n = min(CHUNK, hi - lo - off)
            data = p.read(lo + off, n)
            if data:
                for pat in pats:
                    pos = 0
                    while True:
                        pos = data.find(pat, pos)
                        if pos < 0: break
                        if pos % 8 == 0:
                            achados[pat].append(lo + off + pos)
                        pos += 1
            off += n
    return achados

t0 = time.time()
ligs = varre([struct.pack('<Q', VT_LIG)])[struct.pack('<Q', VT_LIG)]
print('passada 1 (%.1fs): ligacoes = %d' % (time.time() - t0, len(ligs)))
mapa = {}
for lig in ligs:
    tr = le8(lig + 8)
    nome = TRAILERS.get(tr)
    if nome:
        mapa[lig] = nome
        print('  LIG 0x%X -> %s' % (lig, nome))

if mapa:
    print('\npassada 2: os registros na pista (os detentores de cada ligacao)')
    pats = [struct.pack('<Q', lig) for lig in mapa]
    res = varre(pats)
    for pat, lig in zip(pats, mapa):
        for h in res[pat]:
            if h == lig: continue
            x, z = struct.unpack('<ff', p.read(h - 0x10 + 0x28, 8) or b'\x00'*8) if False else (0, 0)
            rec_base = h - 0x10
            posdata = p.read(rec_base + 0x28, 8)
            x, z = struct.unpack('<ff', posdata) if posdata and len(posdata) == 8 else (0, 0)
            print('  %s: LIG 0x%X detida em 0x%X -> REGISTRO em 0x%X, pos=(%.1f, %.1f)' % (
                mapa[lig], lig, h, rec_base, x, z))
print('\nfim da leitura')
