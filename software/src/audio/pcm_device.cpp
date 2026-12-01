#include "pcm_device.hpp"

namespace ai_robot::audio::pcm_detail {

std::string diagnostic(const char* stage, const std::string& subject, const std::string& reason)
{
    return std::string(stage) + " '" + subject + "': " + reason;
}

std::string playback_format_error(std::int64_t channels, std::int64_t sample_rate_hz)
{
    if (channels != 1 && channels != 2) {
        return "unsupported channel count " + std::to_string(channels) + " (expected 1 or 2)";
    }
    if (sample_rate_hz != 44'100 && sample_rate_hz != 48'000) {
        return "unsupported sample rate " + std::to_string(sample_rate_hz) + " Hz (expected 44100 or 48000)";
    }
    return {};
}

std::string open_pcm(PcmStream& stream, const std::string& device,
                     snd_pcm_stream_t direction, AudioFormat format)
{
    snd_pcm_t* handle = nullptr;
    int status = snd_pcm_open(&handle, device.c_str(), direction, 0);
    if (status < 0) {
        return diagnostic("open PCM", device, snd_strerror(status));
    }
    stream.handle.reset(handle);

    const bool playback = direction == SND_PCM_STREAM_PLAYBACK;
    const unsigned int latency_us = playback ? 200'000 : 500'000;
    status = snd_pcm_set_params(handle, SND_PCM_FORMAT_S16, SND_PCM_ACCESS_RW_INTERLEAVED,
                                format.channels, format.sample_rate_hz, playback, latency_us);
    if (status < 0) {
        return diagnostic("configure PCM", device, snd_strerror(status));
    }

    snd_pcm_uframes_t buffer_frames = 0;
    status = snd_pcm_get_params(handle, &buffer_frames, &stream.period_frames);
    if (status < 0) {
        return diagnostic("read PCM parameters", device, snd_strerror(status));
    }
    if (stream.period_frames == 0) {
        return diagnostic("read PCM parameters", device, "negotiated period is zero");
    }
    return {};
}

ReadResult read_frames(snd_pcm_t* pcm, const std::string& device,
                       std::int16_t* samples, snd_pcm_uframes_t requested)
{
    const auto captured = snd_pcm_readi(pcm, samples, requested);
    if (captured < 0) {
        return {0, diagnostic("read PCM", device, snd_strerror(static_cast<int>(captured)))};
    }
    if (captured == 0) {
        return {0, diagnostic("read PCM", device, "read made no progress")};
    }
    const auto frames = static_cast<snd_pcm_uframes_t>(captured);
    if (frames > requested) {
        return {0, diagnostic("read PCM", device, "read exceeded requested frame count")};
    }
    return {frames, {}};
}

std::string write_frames(snd_pcm_t* pcm, const std::string& device, const std::int16_t* samples,
                         snd_pcm_uframes_t pending, std::size_t channels)
{
    while (pending > 0) {
        const auto written = snd_pcm_writei(pcm, samples, pending);
        if (written < 0) {
            return diagnostic("write PCM", device, snd_strerror(static_cast<int>(written)));
        }
        if (written == 0) {
            return diagnostic("write PCM", device, "write made no progress");
        }
        const auto frames = static_cast<snd_pcm_uframes_t>(written);
        if (frames > pending) {
            return diagnostic("write PCM", device, "write exceeded requested frame count");
        }
        // ALSA counts frames and the interleaved pointer advances in samples.
        samples += static_cast<std::size_t>(frames) * channels;
        pending -= frames;
    }
    return {};
}

std::string stop_capture(snd_pcm_t* pcm, const std::string& device)
{
    const int status = snd_pcm_drop(pcm);
    if (status < 0) {
        return diagnostic("stop PCM", device, snd_strerror(status));
    }
    return {};
}

std::string drain_playback(snd_pcm_t* pcm, const std::string& device)
{
    const int status = snd_pcm_drain(pcm);
    if (status < 0) {
        snd_pcm_drop(pcm);
        return diagnostic("drain PCM", device, snd_strerror(status));
    }
    return {};
}

std::string close_pcm(PcmStream& stream, const std::string& device)
{
    const int status = snd_pcm_close(stream.handle.release());
    if (status < 0) {
        return diagnostic("close PCM", device, snd_strerror(status));
    }
    return {};
}

} // namespace ai_robot::audio::pcm_detail
