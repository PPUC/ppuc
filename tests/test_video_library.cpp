// Tests for the kit's library of video mode games (lua/kit/02xx-kit-video-*.lua):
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
  std::ifstream in(std::string(PPUC_LUA_KIT_DIR) + "/" + name);
  REQUIRE_MESSAGE(in.is_open(), "kit file " << name);
  std::stringstream text;
  text << in.rdbuf();
  return text.str();
}

// The library alone, without the rest of the kit: it needs only `kit`.
std::string Library()
{
  return "kit = {}\n" + KitFile("0200-kit-video.lua") + "\n" + KitFile("0210-kit-video-gallery.lua") + "\n" +
         KitFile("0220-kit-video-crossing.lua") + "\n";
}

struct LibraryHarness
{
  explicit LibraryHarness(const std::string& game) : rules(Library() + game)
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
