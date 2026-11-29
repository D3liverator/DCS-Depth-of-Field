# DCS-Depth-of-Field — instrucciones para Claude

Profundidad de campo de cámara para **DCS World**, también en F11, para grabar airshows. Autor: **Deliverator**.
Es una DLL nativa (**LensDOF**, D3D11) que carga un hook de Lua y que se inserta justo antes del *tone mapping* de DCS.
El usuario (Arsen) habla en español: respuestas, textos del mod, LEEME y commits en **español**.

## Repos relacionados

- **Este repo** (`D3liverator/DCS-Depth-of-Field`, privado) es donde se trabaja: se modifica, se versiona y se publica.
- `D3liverator/DCS-Camera6DOF`, `D3liverator/DCS-Smoke-Mod` y `D3liverator/OBS-DCS-Streaming-tools` se pueden consultar
  como referencia, pero desde aquí **no** se hacen commits, ramas, tags ni pushes en ellos salvo que el usuario lo pida.

## Estructura

- `es/` — **lo que se publica**. El entregable es **siempre un Mod-Archive de OvGME** (como DCS-Smoke-Mod):
  `dist/DCS-Depth-of-Field.zip` con `README.txt`, `VERSION.txt`, `LEEME.md` y la carpeta `DCS-Depth-of-Field/` (mismo
  nombre que el zip). Lo crea `dev/release.sh` y lo valida `dev/ovgme.py`. El destino del perfil de OvGME es
  **`Saved Games\DCS`** (no la instalación): no rompe el Integrity Check.
  - `LEEME.md` — instrucciones para el usuario final (raíz del zip).
  - `DCS-Depth-of-Field-Configurador.html` — **generado** por `dev/configurador/construir.py` desde `plantilla.html`,
    `esquema.py` (claves, límites y textos de los dos .cfg) y los .cfg del paquete (valores de partida). Va en la raíz del
    zip. Su lógica (`<script id="nucleo">`) lee y escribe los .cfg sin tocar lo que no cambia; `shapeR` y `lensParams`
    son copia del shader y de `profParams()`. Una clave nueva en la DLL va también en `esquema.py` (`t_configurador.py`
    lo comprueba, la ejecuta en Node y la página en Chromium con Playwright). La pestaña **Controles** (tabla de teclas,
    botones de Touch Portal y archivos) sale de `CONTROLES` en `esquema.py`: **mantenerla al día en cada versión** que
    cambie teclas, botones o archivos (lo pidió el usuario; la prueba exige que las teclas de `keyEdge()` estén en ella).
  - `README.txt` — descripción que muestra OvGME: **solo ASCII** y **CRLF**; primera línea `DCS-Depth-of-Field vX.Y.Z`.
  - `DCS-Depth-of-Field/` — espejo de `Saved Games\DCS`: `Scripts/Hooks/LensDOF-hook.lua` (carga la DLL con `require`;
    en `Scripts/Hooks` **solo** ese .lua: DCS ejecuta cualquier .lua de esa carpeta) y `Scripts/LensDOF/` con
    `lensdof.dll` (**generada**, se versiona), `lensdof.hlsl` (shaders, compilados por la DLL en tiempo de ejecución) y
    `LensDOF.cfg` (ajustes; el paquete con `debug = 0`) y `LensDOF_perfiles.cfg` (perfiles de lente). Todos en ASCII y
    CRLF.
- `dev/native/` — fuentes de la DLL: `lensdof.c` y MinHook (`minhook/`, BSD). `sh dev/native/build.sh` compila con
  MinGW-w64 (`gcc-mingw-w64-x86-64`), deja la DLL en `es/`, comprueba los shaders con glslang (`glslang-tools`,
  `check_hlsl.sh`) y guarda el sello de las fuentes (`lensdof.dll.sello`, `sello.py`): `t_paquete.py` falla si la DLL no
  está compilada con las fuentes actuales. La versión de la DLL es `LENSDOF_VERSION` en `lensdof.c`.
