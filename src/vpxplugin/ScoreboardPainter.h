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

  // Starts drawing `layout` (pictures and font in `folder`) from `feed`, which
  // must outlive Stop. A layout that does not load (a missing picture or font)
  // is logged and nothing is drawn.
  void Start(const scoreboard::Layout& layout, const std::string& folder, scoreboard::Feed& feed);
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

 private:
  void ThreadMain(scoreboard::Layout layout, std::string folder, scoreboard::Feed* feed);
  void Log(bool error, const std::string& message) const;

  LogFn m_log;
  std::thread m_thread;
  std::mutex m_wakeMutex;
  std::condition_variable m_wake;
  bool m_stop = false;
  std::atomic<bool> m_fillWindow{true};

  int m_width = 0;
  int m_height = 0;
  std::mutex m_frameMutex;
  std::vector<uint8_t> m_ready;
  bool m_hasNewFrame = false;
};
