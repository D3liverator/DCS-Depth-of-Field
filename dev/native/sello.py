# -*- coding: utf-8 -*-
"""Huella (SHA-256) de las fuentes de lensdof.dll: lensdof.c y MinHook. build.sh la guarda en lensdof.dll.sello y
dev/tests/t_paquete.py comprueba que coincide (la DLL se compilo con las fuentes actuales)."""
import hashlib
import os

AQUI = os.path.dirname(os.path.abspath(__file__))
h = hashlib.sha256()
fuentes = ['lensdof.c'] + sorted(os.path.relpath(os.path.join(r, f), AQUI)
                                 for r, _, fs in os.walk(os.path.join(AQUI, 'minhook')) for f in fs if f.endswith(('.c', '.h')))
for f in fuentes:
    h.update(f.replace('\\', '/').encode())
    h.update(open(os.path.join(AQUI, f), 'rb').read().replace(b'\r\n', b'\n'))
print(h.hexdigest())
