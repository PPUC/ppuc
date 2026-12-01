-- PPUC game kit: a tilt gives every ball back.
--
-- Tilted, a ball scores nothing and makes no shots (kit.tilted(), kit.score),
-- so no mode will release a ball it holds: the game names its ball devices
-- and how each throws its ball out, and the kit kicks every one that holds a
-- ball at the tilt, and every one a ball reaches later, in a multiball too:
--
--   kit.tilt.devices{
--     [machine.switch.saloon_popper] = function() game.ejectSaloon() end,
--     ...
--   }
--
-- A ball comes to rest for kit.tilt.settleMs (300) before the kick. A device
-- that takes its ball some other way (a gun loading from a popper) asks for
-- the kick itself: kit.tilt.eject(switch). The flippers, jets and slings are
-- ppuc's: its tilt switch stops the boards' fast-switch outputs.

local T = {settleMs = 300}
kit.tilt = T

local devices = {}               -- switch -> kick function
local pending = {}               -- switch -> timer, one kick chain per device

function T.devices(map) devices = map or {} end

function T.eject(sw)
  if pending[sw] or not devices[sw] then return end
  pending[sw] = kit.after(T.settleMs, function()
    pending[sw] = nil
    if kit.tilted() and kit.hw.switch(sw) then devices[sw]() end
  end)
end

kit.on("tilt", function()
  for sw in pairs(devices) do
    if kit.hw.switch(sw) then T.eject(sw) end
  end
end)
kit.on("switchClosed", function(sw)
  if devices[sw] and kit.tilted() then T.eject(sw) end
end)
