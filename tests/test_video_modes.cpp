// Tests for video modes (docs/VIDEO_MODES.md, src/LuaVideoApi.cpp): a mode's
// life from video.start to onEnd, its clock, its frames on the scoreboard feed,
// its buttons taken from the rules, and every way it ends - exactly one onEnd
// each time, and the flippers given back.

#include <string>

#include "GameFixture.h"
#include "RulesFixture.h"
#include "doctest.h"
#include "scoreboard/ScoreboardModel.h"

using ppuc_test::RulesHarness;

namespace
{

// A mode that counts its steps, scores 10 per left button, draws a filled
// rectangle moved by a transform and a text, and ends on the launch button.
// Switch 50 starts it; onEnd says how it ended through ppuc.speech.
const char* kScript = R"LUA(
video.buttons{left = 114, right = 112, launch = 3}
video.define("test", {
  size = {320, 180},
  load = function(state, options) state.score = options.start or 0 end,
  update = function(state, dt)
    if state.fail then error("boom") end
  end,
  button = function(state, name, down)
    if name == "left" and down then state.score = state.score + 10 end
    if name == "right" and down then state.fail = true end
    if name == "launch" and down then video.finish(state.score * 2) end
  end,
  draw = function(state, g)
    g.clear("102030")
    g.push()
    g.translate(10, 20)
    g.fill(0, 0, 50, 40, "FF0000")
    g.pop()
    g.text("SCORE " .. state.score, 160, 8, {size = 20, align = "center", style = "notice"})
  end,
})

function ppuc.onSwitchChanged(number, state)
  if number == 50 and state == 1 then
    local started = video.start("test", {
      seconds = 5,
      start = 5,
      onEnd = function(r)
        ppuc.speech(r.reason .. " " .. r.score)
        if r.score == 999 then error("onEnd fails") end
      end,
    })
    ppuc.speech(started and "started" or "not started")
  end
  if number == 114 then ppuc.speech("rules saw the left button") end
  if number == 60 and state == 1 then video.stop() end
end
)LUA";

struct VideoHarness
{
  VideoHarness() : rules(kScript)
  {
    rules.engine().SetScoreboardFeed(&feed);
    rules.engine().SetLogCallback([this](const std::string& message) { log.push_back(message); });
    rules.LoadOrFail();
  }

  void Press(int number)
  {
    rules.engine().ProcessSwitchState(number, 1);
    rules.engine().ProcessSwitchState(number, 0);
  }

  bool Said(const std::string& text) const
  {
    for (const std::string& s : rules.speech)
      if (s == text) return true;
    return false;
  }

  int CountSaid(const std::string& prefix) const
  {
    int n = 0;
    for (const std::string& s : rules.speech)
      if (s.rfind(prefix, 0) == 0) ++n;
    return n;
  }

  scoreboard::Feed feed;
  RulesHarness rules;
  std::vector<std::string> log;
};

}  // namespace

TEST_CASE("a video mode does not start without a screen")
{
  RulesHarness rules(kScript);
  rules.LoadOrFail();
  rules.engine().ProcessSwitchState(50, 1);
  CHECK(rules.speech == std::vector<std::string>{"not started"});
  CHECK_FALSE(rules.engine().VideoActive());
}

TEST_CASE("a video mode steps at 120 Hz and draws a frame per shown frame")
{
  VideoHarness h;
  h.Press(50);
  REQUIRE(h.Said("started"));
  CHECK(h.rules.engine().VideoActive());

  h.rules.AdvanceAndUpdate(50);
  scoreboard::VideoFrame frame;
  REQUIRE(h.feed.ReadVideoIfNewer(0, &frame));
  CHECK(frame.active);
  CHECK_FALSE(frame.board);
  CHECK(frame.width == 320);
  CHECK(frame.height == 180);
  REQUIRE(frame.commands.size() == 3);
  CHECK(frame.commands[0].kind == scoreboard::VideoCommand::Kind::Clear);
  CHECK(frame.commands[0].rgba == 0x102030ffu);
  CHECK(frame.commands[1].kind == scoreboard::VideoCommand::Kind::Fill);
  CHECK(frame.commands[1].x == 10.0f);  // translated
  CHECK(frame.commands[1].y == 20.0f);
  CHECK(frame.commands[1].rgba == 0xff0000ffu);
  CHECK(frame.commands[2].kind == scoreboard::VideoCommand::Kind::Text);
  CHECK(frame.commands[2].text == "SCORE 5");
  CHECK(frame.commands[2].align == scoreboard::Align::Center);
  CHECK(frame.commands[2].style == "notice");

  // No new frame until the screen showed this one.
  const uint64_t version = frame.version;
  h.rules.AdvanceAndUpdate(20);
  CHECK_FALSE(h.feed.ReadVideoIfNewer(version, &frame));
  h.feed.VideoFrameShown();
  h.rules.AdvanceAndUpdate(20);
  CHECK(h.feed.ReadVideoIfNewer(version, &frame));
}

