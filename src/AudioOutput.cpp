#include "AudioOutput.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <sstream>
#include <utility>

#include "AudioMixer.h"

#if defined(PPUC_HAS_SDL3_MIXER)
#include "SDL3_mixer/SDL_mixer.h"
#endif

namespace
{
constexpr float kMusicBaseGain = 0.28f;
constexpr float kMusicAttackPerSample = 0.00012f;
constexpr float kMusicReleasePerSample = 0.00003f;

// Delivery gap worth reporting under --debug-audio. Long enough that ordinary
// buffer-sized jitter never trips it, short enough to catch a stall that
// matters: the artefact being chased leaves a lane 150 ms behind.
constexpr uint64_t kDeliveryGapReportMs = 50;

std::string Trim(const std::string& input)
{
  const size_t first = input.find_first_not_of(" \t\r\n");
  if (first == std::string::npos)
  {
    return {};
  }

  const size_t last = input.find_last_not_of(" \t\r\n");
  return input.substr(first, last - first + 1);
}
}  // namespace

AudioOutput::~AudioOutput() { Shutdown(); }

void AudioOutput::CloseStream()
{
  // Out of our hands first, destroyed without mutex_: SDL calls
  // OnDeviceNeedsAudio with the stream locked, and that takes mutex_, so a
  // call on the stream that waits for SDL's lock while holding mutex_ would
  // wait forever. After the destroy no callback runs any more.
  SDL_AudioStream* stream = nullptr;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    std::swap(stream, stream_);
    deviceFrequency_ = 0;
  }
  if (stream != nullptr)
  {
    SDL_DestroyAudioStream(stream);
  }
}

bool AudioOutput::Initialize(int frequency)
{
  SDL_AudioSpec spec{};
  bool reopen = false;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    spec = deviceSpec_;
    if (frequency >= 8000 && frequency <= 192000)
    {
      spec.freq = frequency;
    }
    reopen = stream_ != nullptr && deviceSpec_.freq != spec.freq;
  }
  if (reopen)
  {
    CloseStream();
  }

  std::lock_guard<std::mutex> lock(mutex_);
  EnsureStreamLocked(spec);
  if (stream_ == nullptr)
  {
    return false;
  }

#if defined(PPUC_HAS_SDL3_MIXER)
  std::string errorMessage;
  if (!EnsureMusicMixerLocked(&errorMessage))
  {
    SDL_SetError("%s", errorMessage.c_str());
    return false;
  }
#endif

  return true;
}

void AudioOutput::Shutdown()
{
  CloseStream();

  std::lock_guard<std::mutex> lock(mutex_);
  gameQueue_.clear();
  DestroyResampler(gameResampler_);
  for (auto& entry : pluginStreams_)
  {
    DestroyResampler(entry.second.resampler);
  }
  pluginStreams_.clear();
  speechQueue_.clear();
  DestroyResampler(speechResampler_);
#if defined(PPUC_HAS_SDL3_MIXER)
  if (effectTrack_ != nullptr)
  {
    MIX_DestroyTrack(effectTrack_);
    effectTrack_ = nullptr;
  }
  for (auto& entry : effectAudio_)
  {
    MIX_DestroyAudio(entry.second);
  }
  effectAudio_.clear();
  if (effectMixer_ != nullptr)
  {
    MIX_DestroyMixer(effectMixer_);
    effectMixer_ = nullptr;
  }
  DestroyMusicTracksLocked();
  if (musicTrack_ != nullptr)
  {
    MIX_DestroyTrack(musicTrack_);
    musicTrack_ = nullptr;
  }
  if (musicMixer_ != nullptr)
  {
    MIX_DestroyMixer(musicMixer_);
    musicMixer_ = nullptr;
  }
  MIX_Quit();
#else
  musicTracks_.clear();
#endif
  musicTrackIndex_ = 0;
  musicEnabled_ = false;
  musicGain_ = 0.0f;
}

int AudioOutput::OutputFrequency() const
{
  std::lock_guard<std::mutex> lock(mutex_);
  return deviceSpec_.freq;
}

int AudioOutput::DeviceFrequency() const
{
  std::lock_guard<std::mutex> lock(mutex_);
  return deviceFrequency_;
}

void AudioOutput::ConfigureGameFormat(int frequency, int channels)
{
  if (frequency <= 0 || channels <= 0)
  {
    return;
  }

  std::lock_guard<std::mutex> lock(mutex_);
  gameFrequency_ = frequency;
  gameChannels_ = channels;
}

