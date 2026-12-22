#include "DmdSampler.h"

#include <chrono>
#include <cstdio>
#include <vector>

#include "DmdSourceSelect.h"
#include "plugins/ControllerPlugin.h"

using namespace PinballPlugin::Controller;

namespace
{
uint64_t NowMs()
{
  return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}
}  // namespace

struct DmdSampler::Impl
{
  bool debug = false;
  std::unique_ptr<CtrlItemConsumer<DisplaySrcId>> displaySources;

  // The display PPUC renders, resolved to the provider's accessor.
  void* context = nullptr;
  DisplayFrame(MSGPIAPI* GetIdentifyFrame)(void*) = nullptr;
  DisplayFrame(MSGPIAPI* GetRenderFrame)(void*) = nullptr;
  DmdSourceSelect::FrameSource source = DmdSourceSelect::FrameSource::None;
  unsigned int width = 0;
  unsigned int height = 0;
  int depth = 0;
  unsigned int lastFrameId = 0;
  bool hasFrame = false;
  bool hasDmd = false;
  unsigned int framesSinceReport = 0;
  unsigned int pollsSinceReport = 0;
  // A BGRA32 frame converted for the RGB24 output, kept between frames.
  std::vector<uint8_t> rgb24;
  uint64_t nextReportMs = 0;

  void OnDisplaySrcChanged();
  void ReportRate();
};

DmdSampler::DmdSampler(const MsgPluginAPI& api, uint32_t endpointId, bool debug) : m_impl(std::make_unique<Impl>())
{
  m_impl->debug = debug;
  Impl* impl = m_impl.get();
  m_impl->displaySources = std::make_unique<CtrlItemConsumer<DisplaySrcId>>(
      &api, endpointId, CTLPI_DISPLAY_GET_SRC_MSG, CTLPI_DISPLAY_ON_SRC_CHG_MSG, [](std::vector<DisplaySrcId>&) {},
      [impl]() { impl->hasDmd = false; }, [impl]() { impl->OnDisplaySrcChanged(); });
  m_impl->displaySources->Subscribe();
}

DmdSampler::~DmdSampler()
{
  if (m_impl->displaySources)
  {
    m_impl->displaySources->Unsubscribe();
    m_impl->displaySources.reset();
  }
}

bool DmdSampler::HasDmd() const { return m_impl->hasDmd; }

void DmdSampler::Impl::OnDisplaySrcChanged()
{
  static_assert(CTLPI_DISPLAY_ID_FORMAT_BITPLANE2 == 1u && CTLPI_DISPLAY_ID_FORMAT_BITPLANE4 == 2u,
                "DmdSourceSelect mirrors these identify formats to stay free of the plugin SDK");
  static_assert(
      CTLPI_DISPLAY_FORMAT_SRGB888 == 2u && CTLPI_DISPLAY_FORMAT_SRGB565 == 3u && CTLPI_DISPLAY_FORMAT_SBGRA8888 == 4u,
      "DmdSourceSelect mirrors these frame formats to stay free of the plugin SDK");

  hasDmd = false;

  displaySources->With(
      [&](const std::vector<DisplaySrcId>& sources)
      {
        // Every published display is a candidate, whichever endpoint it came
        // from. PPUC runs exactly one controller, so there is nothing to confuse
        // its displays with, and the alternatives all get something wrong: the
        // controller's own displays are absent on an alphanumeric machine, where
        // alphadmd supplies them, and they are the *wrong* pick when a colorizer
        // is running, because the colorized output lives on the colorizer's
        // endpoint. Selection sorts it out from the override chain.
        std::vector<const DisplaySrcId*> published;
        std::vector<DmdSourceSelect::Candidate> candidates;
        for (const DisplaySrcId& src : sources)
        {
          DmdSourceSelect::Candidate candidate;
          candidate.id = src.id.id;
          candidate.overrideId = src.overrideId.id;
          candidate.resId = src.id.resId;
          candidate.width = src.width;
          candidate.height = src.height;
          candidate.identifyFormat = src.identifyFormat;
          candidate.hasIdentifyFrame = src.GetIdentifyFrame != nullptr;
          candidate.frameFormat = src.frameFormat;
          candidate.hasRenderFrame = src.GetRenderFrame != nullptr;
          published.push_back(&src);
          candidates.push_back(candidate);
        }

        const int chosen = DmdSourceSelect::SelectMainDisplay(candidates);
        if (chosen < 0)
        {
          return;
        }

        const DisplaySrcId& src = *published[static_cast<size_t>(chosen)];
        context = src.callContext;
        GetIdentifyFrame = src.GetIdentifyFrame;
        GetRenderFrame = src.GetRenderFrame;
        source = DmdSourceSelect::SourceFor(candidates[static_cast<size_t>(chosen)]);
        width = src.width;
        height = src.height;
        depth = DmdSourceSelect::DepthForIdentifyFormat(src.identifyFormat);
        lastFrameId = 0;
        hasFrame = false;
        framesSinceReport = 0;
        pollsSinceReport = 0;
        nextReportMs = 0;
        hasDmd = true;

        if (debug)
        {
          const char* how = source == DmdSourceSelect::FrameSource::Identify       ? "indexed"
                            : source == DmdSourceSelect::FrameSource::RenderRgb16  ? "colorized RGB16"
                            : source == DmdSourceSelect::FrameSource::RenderBgra32 ? "colorized BGRA32"
                                                                                   : "colorized RGB24";
          std::printf("DMD display %u.%u, %ux%u, %s (of %zu published)\n", src.id.endpointId, src.id.resId,
                      src.width, src.height, how, candidates.size());
        }
      });
}

