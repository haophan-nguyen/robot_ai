# Phase 3 — Execution & Debug Report

**F003 — In-memory PCM Audio · READY FOR REVIEW · 2026-12-01**

[Feature overview](overview.md) · [Approved Phase 2 build](phase2-implementation-build.md)

## 1. Target and approved artifact

**VERIFIED.** The approved Phase 2 baseline is Git commit `5ee9cefe7877803a21cce9772557c58ce1de2ad5`. The local executable `build-f003-phase2/armhf/ai_robot_loopback_pcm` matched the Phase 2 SHA-256 `f1baa6db45abf2aecabe4e8445f63a261619a82de06b79571e59b081be443c7c`. It is a 24,920-byte ELF32 ARMv7 hard-float executable using `/lib/ld-linux-armhf.so.3`. [Local verification](../../../build-f003-phase3/local-artifact.log)

**VERIFIED.** The target reported Raspberry Pi 3 Model B Rev 1.2, Raspbian GNU/Linux 12 (Bookworm), kernel `6.12.87+rpt-rpi-v7`, and 32-bit `armhf` userspace. `arecord -l`, `aplay -l` and `/proc/asound/pcm` identified WM8960 card 2, device 0, with one available subdevice in each direction. Both PCM statuses were `closed`. The selected PCM for both stages is `plughw:CARD=wm8960soundcard,DEV=0`. The input fixture is the Engineer's spoken phrase during the five-second, 48 kHz mono PCM16 capture. [Target inventory](../../../build-f003-phase3/target-password-preflight.log)

## 2. Deployment

**PASS.** The repository deploy script previewed and copied the approved artifact to a fresh directory under the Pi user's home. The transfer exited 0. The remote copy matched the local SHA-256 and byte count, had mode `755` and was owned by `mypi`. The target loader resolved `libasound.so.2` and the C++ runtime. The application work directory and harness evidence directory are separate. [Deployment log](../../../build-f003-phase3/deployment.log)

```bash
artifact=build-f003-phase2/armhf/ai_robot_loopback_pcm
destination=/home/mypi/ai-robot-f003-phase3.WNC4slyI/ai_robot_loopback_pcm
bash tools/scripts/deploy.sh --dry-run "$artifact" mypi@10.10.10.2 "$destination"
bash tools/scripts/deploy.sh --execute "$artifact" mypi@10.10.10.2 "$destination"
```

## 3. Execution and listening

The Engineer selected **Start loopback** for the final run and spoke “Robot test, blue.” The run started at 21:23:46 Vietnam time. The application ran as `mypi` with the approved WM8960 PCM in both directions. The wrapper limited execution to 20 seconds and wrote diagnostics outside the application work directory. [Final execution log](../../../build-f003-phase3/retry-execution.log)

```bash
directory=/home/mypi/ai-robot-f003-phase3.WNC4slyI
pcm='plughw:CARD=wm8960soundcard,DEV=0'
evidence="$directory/evidence/button-retry"
cd "$directory/work"
timeout -k 2s 20s strace -qq -ttt -y -e trace=%file,close,ioctl,memfd_create \
    -o "$evidence/syscalls.log" "$directory/ai_robot_loopback_pcm" \
    --capture-device "$pcm" --playback-device "$pcm" \
    >"$evidence/application.stdout" 2>"$evidence/application.stderr"
```

| Check | Expected | Actual |
| --- | --- | --- |
| Application result | Exit 0 after playback drain, with empty stdout and stderr. | **PASS.** Exit 0, zero bytes on both streams, 11,235 ms elapsed under tracing. The target reported both endpoints closed afterward. [Execution log](../../../build-f003-phase3/retry-execution.log) · [Saved target result](../../../build-f003-phase3/retry-target-status.log) |
| Sequential capture and playback | Stop and close the capture device before opening the playback device. | **PASS.** Capture drop and `close(/dev/snd/pcmC2D0c)` succeeded. Playback opened `/dev/snd/pcmC2D0p` about 3.8 ms after capture closed. Playback drain and close succeeded. [Syscall trace](../../../build-f003-phase3/retry-syscalls.log) |
| Audio storage | Keep the recording in RAM and leave the application work directory empty. | **PASS.** The work directory was empty before and after. The trace showed no write-capable file opens outside ALSA device nodes and zero successful filesystem path changes. PulseAudio initialization created one anonymous memory descriptor and found its runtime directory already present. The deployment directory contained the binary and harness logs only. [Syscall trace](../../../build-f003-phase3/retry-syscalls.log) · [Target directory inventory](../../../build-f003-phase3/retry-target-status.log) |
| Engineer listening | Hear the full phrase, with “blue” intact, at normal speed and without obvious clipping or gaps after speaking. | **YES · ENGINEER_PROVIDED.** The Engineer selected “Yes, full phrase was clear” for the final run. |

The initial timed run returned application exit 0. The Engineer then asked to trigger capture from a button. The first button-triggered run also returned application exit 0, and the Engineer requested a repeat before giving a listening verdict. The final row above applies to that repeat. [Timed run](../../../build-f003-phase3/target-execution.log) · [First button-triggered run](../../../build-f003-phase3/button-execution.log)

## 4. Operational incidents

- **L0 · SSH authentication.** The initial key-only connection exited 255 with `Permission denied (publickey,password)`. An interactive SSH password prompt with the Engineer-provided credential succeeded using the existing trusted host key. [Initial connection log](../../../build-f003-phase3/target-preflight.log)
- **L0 · Terminal status reporting.** The Windows terminal session reported 1 after the final run printed `application_exit=0` and `run exit=0`. A separate SSH check exited 0, confirmed the Pi’s saved application exit 0 and empty streams, and matched the local and target trace digests. [Execution log](../../../build-f003-phase3/retry-execution.log) · [Independent status read](../../../build-f003-phase3/retry-target-status.log)

## 5. Outcome and handoff

**READY FOR REVIEW.** The approved artifact passed the Phase 3 target smoke on the WM8960. The trace established sequential device use and the absence of intermediate application-managed audio files for the run. The Engineer confirmed complete audible replay. This evidence covers one confirmed take on the selected PCM.

**Next Engineer action** Review the Phase 3 evidence and explicitly approve Phase 3 completion and the Phase 4 start.
