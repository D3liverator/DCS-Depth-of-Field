# Conexión con Camera6DOF (propuesta)

Parche para **DCS-Camera6DOF v0.23.0** que conecta Camera6DOF con LensDOF. Se guarda aquí porque desde este repositorio no
se toca el de Camera6DOF: se aplica allí cuando el usuario lo pida.

- `dof.lua` (motor): al final de cada fotograma manda `LensDOF.focus(d)`. `d` es la distancia del plano de enfoque del avión
  de la **vista de avión** o, con el **seguimiento**, la del avión del grupo más próximo al centro de la imagen. Sin avión,
  fuera de F11 o con el avión fuera de la imagen (más de 40° del centro) no manda nada. En ese caso LensDOF vuelve solo a su
  enfoque automático: el enfoque externo caduca a los 0,5 s.
- `hook_dof.lua` (hook):
  - botones remotos `dof_toggle`, `dof_follow`, `dof_profile_next`, `dof_profile_prev`, `dof_f_open`, `dof_f_close` y
    `dof_mode`, cada uno con su aviso en pantalla;
  - estado `dof=-1|0|1 dof_prof= dof_f= dof_focus= dof_src= dof_follow= dof_mode=`.
- Plugin de Touch Portal **v25**: acción *Profundidad de campo (DCS-Depth-of-Field)* y sus estados para el destino actual
  y para cada instancia (con colores).
- LEEME (sección «Profundidad de campo (DCS-Depth-of-Field)» y control remoto), `CLAUDE.md` y la prueba `t_dof.py`
  (17 comprobaciones con un `LensDOF` de prueba).

Comprobado sobre `main` de Camera6DOF (0df8791, v0.23.0): el parche aplica limpio. Todas las pruebas siguen igual que en su
línea base, y `t_dof.py` es nueva. La única que falla, `t_cfg38.py`, ya fallaba sin el parche: necesita un adjunto que no
está en el entorno.

Para aplicarlo en el repositorio de Camera6DOF:

```
git am /ruta/a/0001-Profundidad-de-campo-con-DCS-Depth-of-Field-propuest.patch
```

Después, el flujo de versión de Camera6DOF: subir la versión, añadir la entrada del CHANGELOG, ejecutar `sh dev/touchportal/build.sh`
y avisar de que hay que reimportar el plugin de Touch Portal.

## API de LensDOF (tabla global `LensDOF` en el entorno de los hooks)

| Función | Qué hace |
|---|---|
| `LensDOF.focus(m)` | Enfoque externo en metros (0 o nil = automático). Caduca a los 0,5 s: hay que repetirlo cada fotograma. Se ignora con `focus_external = 0`. |
| `LensDOF.set(nombre, valor)` | Ajuste en vivo: `enabled`, `debug`, `fnumber`, `strength`, `max_radius`, `samples`, `focus_mode`, `focus_area`, `focus_manual`, `focus_smooth`, `focus_external`. Devuelve `true` si lo conoce. |
| `LensDOF.profile([x])` | Elige perfil por nombre, número (desde 1), `'+1'` / `'next'` o `'-1'` / `'prev'`. Devuelve el nombre del perfil en uso. |
| `LensDOF.profiles()` | Lista de nombres de los perfiles. |
| `LensDOF.aperture(paso)` | `1` cierra un paso, `-1` abre uno y `0` no cambia nada. Devuelve el número f. |
| `LensDOF.info()` | Tabla con `version`, `enabled`, `debug`, `profile`, `profile_i`, `profile_n`, `fnumber`, `fopen`, `focus_mode`, `focus_external`, `external`, `running` y, cuando la GPU ya ha respondido, `focus`, `target`, `source` (`centro` / `modelo` / `externo` / `fijo`), `fov`, `near` y `far`. |
| `LensDOF.version` | Versión de la DLL. |

Las llamadas son seguras desde cualquier hilo de Lua de DCS. La DLL protege sus datos con un bloqueo frente al hilo de
dibujo.
