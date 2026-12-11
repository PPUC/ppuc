// Video modes: small games on the backbox screen, played with the flipper,
// launch and lockbar buttons while the ball is held (docs/VIDEO_MODES.md).
//
// The `video` table and the bookkeeping of a running mode are Lua (kPrelude
// below); this file adds what Lua cannot do: the clock that steps a mode at
// 120 Hz and asks it for a frame when the screen has shown the last one, the
// graphics object `g` that records a frame for the drawing thread, the buttons
// taken from the rules, and the flippers held off while a mode runs.
//
// Everything here runs under the engine's lock, on whichever thread calls the
// engine; the drawing thread only reads frames from the scoreboard feed.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "LuaRulesEngine.h"
#include "LuaVideoState.h"
#include "game/GameCore.h"
#include "scoreboard/ScoreboardModel.h"

extern "C"
{
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
}

namespace
{

constexpr double kStepSeconds = 1.0 / 120.0;
// At most this many steps at once: a stall of the thread does not snowball.
constexpr int kMaxSteps = 8;
// A mode's update and draw together, per call, before it is said to be slow.
constexpr uint64_t kBudgetUs = 4000;

// The `video` table, and the internal table the engine calls. Receives the
// native functions as its argument and returns the internal table.
const char* kPrelude = R"LUA(
local native = ...
local modes = {}
local order = {}
local current = nil
local held = {}

video = {}

function video.define(name, mode)
  if type(name) ~= "string" or name == "" then error("video.define: a mode needs a name", 2) end
  if type(mode) ~= "table" then error("video.define: a mode is a table of functions", 2) end
  if modes[name] == nil then order[#order + 1] = name end
  modes[name] = mode
end

-- Whether a mode can be shown: there is a backbox screen with a scoreboard.
function video.available() return native.available() end

-- The running mode's name, or nil.
function video.active() return current and current.name or nil end

-- Whether a button is down now: "left", "right", "launch", "lockbar".
function video.held(button) return held[button] == true end

-- Which switch is which button: video.buttons{left = 114, right = 112, launch = 3}.
function video.buttons(map)
  if type(map) ~= "table" then error("video.buttons: a table of button = switch", 2) end
  native.buttons(map)
end

-- Whether a switch is the button: a machine without a lockbar button has
-- none for "lockbar", and a game can leave out what wants it.
function video.hasButton(button) return native.hasbutton(button) end

-- Starts a mode. False when one runs already or there is no screen for it.
function video.start(name, options)
  local mode = modes[name]
  if mode == nil then error("video.start: no video mode '" .. tostring(name) .. "'", 2) end
  if options ~= nil and type(options) ~= "table" then error("video.start: options are a table", 2) end
  if current ~= nil or not native.available() then return false end
  options = options or {}
  local size = mode.size or {640, 360}
  current = {name = name, mode = mode, state = {}, options = options}
  held = {}
  native.begin(name, size[1] or 640, size[2] or 360, mode.target == "board",
               options.seconds or mode.seconds or 60, mode.images or {}, mode.folder)
  if mode.load then
    local ok, err = pcall(mode.load, current.state, options)
    if not ok then
      current.reason = "error"
      native.fail(tostring(err))
    end
  end
  return true
end

-- One of the running mode's sounds (in its folder), over the game's sound.
function video.sound(name)
  if current == nil then return false end
  if type(name) ~= "string" or name == "" then error("video.sound: a file name", 2) end
  return native.sound(name)
end

-- Ends the running mode from inside it, with its score (else its state.score)
-- and, optionally, more for the result: video.finish(12, {won = true}).
function video.finish(score, more)
  if current and not current.reason then
    current.reason = "finished"
    current.score = score
    current.more = type(more) == "table" and more or nil
  end
end

-- Ends the running mode from outside it.
function video.stop()
  if current and not current.reason then current.reason = "stopped" end
end

local internal = {}

-- For tools (LuaRulesEngine::VideoModeNames, StartVideoMode, LastVideoResult).
function internal.names() return table.concat(order, "\n") end
local lastResult = ""
function internal.play(name, demo)
  lastResult = ""
  if modes[name] == nil then return false end
  return video.start(name, {demo = demo or nil,
                            onEnd = function(r)
                              lastResult = r.reason .. " " .. tostring(r.score)
                              if r.error then lastResult = lastResult .. " - " .. tostring(r.error) end
                            end})
end
function internal.result() return lastResult end

function internal.step(dt)
  local c = current
  if c and not c.reason and c.mode.update then c.mode.update(c.state, dt) end
end

function internal.draw(g)
  local c = current
  if c and not c.reason and c.mode.draw then c.mode.draw(c.state, g) end
end

function internal.button(name, down)
  held[name] = down or nil
  local c = current
  if c and not c.reason and c.mode.button then c.mode.button(c.state, name, down) end
end

function internal.ending()
  return current and current.reason or nil
end

function internal.expire(reason)
  if current and not current.reason then current.reason = reason end
end

-- Ends the mode once it has a reason: its own finish, then the rule's onEnd
-- with the result. Errors of onEnd are the rule's and reach the engine.
function internal.settle(errorText)
  local c = current
  if c == nil or c.reason == nil then return end
  current = nil
  held = {}
  local score = c.score
  if type(score) ~= "number" then score = type(c.state.score) == "number" and c.state.score or 0 end
  if c.reason == "tilt" or c.reason == "error" then score = 0 end
  local result = {mode = c.name, reason = c.reason, score = score, error = errorText}
  if c.reason == "finished" and c.more then
    for k, v in pairs(c.more) do if result[k] == nil then result[k] = v end end
  end
  if c.mode.finish then pcall(c.mode.finish, c.state, result) end
  native.ended()
  if c.options.onEnd then c.options.onEnd(result) end
end

return internal
)LUA";

enum NativeOp
{
  kAvailable = 1,
  kBegin,
  kEnded,
  kButtons,
  kFail,
  kSound,
  kHasButton,
};

enum GraphicsOp
{
  kClear = 1,
  kRect,
  kFill,
  kLine,
  kCircle,
  kText,
  kPush,
  kPop,
  kTranslate,
  kScale,
  kImage,
  kBlend,
};

// "RRGGBB", "RRGGBBAA" (with or without "#"), or 0xRRGGBB; nil is white.
uint32_t ColorArg(lua_State* L, int index)
{
  if (lua_isnoneornil(L, index)) return 0xffffffffu;
  if (lua_type(L, index) == LUA_TNUMBER)
  {
    return (static_cast<uint32_t>(luaL_checkinteger(L, index)) << 8) | 0xffu;
  }
  std::string text = luaL_checkstring(L, index);
  if (!text.empty() && text[0] == '#') text.erase(0, 1);
  if ((text.size() != 6 && text.size() != 8) ||
      text.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos)
  {
    luaL_error(L, "a color is \"RRGGBB\" or \"RRGGBBAA\", not \"%s\"", text.c_str());
  }
  const uint32_t value = static_cast<uint32_t>(std::stoul(text, nullptr, 16));
  return text.size() == 6 ? (value << 8) | 0xffu : value;
}

float NumberArg(lua_State* L, int index) { return static_cast<float>(luaL_checknumber(L, index)); }

void PushOp(lua_State* L, LuaRulesEngine* engine, lua_CFunction fn, int op, const char* name)
{
  lua_pushlightuserdata(L, engine);
  lua_pushinteger(L, op);
  lua_pushcclosure(L, fn, 2);
  lua_setfield(L, -2, name);
}

uint64_t SteadyUs()
{
  return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                                   std::chrono::steady_clock::now().time_since_epoch())
                                   .count());
}

}  // namespace

