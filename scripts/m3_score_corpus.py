#!/usr/bin/env python3
"""Score RK3576 M3 labelled corpus measurements from a UTF-8 JSONL file."""

import argparse
import json
import math
from pathlib import Path
import statistics
import unicodedata


REQUIRED_TIMES = (
    "input_s",
    "asr_input_s",
    "asr_request_s",
    "asr_read_decode_s",
    "input_ready_to_phone_running_s",
)
E2E = "input_ready_to_phone_running_s"


def normalize_text(text: str) -> str:
    text = "".join(unicodedata.normalize("NFKC", text).split())
    result = []
    for index, char in enumerate(text):
        before_digit = index > 0 and text[index - 1].isdigit()
        after_digit = index + 1 < len(text) and text[index + 1].isdigit()
        # Preserve numeric punctuation so values like 45%, 3.5 and 7:30 stay distinct.
        numeric_mark = ((char in "%‰‱" and before_digit)
                        or (char in ",:/" and before_digit and after_digit)
                        or (char in ".-" and after_digit))
        if numeric_mark or not unicodedata.category(char).startswith("P"):
            result.append(char)
    return "".join(result)


def edit_distance(reference: str, transcript: str) -> int:
    previous = list(range(len(transcript) + 1))
    for row, expected in enumerate(reference, 1):
        current = [row]
        for col, actual in enumerate(transcript, 1):
            current.append(min(previous[col] + 1,
                               current[col - 1] + 1,
                               previous[col - 1] + (actual != expected)))
        previous = current
    return previous[-1]


def read_time(row: dict, field: str) -> float:
    value = row.get(field)
    if type(value) not in (int, float):
        raise ValueError(f"{field} 必须是数值")
    try:
        seconds = float(value)
    except OverflowError as error:
        raise ValueError(f"{field} 超出数值范围") from error
    if not math.isfinite(seconds) or seconds < 0 or (field == "input_s" and seconds == 0):
        raise ValueError(f"{field} 必须是有限的非负时长，input_s 需大于 0")
    return seconds


def score_row(row: dict) -> dict:
    if not isinstance(row, dict):
        raise ValueError("每行需要一个 JSON 对象")
    for field in ("id", "reference", "transcript"):
        if not isinstance(row.get(field), str):
            raise ValueError(f"{field} 必须是字符串")
    if not row["id"].strip():
        raise ValueError("id 不能为空")
    reference = row["reference"]
    variants = row.get("reference_variants", [])
    if not isinstance(variants, list) or any(not isinstance(option, str) for option in variants):
        raise ValueError("reference_variants 必须是字符串数组")
    if not reference and variants:
        raise ValueError("静音参考不能包含等价写法")

    transcript = row["transcript"]
    normalized_transcript = normalize_text(transcript)
    timings = {field: read_time(row, field) for field in REQUIRED_TIMES}
    timings["vad_s"] = None if row.get("vad_s") is None else read_time(row, "vad_s")
    rtf = timings["asr_read_decode_s"] / timings["asr_input_s"] if timings["asr_input_s"] else None
    if rtf is not None and not math.isfinite(rtf):
        raise ValueError("RTF 超出数值范围")
    result = {"id": row["id"], "reference": reference, "reference_variants": variants,
              "transcript": transcript, "normalized_transcript": normalized_transcript,
              "raw_exact": transcript == reference, "silence": reference == "", **timings,
              "rtf": rtf}
    if result["silence"]:
        return {**result, "normalized_exact": normalized_transcript == ""}

    options = [(raw, normalize_text(raw)) for raw in [reference, *variants]]
    if any(not normalized for _, normalized in options):
        raise ValueError("语音参考及等价写法须包含可评分字符")
    edits, chosen = min((edit_distance(normalized, normalized_transcript), index)
                        for index, (_, normalized) in enumerate(options))
    chosen_raw, chosen_normalized = options[chosen]
    return {**result, "chosen_reference": chosen_raw, "chosen_variant_index": chosen,
            "normalized_reference": chosen_normalized, "edits": edits, "reference_chars": len(chosen_normalized),
            "normalized_exact": edits == 0}


def load_cases(path: Path) -> list[dict]:
    cases = []
    ids = set()
    with path.open(encoding="utf-8-sig") as stream:
        for line_number, line in enumerate(stream, 1):
            if not line.strip():
                continue
            try:
                case = score_row(json.loads(line))
                if case["id"] in ids:
                    raise ValueError(f"重复 ID {case['id']!r}")
            except ValueError as error:
                raise ValueError(f"{path} 第 {line_number} 行，{error}") from error
            ids.add(case["id"])
            cases.append(case)
    if not cases:
        raise ValueError("没有可评分的 JSONL 样本")
    return cases


def nearest_rank(sorted_values: list[float], percentile: int) -> float | None:
    rank = (len(sorted_values) * percentile + 99) // 100
    return sorted_values[rank - 1] if rank else None


