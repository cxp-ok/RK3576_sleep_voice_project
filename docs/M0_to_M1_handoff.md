# RK3576 项目 M0 到 M1 交接

**交接日期 2026-11-30。M0 已收尾，M1 尚未开始。** 已通过 USB 验证 Loader 入口，随后重新经 SSH 登录原有 Debian。新对话从 M1 板载音频验证开始。

本文件保留 M0 交接时的计划。M1 曾检查外接模拟麦克风和扬声器外放，最终验收的是 iKF USB 输入和板载 PHONE 输出。实机过程见 [M1 音频验证](M1_audio_validation.md)，新对话从 [M1 到 M2 交接](M1_to_M2_handoff.md) 继续。

## 板卡和环境

| 项目 | 已核对的信息 |
|---|---|
| 硬件 | 定昌 `DC-M576 V02 20250826` 载板、`DC-C576 V02` 核心板、Rockchip RK3576 |
| 系统 | Debian 12 Bookworm ARM64，内核 `6.1.118 #228`，约 7.73 GiB 可见 RAM。eMMC 用户区 58.24 GiB，根分区 `/dev/mmcblk3p9`，ext4 |
| 有线直连 | Windows `<HOST_IPV4>/24`，板卡 `eth1` 为 `<BOARD_IPV4>/24`，NetworkManager 已保存并验证重启后可用。登录 `ssh "<BOARD_SSH_USER>@<BOARD_IPV4>"`，板端主机名 `3576` |
| USB 恢复 | USB-A 转 Type-C 数据线接板卡 `USB1 (OTG)`。RKDevTool v3.25 实测显示 `LOADER`，Windows 同时识别 `VID_2207&PID_350E`。正常启动后 Windows 识别 `VID_2207&PID_0006` 的 ADB 接口，SSH 已实际登录 |
| 物理调试 | `DEBUG` 为 PH2.0 四针，原理图和运行配置指向 UART0，`ttyFIQ0`，`1500000` bps。用户有 USB-TTL、杜邦线、网线、16 GB TF 卡。普通杜邦线插不进 DEBUG，串口和 TF 卡实机测试待做 |
| NPU 和工具 | RKNPU `0.9.8`，板端已有 `librknnrt.so`。定昌 AI SDK 随包 RKNN Toolkit2 `2.3.2`、RKLLM `1.2.0`，随包 `librknnrt.so` 和板端文件的哈希不同。板端 GCC/G++ `12.2.0`、CMake `3.25.1`、Python `3.11.2`。NPU 模型运行与用户态 SDK 配套待实测 |

ED25519 主机指纹为 `<SSH_ED25519_FINGERPRINT>`。本次收尾登录返回 `3576`、`6.1.118`、`eth1 UP <BOARD_IPV4>/24` 和 `/dev/mmcblk3p9 ext4`。板端启动时间显示为 2024 年，跨机对照日志时用相对时间或先核对时钟。

## M1 的音频证据

- V02 载板原理图第 12 页将 `U20` 标为 `ES8388`，控制走 `I²C3`，七位地址 `0x10`，PCM 数据与时钟走 `SAI1`。第 13 页是功放路径。实体芯片丝印和 BOM 待核对。 [V02 载板原理图](<E:/RK3576 project/RK3576金手指核心板底板设计参考资料/RK3576金手指底板设计文件/DC-M576-V02-20250826原理图.pdf>)
- 实机 `/es8388-sound` 绑定 `rockchip,multicodecs-card`，`/i2c@2ac60000/es8388@10` 同时声明 `everest,es8388` 和 `everest,es8323`，I²C 设备 `3-0010` 绑定 `ES8323` 驱动。`arecord -l` 和 `aplay -l` 均枚举到 `rockchip-es8388` 卡 0、设备 0，另有 HDMI 声卡。实机录放样本待采集。
- [Linux Open SDK](<E:/RK3576 project/rk3576/rk3576-open/rk3576>) 包含 `kernel-6.1`、U-Boot、构建资料和 Linux x86_64 到 AArch64 的交叉工具链。对应源码入口是 `ztl-rk3576-cm-linux.dts` 及同名 `.dtsi`。实机运行设备树和 BSP 的 22 个选定字段中 21 项一致，差异是根节点 `model` 字符串。`#228` 的确切源码提交和构建配置待核对。 [CM576 板级 DTS](<E:/RK3576 project/rk3576/rk3576-open/rk3576/kernel-6.1/arch/arm64/boot/dts/rockchip/ztl-rk3576-cm-linux.dts>)

