#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace ai_robot::audio {

struct AudioFormat {
    std::uint32_t sample_rate_hz;
    std::uint16_t channels;
};

struct AudioBuffer {
    AudioFormat format;
    // Native-endian signed PCM16, interleaved by frame.
    std::vector<std::int16_t> samples;
};

struct PcmCaptureResult {
    std::optional<AudioBuffer> audio;
    std::string diagnostic;

    explicit operator bool() const noexcept
    {
        return audio.has_value();
    }
};

struct PlaybackResult {
    std::string diagnostic;

    explicit operator bool() const noexcept
    {
        return diagnostic.empty();
    }
};

PcmCaptureResult capture_pcm(const std::string& pcm_device);

// The caller keeps audio alive and stable for the duration of this blocking call.
PlaybackResult play_pcm(const AudioBuffer& audio, const std::string& pcm_device);

} // namespace ai_robot::audio
