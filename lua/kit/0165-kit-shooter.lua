-- PPUC game kit: the shooter lane with an autoplunger (a game turns it on
-- with kit.shooter.config{...}).
--
--   * the launch button fires the plunger at a ball waiting in the lane and
--     emits "launch" (a skill shot listens), then a lock-out (lockMs);
--   * flipper plunger: the flipper button launches – with the setting
--     flipperPlungerSetting on, or by itself after autoFlipperAfter ball
--     starts without the launch button (a broken button);
--   * timed plunger: with the setting timedPlungerSetting at timedMinS or
--     more, a waiting ball is launched after that many seconds (timedUnitMs
--     each);
--   * a saved ball (ppuc's "ballSaved") is launched by itself after
--     savedLaunchMs, again while it stays – no "launch" event, so no skill
--     shot; a multiball launches its own balls first;
--   * tilted, a ball in the lane is launched the same way (tiltLaunchMs);
--   * "playfieldStarted" (switch): the first playfield switch of a ball (and
--     of a shoot-again), by isPlayfieldSwitch(sw).
-- disabledSetting on (a broken plunger) keeps the coil off.
--
--   kit.shooter.config{
--     lane = machine.switch.shooter_lane, launchButton = ..., flipperButton = ...,
--     plunger = machine.coil.autoplunger, pulseMs = 40, lockMs = 2970,
--     isPlayfieldSwitch = function(sw) ... end,
--     beforeLaunch = function() return true end,   -- the launch button taken
--                                                 -- for something else
--     beforeFlipperLaunch = function() return true end,
--   }
--
-- kit.shooter.launch(): true when it launched.
-- kit.shooter.hold(true): the ball stays in the lane, whatever would launch
-- it (the button, a timed plunger) - a video mode played meanwhile; hold(false)
-- lets go (the rule launches then, if it wants). A ball end, a tilt or a
-- game end lets go too.

local S = {}
kit.shooter = S

local cfg = {
  enabled = false, lane = nil, launchButton = nil, flipperButton = nil,
  plunger = nil, pulseMs = 40, lockMs = 3000,
  isPlayfieldSwitch = function() return false end,
  beforeLaunch = nil, beforeFlipperLaunch = nil,
  disabledSetting = "autoplunger_disabled", flipperPlungerSetting = "flipper_plunger",
  timedPlungerSetting = "timed_plunger", timedUnitMs = 1000, timedMinS = 30,
  autoFlipperAfter = 3,
  savedLaunchMs = 800, savedRetryMs = 1500, tiltLaunchMs = 500, tiltRetryMs = 1500,
}
function S.config(t)
  cfg.enabled = true
  for k, v in pairs(t) do cfg[k] = v end
end

local function setting(name)
  if not name then return nil end
  local ok, v = pcall(kit.setting, name)
  return ok and v or nil
end
local function plungerOff() return setting(cfg.disabledSetting) == true end
local function inLane() return cfg.lane and kit.hw.switch(cfg.lane) end
local function pulse() if cfg.plunger and not plungerOff() then kit.hw.pulse(cfg.plunger, cfg.pulseMs) end end

local held = false
function S.hold(on) held = on and true or false end
function S.held() return held end
for _, event in ipairs({"ballEnd", "tilt", "gameEnd"}) do kit.on(event, function() held = false end) end

local lockedUntil = 0
function S.launch()
  if not cfg.enabled or not inLane() or held then return false end
  if kit.hw.now() < lockedUntil or (kit.multiball and kit.multiball.running()) then return false end
  lockedUntil = kit.hw.now() + cfg.lockMs
  kit.trace("game", {name = "launch"})
  kit.emit("launch", {})          -- the skill shot decides first
  pulse()
  return true
end

-- ball starts without the launch button in a row
local noButtonBalls, buttonUsed, playfieldStarted, timedLaunch = 0, false, false, nil
local function cancelTimed() if timedLaunch then timedLaunch:cancel(); timedLaunch = nil end end

kit.on("ballStart", function()
  if not buttonUsed then noButtonBalls = noButtonBalls + 1 end
  buttonUsed, playfieldStarted = false, false
end)
kit.on("gameStart", function() noButtonBalls = 0 end)
-- a shoot-again is served without a ball start
kit.on("extraBall", function() playfieldStarted = false end)

kit.on("switchClosed", function(sw)
  if not cfg.enabled then return end
  if sw == cfg.launchButton then
    buttonUsed, noButtonBalls = true, 0
    if cfg.beforeLaunch and cfg.beforeLaunch() then return end
    S.launch()
  elseif sw == cfg.flipperButton then
    if cfg.beforeFlipperLaunch and cfg.beforeFlipperLaunch() then return end
    if setting(cfg.flipperPlungerSetting) or noButtonBalls > cfg.autoFlipperAfter then S.launch() end
  elseif sw == cfg.lane then
    local s = setting(cfg.timedPlungerSetting) or 0
    if s >= cfg.timedMinS then
      cancelTimed()
      timedLaunch = kit.after(s * cfg.timedUnitMs, function()
        timedLaunch = nil
        S.launch()
      end)
    end
  elseif not playfieldStarted and cfg.isPlayfieldSwitch(sw) then
    playfieldStarted = true
    kit.emit("playfieldStarted", sw)
  end
end)
kit.on("switchOpened", function(sw)
  if sw == cfg.lane then cancelTimed() end
end)

-- A saved ball: launched by itself
local savedTimer, savedPending = nil, false
local function savedLaunch()
  savedTimer = nil
  if not savedPending or not inLane() then return end
  if plungerOff() then savedPending = false return end
  pulse()
  lockedUntil = kit.hw.now() + cfg.lockMs
  kit.trace("game", {name = "launch.saved"})
  savedTimer = kit.after(cfg.savedRetryMs, savedLaunch)   -- again if it fell back
end
kit.on("ballSaved", function()
  if not cfg.enabled then return end
  cancelTimed()
  savedPending = true
  if savedTimer then savedTimer:cancel() end
  savedTimer = kit.after(cfg.savedLaunchMs, savedLaunch)
end)
kit.on("switchClosed", function(sw)
  if not cfg.enabled then return end
  if sw == cfg.lane and savedPending and not savedTimer then
    savedTimer = kit.after(cfg.savedLaunchMs, savedLaunch)
  elseif savedPending and cfg.isPlayfieldSwitch(sw) then
    savedPending = false                                 -- it is in play
    if savedTimer then savedTimer:cancel(); savedTimer = nil end
  end
end)
for _, event in ipairs({"ballStart", "ballEnd", "gameEnd"}) do
  kit.on(event, function()
    savedPending = false
    if savedTimer then savedTimer:cancel(); savedTimer = nil end
  end)
end

-- Tilted with a ball in the lane: out with it
local tiltTimer = nil
local function tiltLaunch()
  tiltTimer = nil
  if not kit.tilted() or not inLane() then return end
  if not plungerOff() then
    pulse()
    kit.trace("game", {name = "launch.tilt"})
  end
  tiltTimer = kit.after(cfg.tiltRetryMs, tiltLaunch)
end
local function tiltLaunchSoon()
  if not cfg.enabled then return end
  cancelTimed()
  if not tiltTimer then tiltTimer = kit.after(cfg.tiltLaunchMs, tiltLaunch) end
end
kit.on("tilt", tiltLaunchSoon)
kit.on("switchClosed", function(sw)
  if sw == cfg.lane and kit.tilted() then tiltLaunchSoon() end
end)
