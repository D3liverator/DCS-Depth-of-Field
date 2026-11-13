# -*- coding: utf-8 -*-
"""Comprueba que un zip es un Mod-Archive valido de OvGME (mismas reglas que en DCS-Smoke-Mod).

- Hay una carpeta contenedora con el mismo nombre que el zip (sin .zip), con entrada de directorio propia.
- En la raiz del zip solo hay esa carpeta y README.txt, VERSION.txt, LEEME.md y el configurador.
- README.txt (descripcion) es ASCII puro con CRLF y su primera linea lleva la version.
- VERSION.txt es solo numeros separados por puntos (hasta tres) y coincide con la version esperada.
- La carpeta es un espejo de Saved Games\\DCS: solo Scripts/ (Hooks/LensDOF-hook.lua y LensDOF/ con dll, hlsl y cfg).
Uso: python3 dev/ovgme.py dist/DCS-Depth-of-Field.zip [version]
"""
import os
import re
import sys
import zipfile

fallos = []


def ok(cond, msg):
    print(('  ok  ' if cond else 'FALLO ') + msg)
    if not cond:
        fallos.append(msg)


ruta = sys.argv[1]
version = sys.argv[2] if len(sys.argv) > 2 else None
nombre = os.path.splitext(os.path.basename(ruta))[0]
z = zipfile.ZipFile(ruta)
nombres = z.namelist()

ok((nombre + '/') in nombres, 'carpeta contenedora "%s/" con entrada de directorio (= nombre del zip)' % nombre)
raiz = sorted({n.split('/')[0] + ('/' if '/' in n else '') for n in nombres})
ok(raiz == sorted(['LEEME.md', 'README.txt', 'VERSION.txt', 'DCS-Depth-of-Field-Configurador.html', nombre + '/']), 'raiz del zip: %s' % raiz)

try:
    r = z.read('README.txt')
    r.decode('ascii')
    ok(True, 'README.txt solo ASCII')
    ok(b'\n' not in r.replace(b'\r\n', b''), 'README.txt con CRLF')
    if version:
        ok(r.split(b'\r\n')[0].startswith(('DCS-Depth-of-Field v' + version).encode()), 'README.txt empieza por la version')
except (KeyError, UnicodeDecodeError) as e:
    ok(False, 'README.txt solo ASCII (%s)' % e)

v = z.read('VERSION.txt').decode('ascii', 'replace') if 'VERSION.txt' in nombres else ''
ok(re.fullmatch(r'\d+(\.\d+){0,2}', v) is not None, 'VERSION.txt con formato de OvGME: "%s"' % v)
if version:
    ok(v == version, 'VERSION.txt = %s' % version)

dentro = sorted(n[len(nombre) + 1:] for n in nombres if n.startswith(nombre + '/') and not n.endswith('/'))
ok(dentro and all(n.startswith('Scripts/') for n in dentro), 'el contenedor solo lleva Scripts/ (%d archivos)' % len(dentro))
for f in ('Scripts/Hooks/LensDOF-hook.lua', 'Scripts/LensDOF/lensdof.dll', 'Scripts/LensDOF/lensdof.hlsl',
          'Scripts/LensDOF/LensDOF.cfg', 'Scripts/LensDOF/LensDOF_perfiles.cfg'):
    ok(f in dentro, 'lleva ' + f)
ok(not any(n.split('/')[-1].endswith(('.md', '.txt', '.gitkeep')) for n in dentro), 'sin LEEME, README ni .gitkeep en el contenedor')
hooks = [n for n in dentro if n.startswith('Scripts/Hooks/')]
ok(hooks == ['Scripts/Hooks/LensDOF-hook.lua'], 'Scripts/Hooks solo lleva el hook (DCS ejecuta todo .lua de esa carpeta)')

print('%d fallos' % len(fallos))
sys.exit(1 if fallos else 0)
