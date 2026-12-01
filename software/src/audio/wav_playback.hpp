#pragma once

#include "pcm_audio.hpp"

#include <filesystem>
#include <string>

namespace ai_robot::audio {

PlaybackResult play_wav_file(const std::filesystem::path& path, const std::string& pcm_device);

} // namespace ai_robot::audio
