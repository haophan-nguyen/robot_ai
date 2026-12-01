# F003 — In-memory PCM Audio

**Phase 1 — Requirement & Design · APPROVED / PASS · 2026-12-01**

## 0. Project Context & Vision

The Voice Command Robot MVP captures a spoken command, interprets it, executes an authorized action and plays a response. F003 gives the Audio Subsystem a bounded in-memory recording that can be replayed now and passed to another component later. Future AudioManager can own audio device operations, and the Orchestrator can pass the resulting PCM to AIManager for recognition. F003 keeps the PCM contract independent of ALSA, libsndfile and any model-specific input format. [Architecture and roadmap, §§2–4](../../project/ai-robot-architecture-and-roadmap.md)

## 1. Feature Understanding

**ENGINEER_PROVIDED** Capture PCM into RAM and then play it from memory in the same process. The sequence uses no intermediate WAV or other application-managed audio file. Concurrent capture and playback are outside F003.

The approved requirements make the MVP behavior testable.

| ID | Approved requirement |
| --- | --- |
| R1 | Run one blocking capture-to-playback sequence with explicit capture and playback PCM names. Both names may identify the same ALSA route. Stop and release capture before opening playback. Start playback only after capture succeeds, and return success only after playback drains. |
| R2 | Capture exactly five seconds of application-facing 48 kHz mono signed PCM16, corresponding to 240,000 frames and 480,000 sample bytes. Expose the recording as an owning PCM buffer with rate and channel metadata. Read directly into pre-sized storage and publish only a complete recording. |
| R3 | Provide a reusable memory playback operation for interleaved signed PCM16 at 44.1 or 48 kHz, mono or stereo. Preserve the input samples and their order. For a partial final period, submit zero padding up to the next period boundary, outside the owned recording. |
| R4 | Return a stage-specific diagnostic for invalid PCM names, invalid playback buffers, allocation or ALSA failures, and transfers that make zero progress. Release acquired resources on every exit. A capture failure skips playback. |
| R5 | Preserve the existing F001/F002 CLI and C++ contracts, format handling, WAV validation and I/O behavior. Keep the default M0 build independent of audio. Expose F003 through a separate Linux-only opt-in target. |

F003 covers one fixed-duration take per invocation. Streaming, concurrent I/O, configurable capture duration, application-level resampling or channel conversion, AI integration and manager lifecycle state are deferred. Existing ALSA plugin routing may still adapt the requested stream to the device.

## 2. Context & Information

