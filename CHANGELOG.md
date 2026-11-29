# Historial de cambios

Versiones de DCS-Depth-of-Field (paquete en español, `es/`). Cada versión se publica como [Release](../../releases)
con su tag `vX.Y.Z`.

## v0.11.3

Arreglos a partir de un análisis externo del paquete (aportado por el usuario), contrastado con el código: lo que era
cierto, casi todo en el configurador.

**Configurador**

- **Descargar un archivo que no has abierto pide confirmación.** El configurador arranca con los dos `.cfg` del
  paquete; si abrías solo uno y descargabas el otro, salía el de fábrica y al copiarlo pisaba el tuyo (por ejemplo,
  tus perfiles).
- **Rangos:** `focal` llega a 1200 (el Supertele 600 no cabía y al tocarlo bajaba a 400), `ca` va de -0,5 a 0,5,
  `ca_lat` hasta 0,02 y `rotation` hasta 180, como dice la documentación.
- **Coma decimal:** `0,6` se lee como 0.6 (antes, como 0). Una caja numérica vacía o con un texto que no es un número
  ya no cambia el valor (antes ponía el mínimo).
- **Archivos:** se abren bien los guardados con marca de UTF-8 (BOM), con fines de línea de otro tipo o como ANSI por
  el Bloc de notas (antes podía duplicar una clave, perder el primer perfil o estropear las letras con acento). Un
  archivo vacío no se abre.
- **Descripción de los perfiles:** se lee y se escribe entera aunque ocupe varias líneas (antes solo la primera, y la
  segunda quedaba suelta), admite `;` y hasta 400 caracteres.
- No deja pasar de 32 perfiles; al borrar el perfil que usa `LensDOF.cfg`, este pasa a otro que existe; una clave
  repetida en un perfil se cambia en todas sus apariciones; una clave que falta en `LensDOF.cfg` se muestra con el valor
  del paquete en vez de vacía; renombrar un perfil no pierde la marca de «cambiado».

**Mod**

- **El color de borde del Trioplan no se aplicaba.** La DLL limitaba `ca` a valores positivos, así que el `ca = -0.06`
  del Trioplan 100 (borde cálido detrás, azulado delante) se quedaba en 0. Ahora admite de -0,5 a 0,5: **el Trioplan
  cambia un poco de aspecto**, como estaba pensado.
- **Zona del autofoco con la proporción de la pantalla.** `focus_area` da el alto; el ancho era siempre 4:3 de ese
  alto (en 16:9, 0,8 × alto) y ahora sigue la pantalla (1,07 × alto con 0.6): busca aviones algo más a los lados.
- Los `.cfg` admiten la coma decimal y la marca de UTF-8 al principio.
- `breathing` en su extremo (perfil -20 con multiplicador 5) ya no puede dejar la imagen sin efecto; la luminancia
  media descarta de forma explícita los puntos que no son un número.
- `README.txt` (lo que enseña OvGME) lleva Ctrl+Mayús+F5 / F6; comentarios del shader y de `LensDOF.cfg` al día.

**Reinstalar:** el mod entero con OvGME (cambian `lensdof.dll`, `lensdof.hlsl`, el configurador y los textos). Tus
`.cfg` valen.

**Probar:** el Trioplan 100 (bordes de los discos: cálidos detrás del enfoque) y el autofoco con varios aviones en
imagen (si ahora salta a aviones demasiado laterales, baja `focus_area`). En el configurador: abrir solo uno de tus
archivos y descargar el otro (debe preguntar).

## v0.11.2

Revisión del código (la pidió el usuario): arreglos de fallos y de robustez. No cambia el aspecto del desenfoque.

- **Las teclas, solo con DCS en primer plano.** Ctrl+Mayús+F5 a F12 actuaban aunque se pulsaran en otro programa (el
  navegador, OBS) y, con dos instancias de DCS, en las dos a la vez. Ahora cada DCS solo las atiende cuando su ventana
  es la activa, como ya decía el LEEME. Touch Portal y Camera6DOF no cambian.
- **El mod podía quedarse sin efecto tras cambiar opciones gráficas o de misión.** Para saber cuál es la profundidad de
  la escena recordaba cada vista de DCS por su dirección de memoria y solo lo olvidaba al cambiar la resolución; si DCS
  liberaba una vista y creaba otra en la misma dirección, se quedaba con el dato viejo y dejaba de aplicarse hasta
  reiniciar DCS. Ahora lo olvida cada segundo.
- **Puntos «rotos» de la imagen de DCS.** Un punto que no es un número (NaN o infinito, que DCS da a veces) se repartía
  por todo su disco de desenfoque y dejaba una mancha nítida del tamaño del disco. Ahora se descarta antes de desenfocar,
  y tampoco altera el umbral de los destellos.
- **Valores no válidos.** Un `nan` en `LensDOF.cfg` o en los perfiles, o un valor que no es un número desde Lua
  (`LensDOF.set`), se ignora y lo dice el registro; antes podía llegar a los shaders. Los perfiles limitan ahora todas
  sus claves (faltaban las de la v0.8 en adelante).
- **Sin memoria de vídeo u otro fallo al crear recursos:** se reintenta cada 2 s en vez de en cada fotograma (llenaba el
  registro y daba tirones), y un fallo a medias al crear los recursos fijos ya no deja el mod a medio montar.
- El registro decía mal el diafragma al cambiar de lente con transición («Kase Reflex 200 a f/1.5»): ahora dice el de
  la lente nueva.
- El cartel de «no está funcionando» ya no aparece en la lista de dibujos vistos del registro.

**Reinstalar:** el mod entero con OvGME (cambian `lensdof.dll` y `lensdof.hlsl`). Tus `.cfg` valen.

**Probar:** las teclas con DCS en primer plano (siguen igual) y que ya no hacen nada pulsadas en otra ventana ni en la
otra instancia; cambiar el MSAA o la resolución en las opciones de DCS y volver a una misión (el efecto debe seguir).

## v0.11.1

- **Aviso en pantalla si el mod deja de funcionar.** El mod depende de reconocer una pasada concreta del dibujo de DCS
  y de datos internos suyos; si una actualización de DCS los cambia, hasta ahora solo lo decía el registro y se
  descubría al mirar la grabación. Ahora, si DCS dibuja la escena y el mod lleva 6 segundos sin poder aplicarse, sale
  un cartel rojo arriba en el centro durante 15 segundos con el motivo (no reconoce el dibujo de DCS, no encuentra la
  profundidad, no encuentra los datos de la vista o error en sus shaders) y `LensDOF.log` lo apunta en una línea
  `AVISO:`. Sale una vez por episodio: no vuelve mientras siga igual, y sí si se arregla y vuelve a fallar o tras
  recargar los ajustes (Ctrl+Mayús+F10). No sale en los menús, ni con el mod apagado (Ctrl+Mayús+F12).
