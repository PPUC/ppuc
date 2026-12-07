// ppuc-video-bench: can the backbox screen carry a video mode? (docs/VIDEO_MODES.md, phase 0)
//
// Draws moving sprites in stages - 100, 500, 2000 by default - into a window with the renderer
// the scoreboard uses on the machine (SDL's default one; on a Raspberry Pi 4 under kmsdrm the
// GPU), over a game's scoreboard when one is given, and says per stage how steadily the frames
// came. The sprites move as a video mode's would: a machine thread steps them at 120 Hz and
// hands a list of draw commands to the drawing thread, which only replays the newest list.
//
//   ppuc-video-bench [options]
//
//   --game folder      draw the game's scoreboard (folder/scoreboard/scoreboard.yaml) and put
//                      the sprites into its window, where a video mode plays
//   --counts a,b,c     sprites per stage (default 100,500,2000)
//   --seconds n        length of a stage (default 8; its first second is not counted)
//   --screen n         the display to use (default the first)
//   --windowed WxH     a window instead of the whole screen
//   --renderer name    an SDL renderer by name (default as ppuc: SDL's default, opengl on macOS)
//   --no-vsync         frames paced by a timer at the display's rate, as ppuc's backglass is
//                      paced today, instead of by the display
//   --shot file.png    saves a frame of the first stage, to see what was drawn
//
// On a machine without X or Wayland it uses kmsdrm, as ppuc does. Exit status 0 when the
// stage of 500 sprites (or the largest below it) passed: at least 98% of the display's
// frame rate and under 1% of frames late.

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#ifdef PPUC_HAS_SDL3_TTF
#include "scoreboard/Scoreboard.h"
#include "scoreboard/ScoreboardYaml.h"
#endif

namespace
{

// One draw command of a video mode's display list.
struct Command
{
  int texture = 0;
  float x = 0, y = 0, size = 0, angle = 0;
  uint8_t alpha = 255;
  bool additive = false;
};

struct Sprite
{
  float x, y, vx, vy, angle, spin, size;
  int texture;
  bool additive;
};

// The machine side's list, handed over the way a video mode's will be: the machine thread
// writes a whole list, the drawing thread copies the newest one.
class ListFeed
{
 public:
  void Publish(std::vector<Command>& list)
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_list.swap(list);
    ++m_version;
  }
  bool ReadIfNewer(uint64_t* version, std::vector<Command>* out)
  {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_version == *version) return false;
    *out = m_list;
    *version = m_version;
    return true;
  }

 private:
  std::mutex m_mutex;
  std::vector<Command> m_list;
  uint64_t m_version = 0;
};

int Usage()
{
  std::fprintf(stderr,
               "usage: ppuc-video-bench [--game folder] [--counts 100,500,2000] [--seconds 8] [--screen n]\n"
               "       [--windowed WxH] [--renderer name] [--no-vsync] [--shot file.png]\n");
  return 2;
}

// A soft round sprite of one colour, with a light rim: a texture with alpha, as a video mode's
// pictures are.
SDL_Texture* MakeSprite(SDL_Renderer* renderer, uint8_t r, uint8_t g, uint8_t b)
{
  constexpr int kSize = 64;
  SDL_Surface* surface = SDL_CreateSurface(kSize, kSize, SDL_PIXELFORMAT_RGBA32);
  if (surface == nullptr) return nullptr;
  auto* pixels = static_cast<uint8_t*>(surface->pixels);
  for (int y = 0; y < kSize; ++y)
  {
    for (int x = 0; x < kSize; ++x)
    {
      const float dx = (x + 0.5f) / kSize * 2.0f - 1.0f;
      const float dy = (y + 0.5f) / kSize * 2.0f - 1.0f;
      const float d = std::sqrt(dx * dx + dy * dy);
      uint8_t* p = pixels + y * surface->pitch + x * 4;
      const float alpha = std::clamp((1.0f - d) * 6.0f, 0.0f, 1.0f);
      const float light = std::clamp(1.2f - d, 0.4f, 1.0f) + (x + y < kSize ? 0.15f : 0.0f);
      p[0] = static_cast<uint8_t>(std::min(255.0f, r * light));
      p[1] = static_cast<uint8_t>(std::min(255.0f, g * light));
      p[2] = static_cast<uint8_t>(std::min(255.0f, b * light));
      p[3] = static_cast<uint8_t>(alpha * 255.0f);
    }
  }
  SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer, surface);
  SDL_DestroySurface(surface);
  if (texture) SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
  return texture;
}

