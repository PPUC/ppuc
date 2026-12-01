#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <vector>

// The table's custom mechs, as VPinMAME emulates them for core.vbs's
// cvpmMech: a motor (T2's gun, a spinning disc, a moving ramp) the table
// sets up through Controller.Mech(n) and reads back as Controller.GetMech(n)
// (position) and GetMech(-n) (speed). The controller moves it while its
// solenoids are on and opens and closes its switches itself, which the game
// then sees like any other switch. Without this a cvpmMech never moves and
// its switches never change.
//
// The movement follows PinMAME's mech model (src/wpc/mech.h): one update per
// 1/60 s (eight per 1/60 s with MECH_FAST); the speed ramps up to `acc`
// while powered and down when not; `length` is the travel from one end to
// the other in 1/60 s at full speed; circular, stop-at-end or reverse at the
// ends; linear or sinusoidal (non-linear); the position runs 0..steps.
//
// Controller.Mech(i) as core.vbs writes it: 1 sol1, 2 sol2, 3 length,
// 4 steps, 5 type, 6 acc, 7 ret, then per switch k (10, 20, ...) +0 the
// switch, +1 start, +2 end, +3 pulse; Mech(0) = n adds the mech as number n.
class VpxMechs
{
 public:
  // Type bits (core.vbs's vpmMech*, PinMAME's MECH_*)
  static constexpr int kNonLinear = 0x01;
  static constexpr int kStopEnd = 0x02;
  static constexpr int kReverse = 0x04;
  static constexpr int kOneDirSol = 0x10;
  static constexpr int kTwoDirSol = 0x20;
  static constexpr int kTwoStepSol = 0x40;
  static constexpr int kFast = 0x80;
  static constexpr int kLengthSw = 0x100;

  using SolenoidFn = std::function<bool(int number)>;
  using SwitchFn = std::function<void(int number, bool closed)>;

  void Set(int index, int value);
  // Position (number > 0) or speed (number < 0) of mech `number`; -1 for a
  // mech that was never added or not yet moved.
  int Get(int number) const;
  bool Empty() const;
  void Clear();

  // Moves every mech up to `nowMs`, reading its solenoids and setting its
  // switches (only those whose state changed).
  void Update(uint64_t nowMs, const SolenoidFn& solenoid, const SwitchFn& setSwitch);

 private:
  struct Switch
  {
    int number = 0, start = 0, end = 0, pulse = 0;
  };
  struct Mech
  {
    int sol1 = 0, sol2 = 0, solInv = 0;
    int type = 0, length = 1, steps = 1, acc = 1, ret = 1;
    std::vector<Switch> switches;
    int anglePos = 0, pos = -1, speed = 0, last = 0;
    std::map<int, bool> switchState;
    uint64_t counter = 0;
  };
  void Step(Mech& mech, const SolenoidFn& solenoid, const SwitchFn& setSwitch);

  mutable std::mutex m_mutex;
  std::map<int, int> m_pending;  // Controller.Mech(i) values before Mech(0)
  std::map<int, Mech> m_mechs;
  uint64_t m_lastMs = 0;
  bool m_started = false;
  double m_carry = 0.0;  // fast steps (1/480 s) not yet run
};