- `dev/sonda/` — DLL de diagnóstico usada para descubrir el orden de dibujo de DCS (histórico).
- `dev/` — resto de scripts y pruebas (ver `dev/README.md`). No se publica.
- `VERSION` — número de la versión actual (`X.Y.Z`).
- `CHANGELOG.md` — una entrada por versión; es también el texto de las notas de la Release.

## Cómo funciona (DCS 2.9 Stable, D3D11)

- La DLL engancha (MinHook sobre la vtable de un dispositivo de prueba) `Draw`, `OMSetRenderTargets*` y `Present*`. La
  profundidad de la escena es el DSV D32_S8 de tamaño completo que está puesto mientras RT0 es RGBA16F. El *tone
  mapping* es el `Draw(3|4)` cuyo PS tiene t0 HDR (RGBA16F, MSAA o no), t4 una Texture3D (LUT) y RT LDR: justo antes se
  ejecuta `runLens` sobre la imagen HDR. HDR y LUT se buscan en t0-t7 (`maybeTonemap`); si no lo encuentra, el
  registro dice cada 10 s qué dibujos de pantalla completa ve (`noteCandidate`). Con *Efectos de lente* en
  *Ninguno* (opción de DCS) la LUT pasa de t4 a t3 (lensDirtTex sin enlazar): por eso la v0.5.2 no funcionaba así;
  desde la v0.5.3 sí (confirmado por el usuario). Con *Color Grading* desactivado no hay LUT: vale el dibujo con el HDR
  en t0 y el bloom (HDR de 1/4) en otra ranura (registro del usuario: `RT 28; t0=10 ms2; t1=dim1; t2=10 480x270`), si en
  el fotograma anterior no se vio el de la LUT (v0.10.1; prueba `LENSDOF_SIN_LUT`).
- `runLens`: guarda y restaura a mano el estado del contexto (`SwapDeviceContextState` rompía el tone mapping: pantalla
  negra), resuelve el HDR, y lanza `CS_Focus` → `CS_Down` → `CS_Pre` (+ `GenerateMips`) → `CS_TileMax` →
  `CS_TileDilate` → `CS_Bokeh` → `CS_Filter` → (destellos: `CS_GBlur` ×2 entorno → `CS_Bright` → `CS_SunReduce` →
  `CS_Streak` ×3) → `PS_Composite` (que descarta lo enfocado para no tocar las muestras MSAA de DCS). Guarda y restaura
  las ranuras t0-t18 y u0-u7 (`SB_SRV`, `SB_UAV`). Datos de la vista: cbuffer `cPerView` en b7 (copia de
  `context.hlsl`; `gNearFarFovZoom.z` = FOV horizontal en rad).
