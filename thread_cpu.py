import ctypes, ctypes.wintypes as wt, time, sys

k32 = ctypes.windll.kernel32
TID = int(sys.argv[1]) if len(sys.argv) > 1 else 14076

ht = k32.OpenThread(0x0800, False, TID)  # THREAD_QUERY_LIMITED_INFORMATION
if not ht:
    print('nao consegui abrir thread', TID); sys.exit(1)

class FT(ctypes.Structure):
    _fields_ = [("lo", wt.DWORD), ("hi", wt.DWORD)]

def times():
    c, e, k, u = FT(), FT(), FT(), FT()
    k32.GetThreadTimes(ht, ctypes.byref(c), ctypes.byref(e), ctypes.byref(k), ctypes.byref(u))
    return (k.hi << 32 | k.lo) + (u.hi << 32 | u.lo)

t0 = times()
time.sleep(3)
t1 = times()
k32.CloseHandle(ht)

# GetThreadTimes returns 100ns units; 3s = 30M units; one core = 100%
used = t1 - t0
print('thread %d: %.1f%% de um nucleo (%.1f ms de CPU em 3s)' % (TID, used / 300000, used / 10000))
