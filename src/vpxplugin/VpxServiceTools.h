#pragma once

#include <functional>
#include <string>

#include "Adjustments.h"
#include "CoinDoor.h"
#include "tools/AdjustmentsTool.h"
#include "tools/ServiceNotice.h"
#include "tools/ToolsPage.h"

// PPUC's service tools in Visual Pinball X, as on the machine (HANDBOOK.md,
// "The service tools"): with the coin door open, ENTER opens them, and while
// they are up the four coin door buttons drive them and the game never sees
// those. A table sends the buttons as the switches its ROM would see -- on a
// WPC table, keys 7, 8, 9 and 0 are switches 5 to 8 and END opens and closes
// the door (switch 22, closed when the door is) -- so the decision is the
// machine's own CoinDoorRouter.
//
// VPX has no boards to test and no PPUC audio to set, so the menu holds what a
// game folder keeps: the adjustments. With the door open and the tools closed,
// UP and DOWN are the volume -- VPX's own, which the host changes (VolumeFn) --
// and the door, the volume and high power are reported as on the machine
// (Notice(), tools/ServiceNotice.h). The screens are the machine's
// (tools/AdjustmentsTool.h); the pages go to a tools::PageFeed, which the
// scoreboard painter draws over the scoreboard.
//
// Not thread safe: everything on the game thread, which owns the adjustments.
// Only the feed is read from elsewhere.
//
// Depends on nothing but the standard library and the shared tools logic.
class VpxServiceTools
{
 public:
  using LogFn = std::function<void(bool error, const std::string& message)>;
  using ChangedFn = tools::AdjustmentsTool::ChangedFn;
  // UP (+1) or DOWN (-1) with the door open and the tools closed.
  using VolumeFn = std::function<void(int direction)>;

  VpxServiceTools(Adjustments& adjustments, ChangedFn changed, LogFn log = {});
  // Where UP and DOWN go as the volume. Without one they are the game's.
  void SetVolume(VolumeFn volume);

  // Which switches are the buttons and the door. `doorClosedSwitch` 0: no
  // door switch, the door counts as open.
  void Configure(const CoinDoorButtons& buttons, int doorClosedSwitch);
  // Whether there is a screen to draw the tools on: without one ENTER stays
  // the game's. Closing it closes the tools.
  void SetAvailable(bool available);

  // Every switch change, before the game sees it, at `nowMs` (steady). True
  // when it was the tools' or the volume's and must not reach the game.
  bool OnSwitch(int number, bool closed, uint64_t nowMs = 0);

  bool IsOpen() const { return m_screen != Screen::None; }
  void Close();

  const tools::PageFeed& Feed() const { return m_feed; }
  tools::PageFeed& Feed() { return m_feed; }

  const CoinDoorRouter& Router() const { return m_router; }
  // What the scoreboard and the DMD report: the door, high power, the volume.
  // Thread safe.
  tools::ServiceNotice& Notice() { return m_notice; }
  const tools::ServiceNotice& Notice() const { return m_notice; }
  // For tests.
  bool InAdjustments() const { return m_screen == Screen::Adjustments; }

 private:
  enum class Screen
  {
    None,
    Menu,
    Adjustments,
  };

  void OnButton(int button);
  void OnKey(tools::Key key);
  tools::Page MenuPage() const;
  void Publish();
  void Log(bool error, const std::string& message) const;

  LogFn m_log;
  CoinDoorRouter m_router;
  tools::ServiceNotice m_notice;
  VolumeFn m_volume;
  tools::AdjustmentsTool m_adjustments;
  tools::PageFeed m_feed;
  Screen m_screen = Screen::None;
  int m_menuSelection = 0;
  bool m_available = false;
};