struct StageResult
{
  int count = 0;
  int frames = 0;
  double seconds = 0;
  double fps = 0;
  double meanMs = 0;
  double p99Ms = 0;
  double maxMs = 0;
  double drawMs = 0;   // the drawing thread's own time per frame, before the present
  double late = 0;     // share of frame intervals over 1.5 display frames
  bool passed = false;
};

}  // namespace

int main(int argc, char** argv)
{
  std::string game;
  std::vector<int> counts = {100, 500, 2000};
  double stageSeconds = 8.0;
  int screen = 0;
  int windowedW = 0, windowedH = 0;
  std::string rendererName;
  bool vsync = true;
  std::string shot;
  for (int i = 1; i < argc; ++i)
  {
    const std::string arg = argv[i];
    const bool more = i + 1 < argc;
    if (arg == "--game" && more)
      game = argv[++i];
    else if (arg == "--counts" && more)
    {
      counts.clear();
      std::stringstream list(argv[++i]);
      std::string item;
      while (std::getline(list, item, ','))
        if (!item.empty()) counts.push_back(std::max(1, std::atoi(item.c_str())));
      if (counts.empty()) return Usage();
    }
    else if (arg == "--seconds" && more)
      stageSeconds = std::max(2.0, std::atof(argv[++i]));
    else if (arg == "--screen" && more)
      screen = std::atoi(argv[++i]);
    else if (arg == "--windowed" && more)
    {
      if (std::sscanf(argv[++i], "%dx%d", &windowedW, &windowedH) != 2) return Usage();
    }
    else if (arg == "--renderer" && more)
      rendererName = argv[++i];
    else if (arg == "--no-vsync")
      vsync = false;
    else if (arg == "--shot" && more)
      shot = argv[++i];
    else
      return Usage();
  }

#if defined(__linux__) && !defined(__ANDROID__)
  // As ppuc: the machine has no desktop, the screen is driven directly.
  if (std::getenv("SDL_VIDEODRIVER") == nullptr && std::getenv("DISPLAY") == nullptr &&
      std::getenv("WAYLAND_DISPLAY") == nullptr)
  {
    setenv("SDL_VIDEODRIVER", "kmsdrm", 0);
  }
#endif
  if (!SDL_Init(SDL_INIT_VIDEO))
  {
    std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
    return 1;
  }
  int displayCount = 0;
  SDL_DisplayID* displays = SDL_GetDisplays(&displayCount);
  if (displays == nullptr || displayCount == 0)
  {
    std::fprintf(stderr, "no display: %s\n", SDL_GetError());
    return 1;
  }
  const SDL_DisplayID display = displays[std::clamp(screen, 0, displayCount - 1)];
  SDL_free(displays);
  const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(display);
  const float refresh = mode && mode->refresh_rate > 1.0f ? mode->refresh_rate : 60.0f;

  SDL_Window* window = nullptr;
  if (windowedW > 0)
  {
    window = SDL_CreateWindow("ppuc-video-bench", windowedW, windowedH, 0);
  }
  else
  {
    window = SDL_CreateWindow("ppuc-video-bench", mode ? mode->w : 1920, mode ? mode->h : 1080,
                              SDL_WINDOW_FULLSCREEN | SDL_WINDOW_BORDERLESS);
  }
  if (window == nullptr)
  {
    std::fprintf(stderr, "window: %s\n", SDL_GetError());
    return 1;
  }
  SDL_Rect bounds;
  if (windowedW == 0 && SDL_GetDisplayBounds(display, &bounds))
  {
    SDL_SetWindowPosition(window, bounds.x, bounds.y);
  }
  SDL_HideCursor();
#if defined(__APPLE__)
  if (rendererName.empty()) rendererName = "opengl";  // as ppuc's backglass
#endif
  SDL_Renderer* renderer = SDL_CreateRenderer(window, rendererName.empty() ? nullptr : rendererName.c_str());
  if (renderer == nullptr && !rendererName.empty())
  {
    std::fprintf(stderr, "renderer %s: %s; taking SDL's default\n", rendererName.c_str(), SDL_GetError());
    renderer = SDL_CreateRenderer(window, nullptr);
  }
  if (renderer == nullptr)
  {
    std::fprintf(stderr, "renderer: %s\n", SDL_GetError());
    return 1;
  }
  SDL_SetRenderVSync(renderer, vsync ? 1 : 0);
  int outW = 0, outH = 0;
  SDL_GetRenderOutputSize(renderer, &outW, &outH);
  std::printf("ppuc-video-bench: %s renderer, video driver %s, %dx%d at %.1f Hz, %s\n",
              SDL_GetRendererName(renderer), SDL_GetCurrentVideoDriver(), outW, outH, refresh,
              vsync ? "paced by the display (vsync)" : "paced by a timer");

  // Where the sprites go: the scoreboard's window, or the whole screen.
  SDL_FRect area{0, 0, static_cast<float>(outW), static_cast<float>(outH)};
#ifdef PPUC_HAS_SDL3_TTF
  scoreboard::Board board;
  scoreboard::Snapshot snapshot;
  bool haveBoard = false;
  if (!game.empty())
  {
    const std::filesystem::path folder = std::filesystem::path(game) / "scoreboard";
    scoreboard::Layout layout;
    std::string error;
    if (!scoreboard::LoadLayout((folder / "scoreboard.yaml").string(), &layout, &error) ||
        !board.Load(layout, folder.string(), renderer, &error))
    {
      std::fprintf(stderr, "scoreboard: %s\n", error.c_str());
      return 1;
    }
    haveBoard = true;
    scoreboard::Facts& facts = snapshot.facts;
    facts.hasGame = facts.inGame = true;
    facts.players = 2;
    facts.current = 1;
    facts.ball = 2;
    facts.scores = {12450000, 30720300, 0, 0};
    facts.playerVars.assign(layout.playerVarNames.size(), 0);
    facts.ballVars.assign(layout.ballVarNames.size(), 0);
    snapshot.version = 1;
    // The board is scaled into the screen keeping its shape, in the middle.
    const float scale = std::min(static_cast<float>(outW) / layout.width, static_cast<float>(outH) / layout.height);
    const float left = (outW - layout.width * scale) / 2.0f;
    const float top = (outH - layout.height * scale) / 2.0f;
    area = {left + layout.windowX * scale, top + layout.windowY * scale, layout.windowW * scale,
            layout.windowH * scale};
    std::printf("scoreboard %s, sprites in its window %.0fx%.0f\n", folder.string().c_str(), area.w, area.h);
  }
#else
  if (!game.empty())
  {
    std::fprintf(stderr, "--game needs a build with SDL_ttf\n");
    return 1;
  }
#endif

  std::vector<SDL_Texture*> textures = {MakeSprite(renderer, 240, 200, 60), MakeSprite(renderer, 220, 70, 50),
                                        MakeSprite(renderer, 80, 160, 240), MakeSprite(renderer, 120, 220, 110)};
  for (SDL_Texture* texture : textures)
  {
    if (texture == nullptr)
    {
      std::fprintf(stderr, "sprite: %s\n", SDL_GetError());
      return 1;
    }
  }

  std::vector<StageResult> results;
  bool quit = false;
  for (const int count : counts)
  {
    if (quit) break;
    // The machine thread: a video mode's update at 120 steps a second, and its draw, which
    // records a list.
    ListFeed feed;
    std::atomic<bool> running{true};
    std::thread machine(
        [&, count]
        {
          std::mt19937 random(1234);
          std::uniform_real_distribution<float> unit(0.0f, 1.0f);
          std::vector<Sprite> sprites(static_cast<size_t>(count));
          const float base = std::max(12.0f, area.h / 18.0f);
          for (size_t i = 0; i < sprites.size(); ++i)
          {
            Sprite& s = sprites[i];
            s.size = base * (0.6f + 0.8f * unit(random));
            s.x = unit(random) * (area.w - s.size);
            s.y = unit(random) * (area.h - s.size);
            const float speed = area.h * (0.2f + 0.6f * unit(random));
            const float direction = unit(random) * 6.2832f;
            s.vx = std::cos(direction) * speed;
            s.vy = std::sin(direction) * speed;
            s.angle = unit(random) * 360.0f;
            s.spin = (unit(random) - 0.5f) * 360.0f;
            s.texture = static_cast<int>(i % 4);
            s.additive = i % 5 == 0;
          }
          std::vector<Command> list;
          constexpr double kStep = 1.0 / 120.0;
          auto next = std::chrono::steady_clock::now();
          while (running)
          {
            for (Sprite& s : sprites)
            {
              s.x += s.vx * static_cast<float>(kStep);
              s.y += s.vy * static_cast<float>(kStep);
              s.angle += s.spin * static_cast<float>(kStep);
              if (s.x < 0 || s.x > area.w - s.size) s.vx = -s.vx;
              if (s.y < 0 || s.y > area.h - s.size) s.vy = -s.vy;
              s.x = std::clamp(s.x, 0.0f, area.w - s.size);
              s.y = std::clamp(s.y, 0.0f, area.h - s.size);
            }
            list.clear();
            list.reserve(sprites.size());
            for (const Sprite& s : sprites)
            {
              list.push_back({s.texture, area.x + s.x, area.y + s.y, s.size, s.angle, s.additive ? uint8_t(160) : uint8_t(255),
                              s.additive});
            }
            feed.Publish(list);
            next += std::chrono::microseconds(8333);
            std::this_thread::sleep_until(next);
          }
        });

    // The drawing thread: replays the newest list over the board.
    std::vector<Command> shown;
    uint64_t version = 0;
    std::vector<double> intervals;
    double drawTotal = 0;
    int counted = 0;
    const uint64_t frameNs = static_cast<uint64_t>(1e9 / refresh);
    const uint64_t start = SDL_GetTicksNS();
    uint64_t last = 0;
    uint64_t nextFrame = start;
    while (true)
    {
      SDL_Event event;
      while (SDL_PollEvent(&event))
      {
        if (event.type == SDL_EVENT_QUIT ||
            (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE))
          quit = true;
      }
      const uint64_t now = SDL_GetTicksNS();
      const double elapsed = (now - start) / 1e9;
      if (quit || elapsed >= stageSeconds) break;
      if (!vsync)
      {
        // As ppuc's backglass: one frame per display frame, by the clock.
        if (now < nextFrame)
        {
          SDL_DelayNS(nextFrame - now);
        }
        nextFrame += frameNs;
      }
      const uint64_t drawStart = SDL_GetTicksNS();
      feed.ReadIfNewer(&version, &shown);
      SDL_SetRenderDrawColor(renderer, 30, 24, 20, 255);
      SDL_RenderClear(renderer);
      SDL_SetRenderClipRect(renderer, nullptr);
#ifdef PPUC_HAS_SDL3_TTF
      if (haveBoard)
      {
        // The window where the scene video would play: a mode covers it.
        SDL_SetRenderDrawColor(renderer, 20, 30, 50, 255);
        SDL_RenderFillRect(renderer, &area);
      }
#endif
      const SDL_Rect clip{static_cast<int>(area.x), static_cast<int>(area.y), static_cast<int>(area.w),
                          static_cast<int>(area.h)};
      SDL_SetRenderClipRect(renderer, &clip);
      for (const Command& c : shown)
      {
        SDL_Texture* texture = textures[static_cast<size_t>(c.texture)];
        SDL_SetTextureBlendMode(texture, c.additive ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND);
        SDL_SetTextureAlphaMod(texture, c.alpha);
        const SDL_FRect to{c.x, c.y, c.size, c.size};
        SDL_RenderTextureRotated(renderer, texture, nullptr, &to, c.angle, nullptr, SDL_FLIP_NONE);
      }
      SDL_SetRenderClipRect(renderer, nullptr);
#ifdef PPUC_HAS_SDL3_TTF
      if (haveBoard)
      {
        board.Draw(outW, outH, snapshot, false, SDL_GetTicks());
      }
#endif
      char line[160];
      std::snprintf(line, sizeof(line), "%d sprites  %.1f fps", count,
                    intervals.empty() ? 0.0 : 1000.0 / (intervals.back() > 0 ? intervals.back() : 1.0));
      SDL_SetRenderScale(renderer, 2.0f, 2.0f);
      SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
      SDL_RenderDebugText(renderer, 8, 8, line);
      SDL_SetRenderScale(renderer, 1.0f, 1.0f);
      SDL_FlushRenderer(renderer);
      const uint64_t drawEnd = SDL_GetTicksNS();
      if (!shot.empty() && elapsed >= 2.0)
      {
        if (SDL_Surface* frame = SDL_RenderReadPixels(renderer, nullptr))
        {
          if (!IMG_SavePNG(frame, shot.c_str())) std::fprintf(stderr, "%s: %s\n", shot.c_str(), SDL_GetError());
          SDL_DestroySurface(frame);
        }
        shot.clear();
        last = 0;  // the reading is not a frame interval
      }
      SDL_RenderPresent(renderer);
      const uint64_t presented = SDL_GetTicksNS();
      if (elapsed >= 1.0)
      {
        if (last != 0) intervals.push_back((presented - last) / 1e6);
        drawTotal += (drawEnd - drawStart) / 1e6;
        ++counted;
      }
      last = presented;
    }
    running = false;
    machine.join();

    StageResult r;
    r.count = count;
    r.frames = static_cast<int>(intervals.size());
    if (!intervals.empty())
    {
      double sum = 0;
      for (double v : intervals) sum += v;
      r.seconds = sum / 1000.0;
      r.meanMs = sum / intervals.size();
      r.fps = 1000.0 / r.meanMs;
      std::vector<double> sorted = intervals;
      std::sort(sorted.begin(), sorted.end());
      r.p99Ms = sorted[std::min(sorted.size() - 1, sorted.size() * 99 / 100)];
      r.maxMs = sorted.back();
      const double lateMs = 1.5 * 1000.0 / refresh;
      r.late = static_cast<double>(std::count_if(intervals.begin(), intervals.end(),
                                                 [lateMs](double v) { return v > lateMs; })) /
               intervals.size();
      r.drawMs = counted ? drawTotal / counted : 0;
      r.passed = r.fps >= refresh * 0.98 && r.late < 0.01;
    }
    results.push_back(r);
    std::printf("%6d sprites: %6.1f fps, frame %5.2f ms (99%% under %5.2f, worst %6.2f), late %5.2f%%, "
                "drawing %5.2f ms  %s\n",
                r.count, r.fps, r.meanMs, r.p99Ms, r.maxMs, r.late * 100.0, r.drawMs,
                r.passed ? "ok" : "TOO SLOW");
    std::fflush(stdout);
  }

  // The verdict: the stage of 500 sprites, or the largest below it.
  const StageResult* judged = nullptr;
  for (const StageResult& r : results)
  {
    if (r.count <= 500 && (judged == nullptr || r.count > judged->count)) judged = &r;
  }
  for (SDL_Texture* texture : textures) SDL_DestroyTexture(texture);
#ifdef PPUC_HAS_SDL3_TTF
  board.Unload();
#endif
  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  SDL_Quit();
  if (judged == nullptr || judged->frames == 0)
  {
    std::printf("no stage measured\n");
    return 1;
  }
  std::printf("%s: %d sprites at %.1f of %.1f frames a second, %.2f%% late\n",
              judged->passed ? "PASS" : "FAIL", judged->count, judged->fps, refresh, judged->late * 100.0);
  return judged->passed ? 0 : 1;
}
