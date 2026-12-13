#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "LuaRulesEngine.h"
#include "ScriptEngine.h"
#include "game/PlayfieldAssist.h"
#include "runtime/GameRulesBridge.h"
#include "runtime/InterceptorOutputs.h"
#include "runtime/MachineAdjustments.h"
#include "runtime/MachineStore.h"
#include "scoreboard/ScoreboardModel.h"

// What a ROM-less game needs from wherever it runs. ppuc-pinmame drives
// io-boards; the VPX plugin fills a controller's state tables. Coils and lamps
// arrive through the Sink half, after the rules have had their say.
//
// Every method is called on the thread that calls ScriptGameRuntime::Tick and
// OnSwitch, and must not call back into the runtime.
class ScriptRuntimeHost : public InterceptorOutputs::Sink
{
 public:
  // ---- The machine ------------------------------------------------------
  virtual void SetGi(int string, uint8_t level) = 0;
  // The host-owned tilt inhibit switch. A host without one ignores it: tilt
  // then still suppresses scoring, it just cannot drop a held flipper.
  virtual void SetTiltInhibit(int /*number*/, uint8_t /*state*/) {}
  // A coil's board-local fast-flip off (0) or on (1), from the rules
  // (ppuc.game.fastFlip). A host without boards may ignore it.
  virtual void SetFastFlip(int /*coil*/, uint8_t /*enabled*/) {}
  // A game is in progress (attract vs play), and a ball is being played (the
  // flippers are live). See GameEngineHost for why these are two.
  virtual void OnGameRunningChanged(bool /*running*/) {}
  virtual void OnBallInPlayChanged(bool /*inPlay*/) {}

  // ---- The display ------------------------------------------------------
  // Luminance frame of the game's DMD; `depth` bits per pixel.
  virtual void OnDmdFrame(const uint8_t* data, int depth, int width, int height) = 0;

  // ---- What the rules ask for -------------------------------------------
  // An absolute path inside the game folder, already checked.
  virtual bool PlaySound(const std::string& /*path*/) { return false; }
  virtual void Speak(const std::string& /*text*/) {}
  virtual bool SetGiProgram(int /*string*/, const std::vector<uint32_t>& /*colors*/, const std::string& /*effect*/,
                            uint16_t /*periodMs*/)
  {
    return false;
  }
  // The color of a lamp's LEDs (ppuc.setLampColor): rgb 0xRRGGBB, or the
  // configured one. A host whose lamps have no color ignores it.
  virtual bool SetLampColor(int /*lamp*/, bool /*configured*/, uint32_t /*rgb*/) { return false; }
  // A PUP/B2S trigger, or ('F') a board effect.
  virtual void Trigger(char /*source*/, uint16_t /*id*/, uint8_t /*value*/) {}
  virtual void SerumScene(uint16_t /*id*/) {}
  virtual bool SoundCommand(int /*board*/, uint32_t /*cmd*/) { return false; }

  virtual void Log(bool /*error*/, const std::string& /*message*/) {}
};

