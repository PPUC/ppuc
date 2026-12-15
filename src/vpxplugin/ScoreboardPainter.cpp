#include "vpxplugin/ScoreboardPainter.h"

#include <algorithm>
#include <chrono>
#include <cstring>

#include "SDL3/SDL.h"
#include "scoreboard/Scoreboard.h"
#include "tools/ToolsCanvas.h"

namespace
{
uint64_t SteadyMs()
{
  return static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
          .count());
}

// How often the thread looks at the feed. The game publishes every 20 ms; a
// moving callout is drawn at about 60 frames a second.
constexpr auto kFramePeriod = std::chrono::milliseconds(16);
}  // namespace

namespace
{
// How long a drawn board may go unshown before the painter says why.
constexpr uint64_t kUnseenAfterMs = 15'000;

std::string WindowNames(int windows)
{
  std::string names;
  if (windows & ScoreboardPainter::kBackglass) names = "Backglass";
  if (windows & ScoreboardPainter::kScoreView) names += names.empty() ? "ScoreView" : " and ScoreView";
  return names;
}
}  // namespace

ScoreboardPainter::ScoreboardPainter(LogFn log) : m_log(std::move(log)) {}

ScoreboardPainter::~ScoreboardPainter() { Stop(); }

void ScoreboardPainter::Log(bool error, const std::string& message) const
{
  if (m_log)
  {
    m_log(error, message);
  }
}

void ScoreboardPainter::Start(const scoreboard::Layout& layout, const std::string& folder, scoreboard::Feed& feed,
                              const tools::PageFeed* tools, const tools::ServiceNotice* notice)
{
  Stop();
  m_width = layout.width;
  m_height = layout.height;
  {
    std::lock_guard<std::mutex> lock(m_frameMutex);
    m_ready.clear();
    m_hasNewFrame = false;
  }
  {
    std::lock_guard<std::mutex> lock(m_wakeMutex);
    m_stop = false;
  }
  m_asked.store(0, std::memory_order_relaxed);
  m_shown.store(0, std::memory_order_relaxed);
  m_thread = std::thread(&ScoreboardPainter::ThreadMain, this, layout, folder, &feed, tools, notice);
}

void ScoreboardPainter::Stop()
{
  if (!m_thread.joinable())
  {
    return;
  }
  {
    std::lock_guard<std::mutex> lock(m_wakeMutex);
    m_stop = true;
  }
  m_wake.notify_all();
  m_thread.join();
}

void ScoreboardPainter::SetFillWindow(bool fill)
{
  if (m_fillWindow.exchange(fill, std::memory_order_acq_rel) == fill)
  {
    return;
  }
  {
    std::lock_guard<std::mutex> lock(m_wakeMutex);  // not lost between the check and the wait
  }
  m_wake.notify_all();
}

bool ScoreboardPainter::TakeFrame(std::vector<uint8_t>& frame)
{
  std::lock_guard<std::mutex> lock(m_frameMutex);
  if (!m_hasNewFrame)
  {
    return false;
  }
  frame.swap(m_ready);
  m_hasNewFrame = false;
  return true;
}

