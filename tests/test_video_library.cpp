// Tests for the kit add-on of video mode games (lua/addons/video/02xx-kit-video-*.lua):
// skinned, run in the real rules engine, played with buttons, ending with
// their points.

#include <fstream>
#include <sstream>
#include <string>

#include "RulesFixture.h"
#include "doctest.h"
#include "scoreboard/ScoreboardModel.h"

using ppuc_test::RulesHarness;

namespace
{

std::string KitFile(const char* name)
{
  std::ifstream in(std::string(PPUC_LUA_KIT_DIR) + "/../addons/video/" + name);
  REQUIRE_MESSAGE(in.is_open(), "kit file " << name);
  std::stringstream text;
  text << in.rdbuf();
  return text.str();
}

// The library alone, without the rest of the kit: it needs only `kit`.
std::string Library()
{
  return "kit = {}\n" + KitFile("0200-kit-video.lua") + "\n" + KitFile("0210-kit-video-gallery.lua") + "\n" +
         KitFile("0220-kit-video-crossing.lua") + "\n" + KitFile("0230-kit-video-reaction.lua") + "\n" +
         KitFile("0240-kit-video-memory.lua") + "\n" + KitFile("0250-kit-video-choose.lua") + "\n" +
         KitFile("0260-kit-video-stack.lua") + "\n" + KitFile("0270-kit-video-ride.lua") + "\n" +
         KitFile("0280-kit-video-bricks.lua") + "\n" + KitFile("0290-kit-video-snake.lua") + "\n" +
         KitFile("0300-kit-video-maze.lua") + "\n";
}

struct LibraryHarness
{
  // The games deal their pieces, food and targets with math.random, which Lua
  // seeds afresh for every state: unseeded, a demo plays another game on every
  // run, and now and then one that scores nothing (it failed so on CI). Seeded,
  // each test plays the same game everywhere.
  explicit LibraryHarness(const std::string& game) : rules("math.randomseed(1)\n" + Library() + game)
  {
    rules.engine().SetScoreboardFeed(&feed);
    rules.LoadOrFail();
  }
  void Press(int number)
  {
    rules.engine().ProcessSwitchState(number, 1);
    rules.engine().ProcessSwitchState(number, 0);
  }
  void Run(int ms)
  {
    for (int t = 0; t < ms; t += 10) rules.AdvanceAndUpdate(10);
  }
  scoreboard::Feed feed;
  RulesHarness rules;
};

}  // namespace

TEST_CASE("the library's gallery: a skin, its shots, its points")
{
  LibraryHarness h(R"LUA(
    video.buttons{left = 1, right = 2, launch = 3}
    local play = kit.video.gallery{name = "gallery", seconds = 10, shots = 2,
                                   colors = {wall = "112233"},
                                   images = {sight = "sight.png"}}
    function ppuc.onSwitchChanged(n, s)
      if n == 50 and s == 1 then
        ppuc.speech(tostring(play{onEnd = function(r) ppuc.speech(r.reason .. " " .. r.score) end}))
      end
    end
  )LUA");
  h.Press(50);
  REQUIRE(h.rules.speech == std::vector<std::string>{"true"});
  h.Run(50);
  scoreboard::VideoFrame frame;
  REQUIRE(h.feed.ReadVideoIfNewer(0, &frame));
  CHECK(frame.mode == "gallery");
  CHECK(frame.images == std::vector<std::string>{"sight.png"});
  bool wall = false, sight = false;
  for (const auto& c : frame.commands)
  {
    wall = wall || (c.kind == scoreboard::VideoCommand::Kind::Fill && c.rgba == 0x112233ffu);
    sight = sight || (c.kind == scoreboard::VideoCommand::Kind::Image && c.text == "sight.png");
  }
  CHECK_MESSAGE(wall, "the skin's colour");
  CHECK_MESSAGE(sight, "the skin's picture, the rest shapes");
  h.Press(3);
  h.Press(3);
  h.Press(3);  // empty
  h.Run(1500);
  REQUIRE(h.rules.speech.size() == 2);
  CHECK(h.rules.speech[1].rfind("finished ", 0) == 0);
}

