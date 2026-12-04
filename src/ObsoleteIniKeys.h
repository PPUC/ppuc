#pragma once

// ppuc.ini keys that only the game-folder layouts before PPUC packages needed.
//
// A game is a PPUC package now: a table folder with the game in ppuc/<game>/,
// whose folders say where everything is -- io-boards.yaml, pinmame/, rules/,
// music/, translite-on.* and translite-off.*, pup/, pinmame/altsound/<rom>/.
// So ppuc no longer reads a path to any of them from ppuc.ini. [Game] Rom names
// the ROM ([Paths] Rom did too) and io-boards.yaml's serialPort the serial port.
//
// ppuc-pinmame names the ones an old ppuc.ini still holds once at start, rather
// than dropping them silently. config-tool-qt strips the same keys from a
// project (model::isObsoleteIniKey); keep the two lists alike.
//
// Standard library only, so ppuc_tests covers it.

#include <string>
#include <vector>

namespace obsoleteini
{

struct Key
{
  const char* section;
  const char* key;
};

inline const std::vector<Key>& Keys()
{
  static const std::vector<Key> keys = {
      {"Paths", "ConfigFile"},
      {"Paths", "Rom"},
      {"Paths", "Serial"},
      {"Paths", "PinmamePath"},
      {"Paths", "Rules"},
      {"Paths", "MusicFiles"},
      {"Paths", "Translite"},
      {"Paths", "TransliteAttract"},
      {"Runtime", "AltSoundFolder"},
      {"Runtime", "PUPFolder"},
  };
  return keys;
}

inline bool IsObsolete(const std::string& section, const std::string& key)
{
  for (const Key& k : Keys())
  {
    if (section == k.section && key == k.key)
    {
      return true;
    }
  }
  return false;
}

// "[Paths] Rom", the way the handbook and the reference ini name a key.
inline std::string Name(const std::string& section, const std::string& key) { return "[" + section + "] " + key; }

// Collects the obsolete keys of one ppuc.ini, each once, in the order found.
class Collector
{
 public:
  // True when section/key is obsolete; then it is noted.
  bool Note(const std::string& section, const std::string& key)
  {
    if (!IsObsolete(section, key))
    {
      return false;
    }
    const std::string name = Name(section, key);
    for (const std::string& seen : names_)
    {
      if (seen == name)
      {
        return true;
      }
    }
    names_.push_back(name);
    return true;
  }

  bool Empty() const { return names_.empty(); }

  // "ignored: [Paths] Rom, [Runtime] PUPFolder (...)", or empty.
  std::string Report() const
  {
    if (names_.empty())
    {
      return std::string();
    }
    std::string text = "ignored: ";
    for (size_t i = 0; i < names_.size(); ++i)
    {
      if (i > 0)
      {
        text += ", ";
      }
      text += names_[i];
    }
    text +=
        " (a PPUC package's folders say where everything is; [Game] Rom names the ROM, io-boards.yaml's serialPort "
        "the serial port)";
    return text;
  }

 private:
  std::vector<std::string> names_;
};

}  // namespace obsoleteini
