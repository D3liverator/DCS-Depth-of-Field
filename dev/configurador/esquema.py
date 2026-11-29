# -*- coding: utf-8 -*-
"""Esquema del configurador: claves de LensDOF.cfg y de LensDOF_perfiles.cfg, con su tipo, limites, paso, seccion y
textos. Los valores por defecto salen de los archivos del paquete (es/), no de aqui. Los limites tienen que caber dentro
de los que aplica la DLL (dev/tests/t_configurador.py comprueba que las claves son las mismas que entiende lensdof.c).

Tipos: num (numero; paso decide los decimales), int, bool (0/1), choice (opciones [(valor, texto)]), profile (nombre de un
perfil), en los perfiles tambien.
"""

AJUSTES = [
    ('General', 'Efecto, perfil y depuración', [
        dict(k='enabled', t='bool', label='Efecto encendido', desc='Ctrl+Mayús+F12 lo enciende y apaga durante el juego.'),
        dict(k='profile', t='profile', label='Perfil de lente', desc='El carácter del desenfoque (pestaña «Perfiles de lente»). Ctrl+Mayús+F9 cambia de perfil en el juego.'),
        dict(k='osd', t='bool', label='Aviso en pantalla', desc='Texto abajo en el centro al cambiar de perfil o de diafragma, y los avisos de Camera6DOF (avión elegido, lente elegida…).'),
        dict(k='transition', t='num', min=0, max=30, step=0.1, label='Transición (s)', desc='Lo que tarda el cambio al «tomar» foco, diafragma o lente desde Camera6DOF / Touch Portal. 0 = al momento.'),
        dict(k='debug', t='choice', label='Modo de depuración', opts=[(0, '0 · normal'), (1, '1 · mapa de desenfoque'), (2, '2 · solo copia la imagen'), (3, '3 · calcula sin escribir'), (4, '4 · solo detecta'), (5, '5 · prueba de coste (cambia cada 10 s; ver el registro)')],
             desc='Ctrl+Mayús+F11 los recorre. El mapa tiñe de rojo lo de delante, de azul lo de detrás y de verde los modelos, con un cuadro en el punto enfocado.'),
    ]),
    ('Lente', 'Cuánto desenfoca', [
        dict(k='fnumber', t='num', min=0, max=32, step=0.1, label='Número f', desc='Menor = menos zona enfocada. 0 = plena apertura del perfil. Ctrl+Mayús+F7 / F8 abren y cierran un paso.'),
        dict(k='sensor_mm', t='num', min=10, max=70, step=1, label='Ancho del sensor (mm)', desc='Con el FOV da la distancia focal. 36 = formato completo.'),
        dict(k='strength', t='num', min=0, max=20, step=0.05, label='Fuerza', desc='Multiplicador artístico: 1 = lente real. A las distancias de un airshow la lente real desenfoca poco: súbela para exagerar.'),
        dict(k='max_radius', t='num', min=0.1, max=10, step=0.1, label='Radio máximo (%)', desc='Tope del desenfoque, en % del ancho de la imagen (hasta 10).'),
        dict(k='samples', t='int', min=8, max=256, step=8, label='Muestras del bokeh', desc='Calidad frente a coste en la GPU. Con discos grandes se usan hasta el triple.'),
        dict(k='warn', t='bool', label='Aviso si el mod no funciona', desc='Si DCS dibuja la escena y el mod no consigue aplicarse (por ejemplo, tras una actualización de DCS), sale un aviso arriba en el centro durante 15 segundos. El motivo queda en LensDOF.log.'),
        dict(k='history', t='bool', label='Memoria de lo tapado (experimental)', desc='Detrás del borde borroso de lo que está muy cerca se pone lo que se vio allí en fotogramas anteriores (al mover la cámara), en vez de inventarlo. Apágalo si ves estelas.'),
        dict(k='bokeh_sprites', t='bool', label='Luces con su disco', desc='Cada luz puntual desenfocada se dibuja con el disco de la lente (aro, color, remolino). Es lo que da el bokeh de «burbujas». Apágalo si baja el rendimiento.'),
        dict(k='bokeh_lights', t='num', min=0, max=5, step=0.1, label='Más bokeh en las luces', desc='Refuerza las luces pequeñas (reflejos del sol en el metal, luces de navegación) en lo desenfocado, para que den discos como en una foto. 0 = apagado.'),
    ]),
    ('Enfoque', 'Dónde enfoca', [
        dict(k='focus_mode', t='choice', opts=[(0, 'Centro de la imagen'), (1, 'Modelo más próximo al centro'), (2, 'Modelo más cercano a la cámara')], label='Enfoque automático',
             desc='Los modelos son aviones, vehículos… (stencil de DCS). Si no hay ninguno en la zona, enfoca el centro.'),
        dict(k='focus_area', t='num', min=0.05, max=1, step=0.05, label='Zona de búsqueda', desc='Alto de la zona donde se buscan modelos (fracción del alto de la imagen).'),
        dict(k='focus_external', t='bool', label='Enfoque desde Camera6DOF', desc='Acepta el enfoque que manda otro mod (el avión de la vista de avión o del seguimiento de Camera6DOF). Si deja de llegar, vuelve el automático.'),
        dict(k='focus_manual', t='num', min=0, max=20000, step=1, label='Enfoque fijo (m)', desc='0 = automático.'),
        dict(k='focus_hold', t='num', min=0, max=10, step=0.1, label='Mantener el avión perdido (s)', desc='Si el avión enfocado se tapa (humo, otro avión), se mantiene su distancia este tiempo.'),
        dict(k='focus_switch', t='num', min=0, max=10, step=0.1, label='Tiempo para cambiar de avión (s)', desc='Otro avión tiene que estar mejor colocado este tiempo seguido para quitarle el enfoque al actual. 0 = cambia al momento.'),
        dict(k='focus_smooth', t='num', min=0, max=5, step=0.05, label='Suavizado del enfoque (s)', desc='Lo que tarda en llegar a la nueva distancia.'),
        dict(k='focus_max', t='num', min=100, max=100000, step=100, label='Enfoque máximo (m)', desc='Al mirar al cielo.'),
        dict(k='focus_spread', t='num', min=0, max=0.2, step=0.005, label='Separación de los puntos del centro', desc='Enfoque al centro: el más cercano de 5 puntos (fracción del alto).'),
    ]),
    ('Efectos', 'Efectos de lente sobre toda la imagen', [
        dict(k='vignette', t='num', min=0, max=3, step=0.05, label='Viñeteo', desc='Multiplica el del perfil. 0 = apagado, 1 = como el perfil, 2 = el doble.'),
        dict(k='ca_lateral', t='num', min=0, max=5, step=0.05, label='Aberración cromática lateral', desc='Rojo y azul separados en las esquinas. Multiplica la del perfil.'),
        dict(k='flare', t='num', min=0, max=5, step=0.05, label='Destellos', desc='Fantasmas y raya anamórfica de las luces fuertes. Multiplica los del perfil.'),
        dict(k='flare_threshold', t='num', min=0.5, max=200, step=0.5, label='Umbral de los destellos', desc='Una luz pequeña da destellos si es este número de veces más brillante que la media de la imagen (el sol y sus reflejos). Súbelo si salen demasiados; bájalo si no salen.'),
        dict(k='breathing', t='num', min=-5, max=5, step=0.1, label='Respiración de foco', desc='Multiplica la del perfil (negativo = al revés). La imagen se amplía un poco al enfocar cerca.'),
        dict(k='breath_near', t='num', min=1, max=1000, step=1, label='Respiración: cerca (m)', desc='Enfocando aquí (o más cerca), la respiración es completa.'),
        dict(k='breath_far', t='num', min=100, max=100000, step=100, label='Respiración: lejos (m)', desc='Enfocando aquí (o más lejos), no hay respiración.'),
    ]),
    ('Avanzado', 'Solo si algo falla', [
        dict(k='transpose', t='bool', label='Matrices traspuestas', desc='Solo si la distancia de enfoque sale absurda en el registro.'),
    ]),
]