- Desenfoque en dos capas (v0.6), a media resolución: `CS_Pre` escribe tres capas premultiplicadas (detrás del enfoque,
  delante y «todo lo que no está delante») como nivel 0 de tres pirámides (`g_pyr`, `GenerateMips`). El **fondo** recoge
  en su propio radio solo lo de detrás (`tFarP`, sin halos de lo enfocado). El **primer plano** recoge en el radio que
  llega a su mosaico de 16×16 (`CS_TileMax` + `CS_TileDilate`, `g_tile`) y su cobertura (alfa) se extiende sobre lo
  enfocado; detrás de su borde se ve lo que tapa (`tBackP`: se baja por la pirámide desde el nivel del desenfoque del
  propio punto, no el del mosaico, quedándose con el nivel más fino que tiene datos de «lo que no está delante» y
  mezclando de uno a otro con `smooth01(0.3, 0.9, alfa)` (con umbrales más bajos prolonga la textura del borde hacia
  dentro, en vetas): v0.9.1 y v0.10.2). Las muestras del primer plano van con
  radio lineal (más cerca del centro, peso `dA`, nivel de detalle por muestra) porque en un mosaico se mezclan
  desenfoques muy distintos, y su cobertura se divide por el área del disco con su forma (`nearArea()`). Su color se acumula en tres franjas de CoC (menos
  de 3, de 3 a 12 y más de 12 px de media resolución) que se componen de menos a más desenfocada (v0.9.2; reparto suave entre franjas, `bw`, v0.10.6); lo muy
  desenfocado usa `tBackP2` (t15, cuarta pirámide: todo lo que no está muy delante). Las muestras se toman al nivel de detalle
  de su separación (`lodFor`) y su número crece con el radio (`samplesFor`: × radio / 10, hasta 4 × `samples` y 256; v0.10.6, antes radio / 24 y se veía a bloques a f/1.4; el fondo, `samplesFar`: radio / 24 y hasta 3 × `samples`, v0.10.10, porque llena la imagen, era casi todo el coste y no gana nada con más; un disco pequeño usa menos que `samples`, `nmin`, v0.10.11). La prueba de coste del usuario (v0.10.12) dio 1,6 ms del primer plano y 0,15 del fondo en una toma muy desenfocada: el área del disco con su forma se sumaba en cada muestra del primer plano; desde la v0.10.13 es `nearArea()` (12 direcciones, una vez por punto) y `shapeR` solo se calcula en las muestras que son de delante; con eso Moderno bajó de 1,46 a 0,43 ms, pero Biotar 75 de cerca sigue en 1,7 (su curvatura de campo pone toda la imagen delante, a 256 muestras por punto). Desde la v0.10.14 la muestra cuyo disco no llega al punto se descarta antes de leer el color, `caMax`, pero eso no ahorró nada medible; la v0.10.15 calculaba el primer plano muy desenfocado en 1 de cada 4 puntos y se deshizo en la v0.10.16: no bajó el coste y el usuario vio peor los bordes. El rendimiento queda ahí a petición suya; antes de volver a tocar el primer plano, medirlo por partes): sin ruido, sin rayas.
  Composición: fondo (`g_bokeh2`, t4) y primer plano (`g_near2`, t6) premultiplicados, ampliados con bilineal. Delante del
  enfoque, donde `g_bokeh2` no tiene datos de lo de detrás, debajo va el propio primer plano desenfocado, nunca la
  imagen nítida (se veía la silueta dura mientras el historial se olvidaba: v0.10.3, visto en un vídeo del usuario).
  Por detrás, donde el bloque de media resolución está casi enfocado (CoC < 0,5), la capa del fondo no se usa (v0.10.4:
  el fondo de al lado se metía como una banda clara por dentro del borde).
- Perfiles de lente: la DLL los lee, calcula con `profParams()` los valores según lo cerrado que esté el diafragma y los
  pasa en el mismo cbuffer b0 (floats 20-31). La forma del disco es `shapeR()` en el hlsl. `dev/simulador/bokeh.py` es
  una copia en numpy de los shaders (para probar perfiles y sacar imágenes sin DCS): **si cambia el shader, cambiarlo
  también** (`t_simulador.py` comprueba fragmentos clave de los dos).
- Efectos de lente (v0.4): perfil × multiplicador de `LensDOF.cfg`, calculados en `fxParams()` (cbuffer b0, floats
  32-47; 41 y 42 los cambia la DLL entre pasadas: separación de la raya y dirección del difuminado). Con alguno
  encendido `PS_Composite` escribe toda la imagen (respiración, aberración lateral, viñeteo, raya y fantasmas). Sin
  ellos, como antes, solo lo desenfocado. No están en el simulador: se prueban en Wine (`t_wine.py`, escena con una
  luz fuerte).
- Destellos (v0.5.1): solo luces pequeñas que superan `flare_threshold` × la luminancia media de la imagen (media
  geométrica en `CS_Focus`, `uState[11]`, adaptación de 0,5 s) y 4 × su entorno (imagen difuminada, sigma 16 px de
  media resolución). Raya en tres pasadas (1, 9, 81 px) con pesos en tienda, sin ondas. Fantasmas (v0.5.3): no salen
  de la imagen. Su posición es la del sol proyectado con `gSunDirV` (cPerView; ejes de cámara, z hacia delante, como
  `PostEffects\lensGhosts.hlsl` de DCS); `CS_SunReduce` suma la luz fuerte a menos del 6 % del ancho del sol (brillo y
  color, suavizados 0,12 s, `uState[12..19]`). Sin `gSunDirV` válido (sol detrás de la cámara) no hay
  destellos: se apagan en 0,25 s (v0.10.18, a petición del usuario; la v0.10.5 seguía a la luz más fuerte, un faro o un
  reflejo, y la v0.10.17 ya le quitaba la estrella). `flareAt()`
  dibuja los fantasmas del cbuffer b1 (forma del diafragma, `irisR`) en la línea sol-centro.
