// ppuc-video-play: a game's video modes played on the desktop, without a
// machine and without VPX (docs/VIDEO_MODES.md, "Tools").
//
//   ppuc-video-play <game folder> [mode] [--windowed WxH] [--shot file.png --after ms]
//
// Loads the game as ppuc does - the kit when its game.yaml asks for it, then
// its rules - into the rules engine, without a game core: a video mode's rule
// defines it there as on the machine. The window shows the game's scoreboard
// with made-up scores and the mode in its window; sounds play. Without a mode
// named, a menu lists the modes the rules defined.
//
// Keys: left flipper   Left arrow / left Shift    right flipper   Right arrow / right Shift
//       launch         Space / Return             lockbar         Up arrow / L
//       the gun's handle trigger  T               again R, the menu M, quit Escape
// In the menu: Up and Down choose, Return plays. --shot saves the window --after
// ms (default 3000) into a PNG and quits, for a look without a screen.

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#ifdef PPUC_HAS_SDL3_MIXER
#include <SDL3_mixer/SDL_mixer.h>
#endif

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "LuaRulesEngine.h"
#include "runtime/RulesScripts.h"
#include "scoreboard/Scoreboard.h"
#include "scoreboard/ScoreboardYaml.h"

namespace
{

// Switches no machine has, for the keys.
enum : int
{
  kLeft = 9001,
  kRight,
  kLaunch,
  kLockbar,
  kTrigger,
};

int Usage()
{
  std::fprintf(stderr, "usage: ppuc-video-play <game folder> [mode] [--windowed WxH] [--shot file.png --after ms]\n");
  return 2;
}

}  // namespace

int main(int argc, char** argv)
{
  if (argc < 2) return Usage();
  const std::filesystem::path game = argv[1];
  std::string wanted;
  int windowW = 1280, windowH = 720;
  std::string shot;
  uint64_t shotAfterMs = 3000;
  for (int i = 2; i < argc; ++i)
  {
    const std::string arg = argv[i];
    if (arg == "--windowed" && i + 1 < argc)
    {
      if (std::sscanf(argv[++i], "%dx%d", &windowW, &windowH) != 2) return Usage();
    }
    else if (arg == "--shot" && i + 1 < argc)
      shot = argv[++i];
    else if (arg == "--after" && i + 1 < argc)
      shotAfterMs = static_cast<uint64_t>(std::max(0, std::atoi(argv[++i])));
    else if (wanted.empty() && arg.rfind("--", 0) != 0)
      wanted = arg;
    else
      return Usage();
  }

  // The game's scripts, as ppuc loads them.
  std::vector<std::string> scripts;
  std::string kitDir, error;
  if (!CollectGameScripts((game / "rules").string(), (game / "game.yaml").string(), scripts, kitDir, error))
  {
    std::fprintf(stderr, "%s\n", error.c_str());
    return 1;
  }
  scoreboard::Layout layout;
  const std::filesystem::path boardFolder = game / "scoreboard";
  if (!scoreboard::LoadLayout((boardFolder / "scoreboard.yaml").string(), &layout, &error))
  {
    std::fprintf(stderr, "%s\n", error.c_str());
    return 1;
  }

  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO))
  {
    std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
    return 1;
  }
  SDL_Window* window = SDL_CreateWindow("ppuc-video-play", windowW, windowH, SDL_WINDOW_RESIZABLE);
  const char* rendererName = nullptr;
#if defined(__APPLE__)
  rendererName = "opengl";  // as ppuc's backglass
#endif
  SDL_Renderer* renderer = window ? SDL_CreateRenderer(window, rendererName) : nullptr;
  if (renderer == nullptr && window) renderer = SDL_CreateRenderer(window, nullptr);
  if (renderer == nullptr)
  {
    std::fprintf(stderr, "window: %s\n", SDL_GetError());
    return 1;
  }
  SDL_SetRenderVSync(renderer, 1);
  scoreboard::Board board;
  if (!board.Load(layout, boardFolder.string(), renderer, &error))
  {
    std::fprintf(stderr, "%s\n", error.c_str());
    return 1;
  }

  // Sounds through SDL_mixer, files inside the game folder, as ppuc.playSound.
