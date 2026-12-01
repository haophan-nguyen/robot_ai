# Phase 2 — Implementation & Build Report

**F003 — In-memory PCM Audio · APPROVED / PASS · 2026-12-01**

## 1. Scope & implementation

The Engineer approved D1–D3 and authorized Phase 2. Implementation covers R1–R5 in the [approved Phase 1 design](phase1-requirement-design.md).

- `ai_robot_loopback_pcm --capture-device <alsa-pcm> --playback-device <alsa-pcm>` performs one capture followed by one playback. `capture_pcm` fills one pre-sized vector with 240,000 mono PCM16 frames at 48 kHz and returns ownership after stopping and closing capture. `play_pcm` borrows a `const AudioBuffer&`, submits complete periods directly, and uses a zero-filled scratch period for a partial tail. The memory APIs report explicit close errors after successful stop or drain. [PCM contract](../../../software/src/audio/pcm_audio.hpp) · [Memory implementation](../../../software/src/audio/pcm_audio.cpp) · [CLI](../../../software/src/audio/loopback_pcm_main.cpp)
- Both WAV adapters use the shared ALSA setup, transfer and stop or drain functions. The F001 playback result type retains its definition and remains available through `wav_playback.hpp`. F001 still validates before opening the PCM and pads its final partial period. F002 still checks and publishes a staged WAV atomically, with `SIGXFSZ` handling in the recorder CLI. Both keep their original setup parameters, scoped cleanup and public signatures. [ALSA helper source](../../../software/src/audio/pcm_device.cpp) · [F001 adapter](../../../software/src/audio/wav_playback.cpp) · [F002 adapter](../../../software/src/audio/wav_capture.cpp) · [F002 CLI](../../../software/src/audio/record_wav_main.cpp)
- `AI_ROBOT_ENABLE_AUDIO_LOOPBACK` is Linux-only and defaults OFF. The loopback executable links against ALSA through the reusable `ai_robot_pcm_audio` target. libsndfile discovery and linkage are confined to the WAV executables. [CMake configuration](../../../CMakeLists.txt)

## 2. Build

### ARM cross-build

**PASS.** Ubuntu 22.04 WSL, GNU armhf C++ 11.4.0, and the existing Raspberry Pi OS Bookworm armhf sysroot previously selected in `build-armhf/CMakeCache.txt`. CMake resolved target ALSA 1.2.8 from that sysroot. The existing script built Release with native tests disabled. [ARM toolchain guide](../../project/arm-cross-compilation.md) · [ARM build and inspection log](../../../build-f003-phase2/armhf.log)

```bash
sysroot="$(sed -n 's/^AI_ROBOT_ARMHF_SYSROOT:PATH=//p' build-armhf/CMakeCache.txt)"
bash tools/scripts/build-armhf.sh --sysroot "$sysroot" \
    --build-dir build-f003-phase2/armhf --target ai_robot_loopback_pcm -- \
    -DAI_ROBOT_ENABLE_AUDIO_LOOPBACK=ON
```

The combined ARM build also produced M0 and both WAV executables. The loopback artifacts from both builds were byte-identical. [Combined ARM build log](../../../build-f003-phase2/armhf-all.log)

```bash
bash tools/scripts/build-armhf.sh --sysroot "$sysroot" \
    --build-dir build-f003-phase2/armhf-all -- \
    -DAI_ROBOT_ENABLE_AUDIO_LOOPBACK=ON \
    -DAI_ROBOT_ENABLE_AUDIO_PLAYBACK=ON -DAI_ROBOT_ENABLE_AUDIO_CAPTURE=ON
```

## 3. ELF evidence

**PASS.** `file` identified an ELF32 little-endian ARM EABI5 PIE. `arm-linux-gnueabihf-readelf -h -A -l -d -V` confirmed hard-float flags `0x5000400`, ARMv7-A, VFPv3-D16, VFP register arguments and interpreter `/lib/ld-linux-armhf.so.3`. Direct dependencies are `libasound.so.2`, `libstdc++.so.6`, `libgcc_s.so.1`, `libc.so.6` and `ld-linux-armhf.so.3`. The dependency list contains no libsndfile. [Full ELF output](../../../build-f003-phase2/armhf.log)

**SHA-256** `f1baa6db45abf2aecabe4e8445f63a261619a82de06b79571e59b081be443c7c`. [ARM loopback executable](../../../build-f003-phase2/armhf/ai_robot_loopback_pcm)

## 4. Tests

### Host playback format matrix

**PASS on Ubuntu 22.04 WSL.** Each combination used an ALSA file sink over `null`. A separate ALSA query supplied the period oracle. For every format, the driver played two aligned periods, two periods plus one frame, and a one-frame clip. The raw output matched the generated interleaved samples, with zero padding restricted to the incomplete final period. The API driver compared both samples and metadata to their pre-call values. [Host test log](../../../build-f003-phase2/host-all.log) · [PCM test driver](../../../tests/pcm_audio_test_driver.cpp) · [Fixture and byte oracle](../../../tests/pcm_audio_test.py)

| Rate | Channels | Observed period | Result |
| --- | --- | --- | --- |
| 44.1 kHz | Mono | 2,205 frames | PASS |
| 44.1 kHz | Stereo | 2,205 frames | PASS |
| 48 kHz | Mono | 2,400 frames | PASS |
| 48 kHz | Stereo | 2,400 frames | PASS |

### Loopback, failures and regressions

