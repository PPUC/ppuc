#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

// One screen of the service tools, as what it says rather than how it is
// drawn: a heading, rows with values, one of them selected, and two lines of
// help -- or a yes/no question. The tools' logic builds one; ToolsCanvas draws
// it, the same way on the machine's backbox screen (ppuc-pinmame) and in VPX
// over the scoreboard (plugin-ppuc).
//
// Kept apart from the drawing so the logic links without SDL (ppuc_tests),
// and so a page can be handed from the thread that owns the machine's state to
// the thread that paints.
//
// Depends on nothing but the standard library.
namespace tools
{

// The four coin door buttons, and the two a keyboard adds. Every screen can be
// used with the four alone.
enum class Key
{
  Up,
  Down,
  Left,
  Right,
  Enter,
  Escape,
};

struct PageRow
{
  // How a row's value is coloured.
  enum class Tone
  {
    // Bright on the selected row, dim on the others.
    Plain,
    // Somebody changed it from its default.
    Changed,
    // Being changed right now, or something to look at.
    Attention,
  };

  std::string label;
  std::string value;
  Tone tone = Tone::Plain;
};

struct Page
{
  enum class Kind
  {
    List,
    Confirm,
  };

  Kind kind = Kind::List;
  std::string title;
  // The column is at least this wide, for long labels and values.
  float minWidth = 0.0f;

  // List
  std::vector<PageRow> rows;
  int selection = 0;
  // Under the rows: what the selected row is about, then the buttons.
  std::string about;
  std::string keys;

  // Confirm: the question, what happens on yes, and the answer chosen. It
  // starts on No, so the answer a stray ENTER gives is the harmless one.
  std::string question;
  std::string consequence;
  bool yes = false;
};

// A page handed from the thread that owns the tools to the one that paints
// them. Thread safe.
class PageFeed
{
 public:
  void Publish(const Page& page)
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_page = page;
    m_open = true;
    ++m_version;
  }

  void Close()
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_open)
    {
      return;
    }
    m_open = false;
    m_page = {};
    ++m_version;
  }

  // When something changed since `*version`: the page, whether the tools are
  // open at all, and the new version. False when nothing changed.
  bool ReadIfNewer(uint64_t* version, bool* open, Page* page) const
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (*version == m_version)
    {
      return false;
    }
    *version = m_version;
    *open = m_open;
    *page = m_page;
    return true;
  }

  bool IsOpen() const
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_open;
  }

 private:
  mutable std::mutex m_mutex;
  Page m_page;
  bool m_open = false;
  uint64_t m_version = 0;
};

}  // namespace tools
