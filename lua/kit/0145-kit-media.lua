-- PPUC game kit: sounds, videos, shows and shaker.
--
-- Three ways to attach media, from simple to flexible – a game can mix them:
--
-- 1. In the mode file, next to the rules (easiest to read and to copy):
--
--      local CarChase = kit.mode{
--        name = "car_chase",
--        media = {
--          started   = {sound = 0x0069, music = 0x0006, video = "car_chase.mp4"},
--          award     = {sound = 0x0093, show = "car-chase-hit"},
--          completed = {sound = 0x0005, shaker = 2},
--        },
--      }
--
--    Keys are the mode's own events (started, award, completed, total,
--    timeUp, stopped, or whatever the mode emits with self:emit). Each
--    entry is one action table or a list of them.
--
-- 2. Directly in a handler, when it depends on the rules' state:
--
--      if self.made == 3 then self:sound(0x1001) end
--
-- 3. Anywhere else, for whole-game sound design (media.lua, a variant):
--
--      kit.on("car_chase.award", function(e) kit.media.sound(0x1002) end)
--      kit.configure("car_chase", {media = {award = {sound = 0x1003}}})
--
-- Actions:
--   sound = n    AltSound command (the ROM's DCS commands for the original
--                sounds; custom sounds use their own numbers, e.g. 0x1000+),
--                or the name of a sound in kit.media.sounds (see below)
--   music = n    the same, named for readability (the pack decides what is
--                music)
--   file = "x"   play an audio file from the game folder (one at a time)
--   video = "x"  PUP video: {source, id, value} or a name the game maps
--   show = "x"   board light/LED effect by name (YAML effects)
--   shaker = n   shaker motor effect (board effect "shaker", value = n)
--   speech = {"call_a", "call_b"}  one of them at random, waiting up to 5 s
--                while a more important sound holds the speech slot
--   callout = t  a scoreboard callout: a text ({en = ..., de = ...} is
--                translated) or a table as kit.scoreboard.callout takes
--   effect = "x" a named effect from kit.media.effects (see below)
--   fn = f       anything else: f(event data, mode)
--
-- kit.media.mute(true) / mute(false): no sound command reaches the pack
-- meanwhile (counted, cleared at a game's start), but kit.media.command(n).
--
-- And when it runs:
--   after = ms           this long after the event
--   when = {shot = "left_ramp"}       only when the event's data says so (a
--                list matches any: {shot = {"left_loop", "right_loop"}}),
--                or a function(data, mode) returning true
--   setting = "name"     only while that operator setting is on
--
-- Re-use: a sound or an effect several modes share is named once, centrally
-- (kit.media.sounds, kit.media.effects), and each mode file says it uses it
-- with a comment naming the others. Changing the shared one changes them all.

local Media = {}
kit.media = Media

local warned = {}
local function warnOnce(key, fmt, ...)
  if warned[key] then return end
  warned[key] = true
  kit.log(fmt, ...)
end

-- Named sounds: a game names its sounds once (the original Dirty Harry
-- game generates them from the ROM, sounds.lua) and media tables use the
-- names. A name stands for
--
--   0x0088                              one command
--   {{0, 0x0088}, {495, 0x03e4}}        steps: {ms after the start, command}
--   {0x009e, prio = 16, slot = "a", ms = 361}
--   {{0, 0x0081}, {1781, 0x0080}, prio = 0x45, slot = "a", ms = 3500}
--
-- prio/slot/ms make it take part in the sound priority: a sound with a
-- slot (one or more letters: "a", "ab") plays only when each of its slots
-- is free or holds a sound of lower priority (equal: only when the holder
-- has yield = true; never over lock = true). It then holds the slots for
-- ms and cuts the holders' remaining steps. That is how a WPC ROM keeps
-- a sling sound from cutting a speech call. Sounds without prio always play.
--
--   kit.media.sounds.call_235 = 0x1001     -- replaces a sound everywhere
--   kit.media.sounds.call_014 = false      -- silences it
Media.sounds = {}

-- Muted (kit.media.mute(true), e.g. a video mode with its own music): no
-- sound command reaches the pack but those sent with kit.media.command.
local muted = 0
function Media.mute(on)
  if on then muted = muted + 1 elseif muted > 0 then muted = muted - 1 end
end
function Media.muted() return muted > 0 end
for _, event in ipairs({"gameStart", "attractStart"}) do kit.on(event, function() muted = 0 end) end

local function send(cmd, always)
  if muted > 0 and not always then
    kit.trace("sound_muted", {cmd = string.format("%04x", cmd)})
    return
  end
  kit.trace("sound_command", {cmd = string.format("%04x", cmd)})
  if ppuc.soundCommand then
    ppuc.soundCommand(cmd)
  else
    warnOnce("soundCommand", "ppuc.soundCommand missing: sound commands are traced only")
  end
end

Media.slots = {}        -- slot letter -> {untilMs, prio, yield, lock, timers}

local function now() return kit.hw and kit.hw.now and kit.hw.now() or 0 end

