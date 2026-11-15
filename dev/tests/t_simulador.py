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
ok(len(P) >= 9, 'perfiles leidos: %s' % ', '.join(P))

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


def disco(name, fnum=0, gx=2, gy=1, strength=4.0, half=22):
    L = B.params(P[name] if isinstance(name, str) else name, fnum)
    img, _ = B.render(col, dist, L, 20.0, B.lente_k(W, 20.0, fov_deg=10.0, fnum=L['f'], strength=strength), maxR=0.06 * W,
                      samples=64)
    x, y = int((gx + 0.5) * W / 5), int((gy + 0.5) * H / 3)
    a = img[..., 1] - 0.02
    win = a[y - half:y + half + 1, x - half:x + half + 1]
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
m = disco(dict(B.DEF, fopen=2.8, blades=6, rotation=15, roundness=0, open_round=0))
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

# remolino: en el borde de la imagen el disco del Biotar queda alargado en la direccion tangencial (a la izquierda del
# centro, en vertical) y mas estrecho que el del Helios
def ejes(name, gx, gy):
    m = disco(name, gx=gx, gy=gy)
    ys, xs = np.nonzero(m)
    return (xs.max() - xs.min() + 1), (ys.max() - ys.min() + 1)


wb, hb = ejes('Biotar 75', 0, 1)
wh, hh = ejes('Helios 44-2', 0, 1)
ok(hb > 1.5 * wb, 'Biotar 75: remolino, disco alargado en tangencial en el borde (%dx%d)' % (wb, hb))
ok(wb / hb < wh / hh, 'Biotar 75: mas remolino que el Helios 44-2 (%.2f frente a %.2f)' % (wb / hb, wh / hh))
wc, hc = ejes('Biotar 75', 2, 1)
ok(abs(wc - hc) <= 3, 'Biotar 75: en el centro el disco es redondo (%dx%d)' % (wc, hc))

# reparto de la luz: el Trioplan tiene un aro fino en el borde; delante del enfoque, centro brillante y borde blando
T = B.params(P['Trioplan 100'], 0)
x = np.linspace(0, 1, 201)
w = B.discW(x, T['rimB'], T['coreB'], T['rimW'])
ok(w[-1] > 2.0 * w[150] and w[185] < 1.15 * w[150], 'Trioplan 100: aro fino y brillante en el borde (%.2f, %.2f, %.2f)' % (w[150], w[185], w[-1]))
ok(w[0] > w[150], 'Trioplan 100: el centro algo mas claro que la zona media')
wf = B.discW(x, T['rimF'], T['coreF'], T['rimW'])
ok(wf[0] > 1.5 * wf[-1], 'Trioplan 100: delante del enfoque, centro brillante y borde blando (%.2f, %.2f)' % (wf[0], wf[-1]))
ok(B.caScale(T, True)[0] > 1 > B.caScale(T, True)[2] and B.caScale(B.params(P['Helios 44-2'], 0), True)[1] > 1,
   'color del borde: calido en el Trioplan (ca < 0), verde en el Helios (ca > 0)')