void ScoreboardPainter::ThreadMain(scoreboard::Layout layout, std::string folder, scoreboard::Feed* feed,
                                   const tools::PageFeed* tools, const tools::ServiceNotice* notice)
{
  const int w = layout.width;
  const int h = layout.height;
  // The board's textures belong to this renderer, and so to this thread.
  SDL_Surface* surface = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32);
  SDL_Renderer* renderer = surface != nullptr ? SDL_CreateSoftwareRenderer(surface) : nullptr;
  if (renderer == nullptr)
  {
    Log(true, std::string("Scoreboard not shown: no software renderer: ") + SDL_GetError());
    if (surface != nullptr)
    {
      SDL_DestroySurface(surface);
    }
    return;
  }

  {
    scoreboard::Board board;
    board.SetWarn([this](const std::string& message) { Log(true, message); });
    std::string error;
    if (!board.Load(layout, folder, renderer, &error))
    {
      Log(true, "Scoreboard not shown: " + error);
    }
    else
    {
      scoreboard::Snapshot snapshot;
      snapshot.version = UINT64_MAX;  // differs from any feed: the first pass draws
      // A running video mode's newest frame (docs/VIDEO_MODES.md).
      scoreboard::VideoFrame video;
      std::vector<scoreboard::Callout> callouts;
      std::vector<uint8_t> back;
      bool first = true;
      bool drawnFill = true;
      // The service tools, over the board while they are open. Their fonts
      // are opened the first time they are, on this thread, which owns the
      // renderer they draw with.
      uint64_t toolsVersion = 0;
      bool toolsOpen = false;
      tools::Page toolsPage;
      tools::ToolsFonts toolsFonts;
      bool toolsFontsTried = false;
      // The coin door notice as last drawn: drawn again when it changes,
      // which is every blink.
      tools::Notice drawnNotice;
      // What drawing costs, said every 30 s while the board changes.
      uint64_t statsSinceMs = SteadyMs();
      unsigned int statsFrames = 0;
      // Where the board is shown, said once; or, drawn and shown nowhere for
      // a while, why that likely is.
      uint64_t firstAtMs = 0;
      bool saidShown = false;
      bool saidUnseen = false;
      uint64_t statsTotalUs = 0;
      uint64_t statsMaxUs = 0;
      for (;;)
      {
        const uint64_t nowMs = SteadyMs();
        const bool changed = feed->ReadIfNewer(snapshot.version, &snapshot);
        const bool videoChanged = feed->ReadVideoIfNewer(video.version, &video);
        m_videoActive.store(video.active, std::memory_order_release);
        const bool newCallouts = feed->HasCallouts();
        const bool toolsChanged = tools != nullptr && tools->ReadIfNewer(&toolsVersion, &toolsOpen, &toolsPage);
        const tools::Notice shownNotice = notice != nullptr ? notice->At(nowMs) : tools::Notice();
        const bool noticeChanged = shownNotice != drawnNotice;
        if ((toolsOpen || shownNotice.kind != tools::Notice::Kind::None) && !toolsFontsTried)
        {
          toolsFontsTried = true;
          if (!toolsFonts.Open())
          {
            Log(true, "Service tools: no font found, they and the coin door notice are drawn without text");
          }
        }
        // Nothing else on the board moves: a picture that did not change is
        // one VPX already has.
        const bool fill = m_fillWindow.load(std::memory_order_acquire);
        if (changed || videoChanged || newCallouts || toolsChanged || noticeChanged || board.Animating(nowMs) ||
            first || fill != drawnFill)
        {
          drawnFill = fill;
          drawnNotice = shownNotice;
          feed->TakeCallouts(&callouts);
          for (const scoreboard::Callout& callout : callouts)
          {
            board.StartCallout(callout, nowMs);
          }
          const auto started = std::chrono::steady_clock::now();
          // Transparent where nothing is drawn, when videos show through.
          SDL_SetRenderDrawColor(renderer, 0, 0, 0, fill ? 255 : 0);
          SDL_RenderClear(renderer);
          board.Draw(w, h, snapshot, fill, nowMs, video.active ? &video : nullptr);
          if (shownNotice.kind != tools::Notice::Kind::None)
          {
            const scoreboard::Layout::Translation* translation = scoreboard::TranslationFor(layout, snapshot);
            const auto language = snapshot.values.find("language");
            std::vector<std::string> lines;
            for (const std::string& line : shownNotice.lines)
            {
              lines.push_back(tools::ServiceNotice::Translate(
                  line, language != snapshot.values.end() ? language->second : std::string(),
                  translation != nullptr ? &translation->texts : nullptr));
            }
            tools::ToolsCanvas(renderer, toolsFonts).DrawNotice(shownNotice, lines, w, h);
          }
          if (toolsOpen)
          {
            tools::ToolsCanvas(renderer, toolsFonts).Draw(toolsPage, w, h);
          }
          SDL_FlushRenderer(renderer);

          back.resize(static_cast<size_t>(w) * h * 4);
          const auto* src = static_cast<const uint8_t*>(surface->pixels);
          const size_t row = static_cast<size_t>(w) * 4;
          for (int y = 0; y < h; ++y)
          {
            std::memcpy(back.data() + y * row, src + static_cast<size_t>(y) * surface->pitch, row);
          }
          {
            std::lock_guard<std::mutex> lock(m_frameMutex);
            back.swap(m_ready);
            m_hasNewFrame = true;
          }
          if (video.active)
          {
            // The mode draws its next frame once this one is VPX's.
            feed->VideoFrameShown();
          }
          const uint64_t us = static_cast<uint64_t>(
              std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - started)
                  .count());
          if (first)
          {
            first = false;
            firstAtMs = SteadyMs();
            Log(false, "Scoreboard: " + std::to_string(w) + "x" + std::to_string(h) + ", first frame drawn in " +
                           std::to_string(us / 1000) + " ms, " + std::to_string(board.GlyphCount()) + " glyphs");
          }
          else
          {
            ++statsFrames;
            statsTotalUs += us;
            statsMaxUs = std::max(statsMaxUs, us);
          }
        }
        const int shown = m_shown.load(std::memory_order_relaxed);
        if (shown != 0 && !saidShown)
        {
          saidShown = true;
          Log(false, "Scoreboard: shown on VPX's " + WindowNames(shown) + " window");
        }
        // nowMs is from before this pass drew, firstAtMs from after its first
        // frame: the time since is read now, not as nowMs - firstAtMs (which
        // wraps on the pass that drew the first frame and fired at once).
        else if (shown == 0 && !first && !saidUnseen && !saidShown && SteadyMs() - firstAtMs >= kUnseenAfterMs)
        {
          saidUnseen = true;
          const int asked = m_asked.load(std::memory_order_relaxed);
          if (asked == 0)
          {
            Log(true, "Scoreboard drawn but not shown: in " + std::to_string(kUnseenAfterMs / 1000) +
                          " s VPX did not ask PPUC_Scoreboard to draw on its Backglass or ScoreView window. Another "
                          "plugin's renderer is ahead of it there (PUP's, B2S's: with equal priorities VPX keeps the "
                          "order it found the plugins in), or VPX shows no such window. Set "
                          "Priority.PPUC_Scoreboard = 100 in [Backglass] and in [ScoreView] of VPinballX.ini (the "
                          "plugin's installer does), and a BackglassOutput or ScoreViewOutput");
          }
          else
          {
            Log(true, "Scoreboard drawn but not shown: VPX asked PPUC_Scoreboard to draw on its " +
                          WindowNames(asked) +
                          " window, and the board was drawn on none of them. Its place (the plugin's setting "
                          "ScoreboardPlace, logged as \"PPUC: scoreboard on the ... window\") is a window VPX "
                          "did not ask on");
          }
        }
        if (statsFrames > 0 && nowMs - statsSinceMs >= 30'000)
        {
          Log(false, "Scoreboard: " + std::to_string(statsFrames) + " frames in the last " +
                         std::to_string((nowMs - statsSinceMs) / 1000) + " s, " +
                         std::to_string(statsTotalUs / statsFrames / 1000) + " ms each on average, " +
                         std::to_string(statsMaxUs / 1000) + " ms at most");
          statsSinceMs = nowMs;
          statsFrames = 0;
          statsTotalUs = 0;
          statsMaxUs = 0;
        }

        std::unique_lock<std::mutex> lock(m_wakeMutex);
        if (m_wake.wait_for(lock, kFramePeriod,
                            [this, drawnFill] { return m_stop || m_fillWindow.load() != drawnFill; }) &&
            m_stop)
        {
          break;
        }
      }
      toolsFonts.Close();
    }
    board.Unload();
  }
  SDL_DestroyRenderer(renderer);
  SDL_DestroySurface(surface);
}
