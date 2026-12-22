import ctypes, sys, os, time, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from coletor import achar_pid, Proc

T0 = 0x25c9c08d408
BIND = 0x25D6477D3A0
ALVOS = [0x259E126AF80, 0x259E126B1D0, 0x259E126B0A8]  # no + elemento da cadeia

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

refs = []
for base in ALVOS:
    data = p.read(base, 0x800)
    if not data:
        print('0x%X ilegivel' % base); continue
    for off in range(0, len(data) - 8, 8):
        if int.from_bytes(data[off:off+8], 'little') == BIND:
            refs.append(base + off)
            print('referencia: 0x%X +0x%03X' % (base, off))
if not refs:
    print('nenhuma referencia a 0x%X nos alvos' % BIND); sys.exit(1)

salvos = [(a, le8(a)) for a in refs]
print('\n[%s] APAGANDO %d referencia(s) - observe o trafego por ~45s' % (
    time.strftime('%H:%M:%S'), len(refs)))
for a, _ in salvos:
    escreve(a, struct.pack('<Q', 0))

time.sleep(45)

print('\n[%s] REESCREVENDO' % time.strftime('%H:%M:%S'))
for a, v in salvos:
    escreve(a, struct.pack('<Q', v))
    print('restaurado 0x%X -> 0x%X' % (a, v))
print('fim do experimento 3')
