#include "a_playback.hpp"
#include <algorithm>
#include <cstdint>
#include <limits>
#include <memory>
#include <new>
#include <system_error>
#include <vector>
#include <iostream>
#include <string_view>
#include <alsa/asoundlib.h>
#include <sndfile.h>

using namespace ai_robot::audio;

#define FILE_PATH "/usr/share/sounds/alsa/Front_Center.wav"
#define DEVICE_NAME "plughw:CARD=wm8960soundcard,DEV=0"

constexpr int max_channels = 2;
constexpr unsigned int pcm_latency_us = 200'000;

int main()
{
    SF_INFO info{};

    WavHandle wav(nullptr, &sf_close);
    PcmHandle pcm(nullptr, &snd_pcm_close);

    snd_pcm_uframes_t period_frames = 0;
    PlaybackResult result{};

    // Phase 1: Open WAV
    result = playback_wav_file(FILE_PATH, &info, &wav);
    if (!result)
    {
        cerr << result.diagnostic << endl;
        return 1;
    }

    // Phase 2: Configure PCM
    result = playback_pcm(DEVICE_NAME, &info, &pcm, period_frames);
    if (!result)
    {
        cerr << result.diagnostic << endl;
        return 1;
    }

    // Phase 3: Transfer
    result = transfer_frame(wav.get(), pcm.get(), info, period_frames);
    if (!result)
    {
        cerr << result.diagnostic << endl;
        return 1;
    }

    auto status = snd_pcm_drain(pcm.get());
    if (status < 0) {
        snd_pcm_drop(pcm.get());
        cerr << "pcm drain error" << endl;
        return 1;
    }

    return 0;
}

