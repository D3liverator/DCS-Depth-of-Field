# -*- coding: utf-8 -*-
"""Simulador en numpy de los shaders de lensdof.hlsl (CS_Down, CS_Bokeh, CS_Filter y PS_Composite), para probar los
perfiles de lente sin DCS: misma formula del CoC, misma forma del bokeh (shapeR) y misma recogida de muestras.
Si cambia el shader, cambiar tambien esto (dev/tests/t_simulador.py compara las dos versiones de shapeR).

Uso: python3 dev/simulador/bokeh.py [carpeta]   -> una imagen por perfil (escena de prueba) y una hoja con todas.
"""
import math
import os
import re
import sys

import numpy as np

AQUI = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(AQUI, '..', '..'))
LENS = os.path.join(ROOT, 'es', 'DCS-Depth-of-Field', 'Scripts', 'LensDOF')


# ----- perfiles (mismo lector y mismos ajustes por diafragma que lensdof.c) -----
DEF = dict(fopen=1.4, blades=9, rotation=0, roundness=1, open_round=1, squeeze=1, rim_front=0, rim_back=0, cateye=0,
           field=0, ca=0, highlight=0, glow=0, swirl=0, rim_width=0.4, core_back=0, core_front=0, obstruction=0, fixed=0)


def perfiles(path=os.path.join(LENS, 'LensDOF_perfiles.cfg')):
    out, cur = {}, None
    for ln in open(path, encoding='ascii'):
        ln = re.split(r'[;#]', ln)[0].strip()
        m = re.match(r'\[(.+)\]', ln)
        if m:
            cur = out.setdefault(m.group(1), dict(DEF))
        elif '=' in ln and cur is not None:
            k, v = [x.strip() for x in ln.split('=', 1)]
            cur[k] = float(v)
    return out


def params(p, fnum):
    """Lo mismo que profParams() de la DLL: el caracter segun lo cerrado que este el diafragma."""
    f = p['fopen'] if p.get('fixed', 0) > 0.5 else max(fnum, p['fopen'])
    st = max(0.0, math.log2(f / p['fopen']))
    sat1 = min(max(1 - st, 0), 1)
    rimK = 1 - 0.25 * min(st, 3)
    return dict(f=f, blades=p['blades'], rot=math.radians(p['rotation']),
                round=p['roundness'] + (1 - p['roundness']) * p['open_round'] * sat1, squeeze=p['squeeze'],
                rimF=p['rim_front'] * rimK, rimB=p['rim_back'] * rimK,
                cat=p['cateye'] * min(max(1 - st / 2.5, 0), 1), field=p['field'],
                ca=p['ca'] * min(max(1 - st / 3, 0), 1), high=p['highlight'],
                glow=p['glow'] * min(max(1 - st / 1.5, 0), 1),
                swirl=min(max(p['swirl'], 0), 0.9) * min(max(1 - st / 2.5, 0), 1), rimW=min(max(p['rim_width'], 0.02), 1),
                coreB=p['core_back'] * rimK, coreF=p['core_front'] * rimK, obs=min(max(p['obstruction'], 0), 0.9))


# ----- shader -----
def screen_pos(px, py, W, H):
    vx = (px / W) * 2 - 1
    vy = (py / H) * 2 - 1
    vx = vx * (W / H)
    n = math.hypot(W / H, 1)
    return vx / n, vy / n


