#include "DmdSourceProvider.h"

#include <cstring>

#include "plugins/ControllerPlugin.h"

using PinballPlugin::Controller::CtrlItemProvider;

namespace
{
// Returned while no frame has arrived. Never null: Serum stops colorizing on a
// null frame.
const uint8_t kNoFrame[256 * 64] = {};
}  // namespace

struct DmdSourceProvider::Impl
{
  uint32_t endpointId = 0;
  std::unique_ptr<CtrlItemProvider<DisplaySrcId>> provider;
};

DmdSourceProvider::DmdSourceProvider(const MsgPluginAPI& api, uint32_t endpointId) : m_impl(std::make_unique<Impl>())
{
  m_impl->endpointId = endpointId;
  m_impl->provider = std::make_unique<CtrlItemProvider<DisplaySrcId>>(&api, endpointId, CTLPI_DISPLAY_GET_SRC_MSG,
                                                                       CTLPI_DISPLAY_ON_SRC_CHG_MSG);
}

DmdSourceProvider::~DmdSourceProvider()
{
  // Withdraws the display, so no plugin reads a frame from here afterwards.
  m_impl->provider.reset();
}

void DmdSourceProvider::Publish(const uint8_t* pixels, int width, int height, int depth)
{
  if (pixels == nullptr || width <= 0 || height <= 0 || width * height > kMaxDots) return;
  const int next = (m_newest.load(std::memory_order_relaxed) + 1) % kSlots;
  Slot& slot = m_slots[next];
  memcpy(slot.pixels.data(), pixels, (size_t)width * height);
  slot.width = width;
  slot.height = height;
  slot.depth = depth;
  slot.frameId = m_nextFrameId++;
  if (m_nextFrameId == 0) m_nextFrameId = 1;
  m_newest.store(next, std::memory_order_release);
}

DisplayFrame DmdSourceProvider::GetIdentifyFrame(void* context)
{
  auto* self = static_cast<DmdSourceProvider*>(context);
  const int newest = self->m_newest.load(std::memory_order_acquire);
  if (newest < 0) return {0, kNoFrame};
  const Slot& slot = self->m_slots[newest];
  return {slot.frameId, slot.pixels.data()};
}

DisplayFrame DmdSourceProvider::GetRenderFrame(void* context)
{
  // LUM32F, for a display that shows the frames as they are. Converted only
  // when asked.
  auto* self = static_cast<DmdSourceProvider*>(context);
  std::lock_guard<std::mutex> lock(self->m_renderMutex);
  const int newest = self->m_newest.load(std::memory_order_acquire);
  if (newest < 0)
  {
    self->m_renderFrame.assign(kMaxDots, 0.0f);
    return {0, self->m_renderFrame.data()};
  }
  const Slot& slot = self->m_slots[newest];
  if (slot.frameId != self->m_renderFrameId || self->m_renderFrame.empty())
  {
    const size_t dots = (size_t)slot.width * slot.height;
    self->m_renderFrame.resize(dots);
    const float scale = 1.0f / (float)((1 << slot.depth) - 1);
    for (size_t i = 0; i < dots; ++i) self->m_renderFrame[i] = (float)slot.pixels[i] * scale;
    self->m_renderFrameId = slot.frameId;
  }
  return {self->m_renderFrameId, self->m_renderFrame.data()};
}

void DmdSourceProvider::Advertise()
{
  const int newest = m_newest.load(std::memory_order_acquire);
  if (newest < 0) return;
  const Slot& slot = m_slots[newest];
  if (slot.width == m_advertisedWidth && slot.height == m_advertisedHeight && slot.depth == m_advertisedDepth) return;

  DisplaySrcId source{};
  source.id.endpointId = m_impl->endpointId;
  source.id.resId = 0;
  source.overrideId.id = 0;
  source.width = (unsigned int)slot.width;
  source.height = (unsigned int)slot.height;
  source.hardware = CTLPI_DISPLAY_HARDWARE_UNKNOWN;
  source.callContext = this;
  source.frameFormat = CTLPI_DISPLAY_FORMAT_LUM32F;
  source.GetRenderFrame = &DmdSourceProvider::GetRenderFrame;
  source.identifyFormat = slot.depth == 4 ? CTLPI_DISPLAY_ID_FORMAT_BITPLANE4 : CTLPI_DISPLAY_ID_FORMAT_BITPLANE2;
  source.GetIdentifyFrame = &DmdSourceProvider::GetIdentifyFrame;
  m_impl->provider->SetItem(source);
  m_advertisedWidth = slot.width;
  m_advertisedHeight = slot.height;
  m_advertisedDepth = slot.depth;
}
