# -*- coding: utf-8 -*-
"""lensdof.dll de verdad en Wine, sin DCS (se salta si falta Wine, xvfb-run, MinGW o lo de dev/wine/preparar.sh):
- API de Lua (dev/wine/prueba_api.lua con un Lua 5.1 para Windows);
- dibujo (dev/wine/prueba_d3d.c imita a DCS: escena HDR con profundidad y stencil, y tone mapping): los ganchos encuentran el
  tone mapping, los shaders compilan con el d3dcompiler_47 de Microsoft, el enfoque va al "avion" (modelo del stencil) y el
  fondo sale desenfocado sin tocar el avion. Wine (wined3d) no admite MSAA con lectura en shaders: solo se prueba sin MSAA."""
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
LENS = os.path.join(ROOT, 'es', 'DCS-Depth-of-Field', 'Scripts', 'LensDOF')
WDIR = os.path.join(ROOT, 'dev', 'wine')
CACHE = os.environ.get('LENSDOF_WINE', os.path.expanduser('~/.cache/lensdof-wine'))
fallos = []


def ok(cond, msg):
    print(('  ok  ' if cond else 'FALLO ') + msg)
    if not cond:
        fallos.append(msg)


falta = [x for x in ('wine', 'xvfb-run', 'x86_64-w64-mingw32-gcc') if not shutil.which(x)]
falta += [x for x in ('d3dcompiler_47.dll', 'lua.exe', 'lua.dll') if not os.path.isfile(os.path.join(CACHE, x))]
if falta:
    print('saltada: falta %s (sh dev/wine/preparar.sh)' % ', '.join(falta))
    sys.exit(0)
try:
    import numpy as np
except ImportError:
    print('saltada: falta numpy')
    sys.exit(0)

T = tempfile.mkdtemp(prefix='lensdof_wine_')
# entorno minimo: con el de algunas sesiones (muchas variables) wineserver 9.0 se cae al arrancar ('free(): invalid pointer')
ENV = dict({k: os.environ[k] for k in ('PATH', 'HOME', 'LANG', 'WINEPREFIX', 'USER') if k in os.environ},
           WINEDEBUG='-all', WINEDLLOVERRIDES='d3dcompiler_47=n')


def winpath(p):
    return 'Z:' + p.replace('/', '\\')


def sandbox(name, perfil=None, **cfg):
    """perfil = (base, {clave: valor}): anade el perfil [Prueba], copia de `base` con esas claves cambiadas."""
    sg = os.path.join(T, name)
    os.makedirs(os.path.join(sg, 'Logs'))
    shutil.copytree(LENS, os.path.join(sg, 'Scripts', 'LensDOF'))
    p = os.path.join(sg, 'Scripts', 'LensDOF', 'LensDOF.cfg')
    s = open(p, newline='').read()
    bom = cfg.pop('_bom', None)     # 'clave = valor': esa linea pasa a ser la primera del archivo, detras de un BOM de UTF-8
    for k, v in cfg.items():
        s = re.sub(r'(?m)^%s\s*=\s*[^;\r\n]*' % k, '%s = %s ' % (k, v), s)
    if bom:
        s = '\ufeff' + bom + '\r\n' + re.sub(r'(?m)^%s\s*=.*\r\n' % bom.split('=')[0].strip(), '', s)
    open(p, 'w', newline='', encoding='utf-8').write(s)
    if perfil:
        p = os.path.join(sg, 'Scripts', 'LensDOF', 'LensDOF_perfiles.cfg')
        s = open(p, newline='').read()
        m = re.search(r'(?ms)^\[%s\]\r\n(.*?)(?=^\[|\Z)' % re.escape(perfil[0]), s)
        cuerpo = m.group(1)
        for k, v in perfil[1].items():
            cuerpo, n = re.subn(r'(?m)^%s\s*=\s*[^;\r\n]*' % k, '%s = %s ' % (k, v), cuerpo)
            if not n:
                cuerpo += '%s = %s\r\n' % (k, v)
        open(p, 'w', newline='').write(s.rstrip('\r\n') + '\r\n\r\n[Prueba]\r\n' + cuerpo)
    return sg


