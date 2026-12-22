import ctypes, sys, os, time, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from coletor import achar_pid, Proc

REC_C0 = 0x259E126B2B0   # o registro da c0 (ligacao em +0x010 = 0x259E126B2C0)
TAM = 0x128

pid, _ = achar_pid('eurotrucks2.exe')
p = Proc(pid)
print('jogo pid=%d' % pid)

k32 = ctypes.windll.kernel32
k32.WriteProcessMemory.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p,
                                   ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]

def escreve(addr, data):
    buf = ctypes.create_string_buffer(data, len(data))
    got = ctypes.c_size_t(0)
    return bool(k32.WriteProcessMemory(p.h, ctypes.c_void_p(addr), buf, len(data), ctypes.byref(got)))

salvo = p.read(REC_C0, TAM)
if not salvo or salvo[0x10:0x18] != struct.pack('<Q', 0x25D6477D3A0):
    print('o registro nao confere (ligacao em +0x10) - abortando'); sys.exit(1)
x, z = struct.unpack_from('<ff', salvo, 0x28)
print('registro da c0 confirmado: pos=(%.1f, %.1f) lig=0x%X' % (x, z, 0x25D6477D3A0))

print('\n[%s] APAGANDO o registro inteiro da c0 (0x128 bytes zerados) - observe o trafego ~45s' % (
    time.strftime('%H:%M:%S')))
escreve(REC_C0, b'\x00' * TAM)

time.sleep(45)

print('\n[%s] REESCREVENDO o registro da c0' % time.strftime('%H:%M:%S'))
escreve(REC_C0, salvo)
print('fim do teste decisivo')
