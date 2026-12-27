#include "../src/MadeGameOn.h"
#include "doctest.h"

TEST_CASE("Only a Zaccaria's and a MAC's game-on solenoid is made up")
{
  for (int platform = 0; platform < 256; ++platform)
  {
    CAPTURE(platform);
    CHECK(MakesGameOn(platform) == (platform == kGameOnPlatformZac1 || platform == kGameOnPlatformZac2 ||
                                     platform == kGameOnPlatformMac));
  }
}

TEST_CASE("A Zaccaria 2 has its game-on from a lamp")
{
  MadeGameOn gameOn(kGameOnPlatformZac2);
  CHECK(gameOn.State(0, 0, 1000) == 0);
  CHECK(gameOn.State(1, 0, 1001) == 1);
  CHECK(gameOn.State(255, 0, 1002) == 1);
  CHECK(gameOn.State(0, 0, 1003) == 0);
}

TEST_CASE("A Zaccaria 1 has a game while its game over solenoid is off")
{
  MadeGameOn gameOn(kGameOnPlatformZac1);
  CHECK(gameOn.State(1, 0, 1000) == 0);
  CHECK(gameOn.State(1, 0, 1500) == 0);
  CHECK(gameOn.State(0, 0, 1501) == 1);
  CHECK(gameOn.State(0, 0, 90000) == 1);
  CHECK(gameOn.State(1, 0, 90001) == 0);
  // Armed is armed: the next game starts at once.
  CHECK(gameOn.State(0, 0, 90002) == 1);
}

TEST_CASE("A Zaccaria 1 that boots has no game")
{
  MadeGameOn gameOn(kGameOnPlatformZac1);
  // Nothing written yet, then a RAM test that flashes the solenoid.
  CHECK(gameOn.State(0, 0, 1000) == 0);
  CHECK(gameOn.State(1, 0, 1100) == 0);
  CHECK(gameOn.State(0, 0, 1200) == 0);
  // The flashes do not add up.
  CHECK(gameOn.State(1, 0, 1300) == 0);
  CHECK(gameOn.State(1, 0, 1799) == 0);
  CHECK(gameOn.State(0, 0, 1800) == 0);
}

TEST_CASE("After a reset a Zaccaria 1 has to show game over again")
{
  MadeGameOn gameOn(kGameOnPlatformZac1);
  gameOn.State(1, 0, 1000);
  gameOn.State(1, 0, 2000);
  gameOn.Reset();
  CHECK(gameOn.State(0, 0, 2001) == 0);
}

TEST_CASE("A MAC has a game while both its solenoids are on")
{
  MadeGameOn gameOn(kGameOnPlatformMac);
  CHECK(gameOn.State(0, 0, 1000) == 0);
  CHECK(gameOn.State(1, 0, 1001) == 0);
  CHECK(gameOn.State(0, 1, 1002) == 0);
  CHECK(gameOn.State(1, 1, 1003) == 1);
  CHECK(gameOn.State(1, 0, 1004) == 0);
}
