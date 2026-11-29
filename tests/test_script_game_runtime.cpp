// Tests for ScriptGameRuntime: a ROM-less game as a host other than
// ppuc-pinmame embeds it (the VPX plugin).
//
// These run the real pieces end to end -- the game folder's YAML, GameCore,
// the Lua rules, the interceptor -- against a recording host, so what is
// tested is what a host sees: a start press becomes a game, the rules hear
// about it, and their outputs arrive through the host.

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <tuple>
#include <vector>

#include "doctest.h"
#include "game/GameCore.h"
#include "runtime/ScriptGameRuntime.h"

namespace
{
namespace fs = std::filesystem;

// The game alone, as a simulator has it: free play, one ball, start button 13,
// trough switch 32 kicked by coil 1, high power on coil 31. No io-boards.yaml.
const char* kGameYaml = R"(emGame:
  enabled: true
  freePlay: true
  ballsPerGame: 3
  ballCount: 1
  maxPlayers: 1
  startSwitch: 13
  gameOnCoil: 31
  trough: {switches: [32], kickCoil: 1}
)";

const char* kRules = R"(
function ppuc.onGameStart(players) ppuc.speech("game start " .. tostring(players)) end
function ppuc.onSwitchChanged(number, state)
  if number == 40 and state == 1 then ppuc.pulseCoil(5, 30) end
end
)";

class GameFolder
{
 public:
  GameFolder()
  {
    static int counter = 0;
    m_path = fs::temp_directory_path() /
             ("ppuc_runtime_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "_" +
              std::to_string(counter++));
    fs::create_directories(m_path / "rules");
    std::ofstream(m_path / "game.yaml") << kGameYaml;
    std::ofstream(m_path / "rules" / "rules.lua") << kRules;
  }
  ~GameFolder()
  {
    std::error_code ec;
    fs::remove_all(m_path, ec);
  }
  void WriteRules(const std::string& text) const { std::ofstream(m_path / "rules" / "rules.lua") << text; }

  // Every test drives time itself.
  mutable uint64_t nowMs = 100'000;

  ScriptGameRuntime::Options Options() const
  {
    ScriptGameRuntime::Options options;
    options.clock = [this] { return nowMs; };
    options.gameDir = m_path.string();
    options.gameYaml = (m_path / "game.yaml").string();
    options.rulesPath = (m_path / "rules").string();
    options.engine.gameId = "test";
    return options;
  }

 private:
  fs::path m_path;
};

struct Host final : ScriptRuntimeHost
{
  mutable std::vector<std::tuple<char, int, uint8_t>> outputs;
  std::vector<std::string> said;
  std::vector<bool> gameRunning;
  int dmdFrames = 0;

  void DriveSolenoid(int number, uint8_t state) const override { outputs.emplace_back('C', number, state); }
  void SetLamp(int number, uint8_t state) const override { outputs.emplace_back('L', number, state); }
  void SetGi(int, uint8_t) override {}
  void OnDmdFrame(const uint8_t*, int, int, int) override { ++dmdFrames; }
  void Speak(const std::string& text) override { said.push_back(text); }
  void OnGameRunningChanged(bool running) override { gameRunning.push_back(running); }

  // The coil's latest state, or -1 if it was never driven.
  int CoilState(int coil) const
  {
    int state = -1;
    for (const auto& [kind, number, value] : outputs)
    {
      if (kind == 'C' && number == coil)
      {
        state = value;
      }
    }
    return state;
  }

  bool Drove(int coil) const
  {
    for (const auto& [kind, number, state] : outputs)
    {
      if (kind == 'C' && number == coil && state == 1)
      {
        return true;
      }
    }
    return false;
  }
};

// One tick per millisecond, as ppuc-pinmame runs.
void TickFor(ScriptGameRuntime& runtime, const GameFolder& folder, int ms)
{
  for (int i = 0; i < ms; ++i)
  {
    ++folder.nowMs;
    runtime.Tick();
  }
}
}  // namespace

TEST_CASE("a start press becomes a game the rules and the host both hear about")
{
  GameFolder folder;
  Host host;
  ScriptGameRuntime runtime;
  std::string error;
  REQUIRE_MESSAGE(runtime.Start(folder.Options(), host, error), error);
  REQUIRE(runtime.Game() != nullptr);

  runtime.OnSwitch(32, 1);        // the ball is in the trough
  TickFor(runtime, folder, 600);  // the trough count settles
  CHECK(runtime.Game()->IsAttract());

  runtime.OnSwitch(13, 1);
  runtime.OnSwitch(13, 0);
  TickFor(runtime, folder, 20);

  CHECK_FALSE(runtime.Game()->IsAttract());
  REQUIRE_FALSE(host.gameRunning.empty());
  CHECK(host.gameRunning.back());
  CHECK(std::find(host.said.begin(), host.said.end(), "game start 1") != host.said.end());
  CHECK_FALSE(runtime.HasFatalError());
}

