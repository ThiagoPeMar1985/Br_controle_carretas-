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

bc = rd64(base + 0x3717168)
ga = rd64(bc + 0x31B0)
truck = rd64(ga + 0x18)
t = rd64(truck + 0x1580)
chain = []
while t and len(chain) < 5:
    chain.append(t); t = rd64(t + 0x1058)

for i,t in enumerate(chain):
    cd = rd64(t + 0x200)
    hl = (rdf(t+0x464), rdf(t+0x468), rdf(t+0x46C))
    hook = (rdf(cd+0x740), rdf(cd+0x744), rdf(cd+0x748)) if cd else None
    hook2 = (rdf(cd+0x744), rdf(cd+0x748), rdf(cd+0x74C)) if cd else None
    t464 = (rdf(t+0x464), rdf(t+0x468), rdf(t+0x46C))
    print(f'T{i}: hook_loc={t464} cd_hook={hook} cd_744={hook2}  jnt={rd64(t+0xFB0):x}')
