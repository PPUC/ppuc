-- PPUC game kit: settings.
--
-- Operator settings: values a machine owner may change (ball save time,
-- difficulty, a broken device switched off). A game declares them once
-- with a default and a range; a custom game or the operator changes them
-- by name:
--
--   kit.settings.define{
--     {"ball_save_time", 6, min = 3, max = 15, about = "seconds"},
--     {"gun_disabled", false, about = "broken gun: gun features fall back"},
--   }
--   kit.setting("ball_save_time")            --> 6
--   kit.settings.set("ball_save_time", 8)
--
-- Rule values that are part of the game design (mode values, timers) are
-- not operator settings; they live in plain tables in the game's
-- settings.lua.
--
-- PPUC runs free play: pricing and coin settings do not exist.
--
-- In ppuc, every setting is also an adjustment in the service menu (coin door
-- open, ENTER): ppuc.defineAdjustment registers it and hands back the value
-- the operator set, kept on the USB stick; a change made at the machine comes
-- back through ppuc.onAdjustmentChanged and is emitted as "settingChanged".
-- A name ppuc has an adjustment for itself (balls_per_game, tilt_warnings)
-- is that one. A label can be given (label = "..."); otherwise the name is
-- turned into one. Without ppuc (the offline sim) settings are local.

local Settings = {}
kit.settings = Settings

local defs, order = {}, {}

local function labelFor(name)
  local text = name:gsub("_", " ")
  return text:sub(1, 1):upper() .. text:sub(2)
end

-- Registers the setting as a ppuc adjustment and takes over the operator's
-- value. A definition ppuc refuses stays a local setting, logged once.
local function adjustment(def)
  if not (ppuc and ppuc.defineAdjustment) then return end
  local ok, value = pcall(ppuc.defineAdjustment, {
    name = def.name, label = def.label or labelFor(def.name), default = def.default,
    min = def.min, max = def.max, choices = def.values, about = def.about,
  })
  if not ok then
    kit.log("setting %s is not in the service menu: %s", def.name, tostring(value))
  elseif value ~= nil then
    def.value = value
  end
end

function Settings.define(list)
  for _, d in ipairs(list) do
    local name = d[1]
    if defs[name] then error("setting defined twice: " .. name, 2) end
    local def = {name = name, default = d[2], value = d[2], min = d.min, max = d.max,
                 values = d.values, about = d.about, rom = d.rom, label = d.label}
    defs[name] = def
    order[#order + 1] = def
    adjustment(def)
  end
end

-- Changed at the machine, in ppuc's service menu.
if ppuc then
  function ppuc.onAdjustmentChanged(name, value)
    local def = defs[name]
    if def and def.value ~= value then
      def.value = value
      kit.emit("settingChanged", name, value)
    end
  end
end

local function lookup(name)
  local def = defs[name]
  if not def then error("unknown setting " .. tostring(name), 3) end
  return def
end

function kit.setting(name)
  return lookup(name).value
end

function Settings.set(name, value)
  local def = lookup(name)
  if type(def.default) == "number" then
    if type(value) ~= "number" then error("setting " .. name .. " takes a number", 2) end
    if def.min and value < def.min then value = def.min end
    if def.max and value > def.max then value = def.max end
  elseif def.values then
    local ok = false
    for _, v in ipairs(def.values) do if v == value then ok = true end end
    if not ok then error("setting " .. name .. " has no value " .. tostring(value), 2) end
  elseif type(def.default) == "boolean" and type(value) ~= "boolean" then
    error("setting " .. name .. " takes true or false", 2)
  end
  def.value = value
  kit.emit("settingChanged", name, value)
end

function Settings.reset()
  for _, def in ipairs(order) do def.value = def.default end
end

function Settings.list()
  return order
end
