import subprocess, struct
from mem import open_proc, mod_base, rpm
pid = int(subprocess.check_output(['powershell','-c','(Get-Process eurotrucks2).Id']).strip())
h = open_proc(pid); base = mod_base(pid)
va = base + 0x54e87f
code = rpm(h, va - 0x60, 0x140)
open('4b8_reader.bin','wb').write(code)
print('dumped', len(code), 'at', hex(va))
