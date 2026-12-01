-- PPUC game kit: what a mode is about, on the scoreboard's lines (a game
-- turns it on with kit.lines.config{...}).
--
-- In attract the kit's tutorials (0180) put each mode's title and line up,
-- a line longer than the lines hold (partChars) in parts one after the other:
-- whole sentences where they fit, otherwise split between words. While a
-- mode with a line runs in a game, its line stays up – not its name, which
-- the scoreboard's mode value shows – on two rows, page after page (pageMs)
-- when it needs more: the upper row (row1Chars) beside the player and the
-- ball line, which stay; the lower one full width. When the score changes,
-- the score shows for scoreMs and the lines come back. Several such modes:
-- the one started last; when it ends, the one before. Lines others put up
-- (values.title set: a skill shot, a choice, the bonus) push them aside, and
-- they come back after.
--
-- A mode's title in the tutorial is its scoreboard name unless it gives its
-- own (tutorial.title).
--
--   kit.lines.config{
--     partChars = 46, row1Chars = 30, partMinMs = 3000, pageMs = 4000,
--     scoreMs = 1000, tipMs = 6000,
--     values = {title = "tip_title", line = "tip", row1 = "lines_1",
--               player = "lines_player", ball = "lines_ball",
--               ballSource = "ball_line"},   -- the layout's value names
--   }

local L = {}
kit.lines = L

local TEXTS = {player = {en = "Player %d", de = "Spieler %d", it = "Giocatore %d"}}
local cfg = {enabled = false, partChars = 46, row1Chars = 30, partMinMs = 3000, pageMs = 4000,
             scoreMs = 1000, tipMs = 6000}
local V = {title = "tip_title", line = "tip", row1 = "lines_1", player = "lines_player",
           ball = "lines_ball", ballSource = "ball_line"}
function L.config(t)
  cfg.enabled = true
  for k, v in pairs(t) do
    if k == "values" then for name, value in pairs(v) do V[name] = value end
    elseif k == "texts" then for name, text in pairs(v) do TEXTS[name] = text end
    else cfg[k] = v end
  end
  L.ms = cfg.tipMs
  -- a mode's title in the tutorial is its name on the scoreboard
  for _, m in ipairs(kit.modes.withTutorial()) do
    m.tutorial.title = m.tutorial.title or m.scoreboard
  end
end
L.ms = cfg.tipMs

-- The line of a mode, in the operator's language.
local function lineOf(name)
  local m = kit.modes.get(name)
  return m and m.tutorial and m.tutorial.text and kit.t(m.tutorial.text)
end

local tipTimer, partTimer, shownMode