- Stencil de DCS (`common/stencil.hlsl`): bits 3-5 = tipo de superficie (1 = modelo, 5 = cabina, 7 = vacío); vista
  `X32_TYPELESS_G8X24_UINT`.
- Estado en la GPU (`uState`, búfer tipado R32_FLOAT de 32 valores: leer un UAV tipado en D3D11 solo está garantizado
  con R32): [0] enfoque suavizado, buscado, k, radio; [1] distancias mín./máx., FOV; [2] punto de enfoque y su origen
  (0 centro, 1 modelo, 2 externo, 3 fijo) y luminancia media; [3] y [4] luz dominante (fantasmas); [5] modelo enfocado
  (x, y, distancia, válido) y [6] tiempos del autofoco estable. Se lee cada 10 aplicaciones (registro y `LensDOF.info()`).
- Punto del centro (v0.11.0): `uState[29]` = distancia de lo que hay en el centro de la imagen (`info().center`).
  Ctrl+Mayús+F6 o `LensDOF.pick()` piden leer el estado en la aplicación siguiente (`g_pickReq`); al llegar sube
  `g_pickSeq` con `g_pickDist` (`LensDOF.picked()` → n.º, distancia, n.º de «soltar» = Ctrl+Mayús+F5). Quien sigue el
  punto es Camera6DOF (`dof.lua`, v0.35.0: en ejes del avión más próximo o fijo en el mundo). Prueba
  `LENSDOF_PRUEBA_PUNTO`.
- Coste en la GPU: marcas de tiempo al empezar y al acabar `runLens` y cinco intermedias (`QMARK`, `g_qMid`, v0.10.9); el
  registro da el total en la línea `estado` y debajo `GPU por pasos (ms)` (preparación, capas, desenfoque, filtro,
  destellos, composición). En Wine los tiempos no valen (dibuja por software). `debug = 5` (v0.10.12) es la prueba de coste:
  cada 10 s el desenfoque se calcula entero, sin el fondo, sin el primer plano o sin ninguno (`g_bench` → `pDebug` 5-7) y
  el registro lo dice.
- Aviso de que no funciona (v0.11.1, `warn`): `healthTick` (en `onPresent`) mira cada 2 s (`HEALTH_MS`) con contadores
  propios (`g_hTone`, `g_hRuns`, `g_hNoDepth`…, que no se ponen a cero) si hay fotogramas con escena (`g_sceneFrame`:
  `onSetTargets` vio RGBA16F + D32_S8 de pantalla completa; en los menús no los hay) y LensDOF no se aplica: sin tone
  mapping, sin profundidad, sin vista o shaders rotos. A la tercera vez seguida, línea `AVISO:` en el registro y cartel
  15 s (una vez por episodio). `healthDraw` lo dibuja al presentar, sobre el búfer de la pantalla, con texto de GDI
  (`healthText`) y dos shaders mínimos dentro del .c (`HEALTH_HLSL`): no puede depender de `PS_Composite`. Prueba en
  Wine: `LENSDOF_SIN_TONO` + `LENSDOF_PRUEBA_BB` (lee lo presentado) + `LENSDOF_PRUEBA_SALUD` (ms de la ventana). Sin
  comprobar en DCS si el mapa F10 u otra vista dan un aviso falso: preguntar al usuario.
- Autofoco estable (v0.7, `CS_Focus`): además del mejor candidato busca el que ya estaba enfocado (a menos del 8 % del
  alto de su punto y con distancia parecida); el nuevo solo gana tras `focus_switch` s seguidos y, si el enfocado se
  pierde, se mantiene su distancia `focus_hold` s (cbuffer `pFocusHold`, `pFocusSwitch`). Prueba en Wine con el avión
  que parpadea (`LENSDOF_PARPADEO=1` en `prueba_d3d`).
