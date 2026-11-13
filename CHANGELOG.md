# Historial de cambios

Versiones de DCS-Depth-of-Field (paquete en español, `es/`). Cada versión se publica como [Release](../../releases)
con su tag `vX.Y.Z`.

## v0.1.0

Primera versión publicada: profundidad de campo nativa (DLL LensDOF) que funciona también en la vista libre (F11).

- **Enfoque al avión**: busca los modelos (aviones, vehículos…) cerca del centro de la imagen con el *stencil* de DCS y
  enfoca al más próximo al centro (`focus_mode = 1`, zona `focus_area`); sin modelos, al centro. Paso de enfoque en
  paralelo en la GPU.
- **Bordes limpios**: el desenfoque a media resolución se amplía teniendo en cuenta la profundidad (sin el halo blanco
  alrededor del avión enfocado).
- **Menos grano**: 64 muestras y un filtro que solo mezcla vecinos con desenfoque parecido.
- **Depuración apagada** en el paquete (`debug = 0`); el mapa (modo 1) marca ahora los modelos en verde y el punto enfocado.
- Paquete en formato **OvGME** (`DCS-Depth-of-Field.zip`) con destino `Saved Games\DCS`.

Instalar: desactiva y borra la versión de prueba LensDOF (B1) si la tenías en OvGME y activa `DCS-Depth-of-Field`.

Qué probar: que el avión siga enfocado aunque el centro de la imagen caiga en el suelo a su lado; el borde del avión
enfocado sobre un fondo desenfocado (sin halo); el grano en desenfoques grandes; los fps y el «GPU ms» de
`Logs\LensDOF.log` (también si dice «stencil si»).
