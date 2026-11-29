# DCS-Depth-of-Field v0.11.3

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

Al actualizar, si cambiaste `LensDOF.cfg` o `LensDOF_perfiles.cfg`, guarda una copia antes: OvGME los sustituye.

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
| Ctrl+Mayús+F10 | Relee los ajustes, los perfiles y los shaders sin reiniciar DCS |
| Ctrl+Mayús+F9 | Siguiente perfil de lente |
| Ctrl+Mayús+F7 / F8 | Abre / cierra el diafragma un paso (f/1.4, 2, 2.8, 4, 5.6…) |
| Ctrl+Mayús+F6 | Enfoca el punto que hay en el centro de la imagen y lo sigue (con Camera6DOF v0.35.0 o posterior) |
| Ctrl+Mayús+F5 | Suelta el punto: vuelve el enfoque automático |

**Enfocar un punto elegido** (con Camera6DOF): se apunta con el centro de la imagen a lo que se quiere enfocar (el casco
del piloto, la cola de otro avión, un edificio) y se pulsa Ctrl+Mayús+F6. Este mod lee a qué distancia está y Camera6DOF
lo convierte en un punto: si está en un avión (a menos de 40 m de su centro), el punto va con el avión, maniobre lo que
maniobre y se mueva la cámara lo que se mueva; si no, queda fijo en el mundo. El enfoque va hasta él con la transición
y se queda con él hasta que se suelta (Ctrl+Mayús+F5, o volver al enfoque automático desde Touch Portal). Sigue un punto
rígido, no la imagen: si el piloto mueve la cabeza, el punto no va con ella. Sin Camera6DOF la tecla no hace nada.

Con `osd = 1` en `LensDOF.cfg`, al cambiar de perfil o de diafragma sale un **aviso en pantalla** abajo en el centro (lo
dibuja el propio mod, así que también se ve en multijugador), y también los avisos de Camera6DOF. Viene **apagado**
(`osd = 0`); también se enciende y se apaga desde Touch Portal.

### Enfoque

Con `focus_mode = 1` (el del paquete) el mod busca, cada fotograma, los **modelos** (aviones, vehículos…) en una zona
alrededor del centro de la imagen (`focus_area`) y enfoca al más próximo al centro; si no hay ninguno, enfoca lo que haya
en el centro. Así el avión sigue enfocado aunque la cruz del centro caiga en el suelo, a su lado. El cambio de enfoque es
suave (`focus_smooth`).

El autofoco es **estable**: se queda con el avión que está enfocando mientras se vea. Otro avión solo se lo quita si
está mejor colocado durante `focus_switch` segundos seguidos (0,4 s), así que un avión que cruza el centro no hace
saltar el foco. Si el avión enfocado se tapa un momento (humo, otro avión), se mantiene su distancia durante
`focus_hold` segundos (0,6 s).

### Con Camera6DOF

Con una versión de Camera6DOF que lo incluya, el enfoque lo decide Camera6DOF cuando sabe a qué avión mira la cámara:

- en la **vista de avión**, el avión seguido;
- con el **seguimiento**, el avión del grupo más próximo al centro de la imagen.

Camera6DOF manda cada fotograma la distancia exacta a ese avión. Así el enfoque no salta a otro avión que cruce el centro
y acierta aunque el avión sea muy pequeño en la imagen. Sin avión, LensDOF vuelve solo a su enfoque automático. Para no
usarlo, pon `focus_external = 0`.

Camera6DOF (v0.24.0 o posterior) también maneja LensDOF desde **Touch Portal**. En la acción *Profundidad de campo*,
elegir no cambia nada: el cambio llega al **tomar**, con una transición de `transition` segundos (2 s en el paquete),
como un cambio de foco de cine:

- **Foco:** *avión anterior / siguiente* elige un avión de la misión (la lista es propia: puedes enfocar uno mientras la
  cámara sigue a otro; la primera entrada es *Automático*). *Tomar* lleva el foco a ese avión y lo deja **fijo** a esa
  distancia o, con *seguir al objetivo* encendido, lo **sigue**. *Automático* devuelve el enfoque automático.
- **Diafragma:** *abrir / cerrar un paso* elige el número f; *tomar* pasa a él poco a poco.
- **Lente:** *perfil anterior / siguiente* elige perfil; *tomar* pasa de una lente a la otra mezclando sus
  características (las láminas cambian a mitad de camino, cuando el diafragma es un círculo).
- *Encender / apagar*, *modo de enfoque automático* y *aviso en pantalla*.

Cada elección saca un aviso en pantalla («Foco elegido: …», «Lente elegida: …»).

La acción *Profundidad de campo: ajuste* cambia cualquier ajuste de `LensDOF.cfg` (y el perfil por su nombre), al
momento o con la transición. Poniendo varias en un mismo botón de Touch Portal se componen **ajustes rápidos** (por
ejemplo, «teleobjetivo de pasada»: perfil, número f y fuerza a la vez). Estos cambios no se guardan en `LensDOF.cfg`.

Touch Portal recibe además el perfil y el número f (en uso y elegidos), la distancia enfocada, el avión elegido y su
distancia, el avión tomado y el estado del foco (*Automático*, *Transición*, *Fijo*, *Siguiendo*).

### Cuánto desenfoca

Como una lente de verdad: depende del FOV (con FOV pequeño, teleobjetivo, desenfoca mucho más), del número f (`fnumber`:
menor = menos zona enfocada) y de la distancia al punto enfocado. `strength` multiplica el efecto si quieres exagerarlo o
suavizarlo, y `max_radius` pone un tope (hasta el 10 % del ancho de la imagen).

El paquete viene con `fnumber = 0`: cada perfil a su apertura máxima, que es donde mejor se ve su carácter. Con FOV
grande (gran angular) el desenfoque real es pequeño y todos los perfiles se parecen; con zoom (FOV pequeño) los discos
crecen y se nota la forma de cada lente, sobre todo en las luces pequeñas y los reflejos.

Lo que está delante del punto enfocado se desenfoca **por encima** de lo enfocado, como en una cámara: un ala o una
persona desenfocada en primer plano se extiende más allá de su silueta y deja ver lo que tapa. Lo que está detrás no se
extiende sobre lo enfocado (sin halos).

### Perfiles de lente

El perfil da el **carácter** del desenfoque, como si cambiaras de objetivo; **cuánto** desenfoca lo siguen decidiendo el
FOV, el número f y las distancias. Vienen estos (en `Scripts\LensDOF\LensDOF_perfiles.cfg`):

| Perfil | Apertura máx. | Carácter |
|---|---|---|
| Moderno | f/1.4 | 50 mm actual con multicapa: discos limpios y redondos, fantasmas tenues, poco velo |
| Helios 44-2 | f/2 | 58 mm soviético: remolino (discos ovalados que giran alrededor del centro), borde suave, velo cálido |
| Biotar 75 | f/1.5 | Carl Zeiss Jena 75 mm: más remolino que el Helios, discos con contorno, halo en las luces y viñeteo fuerte |
| Trioplan 100 | f/2.8 | Triplete sin tratar: «pompas de jabón», discos con un aro fino y cálido en el borde |
| Anamorfico | f/2 | Discos ovalados en vertical, raya horizontal cálida, fantasma «cometa» y mucho velo |
| Pentacon 135 | f/2.8 | Tele de 15 láminas («bokeh monster»): discos redondos a cualquier diafragma y hasta los bordes, con un aro fino; a contraluz, mucho velo y un círculo grande |
| Supertele 600 | f/4 | Teleobjetivo actual (Sony FE 600 mm F4 GM, 11 láminas): fondo cremoso, discos limpios, casi sin destellos; estrella de 22 puntas al cerrar |
| Kase Reflex 200 | f/5.6 fijo | Teleobjetivo de espejos de 200 mm: discos en **rosquilla** de aro fino, en media luna hacia los bordes, sin color en los bordes, poco contraste. El diafragma no se puede cerrar |
| Dream Lens 50 | f/0.95 | Canon 50 mm f/0.95: desenfoque enorme, halo lechoso sobre lo claro, discos con aro, ojo de gato muy fuerte y viñeteo, velo cálido |