- Ajuste nuevo `warn` (1 = con aviso; 0 = solo el registro), también en el configurador.
- El cartel no pasa por los shaders del mod (`lensdof.hlsl`), así que sale también cuando lo que falla son ellos.

**Reinstalar:** el mod entero con OvGME (cambian `lensdof.dll`, `LensDOF.cfg` y el configurador). Si conservas tu
`LensDOF.cfg`, no hace falta añadir nada: sin la línea `warn` el aviso está encendido.

**Probar:** que en uso normal no sale nunca el cartel: en el menú, cargando una misión, en el mapa (F10), al cambiar
de vista, al pausar y al apagar y encender el mod con Ctrl+Mayús+F12. Si sale alguna vez sin motivo, mándame
`LensDOF.log`. Para verlo a propósito: renombra `lensdof.hlsl` un momento y entra en una misión (debe salir «error en
sus shaders»); devuélvele el nombre y pulsa Ctrl+Mayús+F10.

## v0.11.0

- **Enfocar un punto elegido y seguirlo** (lo pidió el usuario; hace falta **Camera6DOF v0.35.0 o posterior**). Se apunta
  con el centro de la imagen a lo que se quiere enfocar (el casco del piloto, la cola de otro avión, un edificio) y se
  pulsa **Ctrl+Mayús+F6**. Este mod lee a qué distancia está lo que hay en el centro y Camera6DOF lo convierte en un
  punto: si está en un avión, va con él; si no, queda fijo en el mundo. El enfoque va hasta él con la transición y se
  queda con él. **Ctrl+Mayús+F5** lo suelta (vuelve el enfoque automático).
- API de Lua: `LensDOF.pick()` (pide el punto), `LensDOF.picked()` (puntos leídos, distancia del último y veces que se
  ha pedido soltar) y `center` en `LensDOF.info()` (distancia de lo que hay en el centro).
- Es un punto rígido, no sigue la imagen: si el piloto mueve la cabeza, el punto no va con ella. La distancia se lee de
  la GPU y llega dos o tres fotogramas después: con un avión que cruza rápido por delante de una cámara quieta, el punto
  puede quedar un par de metros desplazado; con la cámara volando junto al avión, no.
- La imagen no cambia y las teclas de antes siguen igual. La tabla de controles del configurador lleva las dos teclas nuevas.

**Reinstalar:** el mod con OvGME (cambian `lensdof.dll` y `lensdof.hlsl`) y Camera6DOF v0.35.0.

**Probar:** en la vista onboard, apuntar al casco del piloto y pulsar Ctrl+Mayús+F6: el enfoque va al casco y se queda
en él al mover la cámara. Lo mismo con la cola de otro avión de la formación y con un punto del suelo. Ctrl+Mayús+F5
para soltar. El registro apunta `punto del centro: X m` en cada lectura.

## v0.10.18

- **Los destellos (fantasmas, velo y estrella) los da solo el sol** (lo pidió el usuario). Con el sol detrás de la cámara,
  hasta ahora seguían a la luz más fuerte de la imagen: un reflejo en un vehículo o un faro, y los círculos rosados iban
  saltando de un reflejo a otro (vídeo del usuario). Ahora, sin el sol, se apagan en un cuarto de segundo y no vuelven
  hasta que el sol está en la imagen.
- Con el sol en la imagen todo sigue igual.

**Reinstalar:** el mod con OvGME (cambian `lensdof.dll` y `lensdof.hlsl`).

**Probar:** la misma toma (fila de pilotos con el sol a la espalda y reflejos en los vehículos): ni círculos ni puntas.
Y una toma con el sol en la imagen, para ver que los destellos siguen ahí.

## v0.10.17

- **La estrella de difracción sale solo en el sol** (lo pidió el usuario). Cuando el sol no está delante de la cámara, los
  destellos siguen a la luz más fuerte de la imagen (un faro, un reflejo): esa luz conserva sus fantasmas y su velo, pero
  ya no lleva estrella.
- Nada más cambia. Los fantasmas siguen haciéndose más pequeños, más nítidos y más intensos al cerrar el diafragma, y
  grandes y tenues a plena apertura: es lo que hacen las lentes de verdad.

**Reinstalar:** el mod con OvGME (cambian `lensdof.dll` y `lensdof.hlsl`).

**Probar:** una toma con el sol detrás de la cámara y una luz fuerte en la imagen (faros, reflejos): sin puntas de
estrella. Con el sol en la imagen, la estrella sigue como antes.

## v0.10.16

- **Vuelta atrás de la v0.10.15.** Calcular el primer plano muy desenfocado en uno de cada cuatro puntos no bajó el
  coste en las tomas del usuario (paso `desenfoque`: 1,40 ms frente a 1,11-1,44 con Helios de cerca; 0,77 frente a 0,77
  en un teleobjetivo normal; solo Biotar de cerca bajó de 1,58 a 1,45) y los bordes se veían peor en todas sus pruebas.
- La imagen vuelve a ser la de la v0.10.14. Se conserva lo demás: la mejora de la v0.10.13 (con Moderno, de 1,46 a
  0,43 ms en la toma de cerca), la medición por pasos del registro y la prueba de coste (`debug = 5`).
- El rendimiento se deja aquí de momento. Lo que queda por bajar es el primer plano (1,2-1,4 ms con Helios y Biotar de
  cerca, 0,5 ms en un teleobjetivo normal); antes de tocarlo otra vez hay que medirlo por partes.

**Reinstalar:** el mod con OvGME (cambian `lensdof.dll` y `lensdof.hlsl`).

**Probar:** que los bordes de lo desenfocado por delante se vean como en la v0.10.14.

## v0.10.15

- **El primer plano muy desenfocado se calcula en uno de cada cuatro puntos.** El registro de la v0.10.14 dice que el
  descarte de muestras no ahorró nada medible: con Helios y Biotar de cerca el primer plano sigue en 1,2-1,4 ms, y en
  una toma normal de teleobjetivo en 0,5 de 0,77. Es trabajo de verdad (muestras que cuentan), así que ahora se hace
  menos: donde el propio punto está desenfocado por delante 12 px o más (de media resolución; 24 px en pantalla), su
  capa es tan suave que se calcula en un punto de cada cuatro y los demás salen de sus vecinos.
- La imagen cambia muy poco: en el simulador, con letras muy desenfocadas y un borde nítido en medio, la diferencia
  máxima es de 8 niveles de 255 en 44 puntos de 286 000. Lo poco desenfocado se calcula igual que antes.
