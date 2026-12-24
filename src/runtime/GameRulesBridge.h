#pragma once

#include <cstdint>
#include <mutex>

#include "ScriptEngine.h"
#include "SwitchNumbers.h"
#include "game/GameEvent.h"
#include "game/PlayfieldAssist.h"
#include "runtime/InterceptorOutputs.h"

class GameCore;
class LuaRulesEngine;

// What connects the game (GameCore, PlayfieldAssist) to the rules and the
// outputs. Shared by every host: ppuc-pinmame and the VPX plugin call the same
// functions, so a rules author sees the same handlers in the same order on a
// machine and in a simulator.

// The pieces every step below works on. None is owned; any may be absent
// (null), and every step does what it can without it. A host that keeps them
// as globals builds this on each call.
struct RulesParts
{
  LuaRulesEngine* rules = nullptr;
  // Null when the machine has neither tilt warnings nor ball save. Guarded by
  // `assistMutex`, which is held only while the assist itself runs, never while
  // outputs or rules do.
  PlayfieldAssist* assist = nullptr;
  std::mutex* assistMutex = nullptr;
  InterceptorOutputs* outputs = nullptr;
  const InterceptorOutputs::Sink* sink = nullptr;
  // The ROM-less game. Null under PinMAME.
  GameCore* game = nullptr;
};

// A machine's own switches (200 to 239) never reach an engine; from 240 on
// they are the ROM's numbers from 0 down (243 => -3).
inline bool IsEngineSwitch(int number) { return !IsLocalSwitch(number); }

// A switch change through tilt warnings, ball save and the rules, in that
// order. Returns whether the engine may see it: a warning hit, a saved drain
// and a switch the rules suppressed must not reach it at all, under either
// engine. The caller checks the rules for a fatal error afterwards.
bool ProcessSwitchForRules(const RulesParts& parts, int number, uint8_t state);

// The engine reporting ball, player, game and ball-in-play. Ball 0 means no
// game in progress. Ball and player belong to whichever engine reports them;
// nothing else may set them.
void NoteCurrentBall(const RulesParts& parts, uint8_t ball);
void NoteCurrentPlayer(const RulesParts& parts, uint8_t player);
void NoteGameRunning(const RulesParts& parts, bool running);
void NoteBallInPlay(const RulesParts& parts, bool inPlay);

// Translates a GameCore event into the matching `ppuc.on*` handler.
//
// Kept as an explicit table rather than a generated name, because the argument
// list is part of the API and a rules author reads it here.
void DispatchGameEventToRules(LuaRulesEngine& rules, const GameEvent& event);

// Applies whatever tilt warnings and ball save asked for this tick.
//
// The tilt decision reaches the engines differently, and deliberately so:
// PlayfieldAssist already forwarded the bob switch for the hit that tilts, so a
// ROM tilts itself; GameCore does not watch the bob at all and is told directly.
void ServicePlayfieldAssist(const RulesParts& parts);

// How GameCore's coils and lamps reach the machine: through the interceptor,
// so a rule can override a GameCore-driven output the same way it can override
// a PinMAME-driven one. GI, the tilt inhibit and ball search are the host's.
// `parts` is copied; what it points to has to outlive the engine.
ScriptEngine::MachineIo MakeScriptMachineIo(const RulesParts& parts);

// Connects a ROM-less engine and the rules: ppuc.game and ppuc.dmd, the
// start/add-player permission queries, the event table and ppuc.onDmdFrame.
// Must run before the rules scripts load, since ppuc.game and ppuc.dmd are
// registered when the Lua state is built. `rules` may be null: then every
// start is allowed, because having no rules must never make the machine
// unplayable.
void AttachRulesToScriptEngine(ScriptEngine& engine, LuaRulesEngine* rules);