Se elige con `profile` en `LensDOF.cfg` o con Ctrl+Mayús+F9 durante el juego. El número f nunca baja de la apertura
máxima del perfil (`fnumber = 0` = plena apertura). Al cerrar el diafragma el carácter se suaviza como en la lente de
verdad: aparecen las láminas, hay menos ojo de gato, menos halo y menos color en los bordes.

Puedes cambiar los perfiles o añadir los tuyos (hasta 32) con estas claves:

| Clave | Qué hace |
|---|---|
| `fopen` | Apertura máxima de la lente |
| `blades`, `rotation`, `roundness` | Láminas del diafragma (0 = círculo), giro en grados y redondez (0 = lados rectos, 1 = círculo) |
| `open_round` | 1 = a plena apertura es redondo y las láminas se ven al cerrar un paso |
| `squeeze` | Anamórfico: más de 1 = discos ovalados en vertical |
| `fixed` | 1 = diafragma fijo: el número f es siempre `fopen` (catadióptricos) |
| `obstruction` | Catadióptrico: fracción del radio del disco que tapa el espejo central (0 a 0,9); da los discos en rosquilla |
| `rim_front`, `rim_back` | Borde de los discos delante / detrás del enfoque: más de 0 brillante (pompa de jabón), menos de 0 blando |
| `rim_width` | Ancho de ese borde (fracción del radio): 0,4 ancho y suave; 0,05 un aro fino |
| `core_front`, `core_back` | Centro del disco más brillante (más de 0) o más oscuro (menos de 0) |
| `cateye` | Ojo de gato hacia los bordes de la imagen (0 a 0,9) |
| `swirl` | Remolino: hacia los bordes los discos se estrechan en la dirección radial (0 a 0,9; 0,4 = al 60 % de ancho) |
| `field` | Curvatura de campo: más de 0 = las esquinas enfocan más lejos |
| `ca` | Color en el borde de los discos: más de 0 = verde detrás y magenta delante; menos de 0 = cálido detrás y azulado delante (tripletes) |
| `highlight` | Realce de las luces fuertes dentro del bokeh |
| `glow` | Halo suave sobre lo enfocado a plena apertura (0 a 1) |
| `vignette` | Viñeteo a plena apertura (0 a 1) |
| `ca_lat` | Aberración cromática lateral: separación de rojo y azul en las esquinas (fracción del ancho, 0 a 0,02) |
| `breathing` | Respiración de foco: % que se amplía la imagen al enfocar cerca (negativo = se aleja) |
| `optics` | Esquema óptico del que salen los fantasmas: 0 ninguno, 1 doble Gauss, 2 triplete de Cooke, 3 doble Gauss con adaptador anamórfico |
| `coating` | Tratamiento antirreflejos: 0 sin tratar, 1 una capa (ámbar y púrpura), 2 multicapa (tenues, verdes y magenta) |
| `focal` | Distancia focal en mm (tamaño de los fantasmas) |
| `ghosts` | Intensidad de los fantasmas |
| `ghost_a_gain`, `ghost_a_pos`, `ghost_a_size`, `ghost_a_tint` (y `ghost_b_…`) | Dos fantasmas puestos a mano: intensidad, sitio (1 = sobre el sol, −1 = enfrente), radio (fracción del ancho) y color (0 crema, 0,5 blanco, 1 violeta) |
| `veil` | Velo: resplandor alrededor del sol y negros levantados |
| `star` | Estrella de difracción (una punta por cada lado recto del diafragma; crece al cerrarlo; solo en el sol) |
| `streak`, `streak_len`, `streak_tint` | Raya horizontal de las luces fuertes, su largo (fracción del ancho) y su color (0 azul, 1 cálido) |