def summarize(cases: list[dict], timing_context: str) -> dict:
    speech = [case for case in cases if not case["silence"]]
    silence = [case for case in cases if case["silence"]]
    total_edits = sum(case["edits"] for case in speech)
    total_chars = sum(case["reference_chars"] for case in speech)
    e2e = sorted(case[E2E] for case in speech)
    rtfs = [case["rtf"] for case in speech if case["rtf"] is not None]
    return {"timing_context": timing_context, "cases": cases, "summary": {
        "speech_count": len(speech),
        "raw_exact_count": sum(case["raw_exact"] for case in speech),
        "normalized_exact_count": sum(case["normalized_exact"] for case in speech),
        "total_edits": total_edits,
        "reference_chars": total_chars,
        "micro_cer": total_edits / total_chars if total_chars else None,
        "silence_count": len(silence),
        "silence_raw_empty_count": sum(case["raw_exact"] for case in silence),
        "silence_normalized_empty_count": sum(case["normalized_exact"] for case in silence),
        "rtf_count": len(rtfs),
        "median_rtf": statistics.median(rtfs) if rtfs else None,
        "end_to_end_min_s": min(e2e, default=None),
        "end_to_end_max_s": max(e2e, default=None),
        "end_to_end_nearest_rank_p50_s": nearest_rank(e2e, 50),
        "end_to_end_nearest_rank_p95_s": nearest_rank(e2e, 95),
    }}


def show_number(value: float | None, spec: str = ".3f") -> str:
    return "无" if value is None else format(value, spec)


def print_report(report: dict) -> None:
    context = ("文件回放，输入 WAV 就绪至板端 PHONE PCM RUNNING"
               if report["timing_context"] == "replay"
               else "现场录音，录音文件就绪至板端 PHONE PCM RUNNING")
    print(f"M3 小语料验收（{context}）")
    print("普通标点和空白不计入 CER。保留数字相关的符号。仅采用明确列出的等价写法。")

    for case in report["cases"]:
        print(f"\n[{case['id']}] 原参考 {case['reference']!r}，原转写 {case['transcript']!r}")
        if case["silence"]:
            print(f"静音对照，原转写为空 {case['raw_exact']}，规范化后为空 {case['normalized_exact']}")
        else:
            if case["reference_variants"]:
                print(f"预声明等价写法 {case['reference_variants']!r}")
            print(f"采用参考 {case['chosen_reference']!r}，编辑数 {case['edits']}/{case['reference_chars']}，"
                  f"原文一致 {case['raw_exact']}，规范化后一致 {case['normalized_exact']}")
        print(f"输入 {case['input_s']:.3f} 秒，ASR 输入 {case['asr_input_s']:.3f} 秒，"
              f"ASR 请求 {case['asr_request_s']:.3f} 秒，读取及解码 {case['asr_read_decode_s']:.3f} 秒，"
              f"VAD {show_number(case['vad_s'])}，RTF {show_number(case['rtf'])}，至 PHONE {case[E2E]:.3f} 秒")

    summary = report["summary"]
    speech_count = summary["speech_count"]
    silence_count = summary["silence_count"]
    print(f"\n语音样本 {speech_count} 条，原文一致 {summary['raw_exact_count']}/{speech_count}，"
          f"规范化后一致 {summary['normalized_exact_count']}/{speech_count}")
    print(f"微平均 CER {show_number(summary['micro_cer'], '.2%')}"
          f"（{summary['total_edits']} 次编辑 / {summary['reference_chars']} 个采用参考字符）")
    print(f"静音对照 {silence_count} 条，原转写为空 {summary['silence_raw_empty_count']}/{silence_count}，"
          f"规范化后为空 {summary['silence_normalized_empty_count']}/{silence_count}")
    print(f"语音 RTF 中位数 {show_number(summary['median_rtf'])}，覆盖 {summary['rtf_count']}/{speech_count} 条")
    print(f"语音端到端 P50 {show_number(summary['end_to_end_nearest_rank_p50_s'])} 秒，"
          f"P95 {show_number(summary['end_to_end_nearest_rank_p95_s'])} 秒（最近秩法）")
    if speech_count < 50:
        print("样本量较小，延迟分位数仅描述本组结果。")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path, help="填有参考、板端转写和各阶段耗时的 JSONL")
    parser.add_argument("--timing-context", choices=("replay", "live"), default="replay",
                        help="区分文件回放或现场录音")
    parser.add_argument("--json-out", type=Path, help="写出评分明细与汇总到新 JSON 文件")
    args = parser.parse_args()
    try:
        report = summarize(load_cases(args.input), args.timing_context)
        if args.json_out:
            with args.json_out.open("x", encoding="utf-8") as stream:
                json.dump(report, stream, ensure_ascii=False, indent=2)
                stream.write("\n")
    except (OSError, ValueError) as error:
        parser.exit(1, f"评分失败。{error}\n")
    print_report(report)


if __name__ == "__main__":
    main()
