#!/usr/bin/env python3
"""Run offline Mandarin dialogue on the RK3576 development board."""

import argparse
from contextlib import ExitStack
import json
import math
import os
from pathlib import Path
import re
from select import select
from shutil import copyfile
import subprocess
import sys
import tempfile
from time import perf_counter, sleep
from unicodedata import category
import wave

from m3_reply_cache import REPLIES, ReplyCache, SOX_GLOBAL_OPTIONS, SOX_OUTPUT_OPTIONS, SOX_RATE_EFFECT


CAPTURE_DEVICE = "hw:CARD=Device,DEV=0"
PHONE_DEVICE = "plughw:CARD=rockchipes8388,DEV=0"
PHONE_STATUS = Path("/proc/asound/rockchipes8388/pcm0p/sub0/status")
REQUEST = "请打开今天的睡眠报告"
RUNTIME = "sherpa-onnx-v1.12.25-linux-aarch64-shared-cpu"
ASR_MODEL = "sherpa-onnx-sense-voice-zh-en-ja-ko-yue-int8-2024-07-17"
TTS_MODEL = "vits-melo-tts-zh_en"
VAD_MODEL = "silero_vad.onnx"
ASR_SAMPLE_RATE = 16000


class ResidentWorker:
    def __init__(self, worker, model, env, *worker_args):
        self.command = [worker, model, *worker_args]
        self.env = env

    def __enter__(self):
        started = perf_counter()
        print(f"正在预加载 {self.name.upper()} 模型。", flush=True)
        self.process = subprocess.Popen(self.command, env=self.env, stdin=subprocess.PIPE,
                                        stdout=subprocess.PIPE, start_new_session=True)
        try:
            init_s, = self.read_status("ready", 1)
            print(json.dumps({"event": f"{self.name}_ready", f"{self.name}_init_s": self.seconds(init_s),
                              f"{self.name}_ready_wall_s": round(perf_counter() - started, 3),
                              **self.memory()}), flush=True)
        except BaseException:
            self.close()
            raise
        return self

    def __exit__(self, error_type, *_):
        return_code = self.close()
        if error_type is None and return_code:
            raise RuntimeError(f"{self.name.upper()} 工作进程退出码为 {return_code}。")

    def close(self):
        try:
            try:
                self.process.stdin.close()
            except BrokenPipeError:
                pass
            try:
                return self.process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                self.process.kill()
                return self.process.wait()
        finally:
            self.process.stdout.close()

    def read_status(self, expected, count, limit=128):
        # Exactly one line per command. Bound the read even if the worker stalls
        # or exits in the middle of a response.
        deadline = perf_counter() + 60
        stream = self.process.stdout.fileno()
        response = bytearray()
        name = self.name.upper()
        while len(response) < limit:
            remaining = deadline - perf_counter()
            if remaining <= 0 or not select([stream], [], [], remaining)[0]:
                raise RuntimeError(f"{name} 工作进程等待 {expected} 超时。")
            block = os.read(stream, min(4096, limit - len(response)))
            if not block:
                raise RuntimeError(f"{name} 工作进程未返回 {expected} 就退出。")
            response.extend(block)
            if response.endswith(b"\n"):
                break
        fields = response.rstrip(b"\n").split(b"\t", count)
        if not response.endswith(b"\n") or fields[0] != expected.encode() or len(fields) != count + 1:
            raise RuntimeError(f"{name} 工作进程返回了无效状态。")
        return fields[1:]

    def seconds(self, field):
        value = float(field)
        if not math.isfinite(value) or value < 0:
            raise RuntimeError(f"{self.name.upper()} 工作进程返回了无效耗时。")
        return value

    def write_request(self, *fields):
        lines = [str(field) for field in fields]
        if any("\r" in line or "\n" in line for line in lines):
            raise RuntimeError("工作进程的请求字段不能包含换行符。")
        self.process.stdin.write(("\n".join(lines) + "\n").encode("utf-8"))
        self.process.stdin.flush()

    def memory(self):
        pid = self.process.pid
        status = Path(f"/proc/{pid}/status").read_text()
        metrics = {f"{self.name}_worker_pid": pid}
        for field, key in (("VmRSS", "rss_kib"), ("VmHWM", "peak_rss_kib")):
            match = re.search(rf"^{field}:\s+(\d+) kB", status, re.MULTILINE)
            if match:
                metrics[f"{self.name}_{key}"] = int(match[1])
        return metrics


