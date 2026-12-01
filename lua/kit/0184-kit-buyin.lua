-- PPUC game kit: the buy-in extra ball, as WPC games have it (a game turns
-- it on with kit.buyIn.config{...}).
--
-- After a player's last ball – its bonus counted (kit.bonusDone), no extra
-- ball waiting – the scoreboard's lines offer one more ball for offerS
-- seconds, counting down, with the price under it (texts.price; on free play
-- a promise, say). The buy-in button gives the player a shoot-again, and
-- armBallSave(saveS) is called when that ball is served. buyInCount buy-ins
-- per player and game (setting countSetting; 7 = unlimited), none in a
-- novice game, none with setting enabledSetting off.
--
--   kit.buyIn.config{
--     button = machine.switch.buy_in_button,
--     enabledSetting = "buy_extra_ball", countSetting = "buy_in_count",
--     offerS = 10, saveS = 20,
--     armBallSave = function(seconds) game.armBallSave(seconds) end,
--     texts = {price = {en = ..., ...}},
--   }
--
-- Events: "buyIn.offer" {seconds}, "buyIn" {count}, "buyIn.declined".

local B = {}
kit.buyIn = B

local TEXTS = {
  title = {en = "BUY EXTRA BALL?  Press Buy-In  (%d)", de = "EXTRABALL KAUFEN?  Buy-In drücken  (%d)",
           it = "COMPRI UNA PALLA EXTRA?  Premi Buy-In  (%d)"},
  price = nil,
  bought = {en = "EXTRA BALL", de = "EXTRABALL", it = "EXTRA BALL"},
}

local cfg = {
  enabled = false, button = nil,
  enabledSetting = "buy_extra_ball", countSetting = "buy_in_count",
  offerS = 10, saveS = 20, armBallSave = nil,
  lines = function(title, text)
    kit.scoreboard.set("tip_title", title or "")
    kit.scoreboard.set("tip", text or "")
  end,
}
function B.config(t)
  cfg.enabled = true
  for k, v in pairs(t) do
    if k == "texts" then for name, text in pairs(v) do TEXTS[name] = text end else cfg[k] = v end
  end
end

local offer                      -- {done, timer, left}
local saveNext = false

local function lastBall()
  local g = ppuc.game
  if not g then return false end
  local per = g.ballsPerGame and g.ballsPerGame() or kit.setting("balls_per_game")
  local ball = g.ball and g.ball() or 1
  local waiting = g.extraBalls and g.extraBalls() or 0
  return ball >= per and waiting == 0
end

local function available()
  if not cfg.enabled then return false end
  if cfg.enabledSetting and kit.setting(cfg.enabledSetting) == false then return false end
  if kit.novice and kit.novice.active then return false end
  local count = cfg.countSetting and kit.setting(cfg.countSetting) or 1
  return count >= 7 or kit.player.get("buy_ins") < count
end

local function close()
  local o = offer
  offer = nil
  if o.timer then o.timer:cancel() end
  cfg.lines(nil, nil)
  o.done()
end

local function tick()
  if not offer then return end
  cfg.lines(string.format(kit.t(TEXTS.title), offer.left), TEXTS.price and kit.t(TEXTS.price) or nil)
  if offer.left <= 0 then
    kit.emit("buyIn.declined", {})
    return close()
  end
  offer.left = offer.left - 1
  offer.timer = kit.after(1000, tick)
end

table.insert(kit.beforeNextBall, function(done)
  if offer or not available() or not lastBall() then return false end
  offer = {done = done, left = cfg.offerS}
  kit.trace("game", {name = "buyIn.offer"})
  kit.emit("buyIn.offer", {seconds = cfg.offerS})
  tick()
  return true
end)

kit.on("switchClosed", function(sw)
  if sw ~= cfg.button or not offer then return end
  kit.player.add("buy_ins", 1)
  if ppuc.game and ppuc.game.awardExtraBall then ppuc.game.awardExtraBall() end
  saveNext = true
  kit.nv.set("audit_buy_ins", kit.nv.get("audit_buy_ins", 0) + 1)
  kit.trace("game", {name = "buyIn", count = kit.player.get("buy_ins")})
  kit.emit("buyIn", {count = kit.player.get("buy_ins")})
  kit.scoreboard.callout{text = kit.t(TEXTS.bought), effect = "pop", priority = 5, ms = 2000}
  close()
end)

-- the bought ball: its ball save from its launch
kit.on("extraBall", function()
  if saveNext then
    saveNext = false
    if cfg.armBallSave then cfg.armBallSave(cfg.saveS) end
  end
end)
for _, event in ipairs({"gameStart", "gameEnd"}) do
  kit.on(event, function()
    saveNext = false
    if offer then
      if offer.timer then offer.timer:cancel() end
      offer = nil
      cfg.lines(nil, nil)
    end
  end)
end
