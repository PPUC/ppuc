#include "tools/ServiceNotice.h"

#include <cctype>

namespace tools
{

namespace
{
// The notice's words. A layout's translations: of the same English text come
// first, so a game can say it its own way.
struct Words
{
  const char* english;
  const char* german;
  const char* italian;
};

constexpr Words kWords[] = {
    {"COIN DOOR OPEN", "MÜNZTÜR OFFEN", "SPORTELLO APERTO"},
    {"HIGH POWER OFF", "HOCHSPANNUNG AUS", "ALTA TENSIONE OFF"},
    {"PRESS ENTER FOR PPUC TOOLS", "ENTER ÖFFNET DIE PPUC-TOOLS", "PREMI ENTER PER I PPUC TOOLS"},
    {"ENTER: PPUC TOOLS", "ENTER: PPUC-TOOLS", "ENTER: PPUC TOOLS"},
    {"VOLUME", "LAUTSTÄRKE", "VOLUME"},
};
}  // namespace

void ServiceNotice::SetHasDoorSwitch(bool has)
{
  std::lock_guard<std::mutex> lock(m_mutex);
  m_hasDoorSwitch = has;
}

void ServiceNotice::SetDoorOpen(bool open, uint64_t nowMs)
{
  std::lock_guard<std::mutex> lock(m_mutex);
  if (open == m_doorOpen)
  {
    return;
  }
  m_doorOpen = open;
  m_doorSinceMs = nowMs;
  if (open && m_hasDoorSwitch)
  {
    m_tonePending = true;
  }
}

void ServiceNotice::SetGame(bool inGame, bool gameOn, uint64_t nowMs)
{
  std::lock_guard<std::mutex> lock(m_mutex);
  m_inGame = inGame;
  const bool powerOff = inGame && !gameOn;
  if (powerOff == m_powerOff)
  {
    return;
  }
  m_powerOff = powerOff;
  m_powerSinceMs = nowMs;
  if (powerOff && !(m_hasDoorSwitch && m_doorOpen))
  {
    m_tonePending = true;
  }
}

void ServiceNotice::SetToolsAvailable(bool available)
{
  std::lock_guard<std::mutex> lock(m_mutex);
  m_toolsAvailable = available;
}

void ServiceNotice::SetToolsOpen(bool open)
{
  std::lock_guard<std::mutex> lock(m_mutex);
  m_toolsOpen = open;
  if (open)
  {
    m_volumeUntilMs = 0;
  }
}

void ServiceNotice::ShowVolume(int percent, uint64_t nowMs)
{
  std::lock_guard<std::mutex> lock(m_mutex);
  m_volume = percent < 0 ? 0 : (percent > 100 ? 100 : percent);
  m_volumeStep = 0;
  m_volumeUntilMs = nowMs + kVolumeMs;
}

void ServiceNotice::ShowVolumeStep(int direction, uint64_t nowMs)
{
  std::lock_guard<std::mutex> lock(m_mutex);
  m_volume = -1;
  m_volumeStep = direction < 0 ? -1 : 1;
  m_volumeUntilMs = nowMs + kVolumeMs;
}

bool ServiceNotice::IsDoorOpen() const
{
  std::lock_guard<std::mutex> lock(m_mutex);
  return m_hasDoorSwitch && m_doorOpen;
}

bool ServiceNotice::ActiveLocked() const { return !m_toolsOpen && ((m_hasDoorSwitch && m_doorOpen) || m_powerOff); }

Notice ServiceNotice::At(uint64_t nowMs) const
{
  std::lock_guard<std::mutex> lock(m_mutex);
  Notice notice;
  if (m_toolsOpen)
  {
    return notice;
  }
  if (m_volumeUntilMs != 0 && nowMs < m_volumeUntilMs)
  {
    notice.kind = Notice::Kind::Volume;
    const std::string level = m_volume >= 0 ? std::to_string(m_volume) : std::string(m_volumeStep < 0 ? "-" : "+");
    notice.lines = {"VOLUME", level};
    notice.dmdLines = notice.lines;
    return notice;
  }
  uint64_t sinceMs = 0;
  if (m_hasDoorSwitch && m_doorOpen)
  {
    notice.kind = Notice::Kind::CoinDoor;
    notice.lines = {"COIN DOOR OPEN", "HIGH POWER OFF"};
    notice.dmdLines = notice.lines;
    if (m_toolsAvailable)
    {
      notice.lines.push_back("PRESS ENTER FOR PPUC TOOLS");
      notice.dmdLines.push_back("ENTER: PPUC TOOLS");
    }
    sinceMs = m_doorSinceMs;
  }
  else if (m_powerOff)
  {
    notice.kind = Notice::Kind::HighPower;
    notice.lines = {"HIGH POWER OFF"};
    notice.dmdLines = notice.lines;
    sinceMs = m_powerSinceMs;
  }
  else
  {
    return notice;
  }
  const uint64_t elapsed = nowMs >= sinceMs ? nowMs - sinceMs : 0;
  notice.lit = (elapsed / kBlinkMs) % 2 == 0;
  return notice;
}

bool ServiceNotice::TakeTone(uint64_t nowMs)
{
  std::lock_guard<std::mutex> lock(m_mutex);
  if (!ActiveLocked())
  {
    m_tonePending = false;
    return false;
  }
  if (m_tonePending || (m_inGame && nowMs - m_lastToneMs >= kToneRepeatMs))
  {
    m_tonePending = false;
    m_lastToneMs = nowMs;
    return true;
  }
  return false;
}

std::string ServiceNotice::Translate(const std::string& text, const std::string& language,
                                     const std::map<std::string, std::string>* layoutTexts)
{
  if (layoutTexts != nullptr)
  {
    const auto it = layoutTexts->find(text);
    if (it != layoutTexts->end())
    {
      return it->second;
    }
  }
  const bool german = language == "de";
  const bool italian = language == "it";
  if (!german && !italian)
  {
    return text;
  }
  for (const Words& words : kWords)
  {
    if (text == words.english)
    {
      return german ? words.german : words.italian;
    }
  }
  return text;
}

std::string ServiceNotice::ForDmd(const std::string& text)
{
  // The two-byte UTF-8 letters the notice's languages use.
  struct Fold
  {
    const char* utf8;
    const char* ascii;
  };
  static constexpr Fold kFolds[] = {
      {"\xC3\x84", "AE"}, {"\xC3\x96", "OE"}, {"\xC3\x9C", "UE"}, {"\xC3\xA4", "AE"}, {"\xC3\xB6", "OE"},
      {"\xC3\xBC", "UE"}, {"\xC3\x9F", "SS"}, {"\xC3\x80", "A"},  {"\xC3\xA0", "A"},  {"\xC3\x88", "E"},
      {"\xC3\xA8", "E"},  {"\xC3\x89", "E"},  {"\xC3\xA9", "E"},  {"\xC3\x8C", "I"},  {"\xC3\xAC", "I"},
      {"\xC3\x92", "O"},  {"\xC3\xB2", "O"},  {"\xC3\x99", "U"},  {"\xC3\xB9", "U"},
  };
  std::string out;
  out.reserve(text.size());
  for (size_t i = 0; i < text.size();)
  {
    const unsigned char c = static_cast<unsigned char>(text[i]);
    if (c < 0x80)
    {
      out += static_cast<char>(std::toupper(c));
      ++i;
      continue;
    }
    bool folded = false;
    if (i + 1 < text.size())
    {
      for (const Fold& fold : kFolds)
      {
        if (text[i] == fold.utf8[0] && text[i + 1] == fold.utf8[1])
        {
          out += fold.ascii;
          i += 2;
          folded = true;
          break;
        }
      }
    }
    if (!folded)
    {
      // Anything else the 5x7 font has no glyph for: skip the whole sequence.
      size_t length = (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 1;
      out += '?';
      i += length;
    }
  }
  return out;
}

}  // namespace tools
