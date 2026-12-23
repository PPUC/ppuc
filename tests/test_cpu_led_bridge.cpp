// The LED strings on the PPUC/CPU, from libppuc's callback to the plugin bus.

#include <cstring>
#include <string>
#include <vector>

#include "CpuLedBridge.h"
#include "doctest.h"

namespace
{

std::vector<LedStripMsg> g_strips;
std::vector<LedStripEffectMsg> g_effects;
int g_openIds = 0;

unsigned int MSGPIAPI GetMsgID(const char* nameSpace, const char* name)
{
  CHECK(std::string(nameSpace) == LEDSTRIPPI_NAMESPACE);
  g_openIds++;
  return std::strcmp(name, LEDSTRIPPI_MSG_SET_STRIP) == 0 ? 1 : 2;
}

void MSGPIAPI ReleaseMsgID(const unsigned int) { g_openIds--; }

void MSGPIAPI BroadcastMsg(const uint32_t endpointId, const unsigned int msgId, void* data)
{
  CHECK(endpointId == 7);
  if (msgId == 1)
  {
    g_strips.push_back(*static_cast<LedStripMsg*>(data));
  }
  else
  {
    g_effects.push_back(*static_cast<LedStripEffectMsg*>(data));
  }
}

MsgPluginAPI FakeBus()
{
  g_strips.clear();
  g_effects.clear();
  g_openIds = 0;
  MsgPluginAPI api = {};
  api.GetMsgID = GetMsgID;
  api.ReleaseMsgID = ReleaseMsgID;
  api.BroadcastMsg = BroadcastMsg;
  return api;
}

PPUCCpuLedEffect Effect(uint8_t channel, uint8_t segment, uint8_t mode)
{
  PPUCCpuLedEffect effect;
  effect.channel = channel;
  effect.segment = segment;
  effect.mode = mode;
  effect.speed = 1500;
  effect.options = 0x80;
  effect.colors[0] = 0x00FF0000;
  effect.colors[2] = 0xFF0000FF;
  return effect;
}

}  // namespace

TEST_CASE("CpuLedBridge: a strip arrives with its segments")
{
  const MsgPluginAPI api = FakeBus();
  PPUCCpuLedStrip strip;
  strip.channel = 3;
  strip.ledType = 0x52;
  strip.brightness = 50;
  strip.amount = 300;
  strip.segments = {{0, 99}, {100, 299}};
  CpuLedBridge bridge;
  bridge.SendStrips(api, 7, {strip});
  REQUIRE(g_strips.size() == 1);
  CHECK(g_strips[0].channel == 3);
  CHECK(g_strips[0].leds == 300);
  CHECK(g_strips[0].ledType == 0x52);
  CHECK(g_strips[0].brightness == 50);
  REQUIRE(g_strips[0].segmentCount == 2);
  CHECK(g_strips[0].segments[1].first == 100);
  CHECK(g_strips[0].segments[1].last == 299);
  CHECK(g_openIds == 0);
}

TEST_CASE("CpuLedBridge: only the latest effect of a segment goes out, once")
{
  const MsgPluginAPI api = FakeBus();
  CpuLedBridge bridge;
  bridge.Process(api, 7);
  CHECK(g_effects.empty());

  bridge.Push(Effect(0, 0, 1));
  bridge.Push(Effect(0, 1, 2));
  bridge.Push(Effect(0, 0, 3));
  bridge.Process(api, 7);
  REQUIRE(g_effects.size() == 2);
  CHECK(g_effects[0].segment == 0);
  CHECK(g_effects[0].mode == 3);
  CHECK(g_effects[0].speed == 1500);
  CHECK(g_effects[0].options == 0x80);
  CHECK(g_effects[0].colors[0] == 0x00FF0000);
  CHECK(g_effects[0].colors[2] == 0xFF0000FF);
  CHECK(g_effects[1].segment == 1);
  CHECK(g_effects[1].mode == 2);

  bridge.Process(api, 7);
  CHECK(g_effects.size() == 2);

  // The same effect again is one more start.
  bridge.Push(Effect(0, 1, 2));
  bridge.Process(api, 7);
  CHECK(g_effects.size() == 3);
  CHECK(g_openIds == 0);
}