PERFILES = [
    ('Diafragma', [
        dict(k='fopen', t='num', min=0.95, max=16, step=0.05, label='Apertura máxima (f)', desc='El número f nunca baja de aquí.'),
        dict(k='blades', t='int', min=0, max=16, step=1, label='Láminas', desc='0 = círculo perfecto.'),
        dict(k='rotation', t='num', min=0, max=180, step=1, label='Giro del polígono (grados)'),
        dict(k='roundness', t='num', min=0, max=1, step=0.05, label='Redondez', desc='0 = lados rectos, 1 = círculo.'),
        dict(k='open_round', t='bool', label='Redondo a plena apertura', desc='Las láminas se ven al cerrar un paso.'),
        dict(k='fixed', t='bool', label='Diafragma fijo', desc='El número f es siempre la apertura máxima (catadióptricos): no se puede cerrar.'),
        dict(k='obstruction', t='num', min=0, max=0.9, step=0.01, label='Espejo central', desc='Catadióptrico: fracción del radio del disco que tapa el espejo. Da los discos en rosquilla. 0 = sin espejo.'),
        dict(k='squeeze', t='num', min=0.5, max=3, step=0.05, label='Anamórfico', desc='Más de 1 = discos ovalados en vertical.'),
    ]),
    ('Carácter del bokeh', [
        dict(k='rim_back', t='num', min=-1, max=3, step=0.05, label='Borde del disco, detrás', desc='Más de 0 = borde brillante («pompa de jabón»); menos de 0 = borde blando que se apaga.'),
        dict(k='rim_front', t='num', min=-1, max=3, step=0.05, label='Borde del disco, delante', desc='Lo mismo para lo que está delante del enfoque. En muchas lentes es lo contrario del de detrás.'),
        dict(k='rim_width', t='num', min=0.02, max=1, step=0.01, label='Ancho del borde', desc='Fracción del radio: 0,4 ancho y suave; 0,05 un aro fino (Trioplan).'),
        dict(k='core_back', t='num', min=-1, max=2, step=0.05, label='Centro del disco, detrás', desc='Más de 0 = centro más brillante que el resto; menos de 0 = más oscuro.'),
        dict(k='core_front', t='num', min=-1, max=2, step=0.05, label='Centro del disco, delante'),
        dict(k='cateye', t='num', min=0, max=0.9, step=0.05, label='Ojo de gato', desc='Discos recortados hacia los bordes de la imagen.'),
        dict(k='swirl', t='num', min=0, max=0.9, step=0.01, label='Remolino', desc='Hacia los bordes los discos se estrechan en la dirección radial y giran alrededor del centro (Helios, Biotar). 0,4 = el disco queda al 60 % de ancho.'),
        dict(k='field', t='num', min=-1, max=1, step=0.05, label='Curvatura de campo', desc='Más de 0 = las esquinas enfocan más lejos.'),
        dict(k='ca', t='num', min=-0.5, max=0.5, step=0.01, label='Color en los bordes del bokeh', desc='Más de 0 = verde detrás y magenta delante; menos de 0 = cálido detrás y azulado delante (tripletes).'),
        dict(k='highlight', t='num', min=0, max=3, step=0.05, label='Realce de luces'),
        dict(k='glow', t='num', min=0, max=1, step=0.05, label='Halo a plena apertura', desc='Suaviza lo enfocado (aberración esférica).'),
    ]),
    ('Efectos sobre toda la imagen', [
        dict(k='vignette', t='num', min=0, max=1, step=0.05, label='Viñeteo', desc='A plena apertura; baja al cerrar.'),
        dict(k='ca_lat', t='num', min=0, max=0.02, step=0.0001, label='Aberración cromática lateral', desc='Separación de rojo y azul en las esquinas (fracción del ancho).'),
        dict(k='breathing', t='num', min=-10, max=10, step=0.1, label='Respiración de foco (%)', desc='Cuánto se amplía la imagen al enfocar cerca frente a lejos.'),
    ]),
    ('Destellos del sol', [
        dict(k='optics', t='choice', opts=[(0, 'Ninguno (sin fantasmas)'), (1, 'Doble Gauss (Biotar, Helios, Planar)'), (2, 'Triplete de Cooke (Trioplan)'), (3, 'Doble Gauss con adaptador anamórfico')], label='Esquema óptico',
             desc='Los fantasmas se calculan desde él: cada par de superficies da uno, con su sitio, tamaño y color.'),
        dict(k='coating', t='choice', opts=[(0, 'Sin tratar'), (1, 'Una capa'), (2, 'Multicapa')], label='Tratamiento antirreflejos', desc='Sin tratar: fantasmas fuertes y blancos. Una capa: ámbar y púrpura. Multicapa: tenues, verdes y magenta.'),
        dict(k='focal', t='num', min=10, max=1200, step=1, label='Distancia focal (mm)', desc='Da el tamaño de los fantasmas.'),
        dict(k='ghosts', t='num', min=0, max=5, step=0.05, label='Fantasmas', desc='Intensidad. Crecen al abrir el diafragma y toman su forma.'),
        dict(k='ghost_a_gain', t='num', min=0, max=5, step=0.05, label='Fantasma A a mano: intensidad', desc='Un fantasma puesto a mano, para los que el esquema no da (0 = no hay).'),
        dict(k='ghost_a_pos', t='num', min=-3, max=3, step=0.05, label='Fantasma A: sitio', desc='Por la posición del sol respecto al centro: 1 = sobre el sol, 0 = en el centro, -1 = enfrente.'),
        dict(k='ghost_a_size', t='num', min=0.003, max=0.5, step=0.001, label='Fantasma A: radio', desc='Fracción del ancho de la imagen.'),
        dict(k='ghost_a_tint', t='num', min=0, max=1, step=0.05, label='Fantasma A: color', desc='0 = crema, 0,5 = blanco, 1 = violeta.'),
        dict(k='ghost_b_gain', t='num', min=0, max=5, step=0.05, label='Fantasma B a mano: intensidad', desc='Un fantasma puesto a mano, para los que el esquema no da (0 = no hay).'),
        dict(k='ghost_b_pos', t='num', min=-3, max=3, step=0.05, label='Fantasma B: sitio', desc='Por la posición del sol respecto al centro: 1 = sobre el sol, 0 = en el centro, -1 = enfrente.'),
        dict(k='ghost_b_size', t='num', min=0.003, max=0.5, step=0.001, label='Fantasma B: radio', desc='Fracción del ancho de la imagen.'),
        dict(k='ghost_b_tint', t='num', min=0, max=1, step=0.05, label='Fantasma B: color', desc='0 = crema, 0,5 = blanco, 1 = violeta.'),
        dict(k='veil', t='num', min=0, max=3, step=0.05, label='Velo', desc='Resplandor alrededor del sol y negros levantados.'),
        dict(k='star', t='num', min=0, max=3, step=0.05, label='Estrella de difracción', desc='Una punta por cada lado recto del diafragma; crece al cerrarlo. Solo en el sol.'),
        dict(k='streak', t='num', min=0, max=5, step=0.05, label='Raya anamórfica', desc='Raya horizontal de las luces fuertes.'),
        dict(k='streak_len', t='num', min=0.05, max=1, step=0.05, label='Largo de la raya', desc='Fracción del ancho de la imagen.'),
        dict(k='streak_tint', t='num', min=0, max=1, step=0.05, label='Color de la raya', desc='0 = azul, 1 = cálido.'),
    ]),
]

