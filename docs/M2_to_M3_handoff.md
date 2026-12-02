# RK3576 项目 M2 到 M3 交接

**2026-12-01（Asia/Shanghai）。M2 的最小 ALSA 录放、xrun 恢复和连续录放验收已通过。M3 从板端离线中文转写开始。** 正式开发目录为 `E:\RK3576 project\RK3576_sleep_voice_project`。继续使用 iKF USB 麦克风、板载 PHONE（J49）耳机和现有 Debian、内核、设备树。

## M2 验收结果

| 验收项 | 板端实测 |
|---|---|
| USB 录音 CLI | `rk3576_record` 首次实录 8 秒，384,000 帧，WAV 共 768,044 字节。文件为 48 kHz、`S16_LE`、单声道，拉回文件的 SHA-256 与板端一致 |
| WAV 回放 CLI | `rk3576_play` 接受 48 kHz、`S16_LE` 的单声道或双声道 WAV，单声道复制到左右声道。默认 0 dB。请求正增益时先按文件峰值保留余量 |
| 三轮录放听验 | 双 CLI 连续三轮各录 6 秒、各播 288,000 帧。三轮输出峰值均为 −12.00 dBFS，削波计数均为 0。用户通过 PHONE 完整听清三句 |
| xrun 和 CTest | 板端 9 项 CTest 全部通过。实际将录音、回放进程各暂停 1.5 秒，分别触发一次 overrun 和 underrun。两路各恢复一次，均处理完 432,000 帧并正常退出。采集记录了不连续的位置，丢帧数未知 |
| 60 分钟长测 | USB 采集和 PHONE 静音播放重叠至少 3,600.02 秒，共核对 121 次 PCM 状态。每路处理 173,760,000 帧，xrun 均为 0，两个进程均正常退出。长测采集使用 `--discard` |

完整过程见 [USB 短录](M2_usb_capture.md)、[三轮 PHONE 听验](M2_phone_playback.md) 和 [xrun 与长测](M2_xrun_stability.md)。两个 CLI 各用一个进程和单线程阻塞读写。后续出现跨线程音频交换时再引入 SPSC 队列。

## 板卡和连接

| 项目 | 交接基线 |
|---|---|
| 板卡和系统 | 定昌 DC-M576 V02 载板、DC-C576 V02 核心板，主机名 `3576`。Debian 12 ARM64，Linux `6.1.118 #228` |
| 构建环境 | G++ `12.2.0`、CMake `3.25.1`、libasound `1.2.8`、Python `3.11.2` |
| iKF USB 采集 | USB ID `4c4a:4155`，绑定 `snd-usb-audio`。用 `hw:CARD=Device,DEV=0` 采集 48 kHz、`S16_LE`、单声道 |
| PHONE 播放 | `plughw:CARD=rockchipes8388,DEV=0`，48 kHz、`S16_LE`、双声道。听验时 `Headphone=on`、`Speaker=off`、`Output 1=27,27`（−4.5 dB） |
| PCM 协商值 | 采集、播放均为 period 6,000 帧（125 ms）、buffer 24,000 帧（500 ms） |

从 Windows 项目目录通过随板工具的 ADB 进入板端。本机可能同时连着 Android 模拟器，先核对设备列表并显式指定板卡。备用入口是 `ssh "<BOARD_SSH_USER>@<BOARD_IPV4>"`。上板后用 `lsusb -d 4c4a:4155`、`arecord -l` 和 `aplay -l` 核对设备，使用卡 ID 选路。

```powershell
$adbPath = (Resolve-Path -LiteralPath '..\固件烧录工具和驱动3.25\RKDevTool_v3.25_for_window\bin\adb.exe').Path
& $adbPath devices -l
$boardSerial = '<ADB_SERIAL>'
& $adbPath -s $boardSerial shell
```

复制完整的 `audio/` 到板端工作目录，从含有 `audio/` 的目录构建。若 ADB 保留的源文件时间戳比板时钟新，在板上用 `touch audio/CMakeLists.txt audio/*.cpp audio/*.hpp` 刷新再构建。

```sh
cmake -S audio -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
./build/rk3576_record hw:CARD=Device,DEV=0 6 m3-sample.wav
./build/rk3576_play plughw:CARD=rockchipes8388,DEV=0 m3-sample.wav
```

普通构建可以省略 `-DBUILD_TESTING=ON`。录音可用的位置参数为设备、整数秒数和 WAV 路径，输出路径需是新文件。回放可在 WAV 路径后加增益 dB 参数。录音遇到 xrun 恢复后可能有断点，做识别基线时选择 xrun 计数为 0 的独立样本。

## M3 可直接复用的样本

三条原始录音存于 `evidence/m2/2026-12-01/playback/`，均为 48 kHz、16 位小端 PCM、单声道、6 秒。

| 文件 | 参考文本 |
|---|---|
| `round-1.wav` | 第一轮，今天晴天 |
| `round-2.wav` | 第二轮，桌上有书 |
| `round-3.wav` | 第三轮，马上完成 |

同目录的 `wav-verification.txt` 包含格式和哈希核对，`three-rounds.txt` 保存录放日志。长测证据位于 `evidence/m2/2026-12-01/stability/`，其中 `ctest.txt`、`fault-board/monitor.txt`、`soak-board/monitor.txt` 和 `soak-verification.txt` 可复核验收结果。`evidence/` 由 Git 忽略，录音与原始日志保存在本机。当前 Git 分支为 `main`，已配置 `origin`，交接时尚无本地提交。新对话请选择同一个本地项目目录。

## M3 第一个验收点

1. 核对 sherpa-onnx 的 Linux ARM64 运行方式、可用 API 和候选模型许可。按 V2 先评估非流式中文 ASR 候选 SenseVoice Small。记录运行时版本、模型版本和哈希。M3 的运行时、模型和识别结果留待新对话验证。
2. 复用上面三条原始录音做回归输入。保留原 WAV，先低通抗混叠，再将 `48 kHz / S16_LE / 单声道` 重采样到模型所需的 `16 kHz / 单声道`。在板端离线识别，对照参考文本记录转写和耗时，再用 iKF 录一条新的中文短句验收。
3. 离线转写跑通后，再做命令行触发录音、固定模板回复和中文 TTS。若 TTS 输出采样率与 48 kHz 不同，转换到现有回放 CLI 能读取的格式后经 PHONE 播放。M3 后续按 V2 扩展测试语料、CER、RTF、分阶段耗时和取消演示。参见 [开发方案 V2](RK3576_sleep_voice_project_v2.md) 第 6、12、13、15 节。

## 新对话启动提示

> 请在 `E:\RK3576 project\RK3576_sleep_voice_project` 继续 M3。先读 `docs/M2_to_M3_handoff.md` 和 `docs/RK3576_sleep_voice_project_v2.md`，复用已验收的 iKF USB 输入与板载 PHONE（J49）输出。沿用现有 Debian、内核和设备树。先核对板端 sherpa-onnx ARM64 运行条件和 SenseVoice Small 候选模型许可，再把三条 M2 原始录音从 48 kHz 重采样到 16 kHz，在板端离线做中文 ASR。记录参考文本、转写和耗时，最后新录一条短句，验收到板端能离线显示正确转写。转写通过后再接 PTT、固定模板回复和中文 TTS。