bool AudioOutput::LoadMusicFilesCsv(const char* csv, std::string* errorMessage)
{
  if (errorMessage != nullptr)
  {
    errorMessage->clear();
  }

  std::vector<std::string> trackPaths;
  if (csv && csv[0] != '\0')
  {
    std::stringstream stream(csv);
    std::string token;
    while (std::getline(stream, token, ','))
    {
      const std::string path = Trim(token);
      if (path.empty())
      {
        continue;
      }
      trackPaths.push_back(path);
    }
  }

  std::lock_guard<std::mutex> lock(mutex_);
  musicTracks_.clear();
  musicTracks_.reserve(trackPaths.size());
  for (const std::string& path : trackPaths)
  {
    MusicTrack track;
    track.path = path;
    musicTracks_.push_back(std::move(track));
  }
  musicTrackIndex_ = 0;
  musicGain_ = 0.0f;
  musicEnabled_ = false;
#if defined(PPUC_HAS_SDL3_MIXER)
  musicTrackStartPending_ = false;
  musicTrackStartTickMs_ = 0;
#endif

#if defined(PPUC_HAS_SDL3_MIXER)
  return ReloadMusicTracksLocked(errorMessage);
#else
  if (!musicTracks_.empty() && errorMessage != nullptr)
  {
    *errorMessage = "background music requires a build with SDL3_mixer";
  }
  return musicTracks_.empty();
#endif
}

void AudioOutput::SetMusicEnabled(bool enabled)
{
  std::lock_guard<std::mutex> lock(mutex_);
  const bool wasEnabled = musicEnabled_;
  musicEnabled_ = enabled;

#if defined(PPUC_HAS_SDL3_MIXER)
  if (musicTrack_ == nullptr)
  {
    return;
  }

  if (!enabled)
  {
    MIX_PauseTrack(musicTrack_);
    return;
  }

  if (!wasEnabled)
  {
    musicTrackStartPending_ = false;
    musicTrackStartTickMs_ = 0;
    StartCurrentMusicTrackLocked();
  }
  else if (MIX_TrackPaused(musicTrack_))
  {
    MIX_ResumeTrack(musicTrack_);
  }
  else if (!MIX_TrackPlaying(musicTrack_))
  {
    StartCurrentMusicTrackLocked();
  }
#endif
}

void AudioOutput::SetMusicTrackInfo(const std::string& fileName, const std::string& title,
                                    const std::string& attribution)
{
  std::lock_guard<std::mutex> lock(mutex_);
  for (MusicTrack& track : musicTracks_)
  {
    size_t begin = track.path.find_last_of("/\\");
    begin = (begin == std::string::npos) ? 0 : begin + 1;
    if (track.path.compare(begin, std::string::npos, fileName) == 0)
    {
      track.title = title;
      track.attribution = attribution;
      return;
    }
  }
}

std::string AudioOutput::GetMusicTrackTitle(size_t index) const
{
  std::lock_guard<std::mutex> lock(mutex_);
  if (index >= musicTracks_.size())
  {
    return std::string();
  }
  return musicTracks_[index].title;
}

std::string AudioOutput::GetMusicTrackAttribution(size_t index) const
{
  std::lock_guard<std::mutex> lock(mutex_);
  if (index >= musicTracks_.size())
  {
    return std::string();
  }
  return musicTracks_[index].attribution;
}

size_t AudioOutput::GetMusicTrackCount() const
{
  std::lock_guard<std::mutex> lock(mutex_);
  return musicTracks_.size();
}

size_t AudioOutput::GetMusicTrackIndex() const
{
  std::lock_guard<std::mutex> lock(mutex_);
  return musicTrackIndex_;
}

std::string AudioOutput::GetMusicTrackName(size_t index) const
{
  std::lock_guard<std::mutex> lock(mutex_);
  if (index >= musicTracks_.size())
  {
    return std::string();
  }
  // The filename without its extension. It is what the operator named the file,
  // which is the only title the machine has: an MP3 tag would be better but
  // would mean decoding one to draw a menu.
  const std::string& path = musicTracks_[index].path;
  size_t begin = path.find_last_of("/\\");
  begin = (begin == std::string::npos) ? 0 : begin + 1;
  const size_t dot = path.find_last_of('.');
  const size_t end = (dot != std::string::npos && dot > begin) ? dot : path.size();
  return path.substr(begin, end - begin);
}

void AudioOutput::SelectMusicTrack(size_t index)
{
  std::lock_guard<std::mutex> lock(mutex_);
  if (index >= musicTracks_.size() || index == musicTrackIndex_)
  {
    return;
  }
  musicTrackIndex_ = index;
#if defined(PPUC_HAS_SDL3_MIXER)
  if (musicEnabled_ && musicTrack_ != nullptr)
  {
    musicRestarting_ = true;
    MIX_StopTrack(musicTrack_, 0);
    musicRestarting_ = false;
    StartCurrentMusicTrackLocked();
  }
#endif
}

void AudioOutput::AdvanceMusicTrack()
{
  std::lock_guard<std::mutex> lock(mutex_);
#if defined(PPUC_HAS_SDL3_MIXER)
  AdvanceMusicTrackLocked();
#endif
}

