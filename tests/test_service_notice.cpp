// Tests for what a ROM-less game reports on its own while the coin door is
// open, while high power is off, and after a volume change with the coin door
// buttons (tools/ServiceNotice.h), its DMD drawing and its tone.

#include <map>
#include <string>

#include "dmd/DmdCanvas.h"
#include "dmd/DmdDefaultScreen.h"
#include "doctest.h"
#include "tools/ServiceNotice.h"
#include "tools/WarningTone.h"

using tools::Notice;
using tools::ServiceNotice;

TEST_CASE("ServiceNotice: nothing until the door opens, then COIN DOOR OPEN blinking with a tone")
{
  ServiceNotice notice;
  notice.SetHasDoorSwitch(true);
  notice.SetToolsAvailable(true);
  CHECK(notice.At(1000).kind == Notice::Kind::None);
  CHECK_FALSE(notice.TakeTone(1000));

  notice.SetDoorOpen(true, 2000);
  const Notice open = notice.At(2000);
  CHECK(open.kind == Notice::Kind::CoinDoor);
  REQUIRE(open.lines.size() == 3);
  CHECK(open.lines[0] == "COIN DOOR OPEN");
  CHECK(open.lines[1] == "HIGH POWER OFF");
  CHECK(open.lines[2] == "PRESS ENTER FOR PPUC TOOLS");
  REQUIRE(open.dmdLines.size() == 3);
  for (const std::string& line : open.dmdLines)
  {
    CHECK(line.size() <= 21);  // a 128x32 DMD's line
  }
  CHECK(open.lit);
  CHECK_FALSE(notice.At(2000 + ServiceNotice::kBlinkMs).lit);
  CHECK(notice.At(2000 + 2 * ServiceNotice::kBlinkMs).lit);

  // One tone on opening; in attract no more.
  CHECK(notice.TakeTone(2000));
  CHECK_FALSE(notice.TakeTone(2001));
  CHECK_FALSE(notice.TakeTone(2000 + 3 * ServiceNotice::kToneRepeatMs));

  notice.SetDoorOpen(false, 9000);
  CHECK(notice.At(9000).kind == Notice::Kind::None);
}

TEST_CASE("ServiceNotice: during a game the tone repeats while the door is open")
{
  ServiceNotice notice;
  notice.SetHasDoorSwitch(true);
  notice.SetGame(true, true, 0);
  notice.SetDoorOpen(true, 1000);
  CHECK(notice.TakeTone(1000));
  CHECK_FALSE(notice.TakeTone(1000 + ServiceNotice::kToneRepeatMs - 1));
  CHECK(notice.TakeTone(1000 + ServiceNotice::kToneRepeatMs));
  // Not while the tools are open: they cover the notice, and whoever opened
  // them knows the door is open.
  notice.SetToolsOpen(true);
  CHECK(notice.At(30000).kind == Notice::Kind::None);
  CHECK_FALSE(notice.TakeTone(30000));
}

TEST_CASE("ServiceNotice: without a screen for the tools the hint is left out; without a door switch nothing shows")
{
  ServiceNotice notice;
  notice.SetHasDoorSwitch(true);
  notice.SetDoorOpen(true, 0);
  CHECK(notice.At(0).lines.size() == 2);

  ServiceNotice noDoor;
  noDoor.SetDoorOpen(true, 0);
  CHECK(noDoor.At(0).kind == Notice::Kind::None);
  CHECK_FALSE(noDoor.TakeTone(0));
}

TEST_CASE("ServiceNotice: HIGH POWER OFF in a game whose game-on circuit is off")
{
  ServiceNotice notice;
  notice.SetHasDoorSwitch(true);
  notice.SetGame(false, false, 0);  // attract: high power is off, and that is fine
  CHECK(notice.At(0).kind == Notice::Kind::None);
  notice.SetGame(true, true, 100);
  CHECK(notice.At(100).kind == Notice::Kind::None);
  notice.SetGame(true, false, 200);
  const Notice off = notice.At(200);
  CHECK(off.kind == Notice::Kind::HighPower);
  REQUIRE(off.lines.size() == 1);
  CHECK(off.lines[0] == "HIGH POWER OFF");
  CHECK(notice.TakeTone(200));
  // The door open says it all, and more.
  notice.SetDoorOpen(true, 300);
  CHECK(notice.At(300).kind == Notice::Kind::CoinDoor);
}