TEST_CASE("a rule's coil pulse reaches the host through the interceptor and ends")
{
  GameFolder folder;
  Host host;
  ScriptGameRuntime runtime;
  std::string error;
  REQUIRE_MESSAGE(runtime.Start(folder.Options(), host, error), error);

  runtime.OnSwitch(40, 1);
  CHECK(host.Drove(5));
  CHECK(host.CoilState(5) == 1);

  TickFor(runtime, folder, 29);
  CHECK(host.CoilState(5) == 1);
  TickFor(runtime, folder, 1);
  CHECK(host.CoilState(5) == 0);
}

TEST_CASE("the rules can read ppuc.game, so they load after the engine is attached")
{
  GameFolder folder;
  folder.WriteRules(R"(
    hasGame = ppuc.game ~= nil and ppuc.dmd ~= nil
    function ppuc.onRulesUpdate() if hasGame then ppuc.speech("game api") end end
  )");
  Host host;
  ScriptGameRuntime runtime;
  std::string error;
  REQUIRE_MESSAGE(runtime.Start(folder.Options(), host, error), error);
  TickFor(runtime, folder, 2);
  CHECK(std::find(host.said.begin(), host.said.end(), "game api") != host.said.end());
}

TEST_CASE("a broken rules script or a game without emGame does not start")
{
  GameFolder folder;
  Host host;
  std::string error;

  folder.WriteRules("this is not lua");
  {
    ScriptGameRuntime runtime;
    CHECK_FALSE(runtime.Start(folder.Options(), host, error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(runtime.IsRunning());
  }

  ScriptGameRuntime::Options options = folder.Options();
  const fs::path plain = fs::path(options.gameDir) / "plain.yaml";
  std::ofstream(plain) << "tilt:\n  switches: [14]\n";
  options.gameYaml = plain.string();
  ScriptGameRuntime runtime;
  CHECK_FALSE(runtime.Start(options, host, error));
  CHECK(error.find("no enabled emGame") != std::string::npos);
}

TEST_CASE("without rules the game still runs and every start is allowed")
{
  GameFolder folder;
  Host host;
  ScriptGameRuntime::Options options = folder.Options();
  options.rulesPath.clear();
  ScriptGameRuntime runtime;
  std::string error;
  REQUIRE_MESSAGE(runtime.Start(options, host, error), error);
  CHECK(runtime.Rules() == nullptr);

  runtime.OnSwitch(32, 1);
  TickFor(runtime, folder, 600);
  runtime.OnSwitch(13, 1);
  runtime.OnSwitch(13, 0);
  TickFor(runtime, folder, 20);
  CHECK_FALSE(runtime.Game()->IsAttract());
}

TEST_CASE("on a machine, the game's numbers are checked against its wiring")
{
  GameFolder folder;
  Host host;
  ScriptGameRuntime::Options options = folder.Options();
  const fs::path machine = fs::path(options.gameDir) / "io-boards.yaml";
  // Wiring without switch 32: the trough the game names is not there.
  std::ofstream(machine) << "switches:\n  - {number: 13, board: 1, port: 1}\n"
                            "pwmOutput:\n  - {number: 1, board: 1, port: 4, type: coil}\n"
                            "gameOnSolenoid: 31\n";
  options.ioBoardsYaml = machine.string();
  ScriptGameRuntime runtime;
  std::string error;
  CHECK_FALSE(runtime.Start(options, host, error));
  CHECK(error.find("emGame.trough.switches references switch 32") != std::string::npos);
}

TEST_CASE("with a scoreboard feed, the game's facts and what the rules set reach it")
{
  GameFolder folder;
  folder.WriteRules("function ppuc.onGameStart(players) ppuc.scoreboardSet('mode', 'Showdown') end\n");
  Host host;
  scoreboard::Feed feed;
  ScriptGameRuntime::Options options = folder.Options();
  options.scoreboardFeed = &feed;
  ScriptGameRuntime runtime;
  std::string error;
  REQUIRE_MESSAGE(runtime.Start(options, host, error), error);

  runtime.OnSwitch(32, 1);
  TickFor(runtime, folder, 600);
  scoreboard::Snapshot snapshot;
  REQUIRE(feed.ReadIfNewer(UINT64_MAX, &snapshot));
  CHECK(snapshot.facts.hasGame);
  CHECK_FALSE(snapshot.facts.inGame);
  CHECK(snapshot.facts.freePlay);

  runtime.OnSwitch(13, 1);
  runtime.OnSwitch(13, 0);
  TickFor(runtime, folder, 40);  // at most 20 ms until the next publish
  REQUIRE(feed.ReadIfNewer(snapshot.version, &snapshot));
  CHECK(snapshot.facts.inGame);
  CHECK(snapshot.facts.players == 1);
  CHECK(snapshot.facts.current == 1);
  CHECK(snapshot.facts.ball == 1);
  CHECK(snapshot.values["mode"] == "Showdown");

  // Nothing changed: nothing new for the drawing thread.
  TickFor(runtime, folder, 100);
  CHECK_FALSE(feed.ReadIfNewer(snapshot.version, &snapshot));
}
