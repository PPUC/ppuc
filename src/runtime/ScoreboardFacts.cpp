#include "runtime/ScoreboardFacts.h"

#include "game/GameCore.h"

void CollectScoreboardFacts(const GameCore& game, const scoreboard::Feed& feed, scoreboard::Facts* facts)
{
  facts->hasGame = true;
  facts->inGame = game.IsInGame();
  facts->players = game.GetPlayerCount();
  facts->current = game.GetCurrentPlayer();
  facts->ball = game.GetCurrentBall();
  facts->credits = game.GetCredits();
  facts->freePlay = game.GetConfig().freePlay;
  for (uint8_t p = 1; p <= 4; ++p)
  {
    facts->scores[p - 1] = p <= facts->players ? game.GetScore(p) : 0;
  }
  const std::vector<std::string>& playerVars = feed.PlayerVarNames();
  const std::vector<std::string>& ballVars = feed.BallVarNames();
  facts->playerVars.resize(playerVars.size());
  facts->ballVars.resize(ballVars.size());
  for (size_t i = 0; i < playerVars.size(); ++i)
  {
    facts->playerVars[i] = facts->players > 0 ? game.GetVar(playerVars[i]) : 0;
  }
  for (size_t i = 0; i < ballVars.size(); ++i)
  {
    facts->ballVars[i] = game.GetBallVar(ballVars[i]);
  }
}