void AudioOutput::SetMusicTrackGapMs(Uint64 gapMs)
{
  std::lock_guard<std::mutex> lock(mutex_);
#if defined(PPUC_HAS_SDL3_MIXER)
  musicTrackGapMs_ = gapMs;
#else
  (void)gapMs;
#endif
}

void AudioOutput::QueueGameFrames(const int16_t* samples, size_t frameCount)
{
  if (samples == nullptr || frameCount == 0)
  {
    return;
  }

  std::lock_guard<std::mutex> lock(mutex_);
  QueueSamplesLocked(gameQueue_, gameResampler_, samples, frameCount * gameChannels_, gameFrequency_,
                     gameChannels_, /* latencyManaged */ true);
}

void AudioOutput::QueuePluginSamples(uint64_t sourceId, uint64_t streamId, const int16_t* samples, size_t sampleCount,
                                     int frequency, int channels)
{
  if (samples == nullptr || sampleCount == 0 || frequency <= 0 || channels <= 0)
  {
    return;
  }

  std::lock_guard<std::mutex> lock(mutex_);
  PluginStream& stream = pluginStreams_[streamId];
  stream.sourceId = sourceId;

  // A trim tells us a lane was 250 ms deep; it does not tell us how it got
  // there. Either the producer ran ahead of the device, or deliveries stopped
  // and the whole backlog arrived at once -- which is what a stall on the
  // thread carrying them looks like from here. The gap and the size of the
  // delivery that ends it distinguish the two, and share a clock with the
  // main-loop stall report so the two logs line up.
  const uint64_t nowMs = debugAudio_ ? SDL_GetTicks() : 0;
  const uint64_t gapMs = (debugAudio_ && stream.lastQueuedMs != 0 && nowMs > stream.lastQueuedMs)
      ? nowMs - stream.lastQueuedMs
      : 0;
  if (debugAudio_)
  {
    stream.lastQueuedMs = nowMs;
  }

  QueueSamplesLocked(stream.queue, stream.resampler, samples, sampleCount, frequency, channels,
                     /* latencyManaged */ true);

  if (debugAudio_ && gapMs >= kDeliveryGapReportMs)
  {
    const double sourceSamplesPerMs = static_cast<double>(frequency) * static_cast<double>(channels) / 1000.0;
    const double deviceSamplesPerMs =
        static_cast<double>(deviceSpec_.freq) * static_cast<double>(deviceSpec_.channels) / 1000.0;
    // Named, not numbered: the point of this line is to be read next to the
    // periodic lane report, which names them.
    std::string laneName = "(unnamed lane)";
    for (const AudioLanes::Lane& lane : lanes_.Lanes())
    {
      if (lane.id == sourceId && !lane.name.empty())
      {
        laneName = lane.name;
        break;
      }
    }
    std::printf("Audio: %s stream %llu waited %llu ms for audio, then got %d ms of it (%d ms buffered)\n",
                laneName.c_str(),
                static_cast<unsigned long long>(streamId), static_cast<unsigned long long>(gapMs),
                sourceSamplesPerMs > 0.0 ? static_cast<int>(static_cast<double>(sampleCount) / sourceSamplesPerMs) : 0,
                deviceSamplesPerMs > 0.0
                    ? static_cast<int>(static_cast<double>(AudioMixer::BufferedSamples(stream.queue)) / deviceSamplesPerMs)
                    : 0);
  }
}

void AudioOutput::StopPluginStream(uint64_t streamId)
{
  std::lock_guard<std::mutex> lock(mutex_);
  const auto it = pluginStreams_.find(streamId);
  if (it != pluginStreams_.end())
  {
    DestroyResampler(it->second.resampler);
    pluginStreams_.erase(it);
  }
}

void AudioOutput::QueuePluginSamples(const int16_t* samples, size_t sampleCount, int frequency, int channels)
{
  QueuePluginSamples(0, 0, samples, sampleCount, frequency, channels);
}

void AudioOutput::SetAudioSources(const std::vector<AudioLanes::Source>& sources)
{
  std::lock_guard<std::mutex> lock(mutex_);
  lanes_.SetSources(sources, SDL_GetTicks());
}

void AudioOutput::SetOverrideMode(AudioLanes::OverrideMode mode)
{
  std::lock_guard<std::mutex> lock(mutex_);
  lanes_.SetMode(mode);
}

void AudioOutput::SetFallbackHoldMs(uint64_t holdMs)
{
  std::lock_guard<std::mutex> lock(mutex_);
  lanes_.SetFallbackHoldMs(holdMs);
}