void DmdSampler::Sample(const Output& output)
{
  Impl& dmd = *m_impl;
  if (!dmd.hasDmd)
  {
    return;
  }
  ++dmd.pollsSinceReport;

  const bool colorized = dmd.source != DmdSourceSelect::FrameSource::Identify;
  const DisplayFrame frame = colorized ? dmd.GetRenderFrame(dmd.context) : dmd.GetIdentifyFrame(dmd.context);
  if (frame.frame != nullptr && !(dmd.hasFrame && frame.frameId == dmd.lastFrameId))
  {
    dmd.lastFrameId = frame.frameId;
    dmd.hasFrame = true;

    switch (dmd.source)
    {
      case DmdSourceSelect::FrameSource::Identify:
        if (output.indexed)
          output.indexed(static_cast<const uint8_t*>(frame.frame), dmd.depth, static_cast<int>(dmd.width),
                         static_cast<int>(dmd.height));
        break;
      case DmdSourceSelect::FrameSource::RenderRgb16:
        if (output.rgb16)
          output.rgb16(static_cast<const uint16_t*>(frame.frame), static_cast<int>(dmd.width),
                       static_cast<int>(dmd.height));
        break;
      case DmdSourceSelect::FrameSource::RenderRgb24:
        if (output.rgb24)
          output.rgb24(static_cast<const uint8_t*>(frame.frame), static_cast<int>(dmd.width),
                       static_cast<int>(dmd.height));
        break;
      case DmdSourceSelect::FrameSource::RenderBgra32:
        if (output.rgb24)
        {
          const size_t dots = static_cast<size_t>(dmd.width) * dmd.height;
          const uint8_t* bgra = static_cast<const uint8_t*>(frame.frame);
          dmd.rgb24.resize(dots * 3);
          for (size_t i = 0; i < dots; ++i)
          {
            dmd.rgb24[i * 3] = bgra[i * 4 + 2];
            dmd.rgb24[i * 3 + 1] = bgra[i * 4 + 1];
            dmd.rgb24[i * 3 + 2] = bgra[i * 4];
          }
          output.rgb24(dmd.rgb24.data(), static_cast<int>(dmd.width), static_cast<int>(dmd.height));
        }
        break;
      case DmdSourceSelect::FrameSource::None:
        break;
    }
    ++dmd.framesSinceReport;
  }
  dmd.ReportRate();
}

void DmdSampler::Impl::ReportRate()
{
  // Reported on a wall clock rather than when a frame arrives, so a display
  // producing nothing prints "0 frames/s" instead of printing nothing at all.
  // Silence is the case worth seeing: a wrongly selected display, a stalled
  // emulation and a machine sitting on a static screen all look identical, and
  // only the number tells them apart from a report that never ran.
  if (!debug)
  {
    return;
  }
  const uint64_t now = NowMs();
  if (nextReportMs == 0)
  {
    nextReportMs = now + 1000;
    return;
  }
  if (now < nextReportMs)
  {
    return;
  }
  // Polls as well as frames. The sample runs from the main loop, so a low poll
  // rate means the loop itself is stalling and the frame count below it is an
  // undercount rather than a quiet ROM.
  // Depth only means anything for an indexed frame; a colorized one carries its
  // own colour, and "depth 0" printed beside it just looks like a fault.
  if (source == DmdSourceSelect::FrameSource::Identify)
  {
    std::printf("DMD: %u frames/s (%u polls/s), %ux%u depth %d\n", framesSinceReport, pollsSinceReport, width,
                height, depth);
  }
  else
  {
    std::printf("DMD: %u frames/s (%u polls/s), %ux%u colorized\n", framesSinceReport, pollsSinceReport, width,
                height);
  }
  framesSinceReport = 0;
  pollsSinceReport = 0;
  nextReportMs = now + 1000;
}
