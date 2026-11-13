#!/bin/sh
# Prepara lo necesario para dev/tests/t_wine.py (pruebas de lensdof.dll de verdad en Wine, sin DCS):
#   - paquetes: wine64, xvfb (xvfb-run) y MinGW-w64;
#   - d3dcompiler_47.dll de Microsoft (el compilador de shaders que usa DCS); el de Wine no compila todo el hlsl. Se saca
#     del paquete de pip PyQt5-Qt5 para Windows, que lo redistribuye;
#   - Lua 5.1 para Windows (lua.exe + lua.dll) compilado con MinGW desde las fuentes que trae el paquete de pip lupa.
# Todo queda en ~/.cache/lensdof-wine (o $LENSDOF_WINE). Uso: sh dev/wine/preparar.sh
set -e
C="${LENSDOF_WINE:-$HOME/.cache/lensdof-wine}"
mkdir -p "$C"
command -v wine >/dev/null 2>&1 || { sudo apt-get install -y -qq wine64 xvfb || apt-get install -y -qq wine64 xvfb; }
command -v xvfb-run >/dev/null 2>&1 || { sudo apt-get install -y -qq xvfb || apt-get install -y -qq xvfb; }
T="$(mktemp -d)"
if [ ! -f "$C/d3dcompiler_47.dll" ]; then
  (cd "$T" && pip download PyQt5-Qt5==5.15.2 --platform win_amd64 --only-binary :all: --no-deps -q)
  unzip -o -q -j "$T"/PyQt5_Qt5-*.whl PyQt5/Qt5/bin/d3dcompiler_47.dll -d "$C"
fi
if [ ! -f "$C/lua.exe" ]; then
  (cd "$T" && pip download lupa==2.8 --no-binary :all: --no-deps -q && tar xzf lupa-*.tar.gz)
  S="$(ls -d "$T"/lupa-*/third-party/lua51/src)"
  (cd "$S" && x86_64-w64-mingw32-gcc -O2 -shared -DLUA_BUILD_AS_DLL -o "$C/lua.dll" lapi.c lcode.c ldebug.c ldo.c ldump.c \
     lfunc.c lgc.c llex.c lmem.c lobject.c lopcodes.c lparser.c lstate.c lstring.c ltable.c ltm.c lundump.c lvm.c lzio.c \
     lauxlib.c lbaselib.c ldblib.c liolib.c lmathlib.c loslib.c ltablib.c lstrlib.c loadlib.c linit.c \
     -Wl,--out-implib,"$T/liblua.a" && x86_64-w64-mingw32-gcc -O2 -o "$C/lua.exe" lua.c -L"$T" -llua -DLUA_BUILD_AS_DLL)
fi
rm -rf "$T"
echo "listo: $C"