TEST_CASE("the library's gallery: a demo aims and fires by itself")
{
  // One still hat in the middle of one shelf: the demo swings over and hits it.
  LibraryHarness h(R"LUA(
    video.buttons{launch = 3}
    local play = kit.video.gallery{name = "g", seconds = 10, shots = 1, shelves = {175}, perShelf = 1,
      targets = {{kind = "hat", points = 3, chance = 1, speed = {0, 0}, radius = 18, height = 32}}}
    function ppuc.onSwitchChanged(n, s)
      if n == 50 and s == 1 then
        video.start("g", {demo = true, onEnd = function(r) ppuc.speech(r.reason .. " " .. r.score) end})
      end
    end
  )LUA");
  h.Press(50);
  h.Press(3);   // ignored in a demo
  h.Run(11000);
  CHECK(h.rules.speech == std::vector<std::string>{"finished 3"});
}

TEST_CASE("the library's crossing: hops score rows, the far bank more, water costs a life, bandits fall")
{
  SUBCASE("home")
  {
    // No lanes at all: the bottom bank, a bank, the top bank.
    LibraryHarness h(R"LUA(
      video.buttons{launch = 3, lockbar = 4}
      local play = kit.video.crossing{name = "x", road = {}, river = {}, homePoints = 10, bandits = {count = 0}}
      function ppuc.onSwitchChanged(n, s)
        if n == 50 and s == 1 then play{onEnd = function(r) ppuc.speech(r.reason .. " " .. r.score) end} end
        if n == 60 and s == 1 then video.stop() end
      end
    )LUA");
    h.Press(50);
    h.Run(20);
    h.Press(4);   // the lockbar: forward to the middle bank, 1
    h.Press(4);   // the far bank: 1 + 10, and from the bottom again
    h.Press(4);   // a new crossing: 1 again
    h.Press(60);
    h.Run(20);
    CHECK(h.rules.speech == std::vector<std::string>{"stopped 13"});
  }
  SUBCASE("water")
  {
    // One river lane with one log, far away: the runner falls in.
    LibraryHarness h(R"LUA(
      video.buttons{lockbar = 4}
      local play = kit.video.crossing{name = "x", road = {}, lives = 1, bandits = {count = 0},
        river = {{speed = 0, gap = {2000, 2000}, things = {"log"}}}}
      function ppuc.onSwitchChanged(n, s)
        if n == 50 and s == 1 then play{onEnd = function(r) ppuc.speech(r.reason .. " " .. r.score) end} end
      end
    )LUA");
    h.Press(50);
    h.Run(20);
    h.Press(4);   // the bank: 1
    h.Press(4);   // the river, no log: 1, and the only life gone
    h.Run(1500);
    CHECK(h.rules.speech == std::vector<std::string>{"finished 2"});
  }
  SUBCASE("road")
  {
    // One road lane, one thing as wide as the canvas: knocked over.
    LibraryHarness h(R"LUA(
      video.buttons{lockbar = 4}
      local play = kit.video.crossing{name = "x", river = {}, lives = 1, bandits = {count = 0},
        road = {{speed = 0, gap = {2000, 2000}, things = {"wagon"}}},
        things = {wagon = {width = 1200, height = 20, color = "FFFFFF"}}}
      function ppuc.onSwitchChanged(n, s)
        if n == 50 and s == 1 then play{onEnd = function(r) ppuc.speech(r.reason .. " " .. r.score) end} end
      end
    )LUA");
    h.Press(50);
    h.Run(20);
    h.Press(4);   // onto the road: 1, knocked over
    h.Run(1500);
    CHECK(h.rules.speech == std::vector<std::string>{"finished 1"});
  }
  SUBCASE("a demo crosses by itself")
  {
    // No lanes: the bottom bank, a bank, the top bank; 1 + 10 a crossing.
    LibraryHarness h(R"LUA(
      video.buttons{lockbar = 4}
      local play = kit.video.crossing{name = "x", road = {}, river = {}, homePoints = 10, bandits = {count = 0}}
      function ppuc.onSwitchChanged(n, s)
        if n == 50 and s == 1 then
          video.start("x", {demo = true, onEnd = function(r) ppuc.speech(r.reason .. " " .. r.score) end})
        end
        if n == 60 and s == 1 then video.stop() end
      end
    )LUA");
    h.Press(50);
    h.Press(4);   // ignored in a demo
    h.Run(2000);
    h.Press(60);
    h.Run(20);
    REQUIRE(h.rules.speech.size() == 1);
    CHECK(h.rules.speech[0].rfind("stopped ", 0) == 0);
    CHECK(std::stoi(h.rules.speech[0].substr(8)) >= 22);   // two crossings at least
  }
  SUBCASE("bandits")
  {
    // One bandit standing above the runner's start: the trigger shoots it,
    // a step aside misses.
    LibraryHarness h(R"LUA(
      video.buttons{left = 1, launch = 3}
      local play = kit.video.crossing{name = "x", road = {}, river = {},
        bandits = {count = 1, at = {320}, speed = 0, points = 5, back = 2}}
      function ppuc.onSwitchChanged(n, s)
        if n == 50 and s == 1 then play{onEnd = function(r) ppuc.speech(r.reason .. " " .. r.score) end} end
        if n == 60 and s == 1 then video.stop() end
      end
    )LUA");
    h.Press(50);
    h.Run(20);
    h.Press(3);   // a hit: 5
    h.Run(400);
    h.Press(3);   // it is down: nothing
    h.Run(2500);  // back on its feet
    h.Press(1);   // a step to the left
    h.Press(3);   // a miss
    h.Press(60);
    h.Run(20);
    CHECK(h.rules.speech == std::vector<std::string>{"stopped 5"});
  }
}