class ResidentTts(ResidentWorker):
    name = "tts"

    def synthesize(self, output, reply):
        started = perf_counter()
        self.write_request(output, reply)
        generate, write = self.read_status("ok", 2)
        return self.seconds(generate), self.seconds(write), perf_counter() - started


class ResidentAsr(ResidentWorker):
    name = "asr"

    def recognize(self, source):
        self.write_request(source)
        decode, payload = self.read_status("ok", 2, limit=256 * 1024)
        return json.loads(payload), self.seconds(decode)


def capture(recorder, source, max_seconds):
    print("按回车开始录音。看到 Recording 后说话，说完再按回车。", flush=True)
    input()
    output = []
    command = [recorder, CAPTURE_DEVICE, str(max_seconds), source, "--stop-on-stdin"]
    # Inherit terminal stdin so the recorder can see the stop key while we relay its output.
    with subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          text=True, encoding="utf-8", errors="replace") as process:
        for line in process.stdout:
            print(line, end="", flush=True)
            output.append(line)
        if process.wait():
            raise RuntimeError("录音失败。")
    if re.search(r"Capture (?:xruns|discontinuities)=[1-9]", "".join(output)):
        raise RuntimeError("录音中有 xrun，请重新录制。")


def wav_duration(path, rate):
    with wave.open(str(path), "rb") as wav:
        if (wav.getnchannels(), wav.getsampwidth(), wav.getframerate()) != (1, 2, rate):
            raise RuntimeError(f"WAV 需要 {rate} Hz、S16_LE、单声道：{path}")
        frames = wav.getnframes()
        if frames == 0 or len(wav.readframes(frames)) != 2 * frames:
            raise RuntimeError(f"WAV 音频缺失或截断：{path}")
        return frames / rate


def run_inference(command, env):
    start = perf_counter()
    result = subprocess.run(command, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, encoding="utf-8", errors="replace")
    elapsed = perf_counter() - start
    if result.returncode:
        print(result.stdout, file=sys.stderr, end="")
        raise RuntimeError(f"{command[0].name} 退出码为 {result.returncode}。")
    return result.stdout, elapsed


def seconds_from(output, field):
    match = re.search(rf"^{re.escape(field)} (\d+(?:\.\d+)?) s\b", output, re.MULTILINE)
    if match is None:
        raise RuntimeError(f"推理日志缺失计时字段 {field}。")
    return float(match[1])


def play(player, source, can_cancel):
    # The agreed PHONE endpoint has one playback subdevice. Sample its ALSA state
    # every 10 ms to measure playback startup without observing the analog output.
    if PHONE_STATUS.read_text().strip() != "closed":
        raise RuntimeError("PHONE PCM 正在使用。")
    command = [player, PHONE_DEVICE, source, "+24"]
    if can_cancel:
        print("播放中按回车可取消。", flush=True)
        command.append("--cancel-on-stdin")
    running_at = None
    with subprocess.Popen(command) as process:
        while process.poll() is None:
            if running_at is None and PHONE_STATUS.read_text().startswith("state: RUNNING"):
                running_at = perf_counter()
            sleep(0.01)
        cancelled = can_cancel and process.returncode == 3
        if process.returncode and not cancelled:
            raise RuntimeError("PHONE 播放失败。")
    if (running_at is None and not cancelled) or PHONE_STATUS.read_text().strip() != "closed":
        raise RuntimeError("未观测到 PHONE 完成播放状态切换。")
    if cancelled:
        print("已取消播放。", flush=True)
    return running_at, cancelled


