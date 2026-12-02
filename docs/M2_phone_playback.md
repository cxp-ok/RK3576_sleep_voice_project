# M2 WAV 回放 CLI 与 PHONE 听验

回放 CLI `rk3576_play` 以 C++17 和 libasound 实现。它读取 iKF USB 录音 CLI 生成的 WAV，并把 PCM 写到板载 PHONE（J49）的 ALSA 播放设备。录音基线见 [M2 USB 短录记录](M2_usb_capture.md)。

## WAV 到 ALSA PCM

1. 输入为 RIFF/WAVE 线性 PCM，48,000 Hz、16 位有符号小端、单声道或双声道。程序按 chunk 大小定位 `fmt ` 和 `data`，跳过未知 chunk 以及奇数长度 chunk 的填充字节，检查音频数据是否由完整 PCM 帧组成。
2. 单声道的采样值同时复制到左、右声道。双声道保留左右顺序。输出使用 `S16_LE` 双声道交错访问，每帧 4 字节，回放帧数与输入帧数相同。
3. `GAIN_DB` 是软件增益，范围为 `−96` 至 `+96` dB，默认 `0` dB。采样值乘以 `10^(实际增益/20)`。若正增益会让峰值超出 `−12 dBFS`，程序下调增益以保留余量。源峰值已超过该电平时，正增益请求按 `0` dB 播放。负增益按请求值衰减。日志打印请求增益、实际增益、输入和输出峰值及削波计数，便于核对每个样本。板载 mixer 音量单独读取用于核对。
4. 程序打印所选 PCM 的请求和协商参数。`snd_pcm_writei()` 按帧返回写入量。如果一次只写入部分帧，指针按实际写入量乘每帧字节数前移，继续写该批剩余帧。最后调用 `snd_pcm_drain()`，等待已经提交的音频播完。 [ALSA PCM 接口](https://www.alsa-project.org/alsa-doc/alsa-lib/pcm.html)

## 板端复现

在板上包含 `audio/` 的目录构建两个 CLI。核对 USB 卡 ID 与板载播放卡 ID，并确认 J49 耳机已插入。上一轮实测路由为 `Headphone=on`、`Speaker=off`，`Output 1=27,27`（`−4.5 dB`）。

```sh
cmake -S audio -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2

arecord -l
aplay -l
amixer -c rockchipes8388 sget Headphone
amixer -c rockchipes8388 sget Speaker
amixer -c rockchipes8388 sget 'Output 1'

./build/rk3576_record hw:CARD=Device,DEV=0 8 voice-1.wav
./build/rk3576_play plughw:CARD=rockchipes8388,DEV=0 voice-1.wav
```

对声音偏轻的样本可传第三个参数。例如 `./build/rk3576_play plughw:CARD=rockchipes8388,DEV=0 voice-1.wav +24` 请求 `+24 dB`，实际增益看该文件的峰值和程序日志。

## 三轮验收方法

使用三个新 WAV 路径，每轮读一条不同的短句，然后用回放 CLI 从 PHONE 试听原话。查看录音与回放退出码，核对 WAV 帧数和回放日志中的帧数，并在播放期间核对板载 PCM 的 `status` 为 `RUNNING`、USB 播放通道为 `closed`。`/proc/asound/rockchipes8388/pcm0p/sub0/hw_params` 用于核对板载硬件参数，`/proc/asound/Device/pcm0p/sub0/status` 用于核对 USB 播放通道。实录证据保存在本机忽略的 `evidence/` 目录。

## 2026-12-01 实机验收

在 Debian 12 ARM64 上原生构建两个 CLI，确认回放程序使用 `-std=c++17` 并链接 `libasound.so.2`。先把回放输出定向到临时 ALSA 文件 PCM，逐字节核对单声道复制、双声道顺序、正负增益和增益上限。6,103 帧测试覆盖了 period 末尾的 103 帧。另强制每次最多写 257 帧，最终 6,103 帧仍逐字节匹配。截断 WAV、错误采样率、帧对齐错误和非法增益均返回非零。

随后在同一板卡连续完成三轮 6 秒录放。每轮短提示音结束后由 iKF USB 录制一句，再用 `rk3576_play` 从 PHONE 播回该轮原始 WAV。每份录音均为 48,000 Hz、S16_LE、单声道，288,000 帧、576,044 字节。拉取文件的 SHA-256 与板端一致。用户确认三句都完整听清。

| 轮次 | 短句 | 原始峰值 | 实际增益 | 回放峰值 |
|---|---|---:|---:|---:|
| 1 | 第一轮，今天晴天 | −33.56 dBFS | +21.56 dB | −12.00 dBFS |
| 2 | 第二轮，桌上有书 | −33.38 dBFS | +21.38 dB | −12.00 dBFS |
| 3 | 第三轮，马上完成 | −29.11 dBFS | +17.11 dB | −12.00 dBFS |

三轮均请求 `+60 dB` 以验证增益上限，实际增益按每轮输入峰值确定，输出削波计数均为 0。PHONE 协商为 48,000 Hz、S16_LE、双声道，period 6,000 帧，buffer 24,000 帧。每轮录音期间 USB 采集为 `RUNNING`，回放期间 PHONE 为 `RUNNING`、USB 播放为 `closed`。三轮录放进程均正常退出，PCM 流均关闭，`Output 1` 前后均为 `27,27`（−4.5 dB）。

本机验证目录为 `evidence/m2/2026-12-01/playback/`，含 `round-1.wav` 至 `round-3.wav`、构建日志 `build.txt`、字节比对日志 `qa.txt`、三轮录放日志 `three-rounds.txt` 和 WAV 复核结果 `wav-verification.txt`。

后续的播放欠载恢复与连续录放见 [M2 xrun 记录](M2_xrun_stability.md)。
