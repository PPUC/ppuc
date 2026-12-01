-- PPUC game kit: machine memory (values that outlive a game).
--
-- What a ROM keeps in NVRAM beside the audits: auto-adjusted difficulty,
-- champion records. Named values, numbers or strings:
--
--   kit.nv.get("eb_level", 2)        -- with a default for the first time
--   kit.nv.set("eb_level", 3)
--
-- Stored through ppuc.nvGet/ppuc.nvSet, in the game folder's state/ on the
-- USB stick. Where they are missing (the offline sim, an older ppuc) the
-- values live in memory and start over when the rules are loaded again
-- (logged once).

local NV = {}
kit.nv = NV

local memory = {}
local warned = false

local function persistent()
  if ppuc.nvGet and ppuc.nvSet then return true end
  if not warned then
    warned = true
    kit.log("ppuc.nvGet/nvSet missing: machine memory (kit.nv) is not kept over a restart")
  end
  return false
end

function NV.get(name, default)
  local v
  if persistent() then v = ppuc.nvGet(name) else v = memory[name] end
  if v == nil then return default end
  return v
end

function NV.set(name, value)
  if persistent() then ppuc.nvSet(name, value) else memory[name] = value end
end
