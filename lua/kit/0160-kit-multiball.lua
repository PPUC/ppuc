-- PPUC game kit: multiball (interim).
--
--   kit.multiball(3, 7)    -- 3 balls in play, 7 s ball save
--
-- Fills the playfield up to the number of balls in play: it never adds
-- balls beyond that (a second call while one runs raises the target). The
-- WPC ROMs work the same way (Dirty Harry Ball_Feeder_Start takes the balls
-- to leave in the trough). GameCore serves only the first ball of a
-- ball-in-play, so until ppuc has multiball (ARCHITECTURE.md) the kit
-- kicks the trough and launches from the shooter lane itself, judging
-- progress by GameCore's debounced trough count.
--
-- The game configures the hardware once:
--   kit.multiball.config{troughCoil = 1, shooterSwitch = 15, launchCoil = 2}
--
-- hold: a function; while it returns true the next ball is not served (a
-- ball in a device the player fires first, as Dirty Harry's revolver), for
-- at most holdMaxMs, so a stuck device does not stop the multiball.

local MB = {}
local cfg = {
  troughCoil = nil, kickMs = 40,
  shooterSwitch = nil,
  launchCoil = nil, launchMs = 40, launchDelayMs = 400,  -- nil: player launches
  settleMs = 1200, retries = 3,
  hold = nil, holdMaxMs = 20000,
}

local job = nil   -- the running feeder

local function inTrough()
  return ppuc.game and ppuc.game.ballsInTrough() or 0
end

local function installed()
  return inTrough() + (ppuc.game and ppuc.game.ballsInPlay() or 0)
end

local function laneOccupied()
  return cfg.shooterSwitch ~= nil and kit.hw.switch(cfg.shooterSwitch)
end

local function finish(event, count)
  if job and job.timer then job.timer:cancel() end
  job = nil
  kit.emit(event, count)
end

local function step()
  if not job then return end
  local count = inTrough()
  local function again(ms) job.timer = kit.after(ms, step) end
  if laneOccupied() then
    if cfg.launchCoil then
      job.timer = kit.after(cfg.launchDelayMs, function()
        if laneOccupied() then kit.hw.pulse(cfg.launchCoil, cfg.launchMs) end
        again(cfg.settleMs)
      end)
    else
      again(250)   -- the player launches
    end
    return
  end
  if count <= job.leave then
    finish("multiballFilled", count)
    return
  end
  if cfg.hold and cfg.hold() then
    job.holdSince = job.holdSince or kit.hw.now()
    if kit.hw.now() - job.holdSince < cfg.holdMaxMs then
      again(100)
      return
    end
    kit.log("multiball: still held after %d ms, serving the next ball", cfg.holdMaxMs)
  end
  job.holdSince = nil
  if job.kicked then
    if count >= job.lastCount then
      job.failed = job.failed + 1
      if job.failed > cfg.retries then
        kit.log("multiball: trough stays at %d after %d retries", count, cfg.retries)
        finish("multiballFailed", count)
        return
      end
    else
      job.failed = 0
    end
  end
  job.lastCount, job.kicked = count, true
  if cfg.troughCoil then kit.hw.pulse(cfg.troughCoil, cfg.kickMs) end
  again(cfg.settleMs)
end

setmetatable(MB, {__call = function(_, ballsInPlay, saveSeconds)
  local leave = math.max(0, installed() - ballsInPlay)
  saveSeconds = saveSeconds or 0
  -- Same event the ROM trace logs for the feeder.
  kit.trace("ball_feeder", {balls = leave, save_s = saveSeconds})
  if saveSeconds > 0 then ppuc.ballSave(saveSeconds * 1000) end
  if job then
    job.leave = math.min(job.leave, leave)
    return
  end
  job = {leave = leave, failed = 0, lastCount = inTrough(), kicked = false}
  kit.emit("multiballStarted", ballsInPlay)
  step()
end})

-- The end: once the playfield is filled, "multiballEnded" fires when only
-- one ball (or none) is left in play for endSettleMs (the trough settles).
-- Rules end their multiball modes on it (the ROM's end-of-multiball
-- dispatcher hangs on the trough the same way).
cfg.endPollMs, cfg.endSettleMs = 250, 1100
local watch = nil
local function watchEnd()
  watch = nil
  if not MB.active then return end
  local inPlay = ppuc.game and ppuc.game.ballsInPlay() or 0
  if job == nil and inPlay <= 1 then
    MB.lowSince = MB.lowSince or kit.hw.now()
    if kit.hw.now() - MB.lowSince >= cfg.endSettleMs then
      MB.active, MB.lowSince = false, nil
      kit.trace("game", {name = "multiball.ended"})
      kit.emit("multiballEnded", inPlay)
      return
    end
  else
    MB.lowSince = nil
  end
  watch = kit.after(cfg.endPollMs, watchEnd)
end
kit.on("multiballStarted", function()
  MB.active, MB.lowSince = true, nil
  if not watch then watch = kit.after(cfg.endPollMs, watchEnd) end
end)
kit.on("ballEnd", function()
  MB.active = false
  if watch then watch:cancel(); watch = nil end
end)

function MB.config(t) for k, v in pairs(t) do cfg[k] = v end end
function MB.running() return job ~= nil end
function MB.stop() if job then finish("multiballStopped", inTrough()) end end

kit.multiball = MB
kit.on("ballEnd", MB.stop)