- Cuánto baja hay que medirlo en DCS; donde toda la imagen está delante del enfoque debería acercarse a la cuarta parte.

**Reinstalar:** el mod con OvGME (cambian `lensdof.dll` y `lensdof.hlsl`).

**Probar:** `debug = 5` en las mismas tomas y mandar el `LensDOF.log`. Con `debug = 0`, mirar lo muy desenfocado que
pasa por delante (un avión cercano, la espalda del piloto): no debe verse a cuadros ni con dientes en los bordes.

## v0.10.14

- **Otro recorte del coste del desenfoque, sin cambiar la imagen.** El registro de la v0.10.13 dice que con el perfil
  Moderno el paso `desenfoque` bajó de 1,46 a 0,43 ms en la toma muy desenfocada, pero con Biotar 75 sigue en 1,7: su
  curvatura de campo pone toda la imagen delante del enfoque, y ahí cada punto recoge 256 muestras que sí cuentan. En
  una toma normal de teleobjetivo (enfoque a 144 m) el primer plano también se lleva 0,5 de 0,78 ms.
- Ahora una muestra cuyo disco no llega hasta el punto se descarta antes de leer su color y calcular su forma (en el
  primer plano y en el fondo). No aportaba nada: la imagen sale idéntica, bit a bit, en la prueba.
- Donde todo está delante del enfoque con el desenfoque al máximo (Biotar de cerca) no se ahorra nada con esto.

**Reinstalar:** el mod con OvGME (cambian `lensdof.dll` y `lensdof.hlsl`).

**Probar:** `debug = 5` en una toma normal de teleobjetivo y en la de la espalda, y mandar el `LensDOF.log`.

## v0.10.13

- **El desenfoque del primer plano cuesta mucho menos** (o eso espero: hay que medirlo). La prueba de coste del
  usuario lo deja claro: en la toma muy desenfocada, de 1,75-1,9 ms del paso `desenfoque`, el primer plano se lleva
  1,6 y el fondo solo 0,15. Por eso recortar muestras del fondo (v0.10.10) no sirvió de nada.
- La causa: en cada muestra del primer plano se calculaba la forma del disco de la lente (láminas, ojo de gato,
  remolino) para medir su área, también en las muestras que no eran de delante, que son casi todas. Ahora ese área se
  calcula una vez por punto (12 direcciones, con la suma en el radio hecha a mano) y una muestra que no es de delante
  no hace nada más.
- La imagen no debería cambiar (en el simulador, las mismas pruebas pasan igual).

**Reinstalar:** el mod con OvGME (cambian `lensdof.dll` y `lensdof.hlsl`).

**Probar:** otra vez `debug = 5` en la toma muy desenfocada y mandar el `LensDOF.log`. Con `debug = 0`, mirar que los
bordes borrosos de lo que está delante del enfoque se vean como antes.

## v0.10.12

- **Prueba de coste** (`debug = 5`), para saber qué parte del desenfoque gasta el tiempo. Los registros del usuario dicen
  que el paso `desenfoque` cuesta lo mismo con la mitad de muestras (v0.10.10) y con muchas menos en los discos
  pequeños (v0.10.11): el tiempo no va con el número de muestras y hay que medir, no suponer. Con `debug = 5` el mod
  cambia cada 10 s lo que calcula (todo, sin el fondo, sin el primer plano, sin ninguno de los dos) y lo apunta en el
  registro debajo de `GPU por pasos`: `prueba de coste: esos 10 s, …`.
- Durante la prueba la imagen cambia cada 10 s (desaparece el desenfoque del fondo o el de delante): es lo esperado.
- Con `debug = 0` nada cambia respecto a la v0.10.11.

**Reinstalar:** el mod con OvGME (cambian `lensdof.dll`, `lensdof.hlsl` y `LensDOF.cfg`).

**Probar:** poner `debug = 5` en `LensDOF.cfg`, dejar quieta una toma muy desenfocada (teleobjetivo a f/1.4) un minuto
y medio, y otra con poco desenfoque otro tanto; mandar el `LensDOF.log` y volver a `debug = 0`.

## v0.10.11

- **Menos coste con desenfoques pequeños.** El segundo registro del usuario muestra que el paso `desenfoque` cuesta
  0,3-0,4 ms aunque casi no haya nada que desenfocar (f/32, radio de 2,8 px): cada punto algo desenfocado usaba
  `samples` muestras como poco, aunque su disco midiera 1 px. Ahora un disco pequeño usa las que le hacen falta (unas
  13 con 1 px de radio, 27 con 2) y a partir de unos 3,5 px, las de siempre.
- La v0.10.10 **no bajó** el tiempo medido en las tomas muy desenfocadas (1,2-1,4 ms antes y después, con la mitad de
  muestras en el fondo). No sé aún por qué; una posibilidad es que con los fps limitados a 70 la GPU baje su
  frecuencia y los ms no sean proporcionales al trabajo.

**Reinstalar:** el mod con OvGME (cambian `lensdof.dll` y `lensdof.hlsl`).

**Probar:** el `LensDOF.log` de las mismas tomas, si puede ser **sin límite de fps** (o con el límite muy alto), y que
lo poco desenfocado (justo delante y detrás del enfoque) se vea igual de liso.

## v0.10.10

- **Menos coste en el desenfoque del fondo.** El registro del usuario (v0.10.9) dice dónde se va el tiempo: de 0,9 a
  2,3 ms por fotograma, el desenfoque se lleva de 0,5 a 1,8; los destellos unos 0,17 y el resto muy poco. Casi todo es
  el fondo, que suele llenar la imagen, y la v0.10.6 le había doblado las muestras sin que le hiciera falta (los
  bloques eran del primer plano). El fondo vuelve a las muestras de antes (con `samples = 64` y el radio máximo, 128
  en vez de 256); el primer plano se queda con las de la v0.10.6.
- En el simulador el fondo se ve igual con unas y con otras. Cuánto baja el tiempo hay que medirlo en DCS: espero que
  el paso `desenfoque` quede cerca de la mitad en las tomas con el fondo muy desenfocado.

**Reinstalar:** el mod con OvGME (cambian `lensdof.dll` y `lensdof.hlsl`).

**Probar:** las mismas tomas y mandar el `LensDOF.log` para comparar la línea `GPU por pasos`. Mirar que el fondo muy
desenfocado (teleobjetivo, f/1.4) se vea igual de liso que antes.

## v0.10.9

- **Medición del coste por pasos**, para optimizar donde de verdad se gasta (el usuario mide 1,5 ms por fotograma).
  Debajo de la línea `estado` del registro (`Logs\LensDOF.log`, cada 10 s) sale otra:
  `GPU por pasos (ms): preparacion …, capas …, desenfoque …, filtro …, destellos …, composicion …`.
  Medirlo no cuesta nada apreciable (son seis marcas de tiempo por fotograma).
