# dev/

Fuentes, pruebas y scripts de trabajo. No se incluye en el paquete publicado.

- `release.sh X.Y.Z [--sin-pruebas]` — comprueba que la versión coincide en `VERSION`, `es/LEEME.md`, `es/README.txt`,
  `CHANGELOG.md` y `native/lensdof.c`, revisa la sintaxis, pasa las pruebas de `tests/` y crea
  `dist/DCS-Depth-of-Field.zip` (Mod-Archive de OvGME, validado con `ovgme.py`).
- `native/` — la DLL LensDOF: `lensdof.c`, MinHook, `build.sh` (compila y deja la DLL en `es/`), `check_hlsl.sh`
  (shaders con glslang) y `sello.py` (huella de las fuentes).
- `sonda/` — DLL de diagnóstico del orden de dibujo de DCS (histórico, no se publica).
- `ovgme.py ZIP [versión]` — comprueba que el zip es un Mod-Archive de OvGME válido.
- `tests/` — pruebas (`t_*.py`), se ejecutan todas con `release.sh`. `t_paquete.py`: la DLL (exporta
  `luaopen_lensdof`, sin dependencias, al día con sus fuentes), codificaciones, claves de `LensDOF.cfg` y shaders.
- `notas_release.py X.Y.Z` — notas de la Release (la sección del CHANGELOG con cada párrafo en una línea, porque GitHub
  respeta los saltos de línea); la usa el workflow de Releases.
