#pragma once

#include <cstdint>
#include <string>

#include "Adjustments.h"
#include "game/GameConfig.h"
#include "game/PlayfieldAssist.h"

class LuaRulesEngine;

// PPUC's own adjustments: for what PPUC does whatever the game, and only those
// that mean something on this machine. The defaults are what the game folder's
// files say, so a machine nobody adjusted runs exactly as configured.

// What the game folder configured, before any adjustment.
struct MachineBaseConfig
{
  bool playfieldAssist = false;
  TiltAssistConfig tilt;
  BallSaveConfig ballSave;
  bool hasGameConfig = false;  // a ROM-less game: GameCore's configuration
  GameConfig game;
};

// The same, with the operator's adjustments applied.
struct AdjustedMachineConfig
{
  TiltAssistConfig tilt;
  BallSaveConfig ballSave;
  GameConfig game;
  uint32_t switchReportGames = 10;
};

void DefineMachineAdjustments(Adjustments& adjustments, const MachineBaseConfig& base);
AdjustedMachineConfig ApplyMachineAdjustments(const Adjustments& adjustments, const MachineBaseConfig& base);

// Tells the rules an adjustment changed: ppuc.onAdjustmentChanged(name, value),
// with a whole number passed as an integer.
void NotifyAdjustmentChanged(LuaRulesEngine& rules, const std::string& name, const StateValue& value);