try:
    # 1. API de Lua
    sg = sandbox('api')
    r = subprocess.run(['wine', os.path.join(CACHE, 'lua.exe'), winpath(os.path.join(WDIR, 'prueba_api.lua')),
                        winpath(os.path.join(sg, 'Scripts', 'LensDOF'))], cwd=sg, env=ENV, capture_output=True, text=True,
                       timeout=180)
    out = r.stdout
    for ln in out.splitlines():
        if ln.startswith('FALLO'):
            print('  (api) ' + ln)
    ok('fin 0 fallos' in out, 'API de Lua (%d comprobaciones)' % out.count('  ok  '))
    log = open(os.path.join(sg, 'Logs', 'LensDOF.log')).read() if os.path.exists(os.path.join(sg, 'Logs', 'LensDOF.log')) else ''
    ok('API de Lua: tabla global LensDOF' in log, 'registro: la API se crea')

    # 2. dibujo
    exe = os.path.join(T, 'prueba_d3d.exe')
    subprocess.run(['x86_64-w64-mingw32-gcc', '-O1', '-o', exe, os.path.join(WDIR, 'prueba_d3d.c'), '-ld3d11', '-ldxgi', '-lgdi32',
                    '-luser32'], check=True)
    shutil.copy(os.path.join(CACHE, 'd3dcompiler_47.dll'), T)
    imgs = {}
    sinfx = dict(vignette=0, ca_lateral=0, flare=0, breathing=0)

    def dibujar(name, secs, sol=None, entorno=None, perfil=None, **cfg):
        sg = sandbox(name, perfil=perfil, **cfg)
        raw = os.path.join(sg, 'img.raw')
        r = subprocess.run(['xvfb-run', '-a', 'wine', exe, winpath(os.path.join(sg, 'Scripts', 'LensDOF')), '1', winpath(raw),
                            str(secs)] + ([str(sol[0]), str(sol[1])] if sol else []), cwd=sg, env=dict(ENV, **(entorno or {})), capture_output=True,
                           text=True, timeout=300)
        good = 'ok' in r.stdout.split()
        ok(good, 'prueba_d3d %s' % name + ('' if good else ': ' + (r.stdout + r.stderr)[-300:]))
        e = entorno or {}
        img = np.frombuffer(open(raw, 'rb').read(), np.uint8).reshape(int(e.get('LENSDOF_PRUEBA_H', 180)), int(e.get('LENSDOF_PRUEBA_W', 320)), 4)[..., :3].astype(float) if good else None
        return img, open(os.path.join(sg, 'Logs', 'LensDOF.log')).read()

    for en, secs in ((0, 2), (1, 11)):
        sg = sandbox('d3d%d' % en, enabled=en, strength=100, max_radius=5, history=1, **sinfx)
        raw = os.path.join(sg, 'img.raw')
        r = subprocess.run(['xvfb-run', '-a', 'wine', exe, winpath(os.path.join(sg, 'Scripts', 'LensDOF')), '1', winpath(raw),
                            str(secs)], cwd=sg, env=ENV, capture_output=True, text=True, timeout=300)
        ok('ok' in r.stdout.split(), 'prueba_d3d %s' % ('con efecto' if en else 'sin efecto') + ('' if 'ok' in r.stdout.split() else ': ' + (r.stdout + r.stderr)[-300:]))
        imgs[en] = np.frombuffer(open(raw, 'rb').read(), np.uint8).reshape(180, 320, 4)[..., :3].astype(float) \
            if os.path.exists(raw) else None
        if en:
            log = open(os.path.join(sg, 'Logs', 'LensDOF.log')).read()
            ok('error' not in log.lower().replace('errores 0', ''), 'registro sin errores')
            ok(re.search(r'historial: .*la imagen se movio 0\.0 px', log) is not None, 'registro: estado del historial (camara quieta)')
            ok(re.search(r'shaders compilados \(MSAA 1\)', log) is not None, 'los shaders compilan con d3dcompiler_47')
            ok('tone mapping: HDR en t0, LUT en t4' in log, 'tone mapping encontrado (HDR en t0, LUT en t4)')
            m = re.search(r'tone mapping visto (\d+), LensDOF aplicado (\d+)', log)
            ok(m is not None and int(m.group(2)) > 50 and m.group(1) == m.group(2), 'encuentra el tone mapping y se aplica (%s)'
               % (m and m.group(0)))
            m = re.search(r'enfoque ([\d.]+) m \(buscado ([\d.]+) m en (\w+)', log)
            ok(m is not None and abs(float(m.group(1)) - 30) < 0.5 and m.group(3) == 'modelo',
               'enfoca al modelo del stencil a 30 m (%s)' % (m and m.group(0)))
            m = re.search(r'distancias ([\d.]+)-([\d.]+) m', log)
            ok(m is not None and abs(float(m.group(1)) - 30) < 0.5 and abs(float(m.group(2)) - 5000) < 5,
               'distancias de la escena 30-5000 m (%s)' % (m and m.group(0)))
    a, b = imgs.get(0), imgs.get(1)
    if a is not None and b is not None:
        av = (slice(80, 100), slice(110, 180))          # dentro del avion (x 96-198, y 72-111)
        bg = (slice(140, 175), slice(20, 300))          # fondo
        d = np.abs(a[av] - b[av]).mean()
        ok(d < 2.0, 'el avion enfocado no cambia (diferencia media %.2f)' % d)
        sa, sb = a[bg].std(), b[bg].std()
        ok(sb < 0.35 * sa, 'el fondo sale desenfocado (contraste %.1f -> %.1f)' % (sa, sb))
        hdr = lambda x: (x / 255.0) / np.maximum(1.0 - x / 255.0, 1e-3)     # deshace el tone mapping de la prueba: c / (1 + c)
        ha, hb = hdr(a[bg]).mean(), hdr(b[bg]).mean()
        ok(abs(ha - hb) < 0.05 * ha, 'el desenfoque conserva la luz del fondo en HDR (%.3f -> %.3f)' % (ha, hb))
        try:
            from PIL import Image
            out = os.path.join(ROOT, 'dist', 'wine')
            os.makedirs(out, exist_ok=True)
            Image.fromarray(np.concatenate([a, b], axis=1).astype(np.uint8)).save(os.path.join(out, 'sin_y_con.png'))
        except Exception:
            pass

    # dos capas: con el enfoque fijo en el fondo, el avion (30 m) es primer plano y su desenfoque se extiende por fuera
    # de su silueta; con el enfoque en el avion, el fondo desenfocado no recoge el color del avion (sin halo)
    if imgs.get(0) is not None and imgs.get(1) is not None:
        a0, a1 = imgs[0], imgs[1]                     # sin efecto / enfocado en el avion (x 96-198, y 72-111)
        azul = lambda im, x0, x1: (im[80:104, x0:x1, 2] - im[80:104, x0:x1, 0]).mean()
        cerca = azul(a1, 88, 94) - azul(a0, 88, 94)
        lejos = azul(a1, 40, 60) - azul(a0, 40, 60)
        ok(abs(cerca - lejos) < 2.5, 'sin halo: el fondo junto al avion enfocado no toma su color (%.1f frente a %.1f)'
           % (cerca, lejos))
        borde = np.abs(np.diff(a1[90, 90:102].mean(axis=1))).max()
        ok(borde > 30, 'el borde del avion enfocado sigue nitido (salto %.0f)' % borde)
    pn, _ = dibujar('cerca', 2, strength=100, max_radius=5, sensor_mm=100, focus_manual=5000, **sinfx)
    if pn is not None and imgs.get(0) is not None:
        a0 = imgs[0]
        br = lambda im, x0, x1: (im[80:104, x0:x1, 2] - im[80:104, x0:x1, 0]).mean()   # azul - rojo (el avion es azul)
        fuera = br(pn, 86, 94) - br(a0, 86, 94)
        ok(fuera > 8, 'primer plano: el avion desenfocado se extiende por fuera de su silueta (+%.1f de azul)' % fuera)
        dentro = br(a0, 96, 104) - br(pn, 96, 104)
        ok(dentro > 12, 'primer plano: por dentro del borde del avion se ve el fondo (-%.1f de azul)' % dentro)
        lejos = abs(br(pn, 40, 60) - br(a0, 40, 60))
        ok(lejos < 2, 'primer plano: lejos del avion el fondo enfocado no cambia (%.1f)' % lejos)

    # aviso en pantalla (v0.7): texto abajo en el centro sobre una caja oscura; con osd = 0 no sale
    po, _ = dibujar('aviso', 2, entorno={'LENSDOF_PRUEBA_AVISO': 'Helios 44-2  f/2.0'}, osd=1, strength=100, max_radius=5, **sinfx)
    pn0, _ = dibujar('sinaviso', 2, entorno={'LENSDOF_PRUEBA_AVISO': 'Helios 44-2  f/2.0'}, osd=0, strength=100, max_radius=5, **sinfx)
    if po is not None and pn0 is not None and imgs.get(1) is not None:
        caja = po[150:170, 90:230]
        dif = np.abs(po - imgs[1]).mean(axis=2)
        ok(dif[150:170, 90:230].mean() > 10 and caja.max() > 150 and np.median(caja) < 90,
           'aviso en pantalla: letras claras sobre caja oscura (dif. %.1f, max %.0f, mediana %.0f)' % (dif[150:170, 90:230].mean(), caja.max(), np.median(caja)))
        ok(dif[:140].max() < 2, 'aviso en pantalla: el resto de la imagen no cambia (%.1f)' % dif[:140].max())
        ok(np.abs(pn0 - imgs[1]).max() < 2, 'osd = 0: no sale el aviso')

    # autofoco estable (v0.7): el avion desaparece 0,3 s de cada 0,5 s (tapado por el humo); con focus_hold se mantiene su
    # distancia y el enfoque no se va al fondo
    _, lgp = dibujar('parpadeo', 11, entorno={'LENSDOF_PARPADEO': '1'}, strength=100, max_radius=5, focus_hold=0.6, **sinfx)
    m = re.findall(r'enfoque ([\d.]+) m \(buscado ([\d.]+) m en (\w+)', lgp)
    ok(m and abs(float(m[-1][0]) - 30) < 1.5 and m[-1][2] == 'modelo',
       'autofoco estable: el avion que se tapa a ratos sigue enfocado (%s)' % (m[-1:] if m else lgp[-200:]))

    # punto del centro (v0.11.0): al pedirlo, el registro da la distancia de lo que hay en el centro (el avion, a 30 m)
    _, lgq = dibujar('punto', 2, entorno={'LENSDOF_PRUEBA_PUNTO': '1'}, strength=100, max_radius=5, **sinfx)
    mq = re.findall(r'punto del centro: ([\d.]+) m', lgq)
    ok(len(mq) == 1 and abs(float(mq[0]) - 30) < 1.5, 'punto del centro: una lectura, a la distancia del avion (%s)' % (mq or lgq[-200:]))

    # v0.11.2: un 'nan' en LensDOF.cfg se ignora (queda el valor de seguridad) y la imagen sale como siempre
    nn, lgn = dibujar('cfgnan', 2, strength='nan', max_radius=5, **sinfx)
    ok("'strength' no es un numero valido" in lgn, 'nan en LensDOF.cfg: el registro lo dice y se ignora')
    ok(nn is not None and np.isfinite(nn).all() and nn.max() > 50, 'nan en LensDOF.cfg: la imagen sale bien')

    # v0.11.3: coma decimal y BOM de UTF-8 en LensDOF.cfg
    _, lgk = dibujar('cfgcoma', 1, strength='1,5', _bom='max_radius = 3', **sinfx)
    ok('fuerza=1.50' in lgk, 'coma decimal en LensDOF.cfg: 1,5 se lee como 1.5')
    ok('radio=3.00%' in lgk and 'clave desconocida' not in lgk, 'LensDOF.cfg con BOM: la primera linea se lee')

    # aviso de que no funciona (v0.11.1): con un tone mapping que no reconoce, el registro lo dice y sale un cartel
    # rojo arriba en el centro de lo que se presenta; con el de siempre, o con warn = 0, no hay cartel
    es = {'LENSDOF_PRUEBA_BB': '1', 'LENSDOF_PRUEBA_SALUD': '500', 'LENSDOF_PRUEBA_W': '640', 'LENSDOF_PRUEBA_H': '360'}
    est = dict(es, LENSDOF_SIN_TONO='1')
    def cartel(im):
        return None if im is None else int(((im[10:70, 60:580, 0] > 150) & (im[10:70, 60:580, 1] < 80) & (im[10:70, 60:580, 2] < 80)).sum())
    a1, lga = dibujar('salud', 5, entorno=est, strength=100, max_radius=5, **sinfx)
    ok(lga.count('AVISO: LensDOF no esta funcionando: no reconoce el dibujo de DCS') == 1, 'aviso de que no funciona: una vez en el registro')
    ok(cartel(a1) is not None and cartel(a1) > 8000, 'aviso de que no funciona: cartel en pantalla (%s puntos rojos)' % cartel(a1))
    a2, lgb = dibujar('salud_bien', 5, entorno=es, strength=100, max_radius=5, **sinfx)
    ok('AVISO' not in lgb and cartel(a2) == 0, 'funcionando no hay aviso (%s puntos rojos)' % cartel(a2))
    a3, lgc = dibujar('salud_sin', 5, entorno=est, strength=100, max_radius=5, warn=0, **sinfx)
    ok('AVISO' in lgc and cartel(a3) == 0, 'con warn = 0 solo lo dice el registro (%s puntos rojos)' % cartel(a3))

    # luces puntuales desenfocadas (v0.8): con bokeh_sprites cada una se dibuja con el disco de la lente. Escena de 40 luces
    # sobre fondo oscuro; con el Trioplan el borde del disco es mas claro que su centro (aro) y la luz total se conserva
    lu = dict(strength=20, sensor_mm=100, max_radius=4, **sinfx)
    en = {'LENSDOF_ESCENA': 'luces', 'LENSDOF_PRUEBA_W': '640', 'LENSDOF_PRUEBA_H': '360'}
    s1, lgs = dibujar('luces1', 2, entorno=en, profile='Trioplan 100', bokeh_sprites=1, **lu)
    s0, _ = dibujar('luces0', 2, entorno=en, profile='Trioplan 100', bokeh_sprites=0, **lu)
    ok('error' not in lgs.lower().replace('errores 0', ''), 'luces con su disco: registro sin errores')
    if s1 is not None and s0 is not None:
        hdr = lambda x: (x / 255.0) / np.maximum(1.0 - x / 255.0, 4e-3)
        e1, e0 = hdr(s1).mean(), hdr(s0).mean()
        ok(0.6 < e1 / e0 < 1.6, 'luces con su disco: la luz total se parece a la de sin ellas (%.3f frente a %.3f)' % (e1, e0))
        g1, g0 = np.abs(np.diff(s1.mean(axis=2), axis=1)).mean(), np.abs(np.diff(s0.mean(axis=2), axis=1)).mean()
        ok(g1 > 1.15 * g0, 'luces con su disco: discos con borde definido (aro del Trioplan), contraste %.2f frente a %.2f' % (g1, g0))

    # primer plano con desenfoques muy distintos juntos (v0.9.1): una fila de aviones a 18..74 m, un ala muy cerca y un
    # cable fino. Un avion algo por delante del enfoque se ve igual de desenfocado junto al ala (donde el mosaico tiene el
    # radio grande del ala) que lejos de ella, y el cable, muy desenfocado, casi desaparece
    ef = {'LENSDOF_ESCENA': 'fila', 'LENSDOF_PRUEBA_W': '640', 'LENSDOF_PRUEBA_H': '360'}
    fl, lgf = dibujar('fila', 2, entorno=ef, profile='Moderno', focus_manual=34, strength=6, max_radius=5, **sinfx)
    fn, _ = dibujar('fila0', 2, entorno=ef, profile='Moderno', focus_manual=34, enabled=0, **sinfx)
    ok('error' not in lgf.lower().replace('errores 0', ''), 'fila de aviones: registro sin errores')
    if fl is not None and fn is not None:
        def fila(img):
            g = img.mean(axis=2)
            con = lambda x0, x1: np.abs(np.diff(g[int(0.74 * 360):int(0.77 * 360), int(x0 * 640):int(x1 * 640)], axis=1)).mean()
            cab = []
            for x in range(int(0.105 * 640), int(0.14 * 640)):
                y = int((0.6 - (x / 640.0 - 0.1) / 2) * 360)
                cab.append(max(abs(g[y + d, x] - 0.5 * (g[y - 9, x] + g[y + 9, x])) for d in (-2, -1, 0, 1, 2)))
            return con(0.30, 0.42), con(0.6, 0.9), max(cab)
        a1, b1, c1 = fila(fl)
        a0, b0, c0 = fila(fn)
        ok(0.7 < a1 / max(b1, 1e-3) < 1.4, 'primer plano: el mismo desenfoque junto a algo muy desenfocado que lejos de ello (%.2f, %.2f)' % (a1, b1))
        ok(b1 < 0.5 * b0, 'primer plano: el avion de delante del enfoque esta desenfocado (%.2f frente a %.2f)' % (b1, b0))
        ok(c1 < 0.2 * c0, 'un cable fino muy cerca casi desaparece (%.1f frente a %.1f)' % (c1, c0))

    # el borde borroso de lo muy cercano (el ala) se extiende tambien sobre lo que esta apenas delante del enfoque (el
    # avion a 18 m con el enfoque a 19 m): v0.9.2
    f2_, _ = dibujar('fila2', 2, entorno=ef, profile='Moderno', focus_manual=19, strength=20, max_radius=5, **sinfx)
    if f2_ is not None:
        gz = f2_[int(0.86 * 360):int(0.92 * 360), :, 2].mean(axis=0)
        xe = int(0.35 * 640)
        ala, avion, borde = gz[xe - 60:xe - 45].mean(), gz[400:500].mean(), gz[xe + 2:xe + 6].mean()
        ok(borde > avion + 0.3 * (ala - avion), 'el desenfoque de lo muy cercano se extiende sobre lo que esta apenas delante del enfoque (%.0f entre %.0f y %.0f)' % (borde, avion, ala))

    # historial (v0.10): la camara se desliza y el ala (muy cerca) va tapando una marca verde; con el historial, detras
    # del borde borroso del ala se ve la marca (lo que habia de verdad); sin el, el color de lo de al lado (rojo)
    eh = dict(ef, LENSDOF_CAMARA='1')
    h1, lgh = dibujar('hist1', 2.5, entorno=eh, profile='Moderno', focus_manual=34, strength=6, max_radius=5, history=1, **sinfx)
    h0, _ = dibujar('hist0', 2.5, entorno=eh, profile='Moderno', focus_manual=34, strength=6, max_radius=5, history=0, **sinfx)
    ok('error' not in lgh.lower().replace('errores 0', ''), 'historial: registro sin errores')
    if h1 is not None and h0 is not None:
        gr = lambda im: float((im[int(0.82 * 360):int(0.88 * 360), int(0.45 * 640):int(0.47 * 640), 1]
                               - im[int(0.82 * 360):int(0.88 * 360), int(0.45 * 640):int(0.47 * 640), 0]).mean())
        ok(gr(h1) > gr(h0) + 8, 'historial: detras del borde de lo cercano se ve lo que habia (verde - rojo %.1f frente a %.1f)' % (gr(h1), gr(h0)))
        lejos = np.abs(h1[40:200, 300:640] - h0[40:200, 300:640]).mean()
        ok(lejos < 0.5, 'historial: el resto de la imagen no cambia (%.2f)' % lejos)

    # Color Grading desactivado en DCS (v0.10.1): el tone mapping no lleva LUT; se reconoce por el bloom
    sl, lgl = dibujar('sinlut', 2, entorno={'LENSDOF_SIN_LUT': '1'}, strength=100, max_radius=5, **sinfx)
    ok('sin LUT (Color Grading desactivado; bloom en t2)' in lgl, 'tone mapping sin LUT encontrado')
    cl, _ = dibujar('conlut', 2, strength=100, max_radius=5, **sinfx)
    if sl is not None and cl is not None and imgs.get(0) is not None:
        ok(np.abs(sl - cl).mean() < 1.0 and np.abs(sl - imgs[0]).mean() > 3.0,
           'sin LUT: el efecto se aplica igual que con ella (diferencia %.2f; con la imagen sin efecto %.2f)' % (np.abs(sl - cl).mean(), np.abs(sl - imgs[0]).mean()))

    # catadioptrico (v0.9): las luces desenfocadas son rosquillas (zonas oscuras rodeadas de luz); sin espejo, discos llenos
    # (con poco ojo de gato: con el del perfil, hacia los bordes son medias lunas, v0.10.8, y no encierran un hueco)
    c1, _ = dibujar('cata1', 2, entorno=en, profile='Prueba', perfil=('Kase Reflex 200', dict(cateye=0.15)), **lu)
    c0, _ = dibujar('cata0', 2, entorno=en, profile='Prueba', perfil=('Kase Reflex 200', dict(obstruction=0, cateye=0.15)), **lu)
    cm, _ = dibujar('cata2', 2, entorno=en, profile='Kase Reflex 200', **lu)
    if c1 is not None and c0 is not None:
        try:
            from scipy import ndimage

            def huecos(img):
                m = img.mean(axis=2) > 90
                m[136:232, 184:406] = False            # sin el avion enfocado (su ajedrezado tiene huecos)
                return int((ndimage.binary_fill_holes(m) & ~m).sum())
            h1, h0 = huecos(c1), huecos(c0)
            ok(h1 > 150 and h1 > 5 * h0, 'catadioptrico: discos en rosquilla (%d px de hueco frente a %d sin espejo)' % (h1, h0))
            if cm is not None:
                hm = huecos(cm)
                ok(hm < 0.8 * h1, 'catadioptrico: con el ojo de gato del perfil, medias lunas (menos huecos cerrados: %d frente a %d)' % (hm, h1))
        except ImportError:
            print('aviso: sin scipy no se prueba la rosquilla')

    # efectos de lente (perfil Anamorfico): sin efectos frente a efectos al doble. Cada destello se prueba aparte con el
    # perfil [Prueba] (copia del Anamorfico con los otros apagados)
    base = dict(strength=100, max_radius=5, vignette=0, ca_lateral=0, breathing=0)
    f0, _ = dibujar('fx0', 2, profile='Anamorfico', strength=100, max_radius=5, **sinfx)
    f1, log1 = dibujar('fx1', 2, profile='Anamorfico', strength=100, max_radius=5, vignette=2, ca_lateral=2, flare=2, breathing=2)
    f2, _ = dibujar('fx2', 2, profile='Prueba', perfil=('Anamorfico', dict(ghosts=0, veil=0)), flare=2, **base)
    ok('error' not in log1.lower().replace('errores 0', ''), 'efectos: registro sin errores')
    ok(re.search(r'esquema optico 3, tratamiento 1: 16 fantasmas; el mas brillante en -0\.70 x', log1) is not None,
       'registro: fantasmas del esquema optico y los puestos a mano')
    if f0 is not None and f1 is not None and f2 is not None:
        ok(np.isfinite(f1).all() and f1.max() > 0, 'efectos: imagen valida')
        fvg, _ = dibujar('fxv', 2, profile='Anamorfico', strength=100, max_radius=5, vignette=2, ca_lateral=0, flare=0, breathing=0)
        rc = fvg[158:178, 298:318].mean() / max(f0[158:178, 298:318].mean(), 1e-3)   # esquina de abajo a la derecha
        rm = fvg[85:95, 140:180].mean() / max(f0[85:95, 140:180].mean(), 1e-3)
        ok(rc < 0.85 and rm > 0.9, 'vineteo: esquinas mas oscuras (%.2f) y el centro casi igual (%.2f)' % (rc, rm))
        # la luz esta en x 256-261, y 36-41: raya horizontal a su izquierda, no encima ni debajo
        hz = (f2[36:42, 200:240].mean() - f0[36:42, 200:240].mean())
        vt = (f2[0:20, 250:268].mean() - f0[0:20, 250:268].mean())
        ok(hz > 3.0, 'raya anamorfica: la luz se alarga en horizontal (+%.1f)' % hz)
        ok(vt < hz * 0.5, 'raya anamorfica: no en vertical (+%.1f)' % vt)
        d = (f2[37:41, 125:160] - f0[37:41, 125:160]).mean(axis=(0, 1))
        ok(d[0] > d[2] * 1.15, 'raya anamorfica calida (streak_tint): mas rojo que azul (%.0f, %.0f)' % (d[0], d[2]))
        # la raya no tiene huecos: a la izquierda de la luz (y fuera de su disco desenfocado) el brillo baja sin saltos
        prof = (f2[38, 120:244] - f0[38, 120:244]).mean(axis=1)
        salto = np.abs(np.diff(prof)).max()
        ok(salto < 6.0, 'raya anamorfica continua (salto maximo %.1f entre pixeles)' % salto)
        # un reflejo grande y muy claro (como el sol en la cabina) no da destellos: debajo de el no cambia
        nb = np.abs(f2[50:60, 20:110] - f0[50:60, 20:110]).mean()
        ok(nb < 8.0, 'un reflejo grande no da destellos (diferencia %.1f)' % nb)
        # fantasmas: el puesto a mano del perfil esta a -0,7 x la posicion del sol (uv 0.81, 0.21 -> x 91, y 126); lejos de
        # la linea sol-centro no hay nada
        fg, _ = dibujar('fxg', 2, profile='Prueba', perfil=('Anamorfico', dict(streak=0, veil=0)), flare=2, **base)
        if fg is not None:
            dg = (fg[122:130, 84:98] - f0[122:130, 84:98]).mean()
            dl = np.abs(fg[160:178, 5:40] - f0[160:178, 5:40]).mean()
            ds = (fg[20:30, 262:290] - f0[20:30, 262:290]).mean()
            ok(dg > 10.0, 'fantasma al otro lado del centro respecto al sol (+%.1f)' % dg)
            ok(dl < 1.0, 'lejos de la linea sol-centro no hay fantasmas (%.1f)' % dl)
            ok(ds > 5.0, 'fantasmas del esquema optico junto al sol (+%.1f)' % ds)
        # los fantasmas van con el sol de DCS (gSunDirV): con el sol en una zona oscura no hay fantasmas
        f3, _ = dibujar('fx3', 2, sol=(0.2, 0.85), profile='Prueba', perfil=('Anamorfico', dict(streak=0, veil=0)), flare=2, **base)
        if f3 is not None:
            d3 = np.abs(f3[122:130, 84:98] - f0[122:130, 84:98]).mean()
            ok(d3 < 1.0, 'fantasmas desde la direccion del sol de DCS: sol tapado / fuera de la luz, sin fantasmas (%.1f)' % d3)
        # velo: resplandor alrededor del sol y negros levantados en toda la imagen
        fv, _ = dibujar('fxve', 2, profile='Prueba', perfil=('Anamorfico', dict(streak=0, ghosts=0)), flare=2, **base)
        if fv is not None:
            lejos, cerca = (fv - f0)[140:175, 20:300].mean(), (fv - f0)[60:70, 225:235].mean()
            ok(lejos > 2.0 and cerca > 2.0 * lejos, 'velo: negros levantados (+%.1f) y resplandor junto al sol (+%.1f)' % (lejos, cerca))
        # estrella de difraccion: 6 laminas rectas dan 6 puntas (una hacia abajo desde el sol); entre dos puntas, nada
        pe = ('Moderno', dict(ghosts=0, veil=0, blades=6, roundness=0, open_round=0, star=2))
        ft, _ = dibujar('fxs', 2, profile='Prueba', perfil=pe, flare=2, **base)
        fm, _ = dibujar('fxm', 2, profile='Prueba', perfil=pe, flare=0, **base)
        if ft is not None and fm is not None:
            pu, la = (ft - fm)[60:85, 257:261].mean(), np.abs(ft - fm)[60:85, 238:246].mean()
            ok(pu > 8.0 and la < 0.15 * pu, 'estrella de difraccion: punta bajo el sol (+%.1f) y nada entre puntas (%.1f)' % (pu, la))
        # v0.10.17: sin el sol de DCS (detras de la camara) los destellos siguen a la luz mas fuerte, pero sin estrella
        ns = dict(LENSDOF_SIN_SOL='1')
        gt, _ = dibujar('fxs_ns', 2, entorno=ns, profile='Prueba', perfil=pe, flare=2, **base)
        gm, _ = dibujar('fxm_ns', 2, entorno=ns, profile='Prueba', perfil=pe, flare=0, **base)
        if gt is not None and gm is not None:
            pn = np.abs(gt - gm)[60:85, 257:261].mean()
            ok(pn < 1.0, 'sin el sol (luz que no es el sol), sin estrella (%.1f)' % pn)
        # v0.10.18: ... ni fantasmas ni velo: los destellos solo los da el sol
        hg, _ = dibujar('fxg_ns', 2, entorno=ns, profile='Prueba', perfil=('Anamorfico', dict(streak=0)), flare=2, **base)
        if hg is not None:
            dn = np.abs(hg - f0).mean()
            ok(dn < 0.5, 'sin el sol, ni fantasmas ni velo (%.2f)' % dn)

        def ancho(img):
            row = img[90]
            blue = np.nonzero(row[:, 2] > row[:, 0] * 1.4 + 10)[0]
            return (blue.max() - blue.min()) if len(blue) else 0
        fb, _ = dibujar('fxb', 2, profile='Anamorfico', strength=100, max_radius=5, vignette=0, ca_lateral=0, flare=0, breathing=2)
        w0, w1 = ancho(f0), ancho(fb if fb is not None else f0)
        ok(w1 >= w0 + 2, 'respiracion de foco: el avion enfocado de cerca se ve mas grande (%d -> %d px)' % (w0, w1))
        try:
            from PIL import Image
            out = os.path.join(ROOT, 'dist', 'wine')
            os.makedirs(out, exist_ok=True)
            Image.fromarray(np.concatenate([f0, f1], axis=1).astype(np.uint8)).save(os.path.join(out, 'efectos.png'))
        except Exception:
            pass
finally:
    shutil.rmtree(T, ignore_errors=True)

print('%d fallos' % len(fallos))
sys.exit(1 if fallos else 0)
