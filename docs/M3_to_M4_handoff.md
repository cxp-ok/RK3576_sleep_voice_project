# RK3576 项目 M3 到 M4 交接

**2026-12-02（Asia/Shanghai）。M3 已按用户确认的缩减范围完成小样本验收。M4 从只读核对 RKNPU 与 RKLLM 兼容性开始。** Windows 开发目录为 `E:\RK3576 project\RK3576_sleep_voice_project`。板端沿用 Debian 12 ARM64、Linux `6.1.118 #228`、定昌 DC-M576 V02 载板和 DC-C576 V02 核心板。

## M3 已交付的基线

- `audio/` 提供 ALSA 录放 CLI。iKF USB 输入为 `hw:CARD=Device,DEV=0`，48 kHz、S16_LE、单声道。PHONE（J49）输出为 `plughw:CARD=rockchipes8388,DEV=0`，48 kHz、S16_LE、双声道。听验沿用 `Headphone=on`、`Speaker=off`、`Output 1=27,27`。
- `speech/m3_dialog.py` 串联回车录音、SoX 降采样到 16 kHz、Silero 静音裁剪、常驻 SenseVoiceSmall INT8、固定模板回复和 PHONE 播放。SenseVoice 和 MeloTTS 使用 sherpa-onnx `v1.12.25`、ONNX Runtime `1.23.2` 的 CPU 路径。常驻 C++ 工作进程与编译入口在 `speech/`。
- 两条固定回复预合成为 48 kHz WAV。命中时直接播放，清单或音频无效时回退到实时 TTS，可通过 `--tts-resident` 跨轮复用模型。交互模式播报中按回车，经 `snd_pcm_drop` 停止播放。`--vad-trim` 同时启用 ASR 常驻和静音裁剪。
- `tests/fixtures/m3_small_corpus.json` 是预先写定的参考文本，`scripts/m3_run_corpus.py` 在板端跑语料，`scripts/m3_score_corpus.py` 逐句计分。项目已有 `scripts/m0_board_audit.sh` 可作 M4 只读环境审计的起点。

| 验收 | 已核对的板端结果 |
|---|---|
| 离线中文 ASR | 三条 M2 原始录音完成回归，原转写包含重复字句并保留在日志。新录「请打开今天的睡眠报告」逐字转写正确 |
| 现场闭环 | iKF 录音、板端显示中文转写、PHONE 播出「已收到睡眠报告查询请求。」。用户听验确认清楚且内容正确 |
| 阶段延迟 | 可比 WAV 对照中，TTS 常驻由 24.300 秒降至 13.978 秒。固定回复预合成由 13.838 秒降至 6.233 秒。ASR 常驻由 6.222 秒降至 1.800 秒 |
| VAD 裁剪 | 同一份 10.875 秒录音裁至 4.470 秒，转写保持逐字一致。输入就绪到 PHONE 播放的中位数从 3.684 秒降至 1.868 秒。句首 750 毫秒、句尾 250 毫秒余量通过贴边和停顿用例 |
| 小样本回归 | 8 句语音加 1 条静音。原文一致 5/8，按预声明数字等价写法规范化后 8/8。CER 0/73，RTF 中位数 0.348。暖机 WAV 回放至 PCM `RUNNING` 的 P50/P95 为 1.459/1.953 秒 |
| 取消播放及回归测试 | 板端 5 次回车到 PCM `closed` 为 11.6–13.6 毫秒，之后能完整播放下一条回复。板端 11 项 CTest 通过 |

离线验收在仅有 DOWN `lo` 的网络命名空间中执行。P95 是 8 条小样本的最近秩统计，计时终点为 ALSA PCM 状态。V2 的 50 句语料及现场说话结束至实际首声的总体分布仍待扩大验证。当前回复使用固定模板，睡眠数据和大模型生成将在后续阶段接入。

## 板端复现与证据

板端部署目录为 `/root/rk3576-m3`。通过随板工具的 ADB 进板，核对 `adb devices -l` 结果并显式选择 RK3576。Windows 端相对路径见下方。从同一工作区继续时，实机连接值在本机 `evidence/m3/2026-12-02/board-access-local.md`。

```powershell
$adbPath = (Resolve-Path -LiteralPath '..\固件烧录工具和驱动3.25\RKDevTool_v3.25_for_window\bin\adb.exe').Path
& $adbPath devices -l
$boardSerial = '<ADB_SERIAL>'
& $adbPath -s $boardSerial shell
```

```sh
cd /root/rk3576-m3
unshare --net python3 speech/m3_dialog.py --vad-trim --tts-resident --turns 2
```

第一次回车录音，再次回车结束。播报时按回车可取消。本机 `evidence/` 包含录音、模型归档、构建和实测输出，并由 Git 忽略。完整文档包括 [离线 ASR 与模型清单](M3_offline_asr.md)、[语音闭环和各轮优化](M3_offline_dialog.md)、[小样本与取消播放验收](M3_small_acceptance.md)。最后一次验收的原始结果在 `evidence/m3/2026-12-02/small-corpus/`，包含 `board-results.jsonl`、`score.json`、`board-cancel.txt` 和 `audio-build-ctest.txt`。

## M4 的第一步

1. 阅读 [开发方案 V2](RK3576_sleep_voice_project_v2.md) 第 7、12、13、15 节及 [M0 硬件审计](M0_hardware_audit.md) 第 10、13 节。先只读核对板端内核、RKNPU 版本、设备节点和权限、内存、磁盘以及 ARM64 库。保留内核日志中的 `can't request region for resource` 供核对。
2. M0 曾观测到 RKNPU `0.9.8` 和板端 `/usr/lib/librknnrt.so`。有限目录检索未找到 RKLLM 库或头文件，NPU 推理兼容性尚待实测。定昌 `ZTL_Base_AI_SDK_20250418_1628` 随包 RKNN Toolkit2 `2.3.2`、RKLLM `1.2.0`。V2 的 RKLLM `v1.3.1` 属于候选，需核对当前板端的驱动、Toolkit、Runtime、头文件和模型版本组合。[Rockchip RKLLM 发布记录](https://github.com/airockchip/rknn-llm/releases)
3. 兼容性核对通过后，从独立板端目录运行官方最小示例。优先评估 Qwen3-0.6B W4A16 的非思考模式，记录本地固定中文提示词、终端输出、返回码、Toolkit/Runtime/模型 SHA-256、首 token 延迟、解码速度和峰值内存。后续再测 W8A8、封装生成回调与取消、接入 M3 语音链路。

保持现有 Debian、内核、设备树和音频配置。按照 V2，刷写或修改内核需要明确的备份和用户确认。

## 复制给新对话

> 请在 `E:\RK3576 project\RK3576_sleep_voice_project` 继续 M4。先读 `docs/M3_to_M4_handoff.md`、`docs/RK3576_sleep_voice_project_v2.md` 第 7、12、13、15 节，以及 `docs/M0_hardware_audit.md` 第 10、13 节。沿用当前 Debian、内核、设备树和 M3 语音基线。第一步只读核对 RK3576 的 RKNPU 驱动、NPU 节点、权限和 RKLLM SDK/Runtime/模型兼容组合，记录证据并列出实际差异。核对通过后，再按交接跑官方最小示例，建立 Qwen3-0.6B W4A16 的板端实测基线。
