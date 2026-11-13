# -*- coding: utf-8 -*-
"""Notas de una Release: la seccion "## vX.Y.Z" de CHANGELOG.md, con los parrafos y los puntos de lista en una sola linea.

En el CHANGELOG las lineas van cortadas a 120 columnas; GitHub muestra cada salto de linea de las notas de una Release, asi
que sin juntarlas el texto saldria cortado a mitad de frase. Los bloques de codigo y las tablas se dejan como estan.

Uso: python3 dev/notas_release.py 0.3.0 [CHANGELOG.md] > notas.md   (acepta tambien v0.3.0)
"""
import re
import sys


def seccion(texto, version):
    v = version[1:] if version.startswith('v') else version
    lineas, dentro = [], False
    for ln in texto.splitlines():
        if ln.strip() == '## v' + v:
            dentro = True
            continue
        if dentro and ln.startswith('## '):
            break
        if dentro:
            lineas.append(ln)
    if not dentro:
        raise SystemExit('CHANGELOG.md no tiene la seccion "## v%s"' % v)
    while lineas and not lineas[0].strip():
        lineas.pop(0)
    while lineas and not lineas[-1].strip():
        lineas.pop()
    return lineas


def juntar(lineas):
    """Une las lineas de continuacion con la anterior (parrafos y puntos de lista)."""
    out, codigo = [], False
    for ln in lineas:
        s = ln.strip()
        if s.startswith('```'):
            codigo = not codigo
            out.append(ln)
            continue
        if codigo:
            out.append(ln)
            continue
        nuevo = (not s or not out or not out[-1].strip() or out[-1].lstrip().startswith(('|', '```', '#')) or
                 re.match(r'^(\s*)([-*+]|\d+\.)\s', ln) or s.startswith(('|', '#', '>')))
        if nuevo:
            out.append(ln.rstrip())
        else:
            out[-1] = out[-1].rstrip() + ' ' + s
    return out


def notas(texto, version):
    cuerpo = '\n'.join(juntar(seccion(texto, version)))
    return cuerpo + '\n\n---\nInstalación: descomprime el zip y sigue el LEEME.\n'


if __name__ == '__main__':
    if len(sys.argv) < 2:
        raise SystemExit('uso: notas_release.py <version> [CHANGELOG.md]')
    ruta = sys.argv[2] if len(sys.argv) > 2 else 'CHANGELOG.md'
    with open(ruta, encoding='utf-8') as f:
        sys.stdout.write(notas(f.read(), sys.argv[1]))
