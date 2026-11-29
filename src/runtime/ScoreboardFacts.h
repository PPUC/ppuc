#pragma once

#include "scoreboard/ScoreboardModel.h"

class GameCore;

// What the scoreboard shows, read from the game: players, ball, credits, the
// scores, and the player and ball variables the layout's fields read (the
// feed's SetVars), in the feed's order.
//
// On the thread that owns `game`. The result goes to Feed::Publish, which only
// takes its lock when something differs.
void CollectScoreboardFacts(const GameCore& game, const scoreboard::Feed& feed, scoreboard::Facts* facts);
