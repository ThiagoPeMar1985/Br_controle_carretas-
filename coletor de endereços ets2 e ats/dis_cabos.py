# -*- coding: utf-8 -*-
# Disassembla funcoes do exe e procura quem le/escreve +0xE5D/+0xE5E.
import os, sys, re
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from coletor import load_pe, va2off, off2va
import capstone

EXE = r'D:\Steam\steamapps\common\Euro Truck Simulator 2\bin\win_x64\eurotrucks2.exe'
exe, image_base, ts, secs = load_pe(EXE)
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
md.detail = True

def code_at(va, n):
    fo = va2off(secs, image_base, va)
    if fo is None: return b''
    return exe[fo:fo+n]

def dis(va, n=0x400, label=''):
    print(f'\n===== {label} {va:#x} =====')
    base = va
    for ins in md.disasm(code_at(va, n), va):
        print(f'{ins.address:#x}  {ins.mnemonic:8s} {ins.op_str}')

# funcoes do plugin
FUNCS = {
    'set_lines':      0x140863a60,
    'apply_cables':   0x140865d30,
    'rebuild_lines':  0x140866bf0,
    'hose_geom':      0x140865ba0,
    'notify_dec':     0x140863bd0,
    'pair_unpair':    0x140865db0,
    'e5e_writer?':    0x1404235e0,
}

which = sys.argv[1] if len(sys.argv) > 1 else 'all'
if which == 'scan':
    # procura referencias a +0xE5D/+0xE5E/+0xE8D em todo o .text
    # padroes: modrm com disp32 5d0e0000 / 5e0e0000 / 8d0e0000
    pats = {0xE5D: re.compile(rb'[\x80-\xbf][\x00-\xff]{1,2}\x5d\x0e\x00\x00'),
            }
    # mais simples: varre bytes procurando o disp32 seguido de contexto
    text = None
    for s in secs:
        if s[0] == '.text' or True:
            pass
    # secs e tupla? inspecionar
    print('secs type:', type(secs), secs[:2] if secs else None)
    sys.exit(0)

for name, va in FUNCS.items():
    if which != 'all' and which != name: continue
    dis(va, 0x500, name)
