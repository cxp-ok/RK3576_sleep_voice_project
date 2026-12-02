# M0 环境与硬件审计

审计日期：2026-11-25（Asia/Shanghai）。

当前阶段仅 M0。已核对规格书、实物照片和与载板丝印对应的 `DC-M576 V02 20250826` 原理图。已通过网线直连及 SSH 登录板卡并完成板端只读环境采集，`eth1` 的静态 IPv4 已按用户要求保存。已取得烧录工具和驱动包。实机运行设备树的关键接线配置与 Open SDK 的 CM576 源码吻合，见第 17 节。已取得适配的厂商 Debian 12 整包（第 20 节），并完成实机 eMMC 在线备份及文件校验（第 21 节）。恢复操作未在实机验证，`#228` 的确切源码提交与构建配置尚未独立核定。

## 1. 资料与型号

| 本地资料 | SHA-256 | 资料识别结果 |
|---|---|---|
| `3774276487DC-C576-V01规格说明书2026-10-8.pdf` | `99603EA6965093B425E8634C4140F47A4EE9A623655E8C1D27530082B91A370B` | DC-C576-V01 核心板；第 3 页说明 RK3576，第 4 页为外观图及 MXM3.0 接口 |
| `3774284414DC-M576-V02规格说明书2025-7-12.pdf` | `1F6913D3B58BF0C34B3479D4299B9DE9AF6C4B605B05175496763919ED03FA17` | DC-M576-V02 主板；第 6 页接口图展示带 DC-C576 核心板的主板组合 |

以上页码均为 PDF 自第一页起的页码。实物照片确认是完整主板组合，版本见第 7 节。订购配置及运行状态仍待核验。

## 2. 与无显示器开发有关的证据

| 项目 | 规格书证据 | 当前结论及限制 |
|---|---|---|
| 网络 | M576 第 6、7、18 页：网口 0/1，两个 RJ45，10/100/1000M | 网线直连 1 Gbps，板端 `eth1` IPv6 链路本地 SSH 已登录，见第 10 节 |
| 调试口 | M576 第 13 页 §6.1.13：1=VCC（+3.3V 输出），2=TX0，3=RX0，4=GND；第 14 页称默认系统调试口 | 实机 Linux 返回 `ttyFIQ0`、UART0、`1500000` bps，和源码配置一致。实际接线、电平与启动日志尚未验证 |
| 调试信号电压域 | C576-V01 第 8 页：P64 UART0_RX_M0_DEBUG、P65 UART0_TX_M0_DEBUG，电压域为 3.3V | 实物核心板为 V02，V01 电压域仅供对照。M576 调试口的 3.3V 电源脚不能单独证明 TX0/RX0 的逻辑电平 |
| HDMI | M576 第 7、18 页明确 HDMI OUT | 为板卡输出，不能由此推断笔记本有 HDMI 输入；需要物理画面时另评估采集卡 |
| USB Type-C | M576 第 7、18 页：USB OTG，用于调试、升级，可切换 Host | 不证明有视频输入、USB 网络或已启用 ADB；当前不通过它刷写 |
| 供电 | M576 第 4 页：12V 典型值，电流最小 3A、典型 5A；第 11 页给出电源输入接口 | 使用已核对的板厂配套电源；不能因为有 Type-C 就用笔记本 USB 给主板供电 |

连接设计：优先让主板接路由器 LAN，笔记本通过同一路由器的 Wi-Fi 或 LAN 访问主板。SSH 传输命令和输出，不传输完整桌面；串口用于启动日志及故障定位，也不是图形显示。

串口接线原则：确认实物接口后断电接线，适配器 RX 接板卡 TX0，适配器 TX 接板卡 RX0，GND 共地；板卡 VCC 输出不连接适配器电源线。第一脚位置须依据实物标记与规格书核对，不能按照片左右位置猜测。规格书接口章节未给出调试波特率，暂不填写固定值。

## 3. 兼容矩阵（资料声明与实机验证分开）

| 项目 | 资料声明 | 实机状态 / 所缺证据 |
|---|---|---|
| SoC | 两份规格书均描述 RK3576 | 设备树 `model=ztl, rk3576 CM576`，`compatible=rockchip,rk3576-evb1-v10`、`rockchip,rk3576` |
| RAM / eMMC | M576 第 7 页列出 4/8/16GB 与 16/32/64/128G 选项 | Linux `MemTotal` 8105640 kB（约 7.73 GiB），eMMC `mmcblk3` 58.2 GiB，可见容量符合 8 GB / 64 GB 档，订购 SKU 仍待核对 |
| OS / BSP | M576 第 8 页列出 Android 14 / Debian 12 | 实机 Debian 12 bookworm，内核 `6.1.118 #228`、`aarch64`、glibc 2.36。已在 Open SDK 找到同内核版本和 CM576 设备树候选，尚未确认是当前固件的完整源码，见第 16 节 |
| 音频 | V02 载板原理图第 12–13 页给出 ES8388、SAI1、I²C3、模拟麦克风、耳机和功放路径 | `rockchip-es8388` 和 `rockchip-hdmi` 枚举成功；I²C `3-0010` 绑定 `ES8323`。实体芯片型号与实际录放待核对，见第 10、14 节 |
| NPU | M576 第 7 页列出 NPU 能力 | 板端 RKNPU `0.9.8`，已有 `librknnrt.so`。厂商包内有 RKNN Toolkit2 `2.3.2` 和 RKLLM `1.2.0`，板端兼容性待核验，见第 13 节 |
| 数据接口 | 项目方案要求真实授权床垫数据 | 未取得接口契约、脱敏样本与授权证据 |
| 备份 / 恢复 | 厂商整包已匹配，实机在线备份已校验，未执行恢复 | eMMC 用户区及两个硬件启动区已存档。备份基于运行中源盘，见第 20、21 节 |