TEST_CASE("the library's reaction game: the wanted buttons in time score, anything else is a mistake")
{
  // Moves without clips: 15 frames at 10 fps, the cue on frame 5 (0.4 s in),
  // a window of a second. No rest between moves to speak of.
  const std::string skin = R"LUA(
    video.buttons{left = 1, right = 2, launch = 3}
  )LUA";
  const std::string start = R"LUA(
    function ppuc.onSwitchChanged(n, s)
      if n == 50 and s == 1 then play{onEnd = function(r) ppuc.speech(r.reason .. " " .. r.score) end} end
      if n == 60 and s == 1 then video.stop() end
    end
  )LUA";
  SUBCASE("left, then both, then a feint let pass")
  {
    LibraryHarness h(skin + R"LUA(
      play = kit.video.reaction{name = "x", seconds = 30, window = {1, 1}, pause = {0.05, 0.05},
        sequence = {"left", "both", "feint"},
        moves = {{kind = "left", want = {"left"}, points = 1},
                 {kind = "both", want = {"left", "launch"}, points = 3},
                 {kind = "feint", want = {}, points = 2}}}
    )LUA" + start);
    h.Press(50);
    h.Run(600);   // the rest, and into the first move past its cue
    h.Press(1);   // left: 1
    h.Run(1600);  // the clip plays out, the rest, the next move past its cue
    h.Press(3);
    h.Press(1);   // both, in any order: 3
    h.Run(1600);
    h.Run(1200);  // the feint passes untouched: 2
    h.Press(60);
    h.Run(20);
    CHECK(h.rules.speech == std::vector<std::string>{"stopped 6"});
  }
  SUBCASE("a press during a feint")
  {
    LibraryHarness h(skin + R"LUA(
      play = kit.video.reaction{name = "x", seconds = 30, window = {1, 1}, pause = {0.05, 0.05},
        sequence = {"feint"}, moves = {{kind = "feint", want = {}}}, ending = {seconds = 0.5}}
    )LUA" + start);
    h.Press(50);
    h.Run(600);
    h.Press(1);
    h.Run(1000);
    CHECK(h.rules.speech == std::vector<std::string>{"finished 0"});
  }
  SUBCASE("too early, the wrong button, too late; lives")
  {
    LibraryHarness h(skin + R"LUA(
      play = kit.video.reaction{name = "x", seconds = 30, lives = 3, window = {1, 1}, pause = {0.05, 0.05},
        sequence = {"left", "left", "left"}, moves = {{kind = "left", want = {"left"}}}, ending = {seconds = 0.5}}
    )LUA" + start);
    h.Press(50);
    h.Run(200);   // the move started, its cue not yet
    h.Press(1);   // too early: a life
    h.Run(1300);  // a second's rest, the next move past its cue
    h.Press(2);   // the wrong button: a life
    h.Run(1300);
    h.Run(1200);  // nothing in time: the last life
    h.Run(800);
    CHECK(h.rules.speech == std::vector<std::string>{"finished 0"});
  }
  SUBCASE("both buttons: the second may come a little after the moment")
  {
    LibraryHarness h(skin + R"LUA(
      play = kit.video.reaction{name = "x", seconds = 30, window = {1, 1}, between = 0.6, pause = {0.05, 0.05},
        sequence = {"both"}, moves = {{kind = "both", want = {"left", "launch"}, points = 2}}}
    )LUA" + start);
    h.Press(50);
    h.Run(1300);  // the cue at 0.45 s; its moment ends at 1.45 s
    h.Press(1);   // left at 1.35 s: the trigger has until 1.95 s
    h.Run(400);
    h.Press(3);   // at 1.75 s: both
    h.Press(60);
    h.Run(20);
    CHECK(h.rules.speech == std::vector<std::string>{"stopped 2"});
  }
  SUBCASE("a move with `every` comes at the latest after that many others")
  {
    LibraryHarness h(skin + R"LUA(
      play = kit.video.reaction{name = "x", seconds = 30, window = {1, 1}, pause = {0.05, 0.05},
        moves = {{kind = "left", want = {"left"}, chance = 1},
                 {kind = "feint", want = {}, chance = 0, every = 2}}}
    )LUA" + start);
    h.Press(50);
    // left, left, then the feint: answering left on it is a mistake, so
    // play the two lefts and let the third move pass.
    h.Run(600);
    h.Press(1);
    h.Run(1600);
    h.Press(1);
    h.Run(1600);
    h.Run(1200);  // the feint, untouched: 1 + 1 + 1
    h.Press(60);
    h.Run(20);
    CHECK(h.rules.speech == std::vector<std::string>{"stopped 3"});
  }
  SUBCASE("hints: the wanted buttons lit from the cue")
  {
    LibraryHarness h(skin + R"LUA(
      play = kit.video.reaction{name = "x", seconds = 30, window = {1, 1}, pause = {0.05, 0.05}, hints = true,
        colors = {hint = "123456"}, sequence = {"gun"}, moves = {{kind = "gun", want = {"launch"}}}}
    )LUA" + start);
    h.Press(50);
    const auto lit = [&] {
      h.feed.VideoFrameShown();   // the screen asks for the next frame
      h.Run(20);
      scoreboard::VideoFrame frame;
      h.feed.ReadVideoIfNewer(0, &frame);
      for (const auto& c : frame.commands)
        if (c.rgba == 0x123456ffu) return true;
      return false;
    };
    h.Run(200);
    CHECK_MESSAGE(!lit(), "before the cue, nothing lit");
    h.Run(400);
    CHECK_MESSAGE(lit(), "the gun lit");
    h.Press(60);
  }
  SUBCASE("a demo plays by itself: every kind, no mistake, the buttons ignored")
  {
    LibraryHarness h(skin + R"LUA(
      play = kit.video.reaction{name = "x", seconds = 12, window = {1, 1}, pause = {0.05, 0.05}, ending = {seconds = 0.2},
        moves = {{kind = "left", want = {"left"}, chance = 1, points = 1},
                 {kind = "both", want = {"left", "launch"}, chance = 0, points = 10},
                 {kind = "feint", want = {}, chance = 0, points = 100}}}
      function ppuc.onSwitchChanged(n, s)
        if n == 50 and s == 1 then
          video.start("x", {demo = true, onEnd = function(r) ppuc.speech(r.reason .. " " .. r.score) end})
        end
      end
    )LUA");
    h.Press(50);
    h.Run(300);
    h.Press(2);   // a wrong button: ignored in a demo
    h.Run(14000);
    REQUIRE(h.rules.speech.size() == 1);
    // The kinds in turn, though two have no chance; each its points.
    REQUIRE(h.rules.speech[0].rfind("finished ", 0) == 0);
    const int score = std::stoi(h.rules.speech[0].substr(9));
    CHECK_MESSAGE(score % 10 >= 1, "left played: " << score);
    CHECK_MESSAGE(score / 10 % 10 >= 1, "both played: " << score);
    CHECK_MESSAGE(score >= 100, "a feint let pass: " << score);
  }
  SUBCASE("the time ends it, the win")
  {
    LibraryHarness h(skin + R"LUA(
      play = kit.video.reaction{name = "x", seconds = 3, window = {1, 1}, pause = {0.05, 0.05},
        moves = {{kind = "left", want = {"left"}}}, ending = {seconds = 0.5}}
    )LUA" + start);
    h.Press(50);
    h.Run(600);
    h.Press(1);
    h.Run(3500);
    CHECK(h.rules.speech == std::vector<std::string>{"finished 1"});
  }
}