def shapeR(dx, dy, spx, spy, L):
    """Copia de shapeR() del hlsl (vectorizada)."""
    ex, ey = dx * L['squeeze'], dy
    le = np.hypot(ex, ey)
    edx, edy = ex / le, ey / le
    r = np.ones_like(dx)
    if L['blades'] >= 3:
        seg = 2 * math.pi / L['blades']
        th = np.arctan2(edy, edx) - L['rot']
        m = th - seg * np.floor(th / seg) - seg * 0.5
        poly = math.cos(seg * 0.5) / np.cos(m)
        r = poly + (1 - poly) * L['round']
    r = r / np.maximum(le, 1.0)
    rho = np.hypot(spx, spy)
    if L.get('swirl', 0) > 0:
        # remolino: el disco se estrecha en la direccion radial hacia los bordes
        ok = rho > 1e-4
        ux, uy = np.where(ok, spx / np.maximum(rho, 1e-9), 1.0), np.where(ok, spy / np.maximum(rho, 1e-9), 0.0)
        t = np.clip((rho - 0.08) / (0.5 - 0.08), 0, 1)
        m = 1.0 - L['swirl'] * (t * t * (3 - 2 * t))
        dr = (dx * ux + dy * uy) / m
        dt = dx * uy - dy * ux
        r = np.where(ok, np.minimum(r, 1.0 / np.sqrt(dr * dr + dt * dt)), r)
    if L['cat'] > 0:
        c2x, c2y = -spx * L['cat'], -spy * L['cat']
        b = dx * c2x + dy * c2y
        q = b * b - (c2x * c2x + c2y * c2y) + 1
        t = b + np.sqrt(np.maximum(q, 0))
        r = np.minimum(r, np.maximum(t, 0))
    return r


def ringK(dx, dy, spx, spy, L):
    """Copia de ringK() del hlsl: en los espejos el ojo de gato recorta la rosquilla sin deformarla (media luna)."""
    if L['obs'] <= 0 or L['cat'] <= 0:
        return 1.0
    c2x, c2y = -spx * L['cat'], -spy * L['cat']
    b = dx * c2x + dy * c2y
    return np.minimum(np.maximum(b + np.sqrt(np.maximum(b * b - (c2x * c2x + c2y * c2y) + 1, 0)), 0), 1.0)


def nearArea(rn, spx, spy, L):
    """Copia de nearArea() del hlsl: area relativa del disco del primer plano con su forma (12 direcciones)."""
    rg = rn + 1.0
    acc = np.zeros_like(rn)
    for i in range(12):
        a = (i + 0.5) * 0.52359878
        sh = shapeR(np.full(rn.shape, math.cos(a)), np.full(rn.shape, math.sin(a)), spx, spy, L)
        b = rn * sh / rg
        e = (rn * sh + 1.0) / rg
        acc += b * b + rg * (e * (e * e - b * b) - 0.66666667 * (e * e * e - b * b * b))
    return acc / 12.0


NEAR_LOW = 12.0  # como en el hlsl
TILE = 16        # lado de los mosaicos del primer plano (px de media resolucion)


