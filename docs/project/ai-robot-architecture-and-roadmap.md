# AI Robot — System Architecture & Development Roadmap

> **Status:** Architecture proposal / living reference, 2026-12-01.  
> **Purpose:** Preserve the design direction, technology survey and development roadmap discussed by the Engineer. This is not an approved implementation specification. Feature-level decisions remain subject to Phase 1 of `$feature-workflow`.

## 1. Vision and scope

- **MVP:** Voice Command Robot — capture speech, recognize a command, validate and execute an observable action, then play an audio response. Three independent managers coordinated by an Orchestrator.
- **V2:** Interactive Robot — neck motion, LCD expressions, TTS, wake word and more natural audio interaction.
- **V3 / long term:** Conversational AI Robot — LLM, context and memory, vision, tool calling, more complex behaviors and optional distributed inference/control.
- **Current platform:** Raspberry Pi 3 Model B, Raspberry Pi OS Bookworm 32-bit armhf, WM8960 audio codec, C++17, ALSA and libsndfile. Existing WSL ARM cross-build, deployment and verification infrastructure. NXP MCU integration is a future option, not an MVP dependency.
- **Current baseline:** F001 WAV Playback and F002 WAV Capture are complete. The Engineer accepted F003 In-memory PCM Audio against its MVP requirements. F003 handover and mastery review are in progress. [F003 status](../features/F003-in-memory-pcm-audio/overview.md)

## 2. System architecture

```mermaid
flowchart TB
    O[Robot Orchestrator<br/>Global state, workflow, policy, recovery]
    O --> A[AudioManager]
    O --> I[AIManager]
    O --> X[ActionManager]
    A --> AP[Capture / Playback / PCM / AFE]
    I --> IP[Perception / Understanding / Reasoning / Response]
    X --> XP[Action execution / Device control / Safety]
    AP --> P[Platform: Linux / Raspberry Pi / optional MCU]
    IP --> P
    XP --> P
    S[Common services: configuration, diagnostics, time, errors, metrics]
    S -.-> A
    S -.-> I
    S -.-> X
    S -.-> O
```

### 2.1 Ownership and design principles

| Component | Responsibility | State ownership |
|---|---|---|
| Robot Orchestrator | Coordinate managers, decide workflow, authorize execution, handle global failures and recovery | Global robot state |
| AudioManager | Capture, playback, audio formats, buffers, device/resource management | Audio operations and resources |
| AIManager | Recognition, interpretation, model lifecycle, command proposals and response generation | Inference and AI operations |
| ActionManager | Accept/dispatch actions, manage execution, device resources, results and feedback | Action and device execution state |
| Common services | Configuration, logging, diagnostics, time, metrics and error contracts | Shared utilities; not a fourth manager |

**Core rule:** Orchestrator owns the robot workflow; managers own their internal state and resources.

- Managers expose operations, results and eventually events. They should not directly coordinate one another's workflow.
- Orchestrator does not implement ALSA transfers, model inference or motor-control loops.
- Keep domain contracts independent of specific hardware or inference libraries where useful; avoid introducing abstract frameworks without a concrete need.
- AI outputs are proposals, not authorized hardware commands. Deterministic validation and safety checks remain outside model control.
- Start with synchronous, sequential execution; add threads, queues, cancellation, event delivery and concurrency only when requirements justify them.
- State names and interfaces below are illustrative, not frozen APIs.

## 3. Audio subsystem

### 3.1 Architecture

```mermaid
flowchart LR
    subgraph Capture
        Mic[Mic / WM8960] --> CI[ALSA Capture I/O]
        CI --> CB[PCM Buffer / Queue]
        CB --> CP[Optional SRC / AFE / VAD]
        CP --> CO[PCM output]
    end
    subgraph Playback
        PI[WAV / PCM / TTS data] --> PP[Decode / Convert]
        PP --> PB[PCM Buffer / Queue]
        PB --> PO[ALSA Playback I/O]
        PO --> SP[WM8960 / Speaker]
    end
    AM[AudioManager: lifecycle, state, resources, errors] -.-> CI
    AM -.-> PO
    AM -.-> CB
    AM -.-> PB
```