| Evidence | Finding and implication |
| --- | --- |
| **VERIFIED · F001 implementation and approved baseline** | F001 accepts little-endian RIFF/WAVE PCM16, including WAVEX, at 44.1/48 kHz and 1/2 channels. It validates the WAV before opening the named PCM. Playback requests native S16 interleaved, 200 ms latency and ALSA software resampling enabled. It queries the negotiated period, handles short writes by advancing in frames, pads only a partial final period, and drains. The approved WM8960 listening matrix covered all four format combinations. The original clipped-ending cause remains unknown. [Playback source](../../../software/src/audio/wav_playback.cpp) · [Approved F001 design](../F001-audio-playback/phase1-requirement-design.md#6-decision--readiness) · [Approved F001 verification](../F001-audio-playback/phase4-verification-report.md) · [F001 handover](../F001-audio-playback/technical-handover.md) |
| **VERIFIED · F002 implementation and approved baseline** | Capture requests native S16 interleaved, 48 kHz mono, 500 ms latency and ALSA software resampling disabled. It reads by negotiated period, counts positive returned frames and stops at 240,000. The WAV adapter stages a sibling file, finalizes and verifies it, then publishes atomically without replacing an existing destination. The recorder CLI handles SIGXFSZ so file-size failures can report a diagnostic and clean up. The earlier Pi take used the WM8960 plugin route to deliver application-facing mono. [Capture source](../../../software/src/audio/wav_capture.cpp) · [Recorder CLI](../../../software/src/audio/record_wav_main.cpp) · [Approved F002 design](../F002-audio-capture/phase1-requirement-design.md#6-decision--readiness) · [Approved F002 verification](../F002-audio-capture/phase4-verification-report.md) · [F002 handover](../F002-audio-capture/technical-handover.md) |
| **VERIFIED · Build and host test entry points** | CMake uses C++17 and separate default-OFF F001/F002 options. Native Linux CTest runs Python fixtures against the CLIs. The armhf toolchain and build script select target libraries through the Bookworm sysroot. The fixture code already feeds deterministic raw PCM into an ALSA file PCM and captures submitted playback samples with an ALSA file sink. [CMake](../../../CMakeLists.txt) · [ARM guide](../../project/arm-cross-compilation.md) · [Capture test](../../../tests/audio_capture_test.py) · [Playback test](../../../tests/audio_playback_test.py) |
| **INFERRED · Reuse boundary** | ALSA handle management and transfer primitives can serve both RAM and WAV. The period-sized WAV adapters can keep their current memory use, validation order and error handling. This follows from source inspection. |
| **UNKNOWN · Current target** | The previously verified route was `plughw:CARD=wm8960soundcard,DEV=0`. Present device availability, negotiated periods and end-to-end sound quality need target evidence. Earlier results establish a baseline for testing and leave the Phase 1 recommendation reviewable. |
| **DEFERRED · Future inputs** | ASR sample rate, channel requirements and buffer lifetime during inference depend on the selected backend. F004 can adopt the synchronous calls first. F005 can add conversion when the backend warrants it. [Audio and AI roadmap](../../project/ai-robot-architecture-and-roadmap.md#3-audio-subsystem) |

## 3. Technical Design

### PCM contract and ownership

Use a standard-library-only `AudioFormat` with `std::uint32_t sample_rate_hz` and `std::uint16_t channels`, and an `AudioBuffer` containing that format and an owning `std::vector<std::int16_t> samples`. The sample type and interleaved layout are fixed by the contract. Samples are native-endian signed integers in memory. The WAV adapters handle file byte order. One frame contains one sample per channel, so stereo is `L0, R0, L1, R1, …`. Derive frame count as `samples.size() / channels` after checking channels and exact divisibility. The PCM payload is `samples.size() × sizeof(std::int16_t)` bytes. [C++ contiguous vector contract](https://eel.is/c++draft/vector.overview) · [ALSA interleaved PCM API](https://www.alsa-project.org/alsa-doc/alsa-lib/group___p_c_m.html) · [libsndfile frame API](https://libsndfile.github.io/libsndfile/api.html)

| Proposed interface | Contract |
| --- | --- |
| `capture_pcm(device) → PcmCaptureResult` | Return a complete `AudioBuffer` by value, moving the vector allocation when needed. A result with an engaged `std::optional<AudioBuffer>` has succeeded. A disengaged optional carries a stage diagnostic. Allocate the payload before opening the PCM, fill it directly and release it on any failure. |
| `play_pcm(const AudioBuffer&, device) → PlaybackResult` | Borrow the caller's buffer read-only for this blocking call. The caller keeps it alive and stable until return. Use the existing diagnostic-based `PlaybackResult` type and keep it available through the existing WAV header. |
| `ai_robot_loopback_pcm --capture-device <alsa-pcm> --playback-device <alsa-pcm>` | Compose the two calls and own the buffer across them. Proposed exit codes match the WAV CLIs. Exit 0 follows a successful drain. Exit 1 reports an operation failure to stderr. Exit 2 prints usage for invalid arguments. |

A successful capture owns one 480,000-byte sample payload (468.75 KiB). Allocator overhead and ALSA/driver buffers are additional. Playback reuses the original storage for complete periods and needs at most one application scratch period for an incomplete tail. The caller can release the clip after playback or move it to a later consumer. A future read-only view can be introduced when a caller needs one.

### Transfer and file boundaries

```mermaid
flowchart LR
    Mic["WM8960 microphone"] --> Capture["Blocking ALSA capture"]
    Capture --> Buffer["Owned PCM16 buffer in RAM"]
    Buffer --> Playback["Blocking ALSA playback"]
    Playback --> Speaker["WM8960 speaker"]
    Capture -.->|Stop and close before playback opens| Playback
```

- Extract private ALSA primitives for scoped open/configure/period query, one checked interleaved read, the existing write-until-complete loop, and capture stop or playback drain. Keep the existing direction-specific latency and resampling requests. Each adapter keeps its own loop around those primitives, according to whether it reads or writes a file or a memory buffer. Retain stage, subject and cause in diagnostics. Keep ALSA and libsndfile types out of the public PCM contract. [Existing capture](../../../software/src/audio/wav_capture.cpp) · [Existing playback](../../../software/src/audio/wav_playback.cpp) · [ALSA PCM states and transfers](https://www.alsa-project.org/alsa-doc/alsa-lib/pcm.html)
- For capture, request at most the negotiated period or remaining frame budget. Advance the destination by the actual returned positive frames times channels. After the last frame, check `snd_pcm_drop` and release the capture handle before returning the buffer. Discard the local buffer on setup, transfer or stop failure. [ALSA PCM API](https://www.alsa-project.org/alsa-doc/alsa-lib/group___p_c_m.html)
- For playback, validate the device name and buffer before opening the PCM. Reject an empty payload, unsupported rate or channel count, and a sample count that ends mid-frame. Submit complete periods directly. For a short tail, prepare one zero-filled scratch period before writes begin and copy just the remaining input frames to its start. Submit that period once. On each positive short write advance by the actual frame count times channels. On transfer or drain failure, attempt a drop while preserving the original error. A playback failure can occur after part of the clip is audible. [ALSA PCM API](https://www.alsa-project.org/alsa-doc/alsa-lib/group___p_c_m.html)
- Reject zero negotiated periods, zero progress and negative transfers, including reported XRUNs. Check frame-to-sample multiplication, API count conversions and vector capacity before use, including on 32-bit armhf. Report PCM allocation failures with the allocation stage. Retain the current blocking and fail-fast ALSA behavior. A five-second frame budget bounds payload size and nominal audio duration. A stalled PCM call can still block, so target tests use an external timeout.
- Keep WAV decode, tail padding in the WAV playback adapter, staged WAV publication and signal handling on the existing WAV paths. The loopback links ALSA without libsndfile, takes PCM names only and creates no application audio artifact. Test-only ALSA file endpoints may use raw files as external sources and sinks. [WAV capture](../../../software/src/audio/wav_capture.cpp) · [WAV playback](../../../software/src/audio/wav_playback.cpp) · [ALSA file PCM plugin](https://www.alsa-project.org/alsa-doc/alsa-lib/pcm_plugins.html)

### Alternatives considered

| Alternative | Trade-off and recommendation |
| --- | --- |
| Pre-sized owning vector with direct capture reads | **Recommended.** One contiguous allocation and direct ALSA transfers fit the fixed budget. Returning ownership by value gives a clear lifetime. An inline fixed-size array would embed about 469 KiB in each object and a by-value move would transfer its elements. A caller-provided buffer could reuse storage across calls but would require a capacity, lifetime and partial-write contract now. |
| Whole-buffer WAV wrappers or an in-memory WAV file | Rewriting WAV capture/playback around whole buffers could simplify their calls but would increase memory for large WAV playback and disturb file failure ordering. libsndfile virtual I/O keeps a container and requires seek/read/write callbacks even when the data is in RAM. Keep the period-sized WAV paths and share the ALSA operations. [libsndfile virtual I/O](https://libsndfile.github.io/libsndfile/api.html#virtual-file-open-function) |
| Ring buffer, callbacks or a pipeline framework | ESP-ADF links tasks through ring buffers, GStreamer queues decouple threads using configured limits, and ESPHome uses a ring-buffer audio source for microphone streaming. Those designs fit independently paced producers and consumers. The single completed recording needs one owner and a stable buffer. Defer streaming infrastructure until there is a concurrent consumer. [ESP-ADF Audio Pipeline](https://docs.espressif.com/projects/esp-adf/en/v2.0/api-reference/framework/audio_pipeline.html) · [GStreamer queue](https://gstreamer.freedesktop.org/documentation/coreelements/queue.html) · [ESPHome voice assistant source](https://github.com/esphome/esphome/blob/dev/esphome/components/voice_assistant/voice_assistant.cpp) |

## 4. Execution Plan

1. After Engineer authorization, define the PCM buffer and synchronous operations. Extract the shared ALSA primitives while retaining the public WAV functions, file validation order, transfer policies and error contracts.
2. Add the loopback executable under proposed `AI_ROBOT_ENABLE_AUDIO_LOOPBACK`, default OFF. Gate the private ALSA code on any audio option and libsndfile discovery on the WAV options. Keep the default M0 build, each legacy option, and loopback-only builds independent.
3. Build and review on native Linux, run the relevant host checks, and cross-build with the existing armhf toolchain and compatible Bookworm sysroot. Check the loopback ELF and dependencies. Target deployment and listening follow the Phase 3 authorization. [CMake](../../../CMakeLists.txt) · [ARM build script](../../../tools/scripts/build-armhf.sh) · [ARM guide](../../project/arm-cross-compilation.md)

## 5. Verification & Risks

| Check | Proposed PASS oracle and evidence |
| --- | --- |
| Host RAM integrity and sequential CLI · R1–R3 | Reuse the F002 generator with a distinctive final sample sequence. Feed exactly 240,000 known native-endian samples via an ALSA file capture PCM over `null`. Use a file sink over `null` on playback. Check the capture API metadata and vector length in a focused host check. Compare the first 480,000 playback bytes byte-for-byte with the independently generated input. Any suffix must have exactly `(P - (240000 % P)) % P` zero frames, where `P` is the independently observed playback period for the same configuration. An aligned take adds no frames. Measure the period with a separate ALSA parameter query using the same playback configuration. Record that result, the payload comparison and the contents of the isolated CLI work directory. The fixture-owned raw endpoints live outside that work directory. [F002 capture fixture](../../../tests/audio_capture_test.py) · [F001 sink pattern](../../../tests/audio_playback_test.py) |
| Host tail and failures · R3–R4 | Use a synthetic one-frame stereo clip with distinct channel values and a known or independently observed period greater than one. Expect the same sample pair followed by exactly `P - 1` zero frames, and the input buffer still equal to its original value. Reject empty, unsupported and partial-frame buffers before ALSA opens. Use a failing capture PCM to verify an absent capture result, a capture-stage diagnostic and an untouched playback sink. For a successful capture with an unavailable playback PCM, expect a playback open diagnostic and CLI exit 1. [ALSA transfer API](https://www.alsa-project.org/alsa-doc/alsa-lib/group___p_c_m.html) |
| WAV and build regression · R5 | Exercise the default, loopback-only, each WAV-only and combined native configurations. Reuse the existing CTest assertions for sample integrity, format validation, tail behavior and no-clobber cleanup. Repeat the F002 approved default-SIGXFSZ file-size case, since the existing Python test sets SIG_IGN in the child. On the armhf loopback binary, confirm the expected ELF ABI and ALSA linkage, with no libsndfile dependency. [F001 host assertions](../../../tests/audio_playback_test.py) · [F002 host assertions](../../../tests/audio_capture_test.py) · [F002 signal retest](../F002-audio-capture/phase4-verification-report.md#retest-of-the-updated-recorder-cli--2026-11-08) |
| Target loopback · R1–R4 | Confirm the current WM8960 endpoints and run the reviewed artifact with the Engineer speaking a recognizable phrase including a distinctive ending during the capture window. Playback begins after the take, returns 0 after drain and produces no stage diagnostic. Record the route, artifact digest, exit status and Engineer verdict on audibility, pace, complete ending and obvious clipping or gaps. Use an external timeout for the target check. [F001 tail investigation](../F001-audio-playback/phase3-execution-debug.md) · [F002 listening procedure](../F002-audio-capture/phase4-verification-report.md#g02-procedure-and-acceptance-oracle) |

The principal risks are losing or duplicating frames through incorrect offset arithmetic, clipping the ending if period handling changes, and changing WAV error or resource behavior during extraction. The deterministic fixture, stereo tail case, existing WAV assertions and target listening address these risks. Host byte equality establishes application PCM integrity. The Engineer's listening verdict establishes audibility on the configured route. Review partial transfers, allocation failures, capture handle release before playback opens, and cleanup paths. Use targeted fault injection if the review exposes a specific gap.

**Phase 1 evidence** Source, tests, prior decisions and upstream API documentation were inspected. Implementation, builds, tests and target checks are pending their respective phases.

## 6. Decision & Readiness

| Engineer decision | Recommendation |
| --- | --- |
| D1 · MVP behavior and entry point | Approve the fixed five-second 48 kHz mono capture, explicit capture/playback names and the separate opt-in CLI. Accept the F001 format matrix for memory playback and carry its final-period padding forward. |
| D2 · Ownership and reuse | Approve a value-owned PCM16 buffer, publish-on-success capture and synchronous read-only playback. Share the ALSA primitives while keeping the existing WAV adapter policies. |
| D3 · Acceptance direction | Approve deterministic host PCM and failure checks, legacy regressions, and the WM8960 listening oracle as the proposed verification scope. Current target readiness is open for Phase 3. |

**APPROVED / PASS.** The Engineer approved D1–D3 and explicitly authorized Phase 2.
