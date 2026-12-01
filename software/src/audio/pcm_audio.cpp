#include "pcm_audio.hpp"
#include "pcm_device.hpp"
#include <algorithm>
#include <new>
#include <utility>

namespace ai_robot::audio {
namespace {

using pcm_detail::diagnostic;

bool valid_device_name(const std::string& device)
{
    return !device.empty() && device.find('\0') == std::string::npos;
}

std::string validate_buffer(const AudioBuffer& audio)
{
    if (auto error = pcm_detail::playback_format_error(audio.format.channels,
                                                       audio.format.sample_rate_hz); !error.empty()) {
        return error;
    }
    if (audio.samples.empty()) {
        return "buffer contains no audio frames";
    }
    if (audio.samples.size() % audio.format.channels != 0) {
        return "buffer ends mid-frame";
    }
    return {};
}

std::string play_buffer(const AudioBuffer& audio, const std::string& device,
                         const pcm_detail::PcmStream& stream)
{
    const auto channels = static_cast<std::size_t>(audio.format.channels);
    std::vector<std::int16_t> tail;
    if (stream.period_frames > tail.max_size() / channels) {
        return diagnostic("read PCM parameters", device, "negotiated period is too large");
    }
    const auto period_samples = static_cast<std::size_t>(stream.period_frames) * channels;
    const auto tail_samples = audio.samples.size() % period_samples;
    const auto full_samples = audio.samples.size() - tail_samples;

    if (tail_samples != 0) {
        try {
            tail.resize(period_samples);
        } catch (const std::bad_alloc&) {
            return diagnostic("allocate PCM chunk", device, "insufficient memory for negotiated period");
        }
        std::copy_n(audio.samples.data() + full_samples, tail_samples, tail.data());
    }

    for (std::size_t offset = 0; offset < full_samples; offset += period_samples) {
        if (auto error = pcm_detail::write_frames(stream.handle.get(), device,
                                                  audio.samples.data() + offset,
                                                  stream.period_frames, channels); !error.empty()) {
            return error;
        }
    }
    if (!tail.empty()) {
        return pcm_detail::write_frames(stream.handle.get(), device, tail.data(),
                                        stream.period_frames, channels);
    }
    return {};
}

} // namespace

PcmCaptureResult capture_pcm(const std::string& pcm_device)
{
    using pcm_detail::capture_format;
    constexpr auto capture_samples = pcm_detail::capture_frames * capture_format.channels;

    if (!valid_device_name(pcm_device)) {
        return {std::nullopt, diagnostic("open PCM", pcm_device, "a valid explicit ALSA PCM name is required")};
    }

    AudioBuffer audio{capture_format, {}};
    if (capture_samples > audio.samples.max_size()) {
        return {std::nullopt, diagnostic("allocate PCM buffer", pcm_device, "recording is too large")};
    }
    try {
        audio.samples.resize(capture_samples);
    } catch (const std::bad_alloc&) {
        return {std::nullopt, diagnostic("allocate PCM buffer", pcm_device, "insufficient memory")};
    }

    pcm_detail::PcmStream stream;
    if (auto error = pcm_detail::open_pcm(stream, pcm_device, SND_PCM_STREAM_CAPTURE, capture_format);
        !error.empty()) {
        return {std::nullopt, std::move(error)};
    }

    snd_pcm_uframes_t frames = 0;
    while (frames < pcm_detail::capture_frames) {
        const auto requested = std::min(stream.period_frames, pcm_detail::capture_frames - frames);
        auto result = pcm_detail::read_frames(stream.handle.get(), pcm_device,
                                              audio.samples.data() + frames * capture_format.channels,
                                              requested);
        if (!result.diagnostic.empty()) {
            return {std::nullopt, std::move(result.diagnostic)};
        }
        frames += result.frames;
    }

    if (auto error = pcm_detail::stop_capture(stream.handle.get(), pcm_device); !error.empty()) {
        return {std::nullopt, std::move(error)};
    }
    if (auto error = pcm_detail::close_pcm(stream, pcm_device); !error.empty()) {
        return {std::nullopt, std::move(error)};
    }
    return {std::move(audio), {}};
}

PlaybackResult play_pcm(const AudioBuffer& audio, const std::string& pcm_device)
{
    if (!valid_device_name(pcm_device)) {
        return {diagnostic("open PCM", pcm_device, "a valid explicit ALSA PCM name is required")};
    }
    if (const auto error = validate_buffer(audio); !error.empty()) {
        return {diagnostic("validate PCM buffer", pcm_device, error)};
    }

    pcm_detail::PcmStream stream;
    if (auto error = pcm_detail::open_pcm(stream, pcm_device, SND_PCM_STREAM_PLAYBACK, audio.format);
        !error.empty()) {
        return {std::move(error)};
    }
    if (auto error = play_buffer(audio, pcm_device, stream); !error.empty()) {
        snd_pcm_drop(stream.handle.get());
        return {std::move(error)};
    }
    if (auto error = pcm_detail::drain_playback(stream.handle.get(), pcm_device); !error.empty()) {
        return {std::move(error)};
    }
    return {pcm_detail::close_pcm(stream, pcm_device)};
}

} // namespace ai_robot::audio
