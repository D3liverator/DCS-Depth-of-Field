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
           field=0, ca=0, highlight=0, glow=0)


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
    f = max(fnum, p['fopen'])
    st = max(0.0, math.log2(f / p['fopen']))
    sat1 = min(max(1 - st, 0), 1)
    rimK = 1 - 0.25 * min(st, 3)
    return dict(f=f, blades=p['blades'], rot=math.radians(p['rotation']),
                round=p['roundness'] + (1 - p['roundness']) * p['open_round'] * sat1, squeeze=p['squeeze'],
                rimF=p['rim_front'] * rimK, rimB=p['rim_back'] * rimK,
                cat=p['cateye'] * min(max(1 - st / 2.5, 0), 1), field=p['field'],
                ca=p['ca'] * min(max(1 - st / 3, 0), 1), high=p['highlight'],
                glow=p['glow'] * min(max(1 - st / 1.5, 0), 1))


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
    if L['cat'] > 0:
        c2x, c2y = -spx * L['cat'], -spy * L['cat']
        b = dx * c2x + dy * c2y
        q = b * b - (c2x * c2x + c2y * c2y) + 1
        t = b + np.sqrt(np.maximum(q, 0))
        r = np.minimum(r, np.maximum(t, 0))
    return r


PRE_K = 1.8      # radio del prefiltro = PRE_K * radio / sqrt(muestras)
PRE_TAPS = 2     # muestras del prefiltro por lado (5x5)


def mirror(q, m):
    return m - np.abs(m - np.abs(q))


def bilin(img, fx, fy):
    h, w = img.shape[:2]
    x0 = np.clip(np.floor(fx).astype(int), 0, w - 1)
    y0 = np.clip(np.floor(fy).astype(int), 0, h - 1)
    x1 = np.minimum(x0 + 1, w - 1)
    y1 = np.minimum(y0 + 1, h - 1)
    ax = (fx - x0)[..., None]
    ay = (fy - y0)[..., None]
    return (img[y0, x0] * (1 - ax) + img[y0, x1] * ax) * (1 - ay) + (img[y1, x0] * (1 - ax) + img[y1, x1] * ax) * ay


def lum(c):
    return c[..., 0] * 0.2126 + c[..., 1] * 0.7152 + c[..., 2] * 0.0722