TEST_CASE("a video mode's buttons are its own, not the rules'")
{
  VideoHarness h;
  h.Press(50);
  h.rules.AdvanceAndUpdate(10);
  const auto result = h.rules.engine().ProcessSwitchState(114, 1);
  CHECK_FALSE(result.forwardToCpu);
  h.rules.engine().ProcessSwitchState(114, 0);
  CHECK_FALSE(h.Said("rules saw the left button"));

  // Launch ends it with its score doubled: 5 + 10, twice.
  h.Press(3);
  h.rules.AdvanceAndUpdate(10);
  CHECK(h.Said("finished 30"));
  CHECK_FALSE(h.rules.engine().VideoActive());
  scoreboard::VideoFrame frame;
  REQUIRE(h.feed.ReadVideoIfNewer(0, &frame));
  CHECK_FALSE(frame.active);

  // Afterwards the button is the rules' again.
  h.rules.engine().ProcessSwitchState(114, 1);
  CHECK(h.Said("rules saw the left button"));
}

TEST_CASE("a video mode ends at its time limit with what it scored")
{
  VideoHarness h;
  h.Press(50);
  h.Press(114);
  for (int i = 0; i < 60; ++i) h.rules.AdvanceAndUpdate(100);
  CHECK(h.Said("timeout 15"));
  CHECK(h.CountSaid("timeout") == 1);
  CHECK_FALSE(h.rules.engine().VideoActive());
}

TEST_CASE("a video mode's error ends it without points, not the rules")
{
  VideoHarness h;
  h.Press(50);
  h.Press(114);
  h.Press(112);  // the mode fails in its next update
  h.rules.AdvanceAndUpdate(20);
  CHECK(h.Said("error 0"));
  CHECK_FALSE(h.rules.engine().HasFatalError());
  REQUIRE_FALSE(h.log.empty());
  CHECK(h.log.back().find("boom") != std::string::npos);
}

TEST_CASE("a tilt ends a video mode without points, a ball end with them")
{
  {
    VideoHarness h;
    h.Press(50);
    h.Press(114);
    h.rules.engine().CallGameHandler("onTilt");
    CHECK(h.Said("tilt 0"));
    CHECK(h.CountSaid("tilt") == 1);
  }
  {
    VideoHarness h;
    h.Press(50);
    h.Press(114);
    h.rules.engine().CallGameHandler("onBallEnd");
    CHECK(h.Said("stopped 15"));
  }
  {
    VideoHarness h;
    h.Press(50);
    h.Press(60);  // a rule stops it
    h.rules.AdvanceAndUpdate(10);
    CHECK(h.Said("stopped 5"));
  }
}

TEST_CASE("only one video mode at a time, and none after the scripts are reloaded")
{
  VideoHarness h;
  h.Press(50);
  h.Press(50);
  CHECK(h.CountSaid("started") == 1);
  CHECK(h.Said("not started"));
  h.rules.LoadOrFail();
  CHECK_FALSE(h.rules.engine().VideoActive());
  scoreboard::VideoFrame frame;
  REQUIRE(h.feed.ReadVideoIfNewer(0, &frame));
  CHECK_FALSE(frame.active);
}

TEST_CASE("g draws only inside a video mode's draw")
{
  RulesHarness rules(R"LUA(
    video.define("leak", {
      load = function(state) end,
      draw = function(state, g) leaked = g end,
    })
    function ppuc.onSwitchChanged(number, state)
      if number == 1 then video.start("leak") end
      if number == 2 then leaked.fill(0, 0, 1, 1) end
    end
  )LUA");
  scoreboard::Feed feed;
  rules.engine().SetScoreboardFeed(&feed);
  rules.LoadOrFail();
  rules.engine().ProcessSwitchState(1, 1);
  rules.AdvanceAndUpdate(10);
  rules.engine().ProcessSwitchState(2, 1);
  REQUIRE(rules.engine().HasFatalError());
  CHECK(rules.engine().GetFatalError().find("inside a video mode's draw") != std::string::npos);
}

TEST_CASE("a video mode holds the flippers with the inhibit switch, apart from a tilt")
{
  GameHarness h;
  h.config().freePlay = true;
  h.Start();
  h.StartGameAndServe();
  h.ClearRecorded();

  h.core().HoldFlippers(true);
  h.Update();
  const GameAction* on = h.LastAction(GameActionType::SetTiltInhibit, 250);
  REQUIRE(on != nullptr);
  CHECK(on->value == 1);

  // A tilt and its end leave the hold as it is.
  h.ClearRecorded();
  h.core().Tilt();
  h.Update();
  CHECK(h.LastAction(GameActionType::SetTiltInhibit, 250) == nullptr);

  h.ClearRecorded();
  h.core().HoldFlippers(false);
  h.Update();
  // Still tilted: the inhibit stays.
  CHECK(h.LastAction(GameActionType::SetTiltInhibit, 250) == nullptr);
}