资料待澄清项：M576 第 7 页的 HDMI 4K×2K@120Hz 与第 18 页的最大 8K 输出描述不一致；第 4 页电流最小 3A、典型 5A 与第 8 页建议 2–5A 描述也不同，需结合外设及板厂说明确认。第 7 页 LPDDR4x 的“64bit”口径暂不采信为已核定硬件参数。当前不以这些描述作为实测指标。

## 4. 只读检查方法与验收

板端命令的实际采集结果见第 10 节。先确认地址、账号与连接，再用本机 SSH 客户端登录。

Windows PowerShell 检查已有客户端：

```powershell
Get-Command ssh -ErrorAction SilentlyContinue
```

登录后的板端只读命令：

```sh
uname -a
cat /etc/os-release
cat /proc/device-tree/model
tr '\000' '\n' < /proc/device-tree/compatible
cat /proc/meminfo
df -h
ip -br addr
cat /proc/asound/cards
command -v arecord
command -v aplay
```

已有 ALSA 工具时再执行 `arecord -l`、`aplay -l`，仅枚举设备。工具缺失、文件不存在或权限拒绝均保留原始报错，不安装软件补齐，不把报错等同硬件缺失。

调试 SSH 可用 `ssh -v 用户名@已确认的板卡IP`（需替换中文占位符）；首次连接先核对主机身份。若连接失败，依次核对电源、网线链路、路由器租约和板端 SSH 服务，必要时从串口获取启动日志。禁止通过重刷固件作为首个排障动作。

验收：

- 资料识别：已完成，两份 PDF 可读取并附哈希及页码。
- 无显示器方案：已通过网线 IPv6 SSH 登录，串口启动日志待验证。
- 硬件与环境：已记录实物版本、RAM/存储、系统/内核、声卡枚举、NPU 驱动及部分工具版本。实体 Codec、匹配 BSP、交叉工具链和 SDK 配套关系待核对。
- M0 已取得载板原理图、对照板级 DTS 的关键字段、核验厂商恢复镜像并完成在线备份。已验证 Loader 恢复入口，以及退出后从原有 eMMC 启动并通过静态 IPv4 登录 Debian。Maskrom、镜像写回后启动及 `#228` 的确切源码提交和构建配置待核对。M1 留到新对话开始。

## 5. 本次问题与学习记录

- 两份规格书对应核心板与完整主板，不能当成两款等价的开发板；通过核心板外观及主板接口图确认资料关系。
- 首次 Python 文本提取遇到 Windows 默认编码错误；改用现有 Python 的 `-X utf8` 参数成功读取，无需修改系统编码。
- PDF 文本不足以确认接口位置；用现有 pypdfium2 渲染并查看第 6、13 页及核心板第 4 页。临时预览位于 `tmp/pdfs/`。
- 线程与内存：本次没有新增业务代码或并发模块；渲染过程串行运行，图像、位图、页面及文档在使用后显式关闭。后续音频线程、队列和 RAII 留到对应阶段讲解。

面试自测：核心板与载板有什么区别？SSH 与串口在启动排障中的能力有何不同？为什么不能将 TTL、RS232、RS485 直接互连？为什么厂商支持 Debian 不等于实机已安装 Debian？为什么 NPU 硬件参数不能证明 RKLLM 软件兼容？

## 6. 本机连接条件复核（2026-11-26）

本次只读枚举结果：Windows OpenSSH 客户端存在，路径为 `C:\Windows\System32\OpenSSH\ssh.exe`；现有 Python 可导入 pyserial。Wi-Fi 接口 WLAN 为 Up；Realtek PCIe GbE 有线接口为 Disconnected，链路速率为 0 bps。COM3、COM4、COM5、COM6 均报告为蓝牙标准串口，尚未枚举到 USB-TTL。上述结果不证明板卡是否已上电或能启动。

M576 第 6 页接口图注明“未标注插座间距均为 PH2.0mm”，调试口为四针插座。普通 2.54mm 杜邦线未必能直接匹配；接线前核对是否已有匹配的 PH2.0 4P 尾线及第一脚方向，不强插。

首次连接的最小硬件条件：完整主板及正确的配套电源、可匹配的调试口线材、确认 TX/RX 逻辑为 3.3V 的 USB-TTL，以及主机到适配器所需 USB 连接线（若适配器非直插型）。已有网线和本机有线网口可用于后续 SSH。显示器、HDMI 采集卡及新 Codec 不属于此次 M0 登录的必要采购。

连接推进顺序：先只把 USB-TTL 接入电脑并枚举型号/端口；确认电平、调试口方向及波特率后，板卡断电接 GND/TX/RX，再使用配套电源上电读取日志；登录成功后读取已有网络配置，再判断 SSH 是否可用。不得把网络直连等同于已经获得可用 IP，不自动开启共享、改 IP 或安装 SSH 服务。

