-- PPUC game kit: mode tutorials in attract mode.
--
-- A mode can explain itself. Give it a `tutorial` table and the kit shows
-- it in attract mode, one mode after the other: the text on the DMD (and on
-- the backbox screen once ppuc has a slide call, see below) while the
-- mode's shots and lamps flash on the playfield.
--
--   local CarChase = kit.mode{name = "car_chase", ...,
--     tutorial = {
--       title = "Car Chase",                 -- default: the mode name
--       text = "Shoot the ramp and both loops before time runs out.",
--       shots = {"left_ramp", "left_loop"},  -- lamps of these shots flash
--       lamps = {machine.lamp.car_chase},    -- and these (numbers or names)
--       durationMs = 8000,                   -- default: kit.tutorials.durationMs
--       alternate = {{"bullet_1", "bullet_2"}, {"river"}},  -- these take turns
--                                            -- instead (kit.tutorials.alternateMs)
--       colors = {contraband = {"FF0000", "00FF00"}},  -- on, changing colour
--     }}                                     -- every alternateMs (an RGB insert)
--
-- Without `shots` the mode's config.shots are used (shots = {} for none),
-- plus the `lamps`. A shot's
-- lamps come from its definition: kit.shots.define("left_ramp",
-- {switches = {...}, lamps = {45}}). A variant writes or replaces a
-- tutorial with kit.configure("car_chase", {tutorial = {...}}).
--
-- The cycle: kit.tutorials.startDelayMs after attract begins, then every
-- mode with a tutorial in definition order, kit.tutorials.gapMs of rest
-- after the last one, and around again. It ends when attract ends or a
-- game starts. Optional buttons step through it:
--   kit.tutorials.config{nextButton = 112, previousButton = 114}
-- A game may set the order: kit.tutorials.config{order = {"car_chase", ...}};
-- tutorials it does not name follow in definition order.
-- With perRound = n the cycle rests for restMs after every n tutorials (an
-- attract light show takes its turn), then goes on with the next one:
--   kit.tutorials.config{perRound = 3, restMs = 30000}
--
-- A game's own pages lead the cycle (T.pages = function() return {{name,
-- title, text, durationMs}, ...} end): shown like a tutorial, without lamps.
--
-- Events: "tutorial.show" {mode, title, text, index, count} for every
-- tutorial shown (attach a video or a sound with kit.on), "tutorial.end".
--
-- Display:
--   * DMD (ppuc.dmd, engine = script): the kit draws in ppuc.onDmdFrame –
--     the title on the top row, the text word-wrapped below it, paged when
--     it is longer than the display. The font is 5x7, upper case only.
--   * Backbox screen: ppuc shows how-to-play slides from slides.yaml, but
--     Lua cannot put one up yet. The kit calls the proposed
--     ppuc.showSlide{title, text, durationMs} / ppuc.hideSlide() when ppuc
--     has them (ARCHITECTURE.md, "Missing in ppuc"); until then, nothing.
--
-- kit.tutorials.play(name) shows one mode's tutorial now (also outside
-- the cycle, e.g. from a service menu or a test), .stop(), .current().

local T = {}
kit.tutorials = T

T.startDelayMs = 10000
T.durationMs = 8000
T.gapMs = 3000
T.lampClaim = {"blink", rate = "fast"}
T.buttons = {}

function T.config(opts)
  for k, v in pairs(opts) do
    if k == "nextButton" or k == "previousButton" then T.buttons[k] = v else T[k] = v end
  end
end

local current      -- {mode, title, text, lamps, pages, since, durationMs, index, count}
local timer        -- next step
local cycling = false
local index = 0