std::string AudioOutput::DescribeLanes() const
{
  std::lock_guard<std::mutex> lock(mutex_);

  // Depth in milliseconds rather than samples: the point of watching it is to
  // see whether the bus drain keeps up with the producers, and only the time
  // form answers that independently of format.
  const double samplesPerMs =
      static_cast<double>(deviceSpec_.freq) * static_cast<double>(deviceSpec_.channels) / 1000.0;
  const uint64_t nowMs = SDL_GetTicks();

  std::string out;
  for (const AudioLanes::Lane& lane : lanes_.Lanes())
  {
    size_t buffered = 0;
    unsigned int streams = 0;
    for (const auto& entry : pluginStreams_)
    {
      if (entry.second.sourceId == lane.id)
      {
        buffered += AudioMixer::BufferedSamples(entry.second.queue);
        ++streams;
      }
    }
    out += "  " + (lane.name.empty() ? std::string("(unnamed)") : lane.name);
    out += lane.overridden ? " [overridden]" : "";
    out += lanes_.ShouldPlay(lane.id, nowMs) ? " heard" : " muted";
    // Whether the lane is unmuted and whether it carries any signal are
    // different questions, and only the second one answers "why can I not hear
    // anything". A lane that is heard but has not been audible for seconds is
    // producing silence, not being suppressed.
    const uint64_t silentForMs = nowMs > lane.lastAudibleMs ? nowMs - lane.lastAudibleMs : 0;
    out += silentForMs < 500 ? ", signal" : ", silent for " + std::to_string(silentForMs / 1000) + "s";
    out += ", " + std::to_string(streams) + " stream(s), ";
    out += std::to_string(samplesPerMs > 0.0 ? static_cast<int>(buffered / samplesPerMs) : 0);
    out += " ms buffered\n";
  }

  const size_t gameBuffered = AudioMixer::BufferedSamples(gameQueue_);
  if (gameBuffered != 0)
  {
    out += "  PPUC game audio, " +
           std::to_string(samplesPerMs > 0.0 ? static_cast<int>(gameBuffered / samplesPerMs) : 0) + " ms buffered\n";
  }
  return out;
}

void AudioOutput::SetMusicDuck(float duck)
{
  std::lock_guard<std::mutex> lock(mutex_);
  musicDuck_ = std::clamp(duck, 0.0f, 1.0f);
}

void AudioOutput::SetVolumes(float master, float game, float speech, float music)
{
  const auto clamp01 = [](float value) { return std::clamp(value, 0.0f, 1.0f); };
  std::lock_guard<std::mutex> lock(mutex_);
  masterVolume_ = clamp01(master);
  gameVolume_ = clamp01(game);
  speechVolume_ = clamp01(speech);
  musicVolume_ = clamp01(music);
}

void AudioOutput::QueueSpeechSamples(const int16_t* samples, size_t sampleCount, int frequency, int channels)
{
  if (samples == nullptr || sampleCount == 0 || frequency <= 0 || channels <= 0)
  {
    return;
  }

  std::lock_guard<std::mutex> lock(mutex_);
  QueueSamplesLocked(speechQueue_, speechResampler_, samples, sampleCount, frequency, channels,
                     /* latencyManaged */ false);
}

void SDLCALL AudioOutput::OnDeviceNeedsAudio(void* userdata, SDL_AudioStream* stream, int additionalAmount,
                                             int /*totalAmount*/)
{
  auto* self = static_cast<AudioOutput*>(userdata);
  if (self == nullptr || additionalAmount <= 0)
  {
    return;
  }

  const size_t sampleCount = static_cast<size_t>(additionalAmount) / sizeof(int16_t);
  std::vector<int16_t> mixBuffer(sampleCount, 0);

  {
    std::lock_guard<std::mutex> lock(self->mutex_);
    const uint64_t nowMs = SDL_GetTicks();
    const float gameGain = self->masterVolume_ * self->gameVolume_;
    const bool gameActive = AudioMixer::Mix(self->gameQueue_, mixBuffer.data(), sampleCount, gameGain);
    bool pluginActive = false;

    // Lanes come back ordered so that an overrider is always decided before
    // whatever it overrides: ShouldPlay for a lower lane reads audibility that
    // is already current for this block.
    for (const AudioLanes::Lane& lane : self->lanes_.Lanes())
    {
      const bool play = self->lanes_.ShouldPlay(lane.id, nowMs);
      bool laneActive = false;
      for (auto& entry : self->pluginStreams_)
      {
        if (entry.second.sourceId != lane.id)
        {
          continue;
        }
        // A silenced lane is drained, never stalled. Its producer runs at the
        // emulator's rate regardless of who is listening, so holding the queue
        // back would fill it to the overflow cap and then dump stale audio the
        // moment the override lifted.
        laneActive = (play ? AudioMixer::Mix(entry.second.queue, mixBuffer.data(), sampleCount, gameGain)
                           : AudioMixer::Discard(entry.second.queue, sampleCount)) ||
                     laneActive;
      }
      self->lanes_.NoteMixed(lane.id, laneActive, nowMs);
      pluginActive = pluginActive || (play && laneActive);
    }

    // Streams whose source has not been published yet. Audio can arrive before
    // the source list that describes it; dropping it over that ordering would
    // be worse than briefly ignoring an override.
    for (auto& entry : self->pluginStreams_)
    {
      if (self->lanes_.Knows(entry.second.sourceId))
      {
        continue;
      }
      pluginActive = AudioMixer::Mix(entry.second.queue, mixBuffer.data(), sampleCount, gameGain) || pluginActive;
    }

    for (auto it = self->pluginStreams_.begin(); it != self->pluginStreams_.end();)
    {
      if (!it->second.queue.empty())
      {
        ++it;
        continue;
      }
      // Keep the entry while its resampler still holds a partial frame:
      // dropping it here would throw that fraction away every time a stream
      // momentarily drains, reintroducing the drift this exists to prevent.
      if (it->second.resampler.stream != nullptr && SDL_GetAudioStreamAvailable(it->second.resampler.stream) > 0)
      {
        ++it;
        continue;
      }
      DestroyResampler(it->second.resampler);
      it = self->pluginStreams_.erase(it);
    }

    const bool speechActive =
        AudioMixer::Mix(self->speechQueue_, mixBuffer.data(), sampleCount, self->masterVolume_ * self->speechVolume_);
    self->MixMusicLocked(mixBuffer.data(), sampleCount, gameActive || pluginActive || speechActive);
    self->MixEffectsLocked(mixBuffer.data(), sampleCount);
  }

  SDL_PutAudioStreamData(stream, mixBuffer.data(), additionalAmount);
}

