# dev/

Fuentes, pruebas y scripts de trabajo. No se incluye en el paquete publicado.

- `release.sh X.Y.Z [--sin-pruebas]` — comprueba que la versión coincide en `VERSION`, `es/LEEME.md`, `es/README.txt`,
  `CHANGELOG.md` y `native/lensdof.c`, revisa la sintaxis, pasa las pruebas de `tests/` y crea
  `dist/DCS-Depth-of-Field.zip` (Mod-Archive de OvGME, validado con `ovgme.py`).
- `native/` — la DLL LensDOF: `lensdof.c`, MinHook, `build.sh` (compila y deja la DLL en `es/`), `check_hlsl.sh`
  (shaders con glslang) y `sello.py` (huella de las fuentes).
- `wine/` — pruebas de la DLL de verdad en Wine (`preparar.sh` instala y descarga lo necesario; `prueba_d3d.c` imita
  el dibujo de DCS; `prueba_api.lua` prueba la API de Lua). Las lanza `tests/t_wine.py`.
- `configurador/` — `construir.py` genera `es/DCS-Depth-of-Field-Configurador.html` desde `plantilla.html` y `esquema.py`.
- `simulador/bokeh.py` — copia en numpy de los shaders; saca imágenes de los perfiles (`dist/simulador/`).
- `camera6dof/` — parche propuesto para Camera6DOF (enfoque al avión y Touch Portal) y su LEEME.
- `sonda/` — DLL de diagnóstico del orden de dibujo de DCS (histórico, no se publica).
- `ovgme.py ZIP [versión]` — comprueba que el zip es un Mod-Archive de OvGME válido.
- `tests/` — pruebas (`t_*.py`), se ejecutan todas con `release.sh`. `t_paquete.py`: la DLL (exporta
  `luaopen_lensdof`, sin dependencias, al día con sus fuentes), codificaciones, claves de `LensDOF.cfg` y shaders.
- `notas_release.py X.Y.Z` — notas de la Release (la sección del CHANGELOG con cada párrafo en una línea, porque GitHub
  respeta los saltos de línea); la usa el workflow de Releases.
