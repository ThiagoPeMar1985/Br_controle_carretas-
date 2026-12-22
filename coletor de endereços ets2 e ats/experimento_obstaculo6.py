import ctypes, sys, os, time, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from coletor import achar_pid, Proc

EL = 0x259E126B0A8
BIND = 0x25D6477D3A0
HEAP_LO, HEAP_HI = 0x25000000000, 0x26000000000

pid, _ = achar_pid('eurotrucks2.exe')
p = Proc(pid)
print('jogo pid=%d base=0x%X' % (pid, p.base))

k32 = ctypes.windll.kernel32
k32.WriteProcessMemory.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p,
                                   ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]

class MBI(ctypes.Structure):
    _fields_ = [("BaseAddress", ctypes.c_void_p), ("AllocationBase", ctypes.c_void_p),
                ("AllocationProtect", wintypes_DWORD := ctypes.c_uint32), ("RegionSize", ctypes.c_size_t),
                ("State", ctypes.c_uint32), ("Protect", ctypes.c_uint32), ("Type", ctypes.c_uint32)]

def le8(a):
    d = p.read(a, 8)
    return int.from_bytes(d, 'little') if d else 0

def escreve(addr, data):
    buf = ctypes.create_string_buffer(data, len(data))
    got = ctypes.c_size_t(0)
    return bool(k32.WriteProcessMemory(p.h, ctypes.c_void_p(addr), buf, len(data), ctypes.byref(got)))

def eh_heap(v): return HEAP_LO <= v < HEAP_HI

# varredura do heap privado commitado
alvos = {EL: 'ELEMENTO', BIND: 'LIGACAO'}
achados = {EL: [], BIND: []}
mbi = MBI()
addr = 0
CHUNK = 64 * 1024 * 1024
t0 = time.time()
while addr < 0x7FFFFFFEFFFF:
    if not k32.VirtualQueryEx(p.h, ctypes.c_void_p(addr), ctypes.byref(mbi), ctypes.sizeof(mbi)):
        break
    base = mbi.BaseAddress or 0
    size = mbi.RegionSize
    if mbi.State == 0x1000 and mbi.Type == 0x20000 and mbi.Protect in (0x04, 0x40, 0x08):
        off = 0
        while off < size:
            n = min(CHUNK, size - off)
            data = p.read(base + off, n)
            if data:
                for valor, nome in alvos.items():
                    pat = struct.pack('<Q', valor)
                    pos = 0
                    while True:
                        pos = data.find(pat, pos)
                        if pos < 0: break
                        if pos % 8 == 0:
                            achados[valor].append(base + off + pos)
                        pos += 1
            off += n
    addr = base + size
    if addr <= base: break
print('varredura: %.1fs' % (time.time() - t0))
for valor, nome in alvos.items():
    print('%s: %d detentor(es)' % (nome, len(achados[valor])))
    for h in achados[valor][:12]:
        viz = [le8(h + 8 * k) for k in (-2, -1, 1, 2)]
        print('   0x%X  viz: %s' % (h, ', '.join('0x%X' % v for v in viz)))

# detentor em forma de array: vizinho anterior e ponteiro de heap
def forma_array(h):
    viz0 = le8(h - 8)
    if not eh_heap(viz0): return None
    arr = viz0
    cnt = le8(arr + 0x10)          # container: array em c+8 -> arr = c+8; count em c+0x10 = arr+8
    cnt2 = le8(arr + 8)
    for c, nome in ((arr + 8, 'arr+8'), (arr + 0x10, 'arr+0x10')):
        pass
    # tenta count em arr+8 (container c = arr-8, count em c+0x10 = arr+8)
    if 1 <= cnt2 <= 4096:
        cap = le8(arr + 0x10)
        if cap >= cnt2: return (arr, cnt2, arr + 8)
    return None

plano = None
for valor, nome in ((EL, 'ELEMENTO'), (BIND, 'LIGACAO')):
    for h in achados[valor]:
        f = forma_array(h)
        if f:
            plano = (valor, nome, h, f)
            break
    if plano: break

if not plano:
    print('nenhum detentor em forma de array - reportando e saindo')
    sys.exit(1)

valor, nome, h, (arr, cnt, cnt_addr) = plano
print('\ndetentor escolhido: %s em 0x%X (array 0x%X count %d)' % (nome, h, arr, cnt))
vdata = p.read(arr, cnt * 8)
entradas = [int.from_bytes(vdata[i*8:i*8+8], 'little') for i in range(cnt)]
i = entradas.index(valor)
print('[%s] APAGANDO %s do array (indice %d) - observe o trafego ~45s' % (
    time.strftime('%H:%M:%S'), nome, i))
nova = entradas[:i] + entradas[i+1:] + [0]
escreve(arr, b''.join(struct.pack('<Q', v) for v in nova))
escreve(cnt_addr, struct.pack('<Q', cnt - 1))

time.sleep(45)

print('\n[%s] REESCREVENDO' % time.strftime('%H:%M:%S'))
escreve(arr, vdata)
escreve(cnt_addr, struct.pack('<Q', cnt))
print('fim do teste')