void AudioOutput::EnsureStreamLocked(const SDL_AudioSpec& spec)
{
  if (stream_ != nullptr)
  {
    return;
  }

  deviceSpec_ = spec;
  stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &deviceSpec_, &AudioOutput::OnDeviceNeedsAudio,
                                      this);
  if (stream_ != nullptr)
  {
    // Asked before the device runs: from the resume on, SDL's lock and mutex_
    // are taken in the callback's order only (see CloseStream).
    SDL_AudioSpec device{};
    int frames = 0;
    deviceFrequency_ = SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(stream_), &device, &frames) ? device.freq : 0;
    SDL_ResumeAudioStreamDevice(stream_);
  }
}

void AudioOutput::DestroyResampler(Resampler& resampler)
{
  if (resampler.stream != nullptr)
  {
    SDL_DestroyAudioStream(resampler.stream);
    resampler.stream = nullptr;
  }
  resampler.frequency = 0;
  resampler.channels = 0;
}

void AudioOutput::QueueSamplesLocked(AudioMixer::Queue& queue, Resampler& resampler, const int16_t* samples,
                                     size_t sampleCount, int frequency, int channels, bool latencyManaged)
{
  if (stream_ == nullptr)
  {
    EnsureStreamLocked(deviceSpec_);
    if (stream_ == nullptr)
    {
      return;
    }
  }

  // A stream is created even when the formats already match. It is nearly free
  // at a 1:1 ratio, and it is what the rate control below steers -- a producer
  // that happens to share the device's rate still drifts against its clock.
  //
  // Rebuilt only when the producer's format changes, so the resampler keeps its
  // fractional position for the whole of a stream.
  if (resampler.stream == nullptr || resampler.frequency != frequency || resampler.channels != channels)
  {
    DestroyResampler(resampler);
    const SDL_AudioSpec sourceSpec{
        .format = SDL_AUDIO_S16LE,
        .channels = static_cast<Uint8>(channels),
        .freq = frequency,
    };
    resampler.stream = SDL_CreateAudioStream(&sourceSpec, &deviceSpec_);
    if (resampler.stream == nullptr)
    {
      return;
    }
    resampler.frequency = frequency;
    resampler.channels = channels;
  }

  if (!SDL_PutAudioStreamData(resampler.stream, samples, static_cast<int>(sampleCount * sizeof(int16_t))))
  {
    return;
  }

  const int available = SDL_GetAudioStreamAvailable(resampler.stream);
  if (available <= 0)
  {
    // Normal: the resampler is holding a partial frame back rather than
    // rounding it away, which is the entire point.
    return;
  }

  std::vector<int16_t> converted(static_cast<size_t>(available) / sizeof(int16_t));
  const int read = SDL_GetAudioStreamData(resampler.stream, converted.data(), available);
  if (read <= 0)
  {
    return;
  }
  converted.resize(static_cast<size_t>(read) / sizeof(int16_t));
  AudioMixer::Enqueue(queue, std::move(converted));
  if (latencyManaged)
  {
    TrimQueueLocked(queue);
    SteerQueueLocked(queue, resampler);
  }
}