## 7. 实物照片核对（2026-11-27）

- 载板丝印为 `DC-M576 V02`，核心板丝印为 `DC-C576 V02`。现有核心板 PDF 为 V01；需要 V02 对应资料核对核心板引脚、电压域及音频信号。
- 以实物照片方向为准，板卡底边的 `DEBUG` 白色四针插座在第二个 `232/TTL` 插座与第一个 `USB` 插座之间。M576 规格书第 13 页列出 `1=VCC`、`2=TX0`、`3=RX0`、`4=GND`，照片无法可靠确认第一脚方向。
- USB-TTL 照片可辨认 USB-A 公头和 `VCC`、`GND`、`TXD`、`RXD`、`P30` 标识，另有 `5V / VCC / 3V3` 标识。芯片型号及跳帽是否切换 TXD/RXD 电平待模块资料或测量确认。VCC 与 P30 不参与本项目调试接线。
- 本机只读枚举仍仅见蓝牙 COM3–COM6，未见 USB-TTL 串口。未打开串口、发送指令或读取启动日志。

## 8. 网线直连验证

- 板卡与笔记本直连时，Windows 有线接口索引 `9`，链路 `Up`、协商速率 `1 Gbps`。`<HOST_IPV4>/24` 是笔记本的有线 IPv4，用户已确认 `<OTHER_IPV4>` 不是板卡地址。
- 通过有线接口的 IPv6 邻居表发现 `<BOARD_IPV6_LINK_LOCAL>%9`。对该地址单播 Ping 收到 2/2 应答，TCP 22 连接成功，服务端返回 `SSH-2.0-OpenSSH_9.2p1 Debian-2+deb12u3`。末尾 `%9` 指定当前笔记本上的有线接口；SSH 横幅只记录服务版本，板端系统版本仍以登录后读取为准。
- 尚未认证登录，板端 IPv4、系统及硬件运行信息待用板端 `ip -br addr`、`cat /etc/os-release` 等命令核实。未更改网络配置。

## 9. 登录复查和只读脚本

- 用户补充的厂商通用教程截图将 `<BOARD_SSH_USER>` 列为普通账号，截图示范为 RK3588。该账号在本机型的当前固件上待验证。
- 复查时有线链路仍为 `Up`、`1 Gbps`，原 IPv6 邻居变为 `Unreachable`。直接 Ping 无回应，TCP 22 和 OpenSSH 连接均超时。连接未到认证阶段，未发送密码。Windows 同期仍枚举到 `rk3xxx` USB 设备，这不足以判断板端具体运行模式或网络状态。
- 本机只读清单：Windows 11 家庭版 64 位（构建 26300）、i7-13650HX、23.7 GiB RAM、RTX 4060 Laptop GPU。Git 2.51.0.windows.1、OpenSSH for Windows 9.5p2、Python 3.11.9，以及 STM32CubeCLT 附带的 CMake 已存在。Windows PATH 未见 `aarch64-linux-gnu-gcc`，板厂 Linux 工具链与 sysroot 尚未验证。
- 已添加 `scripts/m0_board_audit.sh`，通过本机 Git Bash `bash -n scripts/m0_board_audit.sh`，退出码为 0。脚本仅以串行方式调用现有命令及读取系统文件，所有结果输出到终端。`probe` 使用带引号的 `"$@"` 原样传递参数，`dt_property` 将设备树属性的 NUL 分隔符转换为换行。命令缺失、检查失败或权限不足会保留对应输出。脚本无并发线程，进程退出时由系统释放资源。板端执行及脚本输出验收尚未进行。
- 可在可达且身份已核对的 SSH 会话上运行。采集结果应包含可与实物核对的设备树型号、系统/内核、网络地址、存储及声卡枚举。实际执行结果见第 10 节。

## 10. 重插网线后的板端实测

