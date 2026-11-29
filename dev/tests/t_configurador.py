# -*- coding: utf-8 -*-
"""Configurador (es/DCS-Depth-of-Field-Configurador.html):
- esta al dia con plantilla, esquema y los .cfg del paquete; sus claves son las que entiende la DLL;
- su logica (bloque <script id="nucleo">) en Node: lee y vuelve a escribir los .cfg del paquete sin cambiar ni un byte,
  los cambios salen en ASCII y CRLF y conservan los comentarios, y la forma del bokeh y los ajustes por diafragma son
  los del simulador (= los del shader);
- la pagina en Chromium (Playwright, si esta): sin errores, cambia un ajuste y un perfil, crea uno nuevo y descarga."""
import json
import math
import os
import random
import re
import shutil
import subprocess
import sys
import tempfile

AQUI = os.path.dirname(os.path.abspath(__file__))
RAIZ = os.path.normpath(os.path.join(AQUI, '..', '..'))
sys.path.insert(0, os.path.join(RAIZ, 'dev', 'configurador'))
sys.path.insert(0, os.path.join(RAIZ, 'dev', 'simulador'))
import esquema  # noqa: E402
import bokeh as B  # noqa: E402

LENS = os.path.join(RAIZ, 'es', 'DCS-Depth-of-Field', 'Scripts', 'LensDOF')
HTML = os.path.join(RAIZ, 'es', 'DCS-Depth-of-Field-Configurador.html')
fallos = []


def ok(cond, msg):
    print(('  ok  ' if cond else 'FALLO ') + msg)
    if not cond:
        fallos.append(msg)


r = subprocess.run([sys.executable, os.path.join(RAIZ, 'dev', 'configurador', 'construir.py'), '--comprobar'])
ok(r.returncode == 0, 'configurador al dia')
html = open(HTML, encoding='utf-8').read()
ok(not re.search(r'__(ESQUEMA|CFG|PERFILES|VERSION)__', html), 'sin marcadores sin rellenar')

src = open(os.path.join(RAIZ, 'dev', 'native', 'lensdof.c')).read()
kc = set(re.findall(r'!strcmp\(key, "(\w+)"\)\) c\.', src)) | {'profile'}
kp = set(re.findall(r'!strcmp\(key, "(\w+)"\)\) cur->', src))
ka = {it['k'] for s in esquema.AJUSTES for it in s[2]}
kpe = {it['k'] for s in esquema.PERFILES for it in s[1]}
ok(ka == kc, 'claves de los ajustes = las de la DLL (%s)' % sorted(ka ^ kc))
ok(kpe == kp and set(esquema.PERFIL_DEF) == kp, 'claves de los perfiles = las de la DLL (%s)' % sorted((kpe | set(esquema.PERFIL_DEF)) ^ kp))

# controles: cada tecla de la DLL esta en la tabla y al reves
teclas_c = {'Ctrl+Mayús+' + k for k in re.findall(r'keyEdge\(\d+, VK_(F\d+)\)', src)}
teclas_t = {r[0] for g in esquema.CONTROLES for r in g[2] if r[0].startswith('Ctrl+')}
ok(teclas_c and teclas_c == teclas_t, 'tabla de controles = teclas de la DLL (%s)' % sorted(teclas_c ^ teclas_t))
leeme = open(os.path.join(RAIZ, 'es', 'LEEME.md'), encoding='utf-8').read()
ok(all(k.replace('Ctrl+Mayús+', '') in leeme for k in teclas_c), 'las teclas estan tambien en el LEEME')

node = shutil.which('node')
if not node:
    print('aviso: sin node no se prueba la logica')