bool LuaRulesEngine::VideoActive() const
{
  std::lock_guard<std::recursive_mutex> lock(m_mutex);
  return m_video && m_video->active;
}

void LuaRulesEngine::SetLogCallback(LogCallback callback)
{
  std::lock_guard<std::recursive_mutex> lock(m_mutex);
  m_logCallback = std::move(callback);
}

void LuaRulesEngine::VideoLog(const std::string& message)
{
  if (m_logCallback)
  {
    m_logCallback(message);
  }
  else
  {
    std::printf("%s\n", message.c_str());
  }
}

void LuaRulesEngine::ResetVideo()
{
  if (m_video && m_video->active)
  {
    if (m_pGameCore != nullptr) m_pGameCore->HoldFlippers(false);
    if (m_pScoreboardFeed != nullptr) m_pScoreboardFeed->PublishVideo(scoreboard::VideoFrame{});
  }
  // The references die with the Lua state they belong to.
  m_video = std::make_unique<VideoState>();
}

void LuaRulesEngine::RegisterVideoApi()
{
  ResetVideo();
  if (luaL_loadbuffer(m_lua, kPrelude, std::strlen(kPrelude), "=video") != LUA_OK)
  {
    VideoLog(std::string("video modes: ") + lua_tostring(m_lua, -1));
    lua_pop(m_lua, 1);
    return;
  }
  lua_newtable(m_lua);
  PushOp(m_lua, this, LuaVideoNative, kAvailable, "available");
  PushOp(m_lua, this, LuaVideoNative, kBegin, "begin");
  PushOp(m_lua, this, LuaVideoNative, kEnded, "ended");
  PushOp(m_lua, this, LuaVideoNative, kButtons, "buttons");
  PushOp(m_lua, this, LuaVideoNative, kFail, "fail");
  PushOp(m_lua, this, LuaVideoNative, kSound, "sound");
  PushOp(m_lua, this, LuaVideoNative, kHasButton, "hasbutton");
  if (lua_pcall(m_lua, 1, 1, 0) != LUA_OK)
  {
    VideoLog(std::string("video modes: ") + lua_tostring(m_lua, -1));
    lua_pop(m_lua, 1);
    return;
  }
  m_video->internalRef = luaL_ref(m_lua, LUA_REGISTRYINDEX);

  lua_newtable(m_lua);
  PushOp(m_lua, this, LuaVideoGraphics, kClear, "clear");
  PushOp(m_lua, this, LuaVideoGraphics, kRect, "rect");
  PushOp(m_lua, this, LuaVideoGraphics, kFill, "fill");
  PushOp(m_lua, this, LuaVideoGraphics, kLine, "line");
  PushOp(m_lua, this, LuaVideoGraphics, kCircle, "circle");
  PushOp(m_lua, this, LuaVideoGraphics, kText, "text");
  PushOp(m_lua, this, LuaVideoGraphics, kPush, "push");
  PushOp(m_lua, this, LuaVideoGraphics, kPop, "pop");
  PushOp(m_lua, this, LuaVideoGraphics, kTranslate, "translate");
  PushOp(m_lua, this, LuaVideoGraphics, kScale, "scale");
  PushOp(m_lua, this, LuaVideoGraphics, kImage, "image");
  PushOp(m_lua, this, LuaVideoGraphics, kBlend, "blend");
  m_video->graphicsRef = luaL_ref(m_lua, LUA_REGISTRYINDEX);
}

