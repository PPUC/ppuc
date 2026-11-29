#include "runtime/GameRulesBridge.h"

#include <cstdio>
#include <vector>

#include "LuaRulesEngine.h"
#include "game/GameCore.h"

void DispatchGameEventToRules(LuaRulesEngine& rules, const GameEvent& event)
{
  switch (event.type)
  {
    case GameEventType::AttractStart:
      rules.CallGameHandler("onAttractStart");
      break;
    case GameEventType::AttractEnd:
      rules.CallGameHandler("onAttractEnd");
      break;
    case GameEventType::GameStart:
      rules.CallGameHandler("onGameStart", {event.value});
      break;
    case GameEventType::PlayerAdded:
      rules.CallGameHandler("onPlayerAdded", {event.player});
      break;
    case GameEventType::StartRejected:
      rules.CallGameHandler("onStartRejected", {StartRejectReasonName(event.reason)});
      break;
    case GameEventType::BallStart:
      rules.CallGameHandler("onBallStart", {event.player, event.ball});
      break;
    case GameEventType::BallServed:
      rules.CallGameHandler("onBallServed", {event.player, event.ball});
      break;
    case GameEventType::BallServeFailed:
      rules.CallGameHandler("onBallServeFailed", {event.value});
      break;
    case GameEventType::BallStuck:
      rules.CallGameHandler("onBallStuck", {event.player, event.ball});
      break;
    case GameEventType::BallEnd:
      rules.CallGameHandler("onBallEnd", {event.player, event.ball});
      break;
    case GameEventType::BonusCount:
      // Must reach ppuc.game.bonusDone(), or the bonus times out and the game
      // continues anyway. A rules bug does not brick the machine.
      rules.CallGameHandler("onBonusCount", {event.player, event.ball});
      break;
    case GameEventType::ExtraBall:
      rules.CallGameHandler("onExtraBall", {event.player});
      break;
    case GameEventType::Score:
      rules.CallGameHandler("onScore", {event.player, event.value, event.total});
      break;
    case GameEventType::TiltWarning:
      rules.CallGameHandler("onTiltWarning", {event.player, event.value, event.total});
      break;
    case GameEventType::Tilt:
      rules.CallGameHandler("onTilt", {event.player, event.ball});
      break;
    case GameEventType::SlamTilt:
      rules.CallGameHandler("onSlamTilt");
      break;
    case GameEventType::Replay:
      rules.CallGameHandler("onReplay", {event.player, event.value});
      break;
    case GameEventType::Match:
      rules.CallGameHandler("onMatch", {event.value, event.total});
      break;
    case GameEventType::GameEnd:
      rules.CallGameHandler("onGameEnd", {event.player, event.value, event.total});
      break;
    case GameEventType::CreditsChanged:
      rules.CallGameHandler("onCreditsChanged", {event.value});
      break;
  }
}

bool ProcessSwitchForRules(const RulesParts& parts, int number, uint8_t state)
{
  // Tilt warnings and ball save decide first.
  PlayfieldAssist::SwitchDecision assistDecision;
  if (parts.assist != nullptr)
  {
    std::lock_guard<std::mutex> lock(*parts.assistMutex);
    assistDecision = parts.assist->ProcessSwitch(number, state);
  }

  // The rules see every switch, also one the assist holds back.
  LuaRulesEngine::SwitchProcessResult rulesDecision;
  if (parts.rules != nullptr)
  {
    rulesDecision = parts.rules->ProcessSwitchState(number, state);
  }

  return assistDecision.forwardToEngine && rulesDecision.forwardToCpu && IsEngineSwitch(number);
}

void NoteCurrentBall(const RulesParts& parts, uint8_t ball)
{
  if (parts.rules != nullptr)
  {
    parts.rules->SetCurrentBall(ball);
  }
  // Drives the per-ball reset of warnings and the ball-save arming, in both
  // engines: under PinMAME this comes from the NVRAM tracking poll, under
  // GameCore from the ball number it owns.
  if (parts.assist != nullptr)
  {
    std::lock_guard<std::mutex> lock(*parts.assistMutex);
    if (ball == 0)
    {
      parts.assist->OnBallEnd();
    }
    else
    {
      parts.assist->OnBallStart(ball);
    }
  }
}

void NoteCurrentPlayer(const RulesParts& parts, uint8_t player)
{
  if (parts.rules != nullptr)
  {
    parts.rules->SetCurrentPlayer(player);
  }
  if (parts.assist != nullptr)
  {
    std::lock_guard<std::mutex> lock(*parts.assistMutex);
    parts.assist->SetCurrentPlayer(player);
  }
}

