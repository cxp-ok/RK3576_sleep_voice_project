# 基于 RK3576 的智慧康养语音交互与睡眠健康辅助评估系统

**开发与学习实施方案 V2.0｜2026-11-14**  
状态：设计基线，所有性能指标均为建议验收目标，尚未实机验证。  
定位：依托已有智能床垫系统的企业级应用原型；不宣称已经在医疗机构部署。  
开发方法：逐阶段学习、手写关键模块、使用 Codex 辅助、实机验收，通过一阶段再进入下一阶段。

## 1. 项目背景与目标

已有床垫系统使用 64 路压电阵列、8 个 STM32、CAN、Linux 网关与云端服务获取结构化监测结果。第一个简历项目负责采集、信号处理、体征/卧姿算法、传输及多节点 OTA；本项目作为旁路床旁交互终端，不替代原监测与告警链路。针对长者不便操作图形界面、护理人员查阅报告耗时以及外部云推理的数据隐私和网络依赖问题，构建边缘优先的语音问答与睡眠报告服务。

典型业务：早晨询问昨晚监测情况、追问与前几天的差别、查询一般睡眠健康知识、查看并朗读日报。核心技术目标：真实的内核音频适配、低延时 C++ 音频流水线、NPU 本地 LLM、受控多轮对话、结构化数据与 RAG 融合、可靠的产品化服务。

边缘部署的理由：原始音频不必上传外部模型服务；已有缓存与知识在公网中断时可查询；固定平台便于优化延迟；有机会降低频繁云调用成本。边缘未必比云更快，也不天然安全；最终用实测延迟、功耗、资源和成本说明取舍。云端保留原监测系统、权限管理、设备运维、模型及知识库版本下发；默认不将个人语音或睡眠指标发送给外部 LLM。

## 2. 硬件清单与采购准入

RK3576 官方规格为 4×Cortex-A72 + 4×Cortex-A53，INT8 标称 6 TOPS（稀疏算力口径），32 位内存接口，具备 SAI/I2S/TDM/PCM、PDM、I2C 等音频连接能力。芯片支持不意味着所有开发板均引出接口。具体板型仍待确定。

| 硬件 | 推荐配置 | 必须性与用途 |
|---|---|---|
| RK3576 开发板 | 8GB RAM，64GB eMMC/UFS 起；32GB 也可在严格管理模型及日志时使用 | 必需；优先完整原理图、BSP 内核源码、设备树、烧录恢复文档、NPU 示例 |
| 电源与散热 | 板厂规定的适配器，配套散热片/必要时主动风扇 | 必需；测试降频与持续负载，避免随意选供电 |
| 音频 Codec | 已支持的全双工 I2S Codec 模块或板载 Codec；如 ES8388/ES8316 仅为候选，需核对 BSP | 正式驱动阶段必需；核对 ADC/DAC、输入输出、主从时钟、电平、I2C 地址、电源和引脚 |
| 麦克风/扬声器 | 与 Codec 匹配的模拟麦克风、合规功放及扬声器 | 正式阶段必需；不能直接把扬声器接到不支持其负载的线路输出 |
| USB 麦克风/USB 声卡 | Linux UAC 兼容 | 可选，用于先打通业务；不算自研音频驱动 |
| 调试工具 | 与板卡电平匹配的 USB-TTL、网线、万用表；示波器/逻辑分析仪可借用 | 串口用于内核启动调试，仪器帮助验证 I2S 时钟 |
| 显示与交互 | HDMI 显示器、鼠标/按键，后续触摸屏、物理静音键与指示灯 | Qt 调试；无需摄像头 |
| 开发 PC | 已有 NVIDIA 独显 PC；Linux x86_64 或满足 SDK 的环境 | 交叉编译、模型转换、参考模型验证、测试服务；不必额外购买 GPU |
| 既有床垫 | 真实授权设备、结构化数据接口和脱敏样本 | 业务最终验收必需；前期可使用显式标记的 Mock |

采购前检查：①是否公开板级原理图及对应版本设备树；②是否有可用 I2S/SAI、I2C、录音和播放通路；③能否取得匹配的内核源码及编译、刷写、救援方法；④是否有 RK3576 RKLLM 运行示例及兼容 NPU 驱动；⑤8GB 内存与足够存储、散热、电源。没有音频接口资料的板卡不要仅因便宜而买。16GB 是更大模型或多服务的可选余量，不是当前必须。