Las **luces puntuales** desenfocadas (reflejos del sol en el metal, luces de navegación, focos) se dibujan una a una
con el disco de la lente: es lo que da las «burbujas» del Trioplan o los óvalos del remolino. Si notas que baja el
rendimiento en escenas con muchas luces, apágalo con `bokeh_sprites = 0` en `LensDOF.cfg` (el desenfoque sigue igual,
pero las luces salen menos definidas).

### Efectos de lente

Además del desenfoque, cada perfil trae los efectos de su lente sobre toda la imagen:

- **Viñeteo:** las esquinas, más oscuras. Baja al cerrar el diafragma, como en una lente de verdad.
- **Aberración cromática lateral:** el rojo y el azul se separan un poco hacia las esquinas.
- **Destellos del sol:**
  - *fantasmas*: se calculan desde el **esquema óptico** de la lente (`optics`). Cada par de superficies de cristal
    refleja un poco de luz y da un fantasma, con su sitio, su tamaño y el color de su tratamiento antirreflejos
    (`coating`). Tienen la forma del diafragma, crecen al abrirlo y se recortan cuando la luz entra muy de lado. Van
    con la posición del sol que da DCS, así que se mueven suaves con la cámara, y se apagan si el sol queda tapado o
    sale de la imagen. Los muy grandes se ven como manchas blandas. Además, un perfil puede llevar dos fantasmas
    puestos a mano (el «cometa» del Anamorfico);
  - *velo*: resplandor alrededor del sol y negros algo levantados (mucho en las lentes antiguas, poco en el Moderno);
  - *estrella de difracción*: puntas alrededor del sol cuando el diafragma tiene lados rectos (al cerrarlo); una por
    lámina si son pares y el doble si son impares;
  - en el perfil Anamorfico, una **raya horizontal** cálida.

  Los destellos los da solo el sol: con el sol detrás de la cámara no hay ninguno. Y solo cuando es una luz pequeña
  mucho más brillante que la media de la imagen y que su entorno (el sol o sus reflejos pequeños junto a él). El cielo junto al sol, las nubes o un reflejo grande en la cabina no los dan.
- **Respiración de foco:** la imagen se amplía un poco al enfocar cerca y vuelve al enfocar lejos. Se nota en los
  cambios de enfoque. El enfoque ya va suavizado, así que la respiración también.

Todo se ajusta en `LensDOF.cfg` con un multiplicador por efecto (`vignette`, `ca_lateral`, `flare`, `breathing`):
0 lo apaga, 1 lo deja como en el perfil y 2 lo dobla. `flare_threshold` decide cuántas veces más brillante que la media tiene que ser una luz para dar destellos.
`breath_near` y `breath_far` marcan entre qué distancias respira el foco. Con un perfil en concreto se cambia con sus
claves en `LensDOF_perfiles.cfg` (ver abajo). Con todos los multiplicadores a 0, lo enfocado no se toca.

### Modo de depuración 1 (mapa)

Tiñe de rojo lo que está delante del enfoque y de azul lo de detrás (más intenso cuanto más desenfocado), de verde los
modelos, dibuja una cruz en el centro y un cuadro en el punto enfocado (verde si es un modelo, blanco si es el centro).
Útil para ver qué está enfocando y por qué.

## Configurador

`DCS-Depth-of-Field-Configurador.html` (en el zip, junto a este LEEME) se abre con cualquier navegador y no necesita
internet:

- **Pestaña Ajustes:** todo `LensDOF.cfg`, con una explicación de cada opción.
- **Pestaña Perfiles de lente:** cambiar, duplicar, crear, renombrar y borrar perfiles, con una vista previa de la
  forma del bokeh, el viñeteo y los destellos. La vista previa tiene un control del número f para ver cómo cambia el
  carácter al cerrar el diafragma.