TEST_CASE("the library's memory game: watch, repeat in order, longer rounds, the win")
{
  // Moves without clips: a second each (10 frames at 10 fps).
  const std::string start = R"LUA(
    video.buttons{left = 1, right = 2, launch = 3, lockbar = 4}
    function ppuc.onSwitchChanged(n, s)
      if n == 50 and s == 1 then play{onEnd = function(r) ppuc.speech(r.reason .. " " .. r.score) end} end
      if n == 51 and s == 1 then
        video.start("x", {demo = true, onEnd = function(r) ppuc.speech(r.reason .. " " .. r.score) end})
      end
    end
  )LUA";
  SUBCASE("one kind: two rounds repeated, the win")
  {
    LibraryHarness h(R"LUA(
      play = kit.video.memory{name = "x", rounds = {1, 2}, gap = 0.1, pause = 0.2, replay = false,
                              ending = {seconds = 0.2}, moves = {{kind = "both", want = {"left", "launch"}, points = 2}}}
    )LUA" + start);
    h.Press(50);
    h.Press(1);   // while it shows: ignored
    h.Run(1500);  // the pause, one move shown, the player's turn
    h.Press(3);
    h.Press(1);   // both, any order: 2
    h.Run(2700);  // the next round: two moves shown
    h.Press(1);
    h.Press(3);
    h.Press(3);
    h.Press(1);   // 4 more
    h.Run(800);
    CHECK(h.rules.speech == std::vector<std::string>{"finished 6"});
  }
  SUBCASE("a scene before the second round: no buttons meanwhile, then the round")
  {
    LibraryHarness h(R"LUA(
      play = kit.video.memory{name = "x", rounds = {1, 1}, gap = 0.1, pause = 0.2, replay = false,
                              ending = {seconds = 0.2}, moves = {{kind = "left", want = {"left"}}},
                              images = {scene = {"scene.png", frames = {32, 18}}},
                              interludes = {[2] = {image = "scene", count = 20, fps = 10, scale = 2}}}
    )LUA" + start);
    h.Press(50);
    h.Run(1500);  // the pause, one move shown, the player's turn
    h.Press(1);   // round 1 repeated
    h.Run(500);   // the pause after it: the scene (2 s) begins
    h.Press(2);   // during the scene: ignored, no mistake
    h.Run(1000);
    h.Press(2);
    h.Run(2600);  // the scene over, the round shown, the player's turn
    h.Press(1);
    h.Run(800);
    CHECK(h.rules.speech == std::vector<std::string>{"finished 2"});
  }
  SUBCASE("a wrong button: the round again, then the lives are gone")
  {
    LibraryHarness h(R"LUA(
      play = kit.video.memory{name = "x", rounds = {1}, lives = 2, gap = 0.1, pause = 0.2, replay = false,
                              ending = {seconds = 0.2}, moves = {{kind = "left", want = {"left"}}}}
    )LUA" + start);
    h.Press(50);
    h.Run(1500);
    h.Press(2);   // wrong: a life, shown again
    h.Run(2000);
    h.Press(2);   // wrong again: over
    h.Run(500);
    CHECK(h.rules.speech == std::vector<std::string>{"finished 0"});
  }
  SUBCASE("too slow")
  {
    LibraryHarness h(R"LUA(
      play = kit.video.memory{name = "x", rounds = {1}, answer = 1, gap = 0.1, pause = 0.2,
                              ending = {seconds = 0.2}, moves = {{kind = "left", want = {"left"}}}}
    )LUA" + start);
    h.Press(50);
    h.Run(3000);
    CHECK(h.rules.speech == std::vector<std::string>{"finished 0"});
  }
  SUBCASE("a lost game ends with its scene, as long as the scene")
  {
    LibraryHarness h(R"LUA(
      play = kit.video.memory{name = "x", rounds = {1}, answer = 1, gap = 0.1, pause = 0.2,
                              moves = {{kind = "left", want = {"left"}}},
                              images = {gone = {"gone.png", frames = {32, 18}}},
                              ending = {lose = {image = "gone", count = 30, fps = 10}, loseLine = "-5"}}
    )LUA" + start);
    h.Press(50);
    h.Run(3500);  // too slow, then the scene (3 s) plays
    CHECK(h.rules.speech.empty());
    h.Run(2500);
    CHECK(h.rules.speech == std::vector<std::string>{"finished 0"});
  }
  SUBCASE("a lost game's pause: its scene only after it; every answer marked")
  {
    LibraryHarness h(R"LUA(
      play = kit.video.memory{name = "x", rounds = {2}, answer = 1, gap = 0.1, pause = 0.2, replay = false,
                              moves = {{kind = "left", want = {"left"}}},
                              mark = function(good) ppuc.speech(good and "tick" or "cross") end,
                              images = {gone = {"gone.png", frames = {32, 18}}},
                              ending = {lose = {image = "gone", count = 10, fps = 10}, pause = 1.5}}
    )LUA" + start);
    h.Press(50);
    h.Run(2800);  // the pause, two moves shown, the player's turn
    h.Press(1);   // right
    h.Press(2);   // wrong: lost
    CHECK(h.rules.speech == std::vector<std::string>{"tick", "cross"});
    h.Run(2000);  // the pause (1.5 s), the scene begun (1 s)
    CHECK(h.rules.speech.size() == 2);
    h.Run(800);
    CHECK(h.rules.speech == std::vector<std::string>{"tick", "cross", "finished 1"});
  }
  SUBCASE("a demo plays all rounds by itself")
  {
    LibraryHarness h(R"LUA(
      play = kit.video.memory{name = "x", rounds = {2, 3}, gap = 0.1, pause = 0.2, ending = {seconds = 0.2},
                              moves = {{kind = "left", want = {"left"}}, {kind = "bar", want = {"lockbar"}},
                                       {kind = "both", want = {"right", "launch"}}}}
    )LUA" + start);
    h.Press(51);
    h.Press(2);   // ignored in a demo
    h.Run(30000);
    CHECK(h.rules.speech == std::vector<std::string>{"finished 5"});
  }
}