void AudioOutput::SteerQueueLocked(const AudioMixer::Queue& queue, Resampler& resampler)
{
  if (resampler.stream == nullptr)
  {
    return;
  }
  const size_t target = TargetBufferedSamplesLocked();
  if (target == 0)
  {
    return;
  }
  const float ratio = AudioMixer::RateRatioFor(AudioMixer::BufferedSamples(queue), target);
  // Only when it actually moves: the call takes a stream mutex, and this runs
  // for every buffer every producer sends.
  if (std::abs(ratio - resampler.ratio) > 0.00005f)
  {
    if (SDL_SetAudioStreamFrequencyRatio(resampler.stream, ratio))
    {
      resampler.ratio = ratio;
    }
  }
}

size_t AudioOutput::TargetBufferedSamplesLocked() const
{
  return static_cast<size_t>(deviceSpec_.freq) * deviceSpec_.channels * AudioMixer::kTargetBufferedMs / 1000u;
}

void AudioOutput::TrimQueueLocked(AudioMixer::Queue& queue)
{
  const size_t samplesPerMs = static_cast<size_t>(deviceSpec_.freq) * deviceSpec_.channels / 1000u;
  const size_t target = TargetBufferedSamplesLocked();
  const size_t highWater = samplesPerMs * AudioMixer::kHighWaterBufferedMs;
  if (target == 0)
  {
    return;
  }
  AudioMixer::TrimOptions options;
  options.channels = static_cast<unsigned int>(deviceSpec_.channels);
  options.crossfadeSamples = samplesPerMs * AudioMixer::kSpliceCrossfadeMs;
  options.searchSamples = samplesPerMs * AudioMixer::kSpliceSearchMs;
  const size_t dropped = AudioMixer::TrimToTarget(queue, target, highWater, options);
  if (dropped != 0 && debugAudio_)
  {
    const double samplesPerMs = static_cast<double>(deviceSpec_.freq) * deviceSpec_.channels / 1000.0;
    std::printf("Audio: dropped %d ms to catch up\n",
                samplesPerMs > 0.0 ? static_cast<int>(dropped / samplesPerMs) : 0);
  }
}

void AudioOutput::MixMusicLocked(int16_t* mixBuffer, size_t sampleCount, bool duckToBackground)
{
  if (!mixBuffer || musicTracks_.empty())
  {
    musicGain_ = 0.0f;
    return;
  }

#if defined(PPUC_HAS_SDL3_MIXER)
  if (musicMixer_ == nullptr || musicTrack_ == nullptr)
  {
    musicGain_ = 0.0f;
    return;
  }

  if (musicTrackStartPending_)
  {
    if (SDL_GetTicks() < musicTrackStartTickMs_)
    {
      return;
    }

    musicTrackStartPending_ = false;
    musicTrackStartTickMs_ = 0;
    if (!StartCurrentMusicTrackLocked())
    {
      musicGain_ = 0.0f;
      return;
    }
  }

  std::vector<int16_t> musicBuffer(sampleCount, 0);
  const int generatedBytes =
      MIX_Generate(musicMixer_, musicBuffer.data(), static_cast<int>(sampleCount * sizeof(int16_t)));
  if (generatedBytes < 0)
  {
    musicGain_ = 0.0f;
    return;
  }
#endif

  const float duckGain = kMusicBaseGain * musicDuck_;
  const float targetGain = musicEnabled_ ? (duckToBackground ? duckGain : kMusicBaseGain) : 0.0f;
  const float gainStep = targetGain > musicGain_ ? kMusicAttackPerSample : kMusicReleasePerSample;

  for (size_t i = 0; i < sampleCount; ++i)
  {
    if (musicGain_ < targetGain)
    {
      musicGain_ = std::min(targetGain, musicGain_ + gainStep);
    }
    else if (musicGain_ > targetGain)
    {
      musicGain_ = std::max(targetGain, musicGain_ - gainStep);
    }

    if (musicGain_ <= 0.0f)
    {
      continue;
    }

#if defined(PPUC_HAS_SDL3_MIXER)
    // The level multiplies the ducking gain rather than replacing it, and the
    // ramp above runs on the ducking gain alone: turning the music down must
    // not change how it ducks, and a level change must not make it slide.
    const float gain = musicGain_ * masterVolume_ * musicVolume_;
    const int16_t sample = musicBuffer[i];
    const int mixedValue =
        static_cast<int>(mixBuffer[i]) + static_cast<int>(std::lround(static_cast<float>(sample) * gain));
    mixBuffer[i] = AudioMixer::ClampSample(mixedValue);
#endif
  }
}

#if defined(PPUC_HAS_SDL3_MIXER)
void SDLCALL AudioOutput::OnMusicTrackStopped(void* userdata, MIX_Track* track)
{
  auto* self = static_cast<AudioOutput*>(userdata);
  if (self != nullptr)
  {
    self->HandleMusicTrackStoppedLocked(track);
  }
}

