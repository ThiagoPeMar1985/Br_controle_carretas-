# disassemble around the reads to see what +0x4B8 feeds
from disasm import *
import disasm
print([x for x in dir(disasm) if not x.startswith('_')])