- Más bokeh en las luces (v0.7, `CS_Pre`, `lLights` = `bokeh_lights`): un punto mucho más claro que su anillo a 3 px y
  que la media de la imagen se multiplica en las capas desenfocadas (no en lo enfocado). Copiado en el simulador.
- Luces con su disco (v0.8, `bokeh_sprites`): `CS_SprPick` elige por cada mosaico de 8×8 (media resolución) el punto
  desenfocado más «puntual» (`pointness`) y guarda su energía (exceso de 3×3) y su CoC en `g_sprT` (t12, t13);
  `VS_Spr` / `PS_Spr` dibujan un cuadrado por mosaico (instancias, mezcla aditiva) en `g_spr` (t14 en la composición) con
  `shapeR`, `discW` y `caScale`; `CS_Pre` quita esas luces de las capas. No está en el simulador (sí `discW`, `caScale` y
  el remolino de `shapeR`).
- Destellos desde la óptica (v0.8): `opticsGhosts()` recorre el esquema (`OPT_DG`, `OPT_TR`, `OPT_AN`; matrices 2×2 de
  rayos, Lee y Eisemann 2013) y `ghostsOf()` añade los dos puestos a mano y se queda con 16; `reflectance()` da el color
  según `coating`. Van en el cbuffer b1 (`FlareParams`, 136 floats) y los dibuja `flareAt()` con el velo y la estrella.
  El configurador lleva una copia en JS (`ghostsOf`, `OPT`): **si cambia una, cambiar la otra**. La ganancia de los
  fantasmas (raíz de la física, atenuando los grandes) está sin calibrar con DCS.
- Historial (v0.10, `history`): `CS_Hist` (tras `CS_Down`) guarda en `g_hist[actual]` dos capas a media resolución, A (lo
  que no está delante: CoC > -1 px) y B (lo que no está muy delante: > -8 px), con color (a = vigencia, cae con el
  tiempo) y profundidad (RG32F). Donde el punto actual sí está delante busca lo de detrás en `g_hist[anterior]`
  (`histFind`: supone una profundidad, la lleva al fotograma anterior con `gPrevFrameTransform` —proyección actual →
  anterior, como `TemporalAA.fx` de DCS— y corrige 3 veces; se acepta si la profundidad casa al 3 %). `CS_Pre` lo
  añade a `uBack` / `uBack2` y `CS_Bokeh` empieza la búsqueda en la pirámide en el nivel de su desenfoque. Ranuras
  t16-t18 y u7. `CS_HistStat` deja en `uState[26..28]` puntos de delante, con historial y px de movimiento (registro).
  No está en el simulador; prueba en Wine con `LENSDOF_CAMARA=1` (escena `fila`). En DCS el movimiento llega bien, pero
  el usuario prefiere `history = 0` (se ve igual y sin problemas): **apagado por defecto** desde la v0.10.4.
- Catadióptrico (v0.9): `obstruction` (b0 float 47, `lObstruct`) apaga el centro del disco dentro de `discW()` (shader,
  simulador y configurador) y `fixed` deja el número f en `fopen` (`fEffOf`, `apertureStep`). Con `obstruction` el ojo
  de gato recorta la rosquilla sin deformarla (`ringK()`, v0.10.8: medias lunas hacia los bordes; shader, simulador y
  configurador).
- Transiciones (v0.7): `animStart` / `animTick` (lista `g_anim`) llevan un ajuste numérico a su valor en `s` segundos
  (`fnumber` en escala logarítmica); `profileTo(i, s)` mezcla dos perfiles (`g_profFrom`, `blendT`): `profParams` y
  `fxParams` interpolan, las láminas cambian a mitad de camino y la redondez sube a 1 en el centro. `setKey()` = todas
  las claves de `LensDOF.set` (con `g_cs`).
