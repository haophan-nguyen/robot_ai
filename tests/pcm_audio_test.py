"""Check the F003 CLI and PCM API with deterministic ALSA file endpoints."""

import json
import os
from pathlib import Path
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory

from audio_capture_test import FRAME_COUNT, file_pcm


def playback_pcm(name, sink):
    return f"""
pcm.{name} {{
    type file
    slave.pcm "test_null"
    file {json.dumps(str(sink), ensure_ascii=False)}
    format "raw"
}}
"""


def run(args, environment, workdir, *, code=0, diagnostic=None, allowed_stderr=None):
    process = subprocess.run(args, env=environment, cwd=workdir,
                             capture_output=True, text=True, timeout=10)
    stderr_matches = diagnostic in process.stderr if diagnostic else all(
        allowed_stderr and allowed_stderr in line for line in process.stderr.splitlines()
    )
    if process.returncode != code or not stderr_matches:
        raise RuntimeError(
            f"{args}: expected exit {code}, stderr {diagnostic!r}, "
            f"got exit {process.returncode}, stdout {process.stdout!r}, stderr {process.stderr!r}"
        )
    return process.stdout


def silent_run(args, environment, workdir, **expected):
    if run(args, environment, workdir, **expected):
        raise RuntimeError(f"{args}: unexpected stdout")


def compare_sink(sink, input_bytes, frame_count, channels, period):
    padding = (-frame_count % period) * channels * 2
    expected = input_bytes + bytes(padding)
    actual = sink.read_bytes()
    if actual != expected:
        raise RuntimeError(
            f"{sink.name}: got {len(actual)} bytes, expected {len(expected)} including "
            f"{padding} zero bytes and the exact input payload"
        )


def verify(loopback, driver, directory):
    workdir = directory / "application"
    workdir.mkdir()
    source = directory / "input.raw"
    samples = [(index * 257) % 65_536 - 32_768 for index in range(FRAME_COUNT - 3)]
    samples.extend((12_345, -23_456, 32_767))
    input_bytes = struct.pack(f"={FRAME_COUNT}h", *samples)
    source.write_bytes(input_bytes)

    output = directory / "output.raw"
    matrix_output = directory / "matrix.raw"
    skipped_output = directory / "skipped.raw"
    config = directory / "alsa.conf"
    config.write_text(
        "pcm.test_null { type null }\n"
        + file_pcm("test_capture", source)
        + file_pcm("test_capture_error", source, "/dev/full")
        + playback_pcm("test_output", output)
        + playback_pcm("test_matrix", matrix_output)
        + playback_pcm("test_skipped", skipped_output),
        encoding="utf-8",
    )
    environment = dict(os.environ, ALSA_CONFIG_PATH=str(config))

    def period(device, rate, channels):
        return int(run([driver, "period", device, str(rate), str(channels)], environment, workdir))

    capture_period = period("test_output", 48_000, 1)
    args = ["--capture-device", "test_capture", "--playback-device"]
    silent_run([loopback, *args, "test_output"], environment, workdir)
    compare_sink(output, input_bytes, FRAME_COUNT, 1, capture_period)
    print(f"PASS loopback: {FRAME_COUNT} frames, exact payload, playback period {capture_period}")

    silent_run([driver, "api"], environment, workdir, allowed_stderr="/dev/full")
    silent_run([loopback], environment, workdir, code=2, diagnostic="Usage:")
    silent_run([loopback, *args, "test_missing"], environment, workdir,
               code=1, diagnostic="open PCM 'test_missing'")
    silent_run([loopback, "--capture-device", "test_capture_error", "--playback-device",
                "test_skipped"], environment, workdir, code=1, diagnostic="read PCM 'test_capture_error'")
    if skipped_output.exists() or any(workdir.iterdir()):
        raise RuntimeError("capture failure opened playback or the CLI created a work-directory artifact")
    print("PASS capture metadata and failure, invalid PCM inputs, CLI status, untouched sink and empty work directory")

    for rate in (44_100, 48_000):
        for channels in (1, 2):
            chunk = period("test_matrix", rate, channels)
            for frames in (2 * chunk, 2 * chunk + 1, 1):
                count = frames * channels
                payload = struct.pack(f"={count}h", *((i * 257) % 32_749 - 16_374 for i in range(count)))
                silent_run([driver, "play", "test_matrix", str(rate), str(channels), str(frames)],
                           environment, workdir)
                compare_sink(matrix_output, payload, frames, channels, chunk)
            print(f"PASS {rate} Hz / {channels} ch, period {chunk}: "
                  "aligned, partial and one-frame clips; exact PCM and padding; input unchanged")


if __name__ == "__main__":
    with TemporaryDirectory(prefix="ai-robot-f003-") as temporary:
        verify(sys.argv[1], sys.argv[2], Path(temporary))
