# F6 NR 场景历史与 Look 降耗

Release x64 隔离候选已构建，未原位部署。源码快照以 `0bd40fadc992237575277a55700944dfef449310` 为底，包含快照时工作区的未提交整合内容。候选位于 [OptiScaler.dll](../build/nr-copy-look-20261119/tree/build/out/OptiScaler.dll)，SHA256 `9A63A67ACADA80CA3D7F434CA9B2B023BC77FE7B81A236EACA90FD108325B869`。

- 场景历史在支持 typed UAV load/store 的 RGBA16F、RGBA32F 上直接修正当前像素。历史深度和邻点继续读独立的 SRV。零修正保留原像素，正常修正保留 alpha，原地路径省掉全尺寸回拷和对应纹理。2560×1600 RGBA16F 每次持续帧合成少 62.5 MiB 逻辑读写和约 31.25 MiB 纹理有效内容。其他格式或原地 PSO 不可用时沿用 SRV 加独立纹理；游戏目标需要的外层回拷仍保留。
- 浮点工作纹理上的中间层 Look 与范围恢复、反馈合成一次派发，保留 FP16 中间量化、UI 遮罩和 alpha。只有最后一层或不能融合时才保留独立 Look 纹理。全局 Look 为中性时提前返回，仍处理原有的非有限值回退。原生 Vulkan 与 Vulkan-w-DX12 保留全局 Look 路径。
- 不修改 NR 的历史准入、真实队列完成和录制 Reset 退休条件，也不改 Look 预设。首帧仍只写历史种子。

RTX 4060 Laptop GPU 离屏 A/B：使用改动前后对应的实际嵌入 DXIL。每个变体取 40 个 GPU 时间戳样本，交替执行；场景测试不计置入同一输入的准备复制。表中是第二轮 P50，第一轮也支持场景和层间 Look 的下降方向。

| GPU 区间 | 尺寸 | 旧路径 | 新路径 |
| --- | --- | ---: | ---: |
| 场景合成，完整历史网格 | 2560×1600 | 0.473 ms | 0.249 ms |
| 场景合成，半尺寸历史网格 | 2560×1600 | 0.529 ms | 0.424 ms |
| 中性层 Look 与反馈 | 1632×1024 | 0.139 ms | 0.090 ms |
| Tone 1.40 层 Look 与反馈 | 1632×1024 | 0.427 ms | 0.360 ms |
| 最终 resolve，中性全局 Look | 2560×1600 | 0.543 ms | 0.496 ms |

两组场景合成、中性层 Look 和中性全局 Look 的 RGBA 完全一致。Tone 1.40 的 1,671,168 个像素里，10 个 RGB 像素最多差一个 FP16 档位，alpha 全部一致。D3D12 调试层验证通过。WARP Look 1,032 项、31 个历史运行和生命周期用例、8 个定向公共套件通过。DXIL、SPIR-V 及两份场景着色器重新生成，与 Release 快照中的对应文件逐字节一致。

[实卡计时](../build/nr-copy-look-20261119/hardware-timing-full.log) · [调试层与像素](../build/nr-copy-look-20261119/hardware-validation-full.log) · [离屏 A/B 夹具](../build/nr-copy-look-20261119/copy-look-gpu.cpp) · [定向公共回归](../build/nr-copy-look-20261119/focused-final.log) · [构建日志](../build/nr-copy-look-20261119/tree/build/msbuild.log)

这些是单段离屏 GPU 时间，尚无真实消耗带宽、游戏帧时间或端到端延迟对照。后续游戏对照用同一场景、Look 预设与 FG 设置，关注既有 `scene_history_ms`、NR 总时和 Reflex 分位数。
