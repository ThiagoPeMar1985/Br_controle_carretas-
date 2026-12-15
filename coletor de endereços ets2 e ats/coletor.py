#!/usr/bin/env python3
# coletor.py — coletor de endereços do plugin br_controle_de_carretas (ETS2/ATS)
#
# Dois motores:
#   1) estatico: relê o exe no disco e re-deriva cada endereço de codigo/dado
#      por assinatura, padrao com coringa e xref (sem precisar do jogo aberto).
#   2) ao vivo: anexa no processo do jogo, localiza os objetos (ator, caminhao,
#      carretas, camera) e guia o jogador por acoes (frear, engatar, suspensao)
#      para descobrir os offsets de campo um por um.
#
# Uso:
#   python coletor.py                 -> fluxo completo (estatico + ao vivo)
#   python coletor.py --so-scan       -> so a parte estatica (jogo fechado)
#   python coletor.py --jogo ats      -> anexa no amtrucks.exe
#   python coletor.py --exe <caminho> -> exe especifico
#   python coletor.py --aplicar [resultado.json] -> grava VA/offsets no codigo
#
# Nada aqui altera as funcoes do plugin: a saida e' so a lista de endereços
# novos, gravada na va_sentinels[] e no offsets.hpp (com --aplicar).

import argparse, ctypes, io, json, os, re, struct, sys, time
from ctypes import wintypes

try:
    import psutil
except ImportError:
    psutil = None
try:
    import capstone
except ImportError:
    capstone = None

PASTA = os.path.dirname(os.path.abspath(__file__))
RAIZ = os.path.dirname(PASTA)
SRC_SENT = os.path.join(RAIZ, 'src', 'windows', 'trailer_shared.hpp')
SRC_OFFS = os.path.join(RAIZ, 'src', 'prism', 'offsets.hpp')
SRC_ENDER = os.path.join(RAIZ, 'ENDERECOS.md')
ESQUELETO = os.path.join(PASTA, 'esqueleto.json')

JOGOS = {
    'ets2': {'proc': 'eurotrucks2.exe',
             'exe': r'D:\Steam\steamapps\common\Euro Truck Simulator 2\bin\win_x64\eurotrucks2.exe'},
    'ats': {'proc': 'amtrucks.exe',
            'exe': r'D:\Steam\steamapps\common\American Truck Simulator\bin\win_x64\amtrucks.exe'},
}
MAX_SHIFT = 0x100000  # hits longe demais nao sao "a mesma funcao"


# ============================== camada de memoria ==============================

