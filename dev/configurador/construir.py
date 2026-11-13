# -*- coding: utf-8 -*-
"""Genera es/DCS-Depth-of-Field-Configurador.html: dev/configurador/plantilla.html con el esquema (esquema.py) y los
LensDOF.cfg y LensDOF_perfiles.cfg del paquete (valores de partida). Uso: python3 dev/configurador/construir.py [--comprobar]
"""
import json
import os
import sys

AQUI = os.path.dirname(os.path.abspath(__file__))
RAIZ = os.path.normpath(os.path.join(AQUI, '..', '..'))
sys.path.insert(0, AQUI)
import esquema  # noqa: E402

LENS = os.path.join(RAIZ, 'es', 'DCS-Depth-of-Field', 'Scripts', 'LensDOF')
DEST = os.path.join(RAIZ, 'es', 'DCS-Depth-of-Field-Configurador.html')


def generar():
    esq = {'ajustes': [[s[0], s[1], s[2]] for s in esquema.AJUSTES],
           'perfiles': [[s[0], s[1]] for s in esquema.PERFILES],
           'perfilDef': esquema.PERFIL_DEF,
           'controles': [[g[0], g[1], [list(r) for r in g[2]]] for g in esquema.CONTROLES]}
    cfg = open(os.path.join(LENS, 'LensDOF.cfg'), encoding='ascii', newline='').read()
    perf = open(os.path.join(LENS, 'LensDOF_perfiles.cfg'), encoding='ascii', newline='').read()
    version = open(os.path.join(RAIZ, 'VERSION')).read().strip()
    html = open(os.path.join(AQUI, 'plantilla.html'), encoding='utf-8').read()
    for clave, valor in (('__ESQUEMA__', json.dumps(esq, ensure_ascii=False, separators=(',', ':'))),
                         ('__CFG__', json.dumps(cfg)), ('__PERFILES__', json.dumps(perf)), ('__VERSION__', version)):
        if clave not in html:
            sys.exit('ERROR: falta %s en plantilla.html' % clave)
        html = html.replace(clave, valor)
    return html.replace('\r\n', '\n').encode('utf-8')


def main():
    d = generar()
    if '--comprobar' in sys.argv:
        bien = os.path.isfile(DEST) and open(DEST, 'rb').read() == d
        print(('  ok  ' if bien else 'NO AL DIA ') + os.path.relpath(DEST, RAIZ) + ('' if bien else ' (ejecuta dev/configurador/construir.py)'))
        return 0 if bien else 1
    open(DEST, 'wb').write(d)
    print('generado: %s (%d KB)' % (os.path.relpath(DEST, RAIZ), len(d) // 1024))
    return 0


if __name__ == '__main__':
    sys.exit(main())
