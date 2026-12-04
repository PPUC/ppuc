// Tests for the ppuc.ini path keys a PPUC package made obsolete
// (ObsoleteIniKeys.h): they are named once at start, not read, and not lost
// silently.

#include <string>

#include "ObsoleteIniKeys.h"
#include "doctest.h"

TEST_CASE("the path keys of the old game-folder layouts are obsolete")
{
  for (const char* key :
       {"ConfigFile", "Rom", "Serial", "PinmamePath", "Rules", "MusicFiles", "Translite", "TransliteAttract"})
  {
    CHECK(obsoleteini::IsObsolete("Paths", key));
  }
  CHECK(obsoleteini::IsObsolete("Runtime", "AltSoundFolder"));
  CHECK(obsoleteini::IsObsolete("Runtime", "PUPFolder"));
}

TEST_CASE("settings and installation paths are not obsolete")
{
  CHECK_FALSE(obsoleteini::IsObsolete("Paths", "MusicGapMs"));
  CHECK_FALSE(obsoleteini::IsObsolete("Game", "Rom"));
  CHECK_FALSE(obsoleteini::IsObsolete("Runtime", "Rules"));
  CHECK_FALSE(obsoleteini::IsObsolete("Runtime", "PluginDir"));
  CHECK_FALSE(obsoleteini::IsObsolete("Runtime", "FirmwarePath"));
  CHECK_FALSE(obsoleteini::IsObsolete("Translite", "Width"));
  // Keys are case sensitive, as the rest of ppuc.ini is.
  CHECK_FALSE(obsoleteini::IsObsolete("paths", "Rom"));
}

TEST_CASE("an old ppuc.ini's obsolete keys are reported once, in the order found")
{
  obsoleteini::Collector collector;
  CHECK(collector.Empty());
  CHECK(collector.Report().empty());

  CHECK(collector.Note("Paths", "Rom"));
  CHECK_FALSE(collector.Note("Paths", "MusicGapMs"));
  CHECK(collector.Note("Runtime", "PUPFolder"));
  CHECK(collector.Note("Paths", "Rom"));

  CHECK_FALSE(collector.Empty());
  const std::string report = collector.Report();
  CHECK(report.rfind("ignored: [Paths] Rom, [Runtime] PUPFolder (", 0) == 0);
  CHECK(report.find("MusicGapMs") == std::string::npos);
}
