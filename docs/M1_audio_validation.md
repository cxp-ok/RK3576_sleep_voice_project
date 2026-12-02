# M1 音频链路与验证记录

2026-12-01 更新。**M1 所选的 iKF USB Audio 输入、板载 PHONE（J49）输出通过听验。** 用户从有线耳机听清同一段 USB 原话的增益试听版。J55、SPK 和蓝牙测试作为对照记录保留。

使用现有 Debian 12 / Linux 6.1.118 #228、定昌 DC-M576 V02 + DC-C576 V02。M1 使用 `arecord`、`aplay` 验证语音信号的收发，沿用现有设备树、内核和固件。完整产品的语音识别、回答生成和语音合成由后续阶段接入。

## 1. 当前录放路径与板载音频

当前录音路径为 `iKF 麦克风 → USB Audio → snd-usb-audio → ALSA → arecord → WAV`。

当前回放路径为 `WAV → aplay → 板载 ALSA PCM → DMA → SAI1_SDO0 → Codec DAC → LOUT1/ROUT1 → J49 PHONE → 耳机`。

板载模拟录音对照为 `J55 MIC → Codec ADC → SAI1_SDI0 → DMA → ALSA`。板载扬声器对照从 Codec `LOUT2/ROUT2` 经板载功放接至 J36 SPK。

I²C3 的 `0x10` 是 Codec 寄存器控制地址，音频样本不经 I²C 传输。SAI1 配成 I²S 传样本。SCLK/BCLK 是位时钟，LRCK 是帧/声道时钟，MCLK 是 Codec 主时钟。源码指定 MCLK 12.288 MHz、`mclk-fs=256`，与 48 kHz 的比例相符；当前未测量物理时钟。BCLK 还取决于声道槽数和槽宽，不能直接由 WAV 的 16 bit 位宽断定。

ASoC 分工：

| 部分 | 当前 BSP 对应 | 职责 |
|---|---|---|
| CPU DAI | `sound/soc/rockchip/rockchip_sai.c`，SAI1 | 配置 SoC 数字音频接口、数据格式和时钟 |
| Codec | `sound/soc/codecs/es8323.c` | I²C 寄存器、ADC/DAC、PGA、mixer、DAPM |
| Machine | `sound/soc/rockchip/rockchip_multicodecs.c` | 按板级 DTS 绑定 CPU/Codec DAI，处理路由、耳机和功放控制 |
| PCM/DMA | Rockchip DMAengine PCM 及 DMA 驱动 | 在控制器和内存环形缓冲之间搬运样本 |