bool AudioOutput::EnsureEffectMixerLocked(std::string* errorMessage)
{
  if (effectMixer_ != nullptr && effectTrack_ != nullptr)
  {
    return true;
  }
  if (!MIX_Init())
  {
    if (errorMessage != nullptr)
    {
      *errorMessage = SDL_GetError();
    }
    return false;
  }
  if (effectMixer_ == nullptr)
  {
    effectMixer_ = MIX_CreateMixer(&deviceSpec_);
  }
  if (effectMixer_ != nullptr && effectTrack_ == nullptr)
  {
    effectTrack_ = MIX_CreateTrack(effectMixer_);
  }
  if (effectMixer_ == nullptr || effectTrack_ == nullptr)
  {
    if (errorMessage != nullptr)
    {
      *errorMessage = SDL_GetError();
    }
    return false;
  }
  return true;
}
#endif

bool AudioOutput::PlayEffect(const std::string& path, std::string* errorMessage)
{
#if defined(PPUC_HAS_SDL3_MIXER)
  MIX_Mixer* mixer = nullptr;
  MIX_Audio* audio = nullptr;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!EnsureEffectMixerLocked(errorMessage))
    {
      return false;
    }
    mixer = effectMixer_;
    const auto it = effectAudio_.find(path);
    if (it != effectAudio_.end())
    {
      audio = it->second;
    }
  }

  if (audio == nullptr)
  {
    // Opened outside the lock: the device callback takes it for every block,
    // and reading a file from a USB stick while holding it is an audible gap.
    // Not decoded up front either - the track decodes as it plays, the way the
    // music does, so a long file costs no memory and no wait.
    audio = MIX_LoadAudio(mixer, path.c_str(), false);
    if (audio == nullptr)
    {
      if (errorMessage != nullptr)
      {
        *errorMessage = SDL_GetError();
      }
      return false;
    }
  }

  std::lock_guard<std::mutex> lock(mutex_);
  if (effectMixer_ != mixer || effectTrack_ == nullptr)
  {
    // Shut down while the file was being opened.
    MIX_DestroyAudio(audio);
    if (errorMessage != nullptr)
    {
      *errorMessage = "audio output is shut down";
    }
    return false;
  }
  const auto inserted = effectAudio_.emplace(path, audio);
  if (!inserted.second && inserted.first->second != audio)
  {
    // Opened twice at once; keep the first.
    MIX_DestroyAudio(audio);
    audio = inserted.first->second;
  }
  if (!MIX_SetTrackAudio(effectTrack_, audio) || !MIX_PlayTrack(effectTrack_, 0))
  {
    if (errorMessage != nullptr)
    {
      *errorMessage = SDL_GetError();
    }
    return false;
  }
  return true;
#else
  (void)path;
  if (errorMessage != nullptr)
  {
    *errorMessage = "built without SDL3_mixer";
  }
  return false;
#endif
}

bool AudioOutput::PlayEffectData(const std::string& key, const std::vector<uint8_t>& data, std::string* errorMessage)
{
#if defined(PPUC_HAS_SDL3_MIXER)
  std::lock_guard<std::mutex> lock(mutex_);
  if (!EnsureEffectMixerLocked(errorMessage))
  {
    return false;
  }
  MIX_Audio* audio = nullptr;
  const auto it = effectAudio_.find(key);
  if (it != effectAudio_.end())
  {
    audio = it->second;
  }
  else
  {
    // Decoded up front: it is short, and the memory is the caller's.
    SDL_IOStream* io = SDL_IOFromConstMem(data.data(), data.size());
    audio = io != nullptr ? MIX_LoadAudio_IO(effectMixer_, io, true, true) : nullptr;
    if (audio == nullptr)
    {
      if (errorMessage != nullptr)
      {
        *errorMessage = SDL_GetError();
      }
      return false;
    }
    effectAudio_.emplace(key, audio);
  }
  if (!MIX_SetTrackAudio(effectTrack_, audio) || !MIX_PlayTrack(effectTrack_, 0))
  {
    if (errorMessage != nullptr)
    {
      *errorMessage = SDL_GetError();
    }
    return false;
  }
  return true;
#else
  (void)key;
  (void)data;
  if (errorMessage != nullptr)
  {
    *errorMessage = "built without SDL3_mixer";
  }
  return false;
#endif
}

void AudioOutput::MixEffectsLocked(int16_t* mixBuffer, size_t sampleCount)
{
#if defined(PPUC_HAS_SDL3_MIXER)
  if (mixBuffer == nullptr || effectMixer_ == nullptr || effectTrack_ == nullptr || !MIX_TrackPlaying(effectTrack_))
  {
    return;
  }
  std::vector<int16_t> effectBuffer(sampleCount, 0);
  if (MIX_Generate(effectMixer_, effectBuffer.data(), static_cast<int>(sampleCount * sizeof(int16_t))) < 0)
  {
    return;
  }
  for (size_t i = 0; i < sampleCount; ++i)
  {
    const int mixed = static_cast<int>(mixBuffer[i]) +
                      static_cast<int>(std::lround(static_cast<float>(effectBuffer[i]) * masterVolume_));
    mixBuffer[i] = AudioMixer::ClampSample(mixed);
  }
#else
  (void)mixBuffer;
  (void)sampleCount;
#endif
}

