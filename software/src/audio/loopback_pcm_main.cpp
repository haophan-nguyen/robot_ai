#include "pcm_audio.hpp"
#include <iostream>
#include <string_view>

int main(int argc, char* argv[])
{
    if (argc != 5 || std::string_view(argv[1]) != "--capture-device" || !argv[2][0] ||
        std::string_view(argv[3]) != "--playback-device" || !argv[4][0]) {
        std::cerr << "Usage: ai_robot_loopback_pcm --capture-device <alsa-pcm> --playback-device <alsa-pcm>\n";
        return 2;
    }

    const auto capture = ai_robot::audio::capture_pcm(argv[2]);
    if (!capture) {
        std::cerr << capture.diagnostic << '\n';
        return 1;
    }

    const auto playback = ai_robot::audio::play_pcm(*capture.audio, argv[4]);
    if (!playback) {
        std::cerr << playback.diagnostic << '\n';
        return 1;
    }
    return 0;
}
