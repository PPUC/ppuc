#pragma once

#include <cstdint>

// What the ROM does with a GI string, from what PinMAME reports.

// libppuc's platform numbering (io-boards' PPUCPlatforms.h), mirrored as in
// CoinDoor.cpp to stay free of a libppuc include; ppuc.cpp checks it.
inline constexpr int kGiPlatformWpc = 1;
inline constexpr int kGiPlatformWhitestar = 50;
inline constexpr int kGiPlatformSam = 51;

// Whether PinMAME's GI is the machine's: five dimmed strings on WPC, one relay
// on Whitestar and SAM (se.c, giaux_w; sam.c, 0x0240002B). Everywhere else
// libppuc keeps string 1 on: on a System 4 or 6 the GI is wired on and the ROM
// knows nothing about it.
inline constexpr bool RomDrivesGi(int platform)
{
  return platform == kGiPlatformWpc || platform == kGiPlatformWhitestar || platform == kGiPlatformSam;
}

class GiString
{
 public:
  // The level, 0 to 8, for what PinMAME reports: 0 to 8 on WPC, 0 or 9 on
  // Whitestar and SAM.
  //
  // Their relay is energized to turn the GI off, so the GI is on until the ROM
  // says otherwise. PinMAME reports 0 before the ROM has written the
  // latch at all, which would leave the playfield dark while the ROM boots. So
  // the string is on until PinMAME has reported it on once.
  uint8_t Level(int platform, uint8_t reported)
  {
    const uint8_t level = reported > 8 ? 8 : reported;
    if (platform == kGiPlatformWpc) return level;
    if (level != 0) m_seenOn = true;
    return m_seenOn ? level : 8;
  }

  // Whether a level is news. The first one always is.
  bool Changed(uint8_t level)
  {
    if (m_announced && level == m_last) return false;
    m_announced = true;
    m_last = level;
    return true;
  }

 private:
  bool m_seenOn = false;
  bool m_announced = false;
  uint8_t m_last = 0;
};