Abre tus archivos de `Saved Games\DCS\Scripts\LensDOF\` con *Abrir archivos…* o arrastrándolos a la página. Sin
abrir nada, empiezas con los del paquete. Cambia lo que quieras: un punto ámbar marca lo que es distinto de lo que
abriste. Pulsa *Descargar* y pon el archivo en esa carpeta. En DCS, **Ctrl+Mayús+F10** lo relee sin reiniciar. Los
comentarios de tus archivos se conservan.

## Ajustes

En `Scripts\LensDOF\LensDOF.cfg` (texto, `clave = valor`; lo que va detrás de `;` es un comentario). Se aplican al
pulsar Ctrl+Mayús+F10.

| Clave | Paquete | Qué hace |
|---|---|---|
| `enabled` | 1 | 1 = efecto encendido |
| `debug` | 0 | Modo de depuración (0 normal, 1 mapa, 2 solo copia, 3 calcula sin escribir, 4 solo detecta, 5 prueba de coste: cada 10 s quita una parte del desenfoque y lo apunta en el registro) |
| `profile` | Moderno | Perfil de lente (ver arriba) |
| `fnumber` | 0 | Número f de la lente (0 = plena apertura del perfil) |
| `sensor_mm` | 36 | Ancho del sensor en mm (36 = formato completo; con el FOV da la distancia focal) |
| `strength` | 1.0 | Multiplicador artístico del desenfoque (1 = lente real) |
| `max_radius` | 5.0 | Radio máximo del desenfoque, en % del ancho de la imagen (hasta 10) |
| `samples` | 64 | Muestras del bokeh (calidad / coste); con discos grandes se usan hasta el triple |
| `warn` | 1 | Aviso si el mod no funciona: si DCS dibuja la escena y el mod no consigue aplicarse (por ejemplo, tras una actualización de DCS), sale un aviso arriba en el centro durante 15 s. El motivo queda en `LensDOF.log` |
| `history` | 0 | Memoria de lo tapado (experimental, apagada): con 1, detrás del borde borroso de lo muy cercano se pone lo que se vio allí en fotogramas anteriores (al mover la cámara) |
| `bokeh_sprites` | 1 | Cada luz puntual desenfocada se dibuja con el disco de la lente; 0 = apagado (si baja el rendimiento) |
| `bokeh_lights` | 1 | Más bokeh en las luces pequeñas (reflejos del sol en el metal, luces de navegación); 0 = apagado |
| `focus_mode` | 1 | 0 = centro; 1 = modelo más próximo al centro; 2 = modelo más cercano a la cámara |
| `focus_area` | 0.6 | Alto de la zona donde se buscan modelos (fracción del alto de la imagen; la zona tiene la proporción de la pantalla) |
| `focus_manual` | 0 | Enfoque fijo en metros (0 = automático) |
| `focus_external` | 1 | 1 = acepta el enfoque de otro mod (Camera6DOF); si deja de llegar, vuelve el automático |
| `focus_smooth` | 0.3 | Segundos que tarda el enfoque en llegar a la nueva distancia |
| `focus_max` | 20000 | Enfoque máximo en metros (al mirar al cielo) |
| `focus_spread` | 0.01 | Separación de los 5 puntos del centro (fracción del alto de la imagen) |
| `focus_hold` | 0.6 | Segundos que se mantiene la distancia del avión enfocado si se tapa |
| `focus_switch` | 0.4 | Segundos que otro avión tiene que estar mejor colocado para quitarle el enfoque |
| `osd` | 0 | Aviso en pantalla al cambiar de perfil o de diafragma (y los de Camera6DOF) |
| `transition` | 2.0 | Segundos de la transición al tomar foco, diafragma o perfil desde Camera6DOF / Touch Portal |
| `vignette`, `ca_lateral`, `flare`, `breathing` | 1 | Multiplicadores de los efectos de lente del perfil (0 = apagado) |
| `flare_threshold` | 16 | Una luz pequeña da destellos si es N veces más brillante que la media de la imagen (súbelo si salen demasiados) |
| `breath_near`, `breath_far` | 20, 3000 | Distancias (m) de la respiración de foco: completa enfocando a `breath_near`, nada a `breath_far` |
| `transpose` | 0 | 1 si la distancia de enfoque sale absurda (orden de las matrices de DCS) |

## Para otros mods (API de Lua)

La DLL deja la tabla global `LensDOF` en el entorno de los hooks de DCS (`Scripts\Hooks`):

| Función | Qué hace |
|---|---|
| `LensDOF.focus(m)` | Enfoque en metros. Hay que repetirlo cada fotograma: caduca a los 0,5 s. `0` o `nil` = automático. |
| `LensDOF.set(nombre, valor [, s])` | Cambia en vivo cualquier ajuste de `LensDOF.cfg` (y `'profile'` con el nombre). Con `s` segundos, los números (`fnumber`, `strength`, `max_radius`, efectos, `bokeh_lights`, `sensor_mm`) y el perfil cambian poco a poco. Devuelve `false` si no conoce el ajuste. |
| `LensDOF.profile([x [, s]])` | Elige un perfil por nombre, por número, o con `'+1'` / `'-1'`; con `s` segundos, mezclando las dos lentes. Devuelve el perfil en uso. |
| `LensDOF.osd(texto [, s])` | Aviso en pantalla durante `s` segundos (2,5 por defecto), si `osd = 1`. Solo ASCII (las vocales con acento y la ñ pierden la tilde). |
| `LensDOF.profiles()` | Lista de perfiles. |
| `LensDOF.aperture(paso)` | `1` cierra un paso, `-1` abre uno. Devuelve el número f. |
| `LensDOF.info()` | Estado: perfil, número f, distancia enfocada (`focus`), de dónde sale (`source`), FOV, distancia de lo que hay en el centro de la imagen (`center`)… |
| `LensDOF.pick()` | Pide la distancia de lo que hay en el centro de la imagen (como Ctrl+Mayús+F6). Devuelve si el efecto está en marcha. |
| `LensDOF.picked()` | Devuelve tres números: cuántos puntos se han leído, la distancia del último (m, a lo largo del eje de la cámara) y cuántas veces se ha pedido soltar el punto (Ctrl+Mayús+F5). |

## Registro y problemas

`Saved Games\DCS\Logs\LensDOF.log` dice cada 10 s los fps, si encuentra el *tone mapping* de DCS, lo que tarda en la GPU
y el enfoque (distancia, si es un modelo o el centro, punto de la imagen y FOV). Cada cambio de perfil o de
diafragma también queda apuntado. Si algo falla, el efecto se apaga solo y
DCS sigue normal; manda ese archivo y `dcs.log`.

- Si sale la imagen en negro o congelada: Ctrl+Mayús+F12 para apagarlo y manda el registro.
- Si el enfoque está siempre en una distancia absurda: prueba `transpose = 1`.
- Si no hace nada y el registro dice «tone mapping visto 0», apunta las líneas «sin tone mapping; dibujo de pantalla
  completa visto: …» y mándalas: dicen qué dibuja DCS en tu configuración. Funciona con cualquier valor de
  *Efectos de lente* de DCS.
- Los efectos de lente propios de DCS (*Destello*) se suman a los del mod: mejor dejar en DCS solo *Suciedad* o nada.

## Requisitos

- DCS World Stable 2.9 con Direct3D 11 (probado en 2.9.31.29434), Windows 10/11 de 64 bits.
- Probado con MSAA 2x a 1920×1080.

## Créditos

Autor: **Deliverator**. La DLL usa [MinHook](https://github.com/TsudaKageyu/minhook) (licencia BSD de 2 cláusulas,
© Tsuda Kageyu).
