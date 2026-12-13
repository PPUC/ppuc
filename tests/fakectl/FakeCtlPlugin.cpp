// A plugin that observes the bus and writes down what it saw.
//
// PPUC publishes a ControllerDef, sound commands and injected state events, and
// every claim about those is otherwise inferred from reading AltSound's and
// PUP's source rather than observed. Real plugins fail silently when a host
// gets this wrong: AltSound simply never activates, and nothing says why.
//
// This binds exactly the way AltSound does -- CtrlItemConsumer<ControllerDef>
// filtered on PMPI_GAMEID_PREFIX, PMPI_EVT_ON_AUDIO_CMD for sound, and
// "B2S"/"OnStateChange:1" for injected events -- binds state sources the way
// B2S's renderer does (CtrlItemConsumer<StateSrcId>, only those of a pinmame::
// controller's endpoint), and appends one line per
// observation to the file named by PPUC_FAKECTL_LOG (stdout if unset), so a
// test can assert on it.

#include <algorithm>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "pinmame/PinMAMEPlugin.h"
#include "plugins/ControllerPlugin.h"
#include "plugins/MsgPlugin.h"

using namespace PinballPlugin::Controller;

namespace
{

const MsgPluginAPI* g_api = nullptr;
uint32_t g_endpointId = 0;
unsigned int g_onAudioCmdId = 0;
unsigned int g_getMachineStateId = 0;
unsigned int g_onStateChangeId = 0;
unsigned int g_onDmdTriggerId = 0;
unsigned int g_readStatesId = 0;
std::unique_ptr<CtrlItemConsumer<ControllerDef>> g_controllers;
std::unique_ptr<CtrlItemConsumer<StateSrcId>> g_stateSources;
// Two audio sources where the second overrides the first, mirroring what
// libpinmame and AltSound publish at runtime. Without a pack installed there is
// no other way to exercise the host's override handling.
std::unique_ptr<CtrlItemProvider<AudioSrcId>> g_audioSources;
std::mutex g_logMutex;

void Observe(const char* format, ...)
{
  char line[512];
  va_list args;
  va_start(args, format);
  std::vsnprintf(line, sizeof(line), format, args);
  va_end(args);

  std::lock_guard<std::mutex> lock(g_logMutex);
  const char* path = std::getenv("PPUC_FAKECTL_LOG");
  if (path != nullptr && path[0] != '\0')
  {
    if (FILE* f = std::fopen(path, "a"))
    {
      std::fprintf(f, "%s\n", line);
      std::fclose(f);
      return;
    }
  }
  std::printf("[fakectl] %s\n", line);
  std::fflush(stdout);
}

// Mirrors AltSoundPlugin::SetupAltSound: take the first pinmame:: controller
// and strip the prefix to get the game id.
void OnControllersChanged()
{
  // The count matters as much as the entry. AltSound, PUP, DOF and B2S all take
  // items.front() with no tie-break, so two endpoints claiming the same game is
  // not a duplicate to shrug at: whichever happens to be first decides which
  // audio source AltSound tries to override.
  size_t count = 0;
  const ControllerDef controller = g_controllers->With(
      [&count](const std::vector<ControllerDef>& items)
      {
        count = items.size();
        return items.empty() ? ControllerDef{} : items.front();
      });

  if (controller.gameId == nullptr || controller.endpointId == 0)
  {
    Observe("controller-gone");
    return;
  }
  const std::string prefix(PMPI_GAMEID_PREFIX);
  const std::string gameId = std::string(controller.gameId).substr(prefix.length());
  Observe("controller endpoint=%u gameId=%s game=%s count=%zu", controller.endpointId, controller.gameId,
          gameId.c_str(), count);

  // AltSound asks this next, and reads every later command by the answer.
  PinMAMEMachineStateMsg state{};
  state.version = 1;
  state.hardwareGen = 0;
  g_api->BroadcastMsg(g_endpointId, g_getMachineStateId, &state);
  Observe("machine-state game=%s hardwareGen=0x%llX", state.game ? state.game : "(none)",
          static_cast<unsigned long long>(state.hardwareGen));
}

// The state sources B2S would light its bulbs from, as it keeps them: only
// those of an endpoint that is a pinmame:: controller.
void FilterStateSources(std::vector<StateSrcId>& items)
{
  g_controllers->With(
      [&items](const std::vector<ControllerDef>& controllers)
      {
        std::erase_if(items,
                      [&controllers](const StateSrcId& source)
                      {
                        return std::find_if(controllers.begin(), controllers.end(),
                                            [&source](const ControllerDef& c)
                                            { return c.endpointId == source.id.endpointId; }) == controllers.end();
                      });
      });
}

void OnStateSourcesChanged()
{
  g_stateSources->With(
      [](const std::vector<StateSrcId>& items)
      {
        if (items.empty())
        {
          Observe("state-sources none");
          return;
        }
        for (const StateSrcId& src : items)
        {
          Observe("state-source group=%u name=%s states=%u", src.id.resId, src.name ? src.name : "(none)", src.nStates);
        }
      });
}

// FakeCtl/ReadStates: the message data is a "group:mapping" list, e.g.
// "3:5 1:5 2:1". Each is read the way B2S's ResolveRomPropUpdater does --
// the source whose resId is the group, the float state with that mappingId --
// and logged as "state group=3 mapping=5 value=1.000", or "value=none".
void MSGPIAPI OnReadStates(const unsigned int, void*, void* msgData)
{
  const char* request = static_cast<const char*>(msgData);
  if (request == nullptr)
  {
    return;
  }
  g_stateSources->With(
      [request](const std::vector<StateSrcId>& items)
      {
        const char* p = request;
        unsigned int group = 0;
        unsigned int mapping = 0;
        int consumed = 0;
        while (std::sscanf(p, " %u:%u%n", &group, &mapping, &consumed) == 2)
        {
          p += consumed;
          bool found = false;
          float value = 0.f;
          for (const StateSrcId& src : items)
          {
            if (src.id.resId != group)
            {
              continue;
            }
            for (unsigned int i = 0; i < src.nStates && !found; ++i)
            {
              const StateDef& def = src.stateDefs[i];
              if (def.mappingId == mapping && def.dataFormat == CTLPI_STATE_FORMAT_FLOAT && def.GetState != nullptr)
              {
                def.GetState(def.callContext, &value);
                found = true;
              }
            }
          }
          if (found)
          {
            Observe("state group=%u mapping=%u value=%.3f", group, mapping, value);
          }
          else
          {
            Observe("state group=%u mapping=%u value=none", group, mapping);
          }
        }
      });
}

void MSGPIAPI OnAudioCmd(const unsigned int, void*, void* msgData)
{
  const auto* msg = static_cast<const PinMAMEChildBoardEventMsg*>(msgData);
  if (msg != nullptr)
  {
    Observe("audio-cmd board=%u cmd=%u", msg->boardNo, msg->cmd);
  }
}

// Same payload B2SPluginEventStream reads off this message.
struct B2SPluginEvent
{
  uint8_t type;
  int32_t index;
  int32_t value;
};

void MSGPIAPI OnStateChange(const unsigned int, void*, void* msgData)
{
  const auto* ev = static_cast<const B2SPluginEvent*>(msgData);
  if (ev != nullptr)
  {
    Observe("state-change type=%c index=%d value=%d", ev->type ? ev->type : '?', ev->index, ev->value);
  }
}

// Serum forwards a colorization's own PUP triggers here. Observed so a test can
// tell whether the plugin is reporting them, which is otherwise only visible by
// its effect on PUP.
void MSGPIAPI OnDmdTrigger(const unsigned int, void*, void* msgData)
{
  const auto* trigger = static_cast<const unsigned int*>(msgData);
  if (trigger != nullptr)
  {
    Observe("dmd-trigger id=%u", *trigger);
  }
}

}  // namespace