AudioManager owns audio I/O and processing; it does not interpret the meaning of speech. Wake-word inference belongs logically to AI, but consumes audio provided by Audio. VAD can be exposed by Audio as signal/segment detection even when implemented using an AI model. TTS generation belongs to AI; playback belongs to Audio.

### 3.2 Buffer architecture

| Buffer | Owner | Purpose |
|---|---|---|
| ALSA PCM ring buffer | ALSA/driver (with possible additional plugin buffering) | Device PCM transport; hardware/application pointers |
| Transfer buffer | Capture/playback implementation | Temporary period/block data for `snd_pcm_readi` / `snd_pcm_writei` |
| Application PCM buffer | Audio data owner / consumer | Bounded recording in memory, playback or AI input |
| Application queue/ring buffer | Streaming producer/consumer, when introduced | Decouple execution rates, bounded buffering, optional pre-roll |

Do not build a generic Buffer Manager merely because ALSA uses buffers. An application ring buffer is useful for streaming and independent producer/consumer timing, not necessary for a single bounded utterance. For continuous capture, define ownership, capacity, overflow/backpressure policy, shutdown and synchronization; buffering cannot compensate indefinitely for a slow consumer.

F002 and F003 capture 5 seconds of mono PCM16 at 48 kHz, yielding 240,000 frames and 480,000 PCM bytes (~469 KiB). F003 fills one owning application vector directly during capture. ALSA/driver buffers and an optional playback tail buffer are additional. [F003 ownership and data flow](../features/F003-in-memory-pcm-audio/technical-handover.md#3-code-and-data-flow)

### 3.3 F003 — In-memory PCM Audio

- `capture_pcm` returns a complete owning PCM16 buffer after capture closes. `play_pcm` borrows the caller's buffer for a blocking call, supports 44.1 or 48 kHz in mono or stereo, and uses a separate padded tail when needed. The Linux opt-in CLI composes one capture and playback with no intermediate application-managed audio file. [PCM API](../../software/src/audio/pcm_audio.hpp) · [Technical handover](../features/F003-in-memory-pcm-audio/technical-handover.md)
- F001, F002 and F003 share ALSA setup and transfer operations. F001/F002 retain file validation, decode or staged publication in the WAV adapters. F003's build, executable linkage and startup dependencies exclude libsndfile. The Engineer accepted the environment-dependent runtime load observed during Pi ALSA configuration. The exact ALSA/PulseAudio dependency chain remains inferred. [Independent verification](../features/F003-in-memory-pcm-audio/phase4-verification-report.md#5-4b-execution-evidence)
- Phase 4 passed deterministic PCM, build isolation, shared WAV regression and WM8960 listening checks. Keep the sustained-memory-exhaustion diagnostic limitation in view when designing AudioManager and the common error model. ASR backend format requirements, application conversion and streaming are future decisions. [Accepted verification and limitations](../features/F003-in-memory-pcm-audio/phase4-verification-report.md#6-final-assessment--handoff)

### 3.4 Audio roadmap

| ID | Capability | Priority / status |
|---|---|---|
| F001 | WAV Playback | Completed |
| F002 | WAV Capture | Completed |
| F003 | In-memory PCM Audio | Product verified and accepted · mastery review pending |
| F004 | AudioManager V1: capture/playback, state, resources, public API | Planned for MVP |
| F005 | Format conversion: sample rate, channel conversion | As required by selected AI backend |
| F006 | Audio Streaming & Ring Buffer | After basic MVP or when required |
| F007 | VAD & endpointing | After basic MVP or when required |
| Future | Pre-roll, XRUN recovery, AFE (AEC/NS/AGC), audio focus, barge-in, beamforming | Requirement-driven |

**Technology vocabulary:** ALSA, ASoC, I2S, DMA, PCM, sample/frame/period, RAII, Buffer Ownership, Producer–Consumer, Backpressure, Audio Pipeline, Format Negotiation, SRC (resampling), VAD, Endpointing, AFE/APM, Acoustic Echo Cancellation (AEC), Noise Suppression (NS), Automatic Gain Control (AGC), full-duplex, latency, XRUN, pre-roll, barge-in.

## 4. AI subsystem

### 4.1 Architecture

AIManager is the long-term name for the subsystem originally described as CommandManager. Command Processing is a capability inside it. AIManager manages model lifecycle, inference coordination and AI state, not physical execution.

```mermaid
flowchart TB
    AI[AIManager]
    AI --> PER[Perception: ASR / KWS / Vision]
    AI --> UND[Understanding: Intent / Slots / Context resolution]
    AI --> REA[Reasoning: Rules / LLM / Structured command]
    AI --> MEM[Context and memory: History / Retrieval / RAG]
    AI --> RESP[Response generation: Text / TTS / Result interpretation]
    PER --> UND
    UND --> REA
    MEM -.-> REA
    REA --> RESP
    PER -.-> B[Inference backend / Model runtime]
    REA -.-> B
    RESP -.-> B
```

| Layer | Responsibility | MVP scope |
|---|---|---|
| Perception | Convert raw speech, wake word or image input into usable observations | ASR/STT |
| Understanding | Determine intent and extract parameters | Rule-based intent recognition and slot extraction |
| Reasoning & decision | Generate proposed command or response | Deterministic command mapping; no LLM required |
| Context & memory | Conversation history, retrieval and context resolution | Defer |
| Response generation | Text, TTS and interpretation of action results | Fixed response descriptors sufficient initially |
| Inference backend | Actual model/API execution and platform adaptation | Evaluate and integrate one suitable ASR backend |

### 4.2 Structured command contract

Example: "Quay đầu sang trái 30 độ."

```json
{
  "intent": "rotate_head",
  "parameters": {
    "direction": "left",
    "angle_deg": 30
  }
}
```

Intent and slots are a semantic contract. The internal representation may use typed C++ data rather than JSON; serialization is a boundary decision. Validate known intents, parameter types/ranges and unsupported commands. Orchestrator authorizes actions; Action layer independently enforces hardware limits and safety. AI must not write PWM, GPIO or hardware registers directly.

### 4.3 Inference backend evaluation

Use a stable interface where needed (Adapter / Strategy / Dependency Inversion) so a backend can be replaced without changing action contracts. Do not implement three backends just for abstraction.

| Candidate | Reason to evaluate |
|---|---|
| Vosk | Lightweight offline ASR; Vietnamese model available |
| sherpa-onnx | C/C++ ecosystem spanning ASR, VAD, KWS, TTS; ARM support and Vietnamese model candidates |
| whisper.cpp | C/C++ Whisper inference; compare resource cost and accuracy |
| Piper | Local neural TTS, later phase |
| Remote inference | Option if Pi latency or memory is insufficient; consider network failures, privacy and protocol |

**Benchmark before selecting:** actual armhf compatibility and cross-build, model/license, CPU usage, peak RAM, model load time, inference latency/real-time factor, command recognition quality on representative utterances (including silence/noise and unknown commands), input format and failure handling. Vietnamese model availability and generic ARM support do not establish adequate performance on Pi 3. No benchmark has been performed for this proposal.

### 4.4 AI roadmap

| ID (proposed) | Capability | Stage |
|---|---|---|
| AI-01 | ASR engine evaluation and benchmark | MVP |
| AI-02 | Speech Recognition | MVP |
| AI-03 | Intent Recognition & Slot Filling | MVP |
| AI-04 | Structured Command & Validation | MVP |
| AI-05 | AIManager V1 | MVP |
| AI-06 | TTS | V2 |
| AI-07 | Wake Word Detection / KWS | V2 |
| AI-08 | Conversation Engine | V2 |
| AI-09 | LLM & Tool Calling | V3 |
| AI-10 | Context & Memory | V3 |
| AI-11 | Computer Vision | V3 |
| AI-12 | NPU Integration | Hardware/benchmark driven |

**Technology vocabulary:** ASR/STT, NLU, Intent Classification, Slot Filling, Structured Output, Model Runtime, Inference Backend, Quantization, Edge AI, KWS, TTS, Tool Calling, MCP (external tool/data integration), RAG, Agent Harness (agent lifecycle/context/tool execution), Multimodal AI, VLA (Vision-Language-Action).

## 5. Action subsystem

### 5.1 Architecture

```mermaid
flowchart TB
    A[ActionManager: lifecycle / resources / execution state]
    A --> E[Action execution: dispatcher / handlers / goal / result]
    E --> C[Device and motion controllers]
    C --> H[HAL / driver adapters / transport]
    H --> D[Actuators / sensors / display]
    D -. feedback .-> C
    S[Safety and fault management] -.-> E
    S -.-> C
    S -.-> H
```

| Layer | Responsibility |
|---|---|
| ActionManager | Manage operation state, action admission, resources and execution results |
| Action execution layer | Dispatch a typed action to a handler; track goal/result, optional feedback/cancel/timeout |
| Motion & device control | GPIO, display or motion-specific control; local limits, timing and feedback |
| HAL / driver adapter | Isolate device APIs and transport (GPIO, PWM, UART, I2C, SPI, CAN FD with suitable hardware) |
| Hardware | Physical actuators, sensors and display |
| Safety & fault management | Cross-layer validation, bounds, fail-safe behavior and fault reporting appropriate to the hardware |

### 5.2 Action lifecycle

Inspired by ROS 2 Actions; start with a synchronous subset for simple GPIO actions.

```mermaid
stateDiagram-v2
    [*] --> REQUESTED
    REQUESTED --> REJECTED
    REQUESTED --> ACCEPTED
    ACCEPTED --> RUNNING
    ACCEPTED --> CANCELED
    RUNNING --> SUCCEEDED
    RUNNING --> FAILED
    RUNNING --> CANCELED
    REJECTED --> [*]
    SUCCEEDED --> [*]
    FAILED --> [*]
    CANCELED --> [*]
```

A long-running action may expose Goal, Feedback, Result, Cancel and Timeout. Cancellation must correspond to a defined safe stopping behavior, not merely a software status. A successful command transmission is not proof of actual mechanical position; use measured feedback when available and distinguish commanded from measured state.

For a neck-motion request: AI proposes an angle, Orchestrator authorizes, ActionManager admits/dispatches, motion controller generates a bounded movement, HAL communicates with hardware, and result/feedback returns through the Action interface.

### 5.3 Optional distributed control

Raspberry Pi can host Orchestrator and all three managers while an NXP MCU owns timing-sensitive PWM, local motor loops, sensor feedback and safety/watchdog. UART/USB or CAN FD with suitable Pi-side controller/transceiver are candidates; no transport has been selected. Define timeouts, disconnect behavior and safe local states before moving physical actuators. micro-ROS is a reference option, not a required dependency.

### 5.4 Action roadmap

| ID (proposed) | Capability | Stage |
|---|---|---|
| ACT-01 | Action Interface & Mock Action | MVP |
| ACT-02 | GPIO Control & HAL | MVP |
| ACT-03 | Action Dispatcher | MVP |
| ACT-04 | ActionManager V1 | MVP |
| ACT-05 | Servo / Neck Motion & Safety | V2 |
| ACT-06 | LCD Expression Control | V2 |
| ACT-07 | Sensor Feedback | V2 |
| ACT-08 | Cancel, Timeout & Resource Arbitration | V2 or earlier for long-running actions |
| ACT-09 | Pi–MCU Communication | V3 |
| ACT-10 | Closed-loop Motion Control | V3, hardware dependent |
| ACT-11 | Motion Trajectory & Interpolation | V3 |
| ACT-12 | Concurrent Actions & Behavior Execution | V3 |

**Technology vocabulary:** Command Pattern, Dispatcher, HAL, action lifecycle, resource arbitration, open/closed-loop control, PWM, PID, kinematics, trajectory planning, interpolation, actuator feedback, real-time scheduling, safety interlock, watchdog, IPC, CAN FD, ROS 2 Actions, ros2_control, micro-ROS, DDS.

## 6. Robot Orchestrator

Illustrative sequential MVP:

```mermaid
stateDiagram-v2
    [*] --> IDLE
    IDLE --> LISTENING: start request
    LISTENING --> PROCESSING: audio ready
    PROCESSING --> EXECUTING: valid authorized command
    EXECUTING --> RESPONDING: action result
    PROCESSING --> RESPONDING: unknown/rejected command
    RESPONDING --> IDLE: playback complete
    LISTENING --> ERROR: capture failure
    PROCESSING --> ERROR: inference failure
    EXECUTING --> ERROR: execution fault
    RESPONDING --> ERROR: playback failure
    ERROR --> IDLE: safe recovery
```

Managers own local states, e.g. Audio `IDLE/CAPTURING/PLAYING`, AI `IDLE/RECOGNIZING/PARSING`, Action `IDLE/RUNNING`; each can report failures independently. Orchestrator only consumes the information needed for global workflow. The exact recovery policy, timeout and state transitions are feature-level decisions. Start with FSM; investigate hierarchical FSM, Behavior Trees and task planning only when conditional/parallel behavior requires them. Orchestrator should not contain low-level timing or hardware safety loops.

**Common contracts/services:** audio format/buffer ownership, typed command/action results, errors, logging, config, monotonic timing, diagnostics and metrics. Define minimal contracts where needed rather than building a large shared framework in advance.

## 7. Integrated development roadmap

| Milestone | Deliverable | Status |
|---|---|---|
| M1 Audio Foundation | F001 WAV Playback + F002 WAV Capture | Completed |
| M2 Audio Subsystem | F003 in-memory PCM + F004 AudioManager V1 | F003 product accepted · F004 planned |
| M3 AI Foundation | ASR evaluation + recognition backend | Proposed |
| M4 AI Subsystem | Intent, structured command, AIManager V1 | Proposed |
| M5 Action Subsystem | Mock action, GPIO/HAL, dispatcher, ActionManager V1 | Proposed |
| M6 Orchestrator | Global FSM + manager coordination | Proposed |
| M7 MVP | End-to-end Voice Command Robot | Proposed |
| M8 Interactive Robot | Neck motion, LCD, TTS, wake word and audio improvements | Future |
| M9 Conversational Robot | LLM, memory, vision, tools and complex behaviors | Future |

**Execution order:** F003 → F004 → ASR benchmark → integrate AI and Action → Orchestrator → end-to-end verification. Pull in F005 format conversion once ASR input requirements are known. F006/F007 may be deferred if MVP uses an explicit trigger and bounded utterance. Do not wait until every future audio capability is implemented before starting AI.

**MVP acceptance direction:** An explicit trigger starts capture; the AI recognizes a small approved command set; unsupported/invalid input is rejected safely; an observable action is performed; a response is played; the robot returns to an appropriate ready/error state. Verify each subsystem independently, then end-to-end on the actual platform. GPIO is the proposed first real action; neck motion is not required unless the Engineer changes MVP scope. Exact command set, language, trigger, latency targets and quantitative acceptance criteria remain open.

Feature IDs AI-xx / ACT-xx and milestone numbering are planning labels, not committed repository IDs. Time estimates are intentionally not frozen.

## 8. Technology survey and reference projects

These are research references from the architecture discussion, not approved dependencies. Links may point to moving branches or versioned docs. Verify current versions, licensing and actual target compatibility before adoption.

### Audio

| Reference | What to study |
|---|---|
| [ESP-ADF](https://github.com/espressif/esp-adf) / [Audio Pipeline](https://docs.espressif.com/projects/esp-adf/en/latest/api-reference/framework/audio_pipeline.html) | Audio elements, ring buffers, pipeline lifecycle and task communication |
| [GStreamer](https://gstreamer.freedesktop.org/documentation/application-development/) | Queue, appsrc/appsink, format negotiation, backpressure |
| [ESPHome Voice Assistant](https://github.com/esphome/esphome/tree/dev/esphome/components/voice_assistant) | C++ state machine, microphone/speaker coordination, streaming |
| [ALSA PCM API](https://www.alsa-project.org/alsa-doc/alsa-lib/pcm.html) | PCM states, ring buffer, read/write, XRUN |
| [PortAudio](https://github.com/PortAudio/portaudio) | Audio I/O abstraction and callback/ring-buffer patterns |
| [WebRTC APM](https://webrtc.googlesource.com/src/+/HEAD/modules/audio_processing/g3doc/audio_processing_module.md) | AEC, NS and AGC |
| [Wyoming](https://github.com/OHF-Voice/wyoming) / [Linux Voice Assistant](https://github.com/OHF-Voice/linux-voice-assistant) | Audio transport and local/remote voice services |
| [openWakeWord](https://github.com/dscripka/openWakeWord) / [Silero VAD](https://github.com/snakers4/silero-vad) | Wake-word and voice activity detection |
| [ROS Audio Common](https://github.com/ros-drivers/audio_common) | Robotics audio messaging and component isolation |

### AI and voice assistants

| Reference | What to study |
|---|---|
| [Home Assistant Assist Pipelines](https://contributors.home-assistant.io/core/internals/assist-pipelines/) | Wake word, STT, conversation/intent, TTS separation |
| [Reachy Mini SDK concepts](https://huggingface.co/docs/reachy_mini/v1.6.3/SDK/core-concept) | AI application vs hardware-owning robot daemon; client/server design |
| [Vosk](https://github.com/alphacep/vosk-api) | Offline ASR candidate |
| [sherpa-onnx](https://github.com/k2-fsa/sherpa-onnx) | ASR, TTS, VAD, KWS, inference APIs; priority candidate for survey |
| [whisper.cpp](https://github.com/ggml-org/whisper.cpp) | C/C++ inference and benchmarking |
| [Piper](https://github.com/OHF-Voice/piper1-gpl) | Local TTS |
| [ONNX Runtime](https://onnxruntime.ai/) / [LiteRT](https://ai.google.dev/edge/litert) | Model runtime and edge inference |
| [CMSIS-NN](https://github.com/ARM-software/CMSIS-NN) | MCU inference kernels |
| [MCP](https://modelcontextprotocol.io/) | External tool/resource integration when LLM functionality is introduced |

### Action and orchestration

| Reference | What to study |
|---|---|
| [ROS 2 Actions design](https://design.ros2.org/articles/actions.html) | Goal, feedback, result, cancellation |
| [ros2_control architecture](https://control.ros.org/humble/doc/getting_started/getting_started.html) / [source](https://github.com/ros-controls/ros2_control) | Controller manager, hardware interfaces, resource ownership, read/update/write |
| [libgpiod](https://libgpiod.readthedocs.io/) | Linux GPIO character device API |
| [micro-ROS](https://micro.ros.org/) | MCU participation in distributed robotic systems |
| [BehaviorTree.CPP](https://github.com/BehaviorTree/BehaviorTree.CPP) / [Nav2](https://github.com/ros-navigation/navigation2) | Composable and reactive behavior orchestration |
| [Gazebo](https://gazebosim.org/) / [MuJoCo](https://mujoco.org/) | Simulation when motion complexity justifies it |

**Reading priorities:** For the next Audio feature, ALSA, ESP-ADF, GStreamer and ESPHome. For AI, sherpa-onnx and Assist. For Action, ros2_control and ROS 2 Actions. For later global behavior, BehaviorTree.CPP. Study relevant mechanisms rather than reading entire repositories or adopting all frameworks.

## 9. Engineering workflow and knowledge development

Retain existing `$feature-workflow` gates: Phase 1 Requirement & Design; Phase 2 Implementation & Build; Phase 3 Execution & Debug; Phase 4A independent review/test planning; Phase 4B approved verification execution; Phase 5 handover and engineering mastery.

**Proposed enhancement — Technology & Architecture Survey:** When entering a new subsystem/domain, identify established architectures, terminology, design patterns, relevant standards/protocols, open-source implementations, build-vs-reuse choices, constraints, and adopt-now/defer decisions. Record meaningful source references and uncertainties. Do not require a full survey for each small feature. This is a proposed addition to the Skill, not a modification already applied.

Engineer retains approval authority. Implementation and independent verification remain distinct responsibilities. Keep knowledge debt bounded: explain code flow, rewrite selected critical logic, reproduce/debug failure modes, complete mastery questions. Product verification is not a substitute for personal understanding.

## 10. Open decisions and assumptions

- Confirm MVP trigger and command set, language(s), response method and whether real neck movement is mandatory.
- Define future AudioManager ownership and common error handling around the verified F003 API, including the sustained-memory-exhaustion limitation.
- Select ASR backend only after an actual Pi 3 armhf benchmark; decide local vs remote and required PCM format.
- Define typed command/action contracts, validation boundaries, error semantics and cancellation/timeout behavior appropriate to actual operations.
- Determine hardware/actuator interfaces and safety requirements before physical motion; Pi–MCU topology and transport are not decided.
- Choose synchronous vs asynchronous APIs based on measured needs. No ROS 2, GStreamer, ONNX, MCP or Behavior Tree dependency is mandated by this architecture.
- Reassess roadmap after each meaningful feature; keep future capabilities distinct from MVP commitments.

**Suggested repository location:** `docs/project/ai-robot-architecture-and-roadmap.md`.
