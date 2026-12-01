#pragma once

#include "pcm_audio.hpp"
#include <alsa/asoundlib.h>
#include <cstddef>
#include <memory>
#include <string>

namespace ai_robot::audio::pcm_detail {

inline constexpr AudioFormat capture_format{48'000, 1};
inline constexpr snd_pcm_uframes_t capture_frames = 5 * capture_format.sample_rate_hz;

struct PcmStream {
    std::unique_ptr<snd_pcm_t, decltype(&snd_pcm_close)> handle{nullptr, &snd_pcm_close};
    snd_pcm_uframes_t period_frames = 0;
};

struct ReadResult {
    snd_pcm_uframes_t frames;
    std::string diagnostic;
};

std::string diagnostic(const char* stage, const std::string& subject, const std::string& reason);
std::string playback_format_error(std::int64_t channels, std::int64_t sample_rate_hz);

std::string open_pcm(PcmStream& stream, const std::string& device,
                     snd_pcm_stream_t direction, AudioFormat format);
ReadResult read_frames(snd_pcm_t* pcm, const std::string& device,
                       std::int16_t* samples, snd_pcm_uframes_t requested);
std::string write_frames(snd_pcm_t* pcm, const std::string& device, const std::int16_t* samples,
                         snd_pcm_uframes_t pending, std::size_t channels);
std::string stop_capture(snd_pcm_t* pcm, const std::string& device);
std::string drain_playback(snd_pcm_t* pcm, const std::string& device);
std::string close_pcm(PcmStream& stream, const std::string& device);

} // namespace ai_robot::audio::pcm_detail