def _sm(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def discW(x, rim, core, wd, obs=0.0):
    """Copia de discW() del hlsl: reparto de la luz dentro del disco (rim y wd pueden ser por pixel)."""
    e = _sm(1.0 - wd, 1.0, x)
    w = np.where(rim >= 0, 1.0 + rim * 2.0 * e, 1.0 + rim * _sm(1.0 - np.maximum(wd, 0.5), 1.0, x))
    hole = 0.02 + 0.98 * _sm(obs - 0.06, obs + 0.06, x) if obs > 0 else 1.0
    return np.maximum(w + core * (1.0 - x * x), 0.02) * hole


def caScale(L, back):
    """Copia de caScale() del hlsl."""
    v = np.array([-1.0, 1.0, -1.0]) if L['ca'] >= 0 else np.array([1.0, 0.25, -1.0])
    return 1.0 + abs(L['ca']) * (v if back else -v)


def mirror(q, m):
    return m - np.abs(m - np.abs(q))


def lum(c):
    return c[..., 0] * 0.2126 + c[..., 1] * 0.7152 + c[..., 2] * 0.0722


def piramide(img):
    """Niveles de detalle como GenerateMips de D3D11: cada nivel es la media de 2x2 del anterior."""
    lv = [img]
    while min(lv[-1].shape[:2]) > 1:
        a = lv[-1]
        h, w = a.shape[:2]
        h2, w2 = max(1, h // 2), max(1, w // 2)
        a = a[:h2 * 2, :w2 * 2]
        lv.append(a.reshape(h2, 2, w2, 2, a.shape[2]).mean(axis=(1, 3)))
    return lv


def _mi(i, n):
    """direccionamiento MIRROR del muestreador"""
    i = np.where(i < 0, -i - 1, i)
    return np.clip(np.where(i >= n, 2 * n - i - 1, i), 0, n - 1)


def bil(img, u, v):
    """muestra bilineal en uv (0..1) con espejo en los bordes"""
    h, w = img.shape[:2]
    x, y = u * w - 0.5, v * h - 0.5
    x0, y0 = np.floor(x).astype(int), np.floor(y).astype(int)
    ax, ay = (x - x0)[..., None], (y - y0)[..., None]
    X0, X1, Y0, Y1 = _mi(x0, w), _mi(x0 + 1, w), _mi(y0, h), _mi(y0 + 1, h)
    return (img[Y0, X0] * (1 - ax) + img[Y0, X1] * ax) * (1 - ay) + (img[Y1, X0] * (1 - ax) + img[Y1, X1] * ax) * ay


def lod(lv, u, v, L):
    """SampleLevel trilineal con nivel L por pixel"""
    out = np.zeros(u.shape + (lv[0].shape[2],))
    L = np.clip(L, 0, len(lv) - 1)
    fl = np.floor(L).astype(int)
    for l in np.unique(fl):
        m = fl == l
        f = (L[m] - l)[:, None]
        a = bil(lv[l], u[m], v[m])
        b = bil(lv[min(l + 1, len(lv) - 1)], u[m], v[m])
        out[m] = a * (1 - f) + b * f
    return out


def muestras(rad, n0):
    """muestras de la recogida segun el radio (px de media resolucion): copia de samplesFor() del hlsl"""
    nmin = np.minimum(n0, 8 + (6.2831853 * (rad + 1.0) * (rad + 1.0)).astype(int))
    return np.clip((n0 * np.maximum(1.0, rad / 10.0)).astype(int), nmin, min(256, 4 * n0))


def muestras_fondo(rad, n0):
    """muestras del fondo: copia de samplesFar() del hlsl"""
    nmin = np.minimum(n0, 8 + (4.7123890 * rad * rad).astype(int))
    return np.clip((n0 * np.maximum(1.0, rad / 24.0)).astype(int), nmin, min(256, 3 * n0))


def nivel(rad, n):
    """nivel de detalle: el de la separacion entre muestras (copia de lodFor() del hlsl)"""
    return np.log2(np.maximum(rad * 1.7724539 / np.sqrt(n), 1.0))


def render(color, dist, L, S, k, maxR, samples=64, seed=1, lights=1.0):
    """color HxWx3 (HDR lineal), dist HxW (m). Devuelve la imagen compuesta y el CoC (px completos, con signo)."""
    H, W = dist.shape
    hh, hw = (H + 1) // 2, (W + 1) // 2
    ys, xs = np.mgrid[0:H, 0:W]
    spx, spy = screen_pos(xs + 0.5, ys + 0.5, W, H)
    Sf = S * np.maximum(0.05, 1 + L['field'] * (spx ** 2 + spy ** 2))
    coc = np.clip(k * (dist - Sf) / dist, -maxR, maxR)
    # CS_Down: media resolucion; el CoC del bloque es el de lo mas cercano
    pad = lambda a: np.pad(a, [(0, hh * 2 - H), (0, hw * 2 - W)] + [(0, 0)] * (a.ndim - 2), mode='edge')
    c4, k4 = pad(color), pad(coc)
    half = c4.reshape(hh, 2, hw, 2, 3).mean(axis=(1, 3))
    hc = k4.reshape(hh, 2, hw, 2).min(axis=(1, 3))
    hy, hx = np.mgrid[0:hh, 0:hw]
    s = hc * 0.5                                              # CoC con signo, px de media resolucion
    hw_ = lambda c: 1 + L['high'] * np.clip(np.log2(1 + lum(c)) - 1, 0, 1)
    sm = lambda a, b, x: (lambda t: t * t * (3 - 2 * t))(np.clip((x - a) / (b - a), 0, 1))
    if lights > 1e-3:
        # CS_Pre: mas bokeh en las luces (un punto mucho mas claro que su anillo a 3 px, en lo desenfocado)
        lavg = math.exp(np.log(np.maximum(lum(half), 1e-4)).mean())
        ring = np.zeros((hh, hw))
        for kk in range(8):
            a = kk * 0.785398
            ox, oy = int(round(math.cos(a) * 3.0)), int(round(math.sin(a) * 3.0))
            ring += lum(half[np.clip(hy + oy, 0, hh - 1), np.clip(hx + ox, 0, hw - 1)])
        ring *= 0.125
        l = lum(half)
        g = np.clip((l / np.maximum(ring, 1e-4) - 3.0) / 6.0, 0, 1) * np.clip(np.log2(1.0 + l / max(lavg, 1e-4)) - 1.0, 0, 1)
        half = half * np.where(np.abs(s) >= 0.5, 1.0 + lights * 3.0 * g, 1.0)[..., None]
    # CS_Pre: capas premultiplicadas (detras y delante del enfoque) y sus piramides (GenerateMips)
    h = hw_(half)
    wf = sm(0.25, 1.0, s) * h
    wn = sm(0.25, 1.0, -s) * h
    farP = piramide(np.concatenate([half * wf[..., None], wf[..., None]], axis=2))
    nearP = piramide(np.concatenate([half * wn[..., None], wn[..., None]], axis=2))
    wb = 1.0 - sm(1.0, 3.0, -s)                               # todo lo que no esta delante (para lo que tapa)
    backP = piramide(np.concatenate([half * wb[..., None], wb[..., None]], axis=2))
    wb2 = 1.0 - sm(8.0, 12.0, -s)                             # y para lo muy desenfocado: todo lo que no esta muy delante
    back2P = piramide(np.concatenate([half * wb2[..., None], wb2[..., None]], axis=2))
    # CS_TileMax + CS_TileDilate: radio del primer plano que llega a cada mosaico
    th, tw = (hh + TILE - 1) // TILE, (hw + TILE - 1) // TILE
    nz = np.zeros((th * TILE, tw * TILE))
    nz[:hh, :hw] = np.maximum(-s, 0)
    tile = nz.reshape(th, TILE, tw, TILE).max(axis=(1, 3))
    kk = min(int(math.ceil(maxR * 0.5 / TILE)), 16)
    tile2 = np.zeros_like(tile)
    ty, tx = np.mgrid[0:th, 0:tw]
    for dy in range(-kk, kk + 1):
        for dx in range(-kk, kk + 1):
            qy, qx = ty + dy, tx + dx
            ins = (qy >= 0) & (qy < th) & (qx >= 0) & (qx < tw)
            v = np.where(ins, tile[np.clip(qy, 0, th - 1), np.clip(qx, 0, tw - 1)], 0)
            gap = math.hypot(max(abs(dx) - 1, 0), max(abs(dy) - 1, 0)) * TILE
            tile2 = np.where(v > gap, np.maximum(tile2, v), tile2)
    rn = tile2[hy // TILE, hx // TILE]
    # CS_Bokeh
    hsx, hsy = screen_pos((hx + 0.5) * 2, (hy + 0.5) * 2, W, H)
    c0 = np.where(s >= 0.5, s, 0.0)
    uv0x, uv0y = (hx + 0.5) / hw, (hy + 0.5) / hh
    ctr = farP[0][hy, hx]
    nf = muestras_fondo(c0, samples)
    Lf = nivel(c0, nf)
    w0 = 1.0 / np.maximum(c0 * c0, 0.25) * nf / (math.pi * np.maximum(c0 * c0, 0.25))
    if L['obs'] > 0:
        w0 = w0 * (1.0 + (0.02 - 1.0) * np.clip(c0 - 0.5, 0, 1))      # rosquilla: el propio punto no entra en su disco
    accC = ctr[..., :3] * w0[..., None]
    accW = np.repeat((ctr[..., 3] * w0)[..., None], 3, axis=2)
    nn = muestras(rn, samples)
    # tres franjas de desenfoque (poco, medio, mucho): lo mas desenfocado tapa a lo que lo esta menos
    nC = np.zeros((3, hh, hw, 3))
    nW = np.zeros((3, hh, hw, 3))
    nG = np.zeros((3, hh, hw, 3))
    nB = np.zeros((3, hh, hw))
    nA = np.zeros((hh, hw))
    for i in range(int(max(nf.max(), nn.max()))):
        fk = i + 0.5
        a = fk * 2.39996323
        dx, dy = math.cos(a), math.sin(a)
        R0 = shapeR(np.full((hh, hw), -dx), np.full((hh, hw), -dy), hsx, hsy, L)
        RK = ringK(np.full((hh, hw), -dx), np.full((hh, hw), -dy), hsx, hsy, L)
        # fondo: radio propio
        mf = (i < nf) & (c0 >= 0.5)
        if mf.any():
            r = c0 * np.sqrt(fk / nf)
            fqx, fqy = mirror(hx + dx * r, hw - 1), mirror(hy + dy * r, hh - 1)
            cqs = s[np.round(fqy).astype(int), np.round(fqx).astype(int)]
            ce = np.minimum(np.maximum(cqs, 0), c0)            # lo de detras no se desenfoca por encima
            F = lod(farP, (fqx + 0.5) / hw, (fqy + 0.5) / hh, Lf)
            R = ce * R0
            wdg = np.maximum(L['rimW'], 1.7724539 / np.sqrt(nf))
            wsc = np.where(L['rimB'] > 0, L['rimW'] / wdg, 1.0)
            rimw = discW(np.clip(r / np.maximum(R, 1e-3), 0, 1) * RK, L['rimB'] * wsc, L['coreB'], wdg, L['obs'])
            g = np.clip(R[..., None] * caScale(L, True) - r[..., None] + 1, 0, 1) * (rimw / np.maximum(ce * ce, 0.25))[..., None]
            g = g * mf[..., None]
            accC += F[..., :3] * g
            accW += F[..., 3:4] * g
        # primer plano: radio de su mosaico
        mn = (i < nn) & (rn >= 0.5)
        if mn.any():
            tr = fk / nn                                         # radio lineal: mas muestras cerca del centro
            rg = rn + 1.0
            r = rg * tr
            dA = 2.0 * tr
            fqx, fqy = mirror(hx + dx * r, hw - 1), mirror(hy + dy * r, hh - 1)
            cqs = s[np.round(fqy).astype(int), np.round(fqx).astype(int)]
            cq = np.maximum(-cqs, 0)
            N = lod(nearP, (fqx + 0.5) / hw, (fqy + 0.5) / hh, np.log2(np.maximum(rg * np.sqrt(6.2831853 * tr / nn), 1.0)))
            R = cq * R0
            wdn = np.maximum(L['rimW'], 1.7724539 / np.sqrt(nn))
            wsn = np.where(L['rimF'] > 0, L['rimW'] / wdn, 1.0)
            rimw = discW(np.clip(r / np.maximum(R, 1e-3), 0, 1) * RK, L['rimF'] * wsn, L['coreF'], wdn, L['obs'])
            cov = np.clip(R[..., None] * caScale(L, False) - r[..., None] + 1, 0, 1) * ((cqs < -0.25) & mn)[..., None]
            g = cov * (rimw * dA / np.maximum(cq * cq, 0.25))[..., None]
            ca1 = cov[..., 1] * _sm(0.25, 1.0, cq) * dA * rg * rg / (nn * np.maximum(cq * cq, 0.25))
            nA += ca1
            b0, b2 = 1.0 - _sm(2.0, 4.0, cq), _sm(9.0, 15.0, cq)   # franjas con paso suave de una a otra (v0.10.6)
            for b, mb in enumerate((b0, 1.0 - b0 - b2, b2)):
                nC[b] += N[..., :3] * g * mb[..., None]
                nW[b] += N[..., 3:4] * g * mb[..., None]
                nG[b] += N[..., :3] * g[..., 1:2] * mb[..., None]
                nB[b] += ca1 * mb
    okf = (accW[..., 1] > 1e-4 * w0) & (c0 >= 0.5)
    far = np.where(okf[..., None], accC / np.maximum(accW, 1e-9), half)
    far = np.concatenate([far * okf[..., None], okf[..., None].astype(float)], axis=2)   # premultiplicado por validez
    # delante del enfoque: lo que tapa (media de lo que no esta delante en una zona del tamano del desenfoque)
    # (el primer nivel de la piramide con bastante de "lo que no esta delante")
    lmax = np.ceil(np.log2(np.maximum(-s, 1.0))) + 1
    # (se baja por la piramide desde el nivel del desenfoque del punto, quedandose con el nivel mas fino que tiene datos)
    vb, bcol = np.zeros((hh, hw)), np.zeros((hh, hw, 3))
    for l in range(int(lmax.max()), -1, -1):
        Bk = np.where((s <= -12.0)[..., None], lod(back2P, uv0x, uv0y, np.full((hh, hw), float(l))),
                      lod(backP, uv0x, uv0y, np.full((hh, hw), float(l))))
        bc = Bk[..., :3] / np.maximum(Bk[..., 3:4], 1e-4)
        top = (l == lmax)
        w = _sm(0.3, 0.9, Bk[..., 3]) * (l < lmax)
        mez = np.where((vb > 1e-4)[..., None], bcol + (bc - bcol) * w[..., None], bc)
        bcol = np.where(top[..., None], bc, np.where((l < lmax)[..., None], mez, bcol))
        vb = np.where(top, np.clip(Bk[..., 3] * 4, 0, 1), np.where(l < lmax, vb + (1 - vb) * w, vb))
    far = np.where((s < -0.25)[..., None], np.concatenate([bcol * vb[..., None], vb[..., None]], axis=2), far)
    sn = np.maximum(nearArea(rn, hsx, hsy, L), 0.05)
    na = np.clip(nA / sn, 0, 1)
    acc = np.zeros((hh, hw, 4))
    for b in range(3):
        ncol = np.where(nW[b] > 1e-6 * nW[b][..., 1:2], nC[b] / np.maximum(nW[b], 1e-9), nG[b] / np.maximum(nW[b][..., 1:2], 1e-9))
        ak = np.clip(nB[b] / sn, 0, 1) * (nW[b][..., 1] > 1e-9)
        acc = acc * (1 - ak[..., None]) + np.concatenate([ncol * ak[..., None], ak[..., None]], axis=2)
    near = np.concatenate([acc[..., :3] / np.maximum(acc[..., 3:4], 1e-6) * na[..., None], na[..., None]], axis=2)   # premultiplicado
    # CS_Filter: 3x3 de tienda, las dos capas premultiplicadas
    # (el primer plano muy desenfocado solo se calcula en 1 de cada 4 puntos, NEAR_LOW; los demas salen de sus vecinos)
    marca = (rn >= NEAR_LOW) & (s <= -NEAR_LOW) & (((hx | hy) & 1) != 0)
    accF, accN, wN = np.zeros_like(far), np.zeros_like(near), np.zeros((hh, hw))
    for oy in (-1, 0, 1):
        for ox in (-1, 0, 1):
            qy, qx = np.clip(hy + oy, 0, hh - 1), np.clip(hx + ox, 0, hw - 1)
            wt = (2 if ox == 0 else 1) * (2 if oy == 0 else 1) / 16.0
            accF += far[qy, qx] * wt
            ok = ~marca[qy, qx]
            accN += near[qy, qx] * (wt * ok)[..., None]
            wN += wt * ok
    far, near = accF, accN / np.maximum(wN, 1e-6)[..., None]
    # PS_Composite
    uu, vv = (xs + 0.5) / W, (ys + 0.5) / H
    x, y = uu * hw - 0.5, vv * hh - 0.5
    bx, by = np.floor(x).astype(int), np.floor(y).astype(int)
    fx, fy = x - bx, y - by
    fb = bil(far, uu, vv)
    fa = fb[..., 3]
    farU = fb[..., :3] / np.maximum(fa, 1e-4)[..., None]
    # detras del enfoque: el fondo desenfocado; delante: el fondo reconstruido (lo que tapa el borde desenfocado)
    tf = np.where(coc > 0, np.clip(coc - 0.5, 0, 1), np.clip(-coc - 0.5, 0, 1)) * np.clip(fa * 4, 0, 1)
    # lo casi enfocado (por detras) no tiene fondo propio en la capa: no se le pone el del vecino
    shalf = np.repeat(np.repeat(s, 2, 0), 2, 1)[:H, :W]
    kk = np.clip((shalf - 0.5) * 8, 0, 1)
    tf = np.where((coc > 0) & (shalf >= 0), tf * (kk + (1 - kk) * np.clip((coc - 1.5) / 1.5, 0, 1)), tf)
    nb = bil(near, uu, vv)
    a = np.clip(nb[..., 3], 0, 1)
    nc = nb[..., :3] / np.maximum(nb[..., 3:4], 1e-4)
    # delante del enfoque, donde no se sabe que hay detras: el propio primer plano desenfocado, no la imagen nitida
    own = np.where((nb[..., 3] > 1e-3)[..., None], nc, color)
    f4 = np.clip(fa * 4, 0, 1)[..., None]
    g = np.clip(-coc - 0.5, 0, 1)[..., None]
    base = np.where((coc < 0)[..., None], color * (1 - g) + (own * (1 - f4) + farU * f4) * g,
                    color * (1 - tf[..., None]) + farU * tf[..., None])
    res = base * (1 - a[..., None]) + nc * a[..., None]
    t = np.maximum(tf, a)
    if L['glow'] > 0.001:
        # aproximacion del halo: la imagen a media resolucion ampliada (el shader toma 4 muestras bilineales)
        soft = np.repeat(np.repeat(half, 2, 0), 2, 1)[:H, :W]
        hk = np.clip(np.log2(1 + lum(soft)) * 0.5, 0, 1)
        g = L['glow'] * (0.35 + 0.65 * hk) * (1 - t)
        res = res + (np.maximum(res, soft) - res) * g[..., None]
    return res, coc


def escena(W=640, H=360):
    """Avion (gris claro) a 40 m en el centro, cielo con luces a 3 km, luces cercanas a 12 m abajo a la izquierda."""
    rng = np.random.default_rng(7)
    col = np.zeros((H, W, 3)) + np.array([0.20, 0.28, 0.40])
    dist = np.full((H, W), 3000.0)
    ys, xs = np.mgrid[0:H, 0:W]
    col[ys > H * 0.62] = [0.18, 0.16, 0.12]                 # suelo lejano
    for _ in range(70):                                      # luces lejanas
        x, y = rng.integers(0, W), rng.integers(0, H)
        r = rng.integers(1, 3)
        m = (xs - x) ** 2 + (ys - y) ** 2 <= r * r
        col[m] = rng.choice([[6, 5, 3], [3, 4, 6], [5, 2, 1.5]]) * (1 + rng.random() * 3)
    plane = (np.abs(ys - H * 0.5) < H * 0.045) & (np.abs(xs - W * 0.5) < W * 0.16)
    wing = (np.abs(ys - H * 0.5) < H * 0.16) & (np.abs(xs - W * 0.47) < W * 0.025)
    m = plane | wing
    col[m] = [0.7, 0.7, 0.72]
    col[m & ((xs // 6 + ys // 6) % 2 == 0)] = [0.55, 0.12, 0.10]
    dist[m] = 40.0
    for _ in range(14):                                      # luces cercanas (delante del enfoque)
        x, y = rng.integers(0, W // 3), rng.integers(H * 2 // 3, H)
        m = (xs - x) ** 2 + (ys - y) ** 2 <= 4
        col[m] = [8, 6, 3]
        dist[m] = 12.0
    return col, dist


def escena_discos(W=640, H=360):
    """Fondo oscuro con una reticula de luces lejanas: para ver la forma de los discos en el centro y en los bordes."""
    col = np.zeros((H, W, 3)) + 0.02
    dist = np.full((H, W), 3000.0)
    for gy in range(3):
        for gx in range(5):
            x, y = int((gx + 0.5) * W / 5), int((gy + 0.5) * H / 3)
            col[y - 1:y + 1, x - 1:x + 1] = [40, 36, 30]
    return col, dist



def escena_cerca(W=640, H=360):
    """Como el video del usuario (FOV 3 grados): dos piernas a 26,5 m delante, una fila de personas enfocadas a 207 m,
    un arbol a 800 m con hojas muy contrastadas, cielo claro y suelo."""
    rng = np.random.default_rng(3)
    ys, xs = np.mgrid[0:H, 0:W]
    col = np.zeros((H, W, 3)) + np.array([1.6, 1.7, 1.8])
    dist = np.full((H, W), 20000.0)
    tree = ((xs - W * 0.62) / (W * 0.2)) ** 2 + ((ys - H * 0.35) / (H * 0.3)) ** 2 < 1
    leaf = rng.random((H, W)) < 0.55
    col[tree] = np.where(leaf[tree][:, None], [0.05, 0.12, 0.08], [1.2, 1.3, 1.3])
    dist[tree] = 800.0
    gr = ys > H * 0.6
    col[gr] = [0.35, 0.32, 0.28]
    dist[gr] = np.clip(207.0 * (H * 0.6) / np.maximum(ys[gr] - H * 0.6 + 1, 1) * 0.05, 30, 3000) + 0 * ys[gr]
    for i in range(7):                                       # personas a 207 m
        cx = int(W * (0.12 + i * 0.12))
        body = (np.abs(xs - cx) < W * 0.018) & (ys > H * 0.32) & (ys < H * 0.6)
        head = (xs - cx) ** 2 + (ys - H * 0.29) ** 2 < (W * 0.012) ** 2
        col[body] = [0.06, 0.07, 0.2]
        col[body & (ys % 6 < 2)] = [0.5, 0.1, 0.1]
        col[head] = [0.9, 0.6, 0.45]
        dist[body | head] = 207.0
    for cx in (0.18, 0.36):                                  # piernas a 26,5 m
        leg = np.abs(xs - W * cx) < W * 0.06 - (ys / H) * W * 0.02
        col[leg] = [0.04, 0.05, 0.16]
        dist[leg] = 26.5
    return col, dist

def lente_k(W, S, fov_deg=20.0, fnum=2.0, sensor_mm=36.0, strength=1.0):
    """Mismo calculo que CS_Focus: k de la lente para un FOV horizontal y un numero f."""
    fov = math.radians(fov_deg)
    fm = (sensor_mm * 0.0005) / math.tan(fov * 0.5)
    A = fm / fnum
    Sl = max(S, fm * 2)
    cocInf = A * fm / (Sl - fm)
    return 0.5 * cocInf * (W / (sensor_mm * 0.001)) * strength


def tonemap(c):
    c = c / (1 + c)
    return (np.clip(c, 0, 1) ** (1 / 2.2) * 255).astype(np.uint8)


def main(out):
    from PIL import Image, ImageDraw
    os.makedirs(out, exist_ok=True)
    col, dist = escena()
    H, W = dist.shape
    tiles = []
    for name, p in perfiles().items():
        L = params(p, 0)              # plena apertura
        k = lente_k(W, 40.0, fov_deg=10.0, fnum=L["f"], strength=2.5)
        img, _ = render(col, dist, L, 40.0, k, maxR=0.035 * W)
        im = Image.fromarray(tonemap(img))
        ImageDraw.Draw(im).text((8, 6), '%s  f/%.1f' % (name, L['f']), fill=(255, 255, 255))
        im.save(os.path.join(out, 'perfil_%s.png' % re.sub(r'\W+', '_', name)))
        tiles.append(im)
    hoja(tiles, W, H, os.path.join(out, 'perfiles.png'))
    # formas de los discos
    col, dist = escena_discos()
    tiles = []
    for name, p in perfiles().items():
        L = params(p, 0)
        img, _ = render(col, dist, L, 20.0, lente_k(W, 20.0, fov_deg=10.0, fnum=L['f'], strength=4.0), maxR=0.06 * W,
                        samples=128)
        im = Image.fromarray(tonemap(img))
        ImageDraw.Draw(im).text((8, 6), '%s  f/%.1f' % (name, L['f']), fill=(255, 255, 255))
        tiles.append(im)
    hoja(tiles, W, H, os.path.join(out, 'discos.png'))


def hoja(tiles, W, H, path):
    from PIL import Image
    cols = 2
    rows = (len(tiles) + cols - 1) // cols
    sheet = Image.new('RGB', (W * cols, H * rows))
    for i, t in enumerate(tiles):
        sheet.paste(t, ((i % cols) * W, (i // cols) * H))
    sheet.save(path)
    print('hoja:', path)


if __name__ == '__main__':
    main(sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'dist', 'simulador'))
