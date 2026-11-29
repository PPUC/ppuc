#include "runtime/MachineAdjustments.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "LuaRulesEngine.h"
#include "game/GameConfigYaml.h"

namespace
{
void DefineNumber(Adjustments& adjustments, const char* name, const char* label, const char* about, double defaultValue,
                  double min, double max, const char* unit)
{
  Adjustments::Definition d;
  d.name = name;
  d.label = label;
  d.about = about;
  d.group = "Machine";
  d.kind = Adjustments::Kind::Number;
  d.min = min;
  d.max = max;
  d.step = 1;
  d.unit = unit;
  d.defaultValue = StateValue::Number(std::clamp(defaultValue, min, max));
  std::string error;
  if (!adjustments.Define(d, &error))
  {
    printf("PPUC: %s\n", error.c_str());
  }
}

void DefineFlag(Adjustments& adjustments, const char* name, const char* label, const char* about, bool defaultValue)
{
  Adjustments::Definition d;
  d.name = name;
  d.label = label;
  d.about = about;
  d.group = "Machine";
  d.kind = Adjustments::Kind::Boolean;
  d.defaultValue = StateValue::Boolean(defaultValue);
  std::string error;
  if (!adjustments.Define(d, &error))
  {
    printf("PPUC: %s\n", error.c_str());
  }
}
}  // namespace

bool LoadMachineBaseConfig(const std::string& gameYaml, const std::string& ioBoardsYaml, bool romLess,
                           MachineBaseConfig* base, std::string* error)
{
  *base = MachineBaseConfig{};
  GameDefinition definition;
  if (!LoadGameDefinition(gameYaml, ioBoardsYaml, romLess, &definition, error))
  {
    return false;
  }
  if (!definition.source.empty())
  {
    printf("Game definition: %s\n", definition.source.c_str());
  }
  base->game = definition.game;
  base->hasGameConfig = romLess && base->game.enabled;
  base->tilt = definition.tilt;
  base->ballSave = definition.ballSave;
  // Tilt warnings and ball save work under BOTH engines. Giving an
  // early-electronic ROM features it never had is much of the point.
  base->playfieldAssist = !base->tilt.switches.empty() || !base->tilt.slamSwitches.empty() || base->ballSave.enabled;
  return true;
}

void LogPlayfieldAssist(const TiltAssistConfig& tilt, const BallSaveConfig& ballSave)
{
  if (!tilt.switches.empty())
  {
    printf("Tilt: %zu switch(es), %u warning(s), %u ms swing filter, %u ms blanking after a warning\n",
           tilt.switches.size(), tilt.warnings, tilt.debounceMs, tilt.warningBlankingMs);
  }
  if (ballSave.enabled)
  {
    printf("Ball save: %u ms, starting on %s\n", ballSave.durationMs, BallSaveStartName(ballSave.startOn));
  }
}

void DefineMachineAdjustments(Adjustments& adjustments, const MachineBaseConfig& base)
{
  if (base.playfieldAssist && base.ballSave.enabled)
  {
    DefineNumber(adjustments, "ball_save_seconds", "Ball save",
                 "How long a drained ball is given back. 0 turns it off.",
                 std::round(base.ballSave.durationMs / 1000.0), 0, 30, "s");
  }
  if (base.playfieldAssist && !base.tilt.switches.empty())
  {
    DefineNumber(adjustments, "tilt_warnings", "Tilt warnings", "Hits on the tilt bob allowed before the ball tilts.",
                 base.tilt.warnings, 0, 5, "");
  }
  if (base.hasGameConfig)
  {
    DefineNumber(adjustments, "balls_per_game", "Balls per game", "Takes effect with the next game.",
                 base.game.ballsPerGame, 1, 10, "");
    DefineNumber(adjustments, "max_players", "Players", "Most players one game can have.", base.game.maxPlayers, 1,
                 std::max<int>(1, base.game.maxPlayers), "");
    DefineFlag(adjustments, "free_play", "Free play", "Start without credits.", base.game.freePlay);
    DefineFlag(adjustments, "match", "Match", "The match at the end of a game.", base.game.match.enabled);
  }
  DefineNumber(adjustments, "switch_report_games", "Switch report after",
               "Games a switch may sit still before it is reported. 0 turns the report off.", 10, 0, 50, "games");
}

AdjustedMachineConfig ApplyMachineAdjustments(const Adjustments& adjustments, const MachineBaseConfig& base)
{
  AdjustedMachineConfig out;
  out.tilt = base.tilt;
  out.ballSave = base.ballSave;
  if (adjustments.Has("tilt_warnings"))
  {
    out.tilt.warnings = static_cast<uint8_t>(adjustments.GetNumber("tilt_warnings", out.tilt.warnings));
  }
  if (adjustments.Has("ball_save_seconds"))
  {
    const double seconds = adjustments.GetNumber("ball_save_seconds", out.ballSave.durationMs / 1000.0);
    out.ballSave.enabled = seconds > 0;
    out.ballSave.durationMs = static_cast<uint32_t>(seconds * 1000.0);
  }
  out.switchReportGames = static_cast<uint32_t>(adjustments.GetNumber("switch_report_games", 10));

  out.game = base.game;
  if (base.hasGameConfig)
  {
    out.game.ballsPerGame = static_cast<uint8_t>(adjustments.GetNumber("balls_per_game", out.game.ballsPerGame));
    out.game.maxPlayers = static_cast<uint8_t>(adjustments.GetNumber("max_players", out.game.maxPlayers));
    out.game.freePlay = adjustments.GetBoolean("free_play", out.game.freePlay);
    out.game.match.enabled = adjustments.GetBoolean("match", out.game.match.enabled);
  }
  return out;
}

void NotifyAdjustmentChanged(LuaRulesEngine& rules, const std::string& name, const StateValue& value)
{
  switch (value.type)
  {
    case StateValue::Type::Number:
      if (std::floor(value.number) == value.number)
      {
        rules.CallGameHandler("onAdjustmentChanged", {name, static_cast<long long>(value.number)});
      }
      else
      {
        rules.CallGameHandler("onAdjustmentChanged", {name, value.number});
      }
      break;
    case StateValue::Type::Boolean:
      rules.CallGameHandler("onAdjustmentChanged", {name, value.boolean});
      break;
    case StateValue::Type::String:
      rules.CallGameHandler("onAdjustmentChanged", {name, value.text});
      break;
  }
}
