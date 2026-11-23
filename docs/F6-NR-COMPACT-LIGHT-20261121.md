# NR 场景亮度稳定：草层容差与人物遮挡（2026-11-21）

`local/F6-ASI` 已原位部署 `1CE4CEE5`，没有 `.next`。验收重点是**移动中的草保留 NR 亮度，而刚离开的人物不留在地上**。以下是同次推理的像素结果和正式 DLL 的离屏 GPU 时间，不是游戏内视觉或端到端延迟验收。

## 做法与范围

- 修改 DX12 的最终场景重构，包括使用该路径的 DX11→DX12。取得当帧最终 Look 和原画后，在工作宽高各一半、向上取整的网格上计算 `log2(NR 亮度 / 原画亮度)`。只累积这个有正负的亮度增益，不混入上一帧的场景 RGB。原画明显变亮或变暗时减小历史权重。
- 草层允许放宽深度，不是全场景关闭深度拒绝。低分辨率样本需要当前与历史运动、原画外观和局部深度分布相互支持；全尺寸使用当前颜色、纹理和 alpha。两张轮换的全尺寸纹理仅保存深度、运动和压缩的原画亮度，解决半分辨率网格看不到细人物边缘的问题。重投影不符时该像素直接用当帧 NR。没有人物、植被或材质遮罩；即使不复用人物 RGB，亮度本身也可能产生轮廓，因此需要单测新露背景。
- 普通帧执行半分辨率估计和全尺寸合成。首帧、重置、合同或 Look 改变导致历史失效时只建立新记录，不改该帧。沿用同一提交、实际 queue/fence 的发布与退休；不等待未来帧。模型网格重构、普通 detail reuse 及两个 Vulkan 后端不是本次替换范围。
- 入口：[场景历史生命周期](../OptiScaler/shaders/dlssnr/DlssNr_DetailHistory.inl)、[低频增益与历史拒绝](../OptiScaler/shaders/dlssnr/precompile/dlssnr_scene_residual.hlsli)、[逐像素遮挡验证与合成](../OptiScaler/shaders/dlssnr/precompile/dlssnr_scene_history.hlsl)。设计参考是[低分辨率时空采样](https://doi.org/10.1145/1730804.1730819)与 [NRD 的独立稳定阶段](https://github.com/NVIDIA-RTX/NRD)，未引入外部库或使用其性能数字。

## 画质：同一次 Evaluate

真实 NR 预设 A、大尺度光照 `1.40`，640×360 合成草场，停镜 24 帧、转镜 42 帧、再停镜 24 帧。独立诊断构建只在同一命令记录中复制原画、当前 NR＋Look、重构后结果；90 帧的重构后读回与宿主收到的像素逐位一致。真实模型的跨进程输出并不稳定，不能用两次运行之差推断某帧的人物残影。

| 远草：线性亮度指标 | 本帧 NR＋Look | 再加场景重构 |
| --- | ---: | ---: |
| 停镜：区域平均亮度编辑的帧间变化 RMS | 0.01072 | 0.00420 |
| 转镜：同一指标 | 0.00932 | 0.00499 |
| 再停镜：同一指标 | 0.00442 | 0.00095 |
| 转镜：同一草叶重投影后的亮度编辑变化 RMS | 0.02391 | 0.01644 |
| 转镜：相对原画的有符号平均亮度编辑 | +0.07263 | +0.07311 |

用表面标签标记「上一帧是人物，这一帧是背景」的像素；标签只用于评分，不送入重构。每个像素与**同一帧当次 NR＋Look** 比较：

| 新露表面 | RGBA 逐位不变 / 总样本 | 剩余差异 |
| --- | ---: | --- |
| 地形及非草植被 | 22,979 / 22,979 | 无 |
| 石面 | 2,225 / 2,225 | 无 |
| 草 | 48,535 / 49,080 | 线性亮度误差 RMS 0.000190，P99 0.000168；按最大 RGB 通道，268 个样本超 1 个 8-bit 码值，单帧最大八连通区域 6 像素 |

[同帧证据](../build/nr-compact-light-20261121/final-same-evaluate.json) · [新露表面统计](../build/nr-compact-light-20261121/ground-regions.json) · [分组指标计算](../tools/tests/measure_nr_turn.py)。正式 DLL 的两次独立回放，转镜远草区域变化 RMS 为 0.00651、0.00568（旧部署两次均约 0.00695）；它们用于观察重复性，不替代同帧人物对照。见[正式版重复运行](../build/nr-compact-light-20261121/final-replay.json)和[旧版对照](../build/nr-compact-light-20261121/quality.json)。

第一版 `04E16C29` 的转镜区域波动为 0.00911、0.00975，比旧部署大，未交付。第二版 `D581BA10` 改善了转镜，但[同帧新露草地亮度误差 RMS 仍为 0.00168](../build/nr-compact-light-20261121/same-evaluate.json)，因半网格漏掉部分人物边缘而淘汰。最终版增加独立全尺寸可见性验证。不要部署 `bin`、`bin-v2` 或用于抓取像素的 `diag-v3`。

## 耗时：正式 DLL

RTX 4060 Laptop，2560×1600，真实预设 A，同一离屏宿主和模型，交替重放两张合成输入共 261 帧，每轮只读回最后一帧。按新版、旧版、新版的顺序执行；每轮只取 dispatch 64、128、192、256，使用同一 dispatch、epoch、queue、command list、fence target 匹配区间。`scene_history_ms` **已包括在** `resolve_ms` 内，不相加。

| GPU 区间 (ms) | 旧在位 `0FC2586D`，4 样本 P50 [min, max] | 正式 `1CE4CEE5`，8 样本 P50 [min, max] |
| --- | ---: | ---: |
| 场景重构历史 | 10.19 [3.65, 10.94] | 1.42 [0.70, 2.07] |
| 整个 resolve | 11.26 [4.96, 12.02] | 2.98 [1.82, 3.38] |
| 模型 | 13.33 [12.77, 13.96] | 12.76 [9.94, 14.01] |
| 整个 NR GPU 区间 | 24.95 [19.47, 26.19] | 16.51 [12.99, 18.14] |

[正式计时、配对键与共享输入哈希](../build/nr-compact-light-20261121/final-timing.json) · [复核脚本](../tools/tests/measure_nr_scene_time.py)。这些是合成负载的 GPU 时间戳，不是独占 GPU 时间、显示延迟或 FPS；不能用 `17.97 ms` 的旧游戏实测与 `1.42 ms` 的新离屏结果做同场比较，更不能由此认定游戏的 `43 → 63 ms` 问题已消失。

## 交付与手测

- 正式产物：[Release DLL](../build/nr-compact-light-20261121/bin-v3/OptiScaler.dll)，34,159,104 字节，SHA256 `1CE4CEE590E7C001EAB57D54D8A19E17523BD0B15109755B16F8F4059422CCC8`。以 `0FC2586D` 对应的冻结 MI 合入源码为基线；对两个源树逐文件比对，15 处新增或差异均在 `shaders/dlssnr`，普通 detail reuse、主 DX12、Vulkan 嵌入字节码不变。[源码核对](../build/nr-compact-light-20261121/final-source-delta.json)
- 定向验证：[生产历史着色器 WARP 30,207 项及两种负控](../build/nr-compact-light-20261121/focused-v2.log)、[最终 Look/合成 WARP 884 项与 DX12 生命周期 30 例](../build/nr-compact-light-20261121/visibility-focused.log)、[原有 MI 两种蒙皮场景 × 四路 8/8](../build/nr-compact-light-20261121/mi-regression/results.json)。MI 核对实际输入文件、路线与检查帧数；未跑全量公共回归，也未实测 Vulkan 游戏。
- [部署回执](../build/nr-compact-light-20261121/deployment-receipt.json)：从 `0FC2586D` 原位更新到 `1CE4CEE5`，在位哈希已独立读回，无 `.next`，原 File ID 与四条硬链接保留，受保护配置未改。部署只证明磁盘状态，不证明当前游戏进程已加载新版。
- 游戏手测：手动重开原神，保留原预设 A、Look 和 FG 设置，在同一块草地停镜、快转、再停镜；让人物横过草与石面交界，优先看刚露出的地面有无人物形状的亮影。只切换「NR重构」比较同场景明暗及延迟；以新局日志核对加载身份和 `scene_history_ms`，另记录显示/Reflex 延迟。
