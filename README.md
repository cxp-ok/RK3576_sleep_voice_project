# RK3576 睡眠语音项目

正式开发目录：`E:\RK3576 project\RK3576_sleep_voice_project`。

远端仓库：<https://github.com/cxp-ok/RK3576_sleep_voice_project.git>。

**M3 的最小板端离线语音闭环验收通过**。iKF USB 录音经板端中文转写，匹配固定回复，再由离线 TTS 经板载 PHONE（J49）播出。现场确认回复听清且内容正确。

- [M3 到 M4 交接](docs/M3_to_M4_handoff.md) 汇总 M3 基线和证据，并附 M4 新对话启动提示。
- [M3 小样本语音与取消播放验收](docs/M3_small_acceptance.md) 记录 8 句板端回归、静音对照和 PHONE 取消播放实测。
- [M3 板端离线按键语音闭环](docs/M3_offline_dialog.md) 记录按键操作、中文 TTS 模型和各阶段耗时。
- [M3 板端离线中文转写](docs/M3_offline_asr.md) 记录模型版本、断网实测、转写与耗时。
- [M2 到 M3 交接](docs/M2_to_M3_handoff.md) 记录板端基线、M3 起步样本和新对话提示。
- [M2 ALSA xrun 恢复与连续录放](docs/M2_xrun_stability.md) 记录恢复机制、CTest 和板端长测。
- [M2 WAV 回放 CLI 与 PHONE 听验](docs/M2_phone_playback.md) 记录回放参数、增益和三轮板端录放。
- [M2 USB 录音 CLI 与板端短录](docs/M2_usb_capture.md) 记录 PCM 参数、构建命令和首次 8 秒实采与 PHONE 听验。
- [M1 到 M2 交接](docs/M1_to_M2_handoff.md)：M1 实测基线与新对话的第一项工作。
- [开发方案 V2](docs/RK3576_sleep_voice_project_v2.md)：总体设计基线；实机信息以审计和阶段记录为准。
- [M0 到 M1 交接](docs/M0_to_M1_handoff.md)
- [M0 硬件审计](docs/M0_hardware_audit.md)
- [M1 音频链路与验证记录](docs/M1_audio_validation.md)：当前进展、接口、命令和待验收项。

`scripts/` 保存检查脚本。`evidence/` 保存本机原始输出和测试录音，默认不纳入 Git。厂商 BSP、固件和备份保留在原位置，不复制进仓库。
