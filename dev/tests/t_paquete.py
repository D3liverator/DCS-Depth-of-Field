# -*- coding: utf-8 -*-
"""Pruebas del paquete: la DLL (PE x64, exporta luaopen_lensdof, compilada con las fuentes actuales), codificaciones
(ASCII y CRLF), ajustes de LensDOF.cfg que la DLL entiende y shaders (glslang, si esta instalado)."""
import os
import re
import struct
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
MOD = os.path.join(ROOT, 'es', 'DCS-Depth-of-Field', 'Scripts')
NAT = os.path.join(ROOT, 'dev', 'native')
fallos = []


def ok(cond, msg):
    print(('  ok  ' if cond else 'FALLO ') + msg)
    if not cond:
        fallos.append(msg)


def exports(path):
    """Nombres exportados de una DLL PE32+ (lectura minima de la tabla de exportaciones)."""
    d = open(path, 'rb').read()
    pe = struct.unpack_from('<I', d, 0x3C)[0]
    assert d[pe:pe + 4] == b'PE\0\0'
    machine, nsec = struct.unpack_from('<HH', d, pe + 4)
    optsz = struct.unpack_from('<H', d, pe + 20)[0]
    opt = pe + 24
    magic = struct.unpack_from('<H', d, opt)[0]
    rva, _ = struct.unpack_from('<II', d, opt + (112 if magic == 0x20B else 96))
    secs = [struct.unpack_from('<8sIIII', d, opt + optsz + 40 * i) for i in range(nsec)]

    def off(r):
        for _, vsz, va, rsz, raw in secs:
            if va <= r < va + max(vsz, rsz):
                return r - va + raw
        raise ValueError(r)
    e = off(rva)
    n, names = struct.unpack_from('<I', d, e + 24)[0], struct.unpack_from('<I', d, e + 32)[0]
    out = []
    for i in range(n):
        p = off(struct.unpack_from('<I', d, off(names) + 4 * i)[0])
        out.append(d[p:d.index(b'\0', p)].decode())
    return machine, magic, out


dll = os.path.join(MOD, 'LensDOF', 'lensdof.dll')
machine, magic, ex = exports(dll)
ok(machine == 0x8664 and magic == 0x20B, 'lensdof.dll es PE32+ x64')
ok('luaopen_lensdof' in ex, 'lensdof.dll exporta luaopen_lensdof (%s)' % ', '.join(ex))
imp = open(dll, 'rb').read()
for bad in (b'libgcc_s', b'libwinpthread', b'MSVCR1', b'VCRUNTIME'):
    ok(bad not in imp, 'sin dependencia de %s' % bad.decode())

sello = subprocess.check_output([sys.executable, os.path.join(NAT, 'sello.py')]).decode().strip()
guardado = open(os.path.join(NAT, 'lensdof.dll.sello')).read().strip()
ok(sello == guardado, 'lensdof.dll compilada con las fuentes actuales (si no: sh dev/native/build.sh)')

ver = open(os.path.join(ROOT, 'VERSION')).read().strip()
ok(('LENSDOF_VERSION "%s"' % ver) in open(os.path.join(NAT, 'lensdof.c')).read(), 'version de la DLL = VERSION')
ok(ver.encode() in open(dll, 'rb').read(), 'la DLL compilada lleva la version %s' % ver)

for rel in ('Hooks/LensDOF-hook.lua', 'LensDOF/lensdof.hlsl', 'LensDOF/LensDOF.cfg', 'LensDOF/LensDOF_perfiles.cfg'):
    b = open(os.path.join(MOD, rel), 'rb').read()
    try:
        b.decode('ascii')
        ok(True, rel + ' en ASCII')
    except UnicodeDecodeError:
        ok(False, rel + ' en ASCII')
    ok(b'\n' not in b.replace(b'\r\n', b''), rel + ' con CRLF')

# ajustes: cada clave de LensDOF.cfg la entiende la DLL y viceversa
src = open(os.path.join(NAT, 'lensdof.c')).read()
claves_c = set(re.findall(r'!strcmp\(key, "(\w+)"\)\) c\.', src)) | {'profile'}
cfg = open(os.path.join(MOD, 'LensDOF', 'LensDOF.cfg')).read()
claves_cfg = set(re.findall(r'^(\w+)\s*=', cfg, re.M))
ok(claves_cfg <= claves_c, 'claves de LensDOF.cfg conocidas por la DLL (%s)' % sorted(claves_cfg - claves_c))
ok(claves_c <= claves_cfg, 'todas las claves de la DLL estan en LensDOF.cfg (%s)' % sorted(claves_c - claves_cfg))
ok(re.search(r'^debug\s*=\s*0\b', cfg, re.M) is not None, 'depuracion apagada en el paquete')

# perfiles: claves conocidas, nombres unicos y el perfil de LensDOF.cfg existe
prof = open(os.path.join(MOD, 'LensDOF', 'LensDOF_perfiles.cfg')).read()
pf = re.sub(r'[;#].*', '', prof)
secciones = re.findall(r'^\s*\[([^\]]+)\]', pf, re.M)
claves_prof_c = set(re.findall(r'!strcmp\(key, "(\w+)"\)\) cur->', src))
claves_prof = set(re.findall(r'^\s*(\w+)\s*=', pf, re.M))
ok(len(secciones) >= 5 and len(secciones) == len(set(s.lower() for s in secciones)), 'perfiles con nombres unicos: %s' % secciones)
ok(claves_prof <= claves_prof_c, 'claves de los perfiles conocidas por la DLL (%s)' % sorted(claves_prof - claves_prof_c))
m = re.search(r'^profile\s*=\s*([^;\r\n]*?)\s*(;|$)', cfg, re.M)
ok(m is not None and m.group(1).lower() in [x.lower() for x in secciones], 'el perfil de LensDOF.cfg existe (%s)' % (m and m.group(1)))
for n in ('Moderno', 'Helios 44-2', 'Biotar 75', 'Trioplan 100', 'Anamorfico', 'Pentacon 135', 'Supertele 600',
          'Catadioptrico 500', 'Dream Lens 50'):
    ok(n in secciones, 'perfil ' + n)

# shaders: puntos de entrada que la DLL compila = los del hlsl
hlsl = open(os.path.join(MOD, 'LensDOF', 'lensdof.hlsl')).read()
for ent in sorted(set(re.findall(r'"((?:CS|VS|PS)_\w+)"', src))):
    ok(re.search(r'\b' + ent + r'\s*\(', hlsl) is not None, 'el hlsl tiene ' + ent)
r = subprocess.run(['sh', os.path.join(NAT, 'check_hlsl.sh')], capture_output=True, text=True)
ok(r.returncode == 0, 'shaders con glslang: ' + (r.stdout + r.stderr).strip().splitlines()[-1] if (r.stdout + r.stderr).strip() else '')

print('%d fallos' % len(fallos))
sys.exit(1 if fallos else 0)
