#include "pcm_audio.hpp"
#include <alsa/asoundlib.h>

#include <cerrno>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using ai_robot::audio::AudioBuffer;

enum class WriteMode { normal, short_first, fail_after_short };

struct WriteCall {
    snd_pcm_uframes_t requested;
    snd_pcm_sframes_t returned;
};

WriteMode mode = WriteMode::normal;
std::vector<WriteCall> calls;

void require(bool condition, const std::string& failure)
{
    if (!condition) {
        throw std::runtime_error(failure);
    }
}

void require_preserved(const AudioBuffer& audio, const AudioBuffer& original)
{
    require(audio.format.sample_rate_hz == original.format.sample_rate_hz &&
                audio.format.channels == original.format.channels &&
                audio.samples == original.samples,
            "playback changed the input samples or metadata");
}

ai_robot::audio::PlaybackResult play(const char* label, WriteMode next_mode,
                                    const AudioBuffer& audio, const std::string& device)
{
    mode = next_mode;
    calls.clear();
    const auto result = ai_robot::audio::play_pcm(audio, device);
    std::cout << label << '\n';
    for (const auto& call : calls) {
        std::cout << "  requested " << call.requested << ", returned " << call.returned << '\n';
    }
    if (!result) {
        std::cout << "  " << result.diagnostic << '\n';
    }
    return result;
}

void require_sink(const char* sink_path, const std::string& expected)
{
    std::ifstream sink(sink_path, std::ios::binary);
    require(sink.is_open(), "cannot open the ALSA raw sink");
    const std::string recorded{std::istreambuf_iterator<char>(sink), std::istreambuf_iterator<char>()};
    std::cout << "  raw bytes: expected " << expected.size() << ", recorded " << recorded.size() << '\n';
    require(recorded == expected, "sink PCM or final-period padding differed from the fixture");
}

} // namespace

extern "C" snd_pcm_sframes_t __real_snd_pcm_writei(snd_pcm_t*, const void*, snd_pcm_uframes_t);

extern "C" snd_pcm_sframes_t __wrap_snd_pcm_writei(snd_pcm_t* pcm, const void* samples,
                                                 snd_pcm_uframes_t requested)
{
    snd_pcm_sframes_t written;
    if (mode == WriteMode::fail_after_short && !calls.empty()) {
        written = -EPIPE;
    } else {
        const auto forwarded = mode != WriteMode::normal && calls.empty() && requested > 2
                                   ? snd_pcm_uframes_t{2}
                                   : requested;
        written = __real_snd_pcm_writei(pcm, samples, forwarded);
    }
    calls.push_back({requested, written});
    return written;
}

int main(int argc, char* argv[])
{
    try {
        require(argc == 4, "usage: pcm_write_boundary_test <alsa-pcm> <raw-sink-path> <period-frames>");
        const std::string device = argv[1];
        const auto period = std::stoul(argv[3]);
        if (period <= 2) {
            std::cerr << "BLOCKED: the independent period must exceed two frames\n";
            return 77;
        }

        constexpr std::size_t channels = 2;
        const auto period_result = static_cast<snd_pcm_sframes_t>(period);
        const auto frames = 2 * period + 1;
        AudioBuffer audio{{48'000, channels}, {}};
        audio.samples.reserve(frames * channels);
        for (std::size_t frame = 0; frame < frames; ++frame) {
            const auto sample = static_cast<std::int16_t>(frame % 16'000 + 1);
            audio.samples.push_back(-sample);
            audio.samples.push_back(sample);
        }
        const AudioBuffer original = audio;
        std::string expected(reinterpret_cast<const char*>(original.samples.data()),
                             original.samples.size() * sizeof(std::int16_t));
        expected.append((period - 1) * channels * sizeof(std::int16_t), '\0');
        std::cout << "48,000 Hz stereo, independent period " << period << ", input " << frames << " frames\n";

        const auto shortened = play("positive short first write", WriteMode::short_first, audio, device);
        if (calls.empty() || calls.front().returned != 2) {
            std::cerr << "BLOCKED: the first real ALSA write did not establish a two-frame transfer\n";
            return 77;
        }
        require(static_cast<bool>(shortened), shortened.diagnostic);
        require(calls.size() == 4 && calls[0].requested == period &&
                    calls[1].requested == period - 2 && calls[1].returned == period_result - 2 &&
                    calls[2].requested == period && calls[2].returned == period_result &&
                    calls[3].requested == period && calls[3].returned == period_result,
                "write counts differed from the expected remainder, full period and padded tail");
        require_preserved(audio, original);
        require_sink(argv[2], expected);
        std::cout << "PASS: exact short-write continuation, PCM and padding, input preserved\n";

        const auto failed = play("EPIPE after two frames", WriteMode::fail_after_short, audio, device);
        require(calls.size() == 2 && calls[0].requested == period && calls[0].returned == 2 &&
                    calls[1].requested == period - 2 && calls[1].returned == -EPIPE,
                "the write loop did not stop at the injected error after two frames");
        const auto diagnostic = "write PCM '" + device + "': " + snd_strerror(-EPIPE);
        require(!failed && failed.diagnostic == diagnostic, "expected the injected write diagnostic");
        require_preserved(audio, original);

        const auto reopened = play("normal playback on the same PCM in this process",
                                   WriteMode::normal, audio, device);
        require(static_cast<bool>(reopened), reopened.diagnostic);
        require_preserved(audio, original);
        require_sink(argv[2], expected);
        std::cout << "PASS: EPIPE propagated without another write, input preserved, PCM reopened\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