def resample_reply(source, destination):
    start = perf_counter()
    subprocess.run(["sox", *SOX_GLOBAL_OPTIONS, source, *SOX_OUTPUT_OPTIONS,
                    destination, *SOX_RATE_EFFECT], check=True)
    return perf_counter() - start


def vad_metrics(recognition):
    input_frames, asr_frames, start, end = (
        recognition.get(key) for key in ("input_frames", "asr_frames", "asr_start_sample", "asr_end_sample")
    )
    speech = recognition.get("speech_detected")
    fallback = recognition.get("vad_fallback")
    gain = recognition.get("vad_gain")
    elapsed = recognition.get("vad_s")
    if (any(type(value) is not int for value in (input_frames, asr_frames, start, end))
            or input_frames <= 0 or not 0 <= start <= end <= input_frames or asr_frames != end - start
            or type(speech) is not bool or type(fallback) is not bool
            or type(gain) not in (int, float) or not math.isfinite(gain) or gain < 1
            or type(elapsed) not in (int, float) or not math.isfinite(elapsed) or elapsed < 0):
        raise RuntimeError("ASR 工作进程返回了无效的 VAD 裁剪结果。")
    if fallback:
        valid_bounds = not speech and (start, end) == (0, input_frames)
    elif speech:
        valid_bounds = asr_frames > 0
    else:
        valid_bounds = start == end == 0 and not recognition["text"]
    if not valid_bounds:
        raise RuntimeError("ASR 工作进程返回的 VAD 状态与裁剪边界不一致。")
    return {"asr_input_s": asr_frames / ASR_SAMPLE_RATE, "vad_s": elapsed,
            "vad_gain": gain, "vad_fallback": fallback,
            "input_frames": input_frames, "asr_frames": asr_frames,
            "asr_start_sample": start, "asr_end_sample": end, "speech_detected": speech}