TEST_CASE("ServiceNotice: the volume shows for a moment, over the door")
{
  ServiceNotice notice;
  notice.SetHasDoorSwitch(true);
  notice.SetDoorOpen(true, 0);
  notice.ShowVolume(55, 1000);
  Notice volume = notice.At(1000);
  CHECK(volume.kind == Notice::Kind::Volume);
  REQUIRE(volume.lines.size() == 2);
  CHECK(volume.lines[0] == "VOLUME");
  CHECK(volume.lines[1] == "55");
  CHECK(notice.At(1000 + ServiceNotice::kVolumeMs).kind == Notice::Kind::CoinDoor);

  notice.ShowVolumeStep(-1, 5000);
  volume = notice.At(5000);
  CHECK(volume.lines[1] == "-");
  notice.ShowVolume(130, 6000);
  CHECK(notice.At(6000).lines[1] == "100");
}

TEST_CASE("ServiceNotice: German and Italian, a layout's own words first, and the DMD's ASCII")
{
  CHECK(ServiceNotice::Translate("COIN DOOR OPEN", "de") == "MÜNZTÜR OFFEN");
  CHECK(ServiceNotice::Translate("HIGH POWER OFF", "it") == "ALTA TENSIONE OFF");
  CHECK(ServiceNotice::Translate("COIN DOOR OPEN", "en") == "COIN DOOR OPEN");
  CHECK(ServiceNotice::Translate("COIN DOOR OPEN", "") == "COIN DOOR OPEN");
  CHECK(ServiceNotice::Translate("55", "de") == "55");
  const std::map<std::string, std::string> layout{{"COIN DOOR OPEN", "TÜR AUF"}};
  CHECK(ServiceNotice::Translate("COIN DOOR OPEN", "de", &layout) == "TÜR AUF");
  CHECK(ServiceNotice::Translate("HIGH POWER OFF", "de", &layout) == "HOCHSPANNUNG AUS");

  CHECK(ServiceNotice::ForDmd("MÜNZTÜR OFFEN") == "MUENZTUER OFFEN");
  CHECK(ServiceNotice::ForDmd("Lautstärke") == "LAUTSTAERKE");
  CHECK(ServiceNotice::ForDmd("PERCHÈ") == "PERCHE");
  // Every short line fits the DMD in every language.
  for (const char* language : {"en", "de", "it"})
  {
    for (const char* line : {"COIN DOOR OPEN", "HIGH POWER OFF", "ENTER: PPUC TOOLS", "VOLUME"})
    {
      const std::string shown = ServiceNotice::ForDmd(ServiceNotice::Translate(line, language));
      CHECK_MESSAGE(DmdCanvas::TextWidth(shown) <= 128, shown);
    }
  }
}

namespace
{
int LitPixels(const DmdCanvas& canvas, int y0, int y1)
{
  int lit = 0;
  for (int y = y0; y < y1; ++y)
  {
    for (int x = 0; x < canvas.Width(); ++x)
    {
      lit += canvas.GetPixel(x, y) != 0 ? 1 : 0;
    }
  }
  return lit;
}
}  // namespace

TEST_CASE("DmdDefaultScreen::DrawNotice: replaces the screen, and the headline blinks")
{
  ServiceNotice notice;
  notice.SetHasDoorSwitch(true);
  notice.SetToolsAvailable(true);
  notice.SetDoorOpen(true, 0);

  DmdCanvas canvas(128, 32);
  canvas.Fill(0, 0, 128, 32, 15);  // whatever the game drew
  DmdDefaultScreen::DrawNotice(canvas, notice.At(0), "de");
  CHECK(LitPixels(canvas, 0, 10) > 0);
  CHECK(LitPixels(canvas, 10, 32) > 0);
  CHECK(LitPixels(canvas, 0, 32) < 128 * 32 / 2);  // cleared first

  DmdDefaultScreen::DrawNotice(canvas, notice.At(ServiceNotice::kBlinkMs), "de");
  CHECK(LitPixels(canvas, 0, 10) == 0);  // the headline is dark
  CHECK(LitPixels(canvas, 10, 32) > 0);

  // Nothing to show: the canvas is left alone.
  canvas.Fill(0, 0, 128, 32, 15);
  DmdDefaultScreen::DrawNotice(canvas, Notice(), "");
  CHECK(LitPixels(canvas, 0, 32) == 128 * 32);
}

TEST_CASE("WarningTone: a short tone, and a WAV of it")
{
  const auto pcm = tools::WarningTonePcm(44100);
  CHECK(pcm.size() > 44100 / 5);
  CHECK(pcm.size() < 44100);
  const auto wav = tools::WarningToneWav(44100);
  REQUIRE(wav.size() == 44 + pcm.size() * 2);
  CHECK(std::string(wav.begin(), wav.begin() + 4) == "RIFF");
  CHECK(std::string(wav.begin() + 8, wav.begin() + 12) == "WAVE");
}
