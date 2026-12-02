#!/usr/bin/env python3
"""Replay a labeled M3 corpus through one preloaded ASR and the PHONE path."""

import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import wave


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("references", type=Path, help="JSON manifest with id and reference per item")
    parser.add_argument("wav_dir", type=Path, help="directory containing ID.wav per item")
    parser.add_argument("output", type=Path, help="new JSONL output path")
    parser.add_argument("--deployment-dir", type=Path, default=Path("/root/rk3576-m3"))
    args = parser.parse_args()
    root = args.deployment_dir.resolve()
    sys.path.insert(0, str(root / "speech"))
    from m3_dialog import ASR_MODEL, REPLIES, RUNTIME, TTS_MODEL, VAD_MODEL, ReplyCache, ResidentAsr, dialogue

    try:
        refs = json.loads(args.references.read_text(encoding="utf-8"))
        if (not isinstance(refs, list) or not refs or any(not isinstance(case, dict) for case in refs)
                or not refs[0].get("reference")):
            raise ValueError("参考清单首项需要有语音，用于预热。")
        seen = set()
        for case in refs:
            case_id = case["id"]
            if not isinstance(case_id, str) or not case_id or Path(case_id).name != case_id or case_id in seen:
                raise ValueError(f"无效或重复的样本 ID：{case_id}")
            seen.add(case_id)
            wav = args.wav_dir / f"{case_id}.wav"
            if not wav.is_file() or not isinstance(case.get("reference"), str) or case.get("expected_reply") not in REPLIES:
                raise ValueError(f"样本缺失或参考字段无效：{case_id}")

        assets = root / "assets"
        runtime = assets / RUNTIME
        env = dict(os.environ, LD_LIBRARY_PATH=str(runtime / "lib"), LC_ALL="C.UTF-8")
        cache = ReplyCache(assets / "reply-cache", assets / TTS_MODEL,
                           root / "speech" / "m3_tts_worker", runtime_dir=runtime)
        if any(cache.lookup(text) is None for text in REPLIES.values()):
            raise ValueError("请先准备两条固定回复。")
        reply_ids = {text: case_id for case_id, text in REPLIES.items()}
        with args.output.open("x", encoding="utf-8") as rows:
            with ResidentAsr(root / "speech" / "m3_asr_worker", assets / ASR_MODEL, env,
                             assets / VAD_MODEL) as recognizer:
                with tempfile.TemporaryDirectory(prefix="rk3576-corpus-warmup-") as tmp:
                    warmup = Path(tmp) / "warmup.wav"
                    source = args.wav_dir / f"{refs[0]['id']}.wav"
                    subprocess.run(["sox", "-D", source, "-b", "16", warmup, "rate", "-v", "16000"], check=True)
                    recognizer.recognize(warmup)
                for turn, case in enumerate(refs, 1):
                    case_id = case["id"]
                    print("样本", case_id, flush=True)
                    runner = SimpleNamespace(deployment_dir=root, input_wav=args.wav_dir / f"{case_id}.wav",
                                             keep_dir=None, vad_trim=True)
                    with tempfile.TemporaryDirectory(prefix="rk3576-corpus-") as tmp:
                        result = dialogue(runner, Path(tmp), cache, None, recognizer, turn)
                    reply_id = reply_ids[result["reply"]]
                    rows.write(json.dumps({**case, **result, "reply_id": reply_id}, ensure_ascii=False) + "\n")
                    rows.flush()
                    if result["tts_mode"] != "cache" or result["playback_cancelled"]:
                        raise RuntimeError(f"样本 {case_id} 没有完成缓存回放。")
    except (KeyError, TypeError, ValueError, OSError, RuntimeError, EOFError, subprocess.SubprocessError, wave.Error) as error:
        print(f"语料回归失败。{error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
