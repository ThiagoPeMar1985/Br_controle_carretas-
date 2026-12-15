import struct, sys

DMP = 'C:/Users/PC/AppData/Local/CrashDumps/eurotrucks2.exe.3096.dmp'
d = open(DMP, 'rb').read()

sig, ver, nstreams, dir_rva = struct.unpack_from('<IIII', d, 0)
assert sig == 0x504D444D, 'not a minidump'
streams = {}
for i in range(nstreams):
    stype, dsize, rva = struct.unpack_from('<III', d, dir_rva + i*12)
    streams[stype] = (dsize, rva)
print('streams:', sorted(streams.keys()))

# module list (4)
mods = []
if 4 in streams:
    sz, rva = streams[4]
    n = struct.unpack_from('<I', d, rva)[0]
    p = rva + 4
    for i in range(n):
        base, size, cks, tds, name_rva = struct.unpack_from('<QQIII', d, p)
        nlen = struct.unpack_from('<I', d, name_rva)[0]
        name = d[name_rva+4:name_rva+4+nlen].decode('utf-16-le', 'replace')
        mods.append((base, size, name))
        p += 108
def mod_name(addr):
    for base, size, name in mods:
        if base <= addr < base + size:
            return '%s+0x%x' % (name.split('\\')[-1], addr - base)
    return hex(addr)
print('%d modules' % len(mods))

# memory list (5) - MemoryListStream
mem_ranges = []
def add_mem(start, rva, size):
    mem_ranges.append((start, size, rva))
if 5 in streams:
    sz, rva = streams[5]
    n = struct.unpack_from('<I', d, rva)[0]
    p = rva + 4
    for i in range(n):
        start = struct.unpack_from('<Q', d, p)[0]
        dsize, drva = struct.unpack_from('<II', d, p+8)
        add_mem(start, drva, dsize)
        p += 16
if 9 in streams:
    sz, rva = streams[9]
    n, baserva = struct.unpack_from('<QQ', d, rva)
    p = rva + 16
    cur = baserva
    for i in range(n):
        start, length = struct.unpack_from('<QQ', d, p)
        add_mem(start, cur, length)
        cur += length
        p += 16
def read_mem(addr, size):
    for start, msize, rva in mem_ranges:
        if start <= addr and addr + size <= start + msize:
            off = rva + (addr - start)
            return d[off:off+size]
    return None

# exception stream (6)
exc_thread = None
if 6 in streams:
    sz, rva = streams[6]
    tid, = struct.unpack_from('<I', d, rva)
    code, flags, rec, addr, np = struct.unpack_from('<IIQQI', d, rva+8)
    ctx_size, ctx_rva = struct.unpack_from('<II', d, rva+8+48)
    print('EXCEPTION code=0x%x addr=%s tid=%d' % (code, mod_name(addr), tid))
    exc_thread = tid
    ctx = d[ctx_rva:ctx_rva+ctx_size]
    ctxflags = struct.unpack_from('<I', ctx, 0x30)[0]
    rip = struct.unpack_from('<Q', ctx, 0xe8)[0]
    rsp = struct.unpack_from('<Q', ctx, 0x88)[0]
    rbp = struct.unpack_from('<Q', ctx, 0x90)[0]
    print('ctxflags=0x%x RIP=%s RSP=0x%x RBP=0x%x' % (ctxflags, mod_name(rip), rsp, rbp))
    # scan stack for return addresses
    print('--- stack scan (qwords pointing into modules) ---')
    for off in range(0, 0x4000, 8):
        q = read_mem(rsp + off, 8)
        if not q: break
        val = struct.unpack('<Q', q)[0]
        hit = mod_name(val)
        if not hit.startswith('0x'):
            print('rsp+0x%04x: %s' % (off, hit))

# thread list (3)
if 3 in streams:
    sz, rva = streams[3]
    n = struct.unpack_from('<I', d, rva)[0]
    p = rva + 4
    for i in range(n):
        tid, susp, pc, pri, teb = struct.unpack_from('<IIIIQ', d, p)
        sstart, ssize, srva = struct.unpack_from('<QII', d, p+16)
        csz, crva = struct.unpack_from('<II', d, p+40)
        mark = ' <== faulting' if tid == exc_thread else ''
        print('thread %d stack=0x%x..+0x%x%s' % (tid, sstart, ssize, mark))
        p += 48
