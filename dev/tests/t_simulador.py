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
    img, coc = B.render(col, dist, L, 40.0, k, maxR=0.035 * W, samples=32, lights=0.0)   # sin el realce de las luces: la luz se conserva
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

# primer plano y fondo por separado (como el video del usuario: FOV 3 grados, piernas a 26,5 m, personas a 207 m)
col, dist = B.escena_cerca(320, 180)
H, W = dist.shape
L = B.params(P['Moderno'], 2.0)
img, coc = B.render(col, dist, L, 207.0, B.lente_k(W, 207.0, fov_deg=3.0, fnum=2.0), maxR=0.05 * W, samples=32)
ok(np.isfinite(img).all(), 'escena cercana: sin NaN')
leg = dist == 26.5
y = 20                                            # fila con cielo a los dos lados de la primera pierna
xs_ = np.nonzero(leg[y])[0]
x0 = xs_.min()
cielo = img[y, x0 - 30:x0 - 22, 1].mean()
borde = img[y, x0 - 5:x0 - 1, 1].mean()
ok(borde < 0.72 * cielo, 'primer plano: la pierna desenfocada se extiende sobre el cielo (%.2f frente a %.2f)' % (borde, cielo))
dentro = img[y, x0 + 1:x0 + 4, 1].mean()
ok(dentro > col[y, x0 + 2, 1] + 0.6, 'primer plano: por dentro del borde se ve el cielo de detras (%.2f)' % dentro)
per = (dist == 207.0) & ~np.roll(leg, 12, 1) & ~np.roll(leg, -12, 1) & ~leg
per &= np.roll(per, 2, 0) & np.roll(per, -2, 0) & np.roll(per, 2, 1) & np.roll(per, -2, 1)
d = np.abs(img[per] - col[per]).max()
ok(d < 0.05, 'las personas enfocadas no cambian (dif. %.3f)' % d)
# sin halo: el cielo junto a una persona enfocada no toma su color (azul oscuro)
cx = int(W * (0.12 + 6 * 0.12))
ok(abs(img[100, cx + 7, 0] - img[100, cx + 20, 0]) < 0.05, 'sin halo junto a lo enfocado (%.2f frente a %.2f)'
   % (img[100, cx + 7, 0], img[100, cx + 20, 0]))

# mas bokeh en las luces: los discos de las luces pequenas desenfocadas brillan mas; lo enfocado no cambia
col, dist = B.escena_discos(320, 180)
H, W = dist.shape
L = B.params(P['Moderno'], 0)
kk = B.lente_k(W, 20.0, fov_deg=10.0, fnum=L['f'], strength=4.0)
i0, coc = B.render(col, dist, L, 20.0, kk, maxR=0.06 * W, samples=32, lights=0.0)
i1, _ = B.render(col, dist, L, 20.0, kk, maxR=0.06 * W, samples=32, lights=1.0)
des = np.abs(coc) > 4
r = B.lum(i1)[des].max() / max(B.lum(i0)[des].max(), 1e-6)
ok(r > 1.3, 'mas bokeh en las luces: los discos brillan mas (x%.2f)' % r)
enf = np.abs(coc) < 0.3
ok(not enf.any() or np.abs(i1[enf] - i0[enf]).max() < 1e-6, 'mas bokeh en las luces: lo enfocado no cambia')

# el simulador sigue al hlsl
hlsl = open(os.path.join(B.LENS, 'lensdof.hlsl')).read()
for frag in ('float2 e = float2(dir.x * lSqueeze, dir.y);', 'float m = th - seg * floor(th / seg) - seg * 0.5;',
             'float2 c2 = -sp * lCatEye;', 'rad / 24.0)), n0, min(256, 3 * n0))', 'rad * 1.7724539 / sqrt((float)n)',
             '(float)nf / (3.14159265 * c0 * c0 * max(c0 * c0, 0.25))', 'float ce = min(max(cqs, 0.0), c0);',
             'smooth01(0.6, 1.0, r / max(R, 1.0e-3)) * 2.0', 'saturate(log2(1.0 + lumOf(c)) - 1.0)',
             'nA += cov.g * rn * rn / ((float)nn * max(cq * cq, 0.25));', 'log2(max(rn, 1.0))', 'saturate(B.a * 4.0)',
             'float wb = 1.0 - smooth01(0.25, 1.0, -s);', 'float gap = length(float2(max(abs(dx) - 1, 0), max(abs(dy) - 1, 0)))',
             '(1.0 - saturate(t))', 'float g = saturate((l / max(ring, 1.0e-4) - 3.0) / 6.0) * saturate(log2(1.0 + l / max(stateAt(2).w, 1.0e-4)) - 1.0);',
             'c.rgb *= 1.0 + lLights * 3.0 * g;'):
    ok(frag in hlsl, 'hlsl: ' + frag)
src = open(os.path.join(AQUI, '..', 'native', 'lensdof.c')).read()
for frag in ('clampf(1.0f - st / 2.5f, 0.0f, 1.0f)', 'clampf(1.0f - st / 3.0f, 0.0f, 1.0f)',
             'clampf(1.0f - st / 1.5f, 0.0f, 1.0f)', '1.0f - 0.25f * (st > 3 ? 3 : st)'):
    ok(frag in src, 'lensdof.c: ' + frag)

print('%d fallos' % len(fallos))
sys.exit(1 if fallos else 0)
