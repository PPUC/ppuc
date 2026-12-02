#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

#include "RulesAction.h"

// Where the engine's and the rules' coil and lamp requests meet before they
// reach the machine.
//
// The engine says what a coil or lamp should be; a rule may take it over for a
// while (a pulse, a hold, a blink). This keeps both: what the engine last
// wanted, so it can be restored when the rule lets go, and what the rule
// currently asks for, which wins in the meantime.
//
// Host-neutral. The machine is reached only through Sink, so the same
// arbitration drives libppuc's boards in ppuc-pinmame and a controller's state
// tables in the VPX plugin.
//
// Thread-safe: every public method takes the lock. Sink methods are called with
// the lock held, so a Sink must not call back in here.
class InterceptorOutputs
{
 public:
  class Sink
  {
   public:
    virtual ~Sink() = default;
    virtual void DriveSolenoid(int number, uint8_t state) const = 0;
    virtual void SetLamp(int number, uint8_t state) const = 0;
  };

  using Clock = std::function<std::chrono::steady_clock::time_point()>;

  // Overrides the clock pulses and blinks are timed against. An empty function
  // restores the steady clock.
  void SetClock(Clock clock);

  // Routes a rules-injected switch into whichever engine is running. Keeps this
  // class free of any engine header.
  std::function<void(int number, uint8_t state)> sendSwitch;
  // ppuc.grantBallSave and ppuc.holdBallSearch: owned by the playfield assist
  // and the ball search, which live in the host.
  std::function<void(uint32_t durationMs)> grantBallSave;
  std::function<void(bool held)> holdBallSearch;

  // `drive` false records what the engine wanted without putting it on the
  // wire: a rule has taken this coil over for the moment. The record still
  // has to be kept, because a pulse expiring later restores the engine's
  // intent and a stale one would restore the wrong thing.
  void ApplyEngineCoil(const Sink& sink, int number, uint8_t state, bool drive = true);
  void ApplyEngineLamp(const Sink& sink, int number, uint8_t state);
  void PulseCoil(const Sink& sink, int number, uint32_t durationMs);
  // A held coil stays on until released, whatever the engine or a pulse ends
  // in the meantime. Releasing ends a running pulse too: the rule said off.
  void SetCoil(const Sink& sink, int number, uint8_t state);
  void StartBlinkLamp(const Sink& sink, int number, uint32_t onMs, uint32_t offMs);
  // A blink that stops returns to the lamp's SetLamp state, if a rule set one,
  // else to the engine's.
  void StopBlinkLamp(const Sink& sink, int number);
  // A lamp a rule set on or off stays so, whatever the engine wants, until
  // the rule sets it again or releases it. Ends a running blink.
  void SetLamp(const Sink& sink, int number, uint8_t state);
  void ReleaseLamp(const Sink& sink, int number);
  // Ends expired pulses and steps blinks. Called once per tick.
  void Service(const Sink& sink);
  void HandleAction(const Sink& sink, const RulesAction& action);

 private:
  struct CoilPulse
  {
    std::chrono::steady_clock::time_point until{};
  };

  struct LampBlink
  {
    uint32_t onMs = 250;
    uint32_t offMs = 250;
    bool outputOn = false;
    std::chrono::steady_clock::time_point nextToggle{};
  };

  std::chrono::steady_clock::time_point Now() const;
  uint8_t EngineCoil(int number) const;
  uint8_t EngineLamp(int number) const;
  // What a lamp shows without a blink: the rule's steady state, else the engine's.
  uint8_t SteadyLamp(int number) const;

  std::unordered_map<int, uint8_t> m_engineCoils;
  std::unordered_map<int, uint8_t> m_engineLamps;
  std::unordered_map<int, CoilPulse> m_coilPulses;
  // Coils a rule holds on (ppuc.setCoil) until it releases them.
  std::unordered_set<int> m_coilHolds;
  std::unordered_map<int, LampBlink> m_lampBlinks;
  // Lamps a rule set steady on or off (ppuc.setLamp) until it releases them.
  std::unordered_map<int, uint8_t> m_lampOverrides;
  Clock m_clock;
  std::mutex m_mutex;
};