k32 = ctypes.windll.kernel32
k32.ReadProcessMemory.argtypes = [wintypes.HANDLE, ctypes.c_void_p, ctypes.c_void_p,
                                  ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
k32.ReadProcessMemory.restype = wintypes.BOOL
LEITURA_MAX = 64 * 1024 * 1024  # bloco maximo por ReadProcessMemory

class MBI(ctypes.Structure):
    _fields_ = [("BaseAddress", ctypes.c_void_p), ("AllocationBase", ctypes.c_void_p),
                ("AllocationProtect", wintypes.DWORD), ("RegionSize", ctypes.c_size_t),
                ("State", wintypes.DWORD), ("Protect", wintypes.DWORD), ("Type", wintypes.DWORD)]

MEM_COMMIT, MEM_PRIVATE = 0x1000, 0x20000


def achar_pid(nome_proc):
    if psutil:
        for p in psutil.process_iter(['name', 'exe']):
            try:
                if (p.info['name'] or '').lower() == nome_proc.lower():
                    return p.pid, (p.info['exe'] or '')
            except (psutil.NoSuchProcess, psutil.AccessDenied):
                continue
    return None, None


class Proc:
    def __init__(self, pid):
        self.pid = pid
        self.h = k32.OpenProcess(0x0010 | 0x0400 | 0x0008, False, pid)  # VM_READ|QUERY|OP
        if not self.h:
            raise OSError('OpenProcess falhou (rode como admin?)')
        self.base = self._mod_base()
        self._regions = None

    def _mod_base(self):
        # o primeiro modulo do snapshot e' sempre o exe principal
        class ME(ctypes.Structure):
            _fields_ = [("dwSize", wintypes.DWORD), ("t1", wintypes.DWORD), ("t2", wintypes.DWORD),
                        ("t3", wintypes.DWORD), ("t4", wintypes.DWORD),
                        ("modBaseAddr", ctypes.POINTER(ctypes.c_byte)), ("modBaseSize", wintypes.DWORD),
                        ("hModule", wintypes.HMODULE), ("szModule", ctypes.c_char * 256),
                        ("szExePath", ctypes.c_char * 260)]
        snap = k32.CreateToolhelp32Snapshot(0x8, self.pid)  # TH32CS_SNAPMODULE
        me = ME(); me.dwSize = ctypes.sizeof(me)
        base = 0
        if k32.Module32First(snap, ctypes.byref(me)):
            base = ctypes.cast(me.modBaseAddr, ctypes.c_void_p).value or 0
        k32.CloseHandle(snap)
        return base

    def read(self, addr, n):
        if n <= LEITURA_MAX:
            buf = ctypes.create_string_buffer(n)
            got = ctypes.c_size_t(0)
            if not k32.ReadProcessMemory(self.h, ctypes.c_void_p(addr), buf, n, ctypes.byref(got)):
                return None
            return buf.raw[:got.value]
        partes, lido = [], 0
        while lido < n:
            pedaco = self.read(addr + lido, min(LEITURA_MAX, n - lido))
            if pedaco is None:
                break
            partes.append(pedaco)
            lido += len(pedaco)
        return b''.join(partes) if partes else None

    def u64(self, addr):
        b = self.read(addr, 8)
        return struct.unpack('<Q', b)[0] if b and len(b) == 8 else None

    def regions(self, only_private=True):
        if self._regions is not None:
            return self._regions
        out, addr = [], 0x10000
        mbi = MBI()
        while addr < 0x7FFFFFFFFFFF:
            if k32.VirtualQueryEx(self.h, ctypes.c_void_p(addr), ctypes.byref(mbi), ctypes.sizeof(mbi)) == 0:
                addr += 0x10000
                continue
            base, size = int(mbi.BaseAddress or 0), int(mbi.RegionSize or 0)
            if (mbi.State == MEM_COMMIT and (mbi.Protect & 0xEE) and
                    (not only_private or mbi.Type == MEM_PRIVATE)):
                out.append((base, size))
            addr = base + size if base + size > addr else addr + 0x10000
        self._regions = out
        return out

    def committed(self, addr):
        for b, s in self.regions():
            if b <= addr < b + s:
                return True
        return False


def varrer_ptr(proc, alvo, excluir_img=None):
    # acha qwords == alvo na memoria privada do processo (objetos, listas)
    achados = []
    needle = struct.pack('<Q', alvo)
    for base, size in proc.regions():
        if excluir_img and excluir_img[0] <= base < excluir_img[1]:
            continue
        data = proc.read(base, size)
        if not data:
            continue
        i = data.find(needle)
        while i >= 0:
            achados.append(base + i)
            i = data.find(needle, i + 1)
    return achados


# ============================== camada PE / scan estatico ==============================

def load_pe(path):
    data = open(path, 'rb').read()
    e_lfanew = struct.unpack('<I', data[0x3C:0x40])[0]
    opt = e_lfanew + 24
    image_base = struct.unpack('<Q', data[opt + 24:opt + 32])[0]
    timestamp = struct.unpack('<I', data[e_lfanew + 8:e_lfanew + 12])[0]
    nsec = struct.unpack('<H', data[e_lfanew + 6:e_lfanew + 8])[0]
    secs = []
    for i in range(nsec):
        o = opt + 240 + i * 40
        name = data[o:o + 8].rstrip(b'\x00').decode('ascii', 'replace')
        vsize, vaddr, rsize, raddr = struct.unpack('<IIII', data[o + 8:o + 24])
        secs.append({'nome': name, 'vaddr': vaddr, 'vsize': vsize,
                     'raddr': raddr, 'rsize': rsize})
    return data, image_base, timestamp, secs


def va2off(secs, image_base, va):
    rva = va - image_base
    for s in secs:
        if s['vaddr'] <= rva < s['vaddr'] + s['vsize']:
            return s['raddr'] + (rva - s['vaddr'])
    return None


def off2va(secs, image_base, fo):
    for s in secs:
        if s['raddr'] <= fo < s['raddr'] + s['rsize']:
            return image_base + s['vaddr'] + (fo - s['raddr'])
    return None


def sec_bounds(secs, image_base, nome=None, va=None):
    if nome:
        s = next((x for x in secs if x['nome'] == nome), None)
        if s:
            return s['raddr'], s['raddr'] + min(s['vsize'], s['rsize'])
        return 0, 0
    if va is not None:
        rva = va - image_base
        for s in secs:
            if s['vaddr'] <= rva < s['vaddr'] + s['vsize']:
                return s['raddr'], s['raddr'] + min(s['vsize'], s['rsize'])
    return 0, None


def scan_sig(exe, secs, image_base, sig, expected_va=None):
    i, end = sec_bounds(secs, image_base, '.text') if expected_va is None \
        else sec_bounds(secs, image_base, va=expected_va)
    if end is None:
        i, end = 0, len(exe)
    hits, j = [], i
    while True:
        j = exe.find(sig, j, end)
        if j < 0:
            break
        v = off2va(secs, image_base, j)
        if v is not None:
            hits.append(v)
        j += 1
    return hits


def scan_fuzzy(exe, secs, image_base, sig, expected_va):
    i, end = sec_bounds(secs, image_base, '.text')
    cands = set()
    for anchor, back in ((sig[:7], 0), (sig[:8], 0), (sig[:12], 0), (sig[-8:], len(sig) - 8)):
        a = i
        while True:
            j = exe.find(anchor, a, end)
            if j < 0:
                break
            base = j - back
            if base >= 0:
                v = off2va(secs, image_base, base)
                if v is not None:
                    cands.add((v, base))
            a = j + 1
    best = []
    for v, base in cands:
        if abs(v - expected_va) > MAX_SHIFT:
            continue
        body = exe[base:base + len(sig)]
        diffs = [k for k, (x, y) in enumerate(zip(sig, body)) if x != y]
        score = 1.0 - len(diffs) / len(sig)
        sizes, cur, prev = [], 0, -10
        for d in diffs:
            if d - prev > 3:
                if cur:
                    sizes.append(cur)
                cur = 0
            cur += 1
            prev = d
        if cur:
            sizes.append(cur)
        disp_shaped = len(sizes) <= 3 and max(sizes, default=0) <= 4
        best.append((score, disp_shaped, v))
    best.sort(key=lambda t: (t[1], t[0]), reverse=True)
    if not best or best[0][0] < 0.8:
        return None
    if best[0][1] or (best[0][0] >= 0.85 and
                      (len(best) == 1 or best[1][0] < best[0][0] - 0.1)):
        return (best[0][0], best[0][2])
    return None


def parse_pattern(text):
    return [None if t == '?' else int(t, 16) for t in text.split()]


def pattern_match(exe, pos, pat):
    if pos + len(pat) > len(exe):
        return False
    return all(p is None or exe[pos + k] == p for k, p in enumerate(pat))


def scan_pattern(exe, secs, image_base, pat):
    runs, cur, cur_at = [], [], 0
    for k, p in enumerate(pat):
        if p is None:
            if cur:
                runs.append((cur_at, len(cur)))
            cur = []
        else:
            if not cur:
                cur_at = k
            cur.append(p)
    if cur:
        runs.append((cur_at, len(cur)))
    anchor_at, anchor_len = max(runs, key=lambda r: r[1])
    anchor = bytes(pat[anchor_at:anchor_at + anchor_len])
    i, end = sec_bounds(secs, image_base, '.text')
    if end is None:
        i, end = 0, len(exe)
    hits, a = [], i
    while True:
        j = exe.find(anchor, a, end)
        if j < 0:
            break
        base = j - anchor_at
        if base >= i and pattern_match(exe, base, pat):
            v = off2va(secs, image_base, base)
            if v is not None:
                hits.append(v)
        a = j + 1
    return hits


def rip_refs(exe, secs, image_base, target_va):
    i, end = sec_bounds(secs, image_base, '.text')
    if end is None:
        return []
    refs = []
    for j in range(i, end - 7):
        b = exe[j:j + 3]
        if b[0] in (0x48, 0x4c) and b[1] in (0x8b, 0x89, 0x8d) and (b[2] & 0xc7) == 0x05:
            d = struct.unpack('<i', exe[j + 3:j + 7])[0]
            va = off2va(secs, image_base, j)
            if va is not None and va + 7 + d == target_va:
                refs.append(va)
    return refs


def func_bytes(exe, secs, image_base, fn_va, lim=0x800):
    off = va2off(secs, image_base, fn_va)
    return exe[off:off + lim] if off is not None else b''


def func_rip_targets(exe, secs, image_base, fn_va, lim=0x800):
    # todos os alvos RIP-relative dentro da funcao (candidatos a global usado por ela)
    code = func_bytes(exe, secs, image_base, fn_va, lim)
    base_va = fn_va
    out = []
    if capstone:
        md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
        md.detail = True
        for ins in md.disasm(code, base_va):
            for op in ins.operands:
                if op.type == capstone.x86.X86_OP_MEM and op.mem.base == capstone.x86.X86_REG_RIP:
                    out.append((ins.address, ins.address + ins.size + op.mem.disp, ins.mnemonic))
            if ins.mnemonic.startswith('ret'):
                break
    else:
        for j in range(len(code) - 7):
            b = code[j:j + 3]
            if b[0] in (0x48, 0x4c) and b[1] in (0x8b, 0x89, 0x8d) and (b[2] & 0xc7) == 0x05:
                d = struct.unpack('<i', code[j + 3:j + 7])[0]
                out.append((base_va + j, base_va + j + 7 + d, 'raw'))
    return out


def alvos_em_secao(secs, image_base, targets, *nomes_sec):
    # limites VIRTUAIS da secao — o rabo .bss nao tem bytes em disco mas vale como destino
    faixas = [(image_base + s['vaddr'], image_base + s['vaddr'] + s['vsize'])
             for s in secs if s['nome'] in nomes_sec]
    return sorted({t for _, t, _ in targets
                   if any(lo <= t < hi for lo, hi in faixas)})


# ============================== extracao do esqueleto ==============================

def extrair_esqueleto():
    # monta o catalogo lendo o codigo fonte — o fonte e' a fonte da verdade
    esk = {'sentinelas': [], 'padroes': [], 'campos': [], 'campos_extra': []}
    src = io.open(SRC_SENT, encoding='utf-8').read()
    pat = re.compile(
        r'//\s*(\d+)\s*-\s*([^\n]+)\n'
        r'(?:\s*//[^\n]*\n)*'
        r'\s*\{\s*(0x[0-9A-Fa-f]+),\s*(0x[0-9A-Fa-f]+),\s*'
        r'(?:\(\s*const uint8_t\*\s*\)"([^"]*)"|nullptr),\s*(\d+)\s*\}', re.S)
    for m in pat.finditer(src):
        num, desc, old, new, sigstr, ln = m.groups()
        esk['sentinelas'].append({
            'id': int(num), 'nome': desc.strip(), 'chave': int(old, 16),
            'va': int(new, 16), 'sig': sigstr, 'len': int(ln),
            'tipo': 'funcao' if sigstr else 'dado'})
    # padroes soltos (get_address_for_pattern) nos .cpp
    pp = re.compile(r'const auto (\w+)\s*=\s*memory::get_address_for_pattern\(\s*"([^"]+)"', re.S)
    for fn in ('core.cpp',):
        p = os.path.join(RAIZ, 'src', fn)
        if os.path.exists(p):
            for m in pp.finditer(io.open(p, encoding='utf-8').read()):
                esk['padroes'].append({'nome': m.group(1), 'padrao': m.group(2), 'arq': fn})
    for fn in os.listdir(os.path.join(RAIZ, 'src', 'windows')):
        if not fn.endswith('.cpp'):
            continue
        for m in pp.finditer(io.open(os.path.join(RAIZ, 'src', 'windows', fn), encoding='utf-8').read()):
            esk['padroes'].append({'nome': m.group(1), 'padrao': m.group(2), 'arq': 'windows/' + fn})
    # campos de offsets.hpp
    oc = re.compile(r'constexpr uint32_t (\w+)\s*=\s*(0x[0-9A-Fa-f]+)\s*;\s*(?://\s*(.*))?')
    for m in oc.finditer(io.open(SRC_OFFS, encoding='utf-8').read()):
        esk['campos'].append({'nome': m.group(1), 'offset': int(m.group(2), 16),
                              'nota': (m.group(3) or '').strip()})
    # campos que vivem fora do offsets.hpp (ENDERECOS.md secao 3 + camera)
    esk['campos_extra'] = [
        {'nome': 'truck_towed', 'objeto': 'caminhao', 'offset': 0x1580, 'nota': 'carreta rebocada'},
        {'nome': 'truck_air_fill', 'objeto': 'caminhao', 'offset': 0x1148, 'nota': 'fracao de ar'},
        {'nome': 'truck_chassis', 'objeto': 'caminhao', 'offset': 0x200, 'nota': 'sub-obj chassi'},
        {'nome': 'chassis_air_max', 'objeto': 'caminhao:0x200', 'offset': 0x458, 'nota': 'max tanque'},
        {'nome': 'cam_anchor', 'objeto': 'camera', 'offset': 0x3F0, 'nota': 'ancora = cabeca da cadeia'},
        {'nome': 'cam_zoom_min', 'objeto': 'camera', 'offset': 0x480, 'nota': 'zoom minimo'},
        {'nome': 'cam_zoom_target', 'objeto': 'camera', 'offset': 0x4D8, 'nota': 'zoom alvo'},
        {'nome': 'cam_zoom_smooth', 'objeto': 'camera', 'offset': 0x4DC, 'nota': 'zoom suavizado'},
    ]
    return esk


# ============================== resolucao estatica ==============================

def resolver_estatico(exe_path, esk):
    exe, image_base, ts, secs = load_pe(exe_path)
    res = {}
    print(f'\n== SCAN ESTATICO ==  {os.path.basename(exe_path)}  (timestamp {ts:#x})\n')
    for s in esk['sentinelas']:
        if s['sig'] is None:
            refs = rip_refs(exe, secs, image_base, s['va'])
            res[s['id']] = {'va': s['va'], 'status': 'ok' if refs else 'suspeito',
                            'refs': len(refs), 'tipo': 'dado'}
            continue
        sig = bytes.fromhex(s['sig'].replace('\\x', ''))
        off = va2off(secs, image_base, s['va'])
        if off is not None and exe[off:off + len(sig)] == sig:
            res[s['id']] = {'va': s['va'], 'status': 'ok', 'tipo': 'funcao'}
            continue
        hits = scan_sig(exe, secs, image_base, sig, s['va'])
        pick = None
        if len(hits) == 1:
            pick = hits[0]
        elif hits:
            near = sorted(hits, key=lambda h: abs(h - s['va']))
            if len(near) == 1 or (abs(near[0] - s['va']) <= 0x2000 and
                                  abs(near[1] - s['va']) > 4 * abs(near[0] - s['va']) + 0x100):
                pick = near[0]
        fuzzy = None
        if pick is None:
            fuzzy = scan_fuzzy(exe, secs, image_base, sig, s['va'])
            if fuzzy:
                pick = fuzzy[1]
        if pick is not None:
            res[s['id']] = {'va': pick, 'status': 'movido', 'fuzzy': fuzzy[0] if fuzzy else 0,
                            'tipo': 'funcao'}
        else:
            res[s['id']] = {'va': 0, 'status': 'manual', 'hits': hits[:8], 'tipo': 'funcao'}

    for s in esk['sentinelas']:
        r = res[s['id']]
        tag = {'ok': 'OK', 'movido': 'MOVIDO', 'manual': 'MANUAL',
               'suspeito': 'SEM REF'}[r['status']]
        extra = f" refs={r['refs']}" if 'refs' in r else \
            (f" ~{r['fuzzy']*100:.0f}%" if r.get('fuzzy') else '')
        print(f"  [{tag:6s}] {s['id']:3d} {s['nome'][:48]:48s} {r['va']:#x}{extra}")

    print('\n== PADROES SOLTOS ==')
    padrao_res = {}
    for p in esk['padroes']:
        hits = scan_pattern(exe, secs, image_base, parse_pattern(p['padrao']))
        padrao_res[p['nome']] = hits[0] if hits else 0
        print(f"  {p['nome'][:40]:40s} {p['arq'][:28]:28s} " +
              (f"{hits[0]:#x} ({len(hits)} hits)" if hits else 'SEM HIT - padrao mudou'))
    return res, padrao_res, (exe, image_base, ts, secs)


def resolver_dados(exe, image_base, secs, res):
    # receitas para as sentinelas 'dado': xref nas funcoes ja resolvidas
    print('\n== DADOS GLOBAIS (xref) ==')
    byid = lambda i: res.get(i, {}).get('va', 0)

    # cvar por string: acha o literal na .rdata, quem da lea nele, e o lea do
    # objeto cvar do lado (padrao de registro: lea rcx,cvar / lea rdx,nome)
    def cvar_por_str(rotulo):
        lit = rotulo.encode() + b'\x00'
        i, end = sec_bounds(secs, image_base, '.rdata')
        if end is None:
            return 0, []
        j = exe.find(lit, i, end)
        if j < 0:
            return 0, []
        str_va = off2va(secs, image_base, j)
        refs = rip_refs(exe, secs, image_base, str_va)
        cands = set()
        for site in refs:
            site_off = va2off(secs, image_base, site)
            for k in range(site_off - 0x30, site_off + 0x30):
                if k < 0 or k + 7 > len(exe):
                    continue
                b = exe[k:k + 3]
                if b[0] == 0x48 and b[1] == 0x8d and (b[2] & 0xc7) == 0x05:
                    d = struct.unpack('<i', exe[k + 3:k + 7])[0]
                    va = off2va(secs, image_base, k)
                    alvo = va + 7 + d
                    if alvo and alvo != str_va:
                        cands.add(alvo)
        cands = sorted(cands)
        if len(cands) == 1:
            return cands[0], cands
        return 0, cands

    for sid, rotulo in ((25, 'g_trailer_cables_mode'), (26, 'g_trailer'), (257, 'g_traffic')):
        va, cands = cvar_por_str(rotulo)
        esperado = res.get(sid, {}).get('va', 0)
        perto = [c for c in cands if abs(c - esperado) <= 0x40]
        if perto:
            va = esperado  # candidato colado no esperado confirma o cadastro
        if va:
            res[sid] = {'va': va, 'status': 'movido' if va != res[sid]['va'] else 'ok', 'tipo': 'dado'}
            print(f'  [{sid}] cvar "{rotulo}" -> {va:#x}')
        elif cands:
            res[sid]['candidatos'] = cands
            print(f'  [{sid}] "{rotulo}" candidatos: ' + ', '.join(hex(c) for c in cands[:6]))

    # gerenciador de registros estacionados: a fabrica (251) referencia o mgr
    f = byid(251)
    if f:
        alvos = alvos_em_secao(secs, image_base, func_rip_targets(exe, secs, image_base, f), '.data', '.bss')
        res.setdefault(252, {}).update({'candidatos': alvos})
        print(f'  [252] mgr estacionados candidatos (via fabrica): ' +
              ', '.join(hex(a) for a in alvos[:8]))
        if len(alvos) == 1:
            res[252] = {'va': alvos[0], 'status': 'movido', 'tipo': 'dado'}

    # vtable da camera 2: array de qwords com slot31=set_target e slot32=update
    st, up = byid(240), byid(241)
    if st and up:
        i, end = sec_bounds(secs, image_base, '.rdata')
        j = exe.find(struct.pack('<Q', st), i, end) if end else -1
        vt = 0
        while j >= 0:
            base = j - 31 * 8
            if base >= i and exe[base + 32 * 8:base + 32 * 8 + 8] == struct.pack('<Q', up):
                vt = off2va(secs, image_base, base)
                break
            j = exe.find(struct.pack('<Q', st), j + 1, end)
        if vt:
            res[245] = {'va': vt, 'status': 'movido' if vt != res.get(245, {}).get('va') else 'ok',
                        'tipo': 'dado'}
            print(f'  [245] vtable camera2 -> {vt:#x}')

    # vtables de carreta: slot 99 == impl do desengate (009)
    dis = byid(9)
    vts = []
    if dis:
        i, end = sec_bounds(secs, image_base, '.rdata')
        needle = struct.pack('<Q', dis)
        j = exe.find(needle, i, end) if end else -1
        while j >= 0:
            base = j - 99 * 8
            if base >= i:
                v = off2va(secs, image_base, base)
                if v:
                    vts.append(v)
            j = exe.find(needle, j + 1, end)
        print(f'  [carreta-vtables] {len(vts)} classes com vfunc99 = {dis:#x}')
    return vts


# ============================== coleta ao vivo ==============================

TAM_OBJ = {'carreta': 0x1800, 'caminhao': 0x1800, 'ator': 0x400, 'camera': 0x800, 'sub': 0x400}


def snapshot(proc, addr, tam):
    return proc.read(addr, tam) or b''


def f32(b, o):
    if o + 4 > len(b):
        return None
    v = struct.unpack_from('<f', b, o)[0]
    return v if v == v and abs(v) < 1e30 else None


def u64b(b, o):
    return struct.unpack_from('<Q', b, o)[0] if o + 8 <= len(b) else 0


def ptr_ok(proc, v):
    return v is not None and 0x10000 <= v < 0x7FFFFFFFFFFF and proc.committed(v)


# predicados: (valor_antes, valor_depois, contexto) -> bool
def pred_ptr_sumiu(a, d, ctx):   return ptr_ok(ctx['proc'], a) and d == 0
def pred_ptr_nasceu(a, d, ctx):  return a == 0 and ptr_ok(ctx['proc'], d)
def pred_ptr_mudou(a, d, ctx):   return a != d and (ptr_ok(ctx['proc'], a) or ptr_ok(ctx['proc'], d))
def pred_byte_ligou(a, d, ctx):  return (a & 1) == 0 and (d & 1) == 1
def pred_byte_desl(a, d, ctx):   return (a & 1) == 1 and (d & 1) == 0
def pred_byte_mudou(a, d, ctx):  return a != d
def pred_float_subiu(a, d, ctx): return a is not None and d is not None and d > a + 0.01 and 0 <= d <= 10
def pred_float_caiu(a, d, ctx):  return a is not None and d is not None and d < a - 0.01 and 0 <= d <= 10
def pred_dword_era5(a, d, ctx):  return a == 5 and d != 5
def pred_dword_e5(a, d, ctx):    return a != 5 and d == 5
def pred_igual(ref_campo):
    def p(a, d, ctx): return d == ctx['obj'].get(ref_campo, -1)
    return p


PRED_TIPO = {'ptr': 'u64', 'byte': 'byte', 'float': 'f32', 'dword': 'dword'}

# roteiro guiado: cada passo pede uma acao e marca quais campos devem mudar e como
ROTEIRO = [
    {'id': 'base', 'titulo': 'BASELINE',
     'msg': 'Esteja no MUNDO, com UMA carreta engatada, parado e motor ligado.',
     'captura': []},
    {'id': 'freio_on', 'titulo': 'FREIO',
     'msg': 'Segure o pedal do freio por ~2s (depois pode soltar).',
     'captura': [('trailer_brake', 'carreta', 'float', pred_float_subiu),
                 ('trailer_service_brake', 'carreta', 'float', pred_float_subiu)],
     'confirmar_com': ('freio_off', 'inverte')},
    {'id': 'freio_off', 'titulo': 'FREIO (confirma)',
     'msg': 'Deixe o freio solto por ~2s.',
     'captura': [('trailer_brake', 'carreta', 'float', pred_float_caiu),
                 ('trailer_service_brake', 'carreta', 'float', pred_float_caiu)]},
    {'id': 'luz_on', 'titulo': 'LUZES',
     'msg': 'Ligue os farois por ~2s.',
     'captura': [('trailer_lamp_mask', 'carreta', 'byte', pred_byte_ligou)]},
    {'id': 'luz_off', 'titulo': 'LUZES (confirma)',
     'msg': 'Desligue os farois por ~2s.',
     'captura': [('trailer_lamp_mask', 'carreta', 'byte', pred_byte_desl)]},
    {'id': 'susp_up', 'titulo': 'SUSPENSAO',
     'msg': 'Suba a suspensao da carreta por ~2s.',
     'captura': [('trailer_suspension_height', 'carreta', 'float', pred_float_subiu)]},
    {'id': 'susp_dn', 'titulo': 'SUSPENSAO (confirma)',
     'msg': 'Desca a suspensao por ~2s.',
     'captura': [('trailer_suspension_height', 'carreta', 'float', pred_float_caiu)]},
    {'id': 'deseng', 'titulo': 'DESENGATE',
     'msg': 'Desengate a carreta (tecla do jogo) e espere ela assentar ~3s.',
     'captura': [('trailer_physics_joint', 'carreta', 'ptr', pred_ptr_sumiu),
                 ('game_actor_trailer', 'ator', 'ptr', pred_ptr_sumiu),
                 ('truck_coupling_state', 'caminhao', 'dword', pred_dword_era5),
                 ('truck_towed', 'caminhao', 'ptr', pred_ptr_sumiu),
                 ('trailer_lines_connected', 'carreta', 'byte', pred_byte_desl),
                 ('trailer_parked_state', 'carreta', 'ptr', pred_ptr_nasceu),
                 ('trailer_parked', 'carreta', 'byte', pred_byte_ligou),
                 ('trailer_brake_forced', 'carreta', 'byte', pred_byte_ligou)],
     'espera': 3},
    {'id': 'eng', 'titulo': 'ENGATE (confirma tudo)',
     'msg': 'Engate a carreta de novo (re ate encaixar).',
     'captura': [('trailer_physics_joint', 'carreta', 'ptr', pred_ptr_nasceu),
                 ('game_actor_trailer', 'ator', 'ptr', pred_ptr_nasceu),
                 ('truck_coupling_state', 'caminhao', 'dword', pred_dword_e5),
                 ('trailer_parked', 'carreta', 'byte', pred_byte_desl)]},
    {'id': 'eixo', 'titulo': 'EIXO LEVANTAVEL (opcional)',
     'msg': 'Levante o eixo da carreta (tecla de eixo) — ou ignore pra pular.',
     'captura': [('trailer_lift_controller', 'carreta', 'sub_ptr_muda', None)],
     'opcional': True},
    {'id': 'zoom', 'titulo': 'ZOOM CAMERA 2',
     'msg': 'Va para a camera 2 (externa) e role o zoom com a rodinha.',
     'captura': [('cam_zoom_target', 'camera', 'float', lambda a, d, c: a != d and d > 0),
                 ('cam_zoom_smooth', 'camera', 'float', lambda a, d, c: a != d and d > 0)]},
    {'id': 'ar', 'titulo': 'AR (opcional)',
     'msg': 'Freie/solte algumas vezes p/ baixar o ar e aguarde encher.',
     'captura': [('truck_air_fill', 'caminhao', 'float', lambda a, d, c: a != d and 0 < d < 1.5)],
     'opcional': True},
]


def diffs_obj(proc, antes, depois, tipo, pred, ctx, tam):
    # percorre o objeto e devolve offsets onde a transicao bate o predicado
    out = []
    step = {'u64': 8, 'dword': 4, 'f32': 4, 'byte': 1}[tipo]
    read = {'u64': u64b,
            'dword': lambda b, o: struct.unpack_from('<I', b, o)[0] if o + 4 <= len(b) else 0,
            'f32': f32,
            'byte': lambda b, o: b[o] if o < len(b) else 0}[tipo]
    for o in range(0, tam - 8, step):
        a, d = read(antes, o), read(depois, o)
        if a == d:
            continue
        try:
            if pred(a, d, ctx):
                out.append(o)
        except Exception:
            pass
    return out


def snap_objs(proc, objs):
    return {k: snapshot(proc, v, TAM_OBJ.get(k.split(':')[0], 0x400))
            for k, v in objs.items() if isinstance(v, int) and v}


def coleta_guiada(proc, objs, esk):
    print('\n== COLETA GUIADA ==')
    print('Vou pedir acoes no jogo. Faca a acao — eu detecto sozinho pela memoria.\n')
    ctx = {'proc': proc, 'obj': objs}
    alvo_campos = {}
    for passo in ROTEIRO:
        print(f"--- {passo['titulo']} ---")
        print('   ' + passo['msg'])
        antes = snap_objs(proc, objs)
        # sub-objetos da carreta (1 nivel): pra achar o controlador de eixo
        subs = {}
        if objs.get('carreta') and 'carreta' in antes:
            for o in range(0, TAM_OBJ['carreta'] - 8, 8):
                p = u64b(antes['carreta'], o)
                if ptr_ok(proc, p) and p not in objs.values():
                    subs[o] = (p, snapshot(proc, p, TAM_OBJ['sub']))
        # linha de ruido: tudo que muda sozinho em ~1.2s e' descartado
        tipos = {PRED_TIPO.get(c[2], 'u64') for c in passo['captura']}
        ruido = {}
        if tipos:
            i1, i2 = snap_objs(proc, objs), None
            time.sleep(1.2)
            i2 = snap_objs(proc, objs)
            for k in i1:
                if not i2.get(k):
                    continue
                for t in tipos:
                    ruido.setdefault((k, t), set()).update(
                        diffs_obj(proc, i1[k], i2[k], t, lambda a, d, c: a != d,
                                  ctx, len(i1[k])))
        # espera a acao aparecer na memoria (ate 180s), exigindo que fique
        t0, depois, subs_d, achou = time.time(), None, {}, False
        cands_ok = {}
        while time.time() - t0 < 180:
            time.sleep(0.5)
            depois = snap_objs(proc, objs)
            subs_d = {o: snapshot(proc, p, TAM_OBJ['sub']) for o, (p, _) in subs.items()}
            if not passo['captura']:
                achou = True
                break
            for campo, objnome, tipo, pred in passo['captura']:
                if tipo == 'sub_ptr_muda':
                    achou = any(subs_d.get(o) and subs_d[o] != sb for o, (_, sb) in subs.items())
                    if achou:
                        cands_ok.setdefault(campo, True)
                    continue
                if objnome not in antes or not antes[objnome]:
                    continue
                t = PRED_TIPO.get(tipo, 'u64')
                enc = [o for o in diffs_obj(proc, antes[objnome], depois[objnome],
                                            t, pred, ctx, len(antes[objnome]))
                       if o not in ruido.get((objnome, t), set())]
                if enc:
                    if campo in cands_ok:  # persistiu 2 leituras = acao de verdade
                        achou = True
                    else:
                        cands_ok[campo] = True
                if achou:
                    break
            if achou:
                break
        print('   acao detectada.' if achou else '   (tempo esgotado — seguindo)')
        for campo, objnome, tipo, pred in passo['captura']:
            if tipo == 'sub_ptr_muda':
                # acha qual campo-ponteiro da carreta aponta pro objeto que mudou
                for o, (p, sb) in subs.items():
                    sd = subs_d.get(o)
                    if sd and sd != sb:
                        alvo_campos.setdefault(campo, []).append((o, f'sub {p:#x} mudou'))
                continue
            if objnome not in antes or not antes[objnome]:
                continue
            enc = diffs_obj(proc, antes[objnome], depois[objnome],
                            PRED_TIPO.get(tipo, 'u64'), pred, ctx, len(antes[objnome]))
            alvo_campos.setdefault(campo, []).append((passo['id'], enc))
            print(f"   {campo}: {len(enc)} candidatos" +
                  (f" ({', '.join(hex(x) for x in enc[:6])})" if enc and len(enc) < 8 else ''))
    return alvo_campos


def apurar_campos(alvo_campos, esk):
    # cruza os candidatos dos passos: o offset certo aparece em todos os testes do campo
    print('\n== APURACAO DE CAMPOS ==')
    prev = {c['nome']: c['offset'] for c in esk['campos']}
    prev.update({c['nome']: c['offset'] for c in esk['campos_extra']})
    resultado = {}
    for campo, rodadas in alvo_campos.items():
        sets, diretos = [], []
        for rid, enc in rodadas:
            if isinstance(enc, list):
                sets.append(set(enc))
            elif isinstance(rid, int):
                diretos.append((rid, enc))  # teste sub_ptr_muda: offset direto
        if not sets and not diretos:
            continue
        if diretos:
            print(f'  {campo:34s} candidatos sub-objeto: ' +
                  ', '.join(f'{o:#x} ({info})' for o, info in diretos[:6]))
            if diretos:
                resultado[campo] = diretos[0][0]
            continue
        comum = set.intersection(*sets) if sets else set()
        esperado = prev.get(campo)
        if len(comum) == 1:
            off = next(iter(comum))
            marca = 'CONFIRMADO' if off == esperado else f'NOVO (era {esperado:#x})'
            resultado[campo] = off
            print(f'  {campo:34s} {off:#06x}  {marca}')
        elif esperado in comum:
            resultado[campo] = esperado
            print(f'  {campo:34s} {esperado:#06x}  PROVAVEL ({len(comum)} cand., inclui o esperado)')
        else:
            print(f'  {campo:34s} INDECISO  candidatos: ' +
                  ', '.join(hex(x) for x in sorted(comum)[:10]) +
                  (f'  (esperado {esperado:#x})' if esperado is not None else ''))
    return resultado


def descobrir_objetos(proc, exe, image_base, secs, res, trailer_vtables):
    print('\n== OBJETOS AO VIVO ==')
    objs = {}
    delta = proc.base - image_base  # VA do arquivo -> VA em memoria

    # base_ctrl: mesmo padrao do core.cpp (cheat repair carrega singleton + ator)
    lea_hits = scan_pattern(exe, secs, image_base, parse_pattern(
        '48 8b 3d ? ? ? ? 48 8b bf ? ? ? ? 48 8b 5f 18 48 8b 9b'))
    game_actor = None
    if lea_hits:
        site = lea_hits[0]
        off = va2off(secs, image_base, site)
        base_ctrl_ptr = site + struct.unpack('<i', exe[off + 3:off + 7])[0] + 7
        actor_off = struct.unpack('<i', exe[off + 10:off + 14])[0]
        bc = proc.u64(base_ctrl_ptr + delta)
        if bc:
            game_actor = proc.u64(bc + actor_off)
            print(f'  base_ctrl {base_ctrl_ptr + delta:#x}  ator {game_actor and hex(game_actor)}')
            objs['ator'] = game_actor
    else:
        print('  padrao base_ctrl nao achado — ator/caminhao ficam manuais')

    # carretas: varre heap por objetos cuja vptr esta no conjunto de vtables
    if trailer_vtables:
        vts_rt = {v + delta for v in trailer_vtables}
        achados = []
        for base, size in proc.regions():
            if proc.base <= base < proc.base + 0x4000000:
                continue
            data = proc.read(base, size)
            if not data:
                continue
            for vt in vts_rt:
                needle = struct.pack('<Q', vt)
                i = data.find(needle)
                while i >= 0:
                    achados.append(base + i)
                    i = data.find(needle, i + 1)
        achados = sorted(set(achados))
        print(f'  {len(achados)} objeto(s) classe-carreta no heap')
        # carreta0: preferir a que o ator referencia
        if game_actor:
            abuf = snapshot(proc, game_actor, TAM_OBJ['ator'])
            for a in achados:
                for o in range(0, len(abuf) - 8, 8):
                    if u64b(abuf, o) == a:
                        objs['carreta'] = a
                        print(f'  carreta0 {a:#x}  (referenciada pelo ator em +{o:#x})')
                        break
                if 'carreta' in objs:
                    break
        if 'carreta' not in objs and achados:
            objs['carreta'] = achados[0]
            print(f'  carreta0 {achados[0]:#x}  (1a do heap — confira)')

    # caminhao: campo do ator cujo objeto contem ponteiro pra carreta0
    if game_actor and objs.get('carreta'):
        abuf = snapshot(proc, game_actor, TAM_OBJ['ator'])
        for o in range(0, len(abuf) - 8, 8):
            cand = u64b(abuf, o)
            if not ptr_ok(proc, cand):
                continue
            tbuf = snapshot(proc, cand, TAM_OBJ['caminhao'])
            if not tbuf:
                continue
            for i in range(0, len(tbuf) - 8, 8):
                if u64b(tbuf, i) == objs['carreta']:
                    objs['caminhao'] = cand
                    print(f'  caminhao {cand:#x}  (ator+{o:#x}, rebocada em +{i:#x})')
                    break
            if 'caminhao' in objs:
                break

    # camera 2: objeto com a vtable resolvida; mgr e' quem guarda ponteiro pra ela
    cam_vt = res.get(245, {}).get('va')
    if cam_vt:
        vt_rt = cam_vt + delta
        cams = varrer_ptr(proc, vt_rt, excluir_img=(proc.base, proc.base + 0x4000000))
        cams = [c for c in cams if proc.u64(c) == vt_rt]
        print(f'  {len(cams)} objeto(s) camera2')
        if cams:
            # a chase camera tem ancora == carreta0 (ou nulo) — pega a 1a e valida depois
            objs['camera'] = cams[0]
            for c in cams:
                buf = snapshot(proc, c, TAM_OBJ['camera'])
                for o in range(0, len(buf) - 8, 8):
                    if u64b(buf, o) == objs.get('carreta'):
                        objs['camera'] = c
                        print(f'  camera {c:#x} (ancora em +{o:#x} -> carreta0)')
                        break
                else:
                    continue
                break
            else:
                print(f'  camera {cams[0]:#x} (sem ancora para carreta — confira)')
    return objs


# ============================== saida / aplicacao ==============================

def salvar_resultado(res, padrao_res, campos_res, objs, trailer_vtables, exe_path, ts):
    out = {
        'exe': exe_path, 'pe_timestamp': ts,
        'gerado_em': time.strftime('%Y-%m-%d %H:%M:%S'),
        'sentinelas': res, 'padroes': {k: hex(v) for k, v in padrao_res.items()},
        'campos': {k: hex(v) for k, v in campos_res.items()},
        'objetos': {k: hex(v) for k, v in objs.items() if isinstance(v, int)},
        'trailer_vtables': [hex(v) for v in trailer_vtables],
    }
    nome = os.path.join(PASTA, f'resultado_{ts:#x}.json')
    io.open(nome, 'w', encoding='utf-8').write(json.dumps(out, indent=2, ensure_ascii=False))
    print(f'\nresultado salvo em {nome}')
    return nome


def aplicar(resultado, esk):
    sent = {s['id']: s for s in esk['sentinelas']}
    src = io.open(SRC_SENT, encoding='utf-8').read()
    n = 0
    for sid, r in resultado['sentinelas'].items():
        s = sent.get(int(sid))
        if not s or r.get('status') != 'movido' or not r.get('va'):
            continue
        pat = re.compile(
            r'(//\s*' + str(sid) + r'\s*-[^\n]+\n\s*\{\s*0x[0-9A-Fa-f]+,\s*)0x[0-9A-Fa-f]+')
        src, cnt = pat.subn(r'\g<1>' + hex(r['va']), src, count=1)
        n += cnt
    io.open(SRC_SENT, 'w', encoding='utf-8', newline='').write(src)
    print(f'{n} enderecos reescritos em trailer_shared.hpp')

    off_src = io.open(SRC_OFFS, encoding='utf-8').read()
    m = 0
    for nome, hx in resultado.get('campos', {}).items():
        pat = re.compile(r'(constexpr uint32_t ' + nome + r'\s*=\s*)0x[0-9A-Fa-f]+')
        off_src, cnt = pat.subn(r'\g<1>' + hx, off_src, count=1)
        m += cnt
    io.open(SRC_OFFS, 'w', encoding='utf-8', newline='').write(off_src)
    print(f'{m} offsets reescritos em offsets.hpp')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--jogo', default='ets2', choices=list(JOGOS))
    ap.add_argument('--exe', default=None)
    ap.add_argument('--so-scan', action='store_true')
    ap.add_argument('--aplicar', nargs='?', const=True, default=False,
                    help='grava no codigo (opcional: caminho de um resultado_*.json)')
    a = ap.parse_args()
    exe_path = a.exe or JOGOS[a.jogo]['exe']

    if a.aplicar:
        resultado = a.aplicar if isinstance(a.aplicar, str) else None
        if resultado is None:
            rjsons = sorted(f for f in os.listdir(PASTA) if f.startswith('resultado_'))
            if not rjsons:
                print('nenhum resultado_*.json — rode a coleta antes')
                return 1
            resultado = os.path.join(PASTA, rjsons[-1])
        dados = json.loads(io.open(resultado, encoding='utf-8').read())
        aplicar(dados, extrair_esqueleto())
        return 0

    esk = extrair_esqueleto()
    print(f'esqueleto: {len(esk["sentinelas"])} sentinelas | '
          f'{len(esk["padroes"])} padroes | {len(esk["campos"]) + len(esk["campos_extra"])} campos')

    res, padrao_res, (exe, image_base, ts, secs) = resolver_estatico(exe_path, esk)
    trailer_vtables = resolver_dados(exe, image_base, secs, res)

    objs, campos_res = {}, {}
    if not a.so_scan:
        pid, real_exe = achar_pid(JOGOS[a.jogo]['proc'])
        if pid is None:
            print(f"\n{JOGOS[a.jogo]['proc']} nao esta aberto — pulando a parte ao vivo")
        else:
            print(f'\nanexado ao PID {pid}')
            proc = Proc(pid)
            objs = descobrir_objetos(proc, exe, image_base, secs, res, trailer_vtables)
            if objs.get('carreta'):
                alvos = coleta_guiada(proc, objs, esk)
                campos_res = apurar_campos(alvos, esk)
            else:
                print('\nsem carreta no mundo — engate uma e rode de novo')

    salvar_resultado(res, padrao_res, campos_res, objs, trailer_vtables, exe_path, ts)
    manuais = [sid for sid, r in res.items() if r.get('status') == 'manual']
    if manuais:
        print(f'\natencao: {len(manuais)} endereco(s) ficaram MANUAIS: {manuais}')
    print('\nRevise o resultado e rode:  python coletor.py --aplicar')
    return 0


if __name__ == '__main__':
    sys.exit(main())
