import pefile, capstone

EXE = r"D:\Steam\steamapps\common\Euro Truck Simulator 2\bin\win_x64\eurotrucks2.exe"
BASE = 0x140000000
START = 0x140919680
END = 0x140919900

pe = pefile.PE(EXE, fast_load=True)
for s in pe.sections:
    va = BASE + s.VirtualAddress
    if va <= START < va + s.Misc_VirtualSize:
        data = s.get_data()
        off = START - va
        break

md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
for ins in md.disasm(data[off:off + (END - START)], START):
    print(f"{ins.address:#x}  {ins.mnemonic:10s} {ins.op_str}")