- La imagen no cambia.

**Reinstalar:** el mod con OvGME (cambia `lensdof.dll`).

**Probar:** grabar un minuto con una toma normal y otra con mucho desenfoque (f/1.4 de cerca) y mandar el
`LensDOF.log`.

## v0.10.8

- **Kase Reflex 200: medias lunas hacia los bordes** (lo pidió el usuario, como en sus fotos de referencia). En los
  perfiles de espejos (`obstruction` mayor que 0) el ojo de gato (`cateye`) ya no encoge la rosquilla entera: la
  recorta por un lado, y hacia los bordes de la imagen queda una media luna. En el centro siguen siendo anillos
  completos. El perfil sube `cateye` a 0.8.
- Los demás perfiles no cambian. El configurador dibuja lo mismo en su vista previa.

Comprobado en el simulador (anillos en el centro, medias lunas en los bordes); no lo he visto en DCS.

**Reinstalar:** el mod con OvGME (cambian `lensdof.dll`, `lensdof.hlsl` y `LensDOF_perfiles.cfg`).

**Probar:** Kase Reflex 200 con luces o reflejos desenfocados repartidos por la imagen: anillos en el centro y medias
lunas en los bordes. Mirar hacia qué lado se abren y si el corte queda demasiado fuerte (se baja con `cateye`).

## v0.10.7

Cuatro perfiles reajustados con las fotos de referencia del usuario (solo cambian valores de `LensDOF_perfiles.cfg`):

- **Pentacon 135:** discos redondos hasta los bordes (menos ojo de gato), aro más fino y suave, fondo más cremoso. A
  contraluz, más velo, halo magenta junto a la luz y un círculo grande al otro lado del centro.
- **Supertele 600** (Sony FE 600 mm F4 GM): 11 láminas (estrella de 22 puntas al cerrar), discos limpios con el borde
  apenas marcado, menos ojo de gato y menos destellos.
- **Kase Reflex 200** (antes «Catadioptrico 500»; **cambia de nombre**): 200 mm, rosquillas de aro más fino y centro
  más vacío, que hacia los bordes se recortan; algo más de velo.
- **Dream Lens 50:** más halo sobre lo claro, discos con aro y centro apagado, ojo de gato más fuerte, algo más de
  remolino, curvatura de campo y viñeteo.

Comprobado solo en el simulador (forma de los discos); los destellos del Pentacon están puestos a ojo desde las
fotos y no los he visto en DCS.

**Reinstalar:** el mod con OvGME. Si tenías `profile = Catadioptrico 500` en tu `LensDOF.cfg` o en un botón de Touch
Portal, cámbialo por `Kase Reflex 200`. Si has editado tu `LensDOF_perfiles.cfg`, OvGME lo sustituye por el nuevo.

**Probar:** los cuatro perfiles con luces desenfocadas (reflejos, faros) en el centro y en los bordes, y el Pentacon
con el sol dentro de la imagen.

## v0.10.6

- **Desenfoques grandes menos «a bloques»** (vídeo del usuario: la espalda de un piloto muy cerca, a f/1.4 y f/1.5; las
  letras desenfocadas salían con bordes a bultos). Con radios grandes el número de muestras crecía muy despacio y
  quedaban pocas para tanto disco. Ahora crece antes con el radio (hasta 4 × `samples`, con el tope de 256 de siempre):
  con `samples = 64`, un desenfoque del 5 % del ancho pasa de unas 70 muestras a unas 170.
- El primer plano pasa poco a poco de una franja de desenfoque a otra (antes, con un corte en 3 y en 12 px).
- **Coste:** solo donde el desenfoque es grande (aperturas por debajo de f/2 o muy cerca del sujeto) la GPU trabaja
  más, hasta unas 2,5 veces en esas zonas. No lo he medido en DCS.

**Reinstalar:** el mod con OvGME (cambian `lensdof.dll` y `lensdof.hlsl`).

**Probar:** la misma toma (espalda del piloto, Helios 44-2 a f/1.4, Biotar 75, Trioplan 100): las letras desenfocadas
deben verse más lisas. Mirar también los fps en esa toma; si bajan demasiado, decirlo. Si aún se ve a bloques, probar
`samples = 128` en `LensDOF.cfg`.

## v0.10.5

- **Arreglo: la estrella y el velo del destello iban de un lado a otro cuando el sol no está en la imagen** (vídeo
  del usuario: dos aviones con los faros encendidos; el destello aparecía en la pista vacía, entre los dos, y se
  paseaba de uno a otro). Sin sol, el destello se ponía en el centro de todas las luces fuertes de la imagen. Ahora
  sigue a **una sola luz**: se queda con ella mientras siga ahí y solo cambia a otra si es el doble de fuerte; al
  cambiar salta de golpe y su brillo sube desde cero, sin cruzar la imagen.
- Con el sol en la imagen no cambia nada.

**Reinstalar:** el mod con OvGME (cambian `lensdof.dll` y `lensdof.hlsl`).

**Probar:** la misma toma del vídeo (aviones con faros en la pista, sol fuera de la imagen): la estrella debe quedarse
sobre el faro de un avión y no aparecer sobre la pista vacía.

## v0.10.4

- **La memoria de lo tapado (`history`) queda apagada por defecto** (lo pidió el usuario: sin ella el desenfoque se ve
  igual de bien y no da problemas). Sigue disponible con `history = 1`.
- **Arreglo:** banda clara por dentro del borde de lo que está casi enfocado (un poco por detrás del enfoque) cuando
  detrás hay un fondo claro muy desenfocado: el fondo de al lado se metía por dentro de la silueta.

No sé si esto quita del todo la «línea doble» de la captura del depósito rojo: en el simulador he reproducido y
quitado la banda clara, pero no la línea oscura de fuera.

Instalar: activa la nueva versión en OvGME (cambian `lensdof.dll`, `lensdof.hlsl` y `LensDOF.cfg`). Si usas tu propio
`LensDOF.cfg`, pon `history = 0`.

Qué probar: la misma toma del depósito rojo con el avión enfocado y el fondo muy desenfocado.

## v0.10.3

- **Arreglo:** unos segundos después de dejar la cámara quieta, en el borde de lo muy cercano aparecía su propia
  silueta nítida (una línea dura y trozos oscuros), y luego se iba. Pasaba mientras la memoria de lo tapado
  (`history`) se iba olvidando: donde faltaba parte de «lo de detrás», el hueco se rellenaba con la imagen nítida de
  lo de delante. Ahora se rellena con lo de delante ya desenfocado, así que no se ve ninguna silueta. Es el mismo
  fallo que dejaba a veces una línea tenue en el borde.