- Aviso en pantalla (v0.7): `osdText` / `osdShow` / `osdLens` (texto ASCII de 64 caracteres, `g_osdText`), en el cbuffer
  b0 floats 48-67 (`oAlpha`, `oLen`, `oScale`, `oText`); lo dibuja `PS_Composite` (`osdAt`, `withOsd`) con la fuente
  `FONT` del hlsl (8×16, generada por `dev/native/fuente.py` desde DejaVu Sans Mono Bold entre `// FUENTE-INICIO` y
  `// FUENTE-FIN`). En las pruebas, `LENSDOF_PRUEBA_AVISO` saca un aviso desde el arranque.
- **API de Lua**: `luaopen_lensdof` busca las funciones de Lua 5.1 en el módulo que la llama (`__builtin_return_address`
  → lua.dll de DCS) y crea la tabla global `LensDOF` (`focus`, `set(k, v [, s])`, `profile([x [, s]])`, `profiles`,
  `aperture`, `info`, `osd(texto [, s])`, `pick()`, `picked()`). Los
  hilos de Lua y de dibujo comparten ajustes y estado con el bloqueo `g_cs`. Enfoque externo: caduca a los 0,5 s.
- **Camera6DOF** (v0.24.0 o posterior): su `dof.lua` (motor: lista propia de aviones para el foco, tomar foco con
  transición, fijo o siguiendo) y `hook_dof.lua` (diafragma y lente elegidos y tomados, `dof_set`, estado para Touch
  Portal) usan esta API. Se aplicó allí a petición del usuario.
- **Pruebas en Wine** (`dev/tests/t_wine.py`, `dev/wine/`): la DLL de verdad sin DCS. Por un lado, la API de Lua con un
  Lua 5.1 para Windows. Por otro, el dibujo con `prueba_d3d.c`, que imita la escena y el tone mapping de DCS, y con el
  `d3dcompiler_47.dll` de Microsoft: el de Wine no compila todo el hlsl. Se preparan con `sh dev/wine/preparar.sh`, y la
  prueba se salta si falta algo. wined3d no admite MSAA con lectura en shaders, así que solo se prueba sin MSAA.

## Reglas del código

- **Lua 5.1** (DCS): nada de `goto`, `//`, operadores de bits ni `table.unpack`. Comentarios y textos de log en Lua **sin
  acentos ni ñ** (ASCII). Todo lo que toque APIs de DCS va en `pcall`; un fallo del mod nunca debe romper DCS.
- Comprobar sintaxis: Lua con `texluac -p archivo.lua` (o `luac -p`); Python con `python3 -m py_compile`. `dev/release.sh`
  lo hace.
- Revisión de la v0.11.2: las teclas solo con la ventana de este proceso activa (`g_fg`); los veredictos de las vistas
  (`viewVerdict`, por dirección de memoria) se olvidan cada segundo; `clampf` deja un NaN en el mínimo y `numOk` rechaza
  NaN / infinito en los .cfg y en `LensDOF.set`; `CS_Down` descarta los puntos NaN / infinitos de la imagen; si falla
  la creación de recursos en `runLens` se reintenta cada 2 s (`retryAt`). Pendiente, sin hacer (decidirlo con el
  usuario): caché en disco de los shaders compilados (hoy 2,3-2,5 s de parada en el primer fotograma de cada sesión) y
  reconocer el tone mapping por su PS para no examinar todos los `Draw(3|4)` de cada fotograma.
- v0.11.3 (análisis externo del paquete, hecho por el usuario con otra herramienta: acertó en el configurador y falló
  casi todo lo de la DLL —no ve las cadenas UTF-16 ni los límites de `profClamp` / `cfgLoad`—; contrastar siempre con
  el código): el configurador pide confirmación al descargar un archivo que no se abrió (`S.abierto`), lee BOM / CR /
  ANSI, coma decimal (`num`; en la DLL `numRead`, y `skipBom`), descripciones de varias líneas (`profDesc`,
  `profSetDesc`), 32 perfiles; `ca` admite negativos en la DLL (antes 0..0,5: el Trioplan lo perdía); la zona del
  autofoco tiene la proporción de la imagen. Sin hacer, por ser de rendimiento (el usuario lo dejó aparcado): la
  aberración lateral llama tres veces a `dofAt` y `CS_SunReduce` va en un solo grupo.