// A game's mark is decoration: one that fails (a ppuc too old for the
// picture callouts a game's tick and cross are) does not end the game.
TEST_CASE("the library's games: a failing mark is said once, the demo plays on to its end")
{
  const std::string start = R"LUA(
    video.buttons{left = 1, right = 2, launch = 3, lockbar = 4}
    function ppuc.onSwitchChanged(n, s)
      if n == 51 and s == 1 then
        video.start("x", {demo = true, onEnd = function(r) ppuc.speech(r.reason .. " " .. r.score .. " " .. marks) end})
      end
    end
  )LUA";
  const std::string broken = R"LUA(
    marks = 0
    function broken() marks = marks + 1; error("scoreboardCallout: no text") end
  )LUA";
  SUBCASE("reaction: the whole time")
  {
    LibraryHarness h(broken + R"LUA(
      play = kit.video.reaction{name = "x", seconds = 8, window = {1, 1}, pause = {0.05, 0.05},
        ending = {seconds = 0.2}, mark = function(good) broken() end,
        moves = {{kind = "left", want = {"left"}}, {kind = "gun", want = {"launch"}}}}
    )LUA" + start);
    h.Press(51);
    h.Run(6000);
    CHECK_MESSAGE(h.rules.speech.empty(), "still playing after the first answers");
    h.Run(6000);
    REQUIRE(h.rules.speech.size() == 1);
    CHECK_MESSAGE(h.rules.speech[0].rfind("finished ", 0) == 0, h.rules.speech[0]);
    CHECK_MESSAGE(h.rules.speech[0].substr(h.rules.speech[0].size() - 2) == " 1", "tried once: " << h.rules.speech[0]);
    CHECK_MESSAGE(std::stoi(h.rules.speech[0].substr(9)) >= 3, h.rules.speech[0]);
  }
  SUBCASE("memory: all rounds")
  {
    LibraryHarness h(broken + R"LUA(
      play = kit.video.memory{name = "x", rounds = {2, 3}, gap = 0.1, pause = 0.2, ending = {seconds = 0.2},
                              mark = function(good) broken() end,
                              moves = {{kind = "left", want = {"left"}}, {kind = "gun", want = {"launch"}}}}
    )LUA" + start);
    h.Press(51);
    h.Run(30000);
    CHECK(h.rules.speech == std::vector<std::string>{"finished 5 1"});
  }
}

