# -*- coding: utf-8 -*-
# Acha instrucoes que referenciam disp32 = 0xE5D/0xE5E/0x766/0xE8D no .text
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from coletor import load_pe, off2va
import capstone

EXE = r'D:\Steam\steamapps\common\Euro Truck Simulator 2\bin\win_x64\eurotrucks2.exe'
exe, image_base, ts, secs = load_pe(EXE)
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
md.detail = True

text = next(s for s in secs if s['nome'] == '.text')
start, end = text['raddr'], text['raddr'] + min(text['vsize'], text['rsize'])
blob = exe[start:end]

TARGETS = {0xE5D, 0xE5E, 0x766, 0xE8D}
import struct
# varre ocorrencias do disp32 e disassembla janela antes para achar a instrucao dona
hits = []
for t in TARGETS:
    needle = struct.pack('<I', t)
    j = 0
    while True:
        j = blob.find(needle, j)
        if j < 0: break
        # disassembla uma janela de 16 bytes antes do disp ate 8 depois
        w0 = max(0, j - 16)
        va0 = off2va(secs, image_base, start + w0)
        code = exe[start + w0: start + j + 8]
        insns = list(md.disasm(code, va0))
        # acha a instrucao que contem o disp (endereco do operando dentro dela)
        disp_va = off2va(secs, image_base, start + j)
        for ins in insns:
            if ins.address <= disp_va < ins.address + ins.size:
                # confirma que o displacement e esse campo
                for op in ins.operands:
                    if op.type == capstone.x86.X86_OP_MEM and op.mem.disp == t:
                        hits.append((ins.address, ins.mnemonic, ins.op_str, t))
                break
        j += 1

hits.sort()
for a, m, o, t in hits:
    print(f'{a:#x}  {m:8s} {o:50s} ; +{t:#x}')
print('total', len(hits))