bool LuaRulesEngine::CallVideo(const char* name, int nargs, std::string* error)
{
  // The arguments are on the stack; the function goes under them.
  lua_rawgeti(m_lua, LUA_REGISTRYINDEX, m_video->internalRef);
  lua_getfield(m_lua, -1, name);
  lua_remove(m_lua, -2);
  lua_insert(m_lua, -(nargs + 1));
  if (lua_pcall(m_lua, nargs, 1, 0) != LUA_OK)
  {
    if (error) *error = lua_tostring(m_lua, -1) ? lua_tostring(m_lua, -1) : "error";
    lua_pop(m_lua, 1);
    return false;
  }
  return true;  // the result stays on the stack for the caller
}

void LuaRulesEngine::SettleVideo(const std::string& error)
{
  if (!m_video || m_video->internalRef == -2) return;
  std::string reason;
  if (!CallVideo("ending", 0, nullptr))
  {
    return;
  }
  if (lua_isstring(m_lua, -1)) reason = lua_tostring(m_lua, -1);
  lua_pop(m_lua, 1);
  if (reason.empty()) return;
  if (reason == "error")
  {
    VideoLog("video mode " + m_video->name + " ended by an error: " + (error.empty() ? m_video->failure : error));
  }
  const std::string text = error.empty() ? m_video->failure : error;
  if (text.empty())
    lua_pushnil(m_lua);
  else
    lua_pushstring(m_lua, text.c_str());
  std::string onEndError;
  if (!CallVideo("settle", 1, &onEndError))
  {
    SetFatalError("video mode " + m_video->name + " onEnd: " + onEndError);
    return;
  }
  lua_pop(m_lua, 1);
}