-- whether a sound with priority/slots may play now; claims the slots
local function claim(s)
  local t = now()
  for slot in s.slot:gmatch(".") do
    local h = Media.slots[slot]
    if h and h.untilMs > t then
      if h.lock or s.prio < h.prio or (s.prio == h.prio and not h.yield) then return nil end
    end
  end
  local hold = {untilMs = t + (s.ms or 0), prio = s.prio, yield = s.yield, lock = s.lock, timers = {}}
  for slot in s.slot:gmatch(".") do
    local h = Media.slots[slot]
    if h and h.untilMs > t then
      for _, tm in ipairs(h.timers) do tm:cancel() end
    end
    Media.slots[slot] = hold
  end
  return hold
end

-- sound(0x0069), sound("call_235"), sound({{0, 0x0081}, {1781, 0x0080}});
-- false or nil plays nothing
function Media.sound(s)
  if type(s) == "string" then
    local v = Media.sounds[s]
    if v == nil then warnOnce("sound:" .. s, "no sound named %s", s) end
    s = v
  end
  if type(s) == "number" then
    send(s)
    return true
  end
  if type(s) ~= "table" then return false end
  local hold = s.prio and s.slot and claim(s)
  if s.prio and s.slot and not hold then return false end
  if type(s[1]) == "number" then
    send(s[1])
    return true
  end
  for _, step in ipairs(s) do
    if step[1] <= 0 then
      send(step[2])
    else
      local tm = kit.after(step[1], function() send(step[2]) end)
      if hold then table.insert(hold.timers, tm) end
    end
  end
  return true
end

-- a sound command that plays while muted too (a video mode's music)
function Media.command(cmd) send(cmd, true) end

function Media.file(path)
  if ppuc.playSound then ppuc.playSound(path) end
end

-- video: {source, id, value} for a PUP trigger, or a name looked up in
-- Media.videos (a game maps names to its PUP triggers once)
Media.videos = {}
function Media.video(v)
  if type(v) == "string" then v = Media.videos[v] or warnOnce("video:" .. v, "no PUP trigger for video %s", v) end
  if type(v) == "table" and ppuc.pupTrigger then ppuc.pupTrigger(v[1] or v.source, v[2] or v.id, v[3] or v.value or 1) end
end

function Media.show(name, value)
  if ppuc.effectTrigger then ppuc.effectTrigger(name, value or 1) end
end

function Media.shaker(value)
  if ppuc.effectTrigger then ppuc.effectTrigger("shaker", value or 1) end
end

-- Named effects: anything more than one sound that several modes share,
-- e.g. a game's scene cut. kit.media.effects.name = function(data, mode,
-- action) ... end; the action table carries the entry's own parameters:
-- {effect = "announce", first = "call_062"}
Media.effects = {}

-- speech: one of the calls at random, retried every 66 ms (up to 5 s)
-- while a more important sound holds the slot
function Media.speech(calls)
  if type(calls) ~= "table" then calls = {calls} end
  local name = calls[math.random(#calls)]
  local tries = 0
  local function try()
    if Media.sound(name) == false and tries < 75 then
      tries = tries + 1
      kit.after(66, try)
    end
  end
  try()
end

local function matches(when, data, mode)
  if when == nil then return true end
  if type(when) == "function" then return when(data, mode) == true end
  for k, want in pairs(when) do
    local have = data and data[k]
    if type(want) == "table" then
      local any = false
      for _, w in ipairs(want) do if w == have then any = true end end
      if not any then return false end
    elseif have ~= want then
      return false
    end
  end
  return true
end

local function act(action, data, mode)
  if action.sound then Media.sound(action.sound) end
  if action.music then Media.sound(action.music) end
  if action.file then Media.file(action.file) end
  if action.video then Media.video(action.video) end
  if action.show then Media.show(action.show, action.value) end
  if action.shaker then Media.shaker(action.shaker) end
  if action.speech then Media.speech(action.speech) end
  if action.callout and kit.scoreboard then
    local c = action.callout
    if type(c) == "table" and c.text == nil then c = kit.t(c) end
    if type(c) == "table" and type(c.text) == "table" then
      local copy = {}
      for k, v in pairs(c) do copy[k] = v end
      copy.text = kit.t(c.text)
      c = copy
    end
    kit.scoreboard.callout(c)
  end
  if action.effect then
    local fx = Media.effects[action.effect]
    if fx then fx(data, mode, action) else warnOnce("effect:" .. action.effect, "no effect named %s", action.effect) end
  end
  if action.fn then action.fn(data, mode) end
end

local function run(action, data, mode)
  if not matches(action.when, data, mode) then return end
  if action.setting and not kit.setting(action.setting) then return end
  if action.after and action.after > 0 then
    kit.after(action.after, function() act(action, data, mode) end)
  else
    act(action, data, mode)
  end
end

-- runs a media entry: one action table or a list of them
function Media.run(entry, data, mode)
  if not entry then return end
  if entry[1] == nil then
    run(entry, data, mode)
  else
    for _, a in ipairs(entry) do run(a, data, mode) end
  end
end
