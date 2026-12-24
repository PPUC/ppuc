// Drives the plugin bus without hardware and checks what a real plugin sees.
//
// ppuc-pinmame cannot reach OnGameStart without RS485 boards attached, so the
// three claims this migration rests on -- that PPUC publishes a ControllerDef
// plugins can bind to, that sound commands reach subscribers on
// PMPI_EVT_ON_AUDIO_CMD, and that injected state reaches "B2S"/"OnStateChange:1"
// -- were otherwise only inferred from reading AltSound's and PUP's source.
//
// This runs the host halves directly and asserts on what FakeCtl observed.
// Deliberately a separate binary from ppuc_tests, which must keep linking
// without SDL.

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <string>
#include <thread>
#include <vector>

#include "AudioLanes.h"
#include "AudioOutput.h"
#include "MediaPluginHost.h"
#include "SDL3/SDL.h"
#include "plugins/VPXPlugin.h"
#include "vpxhost/PluginBus.h"

namespace
{

int g_failures = 0;

void Check(bool ok, const std::string& what)
{
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok)
  {
    ++g_failures;
  }
}

std::string ReadAll(const std::string& path)
{
  std::ifstream in(path);
  return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// Opens and closes the sound output again and again on SDL's silent driver,
// whose callback runs at once. ppuc used to wait for SDL's stream lock while it
// held its own, against the callback that takes them the other way round, and
// hung at the start of a game or at its end.
void CheckAudioStartStop()
{
  SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
  if (!SDL_InitSubSystem(SDL_INIT_AUDIO))
  {
    Check(false, std::string("SDL's dummy audio driver starts: ") + SDL_GetError());
    return;
  }
  std::packaged_task<bool()> task(
      []
      {
        for (int round = 0; round < 20; ++round)
        {
          AudioOutput output;
          // A second Initialize at another rate opens the device again.
          if (!output.Initialize(44100) || output.DeviceFrequency() == 0 || !output.Initialize(48000) ||
              output.OutputFrequency() != 48000 || output.DeviceFrequency() == 0)
          {
            return false;
          }
          // Asks without a pause for longer than the device takes between two
          // callbacks, so that some of them come while the question is open.
          const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(50 + round);
          while (std::chrono::steady_clock::now() < until)
          {
            if (output.DeviceFrequency() == 0)
            {
              return false;
            }
          }
          output.Shutdown();
          if (output.DeviceFrequency() != 0)
          {
            return false;
          }
        }
        return true;
      });
  std::future<bool> done = task.get_future();
  std::thread worker(std::move(task));
  if (done.wait_for(std::chrono::seconds(30)) != std::future_status::ready)
  {
    std::fprintf(stderr, "FAIL: the sound output hangs while it opens or closes\n");
    std::_Exit(1);
  }
  worker.join();
  Check(done.get(), "the sound output opens and closes while the device plays");
  SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

}  // namespace

int main(int argc, char** argv)
{
  if (argc < 2)
  {
    std::fprintf(stderr, "usage: %s <plugin-dir>\n", argv[0]);
    return 2;
  }
  const std::string pluginDir = argv[1];

  CheckAudioStartStop();

  const std::string logPath = (std::filesystem::temp_directory_path() / "ppuc_plugin_smoke.log").string();
  std::filesystem::remove(logPath);
  setenv("PPUC_FAKECTL_LOG", logPath.c_str(), 1);

  vpxhost::PluginBus bus({"PPUC", "PPUC", "PPUC plugin host"});
  std::string error;
  if (!bus.Initialize(pluginDir, &error))
  {
    std::fprintf(stderr, "bus init failed: %s\n", error.c_str());
    return 2;
  }
  Check(bus.HostEndpointId() != 0, "host endpoint id is assigned, not assumed");

  if (!bus.LoadPluginById("FakeCtl"))
  {
    std::fprintf(stderr, "FakeCtl not found in %s\n", pluginDir.c_str());
    return 2;
  }

  AudioOutput audio;
  MediaPluginHost host(&audio, bus);

  // Every media feature off: this exercises the controller provider and the
  // event paths, not the backglass.
  MediaPluginHost::Options options;
  options.pluginDir = pluginDir.c_str();
  options.gameId = "emdemo";
  // A ROM-less game configured with AltSoundHardware = wpcs.
  options.hardwareGen = 0x20;
  if (!host.Initialize(options, &error))
  {
    std::fprintf(stderr, "media host init failed: %s\n", error.c_str());
    return 2;
  }

  // PUP and FlexDMD ask the host for these two when they load and call them for
  // every video frame (vpinball bc03310). A host without them crashes PUP on
  // its first video, so the answers are checked here, not left to a playtest.
  {
    const MsgPluginAPI& api = bus.Api();
    const unsigned int getVpxApi = api.GetMsgID(VPXPI_NAMESPACE, VPXPI_MSG_GET_API);
    VPXPluginAPI* vpxApi = nullptr;
    api.BroadcastMsg(bus.HostEndpointId(), getVpxApi, &vpxApi);
    api.ReleaseMsgID(getVpxApi);
    const unsigned int getMediaApi = api.GetMsgID(MEDIAPI_NAMESPACE, MEDIAPI_MSG_GET_API);
    MediaAPI* mediaApi = nullptr;
    api.BroadcastMsg(bus.HostEndpointId(), getMediaApi, &mediaApi);
    api.ReleaseMsgID(getMediaApi);
#ifdef PPUC_HAS_VPXHOST_MEDIA
    Check(vpxApi != nullptr && vpxApi->UpdateTextureFromFrame != nullptr,
          "the VPX API turns decoded frames into textures for PUP");
    Check(mediaApi != nullptr && mediaApi->version == 1 && mediaApi->Open != nullptr,
          "the host answers PUP's MediaAPI request");
#else
    Check(vpxApi != nullptr, "the VPX API answers (no FFmpeg staged: no MediaAPI)");
#endif
  }

  // Before the game starts, as the attract mode sets them: a B2S binding at
  // game start sees the machine as it already is.
  host.SetGIState(2, 8);
  host.SetGameInfo("emdemo", 0x20);
  host.OnGameStart();
  // A ROM-less game's outputs as the interceptor drives them. Lamp 5 and
  // solenoid 5 share a number on purpose: B2SSetData put both on lamp 5.
  host.SetLampState(5, 1);
  host.SetLampState(7, 1);
  host.SetLampState(7, 0);
  host.SetSolenoidState(5, 0);
  host.SetSolenoidState(12, 1);
  host.SetGIState(1, 4);
  host.SetGIState(9, 8);  // no such string: ignored, not wrapped
  host.OnSoundCommand(1, 42);
  std::string soundError;
  Check(host.SendSoundCommand(0, 0x03E6, &soundError), "a rule's sound command is accepted on WPC-S");
  host.QueueEvent('W', 207, 1);
  for (int i = 0; i < 4; ++i)
  {
    bus.Process();
    host.Process();
  }

  // The raw byte above left the count odd: to the host a ROM is half way
  // through a DCS pair, and the rule's pair must not land in the middle of it.
  Check(ReadAll(logPath).find("audio-cmd board=0") == std::string::npos,
        "a rule's DCS pair waits while a ROM pair is half sent");
  // The DCS board drops a half command after 100 ms; so does the wait.
  std::this_thread::sleep_for(std::chrono::milliseconds(120));
  bus.Process();
  host.Process();

  const std::string log = ReadAll(logPath);
  Check(log.find("loaded endpoint=") != std::string::npos, "FakeCtl loaded and reached the bus");
  Check(log.find("gameId=pinmame::emdemo") != std::string::npos,
        "a plugin binding like AltSound sees the controller, prefix included");
  Check(log.find("count=1") != std::string::npos,
        "exactly one endpoint claims the game: items.front() has nothing to get wrong");
  Check(log.find("game=emdemo") != std::string::npos, "stripping the prefix yields the ROM name AltSound looks up");
  Check(log.find("audio-cmd board=1 cmd=42") != std::string::npos, "sound commands arrive on PMPI_EVT_ON_AUDIO_CMD");
  Check(log.find("machine-state game=emdemo hardwareGen=0x20") != std::string::npos,
        "a ROM-less game tells AltSound its configured hardware generation");
  Check(log.find("audio-cmd board=0 cmd=3\naudio-cmd board=0 cmd=230\n") != std::string::npos,
        "a rule's DCS command arrives as the ROM's two bytes, high first");
  Check(log.find("state-change type=W index=207 value=1") != std::string::npos,
        "injected state arrives on B2S/OnStateChange:1");

  // What B2S lights its bulbs from, read the way it reads them. Groups:
  // 3 lamp, 1 solenoid, 2 GI (PMPI_GROUP_*); GI mapping 0 is string 1.
  {
    const unsigned int readStates = bus.Api().GetMsgID("FakeCtl", "ReadStates");
    char request[] = "3:5 3:7 3:6 1:5 1:12 2:0 2:1 2:7 3:256";
    bus.Api().BroadcastMsg(bus.HostEndpointId(), readStates, request);
    bus.Api().ReleaseMsgID(readStates);
  }
  {
    const std::string states = ReadAll(logPath);
    Check(states.find("state-source group=3 name=Lamps states=255") != std::string::npos &&
              states.find("state-source group=1 name=Solenoids states=64") != std::string::npos &&
              states.find("state-source group=2 name=Global Illumination states=8") != std::string::npos,
          "a ROM-less game publishes lamps, solenoids and GI strings as its controller's state sources");
    Check(states.find("state group=3 mapping=5 value=1.000") != std::string::npos &&
              states.find("state group=3 mapping=7 value=0.000") != std::string::npos &&
              states.find("state group=3 mapping=6 value=0.000") != std::string::npos,
          "a B2S lamp bulb follows the game's lamp");
    Check(states.find("state group=1 mapping=5 value=0.000") != std::string::npos &&
              states.find("state group=1 mapping=12 value=1.000") != std::string::npos,
          "solenoids have their own numbers: solenoid 5 is not lamp 5");
    Check(states.find("state group=2 mapping=0 value=0.500") != std::string::npos &&
              states.find("state group=2 mapping=1 value=1.000") != std::string::npos &&
              states.find("state group=2 mapping=7 value=0.000") != std::string::npos,
          "a GI string's level reaches B2S as level / 8, string 1 at mapping 0, set before the game too");
    Check(states.find("state group=3 mapping=256 value=none") != std::string::npos,
          "lamps end at 255, as Controller.Lamp's do");
  }

  // The override is declared source to source and nothing pushes it, so the
  // host has to consume the topology to notice. When it does not, the symptom
  // is that AltSound and the ROM both play -- audible, but only on hardware.
  const std::string lanes = audio.DescribeLanes();
  Check(lanes.find("FakeRom [overridden] muted") != std::string::npos,
        "a source another plugin overrides is silenced in Replace mode");
  Check(lanes.find("FakePack heard") != std::string::npos, "the overriding source is heard");

  audio.SetOverrideMode(AudioLanes::OverrideMode::Fallback);
  audio.SetFallbackHoldMs(0);
  Check(audio.DescribeLanes().find("FakeRom [overridden] heard") != std::string::npos,
        "in Fallback mode a silent overrider lets the source underneath through");

  host.OnGameEnd();
  for (int i = 0; i < 2; ++i)
  {
    bus.Process();
    host.Process();
  }
  Check(ReadAll(logPath).find("controller-gone") != std::string::npos, "withdrawing the controller signals game end");
  {
    // "none" is also what FakeCtl saw before the game, so it has to come last.
    const std::string ended = ReadAll(logPath);
    const size_t none = ended.rfind("state-sources none");
    Check(none != std::string::npos && none > ended.rfind("state-source group="),
          "the state sources go with the controller at game end");
  }

  host.Shutdown();
  bus.Shutdown();

  std::printf("\n%s\n", g_failures == 0 ? "all checks passed" : "FAILURES PRESENT");
  return g_failures == 0 ? 0 : 1;
}
