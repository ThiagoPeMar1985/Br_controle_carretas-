import pefile, capstone, sys

EXE = r"D:\Steam\steamapps\common\Euro Truck Simulator 2\bin\win_x64\eurotrucks2.exe"
BASE = 0x140000000

pe = pefile.PE(EXE, fast_load=True)
sec = None
for s in pe.sections:
    va = BASE + s.VirtualAddress
    if va <= 0x141284AE0 < va + s.Misc_VirtualSize:
        sec = s
        sec_va = va
        break

data = sec.get_data()
off = 0x141284AE0 - sec_va
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
for ins in md.disasm(data[off:off+0x400], 0x141284AE0):
    print(f"{ins.address:#x}  {ins.mnemonic:8s} {ins.op_str}")
    if ins.address > 0x141284B40:
        break
