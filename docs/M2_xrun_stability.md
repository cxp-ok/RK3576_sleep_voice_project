# M2 ALSA xrun 恢复与连续录放

本步沿用 iKF USB 输入 `hw:CARD=Device,DEV=0` 与板载 PHONE（J49）输出 `plughw:CARD=rockchipes8388,DEV=0`。两条链路继续请求 48 kHz、S16_LE、period 6,000 帧和 buffer 24,000 帧，并记录实机协商值。按 48 kHz 计算，一个 period 是 125 ms，整个 PCM 环形缓冲区容量是 500 ms。 [短录记录](M2_usb_capture.md) · [回放记录](M2_phone_playback.md)

## xrun 如何处理

- **采集 overrun**。应用来不及读取，ALSA 可用的缓冲空间耗尽。恢复后继续读取，文件或丢弃模式的帧计数只计入成功读到的帧。发生一次 overrun 时，应用无法从 `-EPIPE` 得知确切丢帧数。输出 WAV 的时长按实际写入帧计，故障前后的音频可能有断点。
- **播放 underrun**。应用来不及提交新数据，ALSA 缓冲区耗尽，播放时间线上会出现空隙。恢复后从尚未被 ALSA 接收的帧继续写，指针只按成功写入的帧数移动。
- 读写返回 `-EPIPE` 后调用 `snd_pcm_recover()`，恢复成功时重试当前读写位置。无帧进展时最多允许三次成功恢复，连续遇到第四次 xrun 时退出。一次成功的正帧数传输重置此预算。恢复次数单独计数，采集和播放均只推进实际成功的帧数。其它 I/O 错误、恢复失败和 `snd_pcm_drain()` 失败均通过非零退出码报告。

