# DCS-Depth-of-Field v0.1.0

Profundidad de campo de cámara de verdad para DCS World, **también en la vista libre (F11)**, pensada para grabar
airshows: enfoca el avión que tienes en el centro de la imagen y desenfoca el fondo y lo que queda delante según el FOV
(la distancia focal) y el número f, con bokeh.

La profundidad de campo de DCS solo funciona en las vistas del avión (F2, F3…), se enfoca al avión seleccionado y no se
puede ajustar. Este mod es una DLL propia (**LensDOF**) que DCS carga desde un script de `Scripts\Hooks` y que se mete en
el dibujo justo antes del *tone mapping* de DCS: trabaja con la imagen HDR (las luces fuertes dan un bokeh brillante) y con
la profundidad real de la escena. No usa ReShade ni toca la carpeta de instalación de DCS (no rompe el Integrity Check).

## Instalación

El zip es un *Mod-Archive* de **OvGME**: cópialo tal cual (sin renombrarlo) en la carpeta de mods de un perfil de OvGME
cuyo destino sea **`Saved Games\DCS`** (no la carpeta de instalación de DCS) y actívalo. Si usas varias instancias
(`Saved Games\DCS.instancia1`…), haz un perfil para cada una.

Sin OvGME: copia el contenido de la carpeta `DCS-Depth-of-Field` del zip en `Saved Games\DCS` (quedan
`Scripts\Hooks\LensDOF-hook.lua` y la carpeta `Scripts\LensDOF`).

Para quitarlo: desactívalo en OvGME (o borra esos dos elementos). Para apagarlo sin desinstalar: crea un archivo vacío
`Scripts\LensDOF\LensDOF.off` o pon `enabled = 0` en los ajustes.

## Uso

Funciona solo: al entrar en una misión enfoca lo que haya en el centro de la imagen. Teclas (con DCS en primer plano):

| Teclas | Qué hace |
|---|---|
| Ctrl+Mayús+F12 | Enciende / apaga el efecto |
| Ctrl+Mayús+F11 | Siguiente modo de depuración (0 normal, 1 mapa de desenfoque, 2-4 pruebas) |
| Ctrl+Mayús+F10 | Relee los ajustes y los shaders sin reiniciar DCS |

### Enfoque

Con `focus_mode = 1` (el del paquete) el mod busca, cada fotograma, los **modelos** (aviones, vehículos…) en una zona
alrededor del centro de la imagen (`focus_area`) y enfoca al más próximo al centro; si no hay ninguno, enfoca lo que haya
en el centro. Así el avión sigue enfocado aunque la cruz del centro caiga en el suelo, a su lado. El cambio de enfoque es
suave (`focus_smooth`).

### Cuánto desenfoca

Como una lente de verdad: depende del FOV (con FOV pequeño, teleobjetivo, desenfoca mucho más), del número f (`fnumber`:
menor = menos zona enfocada) y de la distancia al punto enfocado. `strength` multiplica el efecto si quieres exagerarlo o
suavizarlo, y `max_radius` pone un tope.

### Modo de depuración 1 (mapa)

Tiñe de rojo lo que está delante del enfoque y de azul lo de detrás (más intenso cuanto más desenfocado), de verde los
modelos, dibuja una cruz en el centro y un cuadro en el punto enfocado (verde si es un modelo, blanco si es el centro).
Útil para ver qué está enfocando y por qué.

## Ajustes

En `Scripts\LensDOF\LensDOF.cfg` (texto, `clave = valor`; lo que va detrás de `;` es un comentario). Se aplican al
pulsar Ctrl+Mayús+F10.

| Clave | Paquete | Qué hace |
|---|---|---|
| `enabled` | 1 | 1 = efecto encendido |
| `debug` | 0 | Modo de depuración (0 normal, 1 mapa, 2 solo copia, 3 calcula sin escribir, 4 solo detecta) |
| `fnumber` | 4.0 | Número f de la lente |
| `sensor_mm` | 36 | Ancho del sensor en mm (36 = formato completo; con el FOV da la distancia focal) |
| `strength` | 1.0 | Multiplicador artístico del desenfoque (1 = lente real) |
| `max_radius` | 1.0 | Radio máximo del desenfoque, en % del ancho de la imagen |
| `samples` | 64 | Muestras del bokeh (calidad / coste) |
| `focus_mode` | 1 | 0 = centro; 1 = modelo más próximo al centro; 2 = modelo más cercano a la cámara |
| `focus_area` | 0.6 | Alto de la zona donde se buscan modelos (fracción del alto de la imagen) |
| `focus_manual` | 0 | Enfoque fijo en metros (0 = automático) |
| `focus_smooth` | 0.3 | Segundos que tarda el enfoque en llegar a la nueva distancia |
| `focus_max` | 20000 | Enfoque máximo en metros (al mirar al cielo) |
| `focus_spread` | 0.01 | Separación de los 5 puntos del centro (fracción del alto de la imagen) |
| `transpose` | 0 | 1 si la distancia de enfoque sale absurda (orden de las matrices de DCS) |

## Registro y problemas

`Saved Games\DCS\Logs\LensDOF.log` dice cada 10 s los fps, si encuentra el *tone mapping* de DCS, lo que tarda en la GPU
y el enfoque (distancia, si es un modelo o el centro, punto de la imagen y FOV). Si algo falla, el efecto se apaga solo y
DCS sigue normal; manda ese archivo y `dcs.log`.

- Si sale la imagen en negro o congelada: Ctrl+Mayús+F12 para apagarlo y manda el registro.
- Si el enfoque está siempre en una distancia absurda: prueba `transpose = 1`.

## Requisitos

- DCS World Stable 2.9 con Direct3D 11 (probado en 2.9.31.29434), Windows 10/11 de 64 bits.
- Probado con MSAA 2x a 1920×1080.

## Créditos

Autor: **Deliverator**. La DLL usa [MinHook](https://github.com/TsudaKageyu/minhook) (licencia BSD de 2 cláusulas,
© Tsuda Kageyu).
