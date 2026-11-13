# dev/

Fuentes, pruebas y scripts de trabajo. No se incluye en el paquete publicado.

- `release.sh X.Y.Z [--sin-pruebas]` — comprueba que la versión coincide en `VERSION`, `es/LEEME.md` y `CHANGELOG.md`,
  revisa la sintaxis de los scripts Lua y Python de `es/`, pasa las pruebas de `dev/tests/` (si las hay) y crea
  `dist/DCS-Depth-of-Field_vX.Y.Z_ES.zip`.
- `tests/` — pruebas (`t_*.py`), se ejecutan todas con `release.sh`.
- `notas_release.py X.Y.Z` — notas de la Release (la sección del CHANGELOG con cada párrafo en una línea, porque GitHub
  respeta los saltos de línea); la usa el workflow de Releases.