TEST_CASE("the library's games without a button: a move plays without it, or is left out")
{
  const std::string start = R"LUA(
    video.buttons{left = 1, right = 2, launch = 3}   -- no lockbar
    function ppuc.onSwitchChanged(n, s)
      if n == 50 and s == 1 then play{onEnd = function(r) ppuc.speech(r.reason .. " " .. r.score) end} end
      if n == 51 and s == 1 then
        video.start("x", {demo = true, onEnd = function(r) ppuc.speech(r.reason .. " " .. r.score) end})
      end
      if n == 60 and s == 1 then video.stop() end
    end
  )LUA";
  SUBCASE("reaction: the feint wants nothing then")
  {
    LibraryHarness h(R"LUA(
      play = kit.video.reaction{name = "x", seconds = 30, window = {1, 1}, pause = {0.05, 0.05},
        sequence = {"feint"}, moves = {{kind = "feint", want = {"lockbar"}, without = {}, points = 7}}}
    )LUA" + start);
    h.Press(50);
    h.Run(2000);   // let pass: 7
    h.Press(60);
    h.Run(20);
    CHECK(h.rules.speech == std::vector<std::string>{"stopped 7"});
  }
  SUBCASE("reaction: the feint wants the flipper buttons then, when it says so")
  {
    LibraryHarness h(R"LUA(
      play = kit.video.reaction{name = "x", seconds = 30, window = {1, 1}, pause = {0.05, 0.05}, between = 0.6,
        sequence = {"feint"}, moves = {{kind = "feint", want = {"lockbar"}, without = {"left", "right"}, points = 7}}}
    )LUA" + start);
    h.Press(50);
    h.Run(600);   // past the cue
    h.Press(1);
    h.Press(2);   // both flipper buttons: 7
    h.Run(1500);
    h.Press(60);
    h.Run(20);
    CHECK(h.rules.speech == std::vector<std::string>{"stopped 7"});
  }
  SUBCASE("memory: a move wanting only a missing button is left out")
  {
    LibraryHarness h(R"LUA(
      play = kit.video.memory{name = "x", rounds = {4}, gap = 0.1, pause = 0.2, ending = {seconds = 0.2},
        moves = {{kind = "left", want = {"left"}, points = 1},
                 {kind = "bar", want = {"lockbar"}, without = {}, points = 100}}}
    )LUA" + start);
    h.Press(51);   // the demo
    h.Run(20000);
    CHECK(h.rules.speech == std::vector<std::string>{"finished 4"});
  }
}

