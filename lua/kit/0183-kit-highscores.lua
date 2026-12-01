-- PPUC game kit: a high-score table as WPC games have it (a game turns it on
-- with kit.highScores.config{...}) – a Grand Champion
-- and High Scores #1 to #4 (size - 1), each with three initials, kept in
-- machine memory (kit.nv: state/ on the machine).
--
-- At the game end every player whose score makes the table enters initials,
-- the best score first, on the scoreboard's lines (lines(title, text);
-- default: values tip_title and tip):
--   previousButton / nextButton   the letter before / after (A-Z, space, <)
--   selectButtons                 take the letter; < takes one back; after
--                                 the third the entry is in
-- idleMs (30 s) without a button takes what is there. A start is refused
-- meanwhile. A novice game enters only with the setting novice_high_scores.
-- In attract the table leads the tutorial cycle (kit.tutorials.pages), one
-- place a page (pageMs), so the tutorial buttons step through it too.
-- The operator setting high_score_reset (service menu) puts the factory
-- table back.
--
--   kit.highScores.config{
--     defaults = {{"TRI", 2000000000}, {"BUD", 1600000000}, ...},  -- best first
--     previousButton = machine.switch.lower_left_flipper_button,
--     nextButton = machine.switch.lower_right_flipper_button,
--     selectButtons = {machine.switch.start_button},
--     texts = {champion = {en = ..., ...}, ...},   -- optional, see TEXTS
--   }
--
-- kit.highScores.table() {{initials, score}, ...}, .entering(), .reset().
-- Events: "highScore.enter" {player, rank}, "highScore" {player, rank,
-- initials, score} (rank 1 is the Grand Champion).

local HS = {}
kit.highScores = HS

local LETTERS = "ABCDEFGHIJKLMNOPQRSTUVWXYZ <"
local SPACE, BACK = #LETTERS - 1, #LETTERS

local TEXTS = {
  champion = {en = "GRAND CHAMPION", de = "GRAND CHAMPION", it = "GRAN CAMPIONE"},
  rank = {en = "HIGH SCORE #%d", de = "HIGHSCORE #%d", it = "RECORD #%d"},
  player = {en = "PLAYER %d", de = "SPIELER %d", it = "GIOCATORE %d"},
  enter = {en = "ENTER INITIALS", de = "INITIALEN EINGEBEN", it = "INSERISCI LE INIZIALI"},
}

local cfg = {
  defaults = {{"AAA", 50000000}, {"BBB", 40000000}, {"CCC", 30000000}, {"DDD", 20000000}, {"EEE", 10000000}},
  previousButton = nil, nextButton = nil, selectButtons = {},
  idleMs = 30000, pageMs = 3000, attract = true, enabled = false,
  lines = function(title, text)
    kit.scoreboard.set("tip_title", title or "")
    kit.scoreboard.set("tip", text or "")
  end,
}
function HS.config(t)
  cfg.enabled = true
  for k, v in pairs(t) do
    if k == "texts" then for name, text in pairs(v) do TEXTS[name] = text end else cfg[k] = v end
  end
end

kit.settings.define{
  {"high_score_reset", false, about = "puts the factory high-score table back"},
}

local function size() return #cfg.defaults end

-- The table, best first: {{initials, score}, ...}
function HS.table()
  local t = {}
  for i = 1, size() do
    t[i] = {kit.nv.get("hs_" .. i .. "_name", cfg.defaults[i][1]),
            kit.nv.get("hs_" .. i .. "_score", cfg.defaults[i][2])}
  end
  return t
end

local function save(t)
  for i = 1, size() do
    kit.nv.set("hs_" .. i .. "_name", t[i][1])
    kit.nv.set("hs_" .. i .. "_score", t[i][2])
  end
end

function HS.reset()
  save(cfg.defaults)
  kit.trace("game", {name = "highScore.reset"})
end

kit.on("settingChanged", function(name, value)
  if name == "high_score_reset" and value and cfg.enabled then
    HS.reset()
    kit.settings.set("high_score_reset", false)
  end
end)

function HS.enabled() return cfg.enabled end

local function rankName(rank)
  return rank == 1 and kit.t(TEXTS.champion) or string.format(kit.t(TEXTS.rank), rank - 1)
end

-- Entry --------------------------------------------------------------------

local queue = {}                 -- {player, score} still to enter, best first
local entry                      -- {player, score, rank, letters, at, idle}
local wasNovice = false
kit.on("ballEnd", function() wasNovice = kit.novice and kit.novice.active or false end)

function HS.entering() return entry ~= nil end

