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
ok(type(ps) == 'table' and #ps >= 6 and ps[1] == 'Moderno', 'perfiles: ' .. table.concat(ps, ', '))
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
local m2 = require('lensdof')
ok(m2 == LensDOF, 'segundo require: misma tabla')
print('fin ' .. fallos .. ' fallos')
