# Historial de cambios

Versiones de DCS-Depth-of-Field (paquete en español, `es/`). Cada versión se publica como [Release](../../releases)
con su tag `vX.Y.Z`.

## v0.2.0

Perfiles de lente y un bokeh mucho más limpio.

- **Perfiles de lente** en `Scripts\LensDOF\LensDOF_perfiles.cfg`: Moderno, Helios 44-2, Jupiter-9, Trioplan 100,
  Anamorfico y Hexagonal. Cada uno da forma y carácter al bokeh: láminas del diafragma, ojo de gato hacia los bordes,
  curvatura de campo (remolino del Helios), borde brillante (pompas de jabón del Trioplan), discos ovalados
  (anamórfico), aberración cromática en los bordes, realce de luces y halo a plena apertura. Se pueden cambiar y añadir.
- Al cerrar el diafragma el carácter se suaviza como en la lente de verdad. El número f nunca baja de la apertura máxima
  del perfil (`fnumber = 0` = plena apertura).
- Teclas nuevas: **Ctrl+Mayús+F9** siguiente perfil, **Ctrl+Mayús+F7 / F8** abrir / cerrar el diafragma un paso.
- **Menos grano y sin puntos en el centro de los discos**: prefiltro antes del bokeh, muestras con interpolación y el
  peso del centro según el área que representa.
- Simulador de los shaders (`dev/simulador/bokeh.py`) para probar los perfiles sin DCS.

Instalar: si cambiaste `LensDOF.cfg`, guárdalo antes; activa la nueva versión en OvGME (sustituye a la v0.1.0).

Qué probar: cambiar de perfil con Ctrl+Mayús+F9 con luces o reflejos en el fondo (el Trioplan debe dar discos con borde
brillante; el Helios, discos ovalados hacia las esquinas); abrir y cerrar con F7 / F8; el grano en desenfoques
grandes; y el «GPU ms» de `Logs\LensDOF.log` comparado con la v0.1.0.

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
