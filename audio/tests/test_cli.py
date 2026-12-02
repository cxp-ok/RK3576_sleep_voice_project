import argparse
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import wave


ALSA_CONFIG = '''pcm.test_capture {
    type null
}
pcm.test_sink {
    type file
    slave.pcm "test_capture"
    file "played.raw"
    format "raw"
}
'''
RECOVERED = "Test fixture: recover -EPIPE"
SAMPLE_RATE = 48000
PLAYBACK_MONO = [0, -32768, 32767, -278, 7831] * 1220 + [-35, 597, -1792]


def pcm16(samples):
    return struct.pack(f"<{len(samples)}h", *samples)


def wav_chunk(tag, data):
    return tag + struct.pack("<I", len(data)) + data + b"\0" * (len(data) % 2)


def make_playback_wav(path, *, truncate=False):
    format_chunk = wav_chunk(b"fmt ", struct.pack("<HHIIHH", 1, 1, SAMPLE_RATE, 96000, 2, 16))
    data = b"WAVE" + format_chunk + wav_chunk(b"JUNK", b"abc") + wav_chunk(b"data", pcm16(PLAYBACK_MONO))
    contents = b"RIFF" + struct.pack("<I", len(data)) + data
    path.write_bytes(contents[:-1] if truncate else contents)


def invoke(binary, directory, preload, arguments, *, fault="none", exit_code=0, stdin=None, stop_fd=None):
    env = {**os.environ, "ALSA_CONFIG_PATH": str(directory / "alsa.conf"),
           "LD_PRELOAD": str(preload), "RK3576_TEST_XRUN": fault}
    pass_fds = ()
    if stop_fd is not None:
        env["RK3576_TEST_STOP_FD"] = str(stop_fd)
        pass_fds = (stop_fd,)
    result = subprocess.run([str(binary), *arguments], cwd=directory, env=env,
                            stdin=stdin, pass_fds=pass_fds,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, encoding="utf-8", errors="replace", timeout=10)
    print(result.stdout, end="")
    assert result.returncode == exit_code, f"Expected exit {exit_code}, got {result.returncode}"
    return result.stdout


def check_capture_wav(path, frames=SAMPLE_RATE):
    with wave.open(str(path), "rb") as source:
        assert source.getparams()[:5] == (1, 2, SAMPLE_RATE, frames, "NONE")
        actual = source.readframes(frames + 1)
    riff = path.read_bytes()
    assert len(riff) == 44 + 2 * frames, "WAV file size did not match the frame count"
    assert struct.unpack_from("<I", riff, 4)[0] == len(riff) - 8, "Incorrect RIFF size"
    expected = struct.pack(f"<{frames}H", *((frame * 67 + 13) % 65536 for frame in range(frames)))
    assert actual == expected, "Capture frame data was dropped, repeated, or reordered"


def check_xruns(log, stream, count):
    assert f"{stream} xruns={count} recovered={count}" in log, "Unexpected CLI xrun counters"
    assert log.count(RECOVERED) == count, "Expected one ALSA recovery call for each recovered xrun"


def record_stdin(binary, directory, preload):
    reader, writer = os.pipe()
    with os.fdopen(reader, "rb") as stdin, os.fdopen(writer, "wb") as control:
        log = invoke(binary, directory, preload, ["test_capture", "1", "early.wav", "--stop-on-stdin"],
                     stdin=stdin, stop_fd=control.fileno())
        assert "Recording 48000 frames" in log
        assert "Saved 257 frames (514 PCM bytes)" in log
        check_xruns(log, "Capture", 0)
        check_capture_wav(directory / "early.wav", frames=257)
        control.close()
        assert stdin.read() == b"next input\n", "Input after the stop newline was consumed"

    reader, writer = os.pipe()
    with os.fdopen(reader, "rb") as stdin, os.fdopen(writer, "wb"):
        log = invoke(binary, directory, preload, ["test_capture", "1", "limit.wav", "--stop-on-stdin"],
                     stdin=stdin)
        assert "Saved 48000 frames (96000 PCM bytes)" in log
        check_capture_wav(directory / "limit.wav")

    log = invoke(binary, directory, preload, ["test_capture", "1", "empty.wav", "--stop-on-stdin"],
                 stdin=subprocess.DEVNULL, exit_code=1)
    assert "stopped before any PCM frames" in log
    assert not (directory / "empty.wav").exists(), "Empty capture left a WAV"