No lo he podido reproducir en la prueba de Wine (allí lo de delante tapa del todo): está arreglado por el análisis del
vídeo. Para comparar con y sin memoria: `history = 0` en `LensDOF.cfg` (Ctrl+Mayús+F10 lo relee).

Instalar: activa la nueva versión en OvGME (cambian `lensdof.dll` y `lensdof.hlsl`).

Qué probar: la misma toma: acercar con el zoom, dejar la cámara quieta 20 s y mirar el borde de la persona cercana.

## v0.10.2

- **Relleno de lo tapado, más suave** (cuando no hay memoria de fotogramas anteriores): detrás del borde borroso de lo
  muy cercano, el fondo inventado pasa poco a poco de lo que hay justo al lado a una media cada vez más amplia hacia
  dentro. Antes cambiaba de golpe de una a otra, y podían verse bloques.

Es un cambio pequeño: solo se nota donde lo de delante deja ver algo, y en la prueba la diferencia es de menos de un
nivel de 255 de media. La textura fina del fondo no se puede inventar: eso solo lo da la memoria (`history`).

Instalar: activa la nueva versión en OvGME (cambian `lensdof.dll` y `lensdof.hlsl`).

Qué probar: la toma de la fila de personas con la cámara quieta desde el principio (sin memoria): los bordes de las
personas cercanas, sin manchas ni bloques.

## v0.10.1

- **Arreglo:** con *Color Grading* desactivado en las opciones de DCS el mod dejaba de actuar (no encontraba el paso
  final de DCS, que reconocía por su tabla de color). Ahora lo reconoce también sin ella.

Instalar: activa la nueva versión en OvGME (cambia `lensdof.dll`).

Qué probar: con *Color Grading* desactivado, que el desenfoque vuelva a verse; el registro debe decir
`tone mapping: HDR en t0, sin LUT (Color Grading desactivado; bloom en t…)`. Y con un Color Grading puesto, que siga
como antes. Solo lo he podido comprobar con MSAA activado en tu registro: dime si sin MSAA y sin Color Grading
también actúa.

## v0.10.0

- **Memoria de lo tapado** (`history = 1`): el mod guarda lo que se vio en cada sitio en los fotogramas anteriores y lo
  recoloca en el actual con el movimiento de la cámara que da DCS. Cuando algo muy cercano y desenfocado tapa una
  parte de la escena que se vio hace un momento, detrás de su borde borroso se pone **lo que había de verdad**, en vez
  de un fondo inventado con lo de alrededor. Se guarda en dos capas (lo que no está delante del enfoque y lo que no
  está muy delante) y se va olvidando en unos segundos.
- El registro dice cada 10 s qué parte de lo tapado se había visto antes y cuánto se movió la imagen.

Límites: con la cámara quieta desde el principio no hay nada que recordar; lo que se mueve por sí mismo detrás (un
avión rodando) puede quedar unos segundos como estaba; con la cámara quieta y sin historial sigue el relleno de antes.
No está probado en DCS: depende de que DCS dé bien el movimiento de la cámara (`gPrevFrameTransform`).

Instalar: activa la nueva versión en OvGME (cambian `lensdof.dll`, `lensdof.hlsl` y `LensDOF.cfg`: clave `history`).

Qué probar:
- La toma de la fila de personas moviendo la cámara a lo largo: detrás de los bordes de las personas cercanas debe
  verse lo de detrás bien colocado. Si ves estelas, dobles o trozos fuera de sitio, prueba `history = 0` y dime.
- Mándame el `LensDOF.log`: la línea `historial: N % ... la imagen se movio X px` dice si DCS da el movimiento (con la
  cámara en movimiento X debe ser mayor que 0) y el `GPU … ms`.

## v0.9.2

Más arreglos en lo que está **delante del enfoque**, vistos en el vídeo de la fila de personas:

- **Borde duro y franja pálida alrededor de lo muy cercano:** el borde borroso de alguien muy cerca no se extendía sobre
  lo que estaba apenas por delante del enfoque (el fuselaje, la gente de detrás); en su lugar salía una franja lisa
  que se cortaba de golpe. Ahora lo de delante se reparte en tres franjas de desenfoque y lo más desenfocado tapa a lo
  que lo está menos.
- **Detrás del borde de lo muy cercano** se ve también lo que está delante del enfoque pero bastante menos desenfocado
  (antes solo lo enfocado y el fondo).

Instalar: activa la nueva versión en OvGME (cambian `lensdof.dll` y `lensdof.hlsl`; los .cfg no cambian).

Qué probar: la misma toma de la fila de personas con el avión enfocado detrás: los bordes de las personas más
cercanas deben fundirse con lo de detrás, sin franja ni corte. Mira el `GPU … ms` del registro.

## v0.9.1

Arreglos en el desenfoque de lo que está **delante del enfoque** (las capturas de la fila de aviones):

- **Manchas rectangulares** en superficies un poco por delante del enfoque cuando cerca había algo muy desenfocado
  (un ala, un cable): se rellenaban con una media muy borrosa del fondo, por bloques. Ahora cada punto usa su propio
  desenfoque, no el del más desenfocado de su zona.
- **Desenfoque distinto por zonas:** el mismo avión salía más o menos borroso según lo que tuviera cerca. Ahora las
  muestras se reparten para que los desenfoques pequeños y los grandes se calculen bien a la vez.
- **Cables y objetos finos** muy cerca: dejaban una línea nítida de otro color. Ahora detrás se ve el fondo de al lado.
- **Ojo de gato y remolino** (Helios, Biotar, Dream Lens, Supertele): lo que está muy cerca en los bordes de la imagen
  quedaba medio transparente y se veía nítido a través. Ahora tapa del todo.
- Lo que está apenas por delante del enfoque pasa a desenfocado poco a poco, sin saltos.

Instalar: activa la nueva versión en OvGME (cambian `lensdof.dll` y `lensdof.hlsl`; los .cfg no cambian).

Qué probar: la misma toma de la fila de aviones con el Moderno y el Helios 44-2, enfocando en distintos aviones: sin
manchas ni bloques, el ala de delante bien desenfocada y los cables difuminados. Mira también el `GPU … ms` del
registro: no debería subir.

## v0.9.0

