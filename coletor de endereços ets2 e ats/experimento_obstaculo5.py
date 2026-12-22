import ctypes, sys, os, time, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from coletor import achar_pid, Proc

EL = 0x259E126B0A8
CLUSTER_LO, CLUSTER_HI = 0x259E1200000, 0x259E1300000

pid, _ = achar_pid('eurotrucks2.exe')
p = Proc(pid)
print('jogo pid=%d' % pid)

k32 = ctypes.windll.kernel32
k32.WriteProcessMemory.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p,
                                   ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]

def le8(a):
    d = p.read(a, 8)
    return int.from_bytes(d, 'little') if d else 0

def escreve(addr, data):
    buf = ctypes.create_string_buffer(data, len(data))
    got = ctypes.c_size_t(0)
    return bool(k32.WriteProcessMemory(p.h, ctypes.c_void_p(addr), buf, len(data), ctypes.byref(got)))

data = p.read(CLUSTER_LO, CLUSTER_HI - CLUSTER_LO)
if not data:
    print('cluster ilegivel'); sys.exit(1)
alvo = struct.pack('<Q', EL)
hits = []
pos = 0
while True:
    pos = data.find(alvo, pos)
    if pos < 0: break
    if pos % 8 == 0:
        hits.append(CLUSTER_LO + pos)
    pos += 1
print('referencias ao elemento 0x%X no cluster: %d' % (EL, len(hits)))
for h in hits:
    viz = [le8(h + 8 * k) for k in (-2, -1, 1, 2)]
    print('  0x%X  vizinhos: %s' % (h, ', '.join('0x%X' % v for v in viz)))
if not hits:
    sys.exit(1)

# o detentor em forma de array: o hit cujo vizinho anterior tambem e ponteiro de heap
# e o campo seguinte (+8) tem contagem plausivel
detentores = []
for h in hits:
    cnt = le8(h + 8)
    viz0 = le8(h - 8)
    if 1 <= cnt <= 4096 and (0x25000000000 <= viz0 < 0x26000000000):
        detentores.append((h, cnt))
print('\ndetentores em forma de array: %s' % detentores)
if not detentores:
    print('nenhum detentor em forma de array - abortando'); sys.exit(1)

salvos = []
for h, cnt in detentores:
    arr = le8(h - 8)
    vdata = p.read(arr, cnt * 8)
    entradas = [int.from_bytes(vdata[i*8:i*8+8], 'little') for i in range(cnt)]
    i = entradas.index(EL)
    print('\n[%s] APAGANDO o elemento do array 0x%X (indice %d, count %d -> %d)' % (
        time.strftime('%H:%M:%S'), arr, i, cnt, cnt - 1))
    nova = entradas[:i] + entradas[i+1:] + [0]
    salvos.append((arr, vdata, h + 8, cnt))
    escreve(arr, b''.join(struct.pack('<Q', v) for v in nova))
    escreve(h + 8, struct.pack('<Q', cnt - 1))

time.sleep(45)

print('\n[%s] REESCREVENDO' % time.strftime('%H:%M:%S'))
for arr, vdata, cnt_addr, cnt in salvos:
    escreve(arr, vdata)
    escreve(cnt_addr, struct.pack('<Q', cnt))
    print('restaurado array 0x%X (count %d)' % (arr, cnt))
print('fim do experimento 5')