#ifdef PPUC_HAS_SDL3_MIXER
  MIX_Mixer* mixer = nullptr;
  if (MIX_Init()) mixer = MIX_CreateMixerDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, nullptr);
  std::map<std::string, MIX_Audio*> sounds;
#endif

  scoreboard::Feed feed;
  LuaRulesEngine engine;
  engine.SetScoreboardFeed(&feed);
  engine.SetLogCallback([](const std::string& message) { std::printf("%s\n", message.c_str()); });
  engine.SetSpeechCallback([](const std::string& text) { std::printf("speech: %s\n", text.c_str()); });
  const std::string gameDir = game.string();
  engine.SetSoundCallback([&](const std::string& file) -> bool {
    std::string path;
    if (!ResolveGameFilePath(gameDir, file, &path)) return false;
#ifdef PPUC_HAS_SDL3_MIXER
    if (mixer == nullptr) return false;
    MIX_Audio*& audio = sounds[path];
    if (audio == nullptr) audio = MIX_LoadAudio(mixer, path.c_str(), true);
    return audio != nullptr && MIX_PlayAudio(mixer, audio);
#else
    return false;
#endif
  });
  if (!engine.LoadScripts(scripts, error))
  {
    std::fprintf(stderr, "the rules do not load: %s\n", error.c_str());
    return 1;
  }
  std::printf("loaded %zu scripts%s\n", scripts.size(), kitDir.empty() ? "" : (", kit from " + kitDir).c_str());
  const std::vector<std::string> modes = engine.VideoModeNames();
  if (modes.empty())
  {
    std::fprintf(stderr, "the game's rules define no video mode\n");
    return 1;
  }
  // The keys are the buttons, whatever switches the game gave them.
  engine.SetVideoButtons({{kLeft, "left"}, {kRight, "right"}, {kLaunch, "launch"}, {kLockbar, "lockbar"},
                          {kTrigger, "trigger"}});

  size_t chosen = 0;
  if (!wanted.empty())
  {
    const auto it = std::find(modes.begin(), modes.end(), wanted);
    if (it == modes.end())
    {
      std::fprintf(stderr, "no video mode '%s'; the rules define:", wanted.c_str());
      for (const std::string& m : modes) std::fprintf(stderr, " %s", m.c_str());
      std::fprintf(stderr, "\n");
      return 1;
    }
    chosen = static_cast<size_t>(it - modes.begin());
  }
  bool inMenu = wanted.empty();
  std::string said;
  const auto play = [&] {
    inMenu = false;
    if (!engine.StartVideoMode(modes[chosen])) std::printf("%s did not start\n", modes[chosen].c_str());
  };
  if (!inMenu) play();

  scoreboard::Snapshot snapshot;
  {
    scoreboard::Facts& f = snapshot.facts;
    f.hasGame = f.inGame = true;
    f.players = 1;
    f.current = 1;
    f.ball = 2;
    f.scores = {12450000, 0, 0, 0};
    f.playerVars.assign(layout.playerVarNames.size(), 0);
    f.ballVars.assign(layout.ballVarNames.size(), 0);
    snapshot.version = 1;
  }
  scoreboard::VideoFrame video;
  const std::map<SDL_Keycode, int> keys = {
      {SDLK_LEFT, kLeft},    {SDLK_LSHIFT, kLeft},   {SDLK_RIGHT, kRight}, {SDLK_RSHIFT, kRight},
      {SDLK_SPACE, kLaunch}, {SDLK_RETURN, kLaunch}, {SDLK_UP, kLockbar},  {SDLK_L, kLockbar},
      {SDLK_T, kTrigger}};
  bool running = true;
  const uint64_t startedMs = SDL_GetTicks();
  while (running)
  {
    SDL_Event event;
    while (SDL_PollEvent(&event))
    {
      if (event.type == SDL_EVENT_QUIT) running = false;
      if (event.type != SDL_EVENT_KEY_DOWN && event.type != SDL_EVENT_KEY_UP) continue;
      if (event.key.repeat) continue;
      const bool down = event.type == SDL_EVENT_KEY_DOWN;
      const SDL_Keycode key = event.key.key;
      if (down && key == SDLK_ESCAPE) running = false;
      if (inMenu)
      {
        if (down && key == SDLK_UP) chosen = (chosen + modes.size() - 1) % modes.size();
        if (down && key == SDLK_DOWN) chosen = (chosen + 1) % modes.size();
        if (down && key == SDLK_RETURN) play();
        continue;
      }
      if (!engine.VideoActive())
      {
        if (down && key == SDLK_M) inMenu = true;
        if (down && key == SDLK_R) play();
        continue;
      }
      const auto it = keys.find(key);
      if (it != keys.end()) engine.ProcessSwitchState(it->second, down ? 1 : 0);
    }
    engine.Update();
    if (engine.HasFatalError())
    {
      std::fprintf(stderr, "Lua: %s\n", engine.GetFatalError().c_str());
      break;
    }
    const std::string result = engine.LastVideoResult();
    if (!result.empty() && result != said)
    {
      std::printf("%s: %s\n", modes[chosen].c_str(), result.c_str());
    }
    said = result;

    feed.ReadVideoIfNewer(video.version, &video);
    int w = 0, h = 0;
    SDL_GetRenderOutputSize(renderer, &w, &h);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    board.Draw(w, h, snapshot, true, SDL_GetTicks(), video.active ? &video : nullptr);
    if (video.active) feed.VideoFrameShown();

    // The menu, the result, the keys.
    SDL_SetRenderScale(renderer, 2.0f, 2.0f);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    if (inMenu || !engine.VideoActive())
    {
      const float rows = inMenu ? static_cast<float>(modes.size()) : 1.0f;
      const SDL_FRect box{20, 20, 460, 36.0f + 12.0f * rows};
      SDL_SetRenderDrawColor(renderer, 0, 0, 0, 210);
      SDL_RenderFillRect(renderer, &box);
      SDL_SetRenderDrawColor(renderer, 255, 240, 200, 255);
      if (inMenu)
      {
        SDL_RenderDebugText(renderer, 30, 28, "Video modes - Up/Down, Return plays, Esc quits");
        for (size_t i = 0; i < modes.size(); ++i)
        {
          const std::string line = std::string(i == chosen ? "> " : "  ") + modes[i];
          SDL_RenderDebugText(renderer, 30, 44.0f + 12.0f * static_cast<float>(i), line.c_str());
        }
      }
      else
      {
        const std::string line = modes[chosen] + ": " + (result.empty() ? "-" : result);
        SDL_RenderDebugText(renderer, 30, 28, line.c_str());
        SDL_RenderDebugText(renderer, 30, 44, "R again, M the menu, Esc quits");
      }
    }
    else
    {
      SDL_SetRenderDrawColor(renderer, 255, 240, 200, 255);
      SDL_RenderDebugText(renderer, 8, static_cast<float>(h) / 2.0f - 12.0f,
                          "Shift/arrows: flippers  Space: launch  Up/L: lockbar  T: trigger  Esc: quit");
    }
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
    if (!shot.empty() && SDL_GetTicks() - startedMs >= shotAfterMs)
    {
      if (SDL_Surface* frame = SDL_RenderReadPixels(renderer, nullptr))
      {
        if (!IMG_SavePNG(frame, shot.c_str())) std::fprintf(stderr, "%s: %s\n", shot.c_str(), SDL_GetError());
        SDL_DestroySurface(frame);
      }
      running = false;
    }
    SDL_RenderPresent(renderer);
  }

#ifdef PPUC_HAS_SDL3_MIXER
  for (auto& [path, audio] : sounds)
    if (audio) MIX_DestroyAudio(audio);
  if (mixer) MIX_DestroyMixer(mixer);
  MIX_Quit();
#endif
  board.Unload();
  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;
}