- **Cuatro perfiles nuevos:**
  - **Pentacon 135** (f/2.8, 15 láminas): discos redondos a cualquier diafragma, con el borde marcado;
  - **Supertele 600** (f/4, actual): bokeh cremoso sin contorno, ojo de gato en los bordes, casi sin destellos;
  - **Catadioptrico 500** (f/5.6 fijo, de espejos): discos en **rosquilla**, sin color en los bordes, poco contraste;
  - **Dream Lens 50** (Canon 50 mm f/0.95): desenfoque enorme, halo sobre lo enfocado, ojo de gato y viñeteo fuertes.
- Claves nuevas de los perfiles: `obstruction` (espejo central del catadióptrico: fracción del radio del disco que
  queda a oscuras) y `fixed` (diafragma fijo: el número f es siempre `fopen`; las teclas y Touch Portal no lo cambian).
- Configurador: las dos claves nuevas y la rosquilla en la vista previa.

Aproximaciones: el Pentacon usa el esquema del triplete y el Supertele el del doble Gauss (no hay esquema de
teleobjetivo), así que sus fantasmas son orientativos; el Catadioptrico no lleva fantasmas, solo velo.

Instalar: activa la nueva versión en OvGME. **Sustituye `LensDOF_perfiles.cfg`** (ahí están los perfiles nuevos); si
tienes perfiles tuyos, cópialos al archivo nuevo. Camera6DOF no cambia.

Qué probar:
- Catadioptrico 500 con zoom fuerte y luces o reflejos detrás del avión: rosquillas. Que F7 / F8 y *tomar diafragma*
  no cambien su f/5.6.
- Dream Lens 50: con FOV medio ya desenfoca mucho; mira si el halo sobre el avión enfocado te parece excesivo.
- Supertele 600 y Pentacon 135 con FOV pequeño: fondo cremoso frente a discos con borde.
- El paso de un perfil a otro con transición (sobre todo hacia el Catadioptrico y desde él).

## v0.8.1

- El **aviso en pantalla** (perfil, diafragma y los avisos de Camera6DOF) viene **apagado** (`osd = 0`). Se enciende
  con `osd = 1` en `LensDOF.cfg`, en el configurador o con el botón de Touch Portal.

Instalar: activa la nueva versión en OvGME. Si guardaste tu `LensDOF.cfg`, pon en él `osd = 0` (o deja el del
paquete).

Qué probar: que no salga ningún texto al cambiar de lente o de diafragma, y que salga al encenderlo desde Touch Portal.

## v0.8.0

- **Bokeh con el carácter de cada lente**, ajustado con las fotos de referencia:
  - **luces puntuales con su disco:** cada reflejo o luz pequeña desenfocada se dibuja con el disco de la lente (hasta
    ahora se repartían con el resto de la imagen y salían borrosas). Es lo que da las «burbujas» del Trioplan;
  - **aro fino** en el borde (`rim_width`), centro más claro o más oscuro (`core_back`, `core_front`) y borde blando
    (valores negativos de `rim_…`);
  - **remolino** de verdad (`swirl`): hacia los bordes los discos son óvalos que giran alrededor del centro;
  - color del borde también **cálido** (`ca` negativo), como en los tripletes.
- **Destellos calculados desde la óptica de la lente:** los fantasmas salen del esquema óptico (`optics`: doble Gauss,
  triplete de Cooke o doble Gauss con adaptador anamórfico) y del tratamiento antirreflejos (`coating`): cada par de
  superficies da uno, con su sitio, tamaño y color. Además: **velo** (`veil`), **estrella de difracción** al cerrar el
  diafragma (`star`), raya anamórfica **cálida** (`streak_tint`) y dos fantasmas a mano por perfil (`ghost_a_…`,
  `ghost_b_…`), con los que el Anamorfico lleva su «cometa».
- **Perfiles:** Moderno, Helios 44-2, **Biotar 75** (nuevo), Trioplan 100 y Anamorfico, rehechos. Jupiter-9 y
  Hexagonal se quitan de momento.
- Ajuste nuevo `bokeh_sprites` (1): 0 apaga las luces con su disco, por si baja el rendimiento.
- Configurador: claves nuevas de los perfiles y vista previa con los mismos fantasmas, velo y estrella.

Aproximaciones que conviene saber: los esquemas ópticos son los de su familia (un doble Gauss y un triplete de libro),
no la receta exacta de cada objetivo; el cálculo es paraxial, así que los fantasmas son discos limpios; la estrella es
una fórmula, no la difracción real del diafragma; solo da destellos el sol (o la luz dominante), no cada luz.

Instalar: activa la nueva versión en OvGME. **Sustituye `LensDOF_perfiles.cfg`** (los perfiles antiguos funcionan,
pero sin lo nuevo) y `LensDOF.cfg` (clave nueva `bokeh_sprites`). Si en `LensDOF.cfg` tenías `profile = Jupiter-9` o
`Hexagonal`, elige otro. Camera6DOF no cambia.

Qué probar:
- **Rendimiento:** mira `GPU … ms` en `LensDOF.log` (con `debug = 1`) y compáralo con la v0.7.0. Si sube mucho en
  escenas con muchas luces, prueba `bokeh_sprites = 0` y dime la diferencia.
- Trioplan 100 con reflejos del sol o luces detrás del avión: burbujas con el aro fino y cálido.
- Helios 44-2 y Biotar 75 con zoom y fondo con luces o arboleda: remolino hacia los bordes (más en el Biotar).
- El sol dentro de la imagen con cada perfil: fantasmas, velo y, en el Anamorfico, la raya cálida y el cometa al otro
  lado del centro. Cierra el diafragma (Ctrl+Mayús+F8) con el Moderno o el Helios: debe salir la estrella.
- Que lo enfocado siga nítido y que no haya parpadeos en las luces al mover la cámara.

## v0.7.0

- **Cambio de foco de cine, diafragma y lente desde Touch Portal** (con Camera6DOF v0.24.0): se elige y después se
  *toma* con una transición de `transition` segundos (2 s). El foco va al avión elegido y queda fijo o lo sigue; el
  diafragma pasa poco a poco al número f elegido; el perfil pasa de una lente a otra **mezclando sus características**
  (las láminas cambian a mitad de camino, cuando el diafragma es un círculo, así que no se nota el salto).
- **Todos los ajustes desde fuera:** `LensDOF.set` acepta cualquier clave de `LensDOF.cfg` (y `profile`), con
  transición opcional. Camera6DOF los expone en Touch Portal para componer ajustes rápidos.
- **Aviso en pantalla** (`osd = 1`): al cambiar de perfil o de diafragma, y los avisos de Camera6DOF (avión, lente o
  diafragma elegidos). Lo dibuja el propio mod, así que también se ve en multijugador. Se apaga con `osd = 0` o desde
  Touch Portal.