def dialogue(args, directory, cache, get_resident, recognizer, turn):
    root = args.deployment_dir
    runtime = root / "assets" / RUNTIME
    asr = root / "assets" / ASR_MODEL
    tts = root / "assets" / TTS_MODEL
    recorder = root / "audio-bin" / "rk3576_record"
    player = root / "audio-bin" / "rk3576_play"
    env = dict(os.environ, LD_LIBRARY_PATH=str(runtime / "lib"), LC_ALL="C.UTF-8")

    source = args.input_wav.resolve() if args.input_wav else directory / "capture.wav"
    if args.input_wav is None:
        capture(recorder, source, args.max_seconds)
    capture_end = perf_counter()
    duration = wav_duration(source, 48000)
    wav16 = directory / "capture-16k.wav"
    subprocess.run(["sox", "-D", source, "-b", "16", wav16, "rate", "-v", str(ASR_SAMPLE_RATE)], check=True)
    asr_start = perf_counter()

    print("正在识别。", flush=True)
    request_start = perf_counter()
    asr_init = asr_process = None
    if recognizer:
        recognition, asr_decode = recognizer.recognize(wav16)
    else:
        output, asr_process = run_inference([
            runtime / "bin" / "sherpa-onnx-offline", "--provider=cpu", "--num-threads=2",
            "--sample-rate=16000", "--sense-voice-language=zh", "--sense-voice-use-itn=true",
            f"--sense-voice-model={asr / 'model.int8.onnx'}", f"--tokens={asr / 'tokens.txt'}", wav16,
        ], env)
        recognition = next((json.loads(line) for line in output.splitlines() if line.startswith('{"lang":')), None)
        asr_init = seconds_from(output, "recognizer created in")
        asr_decode = seconds_from(output, "Elapsed seconds:")
    if not isinstance(recognition, dict) or not isinstance(recognition.get("text"), str):
        raise RuntimeError("识别结果中缺少转写。")
    vad = vad_metrics(recognition) if args.vad_trim else {"asr_input_s": duration}
    asr_elapsed = perf_counter() - request_start
    text = recognition["text"]
    if vad.get("vad_fallback"):
        print("VAD 保留整段录音供识别。", flush=True)
    elif vad.get("speech_detected") is False:
        print("未检测到语音。", flush=True)
    print("转写", text, flush=True)
    normalized = "".join(char for char in text if not char.isspace() and not category(char).startswith("P"))
    reply = REPLIES["report" if normalized == REQUEST else "retry"]
    reply_ready = perf_counter()
    print("回复", reply, flush=True)

    lookup_start = perf_counter()
    wav48 = cache.lookup(reply) if cache else None
    lookup_elapsed = perf_counter() - lookup_start if cache else None
    resident = None
    tts_generate = tts_write = tts_process = tts_elapsed = tts_resample = None
    mode = "cache"
    if wav48 is None:
        synthesized = directory / "reply-native.wav"
        if get_resident:
            mode = "resident"
            resident = get_resident()
            tts_generate, tts_write, tts_elapsed = resident.synthesize(synthesized, reply)
        else:
            mode = "cli"
            rules = ",".join(str(tts / name) for name in ("phone.fst", "date.fst", "number.fst"))
            output_tts, tts_process = run_inference([
                runtime / "bin" / "sherpa-onnx-offline-tts", "--provider=cpu", "--num-threads=2", "--sid=0",
                f"--vits-model={tts / 'model.onnx'}", f"--vits-lexicon={tts / 'lexicon.txt'}",
                f"--vits-tokens={tts / 'tokens.txt'}", f"--tts-rule-fsts={rules}",
                f"--output-filename={synthesized}", reply,
            ], env)
            tts_generate = seconds_from(output_tts, "Elapsed seconds:")
            tts_elapsed = tts_process
        wav48 = directory / "reply-48k.wav"
        tts_resample = resample_reply(synthesized, wav48)
    running_at, playback_cancelled = play(player, wav48, can_cancel=args.input_wav is None)
    if mode == "cache" and args.keep_dir:
        copyfile(wav48, directory / "reply-48k.wav")

    metrics = {
        "input_s": duration,
        **vad,
        "asr_resample_s": asr_start - capture_end,
        "asr_init_s": asr_init,
        "asr_read_decode_s": asr_decode,
        "asr_process_s": asr_process,
        "asr_request_s": asr_elapsed,
        "tts_generate_s": tts_generate,
        "tts_write_s": tts_write,
        "tts_process_s": tts_process,
        "tts_request_s": tts_elapsed,
        "tts_resample_s": tts_resample,
        "reply_cache_lookup_s": lookup_elapsed,
        "reply_ready_to_phone_running_s": None if running_at is None else running_at - reply_ready,
        "input_ready_to_phone_running_s": None if running_at is None else running_at - capture_end,
        "playback_cancelled": playback_cancelled,
    }
    timing = {key: round(value, 3) if isinstance(value, float) else value for key, value in metrics.items()}
    result = {**timing, "turn": turn, "asr_mode": "resident" if recognizer else "cli", "tts_mode": mode,
              "vad_trim": args.vad_trim, **(recognizer.memory() if recognizer else {}),
              **(resident.memory() if resident else {})}
    print(json.dumps(result), flush=True)
    return {**result, "transcript": text, "reply": reply}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--deployment-dir", type=Path, default=Path("/root/rk3576-m3"))
    parser.add_argument("--max-seconds", type=int, default=12, metavar="1-30",
                        help="录音上限，默认 12 秒")
    parser.add_argument("--input-wav", type=Path, help="用一份已有的 48 kHz WAV 回归")
    parser.add_argument("--keep-dir", type=Path, help="仅在验收时，将 WAV 保留在指定新目录")
    parser.add_argument("--asr-resident", action="store_true", help="在录音前加载一次 ASR 模型，跨轮复用")
    parser.add_argument("--vad-trim", action="store_true", help="启用 ASR 常驻并用 Silero 裁剪首尾静音")
    parser.add_argument("--tts-resident", action="store_true", help="实时合成时跨轮复用 TTS 模型")
    parser.add_argument("--prepare-replies", action="store_true", help="生成并发布两条固定回复后退出")
    parser.add_argument("--no-reply-cache", action="store_true", help="跳过固定回复缓存，用于对照")
    parser.add_argument("--reply-cache-dir", type=Path, help="覆盖部署目录下的 assets/reply-cache")
    parser.add_argument("--turns", type=int, default=1, help="会话轮数，默认 1")
    args = parser.parse_args()
    args.deployment_dir = args.deployment_dir.resolve()
    if not 1 <= args.max_seconds <= 30:
        parser.error("--max-seconds 需要在 1 到 30 秒之间。")
    if args.input_wav is None and not args.prepare_replies and not sys.stdin.isatty():
        parser.error("按键录音需要交互终端。")
    if args.turns < 1:
        parser.error("--turns 需要为正整数。")
    if args.prepare_replies and (args.no_reply_cache or args.input_wav is not None or args.keep_dir is not None):
        parser.error("--prepare-replies 不能与 --no-reply-cache、--input-wav 或 --keep-dir 一起使用。")
    try:
        assets = args.deployment_dir / "assets"
        env = dict(os.environ, LD_LIBRARY_PATH=str(assets / RUNTIME / "lib"), LC_ALL="C.UTF-8")
        worker = args.deployment_dir / "speech" / "m3_tts_worker"
        model = assets / TTS_MODEL
        cache_dir = (args.reply_cache_dir or assets / "reply-cache").resolve()
        cache = None if args.no_reply_cache else ReplyCache(cache_dir, model, worker, runtime_dir=assets / RUNTIME)
        with ExitStack() as processes:
            resident = None

            def get_resident():
                nonlocal resident
                if resident is None:
                    resident = processes.enter_context(ResidentTts(worker, model, env))
                return resident

            if args.prepare_replies:
                def render(destination, text):
                    with tempfile.TemporaryDirectory(prefix="rk3576-fixed-reply-") as temporary:
                        native = Path(temporary) / "reply-native.wav"
                        get_resident().synthesize(native, text)
                        resample_reply(native, destination)

                cache.prepare(render)
                print(f"固定回复已就绪。{cache_dir}", flush=True)
                return 0

            recognizer = None
            if args.asr_resident or args.vad_trim:
                asr_worker = args.deployment_dir / "speech" / "m3_asr_worker"
                vad_model = (assets / VAD_MODEL,) if args.vad_trim else ()
                recognizer = processes.enter_context(ResidentAsr(asr_worker, assets / ASR_MODEL, env, *vad_model))

            cache_hits = 0
            if cache:
                check_start = perf_counter()
                cache_hits = sum(cache.lookup(text) is not None for text in REPLIES.values())
                print(json.dumps({"event": "reply_cache_checked", "ready_replies": cache_hits,
                                  "check_s": round(perf_counter() - check_start, 3)}), flush=True)
            if args.tts_resident and cache_hits == 0:
                get_resident()
            if args.keep_dir:
                args.keep_dir.mkdir(mode=0o700)
            tts_provider = get_resident if args.tts_resident else None
            for turn in range(1, args.turns + 1):
                if args.keep_dir:
                    directory = args.keep_dir.resolve()
                    if args.turns > 1:
                        directory /= f"turn-{turn:02d}"
                        directory.mkdir(mode=0o700)
                    dialogue(args, directory, cache, tts_provider, recognizer, turn)
                else:
                    with tempfile.TemporaryDirectory(prefix="rk3576-dialog-") as directory:
                        dialogue(args, Path(directory), cache, tts_provider, recognizer, turn)
    except KeyboardInterrupt:
        print("已取消。", file=sys.stderr)
        return 130
    except (EOFError, OSError, RuntimeError, ValueError, subprocess.SubprocessError, wave.Error) as error:
        print(f"语音闭环失败。{error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