# valores que toma la DLL cuando un perfil no trae una clave (profDefaults en lensdof.c)
PERFIL_DEF = dict(fopen=1.4, blades=9, rotation=0, roundness=1, open_round=1, squeeze=1, rim_front=0, rim_back=0, cateye=0,
                  field=0, ca=0, highlight=0, glow=0, vignette=0, ca_lat=0, ghosts=0, streak=0, streak_len=0.3, breathing=0,
                  swirl=0, rim_width=0.4, core_back=0, core_front=0, optics=0, coating=2, focal=50, veil=0, star=0, streak_tint=0,
                  ghost_a_pos=0, ghost_a_size=0, ghost_a_gain=0, ghost_a_tint=0, ghost_b_pos=0, ghost_b_size=0, ghost_b_gain=0, ghost_b_tint=0, obstruction=0, fixed=0)

# Controles del mod para la pestaña «Controles» del configurador: [titulo, nota, [(control, que hace)]].
# Las teclas tienen que coincidir con las de keyEdge() en lensdof.c (dev/tests/t_configurador.py lo comprueba).
CONTROLES = [
    ('Teclado', 'Con la ventana de DCS en primer plano. Mayús = Shift.', [
        ('Ctrl+Mayús+F12', 'Enciende / apaga el efecto'),
        ('Ctrl+Mayús+F9', 'Siguiente perfil de lente'),
        ('Ctrl+Mayús+F7', 'Abre el diafragma un paso (f menor: menos zona enfocada); nunca por debajo de la apertura máxima del perfil'),
        ('Ctrl+Mayús+F8', 'Cierra el diafragma un paso (f mayor: más zona enfocada)'),
        ('Ctrl+Mayús+F6', 'Enfoca el punto que hay en el centro de la imagen y lo sigue (lo sigue Camera6DOF v0.35.0 o posterior: si el punto está en un avión, va con él; si no, queda fijo en el mundo)'),
        ('Ctrl+Mayús+F5', 'Suelta el punto: vuelve el enfoque automático'),
        ('Ctrl+Mayús+F10', 'Relee LensDOF.cfg, LensDOF_perfiles.cfg y los shaders sin reiniciar DCS'),
        ('Ctrl+Mayús+F11', 'Siguiente modo de depuración: 0 normal, 1 mapa de desenfoque, 2 solo copia, 3 calcula sin escribir, 4 solo detecta'),
    ]),
    ('Touch Portal: profundidad de campo', 'Acción «Profundidad de campo» del plugin de Camera6DOF (v0.24.0 o posterior). Elegir no cambia nada: «tomar» lo aplica con la transición.', [
        ('Encender / apagar', 'Como Ctrl+Mayús+F12'),
        ('Foco: avión anterior / siguiente', 'Elige un avión de la misión para el foco (el primero de la lista es «Automático»); la cámara no se mueve'),
        ('Foco: tomar', 'Lleva el foco al avión elegido en el tiempo de la transición; después lo deja fijo o, con «seguir al objetivo», lo sigue. Con «Automático» elegido, vuelve el autofoco'),
        ('Foco: seguir al objetivo', 'Enciende / apaga que el foco siga al avión tomado'),
        ('Foco: automático', 'Vuelve el enfoque automático (con la vista de avión o el seguimiento de Camera6DOF, al avión que lleva la cámara)'),
        ('Diafragma: abrir / cerrar un paso', 'Elige el número f'),
        ('Diafragma: tomar', 'Pasa al número f elegido en el tiempo de la transición'),
        ('Lente: perfil anterior / siguiente', 'Elige perfil de lente'),
        ('Lente: tomar', 'Pasa al perfil elegido mezclando las dos lentes en el tiempo de la transición'),
        ('Modo de enfoque automático', 'Centro, modelo más próximo al centro o modelo más cercano a la cámara'),
        ('Aviso en pantalla', 'Enciende / apaga el aviso de LensDOF'),
    ]),
    ('Touch Portal: ajustes', 'Acción «Profundidad de campo: ajuste»: cualquier ajuste de la pestaña Ajustes (y el perfil por su nombre), al momento o con la transición. Varias en un botón componen ajustes rápidos.', [
        ('Ajuste + valor', 'Por ejemplo «Número f» = 2.8, «Fuerza» = 3, «Perfil de lente» = Helios 44-2. No se guarda en LensDOF.cfg'),
        ('Al momento / Con transición', 'Con transición, los números (f, fuerza, radio, efectos, luces) y el perfil cambian poco a poco'),
    ]),
    ('Archivos', 'En Saved Games\\DCS\\Scripts\\LensDOF\\ (el registro, en Saved Games\\DCS\\Logs\\).', [
        ('LensDOF.off', 'Si existe (vacío vale), LensDOF no se carga: para apagarlo sin desinstalar'),
        ('LensDOF.cfg', 'Ajustes (pestaña Ajustes). Ctrl+Mayús+F10 los aplica'),
        ('LensDOF_perfiles.cfg', 'Perfiles de lente (pestaña Perfiles de lente). Ctrl+Mayús+F10 los aplica'),
        ('Logs\\LensDOF.log', 'Registro: cada 10 s fps, coste en la GPU y enfoque; cada cambio de perfil o de diafragma'),
    ]),
]
