# -*- coding: utf-8 -*-
"""Notas de las Releases (dev/notas_release.py): cada version del CHANGELOG sale con los parrafos en una linea."""
import os
import sys

AQUI = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(AQUI, '..'))
import notas_release as nr  # noqa: E402

fallos = []


def ok(cond, msg):
    print(('  ok  ' if cond else 'FALLO ') + msg)
    if not cond:
        fallos.append(msg)


txt = open(os.path.join(AQUI, '..', '..', 'CHANGELOG.md'), encoding='utf-8').read()
vers = [ln[4:].strip() for ln in txt.splitlines() if ln.startswith('## v')]
ok(len(vers) >= 1, 'versiones en el CHANGELOG: %s' % vers)
for v in vers:
    n = nr.notas(txt, v)
    lin = n.splitlines()
    cortadas = [x for x in lin if x.startswith('  ') and not x.strip().startswith(('-', '|', '`'))]
    ok(n.strip() and not cortadas and '## v' not in n, 'v%s: notas sin lineas cortadas (%d lineas)' % (v, len(lin)))
ok(nr.notas(txt, vers[0]) == nr.notas(txt, 'v' + vers[0]), 'acepta la version con y sin v')
prueba = '## v9.9.9\n\nUno\ndos.\n\n- punto\n  sigue\n- otro\n\n```\na\n  b\n```\n\n| a | b |\n| - | - |\n\n## v9.9.8\nx\n'
ok(nr.notas(prueba, '9.9.9').split('\n---')[0].strip() == 'Uno dos.\n\n- punto sigue\n- otro\n\n```\na\n  b\n```\n\n| a | b |\n| - | - |',
   'parrafos y puntos unidos; codigo y tablas intactos')
print('\n%d fallos' % len(fallos))
sys.exit(1 if fallos else 0)
