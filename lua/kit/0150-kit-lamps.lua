-- PPUC game kit: lamps.
--
-- Every lamp shows a composition of the claims on it. Claims come from
-- running modes (self:lamp(n, state), released when the mode stops; the
-- base game's long-lived features are persistent modes) and from light
-- shows (kit.lamps.show, above everything, ending by themselves).
--
-- A claim is "on", "off", "blink" or a table:
--   {"blink", rate = "fast"|"slow"|ms, color = "FF0000",
--    share = true,   -- take turns with other sharing claims of the same priority
--    weak = true}    -- only shown when no normal claim exists (progress lamps)
--
-- Composition per lamp:
--   1. shows win;
--   2. normal claims beat weak ones;
--   3. the highest priority wins ("top", what WPC ROMs do) – unless several
--      claims at that priority set `share`, then they alternate every
--      kit.lamps.shareMs, but only on a clear insert (machine.insert[n] ==
--      "clear"): on a colored insert alternating colors would lie, so the
--      first claim wins. A clear insert also takes the colour of the mode
--      that claims it when the claim names none.
--
-- kit.lamps.set(n, state) is the lowest layer (priority 0) for simple
-- games; Dirty Harry uses persistent modes instead.

local Lamps = {}
kit.lamps = Lamps

Lamps.shareMs = 500
Lamps.rates = {slow = 250, fast = 100}   -- ms on / ms off

local base = {}
local shows = {}       -- n -> {claim, until}
local sharing = {}     -- n -> {timer, index}

local function normalize(c)
  if c == nil then return nil end
  if c == true then return {state = "on"} end
  if c == false then return {state = "off"} end
  if type(c) == "string" then return {state = c} end
  return {state = c[1] or c.state or "on", rate = c.rate, color = c.color,
          share = c.share, weak = c.weak}
end

local function insertIsClear(n)
  return machine and machine.insert and machine.insert[n] == "clear"
end

-- The claim a lamp shows now, and whether it alternates.
local function compose(n)
  local s = shows[n]
  if s and s.untilMs > kit.hw.now() then return s.claim, nil end
  local claims = kit.modes and kit.modes.lampClaims(n) or {}
  if base[n] then claims[#claims + 1] = {priority = 0, claim = base[n]} end
  local strong, weak = {}, {}
  for _, c in ipairs(claims) do
    local nc = normalize(c.claim)
    nc.priority = c.priority
    -- a clear insert takes the colour of the mode that claims it, unless the
    -- claim names one (an arrow blinking in the running mode's colour)
    if not nc.color and c.mode and type(c.mode.color) == "string" and insertIsClear(n) then
      nc.color = c.mode.color
    end
    if nc.weak then weak[#weak + 1] = nc else strong[#strong + 1] = nc end
  end
  local list = #strong > 0 and strong or weak
  if #list == 0 then return {state = "off"}, nil end
  local top = list[1]
  local turn = {}
  for _, c in ipairs(list) do
    if c.priority == top.priority and c.share then turn[#turn + 1] = c end
  end
  if #turn > 1 and insertIsClear(n) then return turn[1], turn end
  return top, nil
end

local function drive(n, c)
  local rate = c.rate and (Lamps.rates[c.rate] or c.rate) or nil
  kit.hw.lamp(n, c.state, {rate = rate, color = c.color})
end

function Lamps.refresh(n)
  local c, turn = compose(n)
  local sh = sharing[n]
  if turn then
    if not sh then
      sh = {index = 1}
      sharing[n] = sh
      local function tick()
        local _, t = compose(n)
        if not t then sharing[n] = nil; Lamps.refresh(n); return end
        sh.index = sh.index % #t + 1
        drive(n, t[sh.index])
        sh.timer = kit.after(Lamps.shareMs, tick)
      end
      sh.timer = kit.after(Lamps.shareMs, tick)
    end
    drive(n, turn[((sh.index - 1) % #turn) + 1])
    return
  end
  if sh then
    sh.timer:cancel()
    sharing[n] = nil
  end
  drive(n, c)
end

function Lamps.set(n, state)
  base[n] = state
  Lamps.refresh(n)
end

-- A light show on one lamp for ms, above every mode.
function Lamps.show(n, claim, ms)
  shows[n] = {claim = normalize(claim), untilMs = kit.hw.now() + ms}
  Lamps.refresh(n)
  kit.after(ms + 1, function() Lamps.refresh(n) end)
end

-- A dark playfield but for the lamps in `keep` (numbers): every other lamp
-- of machine.lamp is off, above every claim, until the handle's release().
function Lamps.blackout(keep)
  local set, dark = {}, {}
  for _, n in ipairs(keep or {}) do set[n] = true end
  for _, n in pairs(machine and machine.lamp or {}) do
    if not set[n] and not dark[n] then
      dark[n] = true
      Lamps.show(n, "off", 24 * 60 * 60 * 1000)
    end
  end
  return {release = function()
    for n in pairs(dark) do Lamps.endShow(n) end
    dark = {}
  end}
end

-- Ends a light show on one lamp early (a tutorial that is cut short).
function Lamps.endShow(n)
  if not shows[n] then return end
  shows[n] = nil
  Lamps.refresh(n)
end

function Lamps.state(n)
  return kit.hw.lamps[n] or "off"
end

function Lamps.resetBase()
  local all = {}
  for n in pairs(base) do all[#all + 1] = n end
  base = {}
  for _, n in ipairs(all) do Lamps.refresh(n) end
end
