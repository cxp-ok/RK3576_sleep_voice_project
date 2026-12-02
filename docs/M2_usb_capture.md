# M2 USB 录音 CLI 与板端短录

2026-12-01，RK3576 的 iKF USB 短录和板载 PHONE（J49）回放听验通过。板端为 Debian 12 ARM64、Linux `6.1.118 #228`。录音使用新 CLI，回放使用系统已有的 `aplay`。

## ALSA PCM 采集参数

| 参数 | 本次值 | 对采集的影响 |
|---|---|---|
| 设备 | `hw:CARD=Device,DEV=0` | 直接打开 iKF USB 硬件 PCM。复测前用 `lsusb -d 4c4a:4155` 和 `arecord -l` 核对，数字卡号可能随枚举变化 |
| 采样率 | 48,000 Hz | 每秒 48,000 帧，每个声道各有 48,000 个 sample |
| 格式和声道 | `S16_LE`、单声道、`RW_INTERLEAVED` | 每个 sample 是 16 位有符号小端整数。一个 frame 包含同一时刻所有声道的 sample。这里一帧 2 字节，同格式双声道一帧 4 字节 |
| Period | 请求 6,000 帧，协商 6,000 帧（125 ms） | 驱动分段处理 PCM 的粒度。CLI 用实际 period 设定单次读取请求的上限 |
| Buffer | 请求 24,000 帧，协商 24,000 帧（500 ms） | ALSA 环形缓冲区容量，本次相当于四个 period。采集时应用读得太慢会发生 overrun，`snd_pcm_readi()` 可返回 `-EPIPE` |

`snd_pcm_readi()` 的请求量和返回量都以帧计。一次读到的帧可能少于请求量，写入字节数按实际帧数乘每帧字节数计算。最后一批请求至多为剩余帧数。8 秒目标为 `48000 × 8 = 384000` 帧，PCM 数据为 `384000 × 2 = 768000` 字节。WAV 头另外占 44 字节。参考 [ALSA PCM 接口](https://www.alsa-project.org/alsa-doc/alsa-lib/pcm.html) 和 [最小 PCM 示例](https://www.alsa-project.org/alsa-doc/alsa-lib/_2test_2pcm_min_8c-example.html)。

## 板端编译和录音

[CMake 构建入口](../audio/CMakeLists.txt) 使用 C++17 和 ALSA。实机已有 G++ `12.2.0`、CMake `3.25.1` 和 `libasound2-dev` `1.2.8-1+b1`。从包含 `audio/` 的目录运行以下命令。

```sh
cmake -S audio -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
arecord -l
./build/rk3576_record hw:CARD=Device,DEV=0 8 capture.wav
```

CLI 需要三个位置参数，即 PCM 设备、整数秒数和新 WAV 路径。录音采用单线程阻塞读取。`std::unique_ptr` 持有 PCM 和文件句柄，负责退出时释放资源。程序打印请求值和实际参数，按读回的帧数逐批写入。已有文件会拒绝覆盖，无法恢复的读写错误会退出并清理本次未完成的输出。后来新增的 xrun 恢复和 `--discard` 模式见 [M2 xrun 记录](M2_xrun_stability.md)。实现见 [record.cpp](../audio/record.cpp)。

Windows 侧用交接中的 ADB 显式选板卡序列号，将完整的 `audio/` 复制到板上临时目录中。本次板卡时钟落后，推送保留了较新的主机时间戳。用板端 `touch audio/CMakeLists.txt audio/*.cpp audio/*.hpp` 后做干净构建，可以消除构建工具的时钟偏差告警。

## 实机验收

| 检查 | 实测结果 |
|---|---|
| 编译和加载 | AArch64 ELF，以 `-std=c++17` 编译，动态链接到板端 `libasound.so.2` |
| USB 采集 | CLI 正常退出。录音期间 `/proc/asound/Device/pcm0c/sub0/status` 为 `RUNNING`，`hw_params` 独立核对参数一致，结束后为 `closed` |
| 原始 WAV | `48000 Hz / S16_LE / mono`，384,000 帧，8.000 秒，文件 768,044 字节。板端与拉取文件的 SHA-256 一致。现场原音峰值 −45.20 dBFS，无数字削波 |
| PHONE 路由 | `Headphone=on`、`Speaker=off`。现有 `aplay` 播放试听副本时 `rockchipes8388` 为 `RUNNING`，USB 播放为 `closed`，播放正常退出后两路都回到 `closed`。`Output 1` 前后均为 `27,27`（−4.5 dB） |
| 现场语音 | 用户读测试短句，并确认通过 PHONE 耳机“都听到了”。样本主要声音集中在末尾约 2 秒 |
| CLI 失败路径 | 缺少参数、零秒、超 WAV 大小上限、非整数、设备错误均返回非零；指定已存在的输出文件时保留原内容 |

试听 WAV 将原单声道复制到左右声道，用该样本的 `+33.20 dB` 增益得到 `−12.00 dBFS` 峰值。增益仅用于这份试听文件。板端试听命令如下。

```sh
aplay -D plughw:CARD=rockchipes8388,DEV=0 -v usb-voice-live-phone.wav
```

本机证据在 `evidence/m2/2026-12-01/`。其中 `usb-voice-live.wav` 为原始录音，`usb-voice-live-phone.wav` 为试听副本，`build-final.txt`、`capture-live.txt`、`wav-analysis-live.txt`、`phone-live.txt` 和 `cli-errors.txt` 保存实测输出。后续的双 CLI 验收见 [M2 WAV 回放与 PHONE 听验](M2_phone_playback.md)。
