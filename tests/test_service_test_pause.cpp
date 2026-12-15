// Tests for freezing a ROM-less game during a service test.
//
// What has to hold: the game's time stands still for every part that keeps it,
// the engine does nothing while frozen, what the test does to the switches
// reaches the game only as a net change, and a coil's pulse still ends on time.

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <tuple>
#include <vector>

#include "GameFixture.h"
#include "PausableClock.h"
#include "PausedSwitches.h"
#include "ScriptEngine.h"
#include "doctest.h"
#include "runtime/InterceptorOutputs.h"

namespace
{
struct NullHost final : GameEngineHost
{
  void OnCoilChanged(uint16_t, uint8_t) override {}
  void OnGameRunningChanged(bool running) override { gameRunning = running; }
  void OnRunStateChanged(int) override {}
  void OnDmdFrame(const uint8_t*, int, int, int) override {}
  void OnDmdRgb16Frame(const uint16_t*, int, int) override {}
  void OnDmdRgb24Frame(const uint8_t*, int, int) override {}
  void OnSegmentDigit(int, int) override {}
  void OnPlayerScore(int, int) override {}
  void OnLightEffect(int, uint8_t, uint16_t, uint8_t, const uint32_t*, uint16_t, bool, uint8_t) override {}
  void OnLightEffectsReset() override {}
  int OnAudioFormat(int, int, int) override { return 0; }
  void OnAudioFrames(const int16_t*, int) override {}
  void OnSoundCommand(int, int) override {}
  void OnCurrentBallChanged(uint8_t) override {}
  void OnCurrentPlayerChanged(uint8_t) override {}
  void OnLogMessage(bool, const char*) override {}
  bool gameRunning = false;
};

struct Recorder final : InterceptorOutputs::Sink
{
  mutable std::vector<std::tuple<char, int, uint8_t>> out;
  void DriveSolenoid(int number, uint8_t state) const override { out.emplace_back('C', number, state); }
  void SetLamp(int number, uint8_t state) const override { out.emplace_back('L', number, state); }
};
}  // namespace

TEST_CASE("the game clock stands still while paused and goes on where it stopped")
{
  uint64_t realMs = 10000;
  PausableClock clock([&realMs] { return realMs; });
  CHECK(clock.NowMs() == 10000);  // unpaused it is real time

  realMs += 500;
  clock.SetPaused(true);
  realMs += 60000;  // a minute in the coil test
  CHECK(clock.NowMs() == 10500);
  clock.SetPaused(true);  // twice is once
  clock.SetPaused(false);
  CHECK(clock.NowMs() == 10500);
  realMs += 100;
  CHECK(clock.NowMs() == 10600);
  clock.SetPaused(false);  // and so is resuming
  CHECK(clock.NowMs() == 10600);

  clock.SetPaused(true);
  realMs += 7;
  clock.SetPaused(false);
  CHECK(clock.NowMs() == 10600);
}

TEST_CASE("a switch that went there and back during the test is not a change")
{
  PausedSwitches paused;
  paused.NoteForwarded(30, 0);  // a jet bumper, open
  paused.NoteForwarded(41, 0);  // a drop target, up
  paused.NoteForwarded(50, 1);  // a ball in the eject hole

  // The coil test fires the jet twice, somebody knocks the drop target down
  // and the eject hole kicks its ball out.
  paused.Hold(30, 1);
  paused.Hold(30, 0);
  paused.Hold(30, 1);
  paused.Hold(30, 0);
  paused.Hold(41, 1);
  paused.Hold(50, 0);
  CHECK_FALSE(paused.Empty());

  const auto changes = paused.TakeNetChanges();
  REQUIRE(changes.size() == 2);
  CHECK(changes[0] == std::make_pair(41, uint8_t{1}));
  CHECK(changes[1] == std::make_pair(50, uint8_t{0}));
  CHECK(paused.Empty());
  CHECK(paused.TakeNetChanges().empty());
}

TEST_CASE("a switch the game never heard of counts from the opposite state")
{
  PausedSwitches paused;
  paused.Hold(12, 1);  // closed, first report ever
  paused.Hold(13, 1);
  paused.Hold(13, 0);  // closed and open again
  const auto changes = paused.TakeNetChanges();
  REQUIRE(changes.size() == 1);
  CHECK(changes[0] == std::make_pair(12, uint8_t{1}));
}

