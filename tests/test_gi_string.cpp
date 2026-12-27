#include "../src/GiString.h"
#include "doctest.h"

namespace
{
constexpr int kSys11 = 11;
constexpr int kSam = 51;
}  // namespace

TEST_CASE("The ROM drives the GI on WPC and Whitestar only")
{
  CHECK(RomDrivesGi(kGiPlatformWpc));
  CHECK(RomDrivesGi(kGiPlatformWhitestar));
  CHECK_FALSE(RomDrivesGi(kSys11));
  CHECK_FALSE(RomDrivesGi(kSam));
  CHECK_FALSE(RomDrivesGi(0));
}

TEST_CASE("WPC's GI levels pass as reported, off included")
{
  GiString gi;
  for (uint8_t level = 0; level <= 8; ++level) CHECK(gi.Level(kGiPlatformWpc, level) == level);
}

TEST_CASE("Whitestar's GI is on until the ROM has turned it on, then follows the relay")
{
  GiString gi;
  CHECK(gi.Level(kGiPlatformWhitestar, 0) == 8);
  CHECK(gi.Level(kGiPlatformWhitestar, 0) == 8);
  CHECK(gi.Level(kGiPlatformWhitestar, 9) == 8);  // PinMAME's 9 is full brightness
  CHECK(gi.Level(kGiPlatformWhitestar, 0) == 0);
  CHECK(gi.Level(kGiPlatformWhitestar, 9) == 8);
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
