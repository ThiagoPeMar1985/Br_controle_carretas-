import ctypes, sys, os, time, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from coletor import achar_pid, Proc

T0 = 0x25c9c08d408
BIND = 0x25D6477D3A0
NO = 0x259E126AF80          # vtbl exe+0x2415990 - o no da pista
ARR = NO + 0x20             # array de elementos
CNT = NO + 0x28             # contagem
EL = 0x259E126B0A8          # o elemento da T0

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

arr = le8(ARR)
cnt = le8(CNT)
print('no 0x%X: array=0x%X count=%d' % (NO, arr, cnt))
if not arr or cnt == 0 or cnt > 4096:
    print('array invalido - abortando'); sys.exit(1)

vdata = p.read(arr, cnt * 8)
entradas = [int.from_bytes(vdata[i*8:i*8+8], 'little') for i in range(cnt)]
idx = [i for i, v in enumerate(entradas) if v == EL]
print('elemento 0x%X no array: indice(s) %s' % (EL, idx))
print('elementos no no: %s' % ', '.join('0x%X' % v for v in entradas[:16]))
if not idx:
    print('o elemento nao esta no array do no - nada a remover'); sys.exit(1)
i = idx[0]

print('\n[%s] APAGANDO o elemento do no (count %d -> %d) - observe o trafego ~45s' % (
    time.strftime('%H:%M:%S'), cnt, cnt - 1))
nova = entradas[:i] + entradas[i+1:] + [0]
escreve(arr, b''.join(struct.pack('<Q', v) for v in nova))
escreve(CNT, struct.pack('<Q', cnt - 1))

time.sleep(45)

print('\n[%s] REESCREVENDO o elemento no no' % time.strftime('%H:%M:%S'))
escreve(arr, vdata)
escreve(CNT, struct.pack('<Q', cnt))
print('fim do experimento 4')
