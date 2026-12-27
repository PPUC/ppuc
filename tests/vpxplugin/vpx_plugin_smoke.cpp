// Loads plugin-ppuc on the plugin bus and drives PPUC.Controller by name, the
// way a VPX table script does: GameName, Run, Switch(n) = ..., Solenoid(n),
// ChangedSolenoids, Stop. Then reads the DMD the plugin publishes.
//
// The bus is libvpxhost's, the same message API and script registry VPX
// gives plugins. Separate from ppuc_tests because it needs the built plugin.

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include "ScriptObject.h"
#include "pinmame/PinMAMEPlugin.h"
#include "plugins/ControllerPlugin.h"
#include "plugins/ScriptablePlugin.h"
#include "plugins/VPXPlugin.h"
#include "vpxhost/PluginBus.h"

namespace
{
namespace fs = std::filesystem;

int g_failures = 0;

void Check(bool ok, const std::string& what)
{
  std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
  if (!ok)
  {
    ++g_failures;
  }
}

void Sleep(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

bool SetSwitch(const ScriptObject& controller, int number, bool closed)
{
  ScriptVariant args[2]{};
  args[0].vInt = number;
  args[1].vBool = closed ? 1 : 0;
  return controller.Call("Switch", {"int", "bool"}, args);
}

bool GetBool(const ScriptObject& controller, const char* name, int index)
{
  ScriptVariant arg{};
  arg.vInt = index;
  ScriptVariant ret{};
  controller.Call(name, {"int"}, &arg, &ret);
  return ret.vBool != 0;
}

}  // namespace

int main(int argc, char** argv)
{
  if (argc < 2)
  {
    std::fprintf(stderr, "usage: %s <plugin-dir>\n", argv[0]);
    return 2;
  }

  // A game folder: free play, one ball, start 13, trough 32, high power 31.
  const fs::path games = fs::temp_directory_path() / "ppuc_vpx_plugin_smoke";
  fs::remove_all(games);
  fs::create_directories(games / "demo" / "rules");
  std::ofstream(games / "demo" / "game.yaml") << "emGame:\n"
                                                 "  freePlay: true\n"
                                                 "  ballCount: 1\n"
                                                 "  maxPlayers: 1\n"
                                                 "  startSwitch: 13\n"
                                                 "  gameOnCoil: 31\n"
                                                 "  trough: {switches: [32], kickCoil: 1}\n";
  std::ofstream(games / "demo" / "rules" / "rules.lua") << "function ppuc.onGameStart() ppuc.pulseCoil(5, 40) end\n";

  vpxhost::PluginBus bus({"VPX", "VPX stand-in", "drives plugin-ppuc like a table"});
  std::string error;
  if (!bus.Initialize(argv[1], &error))
  {
    std::fprintf(stderr, "bus init failed: %s\n", error.c_str());
    return 2;
  }
  bus.SetSettingOverride("PPUC", "GamesPath", games.string());
  if (!bus.LoadPluginById("PPUC"))
  {
    std::fprintf(stderr, "PPUC plugin not found in %s\n", argv[1]);
    return 2;
  }

  const ScriptClassDef* classDef = bus.ComOverride("PPUC.Controller");
  Check(classDef != nullptr, "the plugin registers PPUC.Controller");
  ScriptObject controller;
  Check(classDef != nullptr && controller.Create(classDef), "a table can create PPUC.Controller");
  if (!controller.IsValid())
  {
    return 1;
  }

  ScriptVariant ret{};
  Check(controller.Call("IsPlugin", {}, nullptr, &ret) && ret.vBool,
        "IsPlugin is true, so core.vbs uses the plugin paths");

  char name[] = "demo";
  ScriptVariant nameArg{};
  nameArg.vString = {nullptr, name};
  Check(controller.Call("GameName", {"string"}, &nameArg), "GameName can be set");

  // The table's init: the ball is in the trough before Run.
  SetSwitch(controller, 32, true);
  Check(controller.Call("Run", {}), "Run starts the game");
  Check(controller.Call("Running", {}, nullptr, &ret) && ret.vBool, "Running is true");

  Sleep(800);  // the trough count settles
  SetSwitch(controller, 13, true);
  Sleep(30);
  SetSwitch(controller, 13, false);
  Sleep(100);

  Check(GetBool(controller, "Solenoid", 31), "the game started: the game-on solenoid is on");

  ScriptVariant changes{};
  Check(controller.Call("ChangedSolenoids", {}, nullptr, &changes) && changes.vArray != nullptr,
        "ChangedSolenoids returns an array");
  bool sawGameOn = false;
  bool sawRulePulse = false;
  if (changes.vArray != nullptr)
  {
    Check(changes.vArray->lengths[1] == 2, "each row is (number, value)");
    const int32_t* rows = reinterpret_cast<const int32_t*>(&changes.vArray->lengths[2]);
    for (unsigned int i = 0; i < changes.vArray->lengths[0]; ++i)
    {
      sawGameOn |= rows[2 * i] == 31 && rows[2 * i + 1] == 1;
      sawRulePulse |= rows[2 * i] == 5 && rows[2 * i + 1] == 1;
    }
    changes.vArray->Release(changes.vArray);
  }
  Check(sawGameOn, "ChangedSolenoids reports the game-on solenoid");
  Check(sawRulePulse, "ChangedSolenoids reports the coil the Lua rules pulsed at game start");

  // The DMD, as VPX's display consumers find it.
  const unsigned int getDisplaysId = bus.Api().GetMsgID(CTLPI_NAMESPACE, CTLPI_DISPLAY_GET_SRC_MSG);
  DisplaySrcId displays[4]{};
  GetDisplaySrcMsg displayMsg{4, 0, displays};
  bus.Api().BroadcastMsg(bus.HostEndpointId(), getDisplaysId, &displayMsg);
  bus.Api().ReleaseMsgID(getDisplaysId);
  Check(displayMsg.count == 1, "the plugin publishes one display");
  if (displayMsg.count == 1)
  {
    Check(displays[0].width == 128 && displays[0].height == 32, "the display is 128x32");
    Check(displays[0].frameFormat == CTLPI_DISPLAY_FORMAT_LUM32F, "frames are linear luminance");
    const DisplayFrame frame = displays[0].GetRenderFrame(displays[0].callContext);
    Check(frame.frame != nullptr && frame.frameId > 0, "the game has drawn a frame");
  }

  // Lamps, solenoids and GI as CTLPI state sources, which a B2S backglass
  // binds its lights to.
  const unsigned int getStatesId = bus.Api().GetMsgID(CTLPI_NAMESPACE, CTLPI_STATE_GET_SRC_MSG);
  StateSrcId states[8]{};
  GetStateSrcMsg stateMsg{8, 0, states};
  bus.Api().BroadcastMsg(bus.HostEndpointId(), getStatesId, &stateMsg);
  bus.Api().ReleaseMsgID(getStatesId);
  Check(stateMsg.count == 3, "the plugin publishes lamps, solenoids and GI as state sources");
  bool sawSolenoids = false;
  for (unsigned int i = 0; i < stateMsg.count && i < 8; ++i)
  {
    if (states[i].id.resId != PMPI_GROUP_SOLENOID)
    {
      continue;
    }
    for (unsigned int n = 0; n < states[i].nStates; ++n)
    {
      const StateDef& def = states[i].stateDefs[n];
      if (def.mappingId == 31 && def.dataFormat == CTLPI_STATE_FORMAT_FLOAT && def.GetState != nullptr)
      {
        float value = 0.f;
        def.GetState(def.callContext, &value);
        sawSolenoids = value == 1.f;
      }
    }
  }
  Check(sawSolenoids, "the game-on solenoid 31 reads 1 through its state source");

  Check(controller.Call("Stop", {}), "Stop stops the game");
  Check(controller.Call("Running", {}, nullptr, &ret) && !ret.vBool, "Running is false after Stop");
  controller.Release();

  // ---- Side-loading: the table's own VPinMAME.Controller, untouched ------
  // A stand-in for VPX: it tells plugins which table is played. VPX loads
  // plugins per table session, after the table and before its script, so the
  // plugin is loaded again for this "table".
  static std::string tablePath;
  tablePath = (games / "tables" / "Some Table.vpx").string();
  fs::create_directories(games / "tables");
  std::ofstream(games / "tables" / "Some Table.ppuc.yaml") << "game: ../demo\nrom: dh_lx2\n";
  static VPXPluginAPI vpxApi{};
  vpxApi.GetTableInfo = [](VPXTableInfo* info) { info->path = tablePath.c_str(); };
  const unsigned int getVpxApiId = bus.Api().GetMsgID(VPXPI_NAMESPACE, VPXPI_MSG_GET_API);
  bus.Api().SubscribeMsg(
      bus.HostEndpointId(), getVpxApiId,
      [](const unsigned int, void*, void* data) { *static_cast<VPXPluginAPI**>(data) = &vpxApi; }, nullptr);
  const unsigned int gameEndId = bus.Api().GetMsgID(VPXPI_NAMESPACE, VPXPI_EVT_ON_GAME_END);

  Check(bus.ComOverride("VPinMAME.Controller") == nullptr,
        "before the table's session, VPinMAME.Controller is not ours");
  bus.UnloadPluginById("PPUC");
  Check(bus.LoadPluginById("PPUC"), "the plugin loads for the table's session");
  const ScriptClassDef* ppucClass = bus.ComOverride("PPUC.Controller");
  const ScriptClassDef* vpm = bus.ComOverride("VPinMAME.Controller");
  Check(vpm != nullptr && vpm == ppucClass,
        "with <table>.ppuc.yaml, the table's VPinMAME.Controller is PPUC's at once");
  Check(bus.ComOverride("B2S.Server") == ppucClass, "and so is B2S.Server, which would bind straight to PinMAME");

  // A plugin loaded after PPUC (PinMAME, B2S) sets its own override; PPUC
  // claims the table back.
  ScriptablePluginAPI* scriptApi = nullptr;
  const unsigned int getScriptApiId = bus.Api().GetMsgID(SCRIPTPI_NAMESPACE, SCRIPTPI_MSG_GET_API);
  bus.Api().BroadcastMsg(bus.HostEndpointId(), getScriptApiId, &scriptApi);
  bus.Api().ReleaseMsgID(getScriptApiId);
  if (scriptApi != nullptr)
  {
    scriptApi->SetCOMObjectOverride("VPinMAME.Controller", nullptr);
    const unsigned int pluginLoadedId = bus.Api().GetMsgID(MSGPI_NAMESPACE, MSGPI_EVT_ON_PLUGIN_LOADED);
    bus.Api().BroadcastMsg(bus.HostEndpointId(), pluginLoadedId, nullptr);
    bus.Api().ReleaseMsgID(pluginLoadedId);
  }
  Check(scriptApi != nullptr && bus.ComOverride("VPinMAME.Controller") == ppucClass,
        "a plugin loaded later does not take the table back");

  ScriptObject tableController;
  tableController.Create(vpm);
  char wrongRom[] = "t2_l8";
  ScriptVariant wrongArg{};
  wrongArg.vString = {nullptr, wrongRom};
  tableController.Call("GameName", {"string"}, &wrongArg);
  tableController.Call("Run", {});
  std::string scriptError;
  Check(bus.TakeLastScriptError(&scriptError) && scriptError.find("t2_l8") != std::string::npos,
        "a table asking for another ROM gets a script error naming it");
  Check(tableController.Call("Running", {}, nullptr, &ret) && !ret.vBool, "and nothing runs");

  char rom[] = "dh_lx2";
  ScriptVariant romArg{};
  romArg.vString = {nullptr, rom};
  tableController.Call("GameName", {"string"}, &romArg);
  SetSwitch(tableController, 32, true);
  Check(tableController.Call("Run", {}), "the table's own Run starts the side-loaded game");
  Check(tableController.Call("Running", {}, nullptr, &ret) && ret.vBool, "the side-loaded game runs");
  tableController.Call("Stop", {});
  tableController.Release();

  bus.Api().BroadcastMsg(bus.HostEndpointId(), gameEndId, nullptr);
  Check(bus.ComOverride("VPinMAME.Controller") == ppucClass,
        "when the table ends, its controllers stay claimed: VPX's live editor plays it again");

  // VPX goes from its frontend to a table and on to the next one without
  // loading its plugins again; it asks for the renderers before the script.
  const unsigned int getAuxRendererId = bus.Api().GetMsgID(VPXPI_NAMESPACE, VPXPI_MSG_GET_AUX_RENDERER);
  auto goToTable = [&](const char* name)
  {
    tablePath = (games / "tables" / name).string();
    GetAncillaryRendererMsg msg{VPXWINDOW_Backglass, 0, 0, nullptr};
    bus.Api().BroadcastMsg(bus.HostEndpointId(), getAuxRendererId, &msg);
  };
  goToTable("Plain Table.vpx");
  Check(bus.ComOverride("VPinMAME.Controller") == nullptr && bus.ComOverride("B2S.Server") == nullptr,
        "a table without <table>.ppuc.yaml gets its controllers back");
  goToTable("Some Table.vpx");
  Check(bus.ComOverride("VPinMAME.Controller") == ppucClass && bus.ComOverride("B2S.Server") == ppucClass,
        "a table launched from the frontend is taken over before its script");
  bus.Api().ReleaseMsgID(getAuxRendererId);
  bus.Api().ReleaseMsgID(gameEndId);
  bus.Api().ReleaseMsgID(getVpxApiId);

  bus.UnloadPluginById("PPUC");
  bus.Shutdown();
  fs::remove_all(games);

  std::printf("%s\n", g_failures == 0 ? "all passed" : "FAILURES");
  return g_failures == 0 ? 0 : 1;
}