- **C de la DLL**: nada debe bloquear ni romper el dibujo de DCS. Cualquier fallo apaga el efecto y lo apunta en el
  registro; el estado de D3D se deja exactamente como estaba. Los shaders, en ASCII; probarlos con
  `dev/native/check_hlsl.sh` (no es d3dcompiler: evitar construcciones que glslang acepta y FXC no, p. ej. un `int2`
  como condición de `?:`).

## Entorno del usuario

- DCS Stable en `M:\Juegos\DCS World`. Dos instancias: `Saved Games\DCS` y `Saved Games\DCS.instancia1`
  (`-w DCS.instancia1`), que comparten por *junction* `Scripts`, `Config\View\Bookmarks` y `Mods`; `Config` (resto) y
  `Logs` son de cada instancia. Juega en multijugador como espectador.

## Flujo de cada versión

1. Cambios en `es/` y `dev/`.
2. Si `CHANGELOG.md` tiene una sección `## Próxima versión` (cambios ya en `main` sin publicar), convertirla en la de
   la versión nueva. Subir la versión en `VERSION`, en el título de `es/LEEME.md` (`# DCS-Depth-of-Field vX.Y.Z`), en la primera línea de
   `es/README.txt`, en `LENSDOF_VERSION` de `dev/native/lensdof.c` (y recompilar) y añadir la entrada
   `## vX.Y.Z` en `CHANGELOG.md` (qué cambia, qué reinstalar y qué probar).
3. `sh dev/release.sh X.Y.Z` (comprueba la versión, la sintaxis, pasa las pruebas y crea
   `dist/DCS-Depth-of-Field.zip`, Mod-Archive de OvGME; `dist/` no se versiona). Si cambió `dev/native/`, antes
   `sh dev/native/build.sh`, y subir `LENSDOF_VERSION` en `lensdof.c` (lo comprueba `release.sh`). Al mandar el zip por
   el chat, recordar que no se renombre.
4. Commit en `main` con mensaje `vX.Y.Z: resumen` y push de la rama. **Desde las sesiones de Claude no se pueden subir tags**
   (git y la API devuelven 403): la versión se publica lanzando el workflow, que crea el tag en el último commit de `main`:
   `gh api --method POST repos/D3liverator/DCS-Depth-of-Field/actions/workflows/release.yml/dispatches -f ref=main -f 'inputs[tag]=vX.Y.Z'`.
   (Si el usuario sube el tag él mismo o crea la Release desde la web, el workflow también se lanza solo.)
5. La Release la crea **GitHub Actions** (`.github/workflows/release.yml`) al lanzarlo o al llegar el tag (con o sin `v`),
   con el zip y la sección `## vX.Y.Z` del CHANGELOG como notas. Desde las sesiones de Claude no se pueden crear Releases
   por la API y `gh` solo funciona por REST (`gh api`); para comprobar que se publicó:
   `gh api repos/D3liverator/DCS-Depth-of-Field/releases/tags/vX.Y.Z --jq '.html_url, .assets[].name'` y, si no aparece,
   `gh api repos/D3liverator/DCS-Depth-of-Field/actions/runs --jq '.workflow_runs[0] | .status, .conclusion, .html_url'`.
   Para rehacer la Release de un tag ya publicado: `gh api --method POST
   repos/D3liverator/DCS-Depth-of-Field/actions/workflows/release.yml/dispatches -f ref=main -f 'inputs[tag]=vX.Y.Z'`
   (se construye desde `main`, así que solo vale para la versión actual). Para cambiar solo el título y las notas de una
   versión antigua, sin tocar su zip: lo mismo con `-f 'inputs[solo_notas]=true'`. Las notas salen de
   `dev/notas_release.py` (la sección del CHANGELOG con cada párrafo en una línea: GitHub respeta los saltos de línea).
6. Contestar al usuario con el enlace de la Release, un resumen de los cambios y lo que tiene que probar (y mandarle el zip
   por el chat).