namespace ai_robot::audio
{
PlaybackResult write_frames(snd_pcm_t *pcm, const short *next, snd_pcm_uframes_t pending, int channels)
{
    while (pending > 0)
    {
        const snd_pcm_sframes_t written = snd_pcm_writei(pcm, next, pending);
        if (written < 0)
        {
            return failure("write PCM", "write_frames", snd_strerror(static_cast<int>(written)));
        }

        if (written == 0)
        {
            return failure("write PCM", "write_frames", "write made no progress");
        }
        // ALSA counts frames, but the interleaved buffer advances in samples.
        next += written * channels;
        pending -= static_cast<snd_pcm_uframes_t>(written);
    }
    return {};
}

PlaybackResult transfer_frame(SNDFILE *wav, snd_pcm_t *pcm, const SF_INFO &info, snd_pcm_uframes_t period_frames)
{
    if (wav == nullptr || pcm == nullptr)
    {
        return failure("check parameter", "transfer_frame", "Invalid parameters");
    }

    const auto channels = static_cast<size_t>(info.channels);
    vector<short> samples;
    if (period_frames > static_cast<uintmax_t>(numeric_limits<sf_count_t>::max()) ||
        period_frames > samples.max_size() / channels)
    {
        return failure("read PCM parameters", "transfer_frame", "negotiated period is too large");
    }

    const auto chunk_frames = static_cast<sf_count_t>(period_frames);
    try
    {
        samples.resize(static_cast<size_t>(period_frames) * channels);
    }
    catch (const bad_alloc &)
    {
        return failure("allocate PCM chunk", "transfer_frame", "insufficient memory for negotiated period");
    }

    sf_count_t unread = info.frames;
    while (unread > 0)
    {
        const sf_count_t requested = min(unread, chunk_frames);
        const sf_count_t decoded = sf_readf_short(wav, samples.data(), requested);
        if (sf_error(wav) != SF_ERR_NO_ERROR)
        {
            return failure("read WAV", "transfer_frame", sf_strerror(wav));
        }

        if (decoded != requested)
        {
            return failure("read WAV", "transfer_frame", "unexpected end of audio data");
        }

        if (decoded < chunk_frames)
        {
            const auto decoded_samples = static_cast<size_t>(decoded) * channels;
            fill(samples.data() + decoded_samples, samples.data() + samples.size(), 0);
        }

        auto result = write_frames(pcm, samples.data(), period_frames, info.channels);
        if (!result) {
            return result;
        }
        unread -= decoded;
    }

    return {};
}

PlaybackResult playback_pcm(const string &pcm_device, const SF_INFO *info, PcmHandle *pcm, snd_pcm_uframes_t &period_frames)
{
    snd_pcm_t *handle = nullptr;
    snd_pcm_uframes_t buffer_frames = 0;

    if (info == nullptr || pcm == nullptr)
    {
        return failure("check parameter", pcm_device, "Invalid parameters");
    }

    /* verify device name */
    if (pcm_device.empty())
    {
        return failure("open PCM", pcm_device, "the pcm device name invalid");
    }

    int status = snd_pcm_open(&handle, pcm_device.c_str(), SND_PCM_STREAM_PLAYBACK, 0);
    if (status < 0)
    {
        return failure("open PCM", pcm_device, snd_strerror(status));
    }

    /* Set PCM parameter */
    pcm->reset(handle);
    status = snd_pcm_set_params(pcm->get(), SND_PCM_FORMAT_S16, SND_PCM_ACCESS_RW_INTERLEAVED,
                                static_cast<unsigned int>(info->channels), static_cast<unsigned int>(info->samplerate),
                                1, pcm_latency_us);
    if (status < 0)
    {
        return failure("configure PCM", pcm_device, snd_strerror(status));
    }

    /* Get PCM parameter */
    status = snd_pcm_get_params(pcm->get(), &buffer_frames, &period_frames);
    if (status < 0)
    {
        return failure("read PCM parameter", pcm_device, snd_strerror(status));
    }

    if (period_frames == 0)
    {
        return failure("read PCM parameters", pcm_device, "negotiated period is zero");
    }

    return {};
}

PlaybackResult playback_wav_file(const filesystem::path &path, SF_INFO *info, WavHandle *wav)
{
    error_code file_err;

    if (info == nullptr || wav == nullptr)
    {
        return failure("check parameter", path.native(), "Invalid parameters");
    }

    /* verify wav file path */
    if (!filesystem::is_regular_file(path, file_err))
    {
        return failure("open WAV file", path.native(), "file not found");
    }

    /* open wav file */
    wav->reset(sf_open(path.c_str(), SFM_READ, info));
    if (!*wav)
    {
        return failure("open WAV", path.native(), sf_strerror(nullptr));
    }

    /* validate format */
    // wav or wavex
    if (((info->format & SF_FORMAT_TYPEMASK) != SF_FORMAT_WAV) && ((info->format & SF_FORMAT_TYPEMASK) != SF_FORMAT_WAVEX))
    {
        return failure("validate format", path.native(), "file is not wav or wavex");
    }

    // little endian
    if ((info->format & SF_FORMAT_ENDMASK) == SF_ENDIAN_BIG)
    {
        return failure("validate format", path.native(), "expected is little endian");
    }

    // PCM 16
    if ((info->format & SF_FORMAT_SUBMASK) != SF_FORMAT_PCM_16)
    {
        return failure("validate format", path.native(), "expected is pcm 16");
    }

    // channel
    if ((info->channels != 1) && (info->channels != max_channels))
    {
        return failure("validate format", path.native(), "unsupported channel count " + to_string(info->channels));
    }

    // sample rate
    if ((info->samplerate != 44100) && (info->samplerate != 48000))
    {
        return failure("validate format", path.native(), "unsupported sample rate " + to_string(info->samplerate));
    }

    // num of frame
    if (info->frames <= 0)
    {
        return failure("validate format", path.native(), "WAV contains no audio frames");
    }

    return {};
}

PlaybackResult failure(const char *stage, const std::string &subject, const std::string &reason)
{
    return {std::string(stage) + " '" + subject + "': " + reason};
}

} // namespace ai_robot::audio