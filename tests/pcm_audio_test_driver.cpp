#include "pcm_audio.hpp"

#include <alsa/asoundlib.h>

#include <cstdint>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

using ai_robot::audio::AudioBuffer;
using ai_robot::audio::capture_pcm;
using ai_robot::audio::play_pcm;

void require(bool condition, const std::string& message)
{
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void check_alsa(int status)
{
    if (status < 0) {
        throw std::runtime_error(snd_strerror(status));
    }
}

void print_period(const char* device, unsigned int rate, unsigned int channels)
{
    // Query the independently opened test device to avoid deriving padding from product output.
    snd_pcm_t* handle = nullptr;
    check_alsa(snd_pcm_open(&handle, device, SND_PCM_STREAM_PLAYBACK, 0));
    const std::unique_ptr<snd_pcm_t, decltype(&snd_pcm_close)> pcm(handle, &snd_pcm_close);
    check_alsa(snd_pcm_set_params(pcm.get(), SND_PCM_FORMAT_S16, SND_PCM_ACCESS_RW_INTERLEAVED,
                                 channels, rate, 1, 200'000));
    snd_pcm_uframes_t buffer = 0;
    snd_pcm_uframes_t period = 0;
    check_alsa(snd_pcm_get_params(pcm.get(), &buffer, &period));
    require(period > 1, "test PCM requires a period greater than one frame");
    std::cout << period << '\n';
}

void verify_api()
{
    const auto capture = capture_pcm("test_capture");
    require(capture && capture.diagnostic.empty(), capture.diagnostic);
    require(capture.audio->format.sample_rate_hz == 48'000 && capture.audio->format.channels == 1 &&
                capture.audio->samples.size() == 240'000,
            "expected a complete 48 kHz mono capture with 240,000 samples");
    const auto failed = capture_pcm("test_capture_error");
    require(!failed.audio && failed.diagnostic.find("read PCM") == 0,
            "capture read failure did not return an absent result and a read diagnostic");

    const AudioBuffer valid{{48'000, 1}, {1}};
    for (const auto& name : {std::string(), std::string("test_null\0suffix", 16)}) {
        const auto invalid_capture = capture_pcm(name);
        require(!invalid_capture.audio && invalid_capture.diagnostic.find("open PCM") == 0,
                "capture accepted an invalid device name");
        const auto invalid_playback = play_pcm(valid, name);
        require(!invalid_playback && invalid_playback.diagnostic.find("open PCM") == 0,
                "playback accepted an invalid device name");
    }

    const struct {
        AudioBuffer audio;
        const char* diagnostic;
    } cases[] = {
        {{{48'000, 1}, {}}, "no audio frames"},
        {{{48'000, 0}, {1}}, "unsupported channel count"},
        {{{48'000, 3}, {1, 2, 3}}, "unsupported channel count"},
        {{{32'000, 1}, {1}}, "unsupported sample rate"},
        {{{48'000, 2}, {1}}, "mid-frame"},
    };
    for (const auto& test : cases) {
        const auto result = play_pcm(test.audio, "test_missing");
        require(!result && result.diagnostic.find("validate PCM buffer") == 0 &&
                    result.diagnostic.find(test.diagnostic) != std::string::npos,
                "invalid buffer did not fail validation before ALSA open");
    }
}

void play_and_check_unchanged(const char* device, std::uint32_t rate,
                              std::uint16_t channels, std::size_t frames)
{
    AudioBuffer audio{{rate, channels}, std::vector<std::int16_t>(frames * channels)};
    for (std::size_t index = 0; index < audio.samples.size(); ++index) {
        audio.samples[index] = static_cast<std::int16_t>(static_cast<int>((index * 257) % 32'749) - 16'374);
    }
    const AudioBuffer original = audio;
    const auto result = play_pcm(audio, device);
    require(static_cast<bool>(result), result.diagnostic);
    require(audio.samples == original.samples &&
                audio.format.sample_rate_hz == original.format.sample_rate_hz &&
                audio.format.channels == original.format.channels,
            "playback changed the input buffer");
}

} // namespace

int main(int argc, char* argv[])
{
    try {
        if (argc == 2 && std::string_view(argv[1]) == "api") {
            verify_api();
        } else if (argc == 5 && std::string_view(argv[1]) == "period") {
            print_period(argv[2], std::stoul(argv[3]), std::stoul(argv[4]));
        } else if (argc == 6 && std::string_view(argv[1]) == "play") {
            play_and_check_unchanged(argv[2], std::stoul(argv[3]), std::stoul(argv[4]), std::stoul(argv[5]));
        } else {
            throw std::runtime_error("invalid test driver arguments");
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