TEST_CASE("the flippers come back when the hold ends")
{
  GameHarness h;
  h.config().freePlay = true;
  h.Start();
  h.StartGameAndServe();
  h.core().HoldFlippers(true);
  h.Update();
  h.ClearRecorded();
  h.core().HoldFlippers(false);
  h.Update();
  const GameAction* off = h.LastAction(GameActionType::SetTiltInhibit, 250);
  REQUIRE(off != nullptr);
  CHECK(off->value == 0);
}

TEST_CASE("a video mode draws its pictures and plays its sounds")
{
  RulesHarness rules(R"LUA(
    video.define("pics", {
      size = {200, 100},
      images = {"wall.png", {"outlaw.png", frames = {32, 16}}},
      load = function(state) end,
      draw = function(state, g)
        g.image("wall.png", 0, 0)
        g.scale(2)
        g.image("outlaw.png", 10, 20, {frame = 2, anchor = "bottom", scale = 1.5, rotation = 90,
                                         alpha = 0.5, flip = true, tint = "FF0000"})
        g.blend("add")
        g.fill(0, 0, 5, 5, "FFFFFF80")
        g.blend("normal")
        g.circle(1, 1, 1)
      end,
    })
    function ppuc.onSwitchChanged(number, state)
      if number == 1 then video.start("pics") end
      if number == 2 then played = video.sound("shot.mp3") end
      if number == 3 then ppuc.speech(tostring(played)) end
    end
  )LUA");
  scoreboard::Feed feed;
  std::vector<std::string> sounds;
  rules.engine().SetScoreboardFeed(&feed);
  rules.engine().SetSoundCallback([&](const std::string& file) {
    sounds.push_back(file);
    return true;
  });
  rules.LoadOrFail();
  rules.engine().ProcessSwitchState(1, 1);
  rules.AdvanceAndUpdate(10);

  scoreboard::VideoFrame frame;
  REQUIRE(feed.ReadVideoIfNewer(0, &frame));
  CHECK(frame.mode == "pics");
  CHECK(frame.folder == "video/pics/");
  CHECK(frame.images == std::vector<std::string>{"wall.png", "outlaw.png"});
  REQUIRE(frame.commands.size() == 4);
  const auto& wall = frame.commands[0];
  CHECK(wall.kind == scoreboard::VideoCommand::Kind::Image);
  CHECK(wall.text == "wall.png");
  CHECK(wall.frameW == 0);
  CHECK(wall.w == 1.0f);
  const auto& outlaw = frame.commands[1];
  CHECK(outlaw.text == "outlaw.png");
  CHECK(outlaw.x == 20.0f);       // scaled by g.scale(2)
  CHECK(outlaw.w == 3.0f);        // 2 x 1.5
  CHECK(outlaw.frame == 1);       // the second cell
  CHECK(outlaw.frameW == 32);
  CHECK(outlaw.frameH == 16);
  CHECK(outlaw.anchor == scoreboard::VideoCommand::Anchor::Bottom);
  CHECK(outlaw.angle == 90.0f);
  CHECK(outlaw.flip);
  CHECK(outlaw.rgba == 0xff000080u);
  CHECK_FALSE(outlaw.additive);
  CHECK(frame.commands[2].additive);
  CHECK(frame.commands[2].rgba == 0xffffff80u);
  CHECK_FALSE(frame.commands[3].additive);

  rules.engine().ProcessSwitchState(2, 1);
  rules.engine().ProcessSwitchState(3, 1);
  CHECK(sounds == std::vector<std::string>{"scoreboard/video/pics/shot.mp3"});
  CHECK(rules.speech == std::vector<std::string>{"true"});
}

TEST_CASE("tools list the modes, start one and read how it ended")
{
  RulesHarness rules(R"LUA(
    video.define("b", {load = function(state) state.score = 7 end})
    video.define("a", {load = function(state) end})
  )LUA");
  scoreboard::Feed feed;
  rules.engine().SetScoreboardFeed(&feed);
  rules.LoadOrFail();
  CHECK(rules.engine().VideoModeNames() == std::vector<std::string>{"b", "a"});
  CHECK_FALSE(rules.engine().StartVideoMode("nope"));
  rules.engine().SetVideoButtons({{9003, "launch"}});
  REQUIRE(rules.engine().StartVideoMode("b"));
  CHECK(rules.engine().LastVideoResult().empty());
  rules.engine().CallGameHandler("onBallEnd");
  CHECK(rules.engine().LastVideoResult() == "stopped 7");
}

TEST_CASE("tools read why a mode ended by an error")
{
  RulesHarness rules(R"LUA(
    video.define("e", {load = function(state) end,
                       update = function(state, dt) error("broken here", 0) end})
  )LUA");
  scoreboard::Feed feed;
  rules.engine().SetScoreboardFeed(&feed);
  rules.LoadOrFail();
  REQUIRE(rules.engine().StartVideoMode("e"));
  for (int i = 0; i < 5; ++i) rules.AdvanceAndUpdate(20);
  CHECK(rules.engine().LastVideoResult() == "error 0 - broken here");
}