void LuaRulesEngine::EndVideoFor(const char* reason)
{
  if (!m_video || !m_video->active || m_lua == nullptr) return;
  lua_pushstring(m_lua, reason);
  if (CallVideo("expire", 1, nullptr)) lua_pop(m_lua, 1);
  SettleVideo();
}

void LuaRulesEngine::PublishVideoFrame(bool active)
{
  if (m_pScoreboardFeed == nullptr) return;
  if (!active)
  {
    m_pScoreboardFeed->PublishVideo(scoreboard::VideoFrame{});
    return;
  }
  m_video->frame.active = true;
  m_video->frame.board = m_video->board;
  m_video->frame.width = m_video->width;
  m_video->frame.height = m_video->height;
  m_video->frame.mode = m_video->name;
  m_video->frame.folder = "video/" + m_video->folder + "/";
  m_video->frame.images = m_video->images;
  m_pScoreboardFeed->PublishVideo(m_video->frame);
}

void LuaRulesEngine::UpdateVideo(uint64_t nowMs)
{
  if (!m_video || !m_video->active) return;
  VideoState& v = *m_video;
  const uint64_t startedUs = SteadyUs();
  std::string error;

  if (!v.failure.empty())
  {
    SettleVideo(v.failure);
    return;
  }
  if (nowMs - v.startMs >= v.limitMs)
  {
    EndVideoFor("timeout");
    return;
  }

  // Fixed steps, as many as the time since the last update asks for.
  v.accumulator += static_cast<double>(nowMs - v.lastMs) / 1000.0;
  v.lastMs = nowMs;
  int steps = 0;
  while (v.accumulator >= kStepSeconds && steps < kMaxSteps && v.active)
  {
    v.accumulator -= kStepSeconds;
    ++steps;
    lua_pushnumber(m_lua, kStepSeconds);
    if (!CallVideo("step", 1, &error))
    {
      lua_pushstring(m_lua, "error");
      if (CallVideo("expire", 1, nullptr)) lua_pop(m_lua, 1);
      SettleVideo(error);
      return;
    }
    lua_pop(m_lua, 1);
  }
  if (v.accumulator > kStepSeconds * kMaxSteps) v.accumulator = 0;

  // A frame when the screen has shown the last one: the drawing never waits
  // for Lua, and Lua does not draw frames nobody sees.
  const uint64_t shown = m_pScoreboardFeed != nullptr ? m_pScoreboardFeed->VideoFramesShown() : 0;
  if (v.active && (!v.drawnOnce || shown != v.shownSeen))
  {
    v.shownSeen = shown;
    v.drawnOnce = true;
    v.frame.commands.clear();
    v.transforms.assign(1, VideoState::Transform{});
    v.additive = false;
    v.recording = true;
    lua_rawgeti(m_lua, LUA_REGISTRYINDEX, v.graphicsRef);
    const bool drawn = CallVideo("draw", 1, &error);
    v.recording = false;
    if (!drawn)
    {
      lua_pushstring(m_lua, "error");
      if (CallVideo("expire", 1, nullptr)) lua_pop(m_lua, 1);
      SettleVideo(error);
      return;
    }
    lua_pop(m_lua, 1);
    PublishVideoFrame(true);
  }
  SettleVideo();

  const uint64_t tookUs = SteadyUs() - startedUs;
  if (tookUs > kBudgetUs && nowMs - v.slowSaidMs > 5000)
  {
    v.slowSaidMs = nowMs;
    VideoLog("video mode " + v.name + ": update and draw took " + std::to_string(tookUs / 1000) + "." +
             std::to_string(tookUs / 100 % 10) + " ms (budget 4 ms)");
  }
}

std::vector<std::string> LuaRulesEngine::VideoModeNames()
{
  std::lock_guard<std::recursive_mutex> lock(m_mutex);
  std::vector<std::string> names;
  if (m_lua == nullptr || !m_video || m_video->internalRef == -2 || !CallVideo("names", 0, nullptr)) return names;
  std::string list = lua_isstring(m_lua, -1) ? lua_tostring(m_lua, -1) : "";
  lua_pop(m_lua, 1);
  size_t start = 0;
  while (start < list.size())
  {
    const size_t end = list.find('\n', start);
    names.push_back(list.substr(start, end == std::string::npos ? std::string::npos : end - start));
    if (end == std::string::npos) break;
    start = end + 1;
  }
  return names;
}