#if defined(PPUC_HAS_SDL3_MIXER)
bool AudioOutput::EnsureMusicMixerLocked(std::string* errorMessage)
{
  if (!MIX_Init())
  {
    if (errorMessage != nullptr)
    {
      *errorMessage = SDL_GetError();
    }
    return false;
  }

  if (musicMixer_ == nullptr)
  {
    musicMixer_ = MIX_CreateMixer(&deviceSpec_);
    if (musicMixer_ == nullptr)
    {
      if (errorMessage != nullptr)
      {
        *errorMessage = SDL_GetError();
      }
      return false;
    }
  }

  if (musicTrack_ == nullptr)
  {
    musicTrack_ = MIX_CreateTrack(musicMixer_);
    if (musicTrack_ == nullptr)
    {
      if (errorMessage != nullptr)
      {
        *errorMessage = SDL_GetError();
      }
      return false;
    }
    MIX_SetTrackStoppedCallback(musicTrack_, &AudioOutput::OnMusicTrackStopped, this);
  }

  return true;
}

void AudioOutput::DestroyMusicTracksLocked()
{
  for (MusicTrack& track : musicTracks_)
  {
    if (track.audio != nullptr)
    {
      MIX_DestroyAudio(track.audio);
      track.audio = nullptr;
    }
  }
  musicTracks_.clear();
}

bool AudioOutput::ReloadMusicTracksLocked(std::string* errorMessage)
{
  if (!EnsureMusicMixerLocked(errorMessage))
  {
    return false;
  }

  if (musicTrack_ != nullptr)
  {
    MIX_DestroyTrack(musicTrack_);
    musicTrack_ = nullptr;
  }

  if (!EnsureMusicMixerLocked(errorMessage))
  {
    return false;
  }

  for (MusicTrack& track : musicTracks_)
  {
    if (track.audio != nullptr)
    {
      MIX_DestroyAudio(track.audio);
      track.audio = nullptr;
    }

    if (track.path.empty())
    {
      continue;
    }

    track.audio = MIX_LoadAudio(musicMixer_, track.path.c_str(), false);
    if (track.audio == nullptr)
    {
      if (errorMessage != nullptr)
      {
        *errorMessage = "Unable to load music file '" + track.path + "': " + SDL_GetError();
      }
      DestroyMusicTracksLocked();
      return false;
    }
  }

  if (!musicTracks_.empty() && musicEnabled_)
  {
    return StartCurrentMusicTrackLocked();
  }

  return true;
}

bool AudioOutput::StartCurrentMusicTrackLocked()
{
  if (musicTrack_ == nullptr || musicTracks_.empty())
  {
    return true;
  }

  musicTrackStartPending_ = false;
  musicTrackStartTickMs_ = 0;

  // Swapping the audio under a track that is still playing or paused makes
  // SDL_mixer announce the old one as stopped, and the stopped callback would
  // then advance the playlist past the track being started here.
  musicRestarting_ = true;

  for (size_t attempts = 0; attempts < musicTracks_.size(); ++attempts)
  {
    MusicTrack& currentTrack = musicTracks_[musicTrackIndex_];
    if (currentTrack.audio != nullptr)
    {
      if (!MIX_SetTrackAudio(musicTrack_, currentTrack.audio))
      {
        musicRestarting_ = false;
        return false;
      }
      if (!MIX_PlayTrack(musicTrack_, 0))
      {
        musicRestarting_ = false;
        return false;
      }
      musicRestarting_ = false;
      return true;
    }
    AdvanceMusicTrackLocked();
  }

  musicRestarting_ = false;
  return true;
}

void AudioOutput::ScheduleNextMusicTrackLocked()
{
  musicTrackStartPending_ = true;
  musicTrackStartTickMs_ = SDL_GetTicks() + musicTrackGapMs_;
}

void AudioOutput::AdvanceMusicTrackLocked()
{
  if (!musicTracks_.empty())
  {
    musicTrackIndex_ = (musicTrackIndex_ + 1) % musicTracks_.size();
  }
}

void AudioOutput::HandleMusicTrackStoppedLocked(MIX_Track* track)
{
  if (track != musicTrack_ || musicTracks_.empty() || musicRestarting_)
  {
    return;
  }

  AdvanceMusicTrackLocked();
  if (musicEnabled_)
  {
    ScheduleNextMusicTrackLocked();
  }
}
#endif
