#pragma once

#include <cstdint>

enum class RulesActionType
{
  SendSwitchToCpu,
  PulseCoil,
  // Holds a coil on (`state` 1) until the rules release it (`state` 0), for
  // diverters, gates and motors. Overrides the engine like a pulse does;
  // releasing returns the coil to what the engine wants. The board still
  // applies the coil's configured power, hold power and maximum on-time.
  SetCoil,
  StartBlinkLamp,
  StopBlinkLamp,
  // Holds a lamp on (`state` 1) or off (`state` 0) over what the engine wants,
  // until the rules set it again or release it (ReleaseLamp). Ends a running
  // blink: a steady state replaces it.
  SetLamp,
  // Hands a lamp back to the engine (ends a SetLamp and a blink).
  ReleaseLamp,
  // Starts or extends a ball save for durationMs. Works under either engine:
  // ball save lives in PlayfieldAssist, in the switch path, not in the engine.
  GrantBallSave,
  // Holds the ball search off, or lets it run again. For the stretch of a
  // multiball start where a ball waits in the shooter lane and another sits in
  // a kickout hole: nothing is lost, the machine is simply waiting for the
  // player, and a search would fire coils under a ball that is exactly where it
  // should be. `state` is 1 to hold it off.
  HoldBallSearch
};

struct RulesAction
{
  RulesActionType type;
  int number = 0;
  uint8_t state = 0;
  uint32_t durationMs = 0;
  uint32_t onMs = 0;
  uint32_t offMs = 0;
};