bool LuaRulesEngine::StartVideoMode(const std::string& name, bool demo)
{
  std::lock_guard<std::recursive_mutex> lock(m_mutex);
  if (m_lua == nullptr || m_fatalError || !m_video || m_video->internalRef == -2) return false;
  lua_pushstring(m_lua, name.c_str());
  lua_pushboolean(m_lua, demo ? 1 : 0);
  std::string error;
  if (!CallVideo("play", 2, &error))
  {
    VideoLog("video mode " + name + ": " + error);
    return false;
  }
  const bool started = lua_toboolean(m_lua, -1) != 0;
  lua_pop(m_lua, 1);
  return started;
}

std::string LuaRulesEngine::LastVideoResult()
{
  std::lock_guard<std::recursive_mutex> lock(m_mutex);
  if (m_lua == nullptr || !m_video || m_video->internalRef == -2 || !CallVideo("result", 0, nullptr)) return {};
  std::string result = lua_isstring(m_lua, -1) ? lua_tostring(m_lua, -1) : "";
  lua_pop(m_lua, 1);
  return result;
}

void LuaRulesEngine::SetVideoButtons(const std::unordered_map<int, std::string>& buttons)
{
  std::lock_guard<std::recursive_mutex> lock(m_mutex);
  if (m_video) m_video->buttons = buttons;
}

bool LuaRulesEngine::VideoTakesSwitch(int number, uint8_t state)
{
  if (!m_video || !m_video->active || m_lua == nullptr || m_fatalError) return false;
  const auto it = m_video->buttons.find(number);
  if (it == m_video->buttons.end()) return false;
  const uint8_t normalized = state == 0 ? 0 : 1;
  const uint8_t old = GetState(m_switchStates, number);
  m_switchStates[number] = normalized;
  if (old == normalized) return true;
  lua_pushstring(m_lua, it->second.c_str());
  lua_pushboolean(m_lua, normalized != 0);
  std::string error;
  if (!CallVideo("button", 2, &error))
  {
    lua_pushstring(m_lua, "error");
    if (CallVideo("expire", 1, nullptr)) lua_pop(m_lua, 1);
    SettleVideo(error);
    return true;
  }
  lua_pop(m_lua, 1);
  SettleVideo();
  return true;
}

