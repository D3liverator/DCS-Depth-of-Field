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
        dict(k='debug', t='choice', label='Modo de depuración', opts=[(0, '0 · normal'), (1, '1 · mapa de desenfoque'), (2, '2 · solo copia la imagen'), (3, '3 · calcula sin escribir'), (4, '4 · solo detecta')],
             desc='Ctrl+Mayús+F11 los recorre. El mapa tiñe de rojo lo de delante, de azul lo de detrás y de verde los modelos, con un cuadro en el punto enfocado.'),
    ]),
    ('Lente', 'Cuánto desenfoca', [
        dict(k='fnumber', t='num', min=0, max=32, step=0.1, label='Número f', desc='Menor = menos zona enfocada. 0 = plena apertura del perfil. Ctrl+Mayús+F7 / F8 abren y cierran un paso.'),
        dict(k='sensor_mm', t='num', min=10, max=70, step=1, label='Ancho del sensor (mm)', desc='Con el FOV da la distancia focal. 36 = formato completo.'),
        dict(k='strength', t='num', min=0, max=20, step=0.05, label='Fuerza', desc='Multiplicador artístico: 1 = lente real. A las distancias de un airshow la lente real desenfoca poco: súbela para exagerar.'),
        dict(k='max_radius', t='num', min=0.1, max=10, step=0.1, label='Radio máximo (%)', desc='Tope del desenfoque, en % del ancho de la imagen (hasta 10).'),
        dict(k='samples', t='int', min=8, max=256, step=8, label='Muestras del bokeh', desc='Calidad frente a coste en la GPU. Con discos grandes se usan hasta el triple.'),
    ]),
    ('Enfoque', 'Dónde enfoca', [
        dict(k='focus_mode', t='choice', opts=[(0, 'Centro de la imagen'), (1, 'Modelo más próximo al centro'), (2, 'Modelo más cercano a la cámara')], label='Enfoque automático',
             desc='Los modelos son aviones, vehículos… (stencil de DCS). Si no hay ninguno en la zona, enfoca el centro.'),
        dict(k='focus_area', t='num', min=0.05, max=1, step=0.05, label='Zona de búsqueda', desc='Alto de la zona donde se buscan modelos (fracción del alto de la imagen).'),
        dict(k='focus_external', t='bool', label='Enfoque desde Camera6DOF', desc='Acepta el enfoque que manda otro mod (el avión de la vista de avión o del seguimiento de Camera6DOF). Si deja de llegar, vuelve el automático.'),
        dict(k='focus_manual', t='num', min=0, max=20000, step=1, label='Enfoque fijo (m)', desc='0 = automático.'),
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
        dict(k='rotation', t='num', min=0, max=90, step=1, label='Giro del polígono (grados)'),
        dict(k='roundness', t='num', min=0, max=1, step=0.05, label='Redondez', desc='0 = lados rectos, 1 = círculo.'),
        dict(k='open_round', t='bool', label='Redondo a plena apertura', desc='Las láminas se ven al cerrar un paso.'),
        dict(k='squeeze', t='num', min=0.5, max=3, step=0.05, label='Anamórfico', desc='Más de 1 = discos ovalados en vertical.'),
    ]),
    ('Carácter del bokeh', [
        dict(k='rim_back', t='num', min=0, max=3, step=0.05, label='Borde brillante detrás', desc='«Pompa de jabón» (Trioplan).'),
        dict(k='rim_front', t='num', min=0, max=3, step=0.05, label='Borde brillante delante'),
        dict(k='cateye', t='num', min=0, max=0.9, step=0.05, label='Ojo de gato', desc='Discos recortados hacia los bordes; con la curvatura de campo da el remolino del Helios.'),
        dict(k='field', t='num', min=-1, max=1, step=0.05, label='Curvatura de campo', desc='Más de 0 = las esquinas enfocan más lejos.'),
        dict(k='ca', t='num', min=0, max=0.3, step=0.01, label='Color en los bordes del bokeh', desc='Verde detrás y magenta delante.'),
        dict(k='highlight', t='num', min=0, max=3, step=0.05, label='Realce de luces'),
        dict(k='glow', t='num', min=0, max=1, step=0.05, label='Halo a plena apertura', desc='Suaviza lo enfocado (aberración esférica).'),
    ]),
    ('Efectos sobre toda la imagen', [
        dict(k='vignette', t='num', min=0, max=1, step=0.05, label='Viñeteo', desc='A plena apertura; baja al cerrar.'),
        dict(k='ca_lat', t='num', min=0, max=0.01, step=0.0001, label='Aberración cromática lateral', desc='Separación de rojo y azul en las esquinas (fracción del ancho).'),
        dict(k='ghosts', t='num', min=0, max=3, step=0.05, label='Fantasmas', desc='Reflejos de las luces fuertes al otro lado del centro.'),
        dict(k='streak', t='num', min=0, max=3, step=0.05, label='Raya anamórfica', desc='Raya horizontal azulada de las luces fuertes.'),
        dict(k='streak_len', t='num', min=0.05, max=1, step=0.05, label='Largo de la raya', desc='Fracción del ancho de la imagen.'),
        dict(k='breathing', t='num', min=-10, max=10, step=0.1, label='Respiración de foco (%)', desc='Cuánto se amplía la imagen al enfocar cerca frente a lejos.'),
    ]),
]