local function shown()
  local s = ""
  for i = 1, 3 do
    local c = entry.letters[i]
    if i == #entry.letters + 1 then
      local l = LETTERS:sub(entry.at, entry.at)
      s = s .. "«" .. (l == " " and "_" or l) .. "»"
    elseif c then
      s = s .. " " .. (c == " " and "_" or c) .. " "
    else
      s = s .. " . "
    end
  end
  return s
end

local function draw()
  cfg.lines(string.format(kit.t(TEXTS.player), entry.player) .. "  –  " .. rankName(entry.rank),
            kit.t(TEXTS.enter) .. ":  " .. shown())
end

local nextEntry, startAttract

local function touch()
  if entry.idle then entry.idle:cancel() end
  entry.idle = kit.after(cfg.idleMs, function() HS.finish() end)
end

-- the entry is in: its place in the table
function HS.finish()
  if not entry then return end
  if entry.idle then entry.idle:cancel() end
  local name = (table.concat(entry.letters) .. "   "):sub(1, 3)
  local t = HS.table()
  table.insert(t, entry.rank, {name, entry.score})
  t[size() + 1] = nil
  save(t)
  kit.trace("game", {name = "highScore", player = entry.player, rank = entry.rank, initials = name})
  kit.emit("highScore", {player = entry.player, rank = entry.rank, initials = name, score = entry.score})
  entry = nil
  nextEntry()
end

-- where a score goes in the table now, or nil
local function rankOf(score)
  for i, e in ipairs(HS.table()) do
    if score > e[2] then return i end
  end
  return nil
end

nextEntry = function()
  while #queue > 0 do
    local q = table.remove(queue, 1)
    local rank = rankOf(q.score)
    if rank then
      entry = {player = q.player, score = q.score, rank = rank, letters = {}, at = 1}
      kit.emit("highScore.enter", {player = q.player, rank = rank})
      draw()
      touch()
      return
    end
  end
  cfg.lines(nil, nil)
  startAttract()
end

local function isSelect(sw)
  for _, b in ipairs(cfg.selectButtons) do if b == sw then return true end end
  return false
end

kit.on("switchClosed", function(sw)
  if not entry then return end
  if sw == cfg.nextButton then
    entry.at = entry.at % #LETTERS + 1
  elseif sw == cfg.previousButton then
    entry.at = (entry.at - 2) % #LETTERS + 1
  elseif isSelect(sw) then
    if entry.at == BACK then
      if #entry.letters > 0 then entry.letters[#entry.letters] = nil end
    else
      entry.letters[#entry.letters + 1] = entry.at == SPACE and " " or LETTERS:sub(entry.at, entry.at)
      entry.at = 1
      if #entry.letters == 3 then return HS.finish() end
    end
  else
    return
  end
  touch()
  draw()
end)

-- no game while initials are entered
table.insert(kit.startChecks, 1, function() if entry then return false end end)

kit.on("gameEnd", function()
  queue = {}
  if not cfg.enabled then return end
  if wasNovice and not kit.setting("novice_high_scores") then return end
  local players = ppuc.game and ppuc.game.players and ppuc.game.players() or 0
  for p = 1, players do
    local score = ppuc.game.score(p)
    if score and score > 0 then queue[#queue + 1] = {player = p, score = score} end
  end
  table.sort(queue, function(a, b) return a.score > b.score end)
  -- after the game's own lines are cleared at its end
  kit.after(10, nextEntry)
end)

-- Attract: the table leads the tutorial cycle -----------------------------

kit.tutorials.pages = function()
  if not cfg.enabled or not cfg.attract then return {} end
  local out = {}
  for i, e in ipairs(HS.table()) do
    out[i] = {name = "high_score_" .. i, durationMs = cfg.pageMs, title = rankName(i),
              text = e[1] .. " " .. kit.points(e[2])}
  end
  return out
end

-- after the entry: the cycle as at the start of attract
startAttract = function()
  local inGame = ppuc.game and ppuc.game.inGame and ppuc.game.inGame()
  if not inGame then kit.tutorials.restart() end
end

-- the cycle waits for the entry (it starts with attract, after the game end)
kit.on("attractStart", function() if entry then kit.tutorials.stop() end end)
kit.on("tutorial.show", function()
  if not entry then return end
  kit.tutorials.stop()
  kit.after(1, function() if entry then draw() end end)  -- over the tutorial's lines
end)
for _, event in ipairs({"gameStart", "attractEnd"}) do
  kit.on(event, function()
    if entry then
      if entry.idle then entry.idle:cancel() end
      entry = nil
      queue = {}
    end
  end)
end
