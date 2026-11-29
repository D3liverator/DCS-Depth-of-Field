DCS-Depth-of-Field v0.11.3 - Deliverator

Profundidad de campo de camara de verdad para DCS World, tambien en la vista libre (F11):
enfoca solo al avion mas proximo al centro de la imagen y desenfoca el fondo y lo de delante
segun el FOV (distancia focal) y el numero f, con bokeh y perfiles de lente que imitan
objetivos clasicos (Helios 44-2, Biotar 75, Trioplan 100...), con vineteo, aberracion
cromatica, destellos y respiracion de foco ajustables. Pensado para grabar airshows.
Una DLL propia (LensDOF) que se mete justo antes del tone mapping de DCS: no usa ReShade.

INSTALACION (OvGME)
- Este mod va en Saved Games\DCS, no en la carpeta de instalacion de DCS: usalo en un
  perfil de OvGME cuyo destino sea Saved Games\DCS (y otro para cada instancia).
- No renombres el zip: OvGME necesita que se llame igual que la carpeta DCS-Depth-of-Field.
- No toca la instalacion de DCS: no rompe el Integrity Check.

TECLAS
- Ctrl+Mayus+F12  encender / apagar el efecto
- Ctrl+Mayus+F11  modo de depuracion (0 normal, 1 mapa de desenfoque...)
- Ctrl+Mayus+F10  releer los ajustes (Scripts\LensDOF\LensDOF.cfg) sin reiniciar DCS
- Ctrl+Mayus+F9   siguiente perfil de lente (Moderno, Helios 44-2, Biotar 75, Trioplan...)
- Ctrl+Mayus+F7/F8  abrir / cerrar el diafragma un paso
- Ctrl+Mayus+F6   enfocar y seguir el punto del centro de la imagen (con Camera6DOF)
- Ctrl+Mayus+F5   soltar ese punto (vuelve el enfoque automatico)

Con Camera6DOF (desde su version con profundidad de campo) enfoca al avion que sigue la
camara y se maneja desde Touch Portal.

Registro en Logs\LensDOF.log. Para quitarlo del todo sin OvGME: crea un archivo
Scripts\LensDOF\LensDOF.off.
Para cambiar ajustes y perfiles: DCS-Depth-of-Field-Configurador.html (en el zip; se abre
con el navegador). Instrucciones completas en LEEME.md (dentro del zip).
