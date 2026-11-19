#!/bin/sh
# Compila Scripts/LensDOF/lensdof.dll (Windows x64) con MinGW-w64 y MinHook (sin dependencias de tiempo de ejecucion)
# y comprueba los shaders de lensdof.hlsl con glslang (HLSL) para MSAA 1, 2 y 4.
# Necesita: x86_64-w64-mingw32-gcc (paquete gcc-mingw-w64-x86-64) y glslangValidator (paquete glslang-tools).
# Uso: sh dev/native/build.sh
set -e
AQUI="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$AQUI/../.." && pwd)"
DST="$ROOT/es/DCS-Depth-of-Field/Scripts/LensDOF"
MH="$AQUI/minhook"
x86_64-w64-mingw32-gcc -O2 -s -shared -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers \
    -I"$MH/include" -o "$DST/lensdof.dll" "$AQUI/lensdof.c" \
    "$MH/src/hook.c" "$MH/src/buffer.c" "$MH/src/trampoline.c" "$MH/src/hde/hde64.c" \
    -static -static-libgcc -ld3d11 -ldxgi -luser32 -lgdi32 -lkernel32 -Wl,--kill-at
sh "$AQUI/check_hlsl.sh"
echo "compilado: $DST/lensdof.dll"
# sello de las fuentes con las que se compilo la DLL (dev/tests/t_paquete.py comprueba que esta al dia)
python3 "$AQUI/sello.py" > "$AQUI/lensdof.dll.sello"
