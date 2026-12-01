# F003 — In-memory PCM Audio Technical Handover

**Product verification** APPROVED / PASS · 2026-12-01

**Verified product source** `5ee9cefe7877803a21cce9772557c58ce1de2ad5`

## 1. Purpose and scope

F003 gives the Audio Subsystem a recording it can own in memory and replay. `ai_robot_loopback_pcm` runs one blocking microphone-to-speaker sequence in the same process. It captures five seconds at 48 kHz, closes the capture endpoint, then plays the recording through an explicitly named ALSA PCM with no intermediate application-managed audio file. Capture and playback may name the same route. The standalone playback API supports 44.1 kHz and 48 kHz, each in mono or stereo. The fixed capture format is 48 kHz mono. [Approved requirements](phase1-requirement-design.md#1-feature-understanding)

The application-facing representation is native-endian signed PCM16. One frame contains one sample per channel, in interleaved order (`L0, R0, L1, R1, …` for stereo). Frame count is `samples.size() / channels` after validating channel count and divisibility. The fixed recording contains 240,000 frames and 480,000 sample bytes (468.75 KiB). ALSA plugins can adapt the application format to a physical endpoint. Configurable duration, streaming, simultaneous capture and playback, application format conversion, and AI/manager integration are deferred. [PCM contract](../../../software/src/audio/pcm_audio.hpp) · [Approved sequence diagram](phase2-implementation-design.puml)

## 2. Architecture and interfaces

```text
ai_robot_loopback_pcm
  capture_pcm -> scoped ALSA capture -> owning AudioBuffer
  play_pcm    -> borrowed AudioBuffer -> scoped ALSA playback

F001 WAV playback ─┐
F002 WAV capture  ─┼─> pcm_device: ALSA setup, transfers and teardown
F003 memory PCM   ─┘
```

| Public entry point | Contract |
| --- | --- |
| `ai_robot_loopback_pcm --capture-device <alsa-pcm> --playback-device <alsa-pcm>` | Takes the flags in the displayed order and requires nonempty names. Returns `2` with usage for a malformed invocation, `1` with a stage diagnostic for an operation failure, and `0` after successful playback drain and close. [CLI](../../../software/src/audio/loopback_pcm_main.cpp) |
| `PcmCaptureResult capture_pcm(const std::string& pcm_device)` | An engaged `audio` optional contains the complete owned recording. An empty optional represents a failed capture and is accompanied by the diagnostic. The result's boolean conversion checks engagement. [Public declaration](../../../software/src/audio/pcm_audio.hpp) · [Capture](../../../software/src/audio/pcm_audio.cpp#L69) |
| `PlaybackResult play_pcm(const AudioBuffer& audio, const std::string& pcm_device)` | Borrows the caller's buffer read-only until the blocking call returns. The caller keeps it alive and stable throughout. `PlaybackResult` is true when its diagnostic is empty. [Public declaration](../../../software/src/audio/pcm_audio.hpp) · [Playback](../../../software/src/audio/pcm_audio.cpp#L115) |
| `PlaybackResult play_wav_file(const std::filesystem::path& path, const std::string& pcm_device)` | F001 validates and decodes a nonempty, little-endian RIFF/WAVE or WAVEX PCM16 file in the supported playback formats, then plays it by negotiated period. Uses the same `PlaybackResult`, available through the existing WAV header. [F001 header](../../../software/src/audio/wav_playback.hpp) · [F001 implementation](../../../software/src/audio/wav_playback.cpp) |
| `CaptureResult record_wav_file(const std::filesystem::path& path, const std::string& pcm_device)` | F002 records the shared fixed capture format and frame budget, and publishes a finalized WAV at a new path. `CaptureResult` is true when its diagnostic is empty. [F002 header](../../../software/src/audio/wav_capture.hpp) · [F002 implementation](../../../software/src/audio/wav_capture.cpp) |

`AudioFormat` holds `std::uint32_t sample_rate_hz` and `std::uint16_t channels`. `AudioBuffer` combines that metadata with an owning `std::vector<std::int16_t>`. `PcmCaptureResult` combines `std::optional<AudioBuffer>` and `std::string diagnostic`. The public PCM header uses standard-library types. The private `pcm_detail` layer owns the ALSA types. [Public PCM header](../../../software/src/audio/pcm_audio.hpp) · [Private PCM header](../../../software/src/audio/pcm_device.hpp)

| Implementation function | Responsibility |
| --- | --- |
| `valid_device_name`, `validate_buffer`, `play_buffer` | Reject missing or embedded-NUL PCM names, validate playback format and complete frames, and submit full periods and the optional scratch tail. [Memory adapter](../../../software/src/audio/pcm_audio.cpp) |
| `open_pcm`, `playback_format_error`, `diagnostic` | Open in blocking mode, take scoped ownership, set native S16 interleaved parameters, query the negotiated period, and provide shared format checks and stage/subject/cause formatting. Capture requests 500 ms latency with software resampling disabled. Playback requests 200 ms with it enabled. These are setup requests. Transfer size comes from the negotiated period. [Shared setup](../../../software/src/audio/pcm_device.cpp#L5) |
| `read_frames`, `write_frames` | A read returns one checked positive frame count. A write loop completes the requested block across positive short writes. Both reject negative, zero and excessive transfer counts. [Shared transfers](../../../software/src/audio/pcm_device.cpp#L50) |
| `stop_capture`, `drain_playback`, `close_pcm` | Capture uses `snd_pcm_drop`. Playback uses `snd_pcm_drain` to finish queued audio. Explicit close releases the smart pointer's handle and checks the close result. The `PcmStream` deleter closes a handle still owned on scope exit. [Shared teardown](../../../software/src/audio/pcm_device.cpp#L89) · [RAII handle](../../../software/src/audio/pcm_device.hpp#L14) |

F001 owns file validation, libsndfile decoding and the zero-fill policy in its reusable period buffer. F002 owns destination validation, bounded period-sized WAV writes, finalization/readback and atomic no-replace publication via `StagedWav`. Its CLI ignores `SIGXFSZ` so it can handle an output-limit error and remove the staged file. Both adapters use the shared ALSA operations while retaining their file policies and existing RAII close paths. F003 checks explicit close results for its capture and playback stages. [F001 transfer and drain](../../../software/src/audio/wav_playback.cpp) · [F002 staging and publish](../../../software/src/audio/wav_capture.cpp) · [F002 signal handling](../../../software/src/audio/record_wav_main.cpp)

## 3. Code and data flow

1. **Allocate and acquire.** `main` validates the argument shape. `capture_pcm` validates the name and sizes the vector before opening ALSA. Bounded capture stores one recording allocation. The driver and ALSA plugin may have separate buffers.
2. **Fill the owned recording.** `capture_pcm` reads directly into `samples.data() + captured_frames * channels`. Each request is the smaller of the period and remaining frame budget. It advances by the positive count actually returned. Capture stops with `snd_pcm_drop`, then explicitly closes the PCM.
3. **Transfer ownership.** `return {std::move(audio), {}}` constructs the engaged optional from the local buffer. This moves the vector's allocation into the result without copying the samples. The CLI owns that result while it passes `*capture.audio` by const reference. The capture and playback ALSA handles have separate lifetimes. Capture setup, read, stop or close failure discards the local buffer and leaves the optional disengaged. The CLI then skips playback.
4. **Submit full periods and the tail.** Playback validates the buffer before opening the device. It checks that the negotiated `period_frames * channels` fits the vector limit. Complete periods use pointers into the original samples. For a partial final period, `play_buffer` allocates one zero-initialized scratch period before submitting data and copies the remaining samples into its beginning. For `N` frames and period `P`, the added frames equal `(P - N % P) % P`. An aligned clip adds zero frames. The owned recording and its format fields are preserved.
5. **Finish or unwind.** For each positive ALSA write of `w` frames, the shared loop advances its sample pointer by `w * channels` and subtracts `w` from pending frames. A transfer failure attempts a drop and preserves the primary diagnostic. A failed drain also attempts a drop. On success, `play_pcm` checks drain and close before returning. Scoped handles and vectors clean up wherever ownership remains. A playback failure can occur after some audio has already been heard. [Loopback CLI](../../../software/src/audio/loopback_pcm_main.cpp) · [Memory flow](../../../software/src/audio/pcm_audio.cpp) · [Shared operations](../../../software/src/audio/pcm_device.cpp)

**Accepted exception-safety limit.** Both PCM vector allocation handlers catch `std::bad_alloc` and construct a stage-specific diagnostic. That string can also allocate. Under sustained exhaustion, a further exception can escape. The CLI handles returned failures as exit `1` and has no exception catch boundary. RAII releases retained ownership when the stack unwinds. This limitation is accepted for the MVP and is relevant when designing AudioManager and common error handling. [Finding F003-4A-02](phase4-verification-report.md#findings)

## 4. Build, run and reproduce

These procedures are for a future authorized run. The recorded verification used native Linux in WSL and Pi 3 Model B with Bookworm `armhf`. Phase 5 prepared the instructions from source and the retained execution procedure. It did not run a build, test or target command.

### Linux host

Use a C++17 compiler, CMake 3.16 or later, a build tool, ALSA development headers/library and Python 3 for native CTest. On Ubuntu the ALSA development package is `libasound2-dev`. Enable the WAV targets when checking legacy behavior, and provide `pkg-config` and `libsndfile1-dev` for those builds. All audio options default OFF, so a fresh default M0 build has no audio dependencies. [CMake](../../../CMakeLists.txt)

From the repository root, configure a fresh or dedicated loopback build directory. The software ALSA fixture needs no sound card.

```bash
f003_host_build=build-f003-host
cmake -S . -B "$f003_host_build" -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON \
    -DAI_ROBOT_ENABLE_AUDIO_LOOPBACK=ON
cmake --build "$f003_host_build" --parallel
ctest --test-dir "$f003_host_build" -V --no-tests=error -R '^audio_loopback$'
readelf -d "$f003_host_build/ai_robot_loopback_pcm"
ldd "$f003_host_build/ai_robot_loopback_pcm"
```

The existing host suite compares the 480,000-byte generated capture source with the playback sink, exercises the four-format and boundary matrix, and checks invalid inputs and failure isolation. For the combined regression, enable `AI_ROBOT_ENABLE_AUDIO_PLAYBACK`, `AI_ROBOT_ENABLE_AUDIO_CAPTURE` and `AI_ROBOT_ENABLE_AUDIO_LOOPBACK` in a separate build directory and run all five CTest entries under an ordinary unprivileged user. The F002 default-`SIGXFSZ` check in Phase 4 is separate from the existing capture CTest. [Host fixture](../../../tests/pcm_audio_test.py) · [Phase 4 native results](phase4-verification-report.md#g01--build-isolation-and-wav-host-regression--pass)

### Standalone short-write and EPIPE check from a fresh checkout

Use GNU linker wrapping and the Linux host build above with `BUILD_TESTING=ON`. This procedure uses the committed [standalone test](../../../tests/pcm_write_boundary_test.cpp), the existing Python [file PCM helper](../../../tests/pcm_audio_test.py), and the existing [independent period probe](../../../tests/pcm_audio_test_driver.cpp). It creates its ALSA configuration and raw sink afresh, without requiring a saved Phase 4 build or runner. Run from the repository root after the host build using Bash.

```bash
(
    set -euo pipefail
    f003_host_build=$(realpath build-f003-host)
    f003_fixture=$(mktemp -d /tmp/f003-write.XXXXXXXX)
    printf 'Fixture and output directory %s\n' "$f003_fixture"

    c++ -std=c++17 -Wall -Wextra -Wpedantic -Werror -Isoftware/src/audio \
        tests/pcm_write_boundary_test.cpp "$f003_host_build/libai_robot_pcm_audio.a" \
        "$f003_host_build/libai_robot_pcm_device.a" -Wl,--wrap=snd_pcm_writei \
        -lasound -o "$f003_fixture/pcm_write_boundary_test"

    PYTHONDONTWRITEBYTECODE=1 PYTHONPATH=tests python3 - "$f003_fixture" <<'PY'
from pathlib import Path
import sys
from pcm_audio_test import playback_pcm

fixture = Path(sys.argv[1])
(fixture / "alsa.conf").write_text(
    "pcm.test_null { type null }\n" + playback_pcm("test_write", fixture / "output.raw"),
    encoding="utf-8",
)
PY

    export ALSA_CONFIG_PATH="$f003_fixture/alsa.conf"
    f003_period=$("$f003_host_build/ai_robot_pcm_test_driver" period test_write 48000 2)
    timeout 10s "$f003_fixture/pcm_write_boundary_test" test_write \
        "$f003_fixture/output.raw" "$f003_period"
)
```

The linker resolves calls to `snd_pcm_writei` from the linked PCM implementation to `__wrap_snd_pcm_writei` in the test executable. `__real_snd_pcm_writei` forwards to ALSA. The test makes the first request deliver two real stereo frames, then checks the remaining write counts, generated PCM bytes, exact zero padding and caller buffer preservation. It repeats with `-EPIPE` after the first two frames and requires the expected stage/device/cause, no further write, unchanged input and a successful same-process reopen with byte-exact playback. Test exit `0` requires both sets of assertions to pass. Exit `77` reports an unsuitable fixture or a first real write that did not establish the controlled transfer. The recorded call counts confirm the application-visible error path in the host fixture. Hardware XRUN recovery remains deferred. [Accepted G02 results](phase4-verification-report.md#g02--f003-host-pcm-integrity-and-failures--pass)

### ARM build and target run

Use the existing GNU armhf toolchain with the Pi's compatible Bookworm sysroot and the target ALSA development package. Set `f003_sysroot` to that sysroot path on the build host. [ARM cross-compilation guide](../../project/arm-cross-compilation.md) · [Toolchain definition](../../../tools/cmake/arm-linux-gnueabihf.cmake)

```bash
bash tools/scripts/build-armhf.sh --sysroot "$f003_sysroot" \
    --build-dir build-f003-armhf --target ai_robot_loopback_pcm -- \
    -DAI_ROBOT_ENABLE_AUDIO_LOOPBACK=ON
arm-linux-gnueabihf-readelf -h -A -l -d build-f003-armhf/ai_robot_loopback_pcm
sha256sum build-f003-armhf/ai_robot_loopback_pcm
```

For deployment, set `f003_pi` to a trusted SSH alias or `user@host`, and `f003_remote` to a new absolute destination path inside an existing writable directory on the Pi. Preview the transfer, then use `--execute` once authorized. Compare the local and remote SHA-256. The historical accepted artifact was ELF32 ARM hard-float with interpreter `/lib/ld-linux-armhf.so.3`. [Deploy script](../../../tools/scripts/deploy.sh) · [Artifact identities](phase4-verification-report.md#5-4b-execution-evidence)

```bash
bash tools/scripts/deploy.sh --dry-run build-f003-armhf/ai_robot_loopback_pcm \
    "$f003_pi" "$f003_remote"
bash tools/scripts/deploy.sh --execute build-f003-armhf/ai_robot_loopback_pcm \
    "$f003_pi" "$f003_remote"
sha256sum build-f003-armhf/ai_robot_loopback_pcm
ssh -o StrictHostKeyChecking=yes "$f003_pi" "sha256sum -- '$f003_remote'"
ssh -o StrictHostKeyChecking=yes "$f003_pi" "ldd '$f003_remote'"
```

In an authorized Pi session, use `arecord -l` and `aplay -l` to confirm the route in both directions. Set `f003_binary` to the absolute deployed executable path and run from a separate, private, initially empty working directory. Speak a short recognizable phrase ending in a distinctive word within the five-second capture window. On the verified WM8960 setup, the command was equivalent to the following.

```bash
f003_pcm='plughw:CARD=wm8960soundcard,DEV=0'
timeout -k 2s 20s "$f003_binary" \
    --capture-device "$f003_pcm" --playback-device "$f003_pcm"
```

A successful run exits `0` with empty application streams. Confirm sequential audible replay, normal pace and an intact ending. For the Phase 4 syscall check, insert `strace -qq -ttt -y -e trace=%file,close,ioctl,memfd_create -o "$f003_trace"` after the timeout arguments and set `f003_trace` outside the application work directory. The trace can show device drop, close, open, drain and filesystem activity for that run. An external timeout bounds the test because a blocking ALSA call can stall. [Target procedure and listening evidence](phase4-verification-report.md#g03--fresh-pi-in-memory-loopback--pass)

## 5. Verification, decisions and lessons

| Approved group | Historical evidence and scope |
| --- | --- |
| G01 · Build isolation and WAV host regression | **PASS.** Default, playback-only, capture-only, loopback-only and all-on CTest counts were 1/1, 3/3, 2/2, 2/2 and 5/5. The F001 format, byte, tail and negative checks passed. F002 matched the generated capture bytes and preserved no-clobber and cleanup behavior. The separate default-`SIGXFSZ` regression returned exit 1 with the WAV stage and file-size cause and left the output directory empty. Native and ARM ELF checks and startup loader listings supported dependency isolation. [G01 evidence](phase4-verification-report.md#g01--build-isolation-and-wav-host-regression--pass) |
| G02 · Host PCM and returned write failure | **PASS.** The loopback sink matched the 480,000-byte fixture, and all four formats matched aligned, partial and one-frame byte/padding oracles with unchanged buffers. The controlled stereo test observed `P = 2400`, then a two-frame return and a 2,398-frame continuation, matching the full 28,800-byte expected sink. Injected `-EPIPE` produced the expected diagnostic and successful normal playback on the same PCM in the process. [G02 evidence](phase4-verification-report.md#g02--f003-host-pcm-integrity-and-failures--pass) |
| G03 · Fresh Pi loopback | **PASS.** The deployed binary matched the reviewed hash. The trace showed capture drop and close before playback opened, successful drain and close, and no intermediate application-managed audio file for the traced run. **ENGINEER_PROVIDED** The replay of “Robot check, violet” was clear and complete. [G03 evidence](phase4-verification-report.md#g03--fresh-pi-in-memory-loopback--pass) |
| G04 · Updated F001/F002 Pi WAV regression | **PASS.** The WAV had 240,000 mono PCM16 frames, 480,000 readable PCM bytes and the same hash before and after replay. **ENGINEER_PROVIDED** The “lantern” ending was clear and the original `Front_Center.wav` retained its final “-ter.” [G04 evidence](phase4-verification-report.md#g04--updated-f001f002-pi-wav-regression--pass) |

- **Build, link and runtime are distinct observations.** CMake discovers libsndfile for the WAV options. F003 uses ALSA, and `DT_NEEDED` and startup `ldd` outputs show no F003 libsndfile dependency. The Pi trace did open `libsndfile.so.1` read-only during ALSA configuration. **INFERRED** The ALSA/PulseAudio configuration explains the observed load. The exact runtime dependency chain remains inferred. The Engineer accepted the observed behavior under F003-4A-01 and approved the executable/startup scope. [Finding and disposition](phase4-verification-report.md#4-4a-engineer-decision-gate)
- **Use evidence matched to the risk.** F001's earlier clipped ending motivated padding an incomplete final period and draining. The historical fixture played to completion under the updated shared path. The original clipping mechanism remains unknown. Host byte comparisons establish the application sample stream. Listening establishes audible completion on the tested Pi route. Syscall order establishes the observed resource lifecycle. [F001 ending investigation](../F001-audio-playback/phase3-execution-debug.md) · [Phase 4 results](phase4-verification-report.md#5-4b-execution-evidence)
- **Separate runner failures from product behavior.** Phase 3 recovered from key-only SSH rejection using approved interactive authentication. A Windows terminal status differed from the final run's status. The saved Pi exit status, empty streams and matching copied trace digest established the actual final application result. The Phase 4 wrapper compile initially exposed a signedness comparison in the test driver. The corrected test-only build and the measured assertions are the accepted run. [Phase 3 incidents](phase3-execution-debug.md#4-operational-incidents) · [Phase 4 wrapper evidence](phase4-verification-report.md#g02--f003-host-pcm-integrity-and-failures--pass)
- **DEFERRED** Sustained OOM injection, positive short reads, zero or excessive transfer injection, separate stop/drain/close fault injection, broader format/device coverage and acoustic measurement were accepted deferrals. F003-4A-03 is verified within the approved write-wrapper scope. [Accepted limitations and deferrals](phase4-verification-report.md#6-final-assessment--handoff)

## 6. Maintenance and extension

- Preserve the owner for as long as any synchronous or future consumer needs the samples. If ownership crosses a future asynchronous boundary, establish who moves or retains it and when it can be freed. Keep ASR backend requirements and future conversion decisions outside the fixed capture contract until their input format is known.
- When modifying ALSA transfers, track counts in frames and offsets in samples. Keep the stage diagnostic and resource release order. Exercise the standalone write boundary and existing F001/F002/F003 fixtures if the shared layer changes under future authorization.
- Keep memory playback padding in scratch storage and WAV padding in the file adapter. Changes to WAV validation, atomic publication or signal policy belong with the WAV adapters and their regression coverage. A future AudioManager can compose the existing synchronous calls without a whole-buffer WAV adapter or an application ring buffer. An application ring buffer becomes relevant when producer and consumer timing must be decoupled. [Architecture and roadmap](../../project/ai-robot-architecture-and-roadmap.md#3-audio-subsystem)

## References

[Feature overview](overview.md) · [Phase 1 requirements and design](phase1-requirement-design.md) · [Phase 2 implementation](phase2-implementation-build.md) · [Sequence diagram](phase2-implementation-design.puml) · [Phase 3 execution](phase3-execution-debug.md) · [Phase 4 verification](phase4-verification-report.md) · [Phase 5 mastery review](phase5-engineering-mastery.md)