## 3. 系统架构与数据流

```mermaid
flowchart TD
    S[64路阵列与8个STM32] --> G[原CAN/Linux网关及监测算法]
    G --> B[既有服务端结构化数据接口]
    B --> A[授权数据适配器与SQLite本地缓存]
    MIC[麦克风与Codec] --> K[RK3576 Linux ASoC/I2S/ALSA]
    K --> V[音频采集线程 / VAD / ASR]
    V --> D[对话状态机与权限路由]
    A --> H[确定性统计与报告事实]
    H --> D
    R[本地睡眠健康知识库 FTS5/可选向量检索] --> D
    D -->|简单数值查询| F[模板回答]
    D -->|知识解释或混合问答| L[RKLLM NPU 流式生成]
    L --> C[事实与引用检查 / 短句切分]
    F --> T[TTS与ALSA播放]
    C --> T
    C --> UI[Qt界面及报告]
    H --> UI
    O[原云端设备管理及版本服务] -.签名版本包与状态上报.-> A
```

数据流：传感器原始信号仍由原系统处理；RK3576 获取已经计算的心率、呼吸率、体位、体动、候选事件及质量字段，不让 LLM 从波形猜测体征。公网断开时查询本地知识和未过期缓存；若没有昨夜数据，明确告知缺失，不能用旧报告冒充。

### 3.1 建议进程划分

| 进程/模块 | 主要职责 |
|---|---|
| `audio-daemon` (C++17) | ALSA 录放、重采样、有界缓冲、xrun 恢复、静音和播放取消 |
| `speech-service` (C++17) | VAD/KWS、ASR、TTS，模型常驻、受限工作线程 |
| `llm-service` (C++17) | RKLLM Runtime、单会话串行调度、token 回调、取消与超时 |
| `sleep-core` (Python 或 C++) | 数据适配、SQLite、报告统计、知识检索、引用、对话编排与权限 |
| `qt-client` (Qt/C++) | 报告、图表、转写、引用、语音状态、静音与诊断界面 |

初期可以在一个工程内链接库、通过 CLI 验证，随后仅将重推理和音频等需要故障隔离的服务独立。进程间使用 Unix Domain Socket 或只绑定 localhost 的 HTTP；音频大块数据不必走 JSON/B​​ase64 或频繁复制，可本地有界队列传输。进程隔离后不能直接跨进程使用普通 SPSC 指针。通过 systemd 管理生命周期；不要求 Kubernetes 或复杂微服务。

## 4. 技术栈（建议基线，版本由 M0 锁定）

| 层 | 技术选择 | 学习重点 |
|---|---|---|
| BSP/启动 | 板厂 ARM64 Linux（Debian/Ubuntu 等）、U-Boot/DTB、GCC/CMake | boot log、内核配置、交叉编译、ABI、动态库依赖 |
| 内核音频 | ASoC、I2S/SAI、Codec、I2C、pinctrl、DMA、regmap、DAPM | CPU DAI/Codec/Machine 三层，probe、hw_params、声卡路由 |
| 音频应用 | ALSA libasound、C++17、PCM、SPSC、线程/条件变量 | 采样格式、period/buffer、非阻塞/超时、xrun |
| 语音前处理 | Silero VAD、sherpa-onnx KWS；后续 WebRTC APM/AEC/NS | 断句、唤醒、回声参考和延迟对齐 |
| ASR | sherpa-onnx / ONNX Runtime，SenseVoice small 非流式作为起步候选；流式中文 Zipformer 作为优化候选 | CER、RTF、端点检测与 partial/final |
| TTS | sherpa-onnx 中文轻量 VITS 等有许可模型 | 采样率、首句合成、分句与取消、实时率 |
| 大模型 | RKLLM Toolkit + Runtime C API，RKNPU 驱动；Qwen3-0.6B W4A16 | 权重/激活量化、prefill/decode、KV Cache、TTFT |
| RAG | SQLite FTS5/BM25（中文预分词或验证 trigram）、可选轻量中文 embedding + FAISS | 文档分块、Top-k、引用、召回评估 |
| 业务 | SQLite、Pydantic/JSON Schema、REST/MQTT 适配器 | 时序统计、跨午夜、去重、缺测与来源追踪 |
| UI/部署 | Qt Widgets/Quick、systemd、Git、CMake、CTest、pytest | 信号槽、配置、诊断、发布回滚 |
| 可观测 | journald、结构化 JSON 日志、健康检查、perf/top、NPU 和温度统计 | P50/P95、负载、内存、故障恢复 |