else:
    T = tempfile.mkdtemp(prefix='lensdof_cfg_')
    nucleo = re.search(r'<script id="nucleo">(.*?)</script>', html, re.S).group(1)
    open(os.path.join(T, 'nucleo.js'), 'w', encoding='utf-8').write(nucleo)
    rnd = random.Random(3)
    pts = [[rnd.uniform(-1, 1), rnd.uniform(-1, 1), rnd.uniform(-0.9, 0.9), rnd.uniform(-0.5, 0.5)] for _ in range(200)]
    pts = [[dx / math.hypot(dx, dy), dy / math.hypot(dx, dy), sx, sy] for dx, dy, sx, sy in pts]
    prof = B.perfiles()
    casos = [(n, f) for n in prof for f in (0, 2.8, 5.6, 11)]
    json.dump({'pts': pts, 'casos': casos}, open(os.path.join(T, 'datos.json'), 'w'))
    prueba = r"""
const N = require('./nucleo.js'), fs = require('fs');
const D = JSON.parse(fs.readFileSync('datos.json'));
const cfg = fs.readFileSync(process.argv[2], 'latin1'), perf = fs.readFileSync(process.argv[3], 'latin1');
const out = {};
out.cfgIgual = N.writeCfg(cfg, N.parseCfg(cfg)) === cfg;
out.perfIgual = N.writeProfiles(N.parseProfiles(perf)) === perf;
const v = N.parseCfg(cfg); v.fnumber = '2.8'; v.profile = 'Helios 44-2'; v.nueva_clave = '1';
out.cfgCambio = N.writeCfg(cfg, v);
const P = N.parseProfiles(perf);
const h = P.list.find(p => p.name === 'Helios 44-2');
N.profSet(h, 'cateye', '0.6'); N.profSet(h, 'streak', '0.5');
N.profSetDesc(h, 'Helios con más remolino');
P.list.push({ name: N.asciiName('Nuevo «ñandú» [x]'), lines: [{ text: '; nuevo' }] });
N.profSet(P.list[P.list.length - 1], 'fopen', '1.8'); N.profSet(P.list[P.list.length - 1], 'blades', '7');
out.perfCambio = N.writeProfiles(P);
out.nombre = P.list[P.list.length - 1].name;
// forma y ajustes por diafragma con los perfiles del paquete
const pv = {};
N.parseProfiles(perf).list.forEach(p => { const o = {}; p.lines.forEach(l => { if (l.k) o[l.k] = parseFloat(l.raw); }); pv[p.name] = o; });
out.params = D.casos.map(([n, f]) => {
  const d = Object.assign({fopen:1.4,blades:9,rotation:0,roundness:1,open_round:1,squeeze:1,rim_front:0,rim_back:0,cateye:0,field:0,ca:0,highlight:0,glow:0,vignette:0,ca_lat:0,ghosts:0,streak:0,streak_len:0.3,breathing:0,swirl:0,rim_width:0.4,core_back:0,core_front:0,optics:0,coating:2,focal:50,veil:0,star:0,streak_tint:0,ghost_a_pos:0,ghost_a_size:0,ghost_a_gain:0,ghost_a_tint:0,ghost_b_pos:0,ghost_b_size:0,ghost_b_gain:0,ghost_b_tint:0,obstruction:0,fixed:0}, pv[n]);
  const L = N.lensParams(d, f);
  return [L, D.pts.map(q => N.shapeR(q[0], q[1], q[2], q[3], L)), N.ghostsOf(L).map(g => [g.k, g.radius, g.clipK, g.clipR])];
});
// v0.11.3: BOM y fines de linea, descripciones de varias lineas, claves repetidas
out.bomCfg = N.writeCfg('\uFEFF' + cfg, Object.assign(N.parseCfg('\uFEFF' + cfg), { enabled: '0' }));
out.bomPerf = N.parseProfiles('\uFEFF' + perf).list.length;
out.crPerf = N.parseProfiles(perf.replace(/\r\n/g, '\r')).list.length;
const P4 = N.parseProfiles(perf), pen = P4.list.find(p => p.name === 'Pentacon 135');
out.descPen = N.profDesc(pen);
N.profSetDesc(pen, out.descPen);                       // sin cambios: no toca nada
out.descIgual = N.writeProfiles(P4) === perf;
N.profSetDesc(pen, 'Uno; dos # tres. ' + 'palabra '.repeat(40));
out.descLineas = pen.lines.filter(l => !l.k && /^;/.test(l.text || '')).map(l => l.text);
out.descVuelta = N.profDesc(pen);
const P5 = N.parseProfiles('[A]\r\nfopen = 2\r\nblades = 5\r\nfopen = 4\r\n');
N.profSet(P5.list[0], 'fopen', '2.8');
out.dup = N.writeProfiles(P5);
out.fmt = [N.fmt(2.80000001, 0.1), N.fmt(0.0005, 0.0001), N.fmt(64, 8), N.fmt(-0.0, 0.1), N.fmt(1, 0.05)];
console.log(JSON.stringify(out));
"""
    open(os.path.join(T, 'prueba.js'), 'w').write(prueba)
    r = subprocess.run([node, 'prueba.js', os.path.join(LENS, 'LensDOF.cfg'), os.path.join(LENS, 'LensDOF_perfiles.cfg')],
                       cwd=T, capture_output=True, text=True)
    if r.returncode != 0:
        ok(False, 'node: ' + r.stderr[-500:])
    else:
        o = json.loads(r.stdout)
        ok(o['bomCfg'].count('enabled') == open(os.path.join(LENS, 'LensDOF.cfg')).read().count('enabled')
           and re.search(r'(?m)^enabled\s*=\s*0', o['bomCfg']), 'LensDOF.cfg con BOM: la primera clave se cambia en su sitio, no se repite al final')
        ok(o['bomPerf'] == len(prof) and o['crPerf'] == len(prof), 'perfiles con BOM o con fines de linea CR: no se pierde ninguno (%d, %d)' % (o['bomPerf'], o['crPerf']))
        ok('fondo cremoso' in o['descPen'] and 'circulo grande' in o['descPen'], 'descripcion de dos lineas: se lee entera')
        ok(o['descIgual'], 'descripcion sin cambios: el archivo queda igual')
        ok(len(o['descLineas']) >= 3 and all(len(l) <= 118 for l in o['descLineas']) and 'Uno; dos # tres.' in o['descLineas'][0]
           and o['descVuelta'].startswith('Uno; dos # tres. palabra'), 'descripcion larga: en varias lineas, con su ; y sin lineas huerfanas (%d)' % len(o['descLineas']))
        ok(o['dup'].count('2.8') == 2 and '= 4' not in o['dup'] and '= 2\r' not in o['dup'], 'clave repetida en un perfil: se cambian todas')
        ok(o['cfgIgual'], 'LensDOF.cfg del paquete: leer y escribir no cambia nada')
        ok(o['perfIgual'], 'LensDOF_perfiles.cfg del paquete: leer y escribir no cambia nada')
        c = o['cfgCambio']
        ok(re.search(r'(?m)^fnumber\s*=\s*2\.8\s+; numero f', c) is not None, 'cambio en LensDOF.cfg con su comentario')
        ok(re.search(r'(?m)^profile\s*=\s*Helios 44-2\s+; perfil de lente', c) is not None, 'perfil con espacios en LensDOF.cfg')
        ok('nueva_clave = 1' in c and '\n' not in c.replace('\r\n', ''), 'clave nueva al final y todo en CRLF')
        pc = o['perfCambio']
        ok(all(ord(ch) < 128 for ch in pc) and '\n' not in pc.replace('\r\n', ''), 'perfiles: ASCII y CRLF')
        ok(o['nombre'] == 'Nuevo nandu x', 'nombre de perfil limpio para DCS (%s)' % o['nombre'])
        p2 = os.path.join(T, 'LensDOF_perfiles.cfg')
        open(p2, 'w', newline='').write(pc)
        P2 = B.perfiles(p2)
        ok(P2['Helios 44-2']['cateye'] == 0.6 and P2['Helios 44-2']['streak'] == 0.5 and P2['Helios 44-2']['field'] == 0.4,
           'el perfil cambiado se lee bien (cateye, streak y lo demas igual)')
        ok(P2.get('Nuevo nandu x', {}).get('blades') == 7 and P2['Nuevo nandu x']['fopen'] == 1.8, 'el perfil nuevo se lee bien')
        ok('; Helios con mas remolino' in pc, 'descripcion del perfil (sin acentos)')
        dif = 0.0
        pdif = 0.0
        for (n, f), (L, rs, gs) in zip(casos, o['params']):
            Lp = B.params(prof[n], f)
            for k in ('f', 'round', 'rimF', 'rimB', 'cat', 'ca', 'glow', 'swirl', 'rimW', 'coreB', 'coreF', 'obs'):
                pdif = max(pdif, abs(Lp[k] - L[k]))
            Lq = dict(Lp)
            for (dx, dy, sx, sy), rv in zip(pts, rs):
                import numpy as np
                rp = float(B.shapeR(np.array(dx), np.array(dy), sx, sy, Lq))
                dif = max(dif, abs(rp - rv))
        ok(pdif < 1e-9, 'ajustes por diafragma iguales a los del simulador (dif. %.2g)' % pdif)
        ok(dif < 1e-9, 'forma del bokeh igual a la del simulador / shader (dif. %.2g)' % dif)
        ok(o['fmt'] == ['2.8', '0.0005', '64', '0', '1'], 'formato de los numeros %s' % o['fmt'])
    shutil.rmtree(T, ignore_errors=True)