TEST_CASE("the library's choice: the buttons choose, the game chosen follows, its result is the rule's")
{
  const std::string game = R"LUA(
    video.buttons{left = 1, right = 2, launch = 3, lockbar = 4}
    local quick = kit.video.memory{name = "m", rounds = {1}, gap = 0.1, pause = 0.2, ending = {seconds = 0.2},
                                   moves = {{kind = "left", want = {"left"}, points = 3}}}
    local slow = kit.video.reaction{name = "r", seconds = 3, window = {1, 1}, pause = {0.05, 0.05},
                                    ending = {seconds = 0.2}, moves = {{kind = "left", want = {"left"}}}}
    local play = kit.video.choose{name = "c", seconds = 5,
                                  choices = {{label = "R", play = slow}, {label = "M", play = quick}}}
    function ppuc.onSwitchChanged(n, s)
      if n == 50 and s == 1 then
        play{onEnd = function(r) ppuc.speech(r.mode .. " " .. r.reason .. " " .. r.score .. " " .. tostring(r.won)) end}
      end
    end
    kit.emit = function(event, d)   -- the library alone: no events of the kit
      if event == "video.choose" then ppuc.speech("choose " .. d.name .. " " .. tostring(d.open)) end
    end
  )LUA";
  SUBCASE("the right one, the memory game, won")
  {
    LibraryHarness h(game);
    h.Press(50);
    h.Run(100);
    h.Press(2);   // to the right: M
    h.Press(3);   // taken
    h.Run(1600);  // shown
    h.Press(1);
    h.Run(2000);
    CHECK(h.rules.speech == std::vector<std::string>{"choose c true", "choose c false", "m finished 3 true"});
  }
  SUBCASE("the lockbar takes it too")
  {
    LibraryHarness h(game);
    h.Press(50);
    h.Run(100);
    h.Press(2);   // to the right: M
    h.Press(4);   // the lockbar takes it
    h.Run(1600);  // shown
    h.Press(1);
    h.Run(2000);
    CHECK(h.rules.speech == std::vector<std::string>{"choose c true", "choose c false", "m finished 3 true"});
  }
  SUBCASE("the time takes the default, the reaction game, lost")
  {
    LibraryHarness h(game);
    h.Press(50);
    h.Run(5200);  // the choice's time: R
    h.Run(3000);  // no button in its moment: lost
    CHECK(h.rules.speech == std::vector<std::string>{"choose c true", "choose c false", "r finished 0 false"});
  }
}