TEST_CASE("a paused ROM-less game runs no timer and takes no action")
{
  uint64_t realMs = 1000000;
  PausableClock clock([&realMs] { return realMs; });

  GameConfig config = GameHarness::DefaultConfig();
  config.freePlay = true;
  config.trough.kickRetries = 5;
  std::vector<int> kicks;
  ScriptEngine::MachineIo io;
  io.pulseCoil = [&kicks](int number, uint32_t) { kicks.push_back(number); };
  ScriptEngine engine(ScriptEngine::Options{}, config, io);
  engine.SetClock(clock.Fn());
  NullHost host;
  engine.SetHost(&host);
  std::string error;
  REQUIRE(engine.Start(error));

  auto run = [&](uint64_t ms)
  {
    for (uint64_t elapsed = 0; elapsed < ms; elapsed += 10)
    {
      realMs += 10;
      engine.Update();
    }
  };

  // A ball in the trough, settled; start a game. The ball never leaves, so
  // the trough kick is retried every kickRetryMs of game time.
  engine.SendSwitch(11, 1);
  run(700);
  engine.SendSwitch(1, 1);
  run(20);
  engine.SendSwitch(1, 0);
  run(20);
  REQUIRE(host.gameRunning);
  const size_t kicksAtStart = kicks.size();
  REQUIRE(kicksAtStart >= 1);

  run(500);
  CHECK(kicks.size() == kicksAtStart);

  CHECK(engine.SetPaused(true));
  CHECK(engine.IsPaused());
  clock.SetPaused(true);
  run(10000);  // ten seconds of service test: no retry, nothing
  CHECK(kicks.size() == kicksAtStart);

  clock.SetPaused(false);
  CHECK(engine.SetPaused(false));
  // 520 ms of game time had passed before the pause; the retry is due at 1200.
  run(600);
  CHECK(kicks.size() == kicksAtStart);
  run(200);
  CHECK(kicks.size() == kicksAtStart + 1);
  CHECK(host.gameRunning);
}

TEST_CASE("pulses end on real time while the blinks stand still with the game")
{
  using Clock = std::chrono::steady_clock;
  Clock::time_point real = Clock::time_point{} + std::chrono::hours(1);
  Clock::time_point game = real;
  InterceptorOutputs io;
  io.SetClock([&game] { return game; });
  io.SetPulseClock([&real] { return real; });
  Recorder sink;

  io.StartBlinkLamp(sink, 7, 100, 100);
  io.PulseCoil(sink, 3, 30);  // fired as the game froze, or by the coil test
  sink.out.clear();

  real += std::chrono::milliseconds(500);  // the game is frozen: only real time moves
  io.Service(sink);
  REQUIRE(sink.out.size() == 1);
  CHECK(sink.out[0] == std::make_tuple('C', 3, uint8_t{0}));  // the coil is off again

  sink.out.clear();
  game += std::chrono::milliseconds(100);
  io.Service(sink);
  REQUIRE(sink.out.size() == 1);
  CHECK(sink.out[0] == std::make_tuple('L', 7, uint8_t{0}));  // the blink goes on with the game
}

TEST_CASE("after a service test the lamps show what the game and the rules want again")
{
  InterceptorOutputs io;
  Recorder sink;
  io.ApplyEngineLamp(sink, 1, 1);  // the engine has lamp 1 on
  io.ApplyEngineLamp(sink, 2, 0);
  io.ApplyEngineLamp(sink, 3, 1);
  io.SetLamp(sink, 3, 0);  // a rule keeps lamp 3 off
  io.StartBlinkLamp(sink, 4, 100, 100);
  io.SetCoil(sink, 20, 1);                 // a rule holds a diverter
  io.ApplyEngineCoil(sink, 21, 1, false);  // the engine's coil a rule kept off the board
  sink.out.clear();

  io.Reassert(sink);
  std::vector<std::tuple<char, int, uint8_t>> expected{
      {'L', 1, 1}, {'L', 2, 0}, {'L', 3, 0}, {'L', 4, 1}, {'C', 20, 1}};
  std::sort(sink.out.begin(), sink.out.end());
  std::sort(expected.begin(), expected.end());
  CHECK(sink.out == expected);
}
