#pragma one

#include <filesystem>
#include <string>
#include <alsa/asoundlib.h>
#include <sndfile.h>

using namespace std;
using WavHandle = unique_ptr<SNDFILE, decltype(&sf_close)>;
using PcmHandle = unique_ptr<snd_pcm_t, decltype(&snd_pcm_close)>;

namespace ai_robot::audio
{

    struct PlaybackResult
    {
        string diagnostic;
        explicit operator bool() const noexcept
        {
            return diagnostic.empty();
        }
    };

    PlaybackResult playback_wav_file(const filesystem::path &path, SF_INFO *info, WavHandle *wav);
    PlaybackResult write_frames(snd_pcm_t *pcm, const short *next, snd_pcm_uframes_t pending, int channels);
    PlaybackResult transfer_frame(SNDFILE *wav, snd_pcm_t *pcm, const SF_INFO &info, snd_pcm_uframes_t period_frames);
    PlaybackResult playback_pcm(const string &pcm_device, const SF_INFO *info, PcmHandle *pcm, snd_pcm_uframes_t &period_frames);
    PlaybackResult failure(const char *stage, const string &subject, const string &reason);
}