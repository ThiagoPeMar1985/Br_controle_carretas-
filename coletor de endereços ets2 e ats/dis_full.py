# -*- coding: utf-8 -*-
# Disassembla funcoes de cabo ate o fim e resume: calls, strings rip, writes +0xExx
import os, sys, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from coletor import load_pe, va2off, off2va
import capstone

EXE = r'D:\Steam\steamapps\common\Euro Truck Simulator 2\bin\win_x64\eurotrucks2.exe'
exe, image_base, ts, secs = load_pe(EXE)
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
md.detail = True

def read_cstr(va, n=120):
    fo = va2off(secs, image_base, va)
    if fo is None: return None
    b = exe[fo:fo+n]
    e = b.find(b'\x00')
    if e <= 0: return None
    s = b[:e]
    if all(32 <= c < 127 for c in s): return s.decode()
    return None

def func_end(va, maxn=0x4000):
    # anda ate achar ret seguido de int3 padding ou proximo func align
    fo = va2off(secs, image_base, va)
    code = exe[fo:fo+maxn]
    for ins in md.disasm(code, va):
        if ins.mnemonic == 'ret':
            return ins.address + ins.size
        if ins.mnemonic == 'jmp' and ins.op_str.startswith('0x'):
            pass
    return va + maxn

def analyze(va, label):
    end = func_end(va)
    fo = va2off(secs, image_base, va)
    code = exe[fo:fo+(end-va)]
    print(f'\n########## {label} {va:#x} .. {end:#x} ({end-va:#x} bytes) ##########')
    for ins in md.disasm(code, va):
        extra = ''
        for op in ins.operands:
            if op.type == capstone.x86.X86_OP_MEM and op.mem.base == capstone.x86.X86_REG_RIP:
                tgt = ins.address + ins.size + op.mem.disp
                s = read_cstr(tgt)
                extra += f'  ; rip->{tgt:#x}' + (f' "{s}"' if s else '')
            if op.type == capstone.x86.X86_OP_MEM and op.mem.disp and 0xE00 <= op.mem.disp <= 0x1000:
                extra += f'  ; [obj+{op.mem.disp:#x}]'
        mark = ' <==' if ins.mnemonic in ('call','jmp') and ins.op_str.startswith('0x14') else ''
        if ins.mnemonic == 'call' or extra or mark:
            print(f'{ins.address:#x}  {ins.mnemonic:8s} {ins.op_str}{extra}')

FUNCS = [
    ('set_lines',      0x140863a60),
    ('notify_dec',     0x140863bd0),
    ('apply_cables',   0x140865d30),
    ('pair_unpair',    0x140865db0),
    ('cable_free_a',   0x1408652f0),
    ('cable_free_b',   0x140865a50),
    ('cable_build',    0x140865d30 - 0x300),  # placeholder
    ('hose_geom',      0x140865ba0),
    ('rebuild_lines',  0x140866bf0),
]
for label, va in FUNCS:
    analyze(va, label)
