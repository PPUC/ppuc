#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "scoreboard/ScoreboardModel.h"
#include "tools/ServiceNotice.h"
#include "tools/ToolsPage.h"

// Draws a game's scoreboard into a picture, for a host that shows pictures
// rather than an SDL window: the VPX plugin uploads it as a texture of VPX's
// Backglass window.
//
// The scoreboard is the unchanged scoreboard::Board, drawn by SDL's software
// renderer into a plain SDL_Surface of the layout's size (1920x1080) with no
// window. That is a few milliseconds of CPU per frame, so it runs on a thread
// of its own, and only draws when the feed changed or a callout is moving:
// neither the game's 1 kHz thread nor VPX's frames wait for it.
//
// While PPUC's service tools are open (VpxServiceTools.h), their page is drawn
// over the scoreboard, as ppuc-pinmame draws them over the backbox screen; so
// is the coin door, high power and volume notice (tools/ServiceNotice.h), in
// the scoreboard's language.
//
// The picture is RGBA, 8 bits per channel, sRGB, rows top to bottom with no
// padding: VPX's VPXTEXFMT_sRGBA8.
class ScoreboardPainter
{
 public:
  using LogFn = std::function<void(bool error, const std::string& message)>;

  explicit ScoreboardPainter(LogFn log = {});
  ~ScoreboardPainter();
  ScoreboardPainter(const ScoreboardPainter&) = delete;
  ScoreboardPainter& operator=(const ScoreboardPainter&) = delete;

  // Starts drawing `layout` (pictures and font in `folder`) from `feed`, and
  // the service tools from `tools` when given; both must outlive Stop. A
  // layout that does not load (a missing picture or font) is logged and
  // nothing is drawn.
  void Start(const scoreboard::Layout& layout, const std::string& folder, scoreboard::Feed& feed,
             const tools::PageFeed* tools = nullptr, const tools::ServiceNotice* notice = nullptr);
  void Stop();
  bool IsRunning() const { return m_thread.joinable(); }

  int Width() const { return m_width; }
  int Height() const { return m_height; }

  // Whether the idle picture fills the scene window (the default), or the
  // window is left transparent for videos drawn underneath: PUP's, which the
  // plugin draws first. Thread safe; a change draws a new picture.
  void SetFillWindow(bool fill);

  // The newest picture, when there is one newer than the last call: swapped
  // into `frame` (whose old contents become the painter's next buffer), true.
  // Thread safe.
  bool TakeFrame(std::vector<uint8_t>& frame);
  // A video mode covers the scene window (docs/VIDEO_MODES.md): PUP need not
  // be drawn under it. Thread safe.
  bool VideoActive() const { return m_videoActive.load(std::memory_order_acquire); }

  // Which of VPX's windows asked the plugin to draw, and on which it drew the
  // board, noted by the renderers. The painter says once where the board is
  // shown, or, when it is drawn but nowhere shown after 15 s, why that likely
  // is: on a cabinet another plugin's renderer (PUP's) took the window. Thread
  // safe.
  static constexpr int kBackglass = 1;
  static constexpr int kScoreView = 2;
  void NoteAsked(int window) { m_asked.fetch_or(window, std::memory_order_relaxed); }
  void NoteShown(int window) { m_shown.fetch_or(window, std::memory_order_relaxed); }

 private:
  void ThreadMain(scoreboard::Layout layout, std::string folder, scoreboard::Feed* feed, const tools::PageFeed* tools,
                  const tools::ServiceNotice* notice);
  void Log(bool error, const std::string& message) const;

  LogFn m_log;
  std::thread m_thread;
  std::mutex m_wakeMutex;
  std::condition_variable m_wake;
  bool m_stop = false;
  std::atomic<bool> m_fillWindow{true};
  std::atomic<bool> m_videoActive{false};
  std::atomic<int> m_asked{0};
  std::atomic<int> m_shown{0};

  int m_width = 0;
  int m_height = 0;
  std::mutex m_frameMutex;
  std::vector<uint8_t> m_ready;
  bool m_hasNewFrame = false;
};
