#include "../src/GameOnHold.h"
#include "doctest.h"

TEST_CASE("Only the later Playmatic and Inder games hold their game-on solenoid")
{
  CHECK(GameOnHoldMs(kGameOnPlatformPlaymatic2) == kPlaymaticGameOnHoldMs);
  CHECK(GameOnHoldMs(kGameOnPlatformPlaymatic4) == kPlaymaticGameOnHoldMs);
  CHECK(GameOnHoldMs(kGameOnPlatformInder2) == kInderGameOnHoldMs);
  for (int platform = 0; platform < 256; ++platform)
  {
    if (platform == kGameOnPlatformPlaymatic2 || platform == kGameOnPlatformPlaymatic4 ||
        platform == kGameOnPlatformInder2)
      continue;
    CAPTURE(platform);
    CHECK(GameOnHoldMs(platform) == 0);
  }
}

TEST_CASE("Without a hold the solenoid passes as reported")
{
  GameOnHold hold(0);
  CHECK(hold.Filter(0, 1000) == 0);
  CHECK(hold.Filter(1, 1001) == 1);
  CHECK(hold.Filter(0, 1002) == 0);
  CHECK(hold.Filter(0, 1002) == 0);
  CHECK(hold.Filter(1, 1002) == 1);
  CHECK(hold.Filter(0, 1002) == 0);
}

TEST_CASE("Gaps shorter than the hold are bridged, however many follow")
{
  GameOnHold hold(200);
  CHECK(hold.Filter(0, 1000) == 0);
  // On at once, then off for all but one poll in 160.
  for (uint64_t ms = 1001; ms < 6000; ++ms)
  {
    CAPTURE(ms);
    CHECK(hold.Filter((ms - 1001) % 160 == 0 ? 1 : 0, ms) == 1);
  }
}

TEST_CASE("The solenoid goes off once, the hold after it was last on")
{
  GameOnHold hold(200);
  CHECK(hold.Filter(1, 1000) == 1);
  CHECK(hold.Filter(0, 1001) == 1);
  CHECK(hold.Filter(0, 1199) == 1);
  CHECK(hold.Filter(0, 1200) == 0);
  CHECK(hold.Filter(0, 5000) == 0);
  CHECK(hold.Filter(1, 5001) == 1);
}

TEST_CASE("A reset holds nothing over")
{
  GameOnHold hold(200);
  CHECK(hold.Filter(1, 1000) == 1);
  hold.Reset();
  CHECK(hold.Filter(0, 1001) == 0);
}