void NoteGameRunning(const RulesParts& parts, bool running)
{
  if (parts.rules != nullptr)
  {
    // The ball and the player are not set here. They belong to whichever
    // engine reports them, and forcing them from this side left two writers
    // for one pair of values: the engine's cache could not see what this did,
    // so a game starting with the same player number as the last one looked
    // unchanged and the rules kept the zeros.
    parts.rules->SetAttractMode(!running);
  }
}

void NoteBallInPlay(const RulesParts& parts, bool inPlay)
{
  if (parts.assist != nullptr)
  {
    // Neither feature should act in attract, nor while the engine has the
    // flippers off between balls or after a tilt.
    std::lock_guard<std::mutex> lock(*parts.assistMutex);
    parts.assist->SetPlayActive(inPlay);
  }
}

void ServicePlayfieldAssist(const RulesParts& parts)
{
  if (parts.assist == nullptr)
  {
    return;
  }

  std::vector<PlayfieldAssist::Action> actions;
  std::vector<PlayfieldAssist::Event> events;
  {
    std::lock_guard<std::mutex> lock(*parts.assistMutex);
    parts.assist->Update();
    actions = parts.assist->TakeActions();
    events = parts.assist->TakeEvents();
  }

  for (const PlayfieldAssist::Action& action : actions)
  {
    if (parts.outputs == nullptr || parts.sink == nullptr)
    {
      break;
    }
    switch (action.type)
    {
      case PlayfieldAssist::ActionType::PulseCoil:
        parts.outputs->PulseCoil(*parts.sink, action.number, action.durationMs);
        break;
      case PlayfieldAssist::ActionType::SetLamp:
        parts.outputs->ApplyEngineLamp(*parts.sink, action.number, action.value);
        break;
    }
  }

  for (const PlayfieldAssist::Event& event : events)
  {
    switch (event.type)
    {
      case PlayfieldAssist::EventType::TiltWarning:
        printf("Tilt warning %lld of %lld for player %u\n", static_cast<long long>(event.value),
               static_cast<long long>(event.value + event.total), event.player);
        if (parts.rules != nullptr)
        {
          parts.rules->CallGameHandler("onTiltWarning", {event.player, event.value, event.total});
        }
        break;
      case PlayfieldAssist::EventType::Tilt:
        if (parts.game != nullptr)
        {
          parts.game->Tilt();
        }
        break;
      case PlayfieldAssist::EventType::SlamTilt:
        if (parts.game != nullptr)
        {
          parts.game->SlamTilt();
        }
        break;
      case PlayfieldAssist::EventType::BallSaved:
        printf("Ball saved (%lld this ball)\n", static_cast<long long>(event.value));
        if (parts.rules != nullptr)
        {
          parts.rules->CallGameHandler("onBallSaved", {event.player, event.value});
        }
        break;
      case PlayfieldAssist::EventType::BallSaveArmed:
      case PlayfieldAssist::EventType::BallSaveExpired:
      case PlayfieldAssist::EventType::TiltWarningsAwarded:
        break;
    }
  }
}

ScriptEngine::MachineIo MakeScriptMachineIo(const RulesParts& parts)
{
  ScriptEngine::MachineIo io;
  InterceptorOutputs* outputs = parts.outputs;
  const InterceptorOutputs::Sink* sink = parts.sink;
  if (outputs == nullptr || sink == nullptr)
  {
    return io;
  }
  io.pulseCoil = [outputs, sink](int number, uint32_t durationMs) { outputs->PulseCoil(*sink, number, durationMs); };
  io.setCoil = [outputs, sink](int number, uint8_t state) { outputs->ApplyEngineCoil(*sink, number, state); };
  io.setLamp = [outputs, sink](int number, uint8_t state) { outputs->ApplyEngineLamp(*sink, number, state); };
  return io;
}

void AttachRulesToScriptEngine(ScriptEngine& engine, LuaRulesEngine* rules)
{
  if (rules != nullptr)
  {
    rules->SetGameCore(&engine.Game());
    rules->SetDmdCanvas(&engine.Canvas());
  }

  // The game core asks the script for permission on a start or an add-player.
  // An absent handler allows: credit policy is a rules decision.
  engine.Game().SetAllowCallback([rules](const char* what, int arg) -> bool
                                 { return rules == nullptr || rules->CallQueryHandler(what, {arg}, true); });

  engine.SetEventCallback(
      [rules](const GameEvent& event)
      {
        if (rules != nullptr)
        {
          DispatchGameEventToRules(*rules, event);
        }
      });

  // Rules draw on top of the built-in screen, on ticks that will actually
  // flush, so ppuc.onDmdFrame runs at most ~30 times a second no matter what
  // the author writes.
  engine.SetDmdDrawCallback(
      [rules]()
      {
        if (rules != nullptr)
        {
          rules->CallGameHandler("onDmdFrame");
        }
      });
}
