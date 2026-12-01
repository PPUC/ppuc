#include "vpxplugin/VpxServiceTools.h"

#include <algorithm>

namespace
{
struct MenuItem
{
  const char* label;
  const char* hint;
};

// The machine's menu has more (the monitor, tests, volume, boards): VPX has
// nothing for those to act on. Adding one is a line here and a case in
// OnKey.
const MenuItem kMenu[] = {
    {"Adjustments", "Settings kept in the game folder's state/"},
};
constexpr int kMenuCount = static_cast<int>(sizeof(kMenu) / sizeof(kMenu[0]));
}  // namespace

VpxServiceTools::VpxServiceTools(Adjustments& adjustments, ChangedFn changed, LogFn log)
    : m_log(std::move(log)),
      m_adjustments(adjustments, std::move(changed), [this](const std::string& message) { Log(false, message); })
{
}

void VpxServiceTools::Log(bool error, const std::string& message) const
{
  if (m_log)
  {
    m_log(error, message);
  }
}

void VpxServiceTools::Configure(const CoinDoorButtons& buttons, int doorClosedSwitch)
{
  m_router.Configure(buttons, doorClosedSwitch);
}

void VpxServiceTools::SetAvailable(bool available)
{
  m_available = available;
  m_router.SetToolsAvailable(available);
  if (!available)
  {
    Close();
  }
}

void VpxServiceTools::Close()
{
  if (m_screen == Screen::None)
  {
    return;
  }
  m_screen = Screen::None;
  m_router.SetToolsOpen(false);
  m_feed.Close();
  Log(false, "Service tools closed");
}

bool VpxServiceTools::OnSwitch(int number, bool closed)
{
  if (m_router.OnSwitch(number, closed ? 1 : 0) != CoinDoorRouter::Route::Tools)
  {
    return false;
  }
  // Only the presses: a release means nothing to a menu, and goes where its
  // press went (CoinDoorRouter), so the game never sees half a press.
  if (closed)
  {
    OnButton(m_router.Buttons().ButtonFor(number));
  }
  return true;
}

void VpxServiceTools::OnButton(int button)
{
  if (m_screen == Screen::None)
  {
    if (button == CoinDoorButtons::Enter && m_available)
    {
      m_screen = Screen::Menu;
      m_menuSelection = 0;
      m_router.SetToolsOpen(true);
      Log(false, "Service tools opened from the coin door");
      Publish();
    }
    return;
  }
  static const tools::Key kKeys[CoinDoorButtons::Count] = {tools::Key::Escape, tools::Key::Down, tools::Key::Up,
                                                           tools::Key::Enter};
  if (button >= 0 && button < CoinDoorButtons::Count)
  {
    OnKey(kKeys[button]);
  }
}

void VpxServiceTools::OnKey(tools::Key key)
{
  if (m_screen == Screen::Adjustments)
  {
    if (m_adjustments.OnKey(key) == tools::AdjustmentsTool::Result::Leave)
    {
      m_screen = Screen::Menu;
    }
    Publish();
    return;
  }

  // The menu.
  switch (key)
  {
    case tools::Key::Escape:
      Close();
      return;
    case tools::Key::Up:
    case tools::Key::Down:
    {
      const int delta = key == tools::Key::Up ? -1 : 1;
      m_menuSelection = (m_menuSelection + delta + kMenuCount) % kMenuCount;
      break;
    }
    case tools::Key::Enter:
      // Entry 0, the only one.
      m_adjustments.Open();
      m_screen = Screen::Adjustments;
      break;
    case tools::Key::Left:
    case tools::Key::Right:
      break;
  }
  Publish();
}

tools::Page VpxServiceTools::MenuPage() const
{
  tools::Page page;
  page.title = "PPUC TOOLS";
  page.selection = std::clamp(m_menuSelection, 0, kMenuCount - 1);
  for (const MenuItem& item : kMenu)
  {
    page.rows.push_back({item.label, "", tools::PageRow::Tone::Plain});
  }
  page.about = kMenu[page.selection].hint;
  page.keys = "up/down move    ENTER selects    ESC closes";
  return page;
}

void VpxServiceTools::Publish()
{
  switch (m_screen)
  {
    case Screen::None:
      m_feed.Close();
      break;
    case Screen::Menu:
      m_feed.Publish(MenuPage());
      break;
    case Screen::Adjustments:
      m_feed.Publish(m_adjustments.BuildPage());
      break;
  }
}