# valores que toma la DLL cuando un perfil no trae una clave (profDefaults en lensdof.c)
PERFIL_DEF = dict(fopen=1.4, blades=9, rotation=0, roundness=1, open_round=1, squeeze=1, rim_front=0, rim_back=0, cateye=0,
                  field=0, ca=0, highlight=0, glow=0, vignette=0, ca_lat=0, ghosts=0, streak=0, streak_len=0.3, breathing=0)

# Controles del mod para la pestaña «Controles» del configurador: [titulo, nota, [(control, que hace)]].
# Las teclas tienen que coincidir con las de keyEdge() en lensdof.c (dev/tests/t_configurador.py lo comprueba).
CONTROLES = [
    ('Teclado', 'Con la ventana de DCS en primer plano. Mayús = Shift.', [
        ('Ctrl+Mayús+F12', 'Enciende / apaga el efecto'),
        ('Ctrl+Mayús+F9', 'Siguiente perfil de lente'),
        ('Ctrl+Mayús+F7', 'Abre el diafragma un paso (f menor: menos zona enfocada); nunca por debajo de la apertura máxima del perfil'),
        ('Ctrl+Mayús+F8', 'Cierra el diafragma un paso (f mayor: más zona enfocada)'),
        ('Ctrl+Mayús+F10', 'Relee LensDOF.cfg, LensDOF_perfiles.cfg y los shaders sin reiniciar DCS'),
        ('Ctrl+Mayús+F11', 'Siguiente modo de depuración: 0 normal, 1 mapa de desenfoque, 2 solo copia, 3 calcula sin escribir, 4 solo detecta'),
    ]),
    ('Touch Portal (con Camera6DOF)', 'Acción «Profundidad de campo» del plugin de Camera6DOF, cuando incluya la conexión con DCS-Depth-of-Field. Cada botón saca un aviso en pantalla.', [
        ('Encender / apagar', 'Como Ctrl+Mayús+F12'),
        ('Perfil siguiente / anterior', 'Cambia de perfil de lente'),
        ('Abrir / Cerrar diafragma', 'Como Ctrl+Mayús+F7 / F8'),
        ('Enfoque al avión (encender / apagar)', 'Enfoca el avión de la vista de avión o del seguimiento de Camera6DOF, o deja el enfoque automático de LensDOF'),
        ('Modo de enfoque automático', 'Centro, modelo más próximo al centro o modelo más cercano a la cámara'),
    ]),
    ('Archivos', 'En Saved Games\\DCS\\Scripts\\LensDOF\\ (el registro, en Saved Games\\DCS\\Logs\\).', [
        ('LensDOF.off', 'Si existe (vacío vale), LensDOF no se carga: para apagarlo sin desinstalar'),
        ('LensDOF.cfg', 'Ajustes (pestaña Ajustes). Ctrl+Mayús+F10 los aplica'),
        ('LensDOF_perfiles.cfg', 'Perfiles de lente (pestaña Perfiles de lente). Ctrl+Mayús+F10 los aplica'),
        ('Logs\\LensDOF.log', 'Registro: cada 10 s fps, coste en la GPU y enfoque; cada cambio de perfil o de diafragma'),
    ]),
]