- 重插后原 IPv6 地址的 TCP 22 恢复可达，用普通用户 `<BOARD_SSH_USER>` 成功完成两次 SSH 认证。首次在物理直连链路接受所见 ED25519 主机密钥，第二次按同一指纹 `<SSH_ED25519_FINGERPRINT>` 核对。主机密钥文件仅用于当次连接，随后清除。
- `eth1` 为 `UP`，IPv6 链路本地地址 `<BOARD_IPV6_LINK_LOCAL>/64`。`ip -br -4 addr` 只列出 `lo` 的 `127.0.0.1/8`，当时没有可用于网线 SSH 的 IPv4。Windows 登录使用 `ssh -l "<BOARD_SSH_USER>" "<BOARD_IPV6_LINK_LOCAL>%9"`。
- `scripts/m0_board_audit.sh` 通过 SSH 送入板端 `sh`，未在板上保存脚本。退出码为 0，已获得设备树、网络、ALSA、NPU 和工具信息。板端 GCC/G++ 12.2.0、CMake 3.25.1、Python 3.11.2；`dtc` 未出现在当前 PATH。板端 `aarch64-linux-gnu-gcc` 命令存在，不能据此确认 Windows/x86 开发工具链可用。
- `lsblk` 看到 `mmcblk3` 为 58.2 GiB，sysfs 类型 `MMC`，另有 `boot0/boot1`，根文件系统 `/dev/mmcblk3p9`。没有读取块设备或创建镜像。`/sys/class/tty/console/active` 和内核启动参数都指向 `ttyFIQ0`，未确认物理调试口波特率和启动日志。
- `cat /sys/module/rknpu/version` 返回 `0.9.8`，内核日志同时记录驱动初始化和 `can't request region for resource`，保留为待分析现象。`/lib/librknnrt.so` 解析为 `/usr/lib/librknnrt.so`，SHA-256 为 `3f465203344bf5a89f674dae7491b9092340b289bd4e781e78304ac2e123718b`。缓存及从 `/usr/lib`、`/usr/local/lib`、`/opt`、`/oem` 最多四层的检索未发现 RKLLM 库或头文件，`/oem/lost+found` 不可读。未覆盖其他安装目录，未运行 NPU 模型。计划中 v1.3.1 仍是候选版本，现有板端兼容组合待核验。[Rockchip RKLLM 发布记录](https://github.com/airockchip/rknn-llm/releases/tag/release-v1.3.1)

| 音频连接 | 实机与规格书证据 | 待核对 |
|---|---|---|
| Codec 控制 | 运行设备树 `/i2c@2ac60000/es8388@10` 为 `okay`，compatible 同时有 `everest,es8388`、`everest,es8323`。Linux I²C `3-0010` 绑定 `ES8323` | 芯片实物丝印、控制总线布线与原理图 |
| 数字 PCM | `/es8388-sound` 为 `rockchip,multicodecs-card`，卡名 `rockchip-es8388`。`arecord -l` 和 `aplay -l` 枚举卡 0、设备 0，DAI 链路标签含 `ES8323 HiFi` | SAI 控制器、引脚、数据/时钟方向和时钟主从 |
| 模拟录放 | 主板规格书第 7、11、12 页有模拟麦克风、耳机和功放接口 | 真实 DAPM 路由、麦克风供电、播放负载及实际录放 |

本次问题记录：原 IPv6 地址在物理链路仍 `Up` 时一度无法解析邻居，重插网线后恢复。仅凭本次现象不能确定掉线根因。学习自测：为什么有链路速率仍可能连不上 SSH？`%9` 如何区分多个有线/无线接口？设备树 `compatible`、驱动名、声卡显示名为什么可以不同？

## 11. 临时有线 IPv4

根据用户要求，在板卡 `eth1` 的当前 NetworkManager 连接上临时设置 `<BOARD_IPV4>/24`，与笔记本 `<HOST_IPV4>/24` 同网段。直接用 `ip address add` 添加时，地址随后从接口消失。`nmcli` 显示 `eth1` 由 NetworkManager 管理，原连接正在获取 IP，保存的 IPv4 模式为 `auto`。

经已核对指纹的 IPv6 SSH 会话执行：

```sh
sudo nmcli device modify eth1 ipv4.method manual ipv4.addresses '<BOARD_IPV4>/24' ipv4.never-default yes
```

修改后 IPv6 仍可用。Windows 对新 IPv4 的两次 Ping 均收到应答，ARP 对应 MAC 与原 IPv6 邻居一致，使用 `ssh "<BOARD_SSH_USER>@<BOARD_IPV4>"` 成功登录，主机名为 `3576`，ED25519 指纹与原连接一致。IPv4 SSH 会话再次确认 `eth1` 地址为 `<BOARD_IPV4>/24`，保存的连接配置仍为 `ipv4.method=auto`。本次地址只对当前连接有效，重启或重新激活连接后需重新设置。[NetworkManager 命令参考](https://networkmanager.pages.freedesktop.org/NetworkManager/NetworkManager/nmcli.html)

## 12. 保存有线静态 IPv4

用户要求将第 11 节的临时地址保存。已确认活动配置 UUID `<ETH1_CONNECTION_UUID>` 绑定 `eth1`，自动连接开启。将此配置的 IPv4 改为 `manual`、地址 `<BOARD_IPV4>/24`、`never-default=yes`，保留空网关和 `ipv6.method=auto`。已检查 `/etc/NetworkManager/system-connections/` 中的实际配置文件包含对应的 IPv4 值。

保存后，从 Windows 重新使用 `ssh "<BOARD_SSH_USER>@<BOARD_IPV4>"` 登录。核对 ED25519 指纹、用户 `<BOARD_SSH_USER>`、主机名 `3576` 和接口地址均匹配。未重启板卡或重激活网口，重启后自动连接待下次正常开机验证。此配置用于笔记本 `<HOST_IPV4>/24` 与板卡 `eth1` 直连。

## 13. 定昌 AI SDK 与实机对照

已检查 `ZTL_Base_AI_SDK_20250418_1628` 的本地文件清单。随包 RKNN Toolkit2 为 `2.3.2`，RKLLM 为 `1.2.0`。包内 Linux/aarch64 的几份 `librknnrt.so` SHA-256 均与第 10 节的实机文件不同，不能用驱动版本相同来推断用户态库可以直接替换。`rknpu_driver_0.9.8_20241009.tar.bz2` 的条目位于 `drivers/` 下，仅查看目录，没有解包或安装。

SDK 文件清单及驱动压缩包条目中未找到 V02 对应的板级 DTS/DTB 或 Debian 恢复镜像，也未找到匹配的原理图。M0 下一项是取得确认能对应 `DC-M576 V02 + DC-C576 V02`、当前 `Debian 12 / 6.1.118 #228` 的固件、内核与板级设备树资料，并核对厂商支持的备份范围及恢复流程。现有 SDK 文件留作后续阶段参考。

## 14. 新增载板设计与烧录资料（2026-11-30）

- `RK3576金手指核心板底板设计参考资料` 包含 `DC-M576-V02-20250826` 的 21 页原理图、2 页位号图和可编辑设计文件（`.DSN`、`.BRD`、`.EDF`、`.ebrd`），另有硬件设计指南、自查表、`.dxf` 和连接器封装库。位号图标注 `V02 20250826`，与实物载板丝印一致。核心板机械图为 `DC-C576-V01-CAD.dxf`，实际核心板为 V02，需区分版本。
- 原理图第 12 页 `10.Audio Port` 将 `U20` 标为 `ES8388`。控制线为 `I2C3_SCL_M0_Audio` / `I2C3_SDA_M0_Audio`，地址选择脚接低电平对应 7 位地址 `0x10`，与实机 `3-0010` 一致。PCM 数据和时钟走 `SAI1`，含 `MCLK`、`SCLK`、`LRCK`、`SDO0`、`SDI0`。同页给出 `MIC IN`、耳机和线路输出。第 13 页 `11.Audio-PA` 接收 `AUD_LINEOUT_L/R` 并驱动左右扬声器。第 18 页有 `UART0_M0 DEBUG` 电路。原理图给出设计选型，尚无该块板实物芯片丝印或 BOM 证据确认实际装配型号。
- `固件烧录工具和驱动3.25` 包含 Windows `RKDevTool.exe` v3.25、`adb.exe`、`AFPTool.exe`、`RKImageMaker.exe`、工具配置和随包日志，以及 `DriverAssitant_v5.1.1.zip` 中的 Rockusb/ADB 驱动与安装程序。配图介绍 Windows `PATH` 设置，未执行图中的设置步骤。驱动 README 列到 Windows 10，当前 Windows 11 上的安装和连接效果待验证。
- 工具包内的 `开发工具使用文档_v1.0.pdf` 共 12 页，封面指明适用工具版本 `V2.88`。列有 Loader/Maskrom 切换、烧录、升级及解包说明，未提供针对当前 V02 与 Debian 镜像的完整备份恢复流程。两个 ZIP 的条目中也未发现可用于此板的固件镜像或 Loader 文件。此次仅查看文件与文档，未执行工具、安装驱动或访问板卡存储。

## 15. 单独提供的 RK3576 Android 镜像

`GB-RK3576-14-251118.093054-3576-v1.1.6.img` 大小为 `1968712323` 字节（约 1.83 GiB），SHA-256 为 `d8a2225ec14d91b44fa962d3467a0bd0cc52a7d0dac3d2511ca0c83fc747cd26`。只读检查发现外层标识 `RKFW`、内层标识 `RKAF`，分区参数为 `FIRMWARE_VER: 14.0`、`MACHINE_MODEL: rk3576_u`，并找到 `ro.build.version.release=14` 和 `ro.build.version.sdk=34`。包内有 `MiniLoaderAll.bin`、`boot.img`、`recovery.img`、`dtbo.img`、`vbmeta.img`、`super.img` 等条目。

该文件归类为 RK3576 Android 14 烧录包。板型兼容范围仍需厂商按完整文件名确认；包内通用平台标识不能确认与 `DC-M576 V02 + DC-C576 V02` 的适配。当前板端实测运行 Debian 12，这份文件不满足 M0 的 Debian 恢复镜像要求。未运行烧录工具或写入板卡。[定昌 RK3576 固件说明](https://www.gzdcsmt.com/sys-nd/3505.html)

## 16. 已解压的 RK3576 Linux Open SDK

- 路径 `rk3576/rk3576-open/rk3576`。包含 `kernel-6.1`、`u-boot`、`rkbin`、Debian 12/Buildroot/Yocto 构建目录和 Linux x86_64 到 AArch64 的交叉工具链。`kernel-6.1/Makefile` 版本为 `6.1.118`，Git HEAD 为 `da6f62cbb46622b10886e03a158eee537fc2f3cf`。该信息用于定位源码树，不证明实机 `#228` 的提交、补丁和构建配置一致。
- `device/rockchip/.chips/rk3576/ztl_rk3576_cm_defconfig` 选择 `ztl-rk3576-cm-linux`。同名 DTS 的 `model` 为 `ztl, CM576`，与实机 `ztl, rk3576 CM576` 文本不同，`compatible` 列表一致。对应 DTSI 中包含 `es8388-sound`、`SAI1`、`I²C3` 的 `es8388@10`、双 `compatible` 和指定 MCLK 12.288 MHz，与现有硬件及软件证据相符。MCLK 数值为源码配置值，未测实际信号。另有独立的 `CMOB576` 配置，现有 `pach_rk3576.sh` 默认选择它。
- `debian/` 中发现 Debian 12 Bookworm ARM64 构建脚本及 XFCE 构建目录，已读取其中的 `usr/lib/os-release` 确认。镜像核验结果：`img_output/update.img` 内的 `rootfs.img` 包含 `PRETTY_NAME="Buildroot 2024.02"`，打包的内核设备树型号为 `Rockchip RK3576 EVB1 V10 Board`。同目录单独的 `boot.img` 内嵌设备树型号为 `ztl, CMOB576`。`testrootfs` 另有名称标注 Ubuntu 22.04 的 ext 文件系统镜像。上述现成产物不能用作当前 CM576 Debian 12 的恢复基线。
- 下一项是从现有板卡只读取出运行设备树及内核配置证据，对照 CM576 DTS/DTSI 和厂商给出的构建版本，同时继续落实匹配的 Debian 恢复镜像。此次仅检查现有文件，没有编译或刷写。

## 17. 实机运行设备树与 CM576 源码对照

通过已验证的 `<BOARD_IPV4>` SSH 连接，用 `<BOARD_SSH_USER>` 读取 `/sys/firmware/devicetree/base` 和相关内核配置。重新确认实机为 Debian 12、`6.1.118 #228`、ARM64。将板端以大端序编码的单元转为整数，并把音频节点的 phandle 解析为设备树路径，再与 SDK 的 `ztl-rk3576-cm-linux.dts`、配套 `.dtsi` 和公共 DTSI 对照。用 `cpp` 验证了源码 include 和宏展开。全过程只读，未生成、替换或刷写 DTB。

22 个显式比较项中 **21 项一致**，唯一比较差异为根节点 `model`：SDK 是 `ztl, CM576`，实机是 `ztl, rk3576 CM576`。`compatible` 两项值及顺序相同。比较范围为板型、音频、两路以太网、UART0 波特率及 MMC 别名，并未穷尽所有节点或进行二进制比对。当前普通账号未取得 `/sys/firmware/fdt` 的文件哈希。

| 项目 | 实机与源码对照 |
|---|---|
| 模拟音频 | `/es8388-sound` 使用 I²S，经 `SAI1`（`/sai@2a610000`）连接 `/i2c@2ac60000/es8388@10`。I²C 地址 `0x10`、`everest,es8388` / `everest,es8323` 兼容项、12 对音频路由和 `mclk-fs=256` 与源码一致 |
| 时钟和引脚 | Codec 所配 MCLK 为 `12288000` Hz，引用 `mclkout-sai1`，SAI1 使用 M0 的 LRCK/SCLK/SDI0/SDO0 引脚。耳机检测、功放使能、耳机使能的 GPIO 控制器及偏移对应 GPIO1_D5、GPIO2_B1、GPIO3_D6。以上为设备树配置值，未测量物理信号 |
| 网口与调试口 | 两个以太网节点地址、`rgmii-rxid` 和发送延时 `0x21/0x20` 一致。`serial0` 对应 UART0，实机 `/fiq-debugger` 的 `serial-id=0`、`baudrate=1500000`，Linux 控制台为 `ttyFIQ0` |
| TF 卡相关 | `mmc1` 指向 `/mmc@2a310000`，控制器启用、总线宽度 4 位、未标记 `no-sd`，与 CM576 的 `&sdmmc` 启用项一致。`mmc0` 与 `mmc2` 都指向 SDIO `/mmc@2a320000`，对应当前源码中最后一次 `mmc0` 别名覆盖。尚未插卡验收 |
| 内核音频配置 | `/proc/config.gz` 显示 `CONFIG_SND_SOC_ROCKCHIP_SAI=y`、`CONFIG_SND_SOC_ROCKCHIP_MULTICODECS=y` 和 `CONFIG_SND_SOC_ES8323=y`，与实机绑定 `ES8323` 驱动的记录一致。实体 Codec 仍以原理图、BOM 或丝印为准 |

结论：`ztl-rk3576-cm-linux.dts` 及配套 `.dtsi` 可作为后续音频开发的源码基线。仍需独立确认当前内核构建与恢复来源。学习自测：为什么比对 phandle 应先解析其指向的节点？为什么设备树的时钟属性不等于实测频率？

## 18. M0 备份前检查

- 通过 SSH 只读检查 `lsblk`、`findmnt` 和 sysfs 容量。运行中的根分区为 `/dev/mmcblk3p9`（ext4）。eMMC 用户区 `/dev/mmcblk3` 为 `62537072640` 字节，约 58.24 GiB，采用 GPT。分区从 p1 至 p9 依次为 `uboot`、`misc`、`boot`、`recovery`、`backup`、`userdata`、`oem`、`logo`、`rootfs`。另有独立的 `mmcblk3boot0` 和 `mmcblk3boot1`，各 4 MiB，应按恢复方案确认是否纳入以及如何单独保留。
- 根文件系统当时占用 `6809583616` 字节，约 6.34 GiB，与整盘镜像的容量是不同口径。检查时 Windows 盘符 E 可用约 205.7 GiB，足够保存一份未压缩用户区镜像。
- 本次读取到启动 FDT `/sys/firmware/fdt` 的 SHA-256 为 `0e4b4e39910334b46fb488e725109541929a7820add43bedba8f225236ccd30a`。仅记录指纹，未复制该文件或创建磁盘镜像。
- 项目目录新增的 `ubuntu22.04-3576-xfce-open-v01.img` 为 8.69 GiB，文件开头未发现 RKFW 标识，0x438 有 ext 文件系统超级块标识 `53 ef`。文件名标为 Ubuntu 22.04。现有信息无法把它核定为本板 Debian 12 的恢复整包。
- 正式备份优先确认适用的厂商恢复镜像、工具读回范围和一致的备份方法。因板上 `/`、`/oem`、`/userdata` 已挂载，做要作为恢复基线的整盘镜像时优先在源盘未挂载的环境中读取。备份验收记录板型、介质、覆盖范围、精确字节数、SHA-256 和恢复入口。未实际恢复需要明确标记验证状态。此次完成备份前检查，未制作镜像、写入板卡或进入 M1。

## 19. 定昌公开 Debian 12 固件候选

- 定昌维基《板端兼容 Ubuntu 系统使用视频教程》的“定昌主板公版固件下载地址”中列出 `GB-RK3576-debian12-20260421-133402-xfce-v01-ALL-A-CM-CMOB-VGA.rar`。[定昌公版固件表](http://wikicn.gzdcsmt.com/wendang_id_47.html) · [百度网盘分享](https://pan.baidu.com/s/1nO3tWtuSNUPvC4eRM4xoow?pwd=3759)（公开提取码 `3759`）。核对时分享入口返回提取码页面，尚未提取或下载归档。
- 文件名带 `CM`，且文件名日期 2026-04-21 与实机内核 `6.1.118 #228 SMP Tue Apr 21 13:41:06 CST 2026` 构建日期相同。表格将该链接放在 `DC-A576-V03` 一行，`DC-M576-V02` 单列行为空，因此文件名和日期只支持将其列为首选候选。本次未验证该镜像的内核构建、内嵌 DTB 对 V02 的匹配性或真实恢复结果。
- 拿到归档后，先在电脑离线核对压缩包和镜像的文件类型、SHA-256、分区表、内核版本、设备树型号以及厂商说明的适用板型。保留当前 eMMC 备份并验证恢复入口后，再决定是否把该镜像作为 M0 的厂商恢复来源。

## 20. Debian 12 厂商整包实机匹配核验

- 文件 `GB-RK3576-debian12-20260421-133402-xfce-v01-ALL-A-CM-CMOB-VGA.img` 为 `7244853891` 字节（约 6.75 GiB），外层 `RKFW`、内层 `RKAF`。整包 SHA-256 为 `c4f707b4a477f001c4da55f2653a791d50fff3c72229f17fa4c3f977d7221e6f`。尾部的内置 MD5 `0c6982a6c7df9431973bd656633c81fb` 与文件前部重算值一致。`rootfs.img` 内部 ext 文件系统包含 Debian GNU/Linux 12 (bookworm) 的系统标识。
- `boot.img` 内有 `Linux 6.1.118 #228 SMP Tue Apr 21 13:41:06 CST 2026` 和 `ztl-rk3576-cm-linux.dtb` 等多板型条目。读取其中 CM576 FDT 根节点得到 `model=ztl, rk3576 CM576`，与实机一致，`compatible`、I²C Codec `0x10` 与音频配置也对上。从包中提取的 DTB 文件哈希与板端 `/sys/firmware/fdt` 哈希不同，二者未认定为字节相同；另通过直接比较启动分区内容确认来源。
- 镜像声明的 9 个 GPT 分区名称与起始扇区均和实机相同，8 个定长分区的容量一致，`rootfs:grow` 符合扩展到剩余容量的定义。通过已核对主机指纹的 SSH 连接只读连接板卡，按成员镜像长度计算实机分区开头的 SHA-256，三项全部匹配：

| 厂商镜像成员 | 实机分区 | 核对字节数 | SHA-256 |
|---|---|---:|---|
| `uboot.img` | `/dev/mmcblk3p1` | 4194304 | `ff7890867ae0a616fe9a2734fc1e443993d6e49904bde2c0774586bec6e8771b` |
| `boot.img` | `/dev/mmcblk3p3` | 46075904 | `1e19bdccf2a513289248dc1810ed881dcdef9ed3578dc4e8c22400e903b072e2` |
| `recovery.img` | `/dev/mmcblk3p4` | 46997504 | `e20375704f427676db4d6ad750a243e2354583954ac3065b818f8d98014a6d15` |

可将此文件登记为与当前 CM576 配对的厂商 Debian 恢复镜像。当前板端的 `rootfs`、`userdata` 等工作数据和配置未做整盘备份，厂商镜像也不能恢复这些后续改动。此次未实机执行恢复或写盘，备份与恢复验证状态保留为待办。

## 21. 实机 eMMC 在线备份（2026-11-30）

用户授权后，经 SSH 核对主机密钥、板型和块设备容量。从 `DC-M576 V02 / CM576` 的 eMMC 只读提取用户区 `/dev/mmcblk3` 和硬件启动区 `/dev/mmcblk3boot0`、`/dev/mmcblk3boot1`。备份目录 `E:\RK3576-backups\CM576-Debian12-2026-11-30`，包含 `manifest.json` 和 `SHA256SUMS.txt`。

| 文件 | 解压后字节数 | 压缩后字节数 | 压缩文件 SHA-256 |
|---|---:|---:|---|
| `mmcblk3.img.gz` | 62537072640 | 3503663590 | `ee257417b52fbbca2da733a9ef2ca5e35479298f83108c6eebf7a04d5f81fd7f` |
| `mmcblk3boot0.img.gz` | 4194304 | 18323 | `4193fd14ce23cf4da17a105a8e9aa8dadac9dc3fa401631b52077b11d0d26fac` |
| `mmcblk3boot1.img.gz` | 4194304 | 18323 | `4193fd14ce23cf4da17a105a8e9aa8dadac9dc3fa401631b52077b11d0d26fac` |

传输时核对每个原始块的长度与 SHA-256；提速后，从已落盘并重新验证的约 14.2 GiB 检查点续传。最终从磁盘复读完整解压，三份文件的原始字节数和哈希均通过。另独立核对主 GPT 头和分区表 CRC、9 个分区布局以及根分区 ext 文件系统标识。读出的两个硬件启动区均为零填充，单独保留；不据此判断所有引导介质。

源盘在 Linux 运行期间保持挂载，此备份没有统一时间点的快照保证。上述校验证明文件完整、能解压，以及已检查的磁盘结构保留，未试写、启动或恢复。可在 Windows 用 `Get-FileHash -Algorithm SHA256` 复核压缩文件并对照 `SHA256SUMS.txt`。原板仍保留当前系统，厂商镜像与本机在线备份分别用于系统基线和保留现有内容。

## 22. USB OTG 接入验证（2026-11-30）

- 使用 USB-A 转 USB-C 数据线连接 `DC-M576 V02` 的 `USB1 (OTG)`。Windows `Get-PnpDevice -PresentOnly` 显示 `rk3xxx` 正常，硬件 ID 为 `USB\VID_2207&PID_0006`，驱动为 `WINUSB`，接口类、子类和协议为 `FF/42/01`。同时 `Test-NetConnection "<BOARD_IPV4>" -Port 22` 返回 `True`。
- 使用本地 BSP 自带的瑞芯微开发工具 v3.37 查看状态栏，显示“发现一个ADB设备”。USB 数据链路已验证，Loader 和 Maskrom 尚待验证。此次未重启板卡、安装驱动或写入 eMMC。
- V02 位号图标注靠右侧固定孔的按键为 `UP RST`，Type-C 与 `UP RST` 之间的按键为 `PWR`。下一步在 Debian 正常关机后，保持 USB OTG 连接，按住 `UP RST` 再接入板卡 12 V 电源，观察状态栏。以识别到 Loader 或 Maskrom 为本次恢复入口验收结果。[定昌 RK3576 固件烧录说明](https://www.gzdcsmt.com/sys-nd/3505.html)

## 23. 正常开机后 SSH 与静态地址复查（2026-11-30）

- 关机后的恢复入口尝试中，Windows 有线接口显示 `Disconnected`，RKDevTool 未发现设备。本次未观察到 Loader 或 Maskrom，原因未确认。
- 用户报告恢复正常开机后，Windows 直连以太网为 `Up`、`1 Gbps`。`ping -4 <BOARD_IPV4>` 两次均成功，SSH 端口完成握手，远端报告 `OpenSSH_9.2p1 Debian-2+deb12u3`，ED25519 主机密钥指纹与此前记录一致。已确认同一块板卡恢复正常通信，保存的静态地址继续可用。
- Windows 再次枚举到 `USB\VID_2207&PID_0006` 的 ADB 接口。厂商恢复入口仍待验证。此次复查未刷写固件或调整网络配置。

## 24. Loader 恢复入口识别（2026-11-30）

- 用户报告进入 Loader。复查瑞芯微开发工具 v3.25 的设备状态栏，显示“发现一个LOADER设备”。Windows 同时识别 `USB\VID_2207&PID_350E`，设备为 `Rockusb Device`，状态 `OK`，服务为 `Rockusb`。USB 枚举与工具状态一致，Loader 恢复入口识别验收通过。
- 工具界面已选中 Debian 12 厂商固件。此次仅观察设备状态，未执行升级或擦除。进入 Loader 的具体操作路径尚未记录，Maskrom 识别与写回后的启动结果尚未验证。

## 25. 从 Loader 返回 Debian 和 M0 交接（2026-11-30）

- Windows 的直连网口恢复 `Up`、`1 Gbps`，USB 从 `VID_2207&PID_350E` 的 Rockusb 设备恢复为 `VID_2207&PID_0006` 的 ADB 接口。
- 核对 ED25519 主机指纹后，使用 `<BOARD_SSH_USER>@<BOARD_IPV4>` 实际登录成功。只读命令确认主机名为 `3576`、内核为 `6.1.118`、`eth1` 为 `UP <BOARD_IPV4>/24`，根分区为 `/dev/mmcblk3p9`、ext4。确认从 Loader 返回原有 Debian，固定 IPv4 仍可用。本次未执行刷写或 M1 录放测试。
- Windows 双击厂商 `.img` 弹出光盘映像损坏提示。重新读取原文件，头标识仍为 `RKFW`，长度 `7244853891` 字节，SHA‑256 与第 20 节一致。此前 RKDevTool 已解析该文件的元数据。
- 新对话可以直接读取 [M0 到 M1 交接](M0_to_M1_handoff.md)，其中包含当前基线、待验证项和板载录放的第一项测试。
