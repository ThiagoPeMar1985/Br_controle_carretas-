import struct, subprocess
from mem import open_proc, mod_base, rpm, u64

pid = int(subprocess.check_output(['powershell','-c','(Get-Process eurotrucks2).Id']).strip())
h = open_proc(pid)
base = mod_base(pid)
def rq(a,n=8): return rpm(h,a,n)
def rd64(a):
    b=rq(a,8); return u64(b,0) if b else None

bc = rd64(base + 0x3717168)
ga = rd64(bc + 0x31B0)
truck = rd64(ga + 0x18)
t = rd64(truck + 0x1580)
chain = []
while t and len(chain) < 5:
    chain.append(t); t = rd64(t + 0x1058)
print('chain:', [hex(x) for x in chain])

# diff trailer objects over 0x600 bytes
sz = 0x600
bufs = [rq(t, sz) for t in chain]
for i in range(len(chain)):
    for j in range(i+1, len(chain)):
        print(f'--- T{i} vs T{j} (trailer obj)')
        for off in range(0, sz, 4):
            a = struct.unpack_from('<I', bufs[i], off)[0]
            b = struct.unpack_from('<I', bufs[j], off)[0]
            if a != b:
                fa = struct.unpack_from('<f', bufs[i], off)[0]
                fb = struct.unpack_from('<f', bufs[j], off)[0]
                print(f'  +{off:04X}: {a:#010x} ({fa:.3g}) vs {b:#010x} ({fb:.3g})')