// A ROM-less PPUC game, complete: the game folder's configuration, the
// operator's adjustments and the machine memory, GameCore and the DMD, the Lua
// rules, tilt warnings and ball save, and the interceptor between them and the
// machine.
//
// This is the whole game as a host that is not ppuc-pinmame embeds it. It is
// made of the same shared pieces ppuc-pinmame runs (runtime/), called in the
// same order; ppuc-pinmame's switch thread interleaves its own hardware steps
// (ball search, trough watch, board flippers) between them.
//
// Single-threaded: Start, OnSwitch, Tick and Stop all on one thread.
class ScriptGameRuntime
{
 public:
  struct Options
  {
    // The game folder: sounds and state/ live under it.
    std::string gameDir;
    // The game's definition: emGame:, tilt:, ballSave:. Usually
    // <gameDir>/game.yaml.
    std::string gameYaml;
    // The machine's wiring, only to check the game's device numbers against.
    // A simulator has none: leave it empty.
    std::string ioBoardsYaml;
    // A rules file or a folder of them. Empty runs the game without rules.
    std::string rulesPath;
    ScriptEngine::Options engine;
    // ppuc.switchGroupState and friends. libppuc parses them from
    // io-boards.yaml; a host without libppuc passes what it has.
    std::unordered_map<std::string, std::vector<uint16_t>> switchGroups;
    // Milliseconds, steady. Drives everything that keeps time: GameCore, the
    // rules, the assist, the interceptor and the store, so a host that pauses
    // its clock pauses the game. Empty: a steady clock.
    std::function<uint64_t()> clock;
    // The game's scoreboard, when it has one: what the rules set with
    // ppuc.scoreboardSet and ppuc.scoreboardCallout goes there, and Tick
    // publishes the game's facts (scores, ball, players, the layout's
    // variables) every 20 ms. The host draws it on another thread. Must
    // outlive the runtime; nullptr: no scoreboard.
    scoreboard::Feed* scoreboardFeed = nullptr;
    // Without a scoreboard: a feed that only takes the game's facts (scores,
    // ball, players, credits), for a host that shows them elsewhere -- VPX's
    // B2S backglass. The rules do not see it. Must outlive the runtime;
    // ignored when scoreboardFeed is set.
    scoreboard::Feed* factsFeed = nullptr;
    // PPUC's coin door, high power and volume notice, drawn over the DMD
    // (ScriptEngine::SetServiceNotice) in the scoreboard's language. The host
    // keeps it up to date. Must outlive the runtime; nullptr: none.
    const tools::ServiceNotice* serviceNotice = nullptr;
    bool debug = false;
  };

  ScriptGameRuntime();
  ~ScriptGameRuntime();
  ScriptGameRuntime(const ScriptGameRuntime&) = delete;
  ScriptGameRuntime& operator=(const ScriptGameRuntime&) = delete;

  // Loads everything and starts the engine. False, with `error`, when the
  // configuration or a rules script is wrong; nothing runs then. `host` must
  // outlive the runtime.
  bool Start(const Options& options, ScriptRuntimeHost& host, std::string& error);
  // Writes what is pending to state/ and stops. Safe to call more than once.
  void Stop();
  bool IsRunning() const { return m_engine != nullptr; }

  // A switch changed on the playfield or the cabinet.
  void OnSwitch(int number, uint8_t state);
  // One pass: the engine, the rules' timers, tilt warnings and ball save,
  // pulse and blink expiry, an adjusted configuration between games, and what
  // the machine keeps. Call it often; ppuc-pinmame does every ~1 ms.
  void Tick();

  // A rules error stops the rules, not the game. The host decides what to do.
  bool HasFatalError() const;
  std::string FatalError() const;

  // Pending until the next game, like every adjustment at the machine.
  void OnAdjustmentChanged(const std::string& name);

  GameCore* Game();
  LuaRulesEngine* Rules() { return m_rules.get(); }
  MachineStore& Store() { return m_store; }

 private:
  class EngineHost;

  RulesParts Parts();
  uint64_t NowMs() const;
  void ConfigureRules();
  void PublishScoreboardFacts();

  Options m_options;
  ScriptRuntimeHost* m_host = nullptr;
  MachineBaseConfig m_base;
  MachineStore m_store;
  PlayfieldAssist m_assist;
  std::mutex m_assistMutex;
  InterceptorOutputs m_outputs;
  std::unique_ptr<LuaRulesEngine> m_rules;
  std::string m_kitDir;  // PPUC's game kit loaded before the rules (CollectGameScripts), or empty
  std::unique_ptr<EngineHost> m_engineHost;
  std::unique_ptr<ScriptEngine> m_engine;
  std::unique_ptr<GameConfig> m_pendingConfig;
  bool m_gameRunning = false;
  scoreboard::Facts m_scoreboardFacts;
  uint64_t m_scoreboardPublishedMs = 0;
  bool m_scoreboardPublished = false;
};
