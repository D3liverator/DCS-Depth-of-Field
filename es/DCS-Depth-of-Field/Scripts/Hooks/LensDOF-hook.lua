-- DCS-Depth-of-Field (LensDOF) - Deliverator
-- Carga Scripts\LensDOF\lensdof.dll: profundidad de campo nativa, insertada antes del tone mapping de DCS.
-- Registro en Logs\LensDOF.log. Ajustes en Scripts\LensDOF\LensDOF.cfg.
-- Para desactivarlo: borrar este archivo o crear Scripts\LensDOF\LensDOF.off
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
    note(log.INFO, 'lensdof cargado')
else
    note(log.ERROR, 'lensdof: ' .. tostring(err))
end