参考：[Linux ASoC 总览](https://docs.kernel.org/sound/soc/overview.html)、[Machine 驱动](https://docs.kernel.org/sound/soc/machine.html)。

本机 BSP 根目录仍是 `E:\RK3576 project\rk3576\rk3576-open\rk3576\kernel-6.1`。板级入口为 `arch/arm64/boot/dts/rockchip/ztl-rk3576-cm-linux.dts` 及同名 `.dtsi`：后者第 11 行为声卡、第 469 行附近为 I²C3 Codec、第 633 行附近为 SAI1。此次仅阅读。

原理图 U20 标为 ES8388；运行设备树含 `everest,es8388` 和 `everest,es8323`，实机 I²C 设备绑定 ES8323 驱动。声卡名不能当作芯片丝印证据，实体型号仍待核对。

## 2. 接口确认

以下来自 V02 原理图 PDF 第 12 页 `10.Audio Port` 和位号图第 1 页；实物装配需现场核对。

按厂商 V02 位号图，将两个网口置于上侧时，音频区在其左侧。原位号图可在本机厂商资料中查阅。

| 位号 / 丝印 | 用途 | M1 用法 |
|---|---|---|
| J49 / PHONE | 耳机输出，LOUT1/ROUT1；图纸还引出耳麦输入 | 当前选定的耳机输出 |
| MIC1 / MIC | 图纸标 MIC-4020 板载麦克风；偏置后差分接到 LIN2/RIN2 | 用户实物照片确认未装配，不能作为本次录音源 |
| J55 / MIC | 独立单声道模拟麦克风输入，接带偏置的 MIC2 差分网络 | 模拟输入对照，当前录放留空 |
| J15 / MIC | 四针音频引出，含耳机左右、麦克风、地 | 工程接线参考 |
| J36 / SPK | 板载功放的双声道输出，图纸标为 2.0 mm 间距四针 | 扬声器对照。厂商建议两只 8 Ω、10 W 无源扬声器 |
| USB Host | 当前 iKF 枚举为 `4c4a:4155`，ALSA 卡 ID `Device` | 当前选定的麦克风输入 |

SPK 针序为 `1 R+`、`2 R−`、`3 L−`、`4 L+`。每只扬声器跨接同声道的两个端子。桥接功放的负端也由功放驱动，两声道的负端各自独立。按规格书的 1 脚标记确认线束方向。依据 [定昌 DC-M576 V02 产品页](https://enm.gzdcsmt.com/cn/sys-pd/328.html) 及其规格书第 12 页 §6.1.3。

注意：DTS 的 Main Mic/Headset Mic 名称与原理图输入引脚标法存在需要核对的对应关系。实际输入选择以运行 mixer 和接线为准。当前差分 Line 2 与 MIC1/J55 物理网络一致；不因端点名称直接修改 DTS。

## 3. 本次实际检查

SSH 服务可达，握手指纹与 M0 一致：`<SSH_ED25519_FINGERPRINT>`。核对后记录到 Windows known_hosts。现有本地密钥未获认证，未修改板端认证或网络配置。

改用现有厂商 `bin/adb.exe`，枚举一个已连接设备。经 `hostname`、内核、设备树型号和 eth1 的 IPv4/IPv6 地址核对为交接中的同一块 CM576。ADB 启动了本机 5037 端口的调试服务，未安装软件或修改板端服务。

实测结果：

- 卡 0，ID `rockchipes8388`，显示名 `rockchip-es8388`；卡 1 为 HDMI。
- 板载录放均为 device 0，链路 `dailink-multicodecs ES8323 HiFi-0`。测试显式指定板载卡，避免默认设备误选 HDMI。
- I²C `3-0010` 仍绑定 ES8323。录放子流初始均为 `closed`。
- 初始 Main Mic=on，Headset Mic=off，左右 PGA=DifferentialL/R，Differential Mux=Line 2，Capture Mute=off。ALC=Stereo，噪声门开启。
- 初始 Headphone=off、Speaker=on、hp switch=off；这只是未接好耳机时的读数，接入后需复查。Output 1=27/33（-4.5 dB），不视为适合直接佩戴试播的低音量。

原始输出本地保存：`evidence/m1/2026-11-30/initial-audio-audit.txt`。读取命令为 `hostname`、`uname -a`、`cat /proc/asound/cards`、`arecord -l`、`aplay -l`、`amixer -c 0 scontents`、驱动 readlink 和音频 dmesg 过滤。

参数探测实际执行：

```sh
arecord -D hw:CARD=rockchipes8388,DEV=0 --dump-hw-params -v \
  -t raw -f S16_LE -r 48000 -c 2 -d 1 /dev/null
aplay -D hw:CARD=rockchipes8388,DEV=0 --dump-hw-params -v \
  -t raw -f S16_LE -r 48000 -c 2 /dev/null
```

两条退出码均为 0，均协商到 48 kHz / S16_LE / 双声道、period 6000 frames（125 ms）、buffer 24000 frames（500 ms）。驱动报告 S16_LE/S24_LE、1–2 声道和采样率范围；**这不表示范围内任意组合都已通过实测**。1 秒采样已丢弃，播放源为空，尚无语音 WAV，也未输出可听测试声音。

原始探测输出：`evidence/m1/2026-11-30/pcm-capability-probe.txt`。没有在本次输出中观察到 xrun，但这不能代替持续录放验收。

## 4. 录放步骤与进度

1. 将 iKF 通过 USB 接到板卡，有线耳机接 PHONE（J49）。用 `arecord -l` 确认 USB 录音设备，确认设备 ID 和 USB ID，避免采到其他输入。复查 `Headphone=on`、`Speaker=off`。
2. 录音时先安静一秒，再对着 iKF 麦克风说一句短语。回放前检查板载 `Output 1` 音量，从低音量开始。如果临时改了耳机音量，记录原来的左右值，试后恢复。

```sh
session=$(mktemp -d /tmp/rk3576-m1.XXXXXX) || exit 1
arecord -D hw:CARD=Device,DEV=0 -v \
  -t wav -f S16_LE -r 48000 -c 1 -d 8 "$session/voice.wav" || exit 1
printf 'WAV=%s\n' "$session/voice.wav"
aplay -D plughw:CARD=rockchipes8388,DEV=0 -v "$session/voice.wav"
```

3. 保存 WAV、命令输出和退出码。验收以用户从 PHONE 有线耳机清楚听到原话为准。波形电平、静音和削波统计用于辅助排查。`plughw` 允许 ALSA 按需转换声道格式。
4. 如录音无声，检查 USB 枚举、选定的卡 ID 和 `Mic` 采集开关。如回放无声，检查耳机检测、`Output 1` 音量和 `aplay` 选定的板载卡。

这次原始 USB 录音偏轻。最后通过的试听使用原录音的 +20.97 dB 副本，将单声道复制到左右声道，PHONE 一次性设为 -9 dB，详情见第 17 节。原始 WAV 和板端原音量值均保留。

## 5. 验收与下一步

| 项目 | 状态 |
|---|---|
| 当前 Debian / 板型 / 声卡复查 | 通过，ADB 实测 |
| 48 kHz S16_LE 双声道参数协商及短时采集 | 通过；采集丢弃到 /dev/null |
| 左右耳机提示音播放与听验 | 通过（调试记录） |
| SPK 路由及自动功放使能 | 静音 PCM 探测通过，播放时 GPIO 开启，结束后关闭 |
| J55 语音录音 | iKF 麦克风在原耳机上能收音，直插 J55 的五轮 WAV 均未显示明显语音。其中一轮拔掉耳机，仅做输入采集 |
| iKF 蓝牙录音对照 | 配对、重连及 HFP 输入已验证。用户确认 CVSD 录音有声 |
| iKF USB Audio 录音 | `snd-usb-audio` 枚举与定向采集通过。用户确认录音有声，原始音量偏低 |
| 同一段语音经 USB 录制并由 PHONE 回放 | 听验通过。双声道试听版在 PHONE -9 dB 时，用户确认可听清 |
| SPK 扬声器清楚回放原话 | 对照项，待外接扬声器及现场听验 |

所选链路的录放听验已完成，见第 17 节。

检查脚本 `scripts/m1_audio_audit.sh` 已通过板端 `sh -n`，并经 ADB 传入 `sh -s -- rockchipes8388` 执行，退出码为 0。输出保存在本机 `evidence/m1/2026-11-30/script-audio-audit.txt`。脚本只读当前状态，不打开音频流、不改 mixer。

项目目录已初始化本地 Git（main），origin 配置为用户提供的 GitHub 地址；未提交、未推送、未核对远端内容。`.gitattributes` 固定 shell 脚本为 LF。录音和原始 evidence 默认忽略，后续同步时保留可公开的脱敏结论。

## 6. 耳机接入复查、提示音测试与外放说明

用户反馈耳机已接，麦克风未接。尚未确认这是仅未接外置麦克风，还是 MIC1 未装配，因此尚未开始语音采集。

ADB 复查发现 Headphone 从 off 变为 on、Speaker 从 on 变为 off；这是耳机插入后观察到的自动路由变化，本次未手动修改这两个控件。`hp switch` 仍为 off，不能只凭这个控件名称认定耳机输出关闭。

为先验证播放端，生成一个 3 秒的 48 kHz / S16_LE / 双声道 WAV：前后静音，0.5–1.2 秒左声道 440 Hz，1.8–2.5 秒右声道 660 Hz，幅度上限 0.2，带淡入淡出。文件为 `evidence/m1/2026-11-30/headphone-left-right.wav`。它是合成提示音，不是麦克风录音。

板端新建本次目录 `/tmp/rk3576-m1.eh6LKo`，将 WAV 复制进去。在该独立目录保存 `before.state`，读取 Output 1 原始值为 `27,27`，通过 `amixer -c rockchipes8388 sset 'Output 1' 10` 临时降为左右 -30 dB，再执行：

```sh
aplay -D hw:CARD=rockchipes8388,DEV=0 -v \
  /tmp/rk3576-m1.eh6LKo/headphone-left-right.wav
```

播放命令退出码为 0，协商参数为 48 kHz / S16_LE / 双声道，period 6000、buffer 24000。shell 的退出处理恢复了 Output 1 原始 `27,27`；随后再次读取已确认恢复为 -4.5 dB，播放流回到 closed。没有保存为系统默认 mixer 状态。原始脚本、命令输出、前后状态均保存在本机 evidence 目录。现场是否听见左右两声，待用户反馈；命令成功不能代替耳机听验。

原理图 PDF 第 13 页 `11.Audio-PA` 显示 `AUD_LINEOUT_L/R → U10（标注 TPA3110_CSC3110）→ 左右桥接输出 → 四针 SPK 接口`。扬声器规格和针序见第 2 节，最新 SPK 探测见第 9 节。

## 7. 实物照片确认 MIC1 未装配

用户提供音频区域近照。与 V02 位号图对照，12V 电源插座右下方、PHONE 插座左下方、白色四针音频插座左侧的圆形 MIC1 位置，仅见两个空焊孔与正极标记，没有麦克风器件，确认该位置未装配。此前“优先用 MIC1”的计划不适用于这块实物板。

后续录音需先确认可用输入硬件：J55 的匹配模拟麦克风，或核对带麦耳机的插头接点与 J49 耳麦输入是否匹配。仅接不带麦耳机不能提供语音输入。当前不采集无输入的样本来声称录音通过，也不因 MIC1 缺件改设备树。

照片还显示 PHONE 已插入，MIC 插孔未插外接线，画面内 SPK 接口未接扬声器线。耳机提示音的现场听验后续已完成，见第 8 节。

## 8. 耳机提示音现场听验通过

用户说明第一次测试时没有佩戴耳机，因此此前未听见不作为输出故障证据。本轮复查 Headphone=on、Speaker=off、Output 1=27/27，播放流 closed。

通知用户戴好耳机后，先将 Output 1 临时设为 `10,10`（-30 dB），等待 10 秒，再播放第 6 节相同 WAV 两轮，每轮间隔 1 秒。两次 `aplay` 均正常退出，shell 退出处理恢复原始 `27,27`（-4.5 dB）。运行脚本及日志为本机 `evidence/m1/2026-11-30/headphone-replay.sh` 和 `headphone-replay.txt`。

用户明确反馈“左右两边都听到了”。因此板载 Codec / SAI1 / ALSA 到 PHONE 的双声道播放链路通过本次提示音听验。此结果不替代麦克风语音录制和原话回放验收。

用户确认现有耳机的单个 3.5 mm 插头没有独立麦克风接点。本轮用该耳机听回放，录音等待接入 J55 的外接模拟麦克风。厂商列明 J55 为单声道模拟输入，具体插头触点接法仍待核对。用户计划 2026-12-01 找麦克风。 [定昌板卡规格](https://enm.gzdcsmt.com/cn/sys-pd/328.html)

## 9. 免戴耳机目标与 SPK 软件检查

用户明确希望人直接对外接麦克风说话，板卡从扬声器外放回复。当前手边仅有之前的耳机，实物录放验收需要匹配 J55 的外接模拟麦克风和 SPK 扬声器线束。

通过 ADB 复查现有 Debian，读到 `Headphone=off`、`Speaker=on`、`Differential Mux=Line 2`、`Output 2=27,27`。随后将 4 秒全零 PCM 送入 `aplay -D hw:CARD=rockchipes8388,DEV=0 -t raw -f S16_LE -r 48000 -c 2`。PCM 进入 `RUNNING`，功放使能 `spk switch` 从 off 变为 on，结束后回到 off。命令退出码为 0。该控件在 BSP 里读取功放使能 GPIO。这次探测验证了现有 Debian 会在播放时自动拉起功放使能，外放声学结果等待接扬声器后听验。

板端检查未手动设置 mixer。留存的命令和输出分别为本机 `evidence/m1/2026-11-30/speaker-enable-probe.sh` 和 `speaker-enable-probe.txt`。

## 10. 外接麦克风首次录放排查（2026-12-01）

用户报告麦克风和耳机已接。通过 USB ADB 定向连接 CM576，复查内核 `6.1.118`、板载卡 `rockchipes8388`、Headphone=on、Speaker=off、Main Mic=on、Headset Mic=off、左右 PGA 为差分输入、Differential Mux=Line 2、Capture Mute=off。用户确认听到录音开始前的耳机提示音，并报告第一轮录音回放无声。

三轮均通过 `arecord` 在板载卡采集 8 秒，格式为 48 kHz、S16_LE、双声道，每声道 384000 帧。`arecord` 和 `aplay` 均正常结束。回放时 Output 1 临时设为 -30 dB。每轮单独改变一个录音设置，录放结束恢复原值。

| 采集条件 | 第 1 秒后左/右半秒 RMS（约 dBFS） | 观察 |
|---|---|---|
| 默认设置 | -76 / -87 | 起始有短瞬态，随后电平近乎恒定 |
| 仅关闭 `ALC Capture NG Switch` | -53 / -66 | 底噪升高，未观察到明显的语音起伏 |
| 仅打开 `Headset Mic Switch` | -76 / -87 | 录制时 PCM 为 RUNNING，DAPM 中 LINPUT2、RINPUT2 和左右 ADC 均 On，仍未观察到明显的语音起伏 |

已复查噪声门恢复 on、Headset Mic 恢复 off、Output 1 恢复左右 `27,27`，录放流均 closed。WAV、复现脚本、控制状态、录放输出及波形统计保存在本机 `evidence/m1/2026-12-01/`。

本轮确认耳机输出和数字采集可运行。麦克风的接口照片和后续接线分析见第 11 节。测试沿用原 DTS 和启动配置。

## 11. iKF 外接麦克风与 J55 接线核对（2026-12-01）

用户提供的照片确认白色 iKF 鹅颈麦克风接入右侧 J55 `MIC`，黑色耳机接入左侧 J49 `PHONE`。麦克风插头可见两道绝缘圈，对应三段 TRS。照片可确认插头形状和连接位置，麦克风的供电与信号触点需通过型号资料或实测确认。iKF King 的说明书把随附麦克风用于耳机本体的麦克风插孔，未公布触点定义。现有照片无法锁定 iKF 的具体型号。 [iKF King 原厂说明书](https://m.media-amazon.com/images/I/D15FVfZUpVL.pdf)

DC-M576 V02 原理图 PDF 第 12 页中，J55 的 4 脚接 `MIC_INP`，经 R447、R448 由 3.3 V 供偏置，5 脚接 `MIC2N`，2、3 脚接地。同页相同符号的 J49 把 5 脚接左声道、4 脚接右声道，据此推断 J55 的尖端为 `MIC2N`，中环为带偏置的 `MIC_INP`。这个触点对应还未用实物通断或电压测量验证。定昌规格书将独立麦克风口列为单声道模拟输入。 [定昌板卡规格](https://enm.gzdcsmt.com/cn/sys-pd/328.html)

用户确认同一支 iKF 麦克风插回原耳机可以收音。对照第 10 节，已确认该麦克风在原装组合上可用，直插 J55 仍未录到语音。现有证据无法区分插头触点或偏置不匹配与板端模拟输入异常。查阅板厂 V02 规格书和产品页，能确认 J55 为单声道模拟输入，未找到明确的配件型号或外接插头接法。

已知兼容的麦克风可以作为 J55 正向对照。接线与插头近照保存在本机 `evidence/m1/2026-12-01/`。用户目前手边没有这样的麦克风，因此继续用现有 iKF 做组合测试，见第 12 节。

## 12. 使用现有 iKF 补做组合测试（2026-12-01）

用户确认 iKF 重新插入 J55，耳机接 J49。临时同时打开 `Headset Mic Switch` 和关闭 `ALC Capture NG Switch`。Line 2 差分输入保持原设置，采集 8 秒 48 kHz / S16_LE / 双声道音频，随后用耳机低音量回放。

录音期间 PCM 为 RUNNING，DAPM 中 LINPUT2、RINPUT2 和左右 ADC 均 On。录放命令正常结束，试后恢复噪声门 on、Headset Mic off、耳机音量 `27,27`。排除开头短瞬态后，左右声道半秒 RMS 约为 -53 / -66 dBFS，仍无明显语音起伏。证据为本机 `voice-combined.wav`、`combined-capture.txt` 和 `wav-analysis-combined.txt`。

用户手边也没有已知可通话的 CTIA 四段有线耳麦。该耳麦可通过 J49 和 Line 1 验证同一块 Codec 的另一条录音输入，J55 仍需单独验证。当前组合测试未定位触点、偏置和板端输入中的具体故障点。后续可借用万用表及对应分线测试插头，比较 J55 与原 iKF 耳机麦克风口的偏置位置，或借用已知兼容 J55 的模拟麦克风做正向对照。

## 13. 拔掉耳机后仅测试 J55 输入（2026-12-01）

按用户要求拔掉 J49 耳机后，仅通过 `arecord` 从 `hw:CARD=rockchipes8388,DEV=0` 录音。复查 `Headphone=off`、`Differential Mux=Line 2`，沿用第 12 节的临时输入组合。录制期间 PCM 为 RUNNING，左右 ADC 均 On，播放流为 closed。`arecord` 正常退出，生成 12 秒 48 kHz / S16_LE / 双声道 WAV，共 576000 帧。试后恢复 Headset Mic 和噪声门的原值。

起始瞬态过后，左右声道半秒 RMS 分别稳定在约 -53 / -47 dBFS，未见可对应说话或轻敲的明显波形变化。右声道底噪高于上轮接耳机测试，仍无法验证语音输入。WAV、采集日志和电平统计保存在本机 `evidence/m1/2026-12-01/`，文件名以 `input-only-no-headphones` 开头。

## 14. iKF King Pro⁺ 蓝牙输入对照（2026-12-01）

用户要求尝试用原装 iKF 耳机走蓝牙。板端 BlueZ 已开启，`<BOARD_SSH_USER>` 会话运行 PipeWire 0.3.65 和 WirePlumber 0.4.13。搜索时识别到耳机的 APP 广播和独立的音频设备，完成对音频设备的配对。按用户要求断开后重连，确认 Paired、Connected 和 ServicesResolved，耳机提供 Handsfree 服务。

音乐模式 A2DP 只出现耳机输出。用 `wpctl` 切换 HFP 后出现 iKF 的 Audio/Source。两轮都用 `pw-record` 明确指定 iKF 的蓝牙输入节点。采集中用 `pw-link -l` 确认该节点直接连到录音流，两轮均未播放声音。

| HFP 通话编码 | WAV | 实测结果 |
|---|---|---|
| mSBC | 16 kHz、单声道、S16_LE，11.198 秒 | 179171 个采样全为零 |
| CVSD | 8 kHz、单声道、S16_LE，11.773 秒 | 94180 个采样中有 24812 个非零。约 7 秒后出现数段明显信号，峰值 -22.84 dBFS。采集期间 HCI 接收 3160 个 SCO 包 |

用户确认 CVSD 录音有声音，蓝牙输入有声听验通过。短句是否听清、声音来自可拆麦还是耳机内置麦，仍待确认。最后复查耳机保持连接，通话编码保留 CVSD，系统默认录音源仍为板载声卡。J55 保留待验收状态。日志和 WAV 保存在本机 `evidence/m1/2026-12-01/` 的 `ikf-bluetooth-*` 文件中。

## 15. iKF USB Audio 输入（2026-12-01）

用户将 iKF 耳机用 USB 接到 RK3576。板端枚举到 `4c4a:4155` 的 USB Composite Device，ALSA 卡号为 2、卡 ID 为 `Device`、设备号为 0。sysfs 确认绑定 `snd-usb-audio`。`/proc/asound/card2/stream0` 显示 USB IN endpoint `0x83` 支持 48 kHz、S16_LE、单声道。`Mic` 采集开关为 on。

采集时核对 USB ID，显式指定 `arecord -D hw:CARD=Device,DEV=0 -t wav -f S16_LE -r 48000 -c 1 -d 16`。USB 采集为 RUNNING，命令退出码为 0，得到 16 秒 WAV，共 768000 帧。USB 和板载播放流在采集期间均为 closed，本轮无回放。

录音的安静段约 -83 dBFS RMS，多段活动音频约 -44 至 -50 dBFS RMS，峰值 -26.97 dBFS，未见数字削波。用户确认录音有声音，且音量偏低。复查 USB 麦克风的硬件采集滑块已在最大值 `147/147`，采集开关为 on。

从原始 WAV 另存 `ikf-usb-voice-louder.wav`，统一增益 +20.97 dB，峰值 -6.00 dBFS。复读确认格式、16 秒时长和帧数与原文件相同，采样未削波。WAV、采集脚本和统计保存在本机 `evidence/m1/2026-12-01/` 的 `ikf-usb-*` 文件。板载 SPK 外放仍待接扬声器测试。

## 16. 选定 USB 输入和 PHONE 输出（2026-12-01）

用户选定 iKF USB 输入和板载 PHONE（J49）输出。复查时，iKF 的 USB 卡 ID `Device` 在 `aplay -l` 中也有播放设备。USB OUT endpoint `0x03` 支持 48 kHz / S16_LE / 双声道。这里只读取了播放端点能力，USB 输出尚未听验。

板载混音器本次显示 `Headphone=off`、`Speaker=on`。后续接好 PHONE 并完成听验，见第 17 节。

## 17. iKF USB 输入到 PHONE 回放听验通过（2026-12-01）

用户接入 J49 有线耳机。实机检测 `Headphone=on`、`Speaker=off`。通过 `aplay -D plughw:CARD=rockchipes8388,DEV=0` 播放第 15 节的 USB 增益试听版。两轮单声道播放时，板载 PCM 为 RUNNING，USB 播放为 closed。Output 1 临时设为 -24 dB 时，用户反馈有声但偏小。设为 -15 dB 时，用户反馈听不清。

第三轮先播放本地合成的参考短句，再播放同一份 USB 试听录音。两段峰值均为 -6 dBFS，各自复制到左右声道，整段为 48 kHz / S16_LE / 双声道。Output 1 临时设为 -9 dB。再次确认板载双声道 PCM 为 RUNNING、USB 播放为 closed，`aplay` 退出码为 0。用户确认两段现在都可以听清。声道和耳机音量同时变化，听验通过的结论对应这组设置。

试听结束后 Output 1 恢复原值 `27,27`（-4.5 dB）。本机证据为 `evidence/m1/2026-12-01/` 下的 `ikf-usb-voice.wav`、`ikf-usb-voice-louder.wav`、`usb-to-phone-speech-comparison.wav` 和 `usb-to-phone-*.txt`。本节验收的是现有 Debian 上的 USB 录制和板载 PHONE 回放链路。
