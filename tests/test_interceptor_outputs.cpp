// Tests for the arbitration between what the engine wants on a coil or lamp and
// what a rule asks for.
//
// The cases worth pinning are the hand-backs: when a rule lets go, the output
// has to return to what the engine wants *now*, not to what it wanted when the
// rule took over, and not to off.

#include <chrono>
#include <cstdint>
#include <tuple>
#include <vector>

#include "doctest.h"
#include "runtime/InterceptorOutputs.h"

namespace
{
using Clock = std::chrono::steady_clock;

struct Recorder final : InterceptorOutputs::Sink
{
  // (kind, number, state); kind 'C' coil, 'L' lamp.
  mutable std::vector<std::tuple<char, int, uint8_t>> out;
  void DriveSolenoid(int number, uint8_t state) const override { out.emplace_back('C', number, state); }
  void SetLamp(int number, uint8_t state) const override { out.emplace_back('L', number, state); }
  std::tuple<char, int, uint8_t> Last() const { return out.back(); }
};

struct Fixture
{
  InterceptorOutputs io;
  Recorder sink;
  Clock::time_point now = Clock::time_point{} + std::chrono::hours(1);

  Fixture()
  {
    io.SetClock([this] { return now; });
  }
  void Advance(uint32_t ms) { now += std::chrono::milliseconds(ms); }
};
}  // namespace

TEST_CASE("an engine coil goes straight through and is normalised to 0/1")
{
  Fixture f;
  f.io.ApplyEngineCoil(f.sink, 5, 200);
  REQUIRE(f.sink.out.size() == 1);
  CHECK(f.sink.Last() == std::make_tuple('C', 5, uint8_t{1}));
  f.io.ApplyEngineCoil(f.sink, 5, 0);
  CHECK(f.sink.Last() == std::make_tuple('C', 5, uint8_t{0}));
}

TEST_CASE("a coil the rules hold back is recorded but not driven")
{
  Fixture f;
  f.io.ApplyEngineCoil(f.sink, 5, 1, false);
  CHECK(f.sink.out.empty());

  // ...and it is what a later release restores.
  f.io.SetCoil(f.sink, 5, 1);
  f.io.SetCoil(f.sink, 5, 0);
  CHECK(f.sink.Last() == std::make_tuple('C', 5, uint8_t{1}));
}

TEST_CASE("a pulse keeps the coil on over the engine and then restores the engine's current wish")
{
  Fixture f;
  f.io.PulseCoil(f.sink, 7, 30);
  CHECK(f.sink.Last() == std::make_tuple('C', 7, uint8_t{1}));

  // The engine switching the coil off during the pulse does not cut it short.
  f.io.ApplyEngineCoil(f.sink, 7, 0);
  CHECK(f.sink.Last() == std::make_tuple('C', 7, uint8_t{1}));

  f.Advance(29);
  const size_t before = f.sink.out.size();
  f.io.Service(f.sink);
  CHECK(f.sink.out.size() == before);

  f.Advance(1);
  f.io.Service(f.sink);
  CHECK(f.sink.Last() == std::make_tuple('C', 7, uint8_t{0}));
}

TEST_CASE("a pulse that ends restores an engine coil that came on meanwhile")
{
  Fixture f;
  f.io.PulseCoil(f.sink, 7, 10);
  f.io.ApplyEngineCoil(f.sink, 7, 1);
  f.Advance(10);
  f.io.Service(f.sink);
  CHECK(f.sink.Last() == std::make_tuple('C', 7, uint8_t{1}));
}

TEST_CASE("a shorter pulse does not shorten a running longer one")
{
  Fixture f;
  f.io.PulseCoil(f.sink, 7, 100);
  f.Advance(10);
  f.io.PulseCoil(f.sink, 7, 10);
  f.Advance(20);
  const size_t before = f.sink.out.size();
  f.io.Service(f.sink);
  CHECK(f.sink.out.size() == before);
  f.Advance(70);
  f.io.Service(f.sink);
  CHECK(f.sink.Last() == std::make_tuple('C', 7, uint8_t{0}));
}

TEST_CASE("a zero-length pulse still lasts one millisecond")
{
  Fixture f;
  f.io.PulseCoil(f.sink, 7, 0);
  f.io.Service(f.sink);
  CHECK(f.sink.Last() == std::make_tuple('C', 7, uint8_t{1}));
  f.Advance(1);
  f.io.Service(f.sink);
  CHECK(f.sink.Last() == std::make_tuple('C', 7, uint8_t{0}));
}