TEST_CASE("the library's games: a skin's folder for pictures shared by several modes")
{
  LibraryHarness h(R"LUA(
    video.buttons{left = 1}
    local play = kit.video.memory{name = "m", folder = "shared", moves = {{kind = "left", want = {"left"}}}}
    function ppuc.onSwitchChanged(n, s) if n == 50 and s == 1 then play{} end end
  )LUA");
  h.Press(50);
  h.Run(50);
  scoreboard::VideoFrame frame;
  REQUIRE(h.feed.ReadVideoIfNewer(0, &frame));
  CHECK(frame.mode == "m");
  CHECK(frame.folder == "video/shared/");
}

// The newer games, each played to its end by its demo in the real engine:
// no error, points made, and the frames drawn.
TEST_CASE("the library's arcade games: each one's demo plays it to the end")
{
  struct Game
  {
    const char* name;
    const char* skin;
    int ms;
  };
  const Game games[] = {
      {"stack", "kit.video.stack{name = 'g', seconds = 40, goal = 3}", 43000},
      {"ride", "kit.video.ride{name = 'g', seconds = 20}", 23000},
      {"bricks", "kit.video.bricks{name = 'g', seconds = 40}", 43000},
      {"snake", "kit.video.snake{name = 'g', seconds = 30, goal = 8}", 33000},
      {"maze", "kit.video.maze{name = 'g', seconds = 30}", 33000},
  };
  for (const Game& game : games)
  {
    const std::string name = game.name;
    CAPTURE(name);
    LibraryHarness h(std::string("video.buttons{left = 1, right = 2, launch = 3, lockbar = 4}\n") + game.skin +
                     R"LUA(
      function ppuc.onSwitchChanged(n, s)
        if n == 50 and s == 1 then
          video.start("g", {demo = true, onEnd = function(r) ppuc.speech(r.reason .. " " .. r.score .. " " .. tostring(r.won)) end})
        end
      end
    )LUA");
    h.Press(50);
    int frames = 0;
    for (int t = 0; t < game.ms; t += 100)
    {
      h.feed.VideoFrameShown();
      h.Run(100);
      scoreboard::VideoFrame frame;
      if (h.feed.ReadVideoIfNewer(0, &frame) && !frame.commands.empty()) ++frames;
    }
    REQUIRE(h.rules.speech.size() == 1);
    const std::string said = h.rules.speech[0];
    CAPTURE(said);
    CHECK(said.rfind("finished ", 0) == 0);
    CHECK(std::stoi(h.rules.speech[0].substr(9)) > 0);
    CHECK(frames > 50);
  }
}
