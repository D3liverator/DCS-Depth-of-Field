#!/bin/sh
# Comprueba con glslang (frontend HLSL) que todos los puntos de entrada de lensdof.hlsl compilan, con MSAA 1, 2 y 4 y con
# matrices traspuestas. No es el compilador de Windows (d3dcompiler), pero detecta errores de sintaxis y de tipos.
set -e
AQUI="$(cd "$(dirname "$0")" && pwd)"
H="$AQUI/../../es/DCS-Depth-of-Field/Scripts/LensDOF/lensdof.hlsl"
command -v glslangValidator >/dev/null 2>&1 || { echo "aviso: sin glslangValidator, no se comprueban los shaders"; exit 0; }
T="$(mktemp -d)"
for ms in 1 2 4; do
  for e in CS_Focus:comp CS_Down:comp CS_Pre:comp CS_TileMax:comp CS_TileDilate:comp CS_Bokeh:comp CS_Filter:comp CS_SprPick:comp CS_Hist:comp CS_HistStat:comp VS_Spr:vert PS_Spr:frag CS_Bright:comp CS_Streak:comp CS_GBlur:comp CS_SunReduce:comp VS_Full:vert PS_Composite:frag; do
    if ! glslangValidator -D -e "${e%%:*}" -S "${e##*:}" -DMSAA_SAMPLES=$ms --hlsl-iomap -V "$H" -o "$T/x.spv" >"$T/log" 2>&1; then
      echo "ERROR en ${e%%:*} (MSAA $ms):"; cat "$T/log"; rm -rf "$T"; exit 1
    fi
  done
done
glslangValidator -D -e CS_Focus -S comp -DMSAA_SAMPLES=2 -DC6_TRANSPOSE=1 --hlsl-iomap -V "$H" -o "$T/x.spv" >"$T/log" 2>&1 || { cat "$T/log"; rm -rf "$T"; exit 1; }
rm -rf "$T"
echo "shaders comprobados"
