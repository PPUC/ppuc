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
