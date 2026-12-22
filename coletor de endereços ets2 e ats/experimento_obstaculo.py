import ctypes, sys, os, time, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from coletor import achar_pid, Proc

T0 = 0x25c9c08d408
EXE_BASE = 0x7FF6A4F90000
VT_BIND = EXE_BASE + 0x241A230
PORTADORES = [0x259E126B1D0, 0x259E126AF80]  # os objetos vtbl exe+0x2415990 da cadeia

pid, _ = achar_pid('eurotrucks2.exe')
p = Proc(pid)
print('jogo pid=%d base=0x%X' % (pid, p.base))

k32 = ctypes.windll.kernel32
k32.WriteProcessMemory.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p,
                                   ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
k32.WriteProcessMemory.restype = wintypes.BOOL if False else ctypes.c_int

def escreve(addr, valor):
    buf = ctypes.create_string_buffer(struct.pack('<Q', valor), 8)
    got = ctypes.c_size_t(0)
    return bool(k32.WriteProcessMemory(p.h, ctypes.c_void_p(addr), buf, 8, ctypes.byref(got)))

def le8(a):
    d = p.read(a, 8)
    return int.from_bytes(d, 'little') if d else 0

# 1) achar as referencias a ligacoes de T0 nos portadores
refs = []
for port in PORTADORES:
    data = p.read(port, 0x400)
    if not data:
        print('portador 0x%X ilegivel' % port); continue
    for off in range(0, len(data) - 8, 8):
        v = int.from_bytes(data[off:off+8], 'little')
        if not (0x25000000000 <= v < 0x26000000000): continue
        vt = le8(v)
        tr = le8(v + 8)
        if vt == VT_BIND and tr == T0:
            refs.append((port + off, v))
            print('referencia: 0x%X +0x%03X -> ligacao 0x%X (carreta T0 ok)' % (port, off, v))
if not refs:
    print('NENHUMA referencia a ligacao de T0 achada - nada a fazer'); sys.exit(1)

# 2) APAGAR: nulificar as referencias (a ligacao sai da estrutura)
print('\n[%s] APAGANDO o obstaculo da T0 - observe o trafego por ~45s' % time.strftime('%H:%M:%S'))
salvos = [(a, le8(a)) for a, _ in refs]
for a, _ in refs:
    escreve(a, 0)
print('referencias nulificadas: %d' % len(salvos))

time.sleep(45)

# 3) REESCREVER: restaurar os valores salvos
print('\n[%s] REESCREVENDO o obstaculo da T0 - observe o trafego' % time.strftime('%H:%M:%S'))
for a, v in salvos:
    escreve(a, v)
    print('restaurado 0x%X -> 0x%X' % (a, v))
print('\nfim do experimento')