TEST_CASE("a held coil outlasts an expiring pulse, and releasing it ends the pulse too")
{
  Fixture f;
  f.io.SetCoil(f.sink, 9, 1);
  f.io.PulseCoil(f.sink, 9, 10);
  f.Advance(10);
  const size_t before = f.sink.out.size();
  f.io.Service(f.sink);
  CHECK(f.sink.out.size() == before);  // still held

  f.io.PulseCoil(f.sink, 9, 1000);
  f.io.SetCoil(f.sink, 9, 0);
  CHECK(f.sink.Last() == std::make_tuple('C', 9, uint8_t{0}));
  f.Advance(1000);
  const size_t afterRelease = f.sink.out.size();
  f.io.Service(f.sink);
  CHECK(f.sink.out.size() == afterRelease);  // the pulse went with the release
}

TEST_CASE("a blinking lamp ignores the engine and returns to it when stopped")
{
  Fixture f;
  f.io.StartBlinkLamp(f.sink, 33, 100, 50);
  CHECK(f.sink.Last() == std::make_tuple('L', 33, uint8_t{1}));

  f.io.ApplyEngineLamp(f.sink, 33, 1);
  CHECK(f.sink.out.size() == 1);  // recorded, not shown

  f.Advance(100);
  f.io.Service(f.sink);
  CHECK(f.sink.Last() == std::make_tuple('L', 33, uint8_t{0}));
  f.Advance(49);
  f.io.Service(f.sink);
  CHECK(f.sink.Last() == std::make_tuple('L', 33, uint8_t{0}));
  f.Advance(1);
  f.io.Service(f.sink);
  CHECK(f.sink.Last() == std::make_tuple('L', 33, uint8_t{1}));

  f.io.StopBlinkLamp(f.sink, 33);
  CHECK(f.sink.Last() == std::make_tuple('L', 33, uint8_t{1}));
}

TEST_CASE("a lamp a rule set stays so over the engine until released")
{
  Fixture f;
  f.io.ApplyEngineLamp(f.sink, 40, 0);
  f.io.SetLamp(f.sink, 40, 1);
  CHECK(f.sink.Last() == std::make_tuple('L', 40, uint8_t{1}));

  const size_t held = f.sink.out.size();
  f.io.ApplyEngineLamp(f.sink, 40, 0);
  f.io.ApplyEngineLamp(f.sink, 40, 1);
  CHECK(f.sink.out.size() == held);  // recorded, not shown

  f.io.SetLamp(f.sink, 40, 0);
  CHECK(f.sink.Last() == std::make_tuple('L', 40, uint8_t{0}));

  f.io.ReleaseLamp(f.sink, 40);
  CHECK(f.sink.Last() == std::make_tuple('L', 40, uint8_t{1}));  // the engine's last
}

TEST_CASE("setting a lamp ends its blink; a blink over a set lamp returns to it")
{
  Fixture f;
  f.io.StartBlinkLamp(f.sink, 41, 100, 100);
  f.io.SetLamp(f.sink, 41, 1);
  CHECK(f.sink.Last() == std::make_tuple('L', 41, uint8_t{1}));
  const size_t steady = f.sink.out.size();
  f.Advance(500);
  f.io.Service(f.sink);
  CHECK(f.sink.out.size() == steady);  // no blink left

  f.io.StartBlinkLamp(f.sink, 41, 100, 100);
  f.Advance(100);
  f.io.Service(f.sink);
  CHECK(f.sink.Last() == std::make_tuple('L', 41, uint8_t{0}));
  f.io.StopBlinkLamp(f.sink, 41);
  CHECK(f.sink.Last() == std::make_tuple('L', 41, uint8_t{1}));  // the set state, not the engine's 0
}