- **Autofoco estable:** se queda con el avión enfocado mientras se vea; otro solo se lo quita si está mejor colocado
  durante `focus_switch` s seguidos (0,4 s); si se tapa (humo, otro avión), mantiene su distancia `focus_hold` s (0,6 s).
- **Más bokeh en las luces** (`bokeh_lights = 1`): los reflejos del sol en el metal y las luces pequeñas, en lo
  desenfocado, se refuerzan para que den discos como en una foto. Lo enfocado no cambia.
- Configurador: ajustes nuevos y tabla de controles de Touch Portal al día.

Instalar: activa la nueva versión en OvGME (sustituye tu `LensDOF.cfg`: las claves nuevas son `osd`, `transition`,
`bokeh_lights`, `focus_hold` y `focus_switch`). Para Touch Portal, instala también Camera6DOF v0.24.0 y reimporta su
plugin.

Qué probar:
- Desde Touch Portal: elegir avión y *tomar foco* (con y sin *seguir al objetivo*), *tomar* diafragma y lente: que las
  transiciones sean suaves y sin saltos en la forma del bokeh.
- El aviso en pantalla: que se lea bien y que se apague con `osd = 0`.
- Dos aviones cruzándose cerca del centro, o uno entrando en el humo: que el foco no salte.
- Reflejos del sol en los aviones con el fondo desenfocado: discos más visibles (si es demasiado, baja `bokeh_lights`).

## v0.6.0

Desenfoque rehecho para los discos grandes (zoom, número f bajo), a partir del vídeo con FOV 3° y radio de 96 px. Con
discos tan grandes salían tres fallos que con discos pequeños no se veían:

- **Primer plano que se desborda:** lo que está delante del punto enfocado se desenfoca en una capa aparte y se extiende
  **por encima** de lo enfocado, como en una cámara. Las piernas del vídeo ya no tienen la silueta recortada con un halo
  de puntos: su borde se difumina hacia fuera y por dentro deja ver lo que tapan.
- **Sin rayas ni trama en el fondo:** cada muestra resume la zona que le toca (pirámide de resoluciones de la imagen) y
  con discos grandes se usan más muestras (hasta el triple de `samples`). Ya no salen las rayas verticales ni la rejilla
  fina en el árbol o el avión desenfocados, y sin ruido la imagen no tiembla de un fotograma a otro.
- **Sin halos:** el fondo desenfocado solo recoge lo que está detrás del enfoque; ya no toma el color de lo enfocado
  que tiene al lado.
- **Valores del paquete:** `fnumber = 0` (cada perfil a su apertura máxima, donde mejor se ve su carácter; antes f/4) y
  `max_radius = 5` (antes 1). `max_radius` admite ahora hasta 10.
- El registro ya no se llena con avisos del compilador de shaders (solo se apuntan si hay un error).
- Confirmado: funciona con *Efectos de lente* de DCS en *Ninguno*.

Instalar: activa la nueva versión en OvGME. Si tienes tu propio `LensDOF.cfg`, OvGME lo sustituye por el del paquete:
vuelve a poner tus cambios o ajusta `fnumber` y `max_radius` (el configurador HTML lee y escribe el archivo).

Qué probar:
- La escena del vídeo (FOV 3°, piernas delante y personas enfocadas): bordes del primer plano suaves y sin halo de
  puntos, fondo liso sin rayas.
- Cambiar de perfil con Ctrl+Mayús+F9 con luces pequeñas o reflejos en el fondo: ahí se ve la forma de cada lente.
- El coste en la GPU (línea «estado 10s» del registro): antes 1,5 ms con discos de 96 px; ahora puede subir algo. Si
  pasa de 3 ms, baja `samples` a 48 y dime cuánto marca.

## v0.5.3

- **Fantasmas sin saltos:** su posición sale ahora de la dirección del sol que da DCS, la misma que usan sus propios
  efectos de lente. Se mueven suaves y predecibles con la cámara, siempre en la línea sol-centro. Su brillo sigue siendo
  la luz que se ve alrededor del sol: se apagan suaves si una hélice o el avión lo tapan, o si sale de la imagen. En la
  v0.5.2 seguían al centro de todas las luces fuertes, que saltaba de un reflejo a otro.
- **Detección del tone mapping más flexible:** busca la imagen HDR y la LUT de color en cualquier ranura (t0-t7), no
  solo en t0 y t4. Con *Efectos de lente* en *Ninguno*, DCS podía dibujar de otra forma y el mod no hacía nada.
- **Diagnóstico:** si no encuentra el tone mapping, el registro (cada 10 s) dice qué dibujos de pantalla completa ve
  DCS, para poder adaptarlo.

Instalar: activa la nueva versión en OvGME. Los ajustes no cambian.

Qué probar:
- El vuelo del vídeo: los fantasmas deben moverse suaves con la cámara, en la línea del sol.
- Pon *Efectos de lente* en *Ninguno* en DCS y mira si el mod funciona. Si no, manda `Logs\LensDOF.log`: las líneas
  «sin tone mapping; dibujo de pantalla completa visto…» dicen qué cambia.
- Si dejas *Efectos de lente* en *Destello* o *Suciedad+Destello*, DCS añade sus propios fantasmas a los del mod. Mejor
  *Suciedad* o *Ninguno*.

## v0.5.2

Fantasmas rehechos, a partir del vídeo de la v0.5.1. Los de la v0.5.1 tomaban la forma de toda la zona brillante
(el sol con su halo y las nubes claras): salían manchas grandes y planas que saltaban al mover la cámara.

- **Fantasmas** como en un objetivo real:
  - un solo grupo, el de la luz dominante (normalmente el sol), en la línea que la une con el centro de la imagen;
  - discos limpios con la forma del diafragma del perfil: ovalados en el Anamorfico, con láminas en el Hexagonal y
    redondos en los demás;
  - borde suave, algo más brillante, con un poco de color;
  - su brillo sigue a la cantidad de sol que se ve: si queda tapado (hélices, fuselaje), se apagan. Un reflejo
    pequeño apenas da fantasmas.
- **Raya anamórfica** más suave en vertical.
- **Configurador:**
  - pestaña **Controles**, con una tabla de las teclas, los botones de Touch Portal (con Camera6DOF) y los archivos
    del mod;
  - la vista previa dibuja los fantasmas nuevos.

Instalar: activa la nueva versión en OvGME. Los ajustes no cambian: puedes conservar tu `LensDOF.cfg`.

Qué probar:
- La misma escena del vídeo: el C-130 a contraluz, girando alrededor. Los fantasmas deberían ser discos limpios en
  la línea del sol, y apagarse cuando una hélice o el avión tapen el sol.