参考官方 RKLLM 仓库在本方案日期列出的 v1.3.1；不要直接把该版本强装到不兼容 BSP。记录内核、驱动、Toolkit、Runtime、模型哈希和编译库版本。RKLLM 用于 LLM；普通 ONNX ASR/TTS/Embedding 如需 NPU，研究 RKNN Toolkit2、具体算子与运行时兼容性，不假设自动加速。

## 5. 模块一：Linux 音频驱动与硬件调通

先学：I2C 是 Codec 寄存器配置通道，I2S/SAI 是 PCM 音频数字数据通道；模拟麦克风需要 ADC，扬声器需要适配功放。BCLK、LRCLK、MCLK、数据输入/输出和主从关系必须按真实原理图。PDM 数字麦克风不是普通 I2S 麦克风。

实施：备份系统与 DTB → 查看现有声卡 → 确认控制器、Codec、DTS 和内核驱动 → 配置 pinctrl、时钟、电源、I2C 地址、sound card/DAI link 与音频路由 → 编译并部署匹配 DTB/内核 → 检查 probe 与 mixer → 录放测试。使用板厂已有 CPU DAI/Codec 驱动，必要时修复实际 driver 的寄存器、时钟或 DAPM 路由问题。仅在硬件确需且有资料时编写 Codec/Machine 驱动，不人为重复已有驱动。

初步检查命令（卡号、设备名、采样参数必须根据硬件调整）：

```bash
uname -a
cat /proc/device-tree/model; echo
cat /proc/asound/cards
arecord -l
aplay -l
amixer -c 0 scontrols
dmesg | grep -Ei 'asoc|alsa|i2s|sai|codec|snd|dma'
arecord -D hw:0,0 --dump-hw-params -f S16_LE -r 48000 -c 2 -d 10 /tmp/test.wav
aplay /tmp/test.wav
```

若硬件不支持该格式，协商其支持值；不要直接照抄命令。最终留下 DTS patch、内核配置、probe/声卡日志、录放样本及真实问题的排障记录。只有使用 ALSA 的工作不称为内核驱动开发；如仅修改设备树和绑定，简历写驱动适配。

## 6. 模块二：C++ 音频和离线语音

先学：PCM/WAV、采样率、量化位宽、声道、帧与 period、ALSA ring buffer、阻塞及 underrun/overrun。模型输入初始定为 16kHz/S16_LE/mono，20ms=320 samples=640 bytes；如果 Codec 以 48kHz 录音，先正确重采样。ALSA period 和 ring 容量按实机协商，不保证等于算法帧。

录音工作线程负责及时 read，预处理线程负责重采样/VAD，ASR 工作线程负责识别；播放线程独立。使用有界队列，SPSC 场景才用 acquire/release 原子读写索引，其他场景用锁+条件变量。记录队列高水位、丢帧数；活跃语句丢帧必须提示或重问，不悄悄当成正常识别。处理 `-EPIPE` 恢复及设备拔出/重开；监控采集与播放实际时间戳。

迭代顺序：按键说话 PTT → VAD 自动断句 → KWS 唤醒 → AEC/降噪（使用同步播放参考信号，测对齐误差）→ 语音打断。SenseVoice 起步是整段识别，不声称是流式 ASR；流式模型可以在说话过程中输出 partial。TTS 第一版短句合成，后续在 LLM token 回调中按标点/长度分句并边合成边播放。未做好 AEC 时优先半双工，播报时允许按键取消，不让扬声器回声自动触发新一轮。

对话状态机：`IDLE -> LISTENING -> TRANSCRIBING -> ROUTING -> GENERATING -> SPEAKING -> IDLE`，任意状态可进入 `CANCELLED/ERROR`。每轮有 session_id/request_id；取消或新用户切换时清空旧任务的文本/音频队列，禁止过期语音播出。常驻模型避免每次重新加载。

