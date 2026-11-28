-- DCS-Depth-of-Field (LensDOF) - Deliverator
-- Carga Scripts\LensDOF\lensdof.dll: profundidad de campo nativa, insertada antes del tone mapping de DCS.
-- Registro en Logs\LensDOF.log. Ajustes en Scripts\LensDOF\LensDOF.cfg y perfiles en LensDOF_perfiles.cfg.
-- Para desactivarlo: borrar este archivo o crear Scripts\LensDOF\LensDOF.off
-- La DLL deja la tabla global LensDOF en el entorno de los hooks (la usa Camera6DOF para enfocar al avion):
--   LensDOF.focus(m), LensDOF.set(nombre, valor), LensDOF.profile([x]), LensDOF.profiles(), LensDOF.aperture(paso), LensDOF.info(),
--   LensDOF.osd(texto), LensDOF.pick(), LensDOF.picked()
local function note(level, msg)
    pcall(function() log.write('LensDOF', level, msg) end)
end
local ok, err = pcall(function()
    local lfs = require('lfs')
    local dir = lfs.writedir() .. 'Scripts\\LensDOF\\'
    package.cpath = package.cpath .. ';' .. dir .. '?.dll'
    require('lensdof')
end)
if ok then
    if type(LensDOF) == 'table' then
        note(log.INFO, 'lensdof ' .. tostring(LensDOF.version) .. ' cargado (API de Lua: tabla LensDOF)')
    else
        note(log.INFO, 'lensdof cargado (sin API de Lua; ver Logs\\LensDOF.log)')
    end
else
    note(log.ERROR, 'lensdof: ' .. tostring(err))
end
