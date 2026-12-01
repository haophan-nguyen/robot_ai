#include "wav_playback.hpp"

#include "pcm_device.hpp"

#include <sndfile.h>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <memory>
#include <new>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

namespace ai_robot::audio {
namespace {

using WavHandle = std::unique_ptr<SNDFILE, decltype(&sf_close)>;

static_assert(std::is_same_v<short, std::int16_t>, "WAV I/O requires PCM16 samples of type short");

PlaybackResult failure(const char* stage, const std::string& subject, const std::string& reason)
{
    return {pcm_detail::diagnostic(stage, subject, reason)};
}

std::string validate_wav_format(const SF_INFO& info)
{
    const int container = info.format & SF_FORMAT_TYPEMASK;
    if ((container != SF_FORMAT_WAV && container != SF_FORMAT_WAVEX) ||
        (info.format & SF_FORMAT_ENDMASK) == SF_ENDIAN_BIG ||
        (info.format & SF_FORMAT_SUBMASK) != SF_FORMAT_PCM_16) {
        return "expected RIFF/WAVE with signed 16-bit PCM";
    }
    if (auto error = pcm_detail::playback_format_error(info.channels, info.samplerate); !error.empty()) {
        return error;
    }
    if (info.frames <= 0) {
        return "WAV contains no audio frames";
    }
    return {};
}

PlaybackResult transfer_frames(SNDFILE* wav, const SF_INFO& info, const std::string& path,
                               snd_pcm_t* pcm, const std::string& device,
                               snd_pcm_uframes_t period_frames)
{
    const auto channels = static_cast<std::size_t>(info.channels);
    std::vector<short> samples;
    if (period_frames > static_cast<std::uintmax_t>(std::numeric_limits<sf_count_t>::max()) ||
        period_frames > samples.max_size() / channels) {
        return failure("read PCM parameters", device, "negotiated period is too large");
    }
    const auto chunk_frames = static_cast<sf_count_t>(period_frames);
    try {
        samples.resize(static_cast<std::size_t>(period_frames) * channels);
    } catch (const std::bad_alloc&) {
        return failure("allocate PCM chunk", device, "insufficient memory for negotiated period");
    }

    sf_count_t unread = info.frames;
    while (unread > 0) {
        const sf_count_t requested = std::min(unread, chunk_frames);
        const sf_count_t decoded = sf_readf_short(wav, samples.data(), requested);
        if (sf_error(wav) != SF_ERR_NO_ERROR) {
            return failure("read WAV", path, sf_strerror(wav));
        }
        if (decoded != requested) {
            return failure("read WAV", path, "unexpected end of audio data");
        }

        if (decoded < chunk_frames) {
            // Only the unwritten part of the final period needs silence.
            const auto decoded_samples = static_cast<std::size_t>(decoded) * channels;
            std::fill(samples.data() + decoded_samples, samples.data() + samples.size(), 0);
        }
        if (auto error = pcm_detail::write_frames(pcm, device, samples.data(), period_frames, channels);
            !error.empty()) {
            return {std::move(error)};
        }
        unread -= decoded;
    }
    return {};
}

} // namespace

PlaybackResult play_wav_file(const std::filesystem::path& path, const std::string& pcm_device)
{
    if (pcm_device.empty()) {
        return failure("open PCM", pcm_device, "an explicit ALSA PCM name is required");
    }

    std::error_code file_error;
    if (!std::filesystem::is_regular_file(path, file_error)) {
        return failure("open WAV", path.native(),
                       file_error ? file_error.message() : "expected a regular file");
    }

    SF_INFO info{};
    const WavHandle wav(sf_open(path.c_str(), SFM_READ, &info), &sf_close);
    if (!wav) {
        return failure("open WAV", path.native(), sf_strerror(nullptr));
    }
    if (const auto reason = validate_wav_format(info); !reason.empty()) {
        return failure("validate WAV", path.native(), reason);
    }

    const AudioFormat format{static_cast<std::uint32_t>(info.samplerate),
                             static_cast<std::uint16_t>(info.channels)};
    pcm_detail::PcmStream pcm;
    if (auto error = pcm_detail::open_pcm(pcm, pcm_device, SND_PCM_STREAM_PLAYBACK, format);
        !error.empty()) {
        return {std::move(error)};
    }

    auto result = transfer_frames(wav.get(), info, path.native(), pcm.handle.get(), pcm_device,
                                  pcm.period_frames);
    if (!result) {
        snd_pcm_drop(pcm.handle.get());
        return result;
    }
    return {pcm_detail::drain_playback(pcm.handle.get(), pcm_device)};
}

} // namespace ai_robot::audio