- Si siguen pareciendo demasiado fuertes, baja `flare` en `LensDOF.cfg` (0.5, por ejemplo).
- Si ves discos lilas o hexágonos que no cambian con `flare = 0`, son los efectos de lente propios de DCS (opción de
  gráficos), no de este mod.

## v0.5.1

Destellos rehechos: en la v0.5.0 salían con cualquier cosa brillante y con muy mala calidad.

- **Qué luces dan destellos:** solo las pequeñas que son mucho más brillantes que la media de la imagen y que su
  entorno, es decir, el sol y sus reflejos pequeños. El cielo junto al sol, las nubes o un reflejo grande en la cabina ya
  no los dan.
- **`flare_threshold` es ahora relativo:** cuántas veces más brillante que la media de la imagen (16 en el paquete),
  así que no depende de la exposición. El brillo medio se adapta en medio segundo.
- **Fantasmas:** discos suaves con la forma del diafragma y un tinte ligero, en lugar de manchas de colores saturados
  con forma de flor.
- **Raya anamórfica:** continua y suave, sin huecos ni líneas cortadas, y un poco suavizada en vertical.
- La prueba en Wine incluye ahora un reflejo grande y muy brillante, que no debe dar destellos, y comprueba que la raya
  no tiene huecos.

Instalar: activa la nueva versión en OvGME. Si guardaste `LensDOF.cfg`, cambia `flare_threshold` a 16: el valor
antiguo (8) tenía otro significado.

Qué probar: el mismo vuelo de las capturas, recorriendo los perfiles con Ctrl+Mayús+F9. Solo el sol, y sus reflejos
pequeños en el avión, deberían dar destellos. Si salen demasiados, sube `flare_threshold` (24, 32…); si no salen,
bájalo (8, 12…).

## v0.5.0

Configurador HTML.

- `DCS-Depth-of-Field-Configurador.html`, en el zip junto al LEEME, se abre con el navegador y no necesita internet:
  - pestaña **Ajustes**: todo `LensDOF.cfg`, con su explicación;
  - pestaña **Perfiles de lente**: cambiar, duplicar, crear, renombrar y borrar perfiles, con una vista previa de la
    forma del bokeh, el viñeteo y los destellos (y un control del número f).
- Abre tus archivos (o arrástralos a la página) y descarga el resultado. Conserva los comentarios, escribe ASCII y CRLF
  como espera DCS y marca lo que cambiaste.
- La forma del bokeh de la vista previa es la del shader; las pruebas comprueban que coinciden.

Instalar: activa la nueva versión en OvGME. El configurador va en la raíz del zip, así que no se copia a DCS: ábrelo
desde el zip o desde la carpeta de mods de OvGME.

Qué probar:
- Abre tu `LensDOF.cfg` en el configurador, cambia el número f, descárgalo, ponlo en `Scripts\LensDOF\` y pulsa
  Ctrl+Mayús+F10 en DCS.
- Crea un perfil nuevo, elígelo en la pestaña Ajustes, descarga los dos archivos y prueba el perfil en DCS.

## v0.4.0

Efectos de lente sobre toda la imagen. Todos se ajustan.

- **Viñeteo:** las esquinas, más oscuras; baja al cerrar el diafragma.
- **Aberración cromática lateral:** el rojo y el azul se separan hacia las esquinas.
- **Destellos de las luces fuertes:**
  - fantasmas, manchas de color al otro lado del centro;
  - raya horizontal anamórfica (perfil Anamorfico).
- **Respiración de foco:** la imagen se amplía un poco al enfocar cerca, entre `breath_near` y `breath_far`.
- Cada perfil trae sus valores (claves nuevas en `LensDOF_perfiles.cfg`). En `LensDOF.cfg` hay un multiplicador por efecto:
  `vignette`, `ca_lateral`, `flare` y `breathing` (0 = apagado). También se pueden cambiar en vivo desde la API de Lua.
- Con todos los efectos apagados, lo enfocado no se toca, como en la v0.3.0. Con alguno encendido se reescribe toda la imagen.
- El desenfoque en los bordes de la imagen hace espejo en lugar de amontonar muestras en el borde.

Instalar: guarda antes `LensDOF.cfg` y `LensDOF_perfiles.cfg` si los cambiaste; los dos traen claves nuevas.

Qué probar:
- **Viñeteo y aberración:** cambia de perfil con Ctrl+Mayús+F9. El Helios es el que más viñeteo y aberración lateral tiene.
- **Destellos:** con el sol o reflejos en la imagen, prueba el perfil Anamorfico. Si salen destellos con cualquier cosa,
  sube `flare_threshold`; si no salen nunca, bájalo.
- **Respiración:** sigue un avión que se acerca y se aleja; para verla más, pon `breathing = 3`.
- **Coste:** el «GPU ms» de `Logs\LensDOF.log` con efectos (`flare = 1`) y sin ellos (todos a 0).

## v0.3.0

Conexión con Camera6DOF y API de Lua.

- **API de Lua**: la DLL deja la tabla global `LensDOF` en el entorno de los hooks de DCS. Con ella otros mods pueden:
  - mandar el enfoque (`focus`);
  - cambiar ajustes en vivo (`set`);
  - elegir el perfil y el diafragma (`profile`, `aperture`);
  - leer el estado (`info`).
- **Enfoque externo** (`focus_external = 1`): Camera6DOF puede mandar la distancia al avión que sigue la cámara. Si deja de
  llegar (0,5 s), vuelve el enfoque automático.
- La conexión del lado de Camera6DOF está preparada como parche en `dev/camera6dof/`, a falta de aplicarlo en su
  repositorio. Incluye:
  - el enfoque al avión de la vista de avión y del seguimiento;
  - botones y estados de Touch Portal: encender / apagar, perfil, diafragma, enfoque al avión y modo de enfoque.
- El estado del enfoque se lee de la GPU cada 10 fotogramas, no cada 60.
- Búfer de estado de la GPU más compatible: un búfer tipado de 32 bits en lugar de uno estructurado.
- **Pruebas con la DLL de verdad en Wine**: la API de Lua y el dibujo completo, con una escena que imita a DCS (HDR,
  profundidad, stencil y tone mapping) y el compilador de shaders de Microsoft. Comprueban que:
  - se encuentra el tone mapping;
  - se enfoca al modelo a la distancia correcta;
  - el avión enfocado no cambia;
  - el fondo sale desenfocado sin perder luz.

Instalar: si cambiaste `LensDOF.cfg`, guárdalo antes. Después activa la nueva versión en OvGME.

Qué probar:
- que todo siga como en la v0.2.0;
- que `Logs\LensDOF.log` diga «API de Lua: tabla global LensDOF»;
- que `dcs.log` diga «lensdof 0.3.0 cargado (API de Lua: tabla LensDOF)».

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