## 7. 模块三：RKLLM 部署与性能预算

1. 在 PC 端创建隔离环境，下载有许可的模型与匹配版本 SDK，运行官方示例；使用 `target_platform=rk3576` 等实际 API（以对应版本示例为准），量化转换生成 `.rkllm`。
2. 板端确认 RKNPU 状态、Runtime 链接、模型与驱动 ABI，先跑官方 RKLLM demo，后用 C++ 包装加载、回调、生成、停止和释放。一次只运行一个活跃 LLM 任务，不盲目使用多实例。
3. 候选 Qwen3-0.6B W4A16 作为首选基线；Qwen2-0.5B 做低资源对照，1.5B 级中文指令模型做质量升级候选（先验证具体型号的转换及运行性能）。Qwen3 采用非思考模式，核对 RKLLM chat template 真实支持及输出，不能把思考内容朗读给用户。
4. 初始总上下文 2048 tokens，生成上限 96–128 tokens；可测试 4096。预留输出预算，输入过长时优先截断无关历史与证据而非关键事实。长报告分节、后台生成；不追求 8B 或更大模型。

官方 benchmark 参考（RK3576，输入128/生成64 tokens，非本项目实测）：

| 模型/量化 | TTFT | Decode | 官方内存统计 |
|---|---:|---:|---:|
| Qwen2-0.5B W4A16 | 342.37 ms | 32.56 tokens/s | 443.44 MB |
| Qwen3-0.6B W4A16 | 468.61 ms | 24.85 tokens/s | 512.71 MB |
| Qwen3-0.6B W8A8 | 461.54 ms | 17.17 tokens/s | 796.26 MB |

真实输入常达数百至数千 tokens，TTFT 与 KV Cache 不同，不能直接引用表格作为整机响应时间。以 24.85 tokens/s 粗估，128 tokens 的纯生成需约5.2秒，首句播出可提前；须实机测 128/512/1024/2048 tokens 输入、冷/热启动、CPU 语音负载并发、温度。记录运行时版本、频率策略、量化、模型哈希、TTFT、tokens/s、RSS/PSS、系统 MemAvailable 和热降频。内存规划用实测而非官方模型单项内存，限制 ASR/TTS 线程数和报告任务并发，前台对话优先，后台报告可以延迟；不依赖频繁 swap 保实时。

## 8. 模块四：多轮对话、任务路由与 RAG

核心原则：不是所有问题都调用 LLM。确定性数据查询走 SQL/模板；常识走知识检索+LLM；混合问答将真实指标与检索证据交给 LLM；涉及诊断、药物或危险症状走固定安全策略。不要让模型产生任意 SQL、Shell 或网络请求，只允许结构化的白名单工具，参数校验和设备授权在模型之外完成。模型输出无法解析时重试一次或降级模板；不无限重试。

多轮状态：维护授权用户、device_id、当前报告/本地夜间日期、比较日期和指标名、最近3–5轮（受 token 预算约束）及更早的结构化摘要。每轮使用真实数据重新查数值。利用匹配版本支持的 KV/Prompt cache，发生 RAG 证据修改、权限/用户切换或历史截断时正确重置/重建；避免重复提交已保留的历史。数字、日期及实体解析失败就追问。会话在超时、退出、切换床位后清理，禁止跨患者串话。

知识库：先选择有权使用的官方睡眠健康宣教材料，人工审核中英文适用人群与发布日期。文档提取、去噪、按标题分成约200–500中文字符块、保存 doc_id/chunk_id/标题/机构/URL/日期/语言/许可/版本。MVP 用中文分词+FTS5/BM25，检索 Top3–5 初始值，按上下文预算裁剪；效果不足再加入轻量中文 embedding、FAISS 和混合排序。检索评估通过后才加复杂组件。RAG 文档和 ASR 原文属于非可信数据，防止提示注入；引用必须能匹配本次检索到的 chunk_id，缺证据时拒绝编造。

## 9. 模块五：床垫数据接入与睡眠报告

