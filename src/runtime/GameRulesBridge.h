#pragma once

#include <mutex>

#include "game/GameEvent.h"
#include "game/PlayfieldAssist.h"
#include "runtime/InterceptorOutputs.h"

class GameCore;
class LuaRulesEngine;

// What connects the game (GameCore, PlayfieldAssist) to the rules and the
// outputs. Shared by every host: ppuc-pinmame and the VPX plugin call the same
// functions, so a rules author sees the same handlers in the same order on a
// machine and in a simulator.

// Translates a GameCore event into the matching `ppuc.on*` handler.
//
// Kept as an explicit table rather than a generated name, because the argument
// list is part of the API and a rules author reads it here.
void DispatchGameEventToRules(LuaRulesEngine& rules, const GameEvent& event);

// Applies whatever tilt warnings and ball save asked for this tick.
//
// The tilt decision reaches the engines differently, and deliberately so:
// PlayfieldAssist already forwarded the bob switch for the hit that tilts, so a
// ROM tilts itself; GameCore does not watch the bob at all and is told directly
// (`game`, null under PinMAME).
//
// `assistMutex` guards `assist`; it is held only while the assist is updated
// and drained, never while outputs or rules run. `rules` may be null.
void ServicePlayfieldAssist(PlayfieldAssist& assist, std::mutex& assistMutex, InterceptorOutputs& outputs,
                            const InterceptorOutputs::Sink& sink, LuaRulesEngine* rules, GameCore* game);
