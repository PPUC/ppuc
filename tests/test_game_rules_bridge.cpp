// Tests for the shared bridge between the game, the rules and the outputs.
//
// The event table is API: a rules author writes `function ppuc.onBallStart(
// player, ball)` against it, and every host -- the machine and the VPX plugin --
// has to call the same handler with the same arguments.

#include <mutex>
#include <string>
#include <tuple>
#include <vector>

#include "RulesFixture.h"
#include "doctest.h"
#include "game/GameEvent.h"
#include "game/PlayfieldAssist.h"
#include "runtime/GameRulesBridge.h"
#include "runtime/InterceptorOutputs.h"

using ppuc_test::TempLua;

namespace
{
// Every handler appends "name:arg,arg" to `calls`, read back through
// ppuc.speech so the test sees exactly what the rules saw.
const char* kRecordingScript = R"(
  local function record(name, ...)
    local parts = {}
    for i = 1, select('#', ...) do parts[#parts + 1] = tostring(select(i, ...)) end
    ppuc.speech(name .. ":" .. table.concat(parts, ","))
  end
  for _, name in ipairs({
    "onAttractStart", "onAttractEnd", "onGameStart", "onPlayerAdded", "onStartRejected",
    "onBallStart", "onBallServed", "onBallServeFailed", "onBallStuck", "onBallEnd",
    "onBonusCount", "onExtraBall", "onScore", "onTiltWarning", "onTilt", "onSlamTilt",
    "onReplay", "onMatch", "onGameEnd", "onCreditsChanged", "onBallSaved" }) do
    ppuc[name] = function(...) record(name, ...) end
  end
)";

struct Bridge
{
  LuaRulesEngine rules;
  std::vector<std::string> said;
  TempLua script{kRecordingScript};

  Bridge()
  {
    rules.SetSpeechCallback([this](const std::string& text) { said.push_back(text); });
    std::string error;
    REQUIRE_MESSAGE(rules.LoadScript(script.path(), error), error);
  }

  std::string Dispatch(GameEvent event)
  {
    said.clear();
    DispatchGameEventToRules(rules, event);
    REQUIRE(said.size() == 1);
    return said[0];
  }
};

GameEvent Event(GameEventType type, uint8_t player = 0, uint8_t ball = 0, int64_t value = 0, int64_t total = 0)
{
  GameEvent e;
  e.type = type;
  e.player = player;
  e.ball = ball;
  e.value = value;
  e.total = total;
  return e;
}

struct Recorder final : InterceptorOutputs::Sink
{
  mutable std::vector<std::tuple<char, int, uint8_t>> out;
  void DriveSolenoid(int number, uint8_t state) const override { out.emplace_back('C', number, state); }
  void SetLamp(int number, uint8_t state) const override { out.emplace_back('L', number, state); }
};
}  // namespace

TEST_CASE("every game event reaches its handler with the documented arguments")
{
  Bridge b;
  CHECK(b.Dispatch(Event(GameEventType::AttractStart)) == "onAttractStart:");
  CHECK(b.Dispatch(Event(GameEventType::AttractEnd)) == "onAttractEnd:");
  CHECK(b.Dispatch(Event(GameEventType::GameStart, 0, 0, 2)) == "onGameStart:2");
  CHECK(b.Dispatch(Event(GameEventType::PlayerAdded, 3)) == "onPlayerAdded:3");
  CHECK(b.Dispatch(Event(GameEventType::BallStart, 1, 2)) == "onBallStart:1,2");
  CHECK(b.Dispatch(Event(GameEventType::BallServed, 1, 2)) == "onBallServed:1,2");
  CHECK(b.Dispatch(Event(GameEventType::BallServeFailed, 0, 0, 3)) == "onBallServeFailed:3");
  CHECK(b.Dispatch(Event(GameEventType::BallStuck, 2, 1)) == "onBallStuck:2,1");
  CHECK(b.Dispatch(Event(GameEventType::BallEnd, 2, 3)) == "onBallEnd:2,3");
  CHECK(b.Dispatch(Event(GameEventType::BonusCount, 1, 3)) == "onBonusCount:1,3");
  CHECK(b.Dispatch(Event(GameEventType::ExtraBall, 4)) == "onExtraBall:4");
  CHECK(b.Dispatch(Event(GameEventType::Score, 1, 0, 500, 12500)) == "onScore:1,500,12500");
  CHECK(b.Dispatch(Event(GameEventType::TiltWarning, 1, 0, 1, 2)) == "onTiltWarning:1,1,2");
  CHECK(b.Dispatch(Event(GameEventType::Tilt, 2, 1)) == "onTilt:2,1");
  CHECK(b.Dispatch(Event(GameEventType::SlamTilt)) == "onSlamTilt:");
  CHECK(b.Dispatch(Event(GameEventType::Replay, 1, 0, 1000000)) == "onReplay:1,1000000");
  CHECK(b.Dispatch(Event(GameEventType::Match, 0, 0, 40, 2)) == "onMatch:40,2");
  CHECK(b.Dispatch(Event(GameEventType::GameEnd, 2, 0, 3, 4)) == "onGameEnd:2,3,4");
  CHECK(b.Dispatch(Event(GameEventType::CreditsChanged, 0, 0, 5)) == "onCreditsChanged:5");
}