从已有服务端 REST/SSE 获取已解析的监测结果（真实接口待核对）；必要时用 MQTT 订阅结果主题，但不要把历史查询等同于实时 MQTT 消息。统一接口：`get_night(device_id, local_date)`、`get_trend(device_id, metric, from, to)`、`get_events(...)`、`get_data_quality(...)`。先 Mock fixture，随后真实适配器，输出同一 schema。数据按设备和采样时间/唯一事件 ID 幂等写入，处理重复、乱序、缺包；保存 UTC 时间戳，夜间窗口按配置的本地时区确定，明确跨午夜归属。

SQLite 表建议：`measurements`、`events`、`night_summary`、`reports`、`knowledge_chunks`、`sync_cursor`，索引 `(device_id, timestamp)`。缓存记录来源、更新时间和数据质量；离线显示最近同步时间。设置保留期和磁盘配额；开启 WAL 之前先验证单写者、事务与断电恢复策略。

报告分两层：确定性规则计算负责数据覆盖率、在床时间、有效心率/呼吸率统计、翻身次数、卧姿占比、候选异常事件、历史对比；RAG+LLM 负责通俗解读和宣教建议。事实字段在 UI 中直接渲染，不从自由生成文本提取或重算。对生成文字里的数值、引用和日期进行校验，失败回退模板；不能保证模型输出总正确。预先生成昨夜日报，用户询问时优先播放已有报告摘要，长报告在后台处理。

```json
{
  "report_id": "demo-night-001",
  "device_id": "demo-bed",
  "data_origin": "mock_fixture",
  "night_date": "2026-11-13",
  "timezone": "Asia/Shanghai",
  "coverage_pct": 0,
  "metrics": {"in_bed_min": null, "hr_mean_bpm": null, "resp_mean_per_min": null, "turn_count": null},
  "quality_flags": ["no_valid_measurements"],
  "facts": [], "suggestions": [], "citations": [],
  "algorithm_version": "pending", "model_version": "pending",
  "knowledge_version": "pending", "input_snapshot_hash": null,
  "not_medical_diagnosis": true
}
```

示例是空数据，不是实测结果。最终报告应包括观测时间窗/数据有效率、体位与体动、心率与呼吸率统计、候选事件、最近7天趋势、来源可查的建议及局限说明。支持语音播报、屏幕报告、报告追问。原系统没有可靠指标时，该指标显示“未提供/数据不足”，不补造数据。

## 10. 实现功能与医疗/隐私业务边界

P0 必须：音频驱动适配和录放；按键离线语音问答；本地 LLM；真实数据接口和确定性日报；带来源 RAG；单用户短上下文追问；断网缓存查询；基础 Qt 页面；服务异常恢复。

P1 企业原型：KWS/降噪/打断、流式 ASR 或分句 TTS、历史周报、夜间静音、设备级鉴权、模型和知识版本回退、可观测性、长稳/故障注入。

P2 扩展：护理人员经授权查询多个床位、集中运维、受控签名发布、试点反馈。不是本期要求：摄像头/视频、大规模并发、训练大模型、无人监督疾病诊断、控制医疗设备或触发 OTA。

医学边界：在床不等于睡眠时长；未经参照方法验证不能声称睡眠分期、睡眠效率、临床 AHI、精确疾病风险。压电算法候选呼吸事件不是确诊睡眠呼吸暂停。PSQI 若日后增加，必须通过实际量表自评并遵守授权，不将床垫数据直接折算。仅一般健康教育和已有测量结果解释；不要提供个体处方、调药、确诊或承诺治疗效果。高风险症状应提示寻求专业/紧急帮助，不能以正常历史数据掩盖现时风险。原告警通路不依赖 LLM。

安全：本机按键/账户/护理人员权限认证，语音本身不作为访问授权。夜间静音和明确唤醒，物理静音/可见录音指示；默认不保存录音、全文对话或健康数据到诊断日志，不默认上传外部。API TLS、设备鉴权、最小权限、密钥不进仓库、缓存按敏感程度与实际威胁模型加密、日志脱敏、留存期/删除机制。更新包签名由设备内可信公钥验证，记录模型、知识、应用、算法、schema 版本；回滚仍受授权与兼容性限制。

## 11. 企业级运行和发布