## 固件和备份

- 厂商 Debian 包已核对到 `RKFW` 封包、Debian 12、`6.1.118 #228`、CM576 DTB 和同一 GPT 分区布局。`uboot`、`boot`、`recovery` 三个包内成员与实机分区上对应长度的 SHA‑256 一致。Windows 双击会尝试按光盘映像挂载并报「已损坏」。该文件随后重新计算的 SHA‑256 与审计记录一致，RKDevTool v3.25 已能读取固件元数据。 [厂商 Debian 恢复镜像](<E:/RK3576 project/GB-RK3576-debian12-20260421-133402-xfce-v01-ALL-A-CM-CMOB-VGA.img>)
- 当前系统的在线备份包含 `mmcblk3.img.gz`、`mmcblk3boot0.img.gz`、`mmcblk3boot1.img.gz`、`manifest.json` 和 `SHA256SUMS.txt`。用户区原始长度为 `62537072640` 字节。已验证完整解压、长度、哈希和 GPT。采集时源盘处于挂载状态，备份一致性有这一限制。 [本机备份目录](<E:/RK3576-backups/CM576-Debian12-2026-11-30>)
- Loader 识别验收已经通过，随后从原有 eMMC 启动成功。Maskrom、具体进入 Loader 的操作路径和镜像写回后的启动待验证。保留厂商镜像和本机备份。刷写、擦除或替换 DTB 前由用户明确确认。

## 新对话的第一项工作

1. 先解释音频路径。录音经过 `MIC → Codec ADC → SAI1 → DMA → ALSA PCM`，播放经过 `ALSA PCM → DMA → SAI1 → Codec DAC → 耳机`。结合原理图讲清 I²C 控制、I²S 音频传输和 ASoC 的 CPU DAI、Codec、Machine 三层关系。
2. 重新确认板载声卡，再用现有 `arecord`、`aplay` 录一段短语音并经耳机回放。先核对麦克风、耳机与板卡接口，按当前枚举及 PCM 能力选择设备和参数。
3. 验收时保留录音 WAV、实际使用的命令和输出。能通过板载输入录到语音、通过板载耳机输出清楚听到原话，才算录放链路通过。遇到静音或报错，先核对混音器和运行日志，再结合原理图、运行设备树和 BSP 定位。
4. 有证据表明需要修改驱动或 DTS 时，再设计最小补丁，解释调用关系、线程安全和内存管理，并说明测试、验收、编译及回退方法。阶段结束总结实际问题和解决方法。开发按 M0 至 M8 推进，每次只做当前阶段。

```powershell
Test-NetConnection "<BOARD_IPV4>" -Port 22
ssh "<BOARD_SSH_USER>@<BOARD_IPV4>"
```

```sh
cat /proc/asound/cards
arecord -l
aplay -l
amixer -c 0 scontents
```

最后一条在重新确认板载模拟声卡仍是卡 0 后执行。`arecord -l` 和 `aplay -l` 只证明设备已枚举。录放结果、实际信号电平、SDK 兼容性都以对应证据为准。

## M0 复盘

- 有线 IPv4 一开始未持久化。通过 IPv6 SSH 找到 `eth1` 的 NetworkManager 配置，保存手动 IPv4 后，重启复验成功。
- USB 枚举有 ADB 与 Rockusb 两种实测结果。以 RKDevTool 状态栏确认 Loader，并用实际 SSH 登录确认已回到 Debian。
- Windows 挂载失败用文件头和哈希排查，确认同一份瑞芯微固件可由 RKDevTool 读取。
- 面试自测可以从三个问题开始。为什么网口链路亮了仍可能连不上 SSH？为什么 `compatible`、驱动名和声卡名会不同？为何在线镜像哈希正确仍需要考虑文件系统一致性？

完整证据和历史记录见 [M0 硬件审计](M0_hardware_audit.md)。项目约束见 [开发方案](RK3576_sleep_voice_project_v2.md)。只读检查可使用 [M0 审计脚本](../scripts/m0_board_audit.sh)。
