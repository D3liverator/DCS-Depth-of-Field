# -*- coding: utf-8 -*-
"""Genera la fuente del aviso en pantalla (OSD) de lensdof.hlsl: mapa de bits de 8x16 de los caracteres ASCII 32-126,
sacado de DejaVu Sans Mono Bold (fuente libre). Cada caracter es un uint4: 16 filas de 8 bits (bit 0 = columna izquierda),
4 filas por componente. Reescribe el bloque entre '// FUENTE-INICIO' y '// FUENTE-FIN' del hlsl.
Uso: python3 dev/native/fuente.py [--comprobar]"""
import os
import sys

AQUI = os.path.dirname(os.path.abspath(__file__))
HLSL = os.path.join(AQUI, '..', '..', 'es', 'DCS-Depth-of-Field', 'Scripts', 'LensDOF', 'lensdof.hlsl')
TTF = '/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf'


def bloque():
    from PIL import Image, ImageDraw, ImageFont
    f = ImageFont.truetype(TTF, 13)
    out = []
    for code in range(32, 127):
        im = Image.new('L', (8, 16), 0)
        ImageDraw.Draw(im).text((0, -1), chr(code), font=f, fill=255)
        px = im.load()
        rows = [sum(1 << x for x in range(8) if px[x, y] > 110) for y in range(16)]
        w = [sum(rows[k * 4 + j] << (8 * j) for j in range(4)) for k in range(4)]
        out.append('uint4(0x%08x, 0x%08x, 0x%08x, 0x%08x)' % tuple(w))
    lines = ['// FUENTE-INICIO (generado por dev/native/fuente.py: no editar a mano)',
             '// mapa de bits 8x16 de DejaVu Sans Mono Bold, caracteres 32-126; 4 filas de 8 bits por componente',
             'static const uint4 FONT[95] = {']
    for i in range(0, 95, 3):
        lines.append('\t' + ', '.join(out[i:i + 3]) + (',' if i + 3 < 95 else ''))
    lines += ['};', '// FUENTE-FIN']
    return '\r\n'.join(lines)


def main():
    s = open(HLSL, newline='').read()
    a, b = s.index('// FUENTE-INICIO'), s.index('// FUENTE-FIN') + len('// FUENTE-FIN')
    try:
        import PIL  # noqa: F401
    except ImportError:
        print('aviso: falta Pillow; no se comprueba la fuente')
        return 0
    if not os.path.isfile(TTF):
        print('aviso: falta %s; no se regenera la fuente' % TTF)
        return 0
    nuevo = s[:a] + bloque() + s[b:]
    if '--comprobar' in sys.argv:
        if nuevo != s:
            print('la fuente del hlsl no esta al dia (python3 dev/native/fuente.py)')
            return 1
        print('fuente al dia')
        return 0
    open(HLSL, 'w', newline='').write(nuevo)
    print('fuente escrita en lensdof.hlsl')
    return 0


if __name__ == '__main__':
    sys.exit(main())