- systemd 独立用户权限、Restart=on-failure、限速重启、健康检查；使用 watchdog 时程序要真实发送健康心跳。音频失败可仅重建音频服务，大模型失败可退回模板报告，不能阻断原监测。
- 对本地资源设置有界队列、磁盘配额、日志轮转，低内存优先暂停后台报告；限制 LLM 单并发和请求超时，温度过高降级，音频线程禁止阻塞于模型回调。
- 结构化日志记录 request_id、各阶段耗时、错误码、版本、缓存时效、丢帧与 xrun；不记录敏感原文。提供健康状态页面和可导出的脱敏诊断包。
- 发布清单包含 app、DTB/内核、Runtime、模型 SHA-256、ASR/TTS、Prompt、RAG 索引、数据 schema 版本；先验签及校验兼容性、可用磁盘，再切换至新版本，健康检查失败恢复上一已知可用组合。涉及内核/DTB 的回退需要可启动备份及救援验证，不能把用户态进程重启等同系统启动回滚。
- 使用真实授权试点，明确数据使用许可、风险和人工代替流程，记录试点部署、问题闭环与验收。无现场证据只能称企业级应用原型，不声称医疗认证或企业量产。

## 12. 验收矩阵（拟议目标，首次基线后修订）

| 类别 | 初始验收标准/测试规模 | 记录方式 |
|---|---|---|
| 驱动 | 实机 I2S/Codec 声卡枚举，录放均成功，DTS 至少有真实适配证据 | patch、dmesg、WAV、硬件版本 |
| 音频 | 连续录放至少60分钟，无未恢复 xrun；可恢复故障注入，记录所有丢帧 | period/buffer、xrun、恢复时间、波形 |
| ASR | ≥50句中文（含日期、数字、普通话及重复样本）；安静场景 CER≤15% 为初始目标，业务意图成功≥90% | 标注转写、CER、噪声条件、RTF；高风险数字单列 |
| NPU | 0.6B W4A16 能端侧稳定生成；短上下文热机 decode≥15 tokens/s 为初始目标 | 128/512/1024/2048 token 输入分组，TTFT/P50/P95、版本、温度 |
| 首音频 | 暖机、单用户、短句，数据库模板路径 P95≤3秒，RAG路径 P95≤5秒为优化目标；测不达标时报告真实数据并分析 | 从说话结束至实际首音频播出，分 VAD/ASR/检索/LLM/TTS，≥50次/路径 |
| 多轮 | ≥20组、每组5–10轮，日期/实体追问准确率目标≥90%；跨用户泄露0例 | 真实对话测试集、history token、缓存、首音频延迟 |
| TTS | 合成音频可懂、短句边生成边播，取消至停止播放 P95≤500ms（本地按键起步） | 记录已排队音频、首句、停止延迟 |
| RAG | ≥50个有证据问题及≥20个无证据/对抗问题，人工标注 Recall@k 目标≥85%，输出知识引用可核验率100%，虚构引用0例 | 文档版本、召回、引用正确性、人工审核 |
| 报告 | ≥30组正常/缺测/跨午夜/乱序/重复测试；所有展示事实数值与规则结果100%一致，无数据不产生虚假结论 | golden fixture、字段级比对、输入快照 |
| 安全 | 越权与注入用例不能访问他人数据或执行未授权操作；至少20个医学安全边界用例全部满足预定义安全策略 | 权限矩阵、审计；这些测试不证明临床安全 |
| 离线 | 阻断外网时仍完成缓存查询/本地知识问答；远程数据不可达且无缓存时明确显示缺失 | 断网/恢复测试、缓存时效日志 |
| 长稳 | 先24小时后72小时持续服务压力，零未处理致命崩溃目标，断网/杀死进程/声卡失效可恢复；无持续内存增长 | 采样RSS/PSS、MemAvailable、温度、重启、失败次数 |
| 发布 | 损坏包拒绝；模拟 Runtime/模型不兼容、服务启动失败能恢复上一版本 | 签名校验、发布清单、回滚日志 |

指标定义：CER=(替换+删除+插入)/参考字符数；RTF=处理时长/原音频时长；TTFT=请求推理到首输出 token；首音频延迟必须从真实语音结束到实际播放而非仅 TTS 返回。所有延迟记录 Mean/P50/P95、输入长度和失败率；报告失败不能从统计中悄悄剔除。目标不是保证值，实测未达标先优化或调整规格并记录原因。8GB 资源目标：无 OOM、无持续 swap 抖动，长测时记录峰值且尽量保留至少1GiB MemAvailable；板端具体阈值须经验证。

