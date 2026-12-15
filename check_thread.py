import ctypes, ctypes.wintypes as wt, sys

k32 = ctypes.windll.kernel32
ntdll = ctypes.windll.ntdll

TH32CS_SNAPPROCESS = 0x2
TH32CS_SNAPMODULE = 0x8
TH32CS_SNAPMODULE32 = 0x10
TH32CS_SNAPTHREAD = 0x4

class PROCESSENTRY32W(ctypes.Structure):
    _fields_ = [("dwSize", wt.DWORD), ("cntUsage", wt.DWORD), ("th32ProcessID", wt.DWORD),
                ("th32DefaultHeapID", ctypes.POINTER(ctypes.c_ulong)), ("th32ModuleID", wt.DWORD),
                ("cntThreads", wt.DWORD), ("th32ParentProcessID", wt.DWORD),
                ("pcPriClassBase", ctypes.c_long), ("dwFlags", wt.DWORD),
                ("szExeFile", wt.WCHAR * 260)]

class MODULEENTRY32W(ctypes.Structure):
    _fields_ = [("dwSize", wt.DWORD), ("th32ModuleID", wt.DWORD), ("th32ProcessID", wt.DWORD),
                ("GlblcntUsage", wt.DWORD), ("ProccntUsage", wt.DWORD),
                ("modBaseAddr", ctypes.c_void_p), ("modBaseSize", wt.DWORD),
                ("hModule", wt.HMODULE), ("szModule", wt.WCHAR * 256), ("szExePath", wt.WCHAR * 260)]

class THREADENTRY32(ctypes.Structure):
    _fields_ = [("dwSize", wt.DWORD), ("cntUsage", wt.DWORD), ("th32ThreadID", wt.DWORD),
                ("th32OwnerProcessID", wt.DWORD), ("tpBasePri", ctypes.c_long),
                ("tpDeltaPri", ctypes.c_long), ("dwFlags", wt.DWORD)]

# find eurotrucks2 pid
snap = k32.CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0)
pe = PROCESSENTRY32W(); pe.dwSize = ctypes.sizeof(pe)
pid = None
ok = k32.Process32FirstW(snap, ctypes.byref(pe))
while ok:
    if pe.szExeFile.lower() == 'eurotrucks2.exe':
        pid = pe.th32ProcessID
        break
    ok = k32.Process32NextW(snap, ctypes.byref(pe))
k32.CloseHandle(snap)
if not pid:
    print('eurotrucks2.exe nao esta rodando'); sys.exit(1)
print('pid:', pid)

# modules of the process
snap = k32.CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid)
mods = []
me = MODULEENTRY32W(); me.dwSize = ctypes.sizeof(me)
ok = k32.Module32FirstW(snap, ctypes.byref(me))
while ok:
    mods.append((me.modBaseAddr or 0, me.modBaseSize, me.szModule))
    ok = k32.Module32NextW(snap, ctypes.byref(me))
k32.CloseHandle(snap)

def owner(addr):
    for base, size, name in mods:
        if base <= addr < base + size:
            return name
    return None

# threads of the process
snap = k32.CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0)
te = THREADENTRY32(); te.dwSize = ctypes.sizeof(te)
tids = []
ok = k32.Thread32First(snap, ctypes.byref(te))
while ok:
    if te.th32OwnerProcessID == pid:
        tids.append(te.th32ThreadID)
    ok = k32.Thread32Next(snap, ctypes.byref(te))
k32.CloseHandle(snap)
print('%d threads' % len(tids))

THREAD_QUERY_INFORMATION = 0x40
ThreadQuerySetWin32StartAddress = 9
for tid in sorted(tids):
    ht = k32.OpenThread(THREAD_QUERY_INFORMATION, False, tid)
    if not ht:
        print('tid %d: sem acesso' % tid); continue
    start = ctypes.c_void_p(0)
    r = ntdll.NtQueryInformationThread(ht, ThreadQuerySetWin32StartAddress,
                                     ctypes.byref(start), ctypes.sizeof(start), None)
    addr = start.value
    own = owner(addr) if addr else None
    print('tid %5d: start=0x%x  %s' % (tid, addr or 0, own or '(fora de modulo)'))
    k32.CloseHandle(ht)