# catadioptrico: discos en rosquilla (centro oscuro) y diafragma fijo
m = disco('Kase Reflex 200', strength=12.0, half=26)
cy, cx = [int(round(v.mean())) for v in np.nonzero(m)]
ok(not m[cy - 2:cy + 3, cx - 2:cx + 3].any() and m.sum() > 100, 'Kase Reflex 200: disco en rosquilla (centro oscuro, %d px)' % m.sum())
ok(B.params(P['Kase Reflex 200'], 11)['f'] == P['Kase Reflex 200']['fopen'], 'Kase Reflex 200: diafragma fijo')
ok(B.params(P['Dream Lens 50'], 0)['f'] == 0.95 and B.params(P['Supertele 600'], 0)['f'] == 4.0, 'aperturas del Dream Lens y del Supertele')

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
ok(dentro > col[y, x0 + 2, 1] + 0.4, 'primer plano: por dentro del borde se ve el cielo de detras (%.2f)' % dentro)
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
             'float2 c2 = -sp * lCatEye;', 'if (rn >= NEAR_LOW && s <= -NEAR_LOW && ((id.x | id.y) & 1) != 0) {', 'if (N.a > -0.5) { accN += N * w; wN += w; }', '#define NEAR_LOW 12.0', 'acc += b * b + rg * (e * (e * e - b * b) - 0.66666667 * (e * e * e - b * b * b));', 'float sn = max(nearArea(rn, sp), 0.05);', 'return min(t, 1.0);', '* ringK(-dir, sp), lRimBack * wsc', 'rad / 10.0)), nmin, min(256, 4 * n0))', 'int nmin = min(n0, 8 + (int)(4.7123890 * rad * rad));', 'rad / 24.0)), nmin, min(256, 3 * n0))', 'int nf = samplesFar(c0);', 'rad * 1.7724539 / sqrt((float)n)',
             '(float)nf / (3.14159265 * c0 * c0 * max(c0 * c0, 0.25))', 'float ce = min(max(cqs, 0.0), c0);',
             'float m = 1.0 - lSwirl * smooth01(0.08, 0.5, rho);', 'float dt = dir.x * u.y - dir.y * u.x;',
             'float w = (rim >= 0.0) ? 1.0 + rim * 2.0 * e : 1.0 + rim * smooth01(1.0 - max(wd, 0.5), 1.0, x);',
             'return max(w + core * (1.0 - x * x), 0.02) * hole;', 'lerp(0.02, 1.0, smooth01(lObstruct - 0.06, lObstruct + 0.06, x))',
             'w0 *= lerp(1.0, 0.02, saturate(c0 - 0.5));', 'float3 v = (lCA >= 0.0) ? float3(-1.0, 1.0, -1.0) : float3(1.0, 0.25, -1.0);',
             'float wdg = max(lRimWidth, 1.7724539 / sqrt((float)nf));', 'saturate(log2(1.0 + lumOf(c)) - 1.0)',
             'float ca1 = cov.g * smooth01(0.25, 1.0, cq) * dA * rg * rg / ((float)nn * max(cq * cq, 0.25));', 'float al = saturate(nA / sn);',
             'bw.x = 1.0 - smooth01(2.0, 4.0, cq);', 'bw.z = smooth01(9.0, 15.0, cq);', 'acc = acc * (1.0 - ak) + float4(ncol * ak, ak);',
             'int lmax = (int)ceil(log2(max(-s, 1.0))) + 1;', 'float w = smooth01(0.3, 0.9, B.a);', 'if (shalf >= 0.0) tf *= lerp(saturate((shalf - 0.5) * 8.0), 1.0, saturate((cs - 1.5) / 1.5));', 'o = lerp(sharp, lerp(own, farC, saturate(fb.a * 4.0)), saturate(-cs - 0.5));', 'fc = (fa > 1.0e-4) ? lerp(fc, bc, w) : bc;', 'log2(max(rg * sqrt(6.2831853 * tr / (float)nn), 1.0))', 'saturate(B.a * 4.0)',
             'float wb = 1.0 - smooth01(1.0, 3.0, -s);', 'float wb2 = 1.0 - smooth01(8.0, 12.0, -s);', 'if (s <= -12.0) B = tBackP2.SampleLevel(sLinear, uv0, (float)l);', 'float gap = length(float2(max(abs(dx) - 1, 0), max(abs(dy) - 1, 0)))',
             '(1.0 - saturate(t))', 'return saturate((l / max(ring, 1.0e-4) - 3.0) / 6.0) * saturate(log2(1.0 + l / max(stateAt(2).w, 1.0e-4)) - 1.0);',
             'else c.rgb *= 1.0 + lLights * 3.0 * g;'):
    ok(frag in hlsl, 'hlsl: ' + frag)
src = open(os.path.join(AQUI, '..', 'native', 'lensdof.c')).read()
for frag in ('clampf(1.0f - st / 2.5f, 0.0f, 1.0f)', 'clampf(1.0f - st / 3.0f, 0.0f, 1.0f)',
             'clampf(1.0f - st / 1.5f, 0.0f, 1.0f)', '1.0f - 0.25f * (st > 3 ? 3 : st)',
             'Q[12] = clampf(p->swirl, 0.0f, 0.9f) * clampf(1.0f - st / 2.5f, 0.0f, 1.0f);', 'Q[13] = clampf(p->rim_width, 0.02f, 1.0f);'):
    ok(frag in src, 'lensdof.c: ' + frag)

print('%d fallos' % len(fallos))
sys.exit(1 if fallos else 0)
