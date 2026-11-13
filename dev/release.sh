#!/bin/sh
# Prepara una version: comprueba que el numero coincide en todos los sitios, revisa la sintaxis, pasa las pruebas y crea
# dist/DCS-Depth-of-Field.zip, un Mod-Archive de OvGME listo para usar (como DCS-Smoke-Mod):
#   DCS-Depth-of-Field.zip
#     README.txt           descripcion que muestra OvGME (es/README.txt, solo ASCII y CRLF)
#     VERSION.txt          version que muestra OvGME (de VERSION)
#     LEEME.md             instrucciones completas
#     DCS-Depth-of-Field-Configurador.html  configurador (generado por dev/configurador/construir.py)
#     DCS-Depth-of-Field/  espejo de Saved Games\DCS (es/DCS-Depth-of-Field: Scripts\Hooks y Scripts\LensDOF)
# El zip y la carpeta se tienen que llamar igual (regla de OvGME); dev/ovgme.py lo comprueba.
# La DLL no se compila aqui (hace falta MinGW): se compila con dev/native/build.sh y se versiona en es/; la prueba
# t_paquete.py comprueba que esta al dia con sus fuentes.
# Uso: dev/release.sh 0.1.0 [--sin-pruebas]
set -e
V="$1"; [ -n "$V" ] || { echo "uso: dev/release.sh <version> [--sin-pruebas]"; exit 1; }
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; cd "$ROOT"
N="DCS-Depth-of-Field"
fail=0
chk() { grep -qF "$2" "$1" || { echo "FALTA la version $V en $1 ($2)"; fail=1; }; }
[ "$(tr -d ' \r\n' < VERSION)" = "$V" ] || { echo "FALTA la version $V en VERSION"; fail=1; }
chk "es/LEEME.md" "# DCS-Depth-of-Field v$V"
chk "es/README.txt" "DCS-Depth-of-Field v$V"
chk "CHANGELOG.md" "## v$V"
chk "dev/native/lensdof.c" "#define LENSDOF_VERSION \"$V\""
[ $fail -eq 0 ] || exit 1

# Sintaxis de los scripts publicados
find es -name '*.lua' | while IFS= read -r f; do
  if command -v texluac >/dev/null 2>&1; then texluac -p "$f"
  elif command -v luac >/dev/null 2>&1; then luac -p "$f"
  elif command -v luac5.1 >/dev/null 2>&1; then luac5.1 -p "$f"
  else echo "aviso: sin luac, no se comprueba $f"; fi
done
find dev -name '*.py' | while IFS= read -r f; do python3 -m py_compile "$f"; done
find dev -name '__pycache__' -type d -prune -exec rm -rf {} +

if [ "$2" != "--sin-pruebas" ]; then
  for t in dev/tests/t_*.py; do [ -e "$t" ] || continue; echo "prueba: $t"; python3 "$t"; done
fi

mkdir -p dist; rm -rf dist/pkg "dist/$N.zip"
mkdir -p dist/pkg
cp -r "es/$N" "dist/pkg/$N"
find "dist/pkg/$N" -name '.gitkeep' -delete
python3 dev/configurador/construir.py --comprobar
python3 dev/native/fuente.py --comprobar
cp es/README.txt es/LEEME.md es/DCS-Depth-of-Field-Configurador.html dist/pkg/
printf '%s' "$V" > dist/pkg/VERSION.txt
(cd dist/pkg && zip -q -r -X "../$N.zip" README.txt VERSION.txt LEEME.md DCS-Depth-of-Field-Configurador.html "$N")
rm -rf dist/pkg
python3 dev/ovgme.py "dist/$N.zip" "$V"
echo "listo: dist/$N.zip"
