-- Prueba de la API de Lua de lensdof.dll en Wine (sin DCS): lua.exe prueba_api.lua <carpeta Scripts\LensDOF>
-- Escribe "FALLO ..." por cada comprobacion que falla y "fin N fallos" al final.
local dir = arg[1]
package.cpath = dir .. '\\?.dll;' .. package.cpath
local fallos = 0
local function ok(c, msg) print((c and '  ok  ' or 'FALLO ') .. msg); if not c then fallos = fallos + 1 end end

local m = require('lensdof')
ok(type(LensDOF) == 'table' and m == LensDOF, 'require devuelve la tabla global LensDOF')
ok(type(LensDOF.version) == 'string', 'version ' .. tostring(LensDOF.version))
local ps = LensDOF.profiles()
ok(type(ps) == 'table' and #ps >= 5 and ps[1] == 'Moderno', 'perfiles: ' .. table.concat(ps, ', '))
ok(LensDOF.profile() == 'Moderno', 'perfil inicial Moderno')
ok(LensDOF.profile(3) == ps[3], 'perfil por numero')
ok(LensDOF.profile('+1') == ps[4] and LensDOF.profile('-1') == ps[3], 'perfil siguiente / anterior')
ok(LensDOF.profile('helios 44-2') == 'Helios 44-2', 'perfil por nombre (sin mayusculas)')
ok(LensDOF.profile('no existe') == 'Helios 44-2', 'perfil desconocido: no cambia')
ok(math.abs(LensDOF.aperture(0) - 2) < 1e-3, 'fnumber = 0 en LensDOF.cfg: plena apertura del Helios (f/2)')
ok(math.abs(LensDOF.aperture(1) - 2.8) < 1e-3 and math.abs(LensDOF.aperture(1) - 4) < 1e-3, 'cerrar el diafragma: 2.8, 4')
ok(math.abs(LensDOF.aperture(-1) - 2.8) < 1e-3 and math.abs(LensDOF.aperture(-1) - 2) < 1e-3, 'abrir el diafragma: 2.8, 2')
ok(math.abs(LensDOF.aperture(-1) - 2) < 1e-3, 'no abre mas que la apertura maxima del Helios (f/2)')
ok(math.abs(LensDOF.aperture(1) - 2.8) < 1e-3, 'cerrar: 2.8')
ok(LensDOF.set('fnumber', 5.6) == true and math.abs(LensDOF.aperture(0) - 5.6) < 1e-3, 'set fnumber')
ok(LensDOF.set('xyz', 1) == false and LensDOF.set(nil) == false, 'set de un ajuste desconocido: false')
ok(LensDOF.set('enabled', false) == true and LensDOF.info().enabled == false, 'set enabled false')
LensDOF.set('enabled', true)
LensDOF.focus(250)
local i = LensDOF.info()
ok(math.abs(i.external - 250) < 1e-3, 'enfoque externo 250 m')
LensDOF.set('focus_external', 0)
ok(LensDOF.info().external == 0, 'focus_external = 0: se ignora el enfoque externo')
LensDOF.set('focus_external', 1)
LensDOF.focus(); LensDOF.focus('a'); LensDOF.focus(-5)
ok(LensDOF.info().external == 0, 'focus() sin numero valido: automatico')
LensDOF.focus(120)
local t0 = os.clock(); while os.clock() - t0 < 0.7 do end
ok(LensDOF.info().external == 0, 'el enfoque externo caduca a los 0,5 s')
ok(i.profile == 'Helios 44-2' and i.profile_i == 2 and i.fopen == 2, 'info: perfil, numero y apertura maxima')
-- v0.7: transiciones, mezcla de perfiles, aviso en pantalla y todos los ajustes
local function wait(s) local t = os.clock(); while os.clock() - t < s do end end
LensDOF.set('fnumber', 2.8)
ok(LensDOF.set('fnumber', 8, 0.6) == true and LensDOF.info().transitioning == true, 'set con segundos: transicion en marcha')
wait(0.3)
local fm = LensDOF.info().fnumber
ok(fm > 2.9 and fm < 7.9, string.format('a mitad de la transicion, entre f/2.8 y f/8 (f/%.2f)', fm))
wait(0.45)
ok(math.abs(LensDOF.info().fnumber - 8) < 1e-3 and LensDOF.info().transitioning == false, 'al acabar la transicion: f/8')
LensDOF.set('fnumber', 0)
ok(LensDOF.profile('Moderno', 0.6) == 'Moderno' and LensDOF.info().transitioning == true, 'perfil con segundos: mezcla en marcha')
wait(0.3)
fm = LensDOF.info().fnumber
ok(fm > 1.45 and fm < 1.95, string.format('a mitad de la mezcla Helios (f/2) -> Moderno (f/1.4): f/%.2f', fm))
wait(0.45)
ok(math.abs(LensDOF.info().fnumber - 1.4) < 1e-3 and LensDOF.info().transitioning == false, 'al acabar la mezcla: f/1.4 del Moderno')
ok(LensDOF.set('profile', 'Biotar 75') == true and LensDOF.profile() == 'Biotar 75', 'set profile por nombre')
ok(LensDOF.set('profile', 'no existe') == false, 'set profile desconocido: false')
ok(LensDOF.osd('x') == false and LensDOF.info().osd == false, 'osd = 0 en el paquete: el aviso viene apagado')
-- v0.11.0: punto del centro (sin dibujo no llega ninguno, pero la API responde)
do local n, d, r = LensDOF.picked()
  ok(n == 0 and d == 0 and r == 0, 'picked: sin puntos todavia (0, 0, 0)')
  ok(LensDOF.pick() == false, 'pick: sin el efecto en marcha devuelve false')
  local n2 = LensDOF.picked(); ok(n2 == 0, 'picked: sigue sin puntos') end
LensDOF.set('osd', 1)
ok(LensDOF.osd('Prueba de aviso') == true, 'osd: se muestra')
LensDOF.set('osd', 0)
ok(LensDOF.osd('x') == false and LensDOF.info().osd == false, 'osd = 0: no se muestra')
LensDOF.set('osd', 1)
local vals = { bokeh_lights = 2, focus_hold = 1, focus_switch = 0.5, transition = 3, strength = 2, max_radius = 4, samples = 48,
  vignette = 0.5, ca_lateral = 0.5, flare = 0.5, breathing = 0.5, focus_area = 0.4, focus_smooth = 0.5, sensor_mm = 24 }
local bad = {}
for k, v in pairs(vals) do
  if LensDOF.set(k, v) ~= true or math.abs((LensDOF.info()[k] or -1) - v) > 1e-3 then bad[#bad + 1] = k end
end
ok(#bad == 0, 'set de todos los ajustes numericos y su valor en info() ' .. table.concat(bad, ' '))
ok(LensDOF.set('strength', 1, 0.5) == true and LensDOF.info().transitioning == true, 'strength con transicion')
LensDOF.set('fnumber', 0)
ok(LensDOF.profile('Kase Reflex 200') == 'Kase Reflex 200' and math.abs(LensDOF.aperture(0) - 5.6) < 1e-3, 'Kase Reflex 200 a f/5.6')
ok(math.abs(LensDOF.aperture(1) - 5.6) < 1e-3 and math.abs(LensDOF.aperture(-1) - 5.6) < 1e-3, 'diafragma fijo: no se cierra ni se abre')
LensDOF.set('fnumber', 11)
ok(math.abs(LensDOF.aperture(0) - 5.6) < 1e-3, 'diafragma fijo: fnumber = 11 no lo cambia')
LensDOF.set('fnumber', 0)
ok(LensDOF.profile('Dream Lens 50') == 'Dream Lens 50' and math.abs(LensDOF.aperture(0) - 0.95) < 1e-3, 'Dream Lens 50 a f/0.95')
LensDOF.profile('Moderno')
-- v0.11.2: un valor que no es un numero (0/0, infinito) no se acepta y no cambia el ajuste
LensDOF.set('strength', 2); LensDOF.set('samples', 48)
ok(LensDOF.set('strength', 0/0) == false and LensDOF.info().strength == 2, 'set con NaN: se rechaza')
ok(LensDOF.set('samples', 0/0) == false and LensDOF.info().samples == 48, 'set de un entero con NaN: se rechaza')
ok(LensDOF.set('strength', math.huge) == false and LensDOF.info().strength == 2, 'set con infinito: se rechaza')
ok(LensDOF.set('strength', 1, 0/0) == true and LensDOF.info().strength == 1, 'transicion con NaN: al momento')
local m2 = require('lensdof')
ok(m2 == LensDOF, 'segundo require: misma tabla')
print('fin ' .. fallos .. ' fallos')