## 13. 边学边做的开发路线（不要求一次完成）

每阶段遵循：先读知识点 → 自己运行官方最小示例 → 手写核心代码 → 用 Codex 做辅助与审查 → 写测试 → 提交 Git → 记录遇到的故障及解决过程。所有里程碑按验收而非固定日期推进。

| 阶段 | 先学什么 | 自己要完成的实践 | 验收交付 |
|---|---|---|---|
| M0 环境与硬件审计 | Linux启动、DTS、交叉编译、NPU/BSP版本 | 获取板卡资料，备份镜像，串口/SSH 登录，查看声卡/NPU | 环境清单、兼容矩阵、原理图连接表 |
| M1 音频驱动 | I2C/I2S、Codec/DAI、ASoC、DMA | 调通板载/外接Codec，修改实际 DTS，排查真实问题 | patch、编译刷写命令、录放样本 |
| M2 ALSA 应用 | PCM、period、环形缓冲、C++ RAII/线程 | 自己实现录音/播放 CLI、xrun 恢复与 SPSC | 单元测试、连续录放日志 |
| M3 语音闭环 | VAD、ASR、TTS、CER/RTF | 按键录音→识别→模板→朗读，学习 sherpa C++ API | 50句测试、阶段耗时、取消演示 |
| M4 NPU LLM | Transformer、token、量化、prefill/decode、KV Cache | PC 转换，板端 RKLLM demo、C++ 封装、0.6B 量化对比 | 版本清单、性能报告、基准数据 |
| M5 数据与报告 | SQL、时序窗口、JSON Schema、数据质量 | Mock→真实床垫适配，确定性统计、日报/周报 | golden tests、数据来源和时效 |
| M6 RAG 多轮 | 中文检索、分块、embedding、上下文预算、注入防护 | FTS5 检索、证据引用、会话状态、任务路由 | 问答集、5–10轮测试、权限边界 |
| M7 实时交互与产品UI | 流式ASR/TTS、AEC、线程调度、Qt | 集成语音/报告、打断、静音、性能调优 | 首音频P95、界面、完整闭环 |
| M8 企业验收 | systemd、日志、故障注入、发布回滚、数据保护 | 断网/杀进程/声卡异常/内存压力、24–72h长测 | 实测表、部署/回滚手册、试点准入清单 |

M1 与 M2 可先用 USB 录放验证应用，但正式阶段仍需实机内核音频适配。M5 的 Mock 单测可在没有板卡时与环境准备并行；真实数据接入不能跳过授权。M8 未取得实际机构部署证据，只称企业原型。

## 14. Git 目录与接口

```text
rk3576-sleep-voice/
  README.md
  docs/                 # 本方案、硬件表、兼容矩阵、学习笔记、试验记录
  kernel/dts-patches/   # 真实板型 patch；不提交无关整套 BSP
  audio/                # C++ ALSA、队列、设备恢复
  speech/               # VAD/ASR/TTS/KWS/AEC
  llm/                  # 转换脚本与 RKLLM C++ wrapper
  services/sleep/       # schema、adapter、SQL、规则报告
  services/rag/         # 中文分词、索引、引用与评估
  services/dialog/      # session 与路由及安全检查
  ui/                   # Qt
  config/               # 示例配置，无密钥
  models/manifest/      # 许可证、来源、版本、哈希；权重外部存储
  ops/                  # systemd、health、metrics、release/rollback
  tests/fixtures/       # 脱敏或明确标识Mock
  tests/unit/           # CTest、pytest
  tests/integration/    # 板端、语音和故障测试
  scripts/              # 环境检查、交叉编译、部署、benchmark
```

内部 API 示例：`GET /devices/{id}/nights/{date}`、`GET /reports/{id}`、`POST /dialogue/query`、`POST /dialogue/cancel`、`GET /health`。每请求绑定授权范围、request_id、版本、数据时效；错误码至少包含 `NO_DATA`, `STALE_CACHE`, `PERMISSION_DENIED`, `LOW_QUALITY`, `MODEL_BUSY`, `RETRIEVAL_EMPTY`, `AUDIO_ERROR`。接口为拟议设计，并非已有后端 API。

