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

void ServicePlayfieldAssist(PlayfieldAssist& assist, std::mutex& assistMutex, InterceptorOutputs& outputs,
                            const InterceptorOutputs::Sink& sink, LuaRulesEngine* rules, GameCore* game)
{
  std::vector<PlayfieldAssist::Action> actions;
  std::vector<PlayfieldAssist::Event> events;
  {
    std::lock_guard<std::mutex> lock(assistMutex);
    assist.Update();
    actions = assist.TakeActions();
    events = assist.TakeEvents();
  }

  for (const PlayfieldAssist::Action& action : actions)
  {
    switch (action.type)
    {
      case PlayfieldAssist::ActionType::PulseCoil:
        outputs.PulseCoil(sink, action.number, action.durationMs);
        break;
      case PlayfieldAssist::ActionType::SetLamp:
        outputs.ApplyEngineLamp(sink, action.number, action.value);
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
        if (rules != nullptr)
        {
          rules->CallGameHandler("onTiltWarning", {event.player, event.value, event.total});
        }
        break;
      case PlayfieldAssist::EventType::Tilt:
        if (game != nullptr)
        {
          game->Tilt();
        }
        break;
      case PlayfieldAssist::EventType::SlamTilt:
        if (game != nullptr)
        {
          game->SlamTilt();
        }
        break;
      case PlayfieldAssist::EventType::BallSaved:
        printf("Ball saved (%lld this ball)\n", static_cast<long long>(event.value));
        if (rules != nullptr)
        {
          rules->CallGameHandler("onBallSaved", {event.player, event.value});
        }
        break;
      case PlayfieldAssist::EventType::BallSaveArmed:
      case PlayfieldAssist::EventType::BallSaveExpired:
      case PlayfieldAssist::EventType::TiltWarningsAwarded:
        break;
    }
  }
}
