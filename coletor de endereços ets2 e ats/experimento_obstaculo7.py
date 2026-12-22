import ctypes, sys, os, time, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from coletor import achar_pid, Proc

EL = 0x259E126B0A8
HIT = 0x25CB4695BA8
HEAP_LO, HEAP_HI = 0x25000000000, 0x26000000000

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

def eh_heap(v): return HEAP_LO <= v < HEAP_HI

# achar o inicio do array: voltar enquanto os qwords forem ponteiros de heap
inicio = HIT
for k in range(1, 65):
    v = le8(HIT - 8 * k)
    if not eh_heap(v): break
    inicio = HIT - 8 * k
idx = (HIT - inicio) // 8
print('array: inicio=0x%X indice do elemento=%d' % (inicio, idx))
print('vizinhos: %s' % ', '.join('0x%X' % le8(inicio + 8 * j) for j in range(max(0, idx - 2), idx + 3)))

# contagem: container c = inicio - 8 (array em c+8) -> count em c+0x10 = inicio+8
cnt = le8(inicio + 8)
cap = le8(inicio + 0x10)
print('count em inicio+8 = %d  cap em inicio+0x10 = %d' % (cnt, cap))
if not (1 <= cnt <= 4096 and cap >= cnt):
    cnt = le8(inicio + 0x10)
    cap = le8(inicio + 0x18)
    print('tentativa 2: count em inicio+0x10 = %d cap = %d' % (cnt, cap))
    if not (1 <= cnt <= 4096 and cap >= cnt):
        print('contagem nao encontrada - abortando'); sys.exit(1)
    cnt_addr = inicio + 0x10
else:
    cnt_addr = inicio + 8

vdata = p.read(inicio, cnt * 8)
entradas = [int.from_bytes(vdata[j*8:j*8+8], 'little') for j in range(cnt)]
if entradas[idx] != EL:
    print('o elemento nao esta mais no indice - abortando'); sys.exit(1)

print('\n[%s] APAGANDO o elemento do array (count %d -> %d) - observe o trafego ~45s' % (
    time.strftime('%H:%M:%S'), cnt, cnt - 1))
nova = entradas[:idx] + entradas[idx+1:] + [0]
escreve(inicio, b''.join(struct.pack('<Q', v) for v in nova))
escreve(cnt_addr, struct.pack('<Q', cnt - 1))

time.sleep(45)

print('\n[%s] REESCREVENDO' % time.strftime('%H:%M:%S'))
escreve(inicio, vdata)
escreve(cnt_addr, struct.pack('<Q', cnt))
print('fim do teste')
