# -*- coding: utf-8 -*-
"""Perfiles de lente con el simulador de los shaders (dev/simulador/bokeh.py): sin NaN, la luz se conserva, lo enfocado
no se toca, los discos tienen la forma del perfil y el simulador sigue al hlsl (mismas funciones y constantes)."""
import math
import os
import re
import sys

import numpy as np

AQUI = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(AQUI, '..', 'simulador'))
import bokeh as B  # noqa: E402

fallos = []


def ok(cond, msg):
    print(('  ok  ' if cond else 'FALLO ') + msg)
    if not cond:
        fallos.append(msg)


P = B.perfiles()
ok(len(P) >= 6, 'perfiles leidos: %s' % ', '.join(P))

# escena: avion enfocado delante de un fondo con luces
col, dist = B.escena(320, 180)
H, W = dist.shape
for name, p in P.items():
    L = B.params(p, 0)
    k = B.lente_k(W, 40.0, fov_deg=10.0, fnum=L['f'], strength=2.5)
    img, coc = B.render(col, dist, L, 40.0, k, maxR=0.035 * W, samples=32)
    ok(np.isfinite(img).all(), '%s: sin NaN ni infinitos' % name)
    foc = (dist == 40.0)
    inner = foc & np.roll(foc, 3, 0) & np.roll(foc, -3, 0) & np.roll(foc, 3, 1) & np.roll(foc, -3, 1)
    d = np.abs(img[inner] - col[inner]).max()
    ok(d < 0.02 + (0.4 if L['glow'] > 0 else 0), '%s: lo enfocado queda casi igual (dif. %.3f)' % (name, d))
    bg = dist == 3000.0
    r = img[bg].mean() / col[bg].mean()
    ok(0.8 < r < 1.35, '%s: la luz del fondo se conserva (%.2f)' % (name, r))

# discos: forma
col, dist = B.escena_discos(320, 180)
H, W = dist.shape


def disco(name, fnum=0, gx=2, gy=1):
    L = B.params(P[name], fnum)
    img, _ = B.render(col, dist, L, 20.0, B.lente_k(W, 20.0, fov_deg=10.0, fnum=L['f'], strength=4.0), maxR=0.06 * W,
                      samples=64)
    x, y = int((gx + 0.5) * W / 5), int((gy + 0.5) * H / 3)
    a = img[..., 1] - 0.02
    win = a[y - 22:y + 23, x - 22:x + 23]
    return win > win.max() * 0.35


m = disco('Anamorfico')
ys, xs = np.nonzero(m)
ok((ys.max() - ys.min()) > 1.4 * (xs.max() - xs.min()), 'Anamorfico: disco ovalado en vertical (%dx%d)'
   % (xs.max() - xs.min(), ys.max() - ys.min()))
m = disco('Moderno')
ys, xs = np.nonzero(m)
ok(abs((ys.max() - ys.min()) - (xs.max() - xs.min())) <= 2, 'Moderno: disco redondo en el centro')
m1 = disco('Helios 44-2', gx=2, gy=1)
m2 = disco('Helios 44-2', gx=0, gy=0)
ok(m2.sum() < 0.85 * m1.sum(), 'Helios 44-2: ojo de gato en la esquina (%d px frente a %d)' % (m2.sum(), m1.sum()))

# Hexagonal: 6 lados (la distancia del borde al centro oscila 6 veces alrededor del disco)
m = disco('Hexagonal')
cy, cx = [v.mean() for v in np.nonzero(m)]
ang = np.linspace(0, 2 * math.pi, 360, endpoint=False)
rad = []
for a in ang:
    r = 0
    while True:
        yy, xx = int(round(cy + math.sin(a) * r)), int(round(cx + math.cos(a) * r))
        if not (0 <= yy < m.shape[0] and 0 <= xx < m.shape[1]) or not m[yy, xx]:
            break
        r += 0.25
    rad.append(r)
spec = np.abs(np.fft.rfft(np.array(rad) - np.mean(rad)))
ok(int(np.argmax(spec[1:20])) + 1 == 6, 'Hexagonal: 6 lados (armonico %d)' % (int(np.argmax(spec[1:20])) + 1))

# al cerrar el diafragma el caracter se suaviza
a, b = B.params(P['Helios 44-2'], 0), B.params(P['Helios 44-2'], 8)
ok(b['cat'] < a['cat'] and b['glow'] < a['glow'] and b['round'] <= a['round'], 'Helios 44-2: menos caracter a f/8')
ok(B.params(P['Trioplan 100'], 1.4)['f'] == 2.8, 'el numero f no baja de la apertura maxima del perfil')

# el simulador sigue al hlsl
hlsl = open(os.path.join(B.LENS, 'lensdof.hlsl')).read()
for frag in ('float2 e = float2(dir.x * lSqueeze, dir.y);', 'float m = th - seg * floor(th / seg) - seg * 0.5;',
             'float2 c2 = -sp * lCatEye;', '* 1.8 / sqrt((float)n), 3.0) * 0.5', '(float)n / (3.14159265 * rk * rk)',
             'smoothstep(0.6, 1.0, rn) * 2.0', 'saturate(log2(1.0 + lumOf(c)) - 1.0)', '(1.0 - saturate(t))'):
    ok(frag in hlsl, 'hlsl: ' + frag)
src = open(os.path.join(AQUI, '..', 'native', 'lensdof.c')).read()
for frag in ('clampf(1.0f - st / 2.5f, 0.0f, 1.0f)', 'clampf(1.0f - st / 3.0f, 0.0f, 1.0f)',
             'clampf(1.0f - st / 1.5f, 0.0f, 1.0f)', '1.0f - 0.25f * (st > 3 ? 3 : st)'):
    ok(frag in src, 'lensdof.c: ' + frag)

print('%d fallos' % len(fallos))
sys.exit(1 if fallos else 0)