| Check | Result and evidence |
| --- | --- |
| F003 sequential CLI and API | **PASS.** The CLI emitted the exact 480,000-byte fixture, including its distinctive final samples. The 240,000-frame clip was period-aligned. API metadata matched 48 kHz, mono and 240,000 samples. The CLI work directory was empty. Invalid names and buffers, capture read failure, playback open failure and usage errors met their stage or exit-code oracles. The failed capture returned no buffer and left its configured playback sink untouched. [Combined host log](../../../build-f003-phase2/host-all.log) |
| M0, F001 and F002 | **PASS.** The combined Debug build passed all five CTest entries with `-Wall -Wextra -Wpedantic -Werror`. F001 valid/invalid WAV checks and F002 payload, failure and no-clobber checks matched the existing oracles. Separate native configurations passed default 1/1, loopback only 2/2, capture only 2/2 and playback only 3/3. The default configuration registered M0 only. The loopback-only configuration neither discovered nor linked libsndfile. [Combined log](../../../build-f003-phase2/host-all.log) · [Build isolation log](../../../build-f003-phase2/host-isolation.log) |
| F002 default `SIGXFSZ` file-size limit | **PASS.** The approved G03 harness started the updated recorder with the default, unblocked signal and a 32 KiB output limit. The CLI returned 1, reported `write WAV` and `File too large`, and left the destination and staged siblings absent. [Original G03 oracle](../F002-audio-capture/phase4-verification-report.md#retest-of-the-updated-recorder-cli--2026-11-08) · [F003 regression log](../../../build-f003-phase2/sigxfsz.log) |

The initial host run found an overly strict test assertion for the injected `/dev/full` failure. The API returned the expected error, and ALSA also logged the injection to stderr. The test now permits that fixture diagnostic while retaining the returned-error assertion. The rerun passed.

## 5. Deploy

**NOT RUN.** The ARM executable is available in the build tree. Transfer via [the existing deployment script](../../../tools/scripts/deploy.sh), Pi execution and WM8960 listening await separately authorized target work.

## 6. Design artifact

[Implementation sequence in PlantUML](phase2-implementation-design.puml) shows the CLI gate, owned capture buffer, capture close before playback opens, read-only playback, shared helpers and error exits. PlantUML source was reviewed. Rendering was not run.

## 7. Function Inventory

| Interface / function | Source file | Purpose and dependencies | Return or error behavior |
| --- | --- | --- | --- |
| Public `capture_pcm(device)` | [pcm_audio.cpp](../../../software/src/audio/pcm_audio.cpp#L71) | Allocates one sample vector, calls shared open and checked read, stops and closes the PCM | Moves a complete buffer into the optional, or returns an empty optional plus diagnostic |
| Public `play_pcm(const AudioBuffer&, device)` | [pcm_audio.cpp](../../../software/src/audio/pcm_audio.cpp#L117) | Validates input, calls `play_buffer`, drains and closes the PCM | Success after drain and close, with a stage diagnostic on error |
| CLI `main(argc, argv)` | [loopback_pcm_main.cpp](../../../software/src/audio/loopback_pcm_main.cpp#L6) | Parses explicit PCM names and calls capture then playback | Exit 0 on success, 1 on operation failure, 2 on usage error |
| Private `valid_device_name(device)`, `validate_buffer(audio)` and `play_buffer(audio, device, stream)` | [pcm_audio.cpp](../../../software/src/audio/pcm_audio.cpp) | Validate name and frame layout, then submit complete periods and optional scratch tail | Invalid input, allocation or write error returns a diagnostic |
| Private `open_pcm(stream, device, direction, format)` | [pcm_device.cpp](../../../software/src/audio/pcm_device.cpp#L21) | Opens the PCM, takes scoped ownership, applies direction-specific parameters and queries the period | Setup failure identifies its stage, including a zero period |
| Private `read_frames(pcm, device, samples, requested)` and `write_frames(pcm, device, samples, pending, channels)` | [pcm_device.cpp](../../../software/src/audio/pcm_device.cpp#L50) | Read a checked block or finish positive short writes by advancing in interleaved samples | Actual frames on read success, with diagnostic on zero, negative or excessive progress |
| Private `stop_capture(pcm, device)`, `drain_playback(pcm, device)` and `close_pcm(stream, device)` | [pcm_device.cpp](../../../software/src/audio/pcm_device.cpp#L89) | Drop capture, drain queued playback, or close and release ownership | Return operation diagnostics. Drain failure attempts a drop and preserves the drain error |
| Public `play_wav_file(path, device)` and its private `validate_wav_format` / `transfer_frames` | [wav_playback.cpp](../../../software/src/audio/wav_playback.cpp) | Validate RIFF/WAVE and decode period-sized blocks with libsndfile, then call shared playback helpers | Preserve file diagnostic priority, padding, drain and scoped close |
| Public `record_wav_file(path, device)` and its private `transfer_frames`, `verify_finalized_wav` and `StagedWav::publish` | [wav_capture.cpp](../../../software/src/audio/wav_capture.cpp) | Write checked reads through libsndfile and verify the finalized staged WAV before publication | File and capture failures return stage diagnostics. Scoped cleanup removes unpublished temporary files |

## 8. Issues & handoff

The focused review checked the unchanged WAV API signatures, ordering of WAV validation and publication, checked frame accounting, and cleanup with the shared ALSA handles. The host fixtures establish application PCM integrity. Mixer state, actual negotiated device periods and audible endings on WM8960 remain open for Phase 3. Verification of XRUN, short-transfer and zero-progress handling rests on source review. Host error coverage included the injected ALSA capture read failure.

**APPROVED / PASS.** The Engineer approved the implementation, build results and documentation, and explicitly authorized Phase 3.
