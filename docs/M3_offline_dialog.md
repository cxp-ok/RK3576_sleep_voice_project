# M3 板端离线按键语音闭环

实测日期为 2026-12-02（Asia/Shanghai）。板端终端第一次回车开始录音，看到 `Recording` 后说话，再按回车保存 WAV 并开始识别。端到端链路经过 iKF USB 录音、板端中文转写、固定回复、中文 TTS、48 kHz 转换和 PHONE 播放。

## 按键录音与语音链路

- `rk3576_record DEVICE MAX_SECONDS OUTPUT.wav --stop-on-stdin` 在 ALSA 分块读取之间检查回车。录音到达上限也会结束。停止后按实际帧数写回 WAV 长度，空录音返回错误。原有固定时长和 `--discard` 用法继续通过板端测试。
- `speech/m3_dialog.py` 用 48 kHz、S16_LE、单声道采集，并通过 SoX 转为 16 kHz。保留 [M3 ASR 验收](M3_offline_asr.md) 的 sherpa-onnx `v1.12.25` 和 SenseVoiceSmall INT8。识别、合成均用 CPU、2 线程，录音出现 xrun 时提示重录。
- 转写去除空白和标点后，完整匹配「请打开今天的睡眠报告」时回复「已收到睡眠报告查询请求。」，其余转写回复「请再说一遍。」。回复用本地 MeloTTS 合成，再转换至 48 kHz、S16_LE、单声道。M2 的播放程序复制到左右声道。低于 −12 dBFS 的输入在此电平预留正增益余量，超过时以 0 dB 增益播放。
- 实测使用 `unshare --net` 包住整轮，网络命名空间内只有 DOWN 的 `lo`，IPv4 和 IPv6 路由表均空。默认录音与中间 WAV 写入临时目录，程序退出时清理。`--keep-dir` 可在验收时将 WAV 保存在指定新目录。

## 中文 TTS 模型