MSGPI_EXPORT void MSGPIAPI FakeCtlPluginLoad(const uint32_t sessionId, const MsgPluginAPI* api)
{
  g_api = api;
  g_endpointId = sessionId;
  Observe("loaded endpoint=%u", g_endpointId);

  g_controllers = std::make_unique<CtrlItemConsumer<ControllerDef>>(
      g_api, g_endpointId, CTLPI_CONTROLLERS_GET_MSG, CTLPI_CONTROLLERS_ON_CHG_MSG,
      [](std::vector<ControllerDef>& items)
      {
        const std::string prefix(PMPI_GAMEID_PREFIX);
        std::erase_if(items, [&prefix](const ControllerDef& c)
                      { return c.gameId == nullptr || !std::string(c.gameId).starts_with(prefix); });
      },
      []() {},
      []()
      {
        OnControllersChanged();
        // As B2S does: which state sources count depends on the controllers.
        if (g_stateSources)
        {
          g_stateSources->Refresh();
        }
      });
  g_stateSources = std::make_unique<CtrlItemConsumer<StateSrcId>>(
      g_api, g_endpointId, CTLPI_STATE_GET_SRC_MSG, CTLPI_STATE_ON_SRC_CHG_MSG, FilterStateSources, []() {},
      []() { OnStateSourcesChanged(); });
  g_stateSources->Subscribe();
  g_controllers->Subscribe();
  g_readStatesId = g_api->GetMsgID("FakeCtl", "ReadStates");
  g_api->SubscribeMsg(g_endpointId, g_readStatesId, OnReadStates, nullptr);

  g_audioSources = std::make_unique<CtrlItemProvider<AudioSrcId>>(g_api, g_endpointId, CTLPI_AUDIO_GET_SRC_MSG,
                                                                  CTLPI_AUDIO_ON_SRC_CHG_MSG);
  g_audioSources->AddItems({
      {.id = {g_endpointId, 0},
       .overrideId = {0, 0},
       .name = "FakeRom",
       .desc = "Stands in for the PinMAME ROM stream",
       .target = CTLPI_AUDIO_TARGET_BACKGLASS},
      {.id = {g_endpointId, 1},
       .overrideId = {g_endpointId, 0},
       .name = "FakePack",
       .desc = "Stands in for an AltSound pack overriding the ROM",
       .target = CTLPI_AUDIO_TARGET_BACKGLASS},
  });

  g_getMachineStateId = g_api->GetMsgID(PMPI_NAMESPACE, PMPI_GET_MACHINE_STATE);
  g_onAudioCmdId = g_api->GetMsgID(PMPI_NAMESPACE, PMPI_EVT_ON_AUDIO_CMD);
  g_api->SubscribeMsg(g_endpointId, g_onAudioCmdId, OnAudioCmd, nullptr);

  g_onStateChangeId = g_api->GetMsgID("B2S", "OnStateChange:1");
  g_api->SubscribeMsg(g_endpointId, g_onStateChangeId, OnStateChange, nullptr);

  g_onDmdTriggerId = g_api->GetMsgID("Serum", "OnDmdTrigger:1");
  g_api->SubscribeMsg(g_endpointId, g_onDmdTriggerId, OnDmdTrigger, nullptr);
}

MSGPI_EXPORT void MSGPIAPI FakeCtlPluginUnload()
{
  Observe("unloaded");
  g_audioSources.reset();
  g_api->UnsubscribeMsg(g_readStatesId, OnReadStates, nullptr);
  g_api->ReleaseMsgID(g_readStatesId);
  g_stateSources->Unsubscribe();
  g_stateSources.reset();
  g_controllers->Unsubscribe();
  g_controllers.reset();
  g_api->UnsubscribeMsg(g_onDmdTriggerId, OnDmdTrigger, nullptr);
  g_api->ReleaseMsgID(g_onDmdTriggerId);
  g_api->UnsubscribeMsg(g_onStateChangeId, OnStateChange, nullptr);
  g_api->ReleaseMsgID(g_onStateChangeId);
  g_api->UnsubscribeMsg(g_onAudioCmdId, OnAudioCmd, nullptr);
  g_api->ReleaseMsgID(g_onAudioCmdId);
  g_api->ReleaseMsgID(g_getMachineStateId);
  g_api = nullptr;
}