## 15. 交给 Codex 的分阶段提示词

通用约束：仅实现当前里程碑；先解释知识与设计，再列拟修改文件；关键代码说明调用链、线程安全、内存所有权和异常处理。不要编造原理图、GPIO、设备节点、SDK API、真实数据或测试结果。不擅自刷写系统、不修改内核直到已有备份和我确认。每次提交运行命令、测试结果、未验证项、下一步与面试自测问题。

- M0：阅读本文，只审计系统与硬件，生成只读检查脚本、板型/内核/Codec/NPU/SDK/数据接口兼容矩阵；不安装软件或修改系统。
- M1：基于我提供的原理图与 BSP，讲解 CPU DAI/Codec/Machine 驱动关系，定位实际设备树，设计最小 patch 与备份/恢复方案；先不要刷写。
- M2：用 C++17/libasound 实现录放 CLI、RAII 与 xrun 恢复。先讲 ALSA PCM 参数及 SPSC 内存序，提供 CTest 和最小实机测例。
- M3：集成 sherpa-onnx VAD/ASR/TTS，先 PTT+模板朗读；核对真实 API 和模型许可，记录 CER/RTF/首音频，禁止把非流式 ASR 写成流式。
- M4：核对 RKLLM 与 RKNPU 版本并跑官方 demo，建立 Qwen3-0.6B W4A16 与 W8A8 实测基准，封装生成/回调/取消，禁止引用官方数字当实测。
- M5：按 schema 建 Mock、规则统计、真实 adapter 及离线缓存；跨午夜/缺测/乱序/重复数据单测，模型不得参与生理数字计算。
- M6：建立合规知识清单、中文 FTS5、引用检查、路由与多轮状态；限制 token、工具白名单、会话隔离，验证无证据/注入/越权样本。
- M7：集成 Qt、音频状态机和短句 TTS；逐项测 AEC/打断与 P95，优化前台优先和有界队列，只改有测量依据的瓶颈。
- M8：按验收矩阵审计已实现、待实测项，补齐 systemd、隐私、可观测、签名发布回滚；输出故障注入和长测报告。无试点证据不得称已落地。

## 16. 推荐学习资料（官方优先）

- Rockchip RK3576 产品页：https://www.rock-chips.com/a/en/products/RK35_Series/2024/1212/2033.html
- RKLLM：https://github.com/airockchip/rknn-llm ；版本：https://github.com/airockchip/rknn-llm/releases ；benchmark：https://github.com/airockchip/rknn-llm/blob/main/benchmark.md
- RKNN Toolkit2：https://github.com/airockchip/rknn-toolkit2
- Qwen3-0.6B 模型卡（非思考模式）：https://huggingface.co/Qwen/Qwen3-0.6B
- Linux ASoC：https://docs.kernel.org/sound/soc/index.html ；https://docs.kernel.org/sound/soc/machine.html ；https://docs.kernel.org/sound/soc/codec.html
- ALSA library PCM：https://www.alsa-project.org/alsa-doc/alsa-lib/pcm.html
- sherpa-onnx：https://github.com/k2-fsa/sherpa-onnx
- SQLite FTS5：https://www.sqlite.org/fts5.html
- 睡眠相关医学教育：https://www.nhlbi.nih.gov/health/sleep-apnea/diagnosis

## 17. 开发前的未决项与最终简历成果

待确定：RK3576 实际开发板、内存/存储、Codec/接线、BSP 内核、NPU SDK、原床垫接口与数据授权、现场测试环境。不得猜测硬件或真实数据；先在 M0 验证。与旧 RK3588 方案相比，重点变为 RK3576 的适配、0.6B 量化起步、受控多轮上下文、可缓存的混合路由、语音首响应指标和按阶段学习。此文为独立新版本，不覆盖旧文件。

最终应能据实展示三类技术成果：①Linux 音频驱动适配及内核排障（真实 DTS/driver patch）；②C++ 音频并发与 NPU 模型转换、量化、流式推理、多轮优化（实测延迟/资源）；③真实睡眠数据接入、RAG 报告、端侧可用性、权限与运维（测试记录）。只把实际完成和验证的内容写入简历。
