# RK3576 项目 M1 到 M2 交接

**交接日期 2026-12-01（Asia/Shanghai）。M1 所选录放链路已验收，M2 尚未开始。** 新对话从 C++17 和 ALSA 录音 CLI 起步。当前接线为 iKF USB 麦克风输入、DC-M576 V02 板载 PHONE（J49）有线耳机输出。

正式开发目录为 `E:\RK3576 project\RK3576_sleep_voice_project`。当前沿用板上的 Debian 12、内核和设备树。完整实测过程见 [M1 音频验证](M1_audio_validation.md)，总体路线见 [开发方案 V2](RK3576_sleep_voice_project_v2.md) 第 13、15 节，板卡和恢复资料见 [M0 到 M1 交接](M0_to_M1_handoff.md)。

## M1 验收基线

| 项目 | 实测结果 |
|---|---|
| 板卡和系统 | 定昌 DC-M576 V02 载板、DC-C576 V02 核心板、RK3576。现有 Debian 12 ARM64，Linux `6.1.118 #228`，主机名 `3576` |
| iKF USB 输入 | King Pro⁺ 以 `4c4a:4155` 枚举为 `USB Composite Device`，绑定 `snd-usb-audio`。测试时 ALSA 卡 ID 为 `Device`，设备号 0。`hw:CARD=Device,DEV=0` 实测 `48000 Hz / S16_LE / 单声道` |
| PHONE 输出 | J49 接独立的有线耳机。板载 ALSA 卡 ID `rockchipes8388`，设备号 0，走 SAI1 和板载 Codec。实测 `plughw:CARD=rockchipes8388,DEV=0` 可播放 `48000 Hz / S16_LE / 双声道`。插入耳机后读到 `Headphone=on`、`Speaker=off` |
| 完整录放 | 用 `arecord` 从 iKF USB 录得 16 秒 WAV，用户确认有声但偏轻。随后用 `aplay` 经 PHONE 播放同一段录音的增益副本，用户确认能听清。播放时板载 PCM 为 RUNNING，USB 播放流为 closed |

原始 USB WAV 峰值为 `-26.97 dBFS`，无数字削波。硬件 `Mic` 控件已启用且为 `147/147`，继续增大该控件没有余量。听验通过的副本加了 `+20.97 dB`，将峰值设为 `-6 dBFS`，并把单声道复制到左右声道。试播时板载 `Output 1` 临时设为 `24,24`（`-9 dB`），结束后恢复 `27,27`（`-4.5 dB`），两个播放流均已关闭。此组合是一次实测基准，`+20.97 dB` 只适用于这份样本，后续录音的增益应可调并留出削波余量。

M1 的 USB 和 PHONE 路径由 ALSA 命令行工具验证，板端未改设备树、内核、固件或持久化 mixer。J55 上的 iKF 直插测试未录到可辨认的语音，实物 MIC1 未装配，J55 原因仍待定位。蓝牙 HFP 的 CVSD 录音已确认有声，mSBC 测试为全零。USB 耳机播放端点已枚举，SPK 功放使能曾做静音探测，这两条输出尚无现场听验。以上均为对照，不影响所选 USB 输入加 PHONE 输出的验收。

## 连接和复现

- M1 主要通过 Windows 上的 `E:\RK3576 project\固件烧录工具和驱动3.25\RKDevTool_v3.25_for_window\bin\adb.exe` 操作。先用 `adb devices -l` 核对设备。本次板卡序列号为 `<ADB_SERIAL>`，使用 `adb -s "<ADB_SERIAL>" shell` 明确选板卡。本机曾同时运行 Android 模拟器，不要依赖 ADB 默认设备。
- 备用入口为 `ssh "<BOARD_SSH_USER>@<BOARD_IPV4>"`。M0 已验证有线登录，M1 的无交互 SSH 如未获认证可沿用 ADB。板端 M0 记录过 GCC/G++ `12.2.0`、CMake `3.25.1`。`libasound2-dev` 和头文件在新对话开始编译前再核实。
- ALSA 卡号会随枚举变化。先查 `arecord -l`、`aplay -l`，用卡 ID 和 USB ID 核对。`Device` 是本次 iKF 的卡 ID，`rockchipes8388` 是板载卡 ID；显式指定输入与输出。

板端最小命令如下。播放前插好 PHONE 耳机并检查路由和音量。下方 `voice-stereo.wav` 指已准备好的双声道试听 WAV；原始录音偏轻时按上面的实测做法生成试听副本。

```sh
arecord -D hw:CARD=Device,DEV=0 -t wav -f S16_LE -r 48000 -c 1 -d 8 voice.wav
aplay -D plughw:CARD=rockchipes8388,DEV=0 voice-stereo.wav
```

[M1 验证记录](M1_audio_validation.md) 第 17 节有实际播放和 mixer 恢复过程。关键本机证据位于 `evidence/m1/2026-12-01/`：

| 文件 | 用途 |
|---|---|
| `ikf-usb-voice.wav`、`ikf-usb-capture.txt` | 原始 USB 录音与实际采集日志 |
| `ikf-usb-voice-louder.wav` | 保留原话的增益副本 |
| `usb-to-phone-speech-comparison.wav`、`usb-to-phone-speech-comparison.txt` | 通过 PHONE 听验的双声道文件和播放日志 |

音频和原始日志在 `.gitignore` 覆盖的 `evidence/` 下，仅保存在现有项目目录。交接时本地 Git 为 `main`，暂无提交，已配置 [GitHub origin](https://github.com/cxp-ok/RK3576_sleep_voice_project.git)。新对话请选择这个现有项目目录，便于访问本机证据。

## M2 的第一步

1. 先讲清 PCM 帧、采样率、声道、period 和 buffer 的区别。按项目的学习方式，从最小 ALSA 示例入手，再实现关键代码。用 C++17 和 `libasound` 做最小录音 CLI，支持设备、时长、WAV 路径三个参数。按实测 USB 参数录 8 秒，用 RAII 管理 PCM 句柄，按 `snd_pcm_readi` 实际返回的帧数写文件。板端验收时核对 WAV 格式、帧数和语音内容。
2. USB 录音 CLI 上板通过后，再加 WAV 回放 CLI，选板载 PHONE 输出，处理单声道到双声道和可调增益。分别打印请求和协商后的 PCM 参数，验收时连续做三轮短语音录放并听清原话。
3. 最小录放通过后，补 xrun 恢复、缓冲、CTest 和连续测试。到需要生产者与消费者线程时，再引入 SPSC 队列。长时间稳定运行仍待实测，V2 的目标为连续录放至少 60 分钟且无未恢复的 xrun。语音识别和 TTS 在后续阶段接入，见 [开发方案 V2](RK3576_sleep_voice_project_v2.md)。

新对话可以直接发送这段：

> 请在 `E:\RK3576 project\RK3576_sleep_voice_project` 继续，只做 M2。先读 `docs\M1_to_M2_handoff.md` 和 `docs\RK3576_sleep_voice_project_v2.md`。沿用已经验收的 iKF USB 输入与板载 PHONE（J49）输出。先解释 ALSA PCM 的采集参数，再只做最小 C++17/libasound USB 录音 CLI 和板端短录验收。现有 Debian、内核和设备树沿用，暂不刷机。