int LuaRulesEngine::LuaVideoNative(lua_State* L)
{
  auto* engine = static_cast<LuaRulesEngine*>(lua_touserdata(L, lua_upvalueindex(1)));
  const int op = static_cast<int>(lua_tointeger(L, lua_upvalueindex(2)));
  VideoState& v = *engine->m_video;
  switch (op)
  {
    case kAvailable:
      lua_pushboolean(L, engine->m_pScoreboardFeed != nullptr);
      return 1;
    case kBegin:
    {
      v.active = true;
      v.name = luaL_checkstring(L, 1);
      v.folder = luaL_optstring(L, 7, v.name.c_str());
      v.width = std::clamp(static_cast<int>(luaL_checkinteger(L, 2)), 16, 4096);
      v.height = std::clamp(static_cast<int>(luaL_checkinteger(L, 3)), 16, 4096);
      v.board = lua_toboolean(L, 4) != 0;
      v.limitMs = static_cast<uint64_t>(std::clamp(luaL_checknumber(L, 5), 1.0, 600.0) * 1000.0);
      v.startMs = v.lastMs = engine->GetNowMs();
      v.accumulator = 0;
      v.drawnOnce = false;
      v.failure.clear();
      // Its pictures: "name.png", or {"name.png", frames = {w, h}} for a
      // sprite sheet of w x h cells.
      v.images.clear();
      v.sheets.clear();
      if (lua_istable(L, 6))
      {
        const lua_Integer n = static_cast<lua_Integer>(lua_rawlen(L, 6));
        for (lua_Integer i = 1; i <= n; ++i)
        {
          lua_rawgeti(L, 6, i);
          if (lua_isstring(L, -1))
          {
            v.images.emplace_back(lua_tostring(L, -1));
          }
          else if (lua_istable(L, -1))
          {
            lua_rawgeti(L, -1, 1);
            const std::string image = lua_isstring(L, -1) ? lua_tostring(L, -1) : "";
            lua_pop(L, 1);
            if (!image.empty())
            {
              v.images.push_back(image);
              lua_getfield(L, -1, "frames");
              if (lua_istable(L, -1))
              {
                lua_rawgeti(L, -1, 1);
                lua_rawgeti(L, -2, 2);
                const int fw = static_cast<int>(lua_tointeger(L, -2));
                const int fh = static_cast<int>(lua_tointeger(L, -1));
                lua_pop(L, 2);
                if (fw > 0 && fh > 0) v.sheets[image] = {fw, fh};
              }
              lua_pop(L, 1);
            }
          }
          lua_pop(L, 1);
        }
      }
      if (engine->m_pGameCore != nullptr) engine->m_pGameCore->HoldFlippers(true);
      return 0;
    }
    case kEnded:
      v.active = false;
      if (engine->m_pGameCore != nullptr) engine->m_pGameCore->HoldFlippers(false);
      engine->PublishVideoFrame(false);
      return 0;
    case kButtons:
    {
      v.buttons.clear();
      lua_pushnil(L);
      while (lua_next(L, 1) != 0)
      {
        if (lua_type(L, -2) == LUA_TSTRING && lua_isinteger(L, -1))
        {
          v.buttons[static_cast<int>(lua_tointeger(L, -1))] = lua_tostring(L, -2);
        }
        lua_pop(L, 1);
      }
      return 0;
    }
    case kFail:
      v.failure = luaL_optstring(L, 1, "error");
      return 0;
    case kHasButton:
    {
      const std::string button = luaL_checkstring(L, 1);
      bool has = false;
      for (const auto& [number, name] : v.buttons) has = has || name == button;
      lua_pushboolean(L, has ? 1 : 0);
      return 1;
    }
    case kSound:
    {
      // In the mode's folder beside its pictures; the game's sound callback
      // keeps it inside the game folder.
      const std::string file = "scoreboard/video/" + v.folder + "/" + luaL_checkstring(L, 1);
      lua_pushboolean(L, engine->m_soundCallback && engine->m_soundCallback(file));
      return 1;
    }
    default:
      return 0;
  }
}