TEST_CASE("blink timing defaults to 250 ms and a restart only changes the timing")
{
  Fixture f;
  f.io.StartBlinkLamp(f.sink, 33, 0, 0);
  f.io.StartBlinkLamp(f.sink, 33, 10, 10);  // already blinking: no new 'on'
  CHECK(f.sink.out.size() == 1);
  f.Advance(249);
  f.io.Service(f.sink);
  CHECK(f.sink.out.size() == 1);  // the first phase keeps the time it started with
  f.Advance(1);
  f.io.Service(f.sink);
  CHECK(f.sink.Last() == std::make_tuple('L', 33, uint8_t{0}));
  f.Advance(10);
  f.io.Service(f.sink);
  CHECK(f.sink.Last() == std::make_tuple('L', 33, uint8_t{1}));
}

TEST_CASE("rules actions are routed, and the host-owned ones reach their callbacks")
{
  Fixture f;
  std::vector<std::pair<int, uint8_t>> switches;
  uint32_t ballSave = 0;
  int ballSearchHeld = -1;
  f.io.sendSwitch = [&](int number, uint8_t state) { switches.emplace_back(number, state); };
  f.io.grantBallSave = [&](uint32_t ms) { ballSave = ms; };
  f.io.holdBallSearch = [&](bool held) { ballSearchHeld = held ? 1 : 0; };

  f.io.HandleAction(f.sink, {RulesActionType::SendSwitchToCpu, 23, 1});
  f.io.HandleAction(f.sink, {RulesActionType::PulseCoil, 4, 0, 40});
  f.io.HandleAction(f.sink, {RulesActionType::SetCoil, 8, 1});
  f.io.HandleAction(f.sink, {RulesActionType::StartBlinkLamp, 51, 0, 0, 100, 100});
  f.io.HandleAction(f.sink, {RulesActionType::StopBlinkLamp, 51});
  f.io.HandleAction(f.sink, {RulesActionType::SetLamp, 52, 1});
  f.io.HandleAction(f.sink, {RulesActionType::ReleaseLamp, 52});
  f.io.HandleAction(f.sink, {RulesActionType::GrantBallSave, 0, 0, 5000});
  f.io.HandleAction(f.sink, {RulesActionType::HoldBallSearch, 0, 1});

  REQUIRE(switches.size() == 1);
  CHECK(switches[0] == std::make_pair(23, uint8_t{1}));
  CHECK(ballSave == 5000);
  CHECK(ballSearchHeld == 1);
  REQUIRE(f.sink.out.size() == 6);
  CHECK(f.sink.out[0] == std::make_tuple('C', 4, uint8_t{1}));
  CHECK(f.sink.out[1] == std::make_tuple('C', 8, uint8_t{1}));
  CHECK(f.sink.out[2] == std::make_tuple('L', 51, uint8_t{1}));
  CHECK(f.sink.out[3] == std::make_tuple('L', 51, uint8_t{0}));
  CHECK(f.sink.out[4] == std::make_tuple('L', 52, uint8_t{1}));
  CHECK(f.sink.out[5] == std::make_tuple('L', 52, uint8_t{0}));
}

TEST_CASE("actions whose host callback is missing are ignored")
{
  Fixture f;
  f.io.HandleAction(f.sink, {RulesActionType::SendSwitchToCpu, 23, 1});
  f.io.HandleAction(f.sink, {RulesActionType::GrantBallSave, 0, 0, 5000});
  f.io.HandleAction(f.sink, {RulesActionType::HoldBallSearch, 0, 1});
  CHECK(f.sink.out.empty());
}

TEST_CASE("an engine lamp's level reaches a host that wants it, and comes back after a rule")
{
  struct Levels final : InterceptorOutputs::Sink
  {
    mutable std::vector<int> out;
    void DriveSolenoid(int, uint8_t) const override {}
    void SetLamp(int, uint8_t state) const override { out.push_back(state != 0 ? 255 : 0); }
    void SetLampLevel(int, uint8_t level) const override { out.push_back(level); }
  } levels;
  InterceptorOutputs io;
  io.ApplyEngineLampLevel(levels, 102, 90);
  io.SetLamp(levels, 102, 1);
  io.ApplyEngineLampLevel(levels, 102, 40);  // the rule has it
  io.ReleaseLamp(levels, 102);
  io.Reassert(levels);
  CHECK(levels.out == std::vector<int>{90, 255, 40, 40});

  // A host without levels sees on and off, and a dim lamp is on.
  Fixture f;
  f.io.ApplyEngineLampLevel(f.sink, 102, 40);
  CHECK(f.sink.Last() == std::make_tuple('L', 102, uint8_t{1}));
}