恢复后的录放沿用 PCM 原速。代码报告数据或播放时间线中断，录音把成功取得的帧按顺序直接拼接，播放时间线保留欠载造成的空隙。 [ALSA PCM 接口](https://www.alsa-project.org/alsa-doc/alsa-lib/group___p_c_m.html)

## 线程与内存

两个 CLI 分别在自己的进程中以单线程阻塞读写，各自持有 PCM 句柄、帧偏移和应用侧分块缓冲。并行长测让两个独立 PCM 流同时运行，每路由自己的进程及时处理。SPSC 队列留给采集和处理需要交换数据时使用。

引入独立采集生产者与处理消费者后，可用单生产者、单消费者有界队列。生产者填好槽位后，用 release 发布写索引。消费者用 acquire 读取写索引后再访问槽位。消费者读完后用 release 发布读索引，生产者用 acquire 观察该索引后才复用相应槽位。生产者和消费者各自负责更新自己的索引，队列满时按上层时序要求显式处理丢帧或背压。 [V2 开发方案](RK3576_sleep_voice_project_v2.md)

## CTest

在带 C++17、ALSA 开发库和 Python 3 的 Linux 环境构建，再运行测试。`BUILD_TESTING` 默认关闭，需要用下列命令显式启用。从包含 `audio/` 的目录执行。

```sh
cmake -S audio -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
```

CTest 使用可控的 PCM 测试端点和错误注入，核对恢复后帧数、数据顺序和错误处理。实机故障注入另用于核对板载驱动在真实 XRUN 状态下的恢复。

## 板端复现

先核对 USB 和 PHONE 节点，以及测试启动前是否有占用者。保持 PHONE 已插入并核对耳机路由。

```sh
lsusb -d 4c4a:4155
arecord -l
aplay -l
amixer -c rockchipes8388 sget Headphone
amixer -c rockchipes8388 sget Speaker
cat /proc/asound/Device/pcm0c/sub0/status
cat /proc/asound/rockchipes8388/pcm0p/sub0/status
```

在有 `build/` 的板端临时工作目录生成两份零值 WAV。一份用于短故障注入，另一份的播放时长超过 60 分钟。只写 WAV 头，然后扩展文件长度，支持稀疏文件的文件系统会将剩余区域读为零。两份文件均为 48 kHz、S16_LE、单声道。

```sh
python3 - <<'PY'
import struct

rate = 48_000
for path, seconds in [('xrun-silence.wav', 8), ('long-silence.wav', 3_665)]:
    data_size = seconds * rate * 2
    header = struct.pack(
        '<4sI4s4sIHHIIHH4sI', b'RIFF', 36 + data_size, b'WAVE',
        b'fmt ', 16, 1, 1, rate, rate * 2, 2, 16, b'data', data_size,
    )
    with open(path, 'xb') as output:
        output.write(header)
        output.truncate(len(header) + data_size)
PY
```

### 真实 xrun 故障注入

分别用以下两条命令启动采集和播放，一次只测试一个方向。播放使用零值 WAV，采集数据通过 `--discard` 丢弃。

```sh
./build/rk3576_record hw:CARD=Device,DEV=0 8 --discard
./build/rk3576_play plughw:CARD=rockchipes8388,DEV=0 xrun-silence.wav
```

将正在测试的命令放到后台并保存 `$!`。在相应的 `/proc/asound/.../status` 读到 `RUNNING` 后，向该 PID 发送 `SIGSTOP`，等待 2 秒，再发送 `SIGCONT`。暂停时间应长于协商后 buffer 的容量除以采样率。确认恢复日志记录一次 xrun 和一次成功恢复，CLI 达到目标帧数并正常退出。若中途终止测试，先恢复该 PID 的调度，再结束并等待进程退出。

### 连续录放长测

长测播放先启动，读到 PHONE 的 `RUNNING` 后启动 USB 采集。两个 CLI 分别重定向日志。

```sh
./build/rk3576_play plughw:CARD=rockchipes8388,DEV=0 long-silence.wav >play.log 2>&1 &
play_pid=$!
# 等到 /proc/asound/rockchipes8388/pcm0p/sub0/status 为 RUNNING 后启动采集
./build/rk3576_record hw:CARD=Device,DEV=0 3665 --discard >capture.log 2>&1 &
capture_pid=$!
```

用板端 `/proc/uptime` 和两个 PCM 状态分别记录首次同时 `RUNNING` 的时刻及运行经过的时间。每分钟抽查两路状态和协商参数，确认至少 3,600 秒后两路仍同时 `RUNNING`。分别等待 `play_pid` 和 `capture_pid`，核对退出码、各自超过 172,800,000 帧、xrun 与恢复计数，以及结束后 PCM 回到 `closed`。测试过程中播放的数据为零，采集内容只在处理缓冲中经过并丢弃。

## 2026-12-01 板端验证

在 Debian 12 ARM64 上用 G++ 12.2.0 和 libasound 1.2.8 原生构建。CTest 9/9 通过，覆盖 WAV 字节、丢弃模式、声道转换、畸形 WAV、短读短写、采集与播放恢复、恢复预算和失败退出。启用和关闭测试配置时生成的两个 CLI 二进制 SHA-256 分别一致。

真实故障注入分别暂停正在 `RUNNING` 的 CLI 1.5 秒，两路硬件 PCM 均可观测为 `XRUN`。恢复调度后，采集和播放各记录一个 `-EPIPE`、一次成功恢复，均完成 432,000 帧并正常退出。采集使用 `--discard`，播放使用零值 WAV。

| 链路 | xrun 时的应用帧偏移 | 恢复调用耗时 | 从检测到下次正帧数传输 |
|---|---:|---:|---:|
| iKF USB 采集 overrun | 0 | 198 µs | 128.990 ms |
| PHONE 播放 underrun | 24,128 | 413 µs | 0.644 ms |

恢复时间使用 CLI 的单调时钟，从应用收到 `-EPIPE` 开始计算。采集端报告一处不连续，丢帧数未知。证据见 `evidence/m2/2026-12-01/stability/ctest.txt` 和 `fault-board/`。

### 60 分钟连续录放结果

实测各路目标时长为 3,620 秒。先启动 PHONE 静音播放，再启动 iKF USB 采集并丢弃样本。以板端 `/proc/uptime` 的首尾状态观察保守计算，两路同时 `RUNNING` 的区间为 **3,600.02 秒**。共核对 121 次状态快照。两路 PID 和 PCM 启动时间戳始终一致，USB 播放始终为 `closed`。

| 链路 | 实际处理帧数 | xrun | 未恢复 xrun | 进程退出码 |
|---|---:|---:|---:|---:|
| iKF USB 采集 | 173,760,000 | 0 | 0 | 0 |
| PHONE 播放 | 173,760,000 | 0 | 0 | 0 |

两路实机均为 48 kHz、S16_LE、period 6,000 帧、buffer 24,000 帧，采集单声道、播放双声道。结束后各 PCM 流回到 `closed`，`Output 1` 前后均为 `27,27`（−4.5 dB）。长测使用采集丢弃和零值播放。语音可懂度见此前的 [三轮 PHONE 听验记录](M2_phone_playback.md)。

长测证据保存在本机 `evidence/m2/2026-12-01/stability/`。`soak-board/monitor.txt` 保存逐次状态和通过结果，`soak-board/capture.txt` 与 `soak-board/playback.txt` 保存 CLI 输出，`soak-verification.txt` 保存拉回后的独立复核。用于本次采证的 `bench.sh` 也保存在该目录。
