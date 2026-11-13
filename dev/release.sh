#!/bin/sh
# Prepara una version: comprueba que el numero coincide en todos los sitios, revisa la sintaxis de los scripts, pasa las
# pruebas y crea dist/DCS-Depth-of-Field_v<version>_ES.zip (carpeta con el contenido de es/).
# Uso: dev/release.sh 0.1.0 [--sin-pruebas]
set -e
V="$1"; [ -n "$V" ] || { echo "uso: dev/release.sh <version> [--sin-pruebas]"; exit 1; }
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; cd "$ROOT"
N="DCS-Depth-of-Field_v${V}_ES"
fail=0
chk() { grep -qF "$2" "$1" || { echo "FALTA la version $V en $1 ($2)"; fail=1; }; }
[ "$(tr -d ' \r\n' < VERSION)" = "$V" ] || { echo "FALTA la version $V en VERSION"; fail=1; }
chk "es/LEEME.md" "# DCS-Depth-of-Field v$V"
chk "CHANGELOG.md" "## v$V"
[ $fail -eq 0 ] || exit 1

# Sintaxis de los scripts publicados
find es -name '*.lua' | while IFS= read -r f; do
  if command -v texluac >/dev/null 2>&1; then texluac -p "$f"
  elif command -v luac >/dev/null 2>&1; then luac -p "$f"
  else echo "aviso: sin luac, no se comprueba $f"; fi
done
find es -name '*.py' | while IFS= read -r f; do python3 -m py_compile "$f"; done
find es -name '__pycache__' -type d -prune -exec rm -rf {} +

if [ "$2" != "--sin-pruebas" ]; then
  for t in dev/tests/t_*.py; do [ -e "$t" ] || continue; echo "prueba: $t"; python3 "$t"; done
fi

mkdir -p dist; rm -rf "dist/$N" "dist/$N.zip"
cp -r es "dist/$N"
find "dist/$N" -name '.gitkeep' -delete
(cd dist && zip -q -r -X "$N.zip" "$N")
rm -rf "dist/$N"
echo "listo: dist/$N.zip"
