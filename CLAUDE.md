# DCS-Depth-of-Field — instrucciones para Claude

Mod de profundidad de campo para **DCS World** (pendiente de definir). Autor: **Deliverator**.
El usuario (Arsen) habla en español: respuestas, textos del mod, LEEME y commits en **español**.

## Repos relacionados

- **Este repo** (`D3liverator/DCS-Depht-of-Field`, privado) es donde se trabaja: se modifica, se versiona y se publica.
- `D3liverator/DCS-Camera6DOF`, `D3liverator/DCS-Smoke-Mod` y `D3liverator/OBS-DCS-Streaming-tools` se pueden consultar
  como referencia, pero desde aquí **no** se hacen commits, ramas, tags ni pushes en ellos salvo que el usuario lo pida.

## Estructura

- `es/` — **lo que se publica** (el zip de cada Release es esta carpeta).
  - `LEEME.md` — instrucciones de instalación y uso para el usuario final.
  - `Saved Games/DCS/` — se copia en la carpeta Saved Games del usuario (`Scripts/`, `Config/`…).
- `dev/` — fuentes, pruebas y scripts de trabajo (ver `dev/README.md`). No se publica.
- `VERSION` — número de la versión actual (`X.Y.Z`).
- `CHANGELOG.md` — una entrada por versión; es también el texto de las notas de la Release.

## Reglas del código

- **Lua 5.1** (DCS): nada de `goto`, `//`, operadores de bits ni `table.unpack`. Comentarios y textos de log en Lua **sin
  acentos ni ñ** (ASCII). Todo lo que toque APIs de DCS va en `pcall`; un fallo del mod nunca debe romper DCS.
- Comprobar sintaxis: Lua con `texluac -p archivo.lua` (o `luac -p`); Python con `python3 -m py_compile`. `dev/release.sh`
  lo hace.

## Entorno del usuario

- DCS Stable en `M:\Juegos\DCS World`. Dos instancias: `Saved Games\DCS` y `Saved Games\DCS.instancia1`
  (`-w DCS.instancia1`), que comparten por *junction* `Scripts`, `Config\View\Bookmarks` y `Mods`; `Config` (resto) y
  `Logs` son de cada instancia. Juega en multijugador como espectador.

## Flujo de cada versión

1. Cambios en `es/` y `dev/`.
2. Subir la versión en `VERSION`, en el título de `es/LEEME.md` (`# DCS-Depth-of-Field vX.Y.Z`) y añadir la entrada
   `## vX.Y.Z` en `CHANGELOG.md` (qué cambia, qué reinstalar y qué probar).
3. `sh dev/release.sh X.Y.Z` (comprueba la versión, la sintaxis, pasa las pruebas y crea
   `dist/DCS-Depth-of-Field_vX.Y.Z_ES.zip`; `dist/` no se versiona).
4. Commit en `main` con mensaje `vX.Y.Z: resumen` y push de la rama. **Desde las sesiones de Claude no se pueden subir tags**
   (git y la API devuelven 403): la versión se publica lanzando el workflow, que crea el tag en el último commit de `main`:
   `gh api --method POST repos/D3liverator/DCS-Depht-of-Field/actions/workflows/release.yml/dispatches -f ref=main -f 'inputs[tag]=vX.Y.Z'`.
   (Si el usuario sube el tag él mismo o crea la Release desde la web, el workflow también se lanza solo.)
5. La Release la crea **GitHub Actions** (`.github/workflows/release.yml`) al lanzarlo o al llegar el tag (con o sin `v`),
   con el zip y la sección `## vX.Y.Z` del CHANGELOG como notas. Desde las sesiones de Claude no se pueden crear Releases
   por la API y `gh` solo funciona por REST (`gh api`); para comprobar que se publicó:
   `gh api repos/D3liverator/DCS-Depht-of-Field/releases/tags/vX.Y.Z --jq '.html_url, .assets[].name'` y, si no aparece,
   `gh api repos/D3liverator/DCS-Depht-of-Field/actions/runs --jq '.workflow_runs[0] | .status, .conclusion, .html_url'`.
   Para rehacer la Release de un tag ya publicado: `gh api --method POST
   repos/D3liverator/DCS-Depht-of-Field/actions/workflows/release.yml/dispatches -f ref=main -f 'inputs[tag]=vX.Y.Z'`
   (se construye desde `main`, así que solo vale para la versión actual). Para cambiar solo el título y las notas de una
   versión antigua, sin tocar su zip: lo mismo con `-f 'inputs[solo_notas]=true'`. Las notas salen de
   `dev/notas_release.py` (la sección del CHANGELOG con cada párrafo en una línea: GitHub respeta los saltos de línea).
6. Contestar al usuario con el enlace de la Release, un resumen de los cambios y lo que tiene que probar (y mandarle el zip
   por el chat).
