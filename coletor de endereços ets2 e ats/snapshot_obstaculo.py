import ctypes, sys, os, time, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from coletor import achar_pid, Proc

T0 = 0x25c9c08d408
EXE_BASE = 0x7FF6A4F90000
VT_LIG = EXE_BASE + 0x241A230
JANELA_LO = 0x259E126A000
JANELA_HI = 0x259E126C000   # janela de 0x2000 bytes sobre a regiao dos registros
HEAP_LO, HEAP_HI = 0x25000000000, 0x26000000000

pid, _ = achar_pid('eurotrucks2.exe')
p = Proc(pid)
print('jogo pid=%d' % pid)

class MBI(ctypes.Structure):
    _fields_ = [("BaseAddress", ctypes.c_void_p), ("AllocationBase", ctypes.c_void_p),
                ("AllocationProtect", ctypes.c_uint32), ("RegionSize", ctypes.c_size_t),
                ("State", ctypes.c_uint32), ("Protect", ctypes.c_uint32), ("Type", ctypes.c_uint32)]
k32 = ctypes.windll.kernel32

def ligacoes_todas():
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
    ligs = []
    pat = struct.pack('<Q', VT_LIG)
    CHUNK = 64 * 1024 * 1024
    for lo, hi in regioes:
        off = 0
        while off < hi - lo:
            n = min(CHUNK, hi - lo - off)
            data = p.read(lo + off, n)
            if data:
                pos = 0
                while True:
                    pos = data.find(pat, pos)
                    if pos < 0: break
                    if pos % 8 == 0:
                        tr = int.from_bytes(data[pos+8:pos+16], 'little')
                        ligs.append((lo + off + pos, tr))
                    pos += 1
            off += n
    return ligs

rotulo = sys.argv[1] if len(sys.argv) > 1 else 'A'
janela = p.read(JANELA_LO, JANELA_HI - JANELA_LO)
ligs = ligacoes_todas()
t0fields = p.read(T0, 0x2800) or b''
arq = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'snapshot_%s.bin' % rotulo)
with open(arq, 'wb') as f:
    f.write(struct.pack('<QQ', JANELA_LO, JANELA_HI - JANELA_LO))
    f.write(janela)
    f.write(struct.pack('<Q', T0))
    f.write(t0fields)
    f.write(struct.pack('<I', len(ligs)))
    for a, tr in ligs:
        f.write(struct.pack('<QQ', a, tr))
print('snapshot %s salvo em %s' % (rotulo, arq))
print('ligacoes no heap: %d' % len(ligs))
for a, tr in ligs:
    nome = {0x25c9c08d408: 'c0', 0x25c9c08e6d8: 'c1', 0x25c9c08f9a8: 'c2'}.get(tr, 'outra')
    print('  LIG 0x%X -> %s' % (a, nome))
