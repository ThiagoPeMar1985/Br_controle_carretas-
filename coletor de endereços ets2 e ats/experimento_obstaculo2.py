import ctypes, sys, os, time, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from coletor import achar_pid, Proc

T0 = 0x25c9c08d408
BIND = 0x25D6477D3A0
GLOBAL_DONO = 0x7FF6A4F90000 + 0x4371BB8   # o global que o jogo le para o dono
CAMPO = 0x259E126AF80 + 0x340             # a referencia de campo da rodada 1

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

OWNER = le8(GLOBAL_DONO)
print('global 0x%X -> dono = 0x%X' % (GLOBAL_DONO, OWNER))
if not (0x25000000000 <= OWNER < 0x26000000000):
    print('dono invalido - abortando'); sys.exit(1)
VETOR = OWNER + 0x238

arr = le8(VETOR + 8)
cnt = le8(VETOR + 0x10)
print('vetor do dono: array=0x%X count=%d cap=%d' % (arr, cnt, le8(VETOR + 0x18)))
if not arr or cnt == 0 or cnt > 64:
    print('vetor invalido - abortando'); sys.exit(1)

vdata = p.read(arr, cnt * 8)
entradas = [int.from_bytes(vdata[i*8:i*8+8], 'little') for i in range(cnt)]
idx = [i for i, v in enumerate(entradas) if v == BIND]
print('ligacao da T0 no vetor: indice(s) %s' % idx)
if not idx:
    print('a ligacao nao esta no vetor - nada a remover'); sys.exit(1)
i = idx[0]

# salvar tudo que vai mudar
salvos = [(CAMPO, le8(CAMPO)), (VETOR + 0x10, struct.pack('<Q', cnt))]
nova = entradas[:i] + entradas[i+1:] + [0]

print('\n[%s] APAGANDO: campo + campo removido do vetor (count %d -> %d)' % (
    time.strftime('%H:%M:%S'), cnt, cnt - 1))
escreve(CAMPO, struct.pack('<Q', 0))
escreve(arr, b''.join(struct.pack('<Q', v) for v in nova))
escreve(VETOR + 0x10, struct.pack('<Q', cnt - 1))

time.sleep(45)

print('\n[%s] REESCREVENDO: campo e vetor restaurados' % time.strftime('%H:%M:%S'))
escreve(CAMPO, struct.pack('<Q', salvos[0][1]))
escreve(arr, vdata)
escreve(VETOR + 0x10, struct.pack('<Q', cnt))
print('fim do experimento 2')