int LuaRulesEngine::LuaVideoGraphics(lua_State* L)
{
  auto* engine = static_cast<LuaRulesEngine*>(lua_touserdata(L, lua_upvalueindex(1)));
  const int op = static_cast<int>(lua_tointeger(L, lua_upvalueindex(2)));
  VideoState& v = *engine->m_video;
  if (!v.recording)
  {
    return luaL_error(L, "g is for drawing inside a video mode's draw()");
  }
  VideoState::Transform& t = v.transforms.back();
  const auto X = [&t](float x) { return t.tx + x * t.scale; };
  const auto Y = [&t](float y) { return t.ty + y * t.scale; };
  scoreboard::VideoCommand c;
  c.additive = v.additive;
  switch (op)
  {
    case kClear:
      c.kind = scoreboard::VideoCommand::Kind::Clear;
      c.rgba = lua_isnoneornil(L, 1) ? 0x000000ffu : ColorArg(L, 1);
      break;
    case kRect:
    case kFill:
      c.kind = op == kRect ? scoreboard::VideoCommand::Kind::Rect : scoreboard::VideoCommand::Kind::Fill;
      c.x = X(NumberArg(L, 1));
      c.y = Y(NumberArg(L, 2));
      c.w = NumberArg(L, 3) * t.scale;
      c.h = NumberArg(L, 4) * t.scale;
      c.rgba = ColorArg(L, 5);
      break;
    case kLine:
      c.kind = scoreboard::VideoCommand::Kind::Line;
      c.x = X(NumberArg(L, 1));
      c.y = Y(NumberArg(L, 2));
      c.w = X(NumberArg(L, 3));
      c.h = Y(NumberArg(L, 4));
      c.rgba = ColorArg(L, 5);
      break;
    case kCircle:
      c.kind = lua_toboolean(L, 5) ? scoreboard::VideoCommand::Kind::FilledCircle
                                   : scoreboard::VideoCommand::Kind::Circle;
      c.x = X(NumberArg(L, 1));
      c.y = Y(NumberArg(L, 2));
      c.w = NumberArg(L, 3) * t.scale;
      c.rgba = ColorArg(L, 4);
      break;
    case kText:
    {
      c.kind = scoreboard::VideoCommand::Kind::Text;
      c.text = luaL_checkstring(L, 1);
      c.x = X(NumberArg(L, 2));
      c.y = Y(NumberArg(L, 3));
      c.size = 24.0f * t.scale;
      if (lua_istable(L, 4))
      {
        lua_getfield(L, 4, "size");
        if (lua_isnumber(L, -1)) c.size = static_cast<float>(lua_tonumber(L, -1)) * t.scale;
        lua_getfield(L, 4, "style");
        if (lua_isstring(L, -1)) c.style = lua_tostring(L, -1);
        lua_getfield(L, 4, "align");
        if (lua_isstring(L, -1))
        {
          const std::string align = lua_tostring(L, -1);
          c.align = align == "center"  ? scoreboard::Align::Center
                    : align == "right" ? scoreboard::Align::Right
                                       : scoreboard::Align::Left;
        }
        lua_pop(L, 3);
      }
      break;
    }
    case kPush:
      if (v.transforms.size() >= 32) return luaL_error(L, "g.push: too deep");
      v.transforms.push_back(t);
      return 0;
    case kPop:
      if (v.transforms.size() > 1) v.transforms.pop_back();
      return 0;
    case kTranslate:
      t.tx += NumberArg(L, 1) * t.scale;
      t.ty += NumberArg(L, 2) * t.scale;
      return 0;
    case kScale:
      t.scale *= NumberArg(L, 1);
      return 0;
    case kBlend:
    {
      const std::string mode = luaL_optstring(L, 1, "normal");
      if (mode != "add" && mode != "normal") return luaL_error(L, "g.blend: \"add\" or \"normal\"");
      v.additive = mode == "add";
      return 0;
    }
    case kImage:
    {
      c.kind = scoreboard::VideoCommand::Kind::Image;
      c.text = luaL_checkstring(L, 1);
      c.x = X(NumberArg(L, 2));
      c.y = Y(NumberArg(L, 3));
      c.w = c.h = t.scale;
      const auto sheet = v.sheets.find(c.text);
      if (sheet != v.sheets.end())
      {
        c.frameW = sheet->second.first;
        c.frameH = sheet->second.second;
      }
      if (lua_istable(L, 4))
      {
        lua_getfield(L, 4, "scale");
        if (lua_isnumber(L, -1)) c.w = c.h = t.scale * static_cast<float>(lua_tonumber(L, -1));
        lua_getfield(L, 4, "rotation");
        if (lua_isnumber(L, -1)) c.angle = static_cast<float>(lua_tonumber(L, -1));
        lua_getfield(L, 4, "alpha");
        if (lua_isnumber(L, -1))
        {
          const double alpha = std::clamp(lua_tonumber(L, -1), 0.0, 1.0);
          c.rgba = (c.rgba & 0xffffff00u) | static_cast<uint32_t>(std::lround(alpha * 255.0));
        }
        lua_getfield(L, 4, "flip");
        c.flip = lua_toboolean(L, -1) != 0;
        lua_getfield(L, 4, "frame");
        if (lua_isnumber(L, -1)) c.frame = static_cast<int>(lua_tointeger(L, -1)) - 1;  // Lua counts from 1
        lua_getfield(L, 4, "anchor");
        if (lua_isstring(L, -1))
        {
          const std::string anchor = lua_tostring(L, -1);
          c.anchor = anchor == "center"   ? scoreboard::VideoCommand::Anchor::Center
                     : anchor == "bottom" ? scoreboard::VideoCommand::Anchor::Bottom
                                          : scoreboard::VideoCommand::Anchor::TopLeft;
        }
        lua_getfield(L, 4, "tint");
        if (!lua_isnil(L, -1))
        {
          const uint32_t tint = ColorArg(L, lua_gettop(L));
          c.rgba = (tint & 0xffffff00u) | (c.rgba & 0xffu);
        }
        lua_pop(L, 7);
      }
      break;
    }
    default:
      return 0;
  }
  if (v.frame.commands.size() >= 20000)
  {
    return luaL_error(L, "a video frame takes at most 20000 drawings");
  }
  v.frame.commands.push_back(std::move(c));
  return 0;
}
