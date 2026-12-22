import ctypes, sys, os, time, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from coletor import achar_pid, Proc

EL = 0x259E126B0A8
HIT = 0x25DD9E51AC8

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

print('objeto: [hit-8]=0x%X [hit]=0x%X [hit+8]=0x%X (vtbl exe+0x%X)' % (
    le8(HIT - 8), le8(HIT), le8(HIT + 8), le8(HIT + 8) - 0x7FF6A4F90000))
if le8(HIT) != EL:
    print('a entrada mudou - abortando'); sys.exit(1)

print('\n[%s] APAGANDO: 0x%X -> 0 - observe o trafego ~45s' % (time.strftime('%H:%M:%S'), HIT))
escreve(HIT, struct.pack('<Q', 0))

time.sleep(45)

print('\n[%s] REESCREVENDO: 0x%X -> 0x%X' % (time.strftime('%H:%M:%S'), HIT, EL))
escreve(HIT, struct.pack('<Q', EL))
print('fim do teste')