def render(color, dist, L, S, k, maxR, samples=64, seed=1):
    """color HxWx3 (HDR lineal), dist HxW (m). Devuelve la imagen compuesta."""
    H, W = dist.shape
    hh, hw = (H + 1) // 2, (W + 1) // 2
    ys, xs = np.mgrid[0:H, 0:W]
    spx, spy = screen_pos(xs + 0.5, ys + 0.5, W, H)
    Sf = S * np.maximum(0.05, 1 + L['field'] * (spx ** 2 + spy ** 2))
    coc = np.clip(k * (dist - Sf) / dist, -maxR, maxR)
    # CS_Down
    pad = lambda a: np.pad(a, [(0, hh * 2 - H), (0, hw * 2 - W)] + [(0, 0)] * (a.ndim - 2), mode='edge')
    c4, k4 = pad(color), pad(coc)
    half = c4.reshape(hh, 2, hw, 2, 3).mean(axis=(1, 3))
    hc = k4.reshape(hh, 2, hw, 2).min(axis=(1, 3))
    rk = min(maxR, np.abs(coc).max()) * 0.5
    hy, hx = np.mgrid[0:hh, 0:hw]
    # CS_Pre: cada punto se reparte en la zona que le toca entre muestra y muestra (sin esto, grano y puntos en el disco)
    pr = np.clip(np.abs(hc) * 0.5 * PRE_K / math.sqrt(samples), 0, 3)
    pre = np.zeros_like(half)
    pw = np.zeros(half.shape[:2])
    R_ = range(-PRE_TAPS, PRE_TAPS + 1)
    for oy in R_:
        for ox in R_:
            fx = np.clip(hx + ox * pr / PRE_TAPS, 0, hw - 1)
            fy = np.clip(hy + oy * pr / PRE_TAPS, 0, hh - 1)
            cq = hc[np.round(fy).astype(int), np.round(fx).astype(int)]
            w = ((PRE_TAPS + 1 - abs(ox)) * (PRE_TAPS + 1 - abs(oy))) / (1 + np.abs(cq - hc))
            pre += bilin(half, fx, fy) * w[..., None]
            pw += w
    half_g = pre / pw[..., None]
    # CS_Bokeh
    hsx, hsy = screen_pos((hx + 0.5) * 2, (hy + 0.5) * 2, W, H)
    c0s = hc * 0.5
    c0 = np.abs(c0s)
    hw_ = lambda c: 1 + L['high'] * np.clip(np.log2(1 + lum(c)) - 1, 0, 1)
    # el centro representa 1 px y cada muestra pi*rk^2/n px: sin esto, la luz queda como un punto en el centro del disco
    w0 = hw_(half_g) / np.maximum(c0 * c0, 0.25) * samples / (math.pi * rk * rk)
    accC = half_g * w0[..., None]
    accW = np.repeat(w0[..., None], 3, axis=2)
    wf = np.zeros_like(c0)
    rng = np.random.default_rng(seed)
    rot = rng.random((hh, hw)) * 2 * math.pi
    n = samples
    for i in range(n):
        fk = i + 0.5
        r = rk * math.sqrt(fk / n)
        a = fk * 2.39996323 + rot
        dx, dy = np.cos(a), np.sin(a)
        fqx = mirror(hx + dx * r, hw - 1)
        fqy = mirror(hy + dy * r, hh - 1)
        qx = np.round(fqx).astype(int)
        qy = np.round(fqy).astype(int)
        sq = bilin(half_g, fqx, fqy)
        cqs = hc[qy, qx] * 0.5
        cq = np.abs(cqs)
        ce = np.where(cqs > c0s, np.minimum(cq, c0), cq)
        R = ce * shapeR(-dx, -dy, hsx, hsy, L)
        rimK = np.where(cqs < 0, L['rimF'], L['rimB'])
        rn = r / np.maximum(R, 1e-3)
        t = np.clip((rn - 0.6) / 0.4, 0, 1)
        sm = t * t * (3 - 2 * t)
        base = (1 + rimK * sm * 2) * hw_(sq) / np.maximum(ce * ce, 0.25)
        sgn = np.where(cqs < 0, 1.0, -1.0)[..., None] * np.array([1.0, -1.0, 1.0])
        w = np.clip(R[..., None] * (1 + L['ca'] * sgn) - r + 1, 0, 1) * base[..., None]
        accC += sq * w
        accW += w
        wf += np.where((cqs < c0s - 0.5) & (ce > 1), w[..., 1], 0)
    bok = accC / np.maximum(accW, 1e-6)
    ba = np.clip(wf / np.maximum(accW[..., 1], 1e-6), 0, 1)
    # CS_Filter
    out = bok.copy()
    outa = ba.copy()
    m = (np.abs(hc) >= 1.5) & (rk * 2 >= 1)
    acc = np.zeros(bok.shape[:2] + (4,))
    ws = np.zeros(bok.shape[:2])
    b4 = np.concatenate([bok, ba[..., None]], axis=2)
    for oy in (-1, 0, 1):
        for ox in (-1, 0, 1):
            qy = np.clip(hy + oy, 0, hh - 1)
            qx = np.clip(hx + ox, 0, hw - 1)
            w = ((2 if ox == 0 else 1) * (2 if oy == 0 else 1)) / (1 + np.abs(hc[qy, qx] - hc))
            acc += b4[qy, qx] * w[..., None]
            ws += w
    f4 = acc / ws[..., None]
    out[m], outa[m] = f4[m][:, :3], f4[m][:, 3]
    # PS_Composite (ampliacion bilateral)
    u = (xs + 0.5) / W * hw - 0.5
    v = (ys + 0.5) / H * hh - 0.5
    bx, by = np.floor(u).astype(int), np.floor(v).astype(int)
    fx, fy = u - bx, v - by
    acc = np.zeros((H, W, 4))
    ws = np.zeros((H, W))
    o4 = np.concatenate([out, outa[..., None]], axis=2)
    for ox, oy in ((0, 0), (1, 0), (0, 1), (1, 1)):
        qx = np.clip(bx + ox, 0, hw - 1)
        qy = np.clip(by + oy, 0, hh - 1)
        wb = (fx if ox else 1 - fx) * (fy if oy else 1 - fy)
        w = (wb + 1e-3) / (1 + np.abs(hc[qy, qx] - coc))
        acc += o4[qy, qx] * w[..., None]
        ws += w
    b = acc / ws[..., None]
    t = np.maximum(np.clip(np.abs(coc) - 0.5, 0, 1), b[..., 3])
    res = color * (1 - t[..., None]) + b[..., :3] * t[..., None]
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