# la pagina en Chromium
try:
    from playwright.sync_api import sync_playwright
except ImportError:
    sync_playwright = None
if sync_playwright is None:
    print('aviso: sin Playwright no se prueba la pagina')
else:
    with sync_playwright() as p:
        try:
            br = p.chromium.launch()
        except Exception as e:
            br = None
            print('aviso: sin Chromium no se prueba la pagina (%s)' % str(e)[:80])
        if br:
            errores = []
            pg = br.new_page(accept_downloads=True)
            dialogos = []
            pg.on('dialog', lambda d: (dialogos.append(d.message), d.accept()))
            pg.on('pageerror', lambda e: errores.append(str(e)))
            pg.on('console', lambda m: errores.append(m.text) if m.type == 'error' else None)
            pg.goto('file://' + HTML)
            ok(pg.locator('.row[data-k=fnumber]').count() == 1, 'pestaña Ajustes con sus campos')
            pg.fill('.row[data-k=fnumber] input[type=number]', '2.8')
            pg.dispatch_event('.row[data-k=fnumber] input[type=number]', 'change')
            ok(pg.locator('.row[data-k=fnumber].changed').count() == 1 and pg.is_visible('#dotAj'), 'el cambio queda marcado')
            pg.select_option('.row[data-k=profile] select', 'Trioplan 100')
            # v0.11.3: caja vacia o texto que no es un numero no cambia el valor; la coma decimal vale
            pg.fill('.row[data-k=strength] input[type=number]', '')
            pg.dispatch_event('.row[data-k=strength] input[type=number]', 'change')
            ok(pg.input_value('.row[data-k=strength] input[type=number]') == '1.0' and pg.locator('.row[data-k=strength].changed').count() == 0,
               'caja vacia: el valor no cambia')
            with pg.expect_download() as d:
                pg.click('#btnDescargar')
            ok(len(dialogos) == 1 and 'No has abierto tu LensDOF.cfg' in dialogos[0], 'descargar sin haber abierto el archivo: pide confirmacion')
            txt = open(d.value.path(), newline='').read()
            ok(d.value.suggested_filename == 'LensDOF.cfg' and re.search(r'(?m)^fnumber\s*=\s*2\.8', txt)
               and re.search(r'(?m)^profile\s*=\s*Trioplan 100', txt), 'descarga LensDOF.cfg con los cambios')
            pg.click('#tabPf')
            ok(pg.locator('#plist button').count() >= 5, 'pestaña Perfiles con la lista')
            pg.click('#plist button:has-text("Supertele 600")')
            ok(pg.input_value('.row[data-k=focal] input[type=range]') == '600', 'Supertele 600: la focal de 600 cabe en el control')
            pg.click('#plist button:has-text("Trioplan 100")')
            ok(pg.input_value('.row[data-k=ca] input[type=range]') == '-0.06', 'Trioplan: ca negativo en el control')
            pg.click('#plist button:has-text("Helios 44-2")')
            pg.fill('.row[data-k=cateye] input[type=number]', '0.8')
            pg.dispatch_event('.row[data-k=cateye] input[type=number]', 'change')
            pg.click('#pNuevo')
            pg.fill('#pNombre', 'Mi lente')
            pg.dispatch_event('#pNombre', 'change')
            pg.fill('.row[data-k=blades] input[type=number]', '5')
            pg.dispatch_event('.row[data-k=blades] input[type=number]', 'change')
            lit = pg.evaluate("""() => { const c = document.getElementById('prev'); const d = c.getContext('2d').getImageData(0, 0, c.width, c.height).data;
                let s = 0; for (let i = 0; i < d.length; i += 4) s += d[i] + d[i+1] + d[i+2]; return s / (d.length / 4); }""")
            ok(lit > 20, 'vista previa dibujada (brillo medio %.0f)' % lit)
            with pg.expect_download() as d:
                pg.click('#btnDescargar')
            ok(len(dialogos) == 2 and 'LensDOF_perfiles.cfg' in dialogos[1], 'perfiles sin abrir: tambien pide confirmacion')
            T2 = tempfile.mkdtemp(prefix='lensdof_cfg_')
            dst = os.path.join(T2, 'LensDOF_perfiles.cfg')
            shutil.copy(d.value.path(), dst)
            P3 = B.perfiles(dst)
            ok(d.value.suggested_filename == 'LensDOF_perfiles.cfg' and P3['Helios 44-2']['cateye'] == 0.8
               and P3.get('Mi lente', {}).get('blades') == 5, 'descarga LensDOF_perfiles.cfg con el cambio y el perfil nuevo')
            # abrir un archivo propio
            pg.set_input_files('#archivo', files=[{'name': 'LensDOF.cfg', 'mimeType': 'text/plain',
                                                   'buffer': open(os.path.join(LENS, 'LensDOF.cfg'), 'rb').read().replace(b'fnumber      = 0 ', b'fnumber      = 8.0')}])
            pg.wait_for_timeout(300)
            ok(pg.input_value('.row[data-k=fnumber] input[type=number]') == '8.0' or pg.input_value('.row[data-k=fnumber] input[type=number]') == '8',
               'abrir LensDOF.cfg propio')
            with pg.expect_download() as d:
                pg.click('#btnDescargar')
            ok(len(dialogos) == 2, 'con el archivo abierto se descarga sin preguntar')
            # ANSI (Windows-1252) con coma decimal y una clave que falta; archivo vacio
            ansi = open(os.path.join(LENS, 'LensDOF.cfg'), 'rb').read().replace(b'strength     = 1.0', b'strength     = 1,5').replace(b'; 1 = efecto encendido', b'; a\xf1o')
            ansi = re.sub(rb'(?m)^samples\s*=.*\r\n', b'', ansi)
            pg.set_input_files('#archivo', files=[{'name': 'LensDOF.cfg', 'mimeType': 'text/plain', 'buffer': ansi}])
            pg.wait_for_timeout(300)
            ok(pg.input_value('.row[data-k=strength] input[type=range]') == '1.5', 'coma decimal: 1,5 se lee como 1.5')
            ok(pg.input_value('.row[data-k=samples] input[type=number]') == '64', 'clave que falta: se ve el valor del paquete')
            with pg.expect_download() as d:
                pg.click('#btnDescargar')
            txt = open(d.value.path(), 'rb').read()
            ok(b'; a\xc3\xb1o' in txt and b'\xef\xbf\xbd' not in txt and b'samples' not in txt, 'archivo ANSI: no se estropea y no se anade lo que no se toca')
            pg.set_input_files('#archivo', files=[{'name': 'LensDOF.cfg', 'mimeType': 'text/plain', 'buffer': b''}])
            pg.wait_for_timeout(300)
            ok(pg.input_value('.row[data-k=strength] input[type=range]') == '1.5', 'archivo vacio: no sustituye a lo abierto')
            # borrar el perfil que usa LensDOF.cfg y limite de 32
            pg.click('#tabPf')
            usado = pg.evaluate("() => S.cfg.profile")
            pg.click('#plist button:has-text("%s")' % usado)
            pg.click('#pBorrar')
            ok(pg.evaluate("() => S.cfg.profile") in pg.evaluate("() => S.perf.list.map(p => p.name)") and pg.evaluate("() => S.cfg.profile") != usado,
               'borrar el perfil en uso: LensDOF.cfg pasa a otro que existe')
            for _ in range(40):
                pg.click('#pDup')
            ok(pg.locator('#plist button').count() == 32, 'no deja pasar de 32 perfiles')
            shutil.rmtree(T2, ignore_errors=True)
            pg.click('#tabCt')
            filas = pg.locator('#panelCt table.ctl-t tbody tr').count()
            ok(filas == sum(len(g[2]) for g in esquema.CONTROLES) and pg.locator('#panelCt kbd').count() >= 18
               and not pg.is_visible('#btnDescargar'), 'pestaña Controles con la tabla (%d filas)' % filas)
            ok(not errores, 'sin errores en la pagina %s' % errores[:3])
            br.close()

print('%d fallos' % len(fallos))
sys.exit(1 if fallos else 0)