-- A line too long for the plank, in parts to show one after the other: at
-- sentence ends when that takes no more parts than splitting between words,
-- otherwise between words into parts of about the same length.
-- characters, not bytes: every byte but UTF-8's continuation bytes
local function length(text) return select(2, text:gsub("[^\128-\191]", "")) end
local function byWords(text)
  local n = math.ceil(length(text) / cfg.partChars)
  local words = {}
  for w in text:gmatch("%S+") do words[#words + 1] = w end
  local parts, part = {}, nil
  local target = length(text) / n
  for _, w in ipairs(words) do
    if part and #parts < n - 1 and length(part) + 1 + length(w) / 2 > target then
      parts[#parts + 1] = part
      part = w
    else
      part = part and (part .. " " .. w) or w
    end
  end
  parts[#parts + 1] = part
  return parts
end
local function partsOf(text)
  if not text or length(text) <= cfg.partChars then return {text} end
  local sentences = {}
  for raw in text:gmatch("[^%.!%?:]+[%.!%?:]*") do
    local sentence = raw:match("^%s*(.-)%s*$")
    if sentence ~= "" then sentences[#sentences + 1] = sentence end
  end
  local parts, part = {}, nil
  for _, sentence in ipairs(sentences) do
    if part and length(part) + 1 + length(sentence) <= cfg.partChars then
      part = part .. " " .. sentence
    else
      if part then parts[#parts + 1] = part end
      part = sentence
    end
  end
  if part then parts[#parts + 1] = part end
  -- at sentence ends when that takes no more parts than words would
  for _, p in ipairs(parts) do
    if length(p) > cfg.partChars then return byWords(text) end
  end
  if #parts > math.ceil(length(text) / cfg.partChars) then return byWords(text) end
  return parts
end

local function setTip(title, text)
  kit.scoreboard.set(V.title, title or "")
  kit.scoreboard.set(V.line, text or "")
end
-- The title, and the line part by part, over ms (at least cfg.partMinMs a part).
local function showTip(title, text, ms)
  if partTimer then partTimer:cancel(); partTimer = nil end
  local parts = partsOf(text)
  local each = math.max(cfg.partMinMs, (ms or cfg.tipMs) // #parts)
  local function show(i)
    setTip(title, parts[i])
    if i < #parts then partTimer = kit.after(each, function() show(i + 1) end) end
  end
  show(1)
  return each * #parts
end
local function clearTip()
  if tipTimer then tipTimer:cancel() end
  if partTimer then partTimer:cancel() end
  tipTimer, partTimer, shownMode = nil, nil, nil
  setTip(nil, nil)
end
L.line, L.clear, L.parts = lineOf, clearTip, partsOf

-- A mode in a game: its name and line on the plank while it runs.
local held = {}             -- the modes with lines, in the order they started
local scoreTimer
local function heldMode() return held[#held] end
local function inGame() return ppuc.game and ppuc.game.inGame and ppuc.game.inGame() end
local function sideLines(on)
  local p = ppuc.game and ppuc.game.player and ppuc.game.player() or 1
  kit.scoreboard.set(V.player, on and string.format(kit.t(TEXTS.player), p) or "")
  kit.scoreboard.set(V.ball, on and (kit.scoreboard.value(V.ballSource) or "") or "")
end
local heldLine              -- the line part shown, to clear only our own
local function setHeld(row1, row2)
  kit.scoreboard.set(V.row1, row1 or "")
  kit.scoreboard.set(V.line, row2 or "")
  heldLine = row2
end

-- The plank's two rows in a game: the upper one beside the player and the
-- ball line (cfg.row1Chars), the lower one full width (cfg.partChars). A line that
-- fits the lower row stays there alone; a longer one fills the upper row,
-- then the lower, then the next page.
local function pagesOf(text)
  if not text or length(text) <= cfg.partChars then return {{nil, text}} end
  local pages, page, row = {}, {"", ""}, 1
  for w in text:gmatch("%S+") do
    local limit = row == 1 and cfg.row1Chars or cfg.partChars
    local try = page[row] == "" and w or (page[row] .. " " .. w)
    if length(try) <= limit or page[row] == "" then
      page[row] = try
    elseif row == 1 then
      row, page[2] = 2, w
    else
      pages[#pages + 1] = page
      page, row = {w, ""}, 1
    end
  end
  pages[#pages + 1] = page
  return pages
end
L.pages = pagesOf
local function showHeld()
  local name = heldMode()
  if not name then return end
  local m = kit.modes.get(name)
  if tipTimer then tipTimer:cancel(); tipTimer = nil end
  shownMode = name
  -- a long line goes round in its pages for as long as the mode runs
  local pages = pagesOf(lineOf(name))
  if partTimer then partTimer:cancel(); partTimer = nil end
  local function show(i)
    setHeld(pages[i][1], pages[i][2])
    if #pages > 1 then partTimer = kit.after(cfg.pageMs, function() show(i % #pages + 1) end) end
  end
  show(1)
  sideLines(true)
end
-- nobody else's lines on the plank (the skill shot, Have a Beer, the bonus,
-- Pick a Mode ... set tip_title)
local function plankFree() return (kit.scoreboard.value(V.title) or "") == "" end
local function hideHeld()
  if partTimer then partTimer:cancel(); partTimer = nil end
  if shownMode then
    shownMode = nil
    kit.scoreboard.set(V.row1, "")
    if kit.scoreboard.value(V.line) == heldLine then kit.scoreboard.set(V.line, "") end
    heldLine = nil
  end
  sideLines(false)
end

kit.on("modeStarted", function(name)
  if not cfg.enabled then return end
  local m = kit.modes.get(name)
  if not lineOf(name) or m.scoreboard == false or not inGame() then return end
  for i = #held, 1, -1 do if held[i] == name then table.remove(held, i) end end
  held[#held + 1] = name
  if scoreTimer then scoreTimer:cancel(); scoreTimer = nil end
  showHeld()
end)
local function dropHeld(name)
  local was = heldMode()
  for i = #held, 1, -1 do if held[i] == name then table.remove(held, i) end end
  if was ~= name then return end
  if scoreTimer then scoreTimer:cancel(); scoreTimer = nil end
  hideHeld()
  if heldMode() and plankFree() then showHeld() end
end
kit.on("modeStopped", dropHeld)
kit.on("modeSuspended", dropHeld)
for _, event in ipairs({"ballEnd", "gameEnd", "tilt"}) do
  kit.on(event, function()
    held = {}
    if scoreTimer then scoreTimer:cancel(); scoreTimer = nil end
    hideHeld()
  end)
end

-- the score changes: the score for a second, then the lines again
local function scoreShows()
  if not cfg.enabled then return end
  if not heldMode() or not shownMode then
    if heldMode() and scoreTimer then   -- already showing the score: a second more
      scoreTimer:cancel()
      scoreTimer = kit.after(cfg.scoreMs, function() scoreTimer = nil; if plankFree() then showHeld() end end)
    end
    return
  end
  if not plankFree() then return end
  hideHeld()
  scoreTimer = kit.after(cfg.scoreMs, function()
    scoreTimer = nil
    if heldMode() and plankFree() then showHeld() end
  end)
end
kit.on("scored", scoreShows)
kit.on("penalty", scoreShows)
-- the ball line (a clock) beside the name follows the real one; other lines
-- on the plank push ours aside, and ours come back when they are gone
kit.on("scoreboardValue", function(name, value)
  if name == V.ballSource and shownMode then
    kit.scoreboard.set(V.ball, value or "")
  elseif name == V.title then
    if value and value ~= "" then
      if shownMode then hideHeld() end
    elseif heldMode() and not shownMode and not scoreTimer and inGame() then
      kit.after(1, function()
        if heldMode() and not shownMode and not scoreTimer and plankFree() then showHeld() end
      end)
    end
  end
end)

-- Attract: the kit's tutorial cycle puts each one up and takes it down.
kit.on("tutorial.show", function(t)
  if not cfg.enabled then return end
  if tipTimer then tipTimer:cancel(); tipTimer = nil end
  shownMode = nil
  local current = kit.tutorials.current()
  showTip(t.title, t.text, current and current.durationMs or kit.tutorials.durationMs)
end)
for _, event in ipairs({"tutorial.end", "gameStart", "gameEnd"}) do
  kit.on(event, function() if cfg.enabled then clearTip() end end)
end

-- A language change at the machine: the line on screen follows.
kit.on("languageChanged", function()
  if shownMode and shownMode == heldMode() then
    showHeld()
  elseif shownMode and lineOf(shownMode) then
    local m = kit.modes.get(shownMode)
    showTip(m.tutorial.title and kit.t(m.tutorial.title), lineOf(shownMode), cfg.tipMs)
  end
end)
