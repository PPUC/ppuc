#include "../src/GiString.h"

#include <initializer_list>

#include "doctest.h"

namespace
{
constexpr int kSys11 = 11;
}  // namespace

TEST_CASE("The ROM drives the GI on WPC, Whitestar and SAM only")
{
  CHECK(RomDrivesGi(kGiPlatformWpc));
  CHECK(RomDrivesGi(kGiPlatformWhitestar));
  CHECK(RomDrivesGi(kGiPlatformSam));
  CHECK_FALSE(RomDrivesGi(kSys11));
  CHECK_FALSE(RomDrivesGi(61));  // GTS80, whose string is the tilt relay
  CHECK_FALSE(RomDrivesGi(0));
}

TEST_CASE("WPC's GI levels pass as reported, off included")
{
  GiString gi;
  for (uint8_t level = 0; level <= 8; ++level) CHECK(gi.Level(kGiPlatformWpc, level) == level);
}

TEST_CASE("Whitestar's and SAM's GI is on until the ROM has turned it on, then follows the relay")
{
  for (const int platform : {kGiPlatformWhitestar, kGiPlatformSam})
  {
    CAPTURE(platform);
    GiString gi;
    CHECK(gi.Level(platform, 0) == 8);
    CHECK(gi.Level(platform, 0) == 8);
    CHECK(gi.Level(platform, 9) == 8);  // PinMAME's 9 is full brightness
    CHECK(gi.Level(platform, 0) == 0);
    CHECK(gi.Level(platform, 9) == 8);
  }
}

TEST_CASE("A GI level is announced once, the first one whatever it is")
{
  GiString gi;
  CHECK(gi.Changed(0));
  CHECK_FALSE(gi.Changed(0));
  CHECK(gi.Changed(8));
  CHECK_FALSE(gi.Changed(8));
  CHECK(gi.Changed(0));
}