def record(scenario, binary, directory, preload):
    if scenario == "record-stdin":
        record_stdin(binary, directory, preload)
        return

    if scenario == "discard":
        log = invoke(binary, directory, preload, ["test_capture", "1", "--discard"])
        check_xruns(log, "Capture", 0)
        assert list(directory.glob("*.wav")) == [], "Discard mode created a WAV"
        return

    fault, exit_code, count = {
        "record-wav": ("none", 0, 0),
        "capture-xrun": ("once", 0, 1),
        "recovery-budget": ("repeat", 1, 3),
        "recovery-failure": ("fail", 1, 1),
        "progress-resets-recovery-budget": ("spaced", 0, 4),
    }[scenario]
    name = "recorded.wav"
    log = invoke(binary, directory, preload, ["test_capture", "1", name], fault=fault, exit_code=exit_code)
    path = directory / name
    if exit_code == 0:
        check_xruns(log, "Capture", count)
        check_capture_wav(path)
    else:
        assert log.count(RECOVERED) == count, "Unexpected number of recovery calls before failing"
        reason = ("xrun recovery failed" if scenario == "recovery-failure"
                  else "xrun recovery budget exhausted without frame progress")
        assert reason in log, "Expected the xrun failure reason"
        assert not path.exists(), "Failed capture left behind an incomplete WAV"


def playback_cancel(binary, directory, preload, name):
    arguments = ["test_sink", name, "--cancel-on-stdin"]
    output = directory / "played.raw"
    expected = pcm16([sample for sample in PLAYBACK_MONO for _ in range(2)])

    for fault, marker, accepted in (("cancel-write", "write would block", expected[:257 * 4]),
                                    ("cancel-drain", "drain still pending", expected)):
        reader, writer = os.pipe()
        with os.fdopen(reader, "rb") as stdin, os.fdopen(writer, "wb") as control:
            log = invoke(binary, directory, preload, arguments, fault=fault, exit_code=3,
                         stdin=stdin, stop_fd=control.fileno())
            assert f"Test fixture: {marker}" in log
            assert 0 <= log.index("Test fixture: drop PCM") < log.index("Playback cancelled")
            assert "Played " not in log
            check_xruns(log, "Playback", 0)
            assert output.read_bytes() == accepted
            control.close()
            assert stdin.read() == b"next input\n", "Input after the cancel newline was consumed"
        output.unlink()

    log = invoke(binary, directory, preload, arguments, stdin=subprocess.DEVNULL, exit_code=3)
    assert "Playback cancelled" in log and "Played " not in log
    if output.exists():
        output.unlink()

    reader, writer = os.pipe()
    with os.fdopen(reader, "rb") as stdin, os.fdopen(writer, "wb"):
        log = invoke(binary, directory, preload, ["test_sink", name, "+0", "--cancel-on-stdin"],
                     stdin=stdin, fault="drain-eagain")
        assert "Test fixture: drain still pending" in log
        assert f"Played {len(PLAYBACK_MONO)} frames" in log
        check_xruns(log, "Playback", 0)
        assert output.read_bytes() == expected


def playback(scenario, binary, directory, preload):
    truncated = scenario == "playback-rejects-bad-wav"
    fault = "once" if scenario == "playback-xrun" else "none"
    name = "source.wav"
    make_playback_wav(directory / name, truncate=truncated)
    if scenario == "playback-cancel":
        playback_cancel(binary, directory, preload, name)
        return
    log = invoke(binary, directory, preload, ["test_sink", name], fault=fault, exit_code=int(truncated))
    output = directory / "played.raw"
    if truncated:
        assert not output.exists(), "The PCM opened before the invalid WAV was rejected"
    else:
        check_xruns(log, "Playback", int(fault == "once"))
        expected = pcm16([sample for sample in PLAYBACK_MONO for _ in range(2)])
        assert output.read_bytes() == expected, "Playback frame data was dropped, repeated, or reordered"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("scenario")
    parser.add_argument("recorder", type=Path)
    parser.add_argument("player", type=Path)
    parser.add_argument("preload", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="rk3576-audio-ctest.") as temporary:
        directory = Path(temporary)
        (directory / "alsa.conf").write_text(ALSA_CONFIG, encoding="ascii")
        if args.scenario.startswith("playback-"):
            playback(args.scenario, args.player, directory, args.preload)
        else:
            record(args.scenario, args.recorder, directory, args.preload)


if __name__ == "__main__":
    main()