-- Word wrap: lines no wider than `width`, measured by measure(s).
function T.wrap(text, width, measure)
  local lines, line = {}, nil
  for word in tostring(text or ""):gmatch("%S+") do
    local try = line and (line .. " " .. word) or word
    if line and measure(try) > width then
      lines[#lines + 1] = line
      line = word
    else
      line = try
    end
  end
  if line then lines[#lines + 1] = line end
  return lines
end

local function lampNumber(l)
  if type(l) == "number" then return l end
  return machine and machine.lamp and machine.lamp[l]
end

-- The lamps a tutorial flashes: its own and those of its shots (or of the
-- mode's config.shots), without duplicates.
-- `alternate` groups are not in it: they take turns, on and off
-- (T.alternatingOf).
function T.lampsOf(mode)
  local tut = mode.tutorial or {}
  local out, seen = {}, {}
  for _, group in ipairs(tut.alternate or {}) do
    for _, l in ipairs(group) do
      local n = lampNumber(l)
      if n then seen[n] = true end
    end
  end
  local function add(l)
    local n = lampNumber(l)
    if n and not seen[n] then seen[n] = true; out[#out + 1] = n end
  end
  for _, l in ipairs(tut.lamps or {}) do add(l) end
  local shots = tut.shots or mode.config.shots or {}
  for _, s in ipairs(type(shots) == "string" and {shots} or shots) do
    local def = kit.shots.get(s)
    for _, l in ipairs(def and def.lamps or {}) do add(l) end
  end
  return out
end

-- The alternating groups as lamp numbers.
function T.alternatingOf(mode)
  local groups = {}
  for i, group in ipairs((mode.tutorial or {}).alternate or {}) do
    groups[i] = {}
    for _, l in ipairs(group) do
      local n = lampNumber(l)
      if n then table.insert(groups[i], n) end
    end
  end
  return groups
end
T.alternateMs = 400

local function title(mode)
  local tut = mode.tutorial
  if tut.title then return kit.t(tut.title) end
  return (mode.name:gsub("_", " "):gsub("(%a)(%w*)", function(a, b) return a:upper() .. b end))
end

local function endLamps()
  if not current then return end
  if current.altTimer then current.altTimer:cancel(); current.altTimer = nil end
  for _, n in ipairs(current.lamps) do kit.lamps.endShow(n) end
  for _, group in ipairs(current.alternate or {}) do
    for _, n in ipairs(group) do kit.lamps.endShow(n) end
  end
  if current.colorTimer then current.colorTimer:cancel(); current.colorTimer = nil end
  for n in pairs(current.colors or {}) do kit.lamps.endShow(n) end
end

-- Lamps on and changing colour (tutorial.colors: lamp -> {colors}), until
-- the tutorial ends.
local function cycleColors(colors, duration)
  local turn, untilAt = 0, kit.hw.now() + duration
  local function step()
    current.colorTimer = nil
    local left = untilAt - kit.hw.now()
    if left <= 0 then return end
    turn = turn + 1
    local ms = math.min(T.alternateMs, left)
    for n, list in pairs(colors) do
      kit.lamps.show(n, {"on", color = list[(turn - 1) % #list + 1]}, ms + 50)
    end
    current.colorTimer = kit.after(ms, step)
  end
  step()
end

-- One group on, the others off, then the next group, until the tutorial ends.
local function alternate(groups, duration, color)
  local turn, untilAt = 0, kit.hw.now() + duration
  local function step()
    current.altTimer = nil
    local left = untilAt - kit.hw.now()
    if left <= 0 then return end
    turn = turn % #groups + 1
    local ms = math.min(T.alternateMs, left)
    for i, group in ipairs(groups) do
      for _, n in ipairs(group) do
        kit.lamps.show(n, {i == turn and "on" or "off", color = color}, ms + 50)
      end
    end
    current.altTimer = kit.after(ms, step)
  end
  step()
end

-- keepGi: the next tutorial follows at once (its colour, not white between)
local function hide(keepGi)
  if not current then return end
  endLamps()
  current = nil
  if not keepGi then
    kit.gi.preview(nil)
    kit.scoreboard.preview(nil)
  end
  if ppuc.hideSlide then ppuc.hideSlide() end
  kit.emit("tutorial.end")
end

-- DMD rows: the title, then pages of wrapped text below it.
local ROW = 8
local function paginate(text)
  if not ppuc.dmd then return {{}} end
  local width, rows = ppuc.dmd.width(), math.max(1, math.floor(ppuc.dmd.height() / ROW) - 1)
  local lines = T.wrap(text, width, function(s) return ppuc.dmd.textWidth(s) end)
  local pages = {}
  for i = 1, #lines, rows do
    local page = {}
    for j = i, math.min(i + rows - 1, #lines) do page[#page + 1] = lines[j] end
    pages[#pages + 1] = page
  end
  if #pages == 0 then pages[1] = {} end
  return pages
end

local function present(mode, i, count)
  hide(true)
  local tut = mode.tutorial
  local duration = tut.durationMs or T.durationMs
  current = {mode = mode.name, title = title(mode), text = kit.t(tut.text) or "",
             lamps = T.lampsOf(mode), since = kit.hw.now(), durationMs = duration,
             index = i, count = count}
  current.pages = paginate(current.text)
  -- a mode's colour is its lamps' too, unless it is one per GI string
  local modeColor = type(mode.color) == "string" and mode.color or nil
  local claim = {T.lampClaim[1], rate = T.lampClaim.rate, color = tut.color or modeColor}
  current.colors = {}
  for l, list in pairs(tut.colors or {}) do
    local n = lampNumber(l)
    if n then current.colors[n] = list end
  end
  for _, n in ipairs(current.lamps) do
    if not current.colors[n] then kit.lamps.show(n, claim, duration) end
  end
  if next(current.colors) then cycleColors(current.colors, duration) end
  current.alternate = T.alternatingOf(mode)
  if #current.alternate > 0 then alternate(current.alternate, duration, claim.color) end
  if ppuc.showSlide then
    ppuc.showSlide{title = current.title, text = current.text, durationMs = duration}
  end
  kit.gi.preview(mode.name)          -- the GI in the explained mode's colour
  kit.scoreboard.preview(mode.name)  -- its name where the running mode's stands
  kit.trace("game", {name = "tutorial.show", mode = mode.name})
  kit.emit("tutorial.show", {mode = mode.name, title = current.title, text = current.text,
                             index = i, count = count})
  return duration
end

function T.current() return current end

function T.stop()
  cycling = false
  if timer then timer:cancel(); timer = nil end
  hide()
end

-- The modes with a tutorial: those in T.order first, then the rest.
local function tutorials()
  local list = kit.modes.withTutorial()
  if T.order then
    local rank = {}
    for i, name in ipairs(T.order) do rank[name] = i end
    local out = {}
    for i, m in ipairs(list) do out[#out + 1] = {m = m, r = rank[m.name] or (#T.order + i)} end
    table.sort(out, function(a, b) return a.r < b.r end)
    for i, e in ipairs(out) do out[i] = e.m end
    list = out
  end
  -- a game's own pages first (a high-score table): shown and stepped through
  -- like a tutorial, no lamps, not counted for perRound
  local pages = T.pages and T.pages() or {}
  for i = #pages, 1, -1 do
    local p = pages[i]
    table.insert(list, 1, {name = p.name, page = true, config = {},
                           tutorial = {title = p.title, text = p.text, shots = {}, lamps = {},
                                       durationMs = p.durationMs}})
  end
  return list
end
T.list = tutorials

local step
local function schedule(ms, fn)
  if timer then timer:cancel() end
  timer = kit.after(ms, fn)
end

-- Shows tutorial i of the list and schedules the next one.
local inRound = 0          -- tutorials shown since the last rest
local function showIndex(i)
  local list = tutorials()
  if #list == 0 then return T.stop() end
  index = (i - 1) % #list + 1
  if not list[index].page then inRound = inRound + 1 end
  local duration = present(list[index], index, #list)
  schedule(duration, function()
    if T.perRound and inRound >= T.perRound then
      -- a rest after every few: the attract show has its turn
      inRound = 0
      hide()
      schedule(T.restMs or T.gapMs, function() step(index + 1) end)
    elseif index == #list then
      inRound = 0
      hide()
      schedule(T.gapMs, function() step(1) end)
    else
      step(index + 1)
    end
  end)
end
step = function(i) if cycling then showIndex(i) end end

function T.start()
  cycling = true
  showIndex(1)
end

-- One mode's tutorial now; the cycle (if running) goes on from it.
function T.play(name)
  local list = tutorials()
  for i, m in ipairs(list) do
    if m.name == name then
      if cycling then showIndex(i) return true end
      local duration = present(m, i, #list)
      schedule(duration, hide)
      return true
    end
  end
  return false
end

function T.next() if cycling then showIndex(index + 1) end end
function T.previous() if cycling then showIndex(index - 1) end end

-- The cycle from the start, startDelayMs from now (attract begins; a game
-- that held it back, such as a high-score entry, lets it go on).
function T.restart()
  T.stop()
  inRound = 0
  cycling = true
  schedule(T.startDelayMs, function() step(1) end)
end
kit.on("attractStart", function() T.restart() end)
kit.on("attractEnd", T.stop)
kit.on("gameStart", T.stop)

kit.on("switchClosed", function(sw)
  if not cycling then return end
  if sw == T.buttons.nextButton then T.next()
  elseif sw == T.buttons.previousButton then T.previous() end
end)

kit.on("dmdFrame", function()
  if not current or not ppuc.dmd then return end
  local d = ppuc.dmd
  local pages = current.pages
  local elapsed = kit.hw.now() - current.since
  local page = pages[math.min(#pages, math.floor(elapsed * #pages / current.durationMs) + 1)]
  d.clear(0)
  d.text(math.floor(d.width() / 2), 0, current.title, {level = 15, align = "center"})
  for r, line in ipairs(page) do
    d.text(0, r * ROW, line, {level = 10})
  end
end)