TEST_CASE("a rejected start names its reason")
{
  Bridge b;
  GameEvent e = Event(GameEventType::StartRejected);
  e.reason = StartRejectReason::NoCredits;
  CHECK(b.Dispatch(e) == std::string("onStartRejected:") + StartRejectReasonName(StartRejectReason::NoCredits));
}

TEST_CASE("the assist step routes its pulses through the interceptor and its events to the rules")
{
  Bridge b;
  PlayfieldAssist assist;
  uint64_t nowMs = 10'000;
  assist.SetClock([&] { return nowMs; });

  TiltAssistConfig tilt;
  tilt.switches = {14};
  tilt.warnings = 2;
  tilt.warningLamp = 60;
  assist.SetTiltConfig(tilt);
  assist.SetCurrentPlayer(1);
  assist.OnBallStart(1);
  assist.SetPlayActive(true);

  std::mutex mutex;
  InterceptorOutputs outputs;
  Recorder sink;

  // A warning hit: held back from the engine, reported to the rules.
  CHECK_FALSE(assist.ProcessSwitch(14, 1).forwardToEngine);
  b.said.clear();
  ServicePlayfieldAssist(RulesParts{&b.rules, &assist, &mutex, &outputs, &sink, nullptr});
  REQUIRE(b.said.size() == 1);
  CHECK(b.said[0] == "onTiltWarning:1,1,1");
  // The warning lamp went out as an engine lamp, through the interceptor.
  REQUIRE_FALSE(sink.out.empty());
  CHECK(sink.out.front() == std::make_tuple('L', 60, uint8_t{1}));

  // With no rules and no game attached the step still runs.
  ServicePlayfieldAssist(RulesParts{nullptr, &assist, &mutex, &outputs, &sink, nullptr});
  ServicePlayfieldAssist(RulesParts{});
}

TEST_CASE("a switch reaches the engine only if the assist and the rules both let it")
{
  ppuc_test::TempLua script(R"(
    function ppuc.onSwitchChanged(number, state)
      if number == 30 then ppuc.suppressSwitch(30) end
    end
  )");
  LuaRulesEngine rules;
  std::string error;
  REQUIRE_MESSAGE(rules.LoadScript(script.path(), error), error);

  PlayfieldAssist assist;
  uint64_t nowMs = 10'000;
  assist.SetClock([&] { return nowMs; });
  TiltAssistConfig tilt;
  tilt.switches = {14};
  assist.SetTiltConfig(tilt);
  assist.SetCurrentPlayer(1);
  assist.OnBallStart(1);
  assist.SetPlayActive(true);
  std::mutex mutex;

  const RulesParts parts{&rules, &assist, &mutex, nullptr, nullptr, nullptr};
  CHECK(ProcessSwitchForRules(parts, 25, 1));
  CHECK_FALSE(ProcessSwitchForRules(parts, 30, 1));   // the rules suppressed it
  CHECK_FALSE(ProcessSwitchForRules(parts, 14, 1));   // a tilt warning
  CHECK_FALSE(ProcessSwitchForRules(parts, 205, 1));  // an io-boards custom switch
  CHECK(ProcessSwitchForRules(parts, 243, 1));        // a ROM's negative switch
  CHECK(ProcessSwitchForRules(parts, 240, 1));        // a ROM's switch 0
  CHECK(ProcessSwitchForRules(RulesParts{}, 25, 1));  // nothing attached: straight through
}

TEST_CASE("ball, player and game state reach the rules and the assist")
{
  ppuc_test::TempLua script(R"(
    function ppuc.onRulesUpdate()
      ppuc.speech(tostring(ppuc.currentBall()) .. "/" .. tostring(ppuc.currentPlayer()) .. "/" ..
                  tostring(ppuc.attractMode()))
    end
  )");
  LuaRulesEngine rules;
  std::vector<std::string> said;
  rules.SetSpeechCallback([&](const std::string& text) { said.push_back(text); });
  std::string error;
  REQUIRE_MESSAGE(rules.LoadScript(script.path(), error), error);

  PlayfieldAssist assist;
  std::mutex mutex;
  const RulesParts parts{&rules, &assist, &mutex, nullptr, nullptr, nullptr};

  NoteGameRunning(parts, true);
  NoteCurrentPlayer(parts, 2);
  NoteCurrentBall(parts, 3);
  NoteBallInPlay(parts, true);
  rules.Update();
  REQUIRE_FALSE(said.empty());
  CHECK(said.back() == "3/2/false");
  CHECK(assist.GetCurrentPlayer() == 2);

  NoteGameRunning(parts, false);
  NoteCurrentBall(parts, 0);
  rules.Update();
  CHECK(said.back() == "0/2/true");
}