采用 sherpa-onnx 发布的 `vits-melo-tts-zh_en`，上游为 MyShell MeloTTS-Chinese。转换包 `LICENSE` 为 MIT，原模型卡也将权重许可标为 MIT。原模型卡未列出训练语料许可。合成调用使用本地 ONNX、词表及文本规范化 FST，原始输出为 44.1 kHz、S16_LE、单声道。[发布包](https://github.com/k2-fsa/sherpa-onnx/releases/download/tts-models/vits-melo-tts-zh_en.tar.bz2) [上游模型卡](https://huggingface.co/myshell-ai/MeloTTS-Chinese) [转换包许可](https://huggingface.co/csukuangfj/vits-melo-tts-zh_en/resolve/main/LICENSE) [官方用法](https://k2-fsa.github.io/sherpa/onnx/tts/pretrained_models/vits.html#vits-melo-tts-zh-en-chinese-english-1-speaker)

| 构件 | SHA-256 |
|---|---|
| `vits-melo-tts-zh_en.tar.bz2`，Windows 和板端实测一致 | `e58351ed7149f290a54534538badd4077cdbe6fddc964b24d0bee870415d1514` |
| `model.onnx`，板端实测与转换作者发布的哈希一致 | `bf30582eb1b012250a35b1a4a80e7dfbcf8485e7bb9de0d95efbbeef0e4ad86d` |

## 板端实测

板端重新构建 ALSA 两个 CLI 后，10 项 CTest 全通过。其中 `audio.record-stdin` 覆盖提前停止、输入空闲时按上限结束、EOF 空录音清理，以及停止指令后输入的保留。

从已验收的 `live-3.wav` 取前 5 秒做回归样本，板端显示「请打开今天的睡眠报告。」和「已收到睡眠报告查询请求。」。PHONE 双声道播放 108,669 帧，输出峰值 −12.00 dBFS，削波 0。

现场用 iKF 新录同一句。验收时通过 ADB 终端送入开始和结束两次回车，结束回车由测试脚本根据现场声音活动触发。录音在 30 秒上限前结束，保存 510,000 帧（10.625 秒），采集 xrun 为 0。板端转写与参考逐字一致，PHONE 播放完整的 2.26 秒中文回复，输出峰值 −11.48 dBFS，削波 0。用户确认耳机回复听清且内容正确。测试退出后，两路 PCM 状态均为 `closed`。

| 用例 | 输入（秒） | ASR 初始化（秒） | WAV 读取及识别（秒） | TTS 合成（秒） | TTS 进程（秒） | 输入就绪至 PHONE RUNNING（秒） |
|---|---:|---:|---:|---:|---:|---:|
| 5 秒 WAV 回归 | 5.000 | 4.128 | 1.708 | 7.784 | 17.946 | 24.093 |
| iKF 现场新录 | 10.625 | 4.249 | 3.520 | 7.643 | 17.875 | 25.917 |

ASR 的两项耗时取 sherpa-onnx 原生日志。TTS 合成耗时覆盖 `Generate` 调用，TTS 进程耗时还包括初始化、写 WAV 和退出。本轮通过每 10 ms 读取 `/proc/asound/rockchipes8388/pcm0p/sub0/status` 记录首次观测到 `RUNNING` 的时刻。计时起点为捕获进程退出或回归输入已就绪，终点为 PCM 开始播放的板端状态。[TTS 计时源码](https://github.com/k2-fsa/sherpa-onnx/blob/v1.12.25/sherpa-onnx/csrc/sherpa-onnx-offline-tts.cc)

## TTS 常驻对照

`--tts-resident` 在首轮录音前启动 `m3_tts_worker`，通过 sherpa-onnx v1.12.25 C API 创建一次 MeloTTS。每轮把固定回复和 WAV 路径通过本地管道传给同一进程。进程返回合成和写 WAV 耗时，随后继续等待。会话结束后关闭管道并回收进程。单轮 CLI 仍可直接运行，`--turns` 用于在同一会话多轮录音或重复同一份回归 WAV。[v1.12.25 C API](https://github.com/k2-fsa/sherpa-onnx/blob/v1.12.25/sherpa-onnx/c-api/c-api.h)

对照按 CLI 2 轮、常驻 5 轮、CLI 3 轮顺序执行。使用同一份 5 秒 WAV，SHA-256 为 `a6c619e97b9a0f73cb789d74beedb23bb19dbdd0f9be8705333c0266aea4ae6c`。ASR、TTS 模型、CPU 线程数、SoX、固定回复和 PHONE 播放条件一致。CLI 每轮创建新模型进程，系统文件缓存沿用板端运行状态。常驻首轮和后续轮分别统计。TTS 请求耗时从提交文本到本地 WAV 可用，包含 CLI 路径每轮启动和加载的成本。端到端时间仍以 PHONE 的 ALSA 状态变为 `RUNNING` 为终点。

| 模式 | 样本 | TTS 请求中位数（秒） | TTS 合成中位数（秒） | 输入就绪到 PHONE RUNNING 中位数（秒） | 端到端范围（秒） |
|---|---:|---:|---:|---:|---:|
| 每轮启动 CLI | 5 | 17.794 | 7.525 | 24.300 | 23.911–24.704 |
| 常驻首轮，已预加载 | 1 | 7.933 | 7.932 | 14.217 | 14.217 |
| 常驻后续轮 | 4 | 7.865 | 7.864 | 13.978 | 13.719–14.145 |

常驻后续轮的端到端中位数缩短 **10.322 秒（42.48%）**。启动会话时预加载一次 TTS 模型，初始化 10.268 秒，到工作进程就绪共 10.281 秒。每轮约 8 秒的合成仍按原方式执行。5 轮常驻使用同一 PID，后续轮采样的进程 RSS 为 359.5 MiB，进程峰值 RSS 为 386.2 MiB。10 轮均打印相同的正确转写和固定回复，PHONE 均播放 108,669 帧且削波 0，三组结束时 PCM 均为 `closed`。实测网络空间只有 DOWN 的 `lo`，两类路由表均空。样本量用于本轮对照，报告中位数及范围。

逐轮校对了 30 份 WAV 的采样率、帧数和 PCM 数据长度。抽取常驻第 5 轮的合成音频做离线回识别，板端转出「已收到睡眠报告查询请求。」。最终部署版本重跑一轮，验证播放状态和会话退出后的工作进程回收。本机证据位于 `evidence/m3/2026-12-02/tts-resident/`，包含 `board-bench.txt`、`wav-verification.txt`、`final-smoke.txt` 和 `build.txt`。

## 固定回复预合成

`--prepare-replies` 在板端用同一个 MeloTTS 工作进程生成两个固定回复，再用 SoX 转为 PHONE 使用的 48 kHz、S16_LE、单声道 WAV。两份 WAV 校验通过后才切换清单。清单记录模板原文、WAV 帧数和 SHA-256，并关联模型、词表、规则、工作进程、运行库和输出参数。来源和 WAV 一致时，重复执行准备命令会复用现有文件。

普通运行默认检查 `assets/reply-cache/`。匹配模板时直接播放已校验的 WAV，`--keep-dir` 可留存实际播放的文件。清单、来源或音频无效时，应用继续实时合成。配合 `--tts-resident` 可在需要实时合成时跨轮复用模型，`--no-reply-cache` 可用于对照。缓存命中时的逐轮日志显示 `tts_mode=cache`，回复合成和重采样计时字段为空。

### 板端延迟对照

在无外网接口和路由的网络命名空间使用同一份 5 秒 WAV。按实时合成 2 轮、预合成命中 3 轮、实时合成 1 轮执行。实时路径的 TTS 在计时开始前已预加载。两条路径沿用同一 ASR、路由、PHONE 设备和增益逻辑。计时终点取首次采样到 PHONE PCM `RUNNING`。

| 回复路径 | 轮数 | 输入就绪到 PHONE 播放中位数（秒） | 范围（秒） | 回复文本就绪到 PHONE 播放中位数（秒） |
|---|---:|---:|---:|---:|
| 常驻 TTS 实时合成 | 3 | 13.838 | 13.800–13.875 | 7.588 |
| 播放预合成 WAV | 3 | 6.233 | 6.158–6.254 | 0.025 |

端到端中位数缩短 **7.605 秒（54.96%）**。两种路径的 ASR 进程耗时中位数均为 6.170 秒。板端首次准备两条回复耗时 22.708 秒，再次核对并复用耗时 0.383 秒。六轮对照输出相同正确转写和模板。另用 M2 第一轮录音验证了「请再说一遍。」也从缓存播放。在独立测试副本损坏该短句 WAV 后，正确回退至实时合成，原清单哈希保持一致。

### 现场新录和 PHONE 听验

通过 ADB 终端发送开始和结束回车，按声音活动提前结束，iKF 采集 198,000 帧（4.125 秒），xrun 为 0。板端逐字转出「请打开今天的睡眠报告。」，播放了已校验的缓存 WAV。用户确认听清「已收到睡眠报告查询请求。」，内容正确。录音结束到 PHONE 播放为 **5.775 秒**，其中 ASR 进程 5.713 秒，ASR 初始化 4.102 秒。该轮无需启动 TTS 工作进程。板端和拉回的 WAV 哈希一致，实际播放副本与预合成 WAV 逐字节一致。

本机原始证据为 `evidence/m3/2026-12-02/reply-cache/board-bench.txt`、`evidence/m3/2026-12-02/dialog-cache-live.txt` 和 `evidence/m3/2026-12-02/reply-cache/live-verification.txt`。

## ASR 常驻对照

`--asr-resident` 在首轮录音前启动 `m3_asr_worker` 并加载一次 SenseVoiceSmall INT8。每轮把本地 16 kHz WAV 通过管道交给同一工作进程。工作进程为当前 WAV 创建一个独立的识别流，在返回中文结果后释放该流，会话结束后释放模型。常驻与 CLI 均采用 CPU、2 线程、普通话、ITN 和贪心解码。两条路径共享同一个输入重采样、固定回复查找和 PHONE 播放实现。[v1.12.25 C API](https://github.com/k2-fsa/sherpa-onnx/blob/v1.12.25/sherpa-onnx/c-api/c-api.h) [CLI 计时边界](https://github.com/k2-fsa/sherpa-onnx/blob/v1.12.25/sherpa-onnx/csrc/sherpa-onnx-offline.cc)

用同一份 5 秒录音和同一个预合成回复做对照。按 CLI 3 轮、常驻 6 轮、CLI 2 轮执行。常驻首轮单列，后续 5 轮计算中位数和范围。端到端从输入就绪到首次采样到 PHONE PCM `RUNNING`。ASR 请求耗时从提交本地 WAV 到拿到可解析的转写，WAV 读取及解码单独计时。常驻模型的预加载在会话启动时单列，CLI 每轮重启模型进程，系统文件缓存沿用板端运行状态。

| ASR 模式 | 轮数 | ASR 请求中位数（秒） | 输入就绪到 PHONE 播放中位数（秒） | 端到端范围（秒） |
|---|---:|---:|---:|---:|
| 每轮启动 CLI | 5 | 6.172 | 6.222 | 6.036–6.423 |
| 常驻首轮，已预加载 | 1 | 1.727 | 1.789 | 1.789 |
| 常驻后续轮 | 5 | 1.733 | 1.800 | 1.787–1.802 |

端到端中位数缩短 **4.422 秒（71.07%）**。本次常驻预加载到进程就绪用时 4.314 秒，后续轮采样的工作进程 RSS 为 334.1 MiB，进程峰值 RSS 为 564.7 MiB。6 轮使用同一个 ASR 工作进程。11 轮均转写正确并命中相同的预合成回复，播放削波为 0，三组完成后 PHONE PCM 均为 `closed`。

同一个工作进程按报告句、M2 第一轮、报告句的顺序处理三次请求，三次转写分别与独立 CLI 的对应结果逐字一致。直接传入 48 kHz WAV 时，工作进程返回错误且无转写结果。另在绕过回复缓存的用例中同时启用两个常驻工作进程，板端对 M2 第一轮正确走「请再说一遍。」的实时合成路径，会话结束后两个工作进程均回收。

现场验收通过 ADB 终端发送回车。按声音活动提前停止，iKF 保存 522,000 帧（10.875 秒），采集 xrun 为 0。预加载的 ASR 进程逐字转出「请打开今天的睡眠报告。」，从录音结束到 PHONE 播放为 **3.795 秒**，其中 ASR 请求耗时 3.712 秒。用户确认耳机里的「已收到睡眠报告查询请求。」听清且内容正确。拉回录音与板端 SHA-256 一致，播放的 WAV 与预合成文件逐字节一致。退出会话后两个 PCM 状态均为 `closed`，工作进程已回收。

实测证据为 `evidence/m3/2026-12-02/asr-resident/build.txt`、`evidence/m3/2026-12-02/asr-resident/board-bench.txt`、`evidence/m3/2026-12-02/dialog-asr-live.txt` 和 `evidence/m3/2026-12-02/asr-resident/live-verification.txt`。

## VAD 静音裁剪

`--vad-trim` 在常驻 ASR 进程中加载 Silero。回车结束录音后，将 16 kHz PCM 按 512 帧送入检测器。每轮重置检测状态。截取第一段语音起点至最后一段终点的连续区间，句首保留 750 毫秒，句尾保留 250 毫秒，并把边界限制在录音范围内。句中停顿随区间送入 SenseVoice。尾部补零只用于检测。[固定版本检测器实现](https://github.com/k2-fsa/sherpa-onnx/blob/v1.12.25/sherpa-onnx/csrc/voice-activity-detector.cc)

板端模型为 k2-fsa 发布的 16 kHz `silero_vad.onnx`，文件 643,854 字节，SHA-256 为 `9e2449e1087496d8d4caba907f23e0bd3f78d91fa552479bb9c23ac09cbb1fd6`。使用 CPU 单线程，语音概率阈值为 0.50，最短语音 200 毫秒，最短静音 250 毫秒。Silero 上游许可为 MIT。[模型与格式](https://k2-fsa.github.io/sherpa/onnx/vad/silero-vad.html) [发布哈希](https://github.com/k2-fsa/sherpa-onnx/releases/expanded_assets/asr-models) [Silero 许可](https://github.com/snakers4/silero-vad/blob/master/LICENSE)

初测直接使用原幅度，10.875 秒录音三轮均漏检。用同一录音做增益探查，+18 dB 和 +24 dB 均得到完整转写。当前实现只对 VAD 窗口做峰值增益，目标约 −12 dBFS，上限 16 倍（约 +24 dB）。SenseVoice 使用原幅度 PCM。若无检测段且峰值不低于 −60 dBFS，整段交给 SenseVoice，避免因漏检丢句。峰值更低且无检测段时跳过解码，播放预合成的「请再说一遍。」。

校准增益后，250 毫秒的句首余量在长录音上仍丢了「请」。固定句尾后，用原幅度 PCM 比较 250、500、750 和 1,000 毫秒的句首余量，后 3 种均得到完整转写。保留 750 毫秒作为本轮板端值。

裁剪对照复用 ASR 常驻验收的 10.875 秒现场录音。原始录音和预合成回复在两种模式一致。按整段 2 轮、裁剪 3 轮、整段 1 轮执行。两种模式均预加载 SenseVoice，录音输入就绪到 PHONE `RUNNING` 的计时包含重采样、VAD（如启用）、ASR 和播放准备。

| 模式 | 轮数 | 送入 ASR（秒） | VAD 中位数（秒） | WAV 读取及解码中位数（秒） | 到 PHONE 播放中位数（秒） | 到 PHONE 播放范围（秒） |
|---|---:|---:|---:|---:|---:|---:|
| 整段识别 | 3 | 10.875 | — | 3.609 | 3.684 | 3.655–4.151 |
| VAD 裁剪 | 3 | 4.470 | 0.324 | 1.534 | 1.868 | 1.857–1.966 |

裁剪后保留原录音第 5.898–10.368 秒，即 `[94,368, 165,888)` 帧。六轮均逐字转写「请打开今天的睡眠报告。」，经 PHONE 播放相同的缓存回复。端到端中位数缩短 **1.816 秒（49.29%）**。

| 边界用例 | 原始时长（秒） | 送入 ASR（秒） | 板端核对 |
|---|---:|---:|---|
| 5 秒报告句 | 5.000 | 3.478 | 转写逐字一致 |
| 语音贴近首尾，末尾不足整窗 | 2.530 | 2.530 | 保留全段，转写逐字一致 |
| 句中插入 700 毫秒停顿 | 5.700 | 4.150 | 保留整个停顿及两侧语音，转写逐字一致 |
| M2 第一轮 | 6.000 | 5.158 | 与整段转写一致，保留原录音中的重复文本 |
| 纯静音 | 5.000 | 0.000 | 跳过识别，从 PHONE 播放「请再说一遍。」 |
| 有电平的恒定测试信号 | 3.000 | 3.000 | 无 VAD 检测段，回退整段；输出与整段识别一致 |

同一 VAD 进程在语音后处理静音，空转写与零帧边界正确，之后再次处理报告句，转写和裁剪区间均与先前一致。对照、静音和边界测试在只有 DOWN `lo` 的网络空间中运行。各组播放后 PCM 关闭，ASR 进程已回收。本机证据位于 `evidence/m3/2026-12-02/vad-trim/`，包含 `build.txt`、`board-bench.txt`、`initial-unadjusted.txt`、`gain-probe.txt`、`gain-only-short-lead.txt` 和 `range-probe.txt`。

## 板端复现

在已部署 ASR 的 `/root/rk3576-m3` 下，将 TTS 包解压到 `assets/vits-melo-tts-zh_en/`，把仓库 `speech/m3_dialog.py` 复制到 `speech/`，用最新音频源码构建并部署带 `--stop-on-stdin` 的 `audio-bin/rk3576_record`。在板端交互终端执行：

```sh
cd /root/rk3576-m3
unshare --net python3 speech/m3_dialog.py
```

等待 `Recording` 后开口，说完按回车。默认录音上限为 12 秒，可用 `--max-seconds` 修改。回归时用 `--input-wav` 指定一份 48 kHz、16 位 PCM、单声道 WAV。实测证据保存于本机 `evidence/m3/2026-12-02/`，包括 `dialog-build-ctest.txt`、`dialog-tts-model.txt`、`dialog-replay.txt`、`dialog-live.txt` 和 `dialog-live-verification.txt`。现场录音及中间 WAV 的 Windows 和板端 SHA-256 均一致。

复现常驻模式时，将 `speech/CMakeLists.txt` 和 `speech/m3_tts_worker.cpp` 放入板端部署目录的 `speech/`。在现有 ARM64 运行时目录的 `include/sherpa-onnx/c-api/` 放入 v1.12.25 的 `c-api.h`，实测 SHA-256 为 `3146584555a3ac32aa5d9b138a5fb0acca6a923bd246f0ebcf2d274df6bf0c63`。在板端构建并运行三轮会话。[固定版本头文件](https://raw.githubusercontent.com/k2-fsa/sherpa-onnx/v1.12.25/sherpa-onnx/c-api/c-api.h)

```sh
cd /root/rk3576-m3
runtime="$PWD/assets/sherpa-onnx-v1.12.25-linux-aarch64-shared-cpu"
cmake -S speech -B speech-build -DCMAKE_BUILD_TYPE=Release \
  -DSHERPA_ONNX_ROOT="$runtime"
cmake --build speech-build --parallel 2
install -m 700 speech-build/m3_tts_worker speech/m3_tts_worker
unshare --net python3 speech/m3_dialog.py --tts-resident --turns 3
```

固定回复预合成还需要将仓库的 `speech/m3_reply_cache.py` 同 `m3_dialog.py` 一起部署。构建好 `m3_tts_worker` 后，在板端运行：

```sh
cd /root/rk3576-m3
unshare --net python3 speech/m3_dialog.py --prepare-replies
unshare --net python3 speech/m3_dialog.py --tts-resident
```

使用 ASR 常驻时，将 `speech/m3_asr_worker.cpp`、更新后的 `speech/CMakeLists.txt` 和 `speech/m3_dialog.py` 同步到板端。已有 `m3_tts_worker` 和固定回复缓存可以直接复用。在板端执行：

```sh
cd /root/rk3576-m3
runtime="$PWD/assets/sherpa-onnx-v1.12.25-linux-aarch64-shared-cpu"
cmake -S speech -B speech-build -DCMAKE_BUILD_TYPE=Release \
  -DSHERPA_ONNX_ROOT="$runtime"
cmake --build speech-build --target m3_asr_worker --parallel 2
install -m 700 speech-build/m3_asr_worker speech/m3_asr_worker
unshare --net python3 speech/m3_dialog.py --asr-resident --tts-resident --turns 3
```

启用静音裁剪时，将核对过 SHA-256 的 `silero_vad.onnx` 放入板端 `assets/`，按上面的命令重建和部署 `m3_asr_worker`，然后执行：

```sh
unshare --net python3 speech/m3_dialog.py --vad-trim --tts-resident
```
