import struct, subprocess
from mem import open_proc, mod_base, rpm, u64

pid = int(subprocess.check_output(['powershell','-c','(Get-Process eurotrucks2).Id']).strip())
h = open_proc(pid)
base = mod_base(pid)
def rq(a,n=8): return rpm(h,a,n)
def rd64(a):
    b=rq(a,8); return u64(b,0) if b else None
def rdf(a):
    b=rq(a,4); return struct.unpack('<f',b)[0] if b else None
def rd32(a):
    b=rq(a,4); return struct.unpack('<I',b)[0] if b else None

bc = rd64(base + 0x3717168)
ga = rd64(bc + 0x31B0)
truck = rd64(ga + 0x18)
t = rd64(truck + 0x1580)
chain = []
while t and len(chain) < 5:
    chain.append(t); t = rd64(t + 0x1058)

for i, t in enumerate(chain):
    cd = rd64(t + 0x200)          # vehicle_chassis_data
    hook = rd32(cd + 0x628) if cd else None   # chassis_slave_hook_type
    ch = rd64(t + 0x1F8)          # chassis object (mass at +0x18C)
    m18c = rdf(ch + 0x18C) if ch else None
    m4b8 = rdf(t + 0x4B8)
    joint = rd64(t + 0xFE0)
    ws = rd64(t + 0x150)
    loads = []
    if ws:
        for w in range(8):
            v = rdf(ws + 0x260 + w*4)
            if v is not None: loads.append(v)
    print(f'T{i} ptr={t:x} hook_type={hook} mass18C={m18c} push4B8={m4b8} joint={joint or 0:x}')
    print(f'    wheel loads: {["%.0f"%x for x in loads]}')
