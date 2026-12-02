# M3 板端离线中文转写

三份回归样本于 2026-12-01 在 RK3576 上实测，iKF USB 麦克风新录于 2026-12-02 在板端续测。日期均使用 Asia/Shanghai。

## 板端环境和模型

- 在主机名为 `3576` 的 Debian 12 ARM64 板卡上运行，内核 `6.1.118 #228`，glibc `2.36`。ADB 显式选用交接中的 RK3576。板端日历有偏差，报告日期按本地时区记，耗时取程序计时和 Bash `time`。
- 固定使用 sherpa-onnx `v1.12.25` 官方 Linux AArch64 shared CPU 包。`ldd` 在板端解析了全部依赖，随包 `libonnxruntime.so` 报告版本 `1.23.2`。以 CPU provider、2 线程、普通话 `zh`、ITN 开启进行非流式识别。[运行时发布资源](https://github.com/k2-fsa/sherpa-onnx/releases/expanded_assets/v1.12.25)
- 模型来自 FunAudioLLM 的 SenseVoiceSmall，使用 sherpa-onnx 的 `2024-07-17` INT8 ONNX 导出，输入 16 kHz 单声道。权重使用 FunASR 模型开源许可 v1.1，包含来源、作者署名及模型名称要求。本次用于本地开发和验证。sherpa-onnx 运行时代码使用 Apache-2.0。[模型与运行参数](https://k2-fsa.github.io/sherpa/onnx/sense-voice/pretrained.html) [原模型卡](https://huggingface.co/FunAudioLLM/SenseVoiceSmall) [权重许可](https://github.com/modelscope/FunASR/blob/main/MODEL_LICENSE) [运行时许可](https://github.com/k2-fsa/sherpa-onnx/blob/v1.12.25/LICENSE)

| 构件 | SHA-256 |
|---|---|
| `sherpa-onnx-v1.12.25-linux-aarch64-shared-cpu.tar.bz2` | `229d46a17015984b645c9bd34867b24d95d5850c4d0b8f34e255f9143a1ed360` |
| `sherpa-onnx-sense-voice-zh-en-ja-ko-yue-int8-2024-07-17.tar.bz2` | `7d1efa2138a65b0b488df37f8b89e3d91a60676e416f515b952358d83dfd347e` |
| `model.int8.onnx` | `c71f0ce00bec95b07744e116345e33d8cbbe08cef896382cf907bf4b51a2cd51` |
| `tokens.txt` | `f449eb28dc567533d7fa59be34e2abca8784f771850c78a47fb731a31429a1dc` |

两份归档按 GitHub 发布哈希校验，ONNX 与上游公布的文件哈希一致。[模型发布资源](https://github.com/k2-fsa/sherpa-onnx/releases/expanded_assets/asr-models) [ONNX 文件](https://huggingface.co/csukuangfj/sherpa-onnx-sense-voice-zh-en-ja-ko-yue-2024-07-17/blob/2365baeacb507f821a0c8120fcee3d484dba7a07/model.int8.onnx)

## 音频和离线核对

USB 使用 `hw:CARD=Device,DEV=0`，录音为 48 kHz、S16_LE、单声道。PHONE 使用 `plughw:CARD=rockchipes8388,DEV=0`。核对了 `Headphone=on`、`Speaker=off`、`Output 1=27,27`（−4.5 dB）。沿用 M2 的录放 CLI。

三份 6 秒原始录音的 SHA-256 在 ADB 传输后与 M2 证据一致。板端用 SoX 14.4.2 的 `rate -v` 带限重采样，输出为 16 kHz、S16_LE、单声道，每份 96,000 帧。使用 `-D` 关闭自动抖动，保留原始电平和原文件。[SoX 说明](https://manpages.debian.org/bookworm/sox/sox.1.en.html)

ASR 在 `unshare --net` 创建的独立网络命名空间内启动。该空间只有处于 DOWN 的 `lo`，没有 IPv4 或 IPv6 路由。运行时、词表、权重和 WAV 均从板端本地文件加载。中文结果由板端 CLI 打印为 UTF-8 JSON 中的 `text` 字段，ADB 用于查看和留存终端输出。

## 三份 M2 录音回归

| 样本 | 交接参考文本 | 板端原始转写 | 重采样（秒） | 模型初始化（秒） | WAV 读取及识别（秒） | RTF | CLI 总耗时（秒） |
|---|---|---|---:|---:|---:|---:|---:|
| `round-1.wav` | 第一轮，今天晴天 | 第一轮今天晴天第一轮。 | 0.022 | 4.115 | 2.063 | 0.344 | 6.423 |
| `round-2.wav` | 第二轮，桌上有书 | 第二轮桌上有书。第二轮桌上有书。 | 0.024 | 4.378 | 2.054 | 0.342 | 6.673 |
| `round-3.wav` | 第三轮，马上完成 | 第三轮马上完成。第三轮马上完成。 | 0.036 | 4.102 | 2.026 | 0.338 | 6.366 |

三条原始输出均包含交接中的完整句子。按整段时间戳分别在 4.90、3.55、3.60 秒切分，再独立解码后半段，依次得到「第一轮。」「第二轮桌上有书。」「第三轮马上完成。」。第二轮前半段单独解码为「第二人桌上游戏。」，与整段结果有差异。交接参考各只写了一遍，逐字比对会计入重复部分。记录保留 CLI 原文与时间戳，供逐段人工标注时复核。

每条单独启动 CLI。`recognizer created in` 为模型加载和识别器创建。`Elapsed seconds` 涵盖 WAV 读取、特征提取与解码。RTF 用该值除以 WAV 时长。CLI 总耗时为 Bash `time` 的墙钟时间，含加载与进程开销，重采样单独计时。[CLI 计时代码](https://github.com/k2-fsa/sherpa-onnx/blob/v1.12.25/sherpa-onnx/csrc/sherpa-onnx-offline.cc)

## iKF 新录验收

参考短句为「请打开今天的睡眠报告」。板卡重新接入 ADB 后，用 PHONE 播放 M2 提示音，随后由 iKF 采集。采集、重采样和识别在同一无外网接口的网络命名空间内执行。

- `live-1.wav` 录制 8 秒，峰值 −64.29 dBFS，转写与参考句不符。现场反馈没有听到该轮提示音。
- `live-2.wav` 将提示音峰值提高至 M2 听验用过的 −12.00 dBFS，保持混音器电平，并增加同步文字提示。14 秒录音只转出「请打开。」，对应词元时间为 12.60–13.32 秒，随后延长录音窗口。
- `live-3.wav` 验收通过。板端终端原样显示「请打开今天的睡眠报告。」，与参考逐字一致，句末标点由模型补齐。24,000 帧缓冲和 6,000 帧 period 与 M2 一致，30 秒采集保存 1,440,000 帧，录音日志无 xrun。提示音经 PHONE 播放 16,800 帧，输出峰值 −12.00 dBFS，削波 0。录放进程正常退出后两路 PCM 均为 `closed`。

| 验收样本 | 录音窗口（秒） | 重采样（秒） | 模型初始化（秒） | WAV 读取及识别（秒） | RTF | CLI 总耗时（秒） |
|---|---:|---:|---:|---:|---:|---:|
| `live-3.wav` | 30.000 | 0.093 | 4.330 | 11.749 | 0.392 | 16.259 |

板端 ASR 处理了完整 30 秒录音。词元时间戳显示正文位于约 1.02–3.30 秒。拉回的 48 kHz 原始 WAV 和 16 kHz WAV 分别与板端 SHA-256 一致。本机日志和两种 WAV 存于 `evidence/m3/2026-12-02/`，通过轮的终端日志为 `board-live-3.txt`。

## 板端复现

当前板端部署目录为 `/root/rk3576-m3`。核对归档哈希后在 `assets/` 中解压。复用的 M2 CLI 位于 `audio-bin/`。以下命令在板端 Bash 执行，输入已放在 `runs/2026-12-01/original/`。

```bash
cd /root/rk3576-m3
runtime="$PWD/assets/sherpa-onnx-v1.12.25-linux-aarch64-shared-cpu"
model="$PWD/assets/sherpa-onnx-sense-voice-zh-en-ja-ko-yue-int8-2024-07-17"
cd runs/2026-12-01
mkdir -p 16k
sox -D original/round-1.wav -b 16 16k/round-1.wav rate -v 16000
unshare --net env LC_ALL=C.UTF-8 LD_LIBRARY_PATH="$runtime/lib" \
  "$runtime/bin/sherpa-onnx-offline" --provider=cpu --num-threads=2 \
  --sample-rate=16000 --sense-voice-language=zh --sense-voice-use-itn=true \
  --debug=false --sense-voice-model="$model/model.int8.onnx" \
  --tokens="$model/tokens.txt" 16k/round-1.wav
```

本机证据目录为 `evidence/m3/2026-12-01/`。`board-model.txt` 保存板端模型校验，`board-preflight.txt` 保存音频设备、依赖与 WAV 校验，`board-regression.txt` 保存回归转写原文、分段时间和网络命名空间信息，`board-repeat-review.txt` 保存切分复核结果。
