# 原神 F6 NR 交接给 Astra：实验重构、草闪与「最终稳定」

后续结果：[按新截图预设 A／第一层光照 1.31 的动态草地实测与候选 DLL](F6-NR-SURFACE-HISTORY-20261119.md)。下文保留旧版 1.40 对照，不是新候选的测量。

状态日期：2026-11-19。范围：OptiScaler F6，原神 NR 及相关 GPU／Reflex 延迟。源码工作区：`D:/CODE/DLSS5_NEXT-workers/f6-rewrite`。

## 先看结论

- **实机未通过。** 用户反馈打开「NR 重构（实验性）」后，看到的帧延迟约从 **33 ms 升到 50–51 ms 以上**，草仍闪，效果仍不如「最终稳定」。这是真实用户反馈，但手上没有绑定同场、同设置、同版本的三组数据，不能把多出的约 18 ms 全归给重构 shader，也尚未找到能解释全部延迟的单一 bug。
- **「最终稳定」是当前稳草对照，不是版本已稳定。** 真实模型离屏回放中，它在固定视角和运镜时都比实验重构更稳，但新露出的石面改动明显更大。保留大尺度光照 **Look 1.40**；不要降低 Look 或借用异层历史换取更低的草闪数字。
- **已处理首帧冗余，尚未解决持续帧开销。** 隔离候选 `C2B1E470` 去掉没有可用历史时的全分辨率合成和回拷，并给场景历史单独打点。该候选未部署；当前磁盘读回是并行滤镜合版 `337F6E4C`。

## 1. 实机证据：哪些数字可以比较

**原神 PID 54648，`20261119-023210_YuanShen_54648`。** 注入路径与当时的磁盘部署 `BE563344` 一致，不是加载内存 SHA。`cfg-784CEF0274B47D8E-OptiScaler.ini` 记录 `[DlssNr] PresentedTemporalDetail=true`、`PresentedTemporalDurationMs=478`、`PresentedTemporalStabilityMs=1371`、`Reconstruction=auto`。实际 NR 日志为 `feedbackMode=independent-full-model-residual`，所以这是**普通独立残差／最终稳定**样本，不是实验重构对照局。压缩路径的输出／工作／模型尺寸是 **2560×1600／2048×1280／1632×1024**。

| 日志指标 | 样本数 | P50 | P95 | 最大值 |
| --- | ---: | ---: | ---: | ---: |
| NR GPU 总跨度 | 103 | 18.783 ms | 20.858 ms | 24.314 ms |
| NR 模型区间 | 103 | 12.191 ms | 13.368 ms | 14.007 ms |
| NR resolve，包含场景历史和输出处理 | 103 | 6.260 ms | 7.962 ms | 9.458 ms |
| Reflex 报告跨度 | 337 | 30.974 ms | 71.456 ms | 141.813 ms |

Reflex 去重后 39/337 份超过 50 ms；最大一份在 GPU 开始之前已经过 69.789 ms，GPU 起止跨度为 40.301 ms。FG 恢复后至失焦前 15/19 份超过 50 ms，但该段没有保持其他条件不变的对照，不能单独归因于 FG、Reflex Sleep 或 NR。GPU timestamp 是队列上的经过时间，不等于独占 GPU 活跃时间。Reflex report range 不是点击到显示，GPU 区间、CPU 阻断和 SDK Present 要按同一源帧关联，不相加不同帧的峰值，也不相加包含父子关系的区间。

**原神 PID 35088，`20261118-113603_YuanShen_35088`。** 历史报告将注入时间线关联到 `9B5A087B`，18 个完成样本的模型区间为 11.07–12.89 ms；dispatch 4544 总计 38.48 ms，其中 resolve 26.84 ms。另有 Reflex 报告的 GPU 起止跨度 51.47 ms，以及独立的 CPU Sleep／SDK Present 等待，未可靠对齐到同一报告。此处引用[当时留档](F6-NR-RECONSTRUCTION-COST-20261118.md)；本次复核时原会话目录已不在原路径。26.84 ms 不是重构独占计时，该局也不能与 PID 54648 做直接差分。

**用户输入图。** 本机原件：`C:/Users/thx11/AppData/Local/Temp/codex-clipboard-b17c33bf-dcc9-47b4-9f5c-c450eed37481.png`。画面可选近处细草、宽叶、角色阴影边界及岸边石面作为对照区；图左上 33.4 ms 是报告跨度，18.1 ms 是 GPU 起止跨度，14.1 ms 是报告中的 GPU 活动，均不是重构耗时。只有带 HUD 的一帧，缺少连续原始输入、模型输出、深度和运动，不能据此测闪烁、判断历史错层或确认截图属于哪个 PID。转交画面时裁掉 HUD 和 UID。

## 2. 「最终稳定」和实验重构的区别

| 项目 | 最终稳定 | NR 重构（实验性） |
| --- | --- | --- |
| 开关和时间参数 | 普通 `PresentedTemporalDetail` 总开关有效；菜单「最终历史稳定时间」，INI `PresentedTemporalStabilityMs` 默认 0，范围 0–2000 ms | `Reconstruction`；`ReconstructionHistoryMs` 默认 100 ms，范围 16–250 ms；不继承普通最终稳定的时间参数 |
| 内容 | 过滤新鲜模型相对当帧原画的**有符号残差**；不把上一帧完整颜色混回当前。快均值、独立慢均值和 RGB 二阶矩用于历史整形；最终融合结果不回灌慢状态 | 将高频细节和低频光照分别处理；细节优先严格重投影，低频可用通过深度／原画认证的同层邻域补足 |
| 拒绝规则 | 相邻原画、有效运动、同表面深度、外观变化及 Reset；低可信 floor 只作用于软权重，不越过无效导引、跨层、断链等硬拒绝 | 低频借历史须有表面支持；稀疏供样不接管高频细节，新露出的后层不能靠混合覆盖继承遮挡历史 |
| 目前取舍 | 对草区和同一叶片压波动更强；新露石面变动更多，有拖尾风险。慢统计有纹理读写成本，目前没有实机独占耗时 A/B | 对新露石面干预较少，但混深度／运镜下仍闪，持续帧 shader 代价高 |

「最终稳定」的数值是时间常数，不是冻结旧帧或恰好保留 N ms。普通反馈开关打开时，最终稳定可以在长时 `PresentedTemporalDurationMs` 或 `PresentedTemporalStrength` 为 0 时独立工作。**PID 54648 的 478／1371 ms 是当局配置，不是建议默认值，也不是下面离屏画质表的参数。**

## 3. 同 Look 1.40 的画质对照

五阶段诊断：真实预设 A 模型，D3D11→D3D12，224×224 工作网格、176×176 模型、256×256 输出，每组 60 帧。同一 dispatch 读回「模型输入 → 模型原始输出 → 逐层 Look 后 → 全尺寸 resolve → 最终输出」，实际 fence 完成后才读。该对照的「最终稳定」为 **403 ms**，普通长时保留 **239 ms**、强度 **0.95**；实验重构为 **250 ms**；关闭历史组也关闭 `DetailReuse`，仍运行 NR。这是较早的五阶段诊断，不是当前安装版或 `C2B1E470` 的测量。

| 场景 | 历史模式 | 草区亮度残差波动 ↓ | 同叶波动 ↓ | 新露石面 RGB 改动 RMS ↓ |
| --- | --- | ---: | ---: | ---: |
| 运镜＋风摆 | 历史前 | 0.00645 | 0.00773 | 基准 |
| 运镜＋风摆 | 实验重构 | 0.00383–0.00384 | 0.00514 | 0.00738 |
| 运镜＋风摆 | 最终稳定 | **0.00315–0.00316** | **0.00412–0.00413** | 0.01689–0.01693 |
| 固定相机＋风摆 | 历史前 | 0.00766 | 0.00771 | 基准 |
| 固定相机＋风摆 | 实验重构 | 0.00545 | 0.00490 | 0.00843 |
| 固定相机＋风摆 | 最终稳定 | **0.00452** | **0.00356** | 0.01863 |

运镜下最终稳定的草区、同叶波动分别比实验重构低约 18%、20%，但新露石面改动约 **2.3 倍**。石面指标是**同一次推理**的 `final−resolve` 线性 RGB RMS，量度整个历史模块的净改动，包含可能的空间修正，不等于纯残影。不要跨独立进程用不同模型 Evaluate 的成品相减判断拖影。

模型原始残差已经波动；仅切换全局大尺度光照 **1.00 → 1.40** 时，模型输入与原始输出 60/60 帧逐位一致，无单独逐层 Look 改动；增加的波动首次出现在全尺寸 resolve：运镜草区 **0.00433 → 0.00645**，同叶 **0.00563 → 0.00773**。所以要在 1.40 下稳住被放大的残差，不重新调低用户光照，也不能把全部闪烁归给 Look。完整草叶运动比只有相机运动更稳，但离屏仍有与最终稳定的差距；实机导引及拒绝原因还须用连续帧验证。

## 4. 重构成本：已改、试过、仍未知

| 版本／试验 | 结果 | 边界 |
| --- | --- | --- |
| `9B5A087B` 低频薄前景准入 | 保留严格细节重投影，按同层与远背景支持给低频加权。真实模型离屏回放的草区波动降约 7.0%／7.8%（固定／运镜），新露石面改动下降；运镜同叶改善不稳定 | 受控 1600p 单重构 dispatch：旧 19.028／19.507 ms，候选 19.988 ms。历史部署，实机反馈仍失败 |
| `B82BB5C8` 共用 14×14 导引缓存、合并两次 7×7 扫描 | RTX 4060 Laptop 合成单 dispatch 夹测：2048×1280 为 13.277 → 7.981 → 12.280 ms；2560×1600 为 19.602 → 13.408 → 20.539 ms。保留认证脚印，并限制相邻同层恢复的方向 | 旧／候选／旧，历史部署。不是整条 NR 或混深度实机开销 |
| 最新 2048×1280 混深度离屏夹具 | 基线约 **15.63 ms／重构 dispatch**，足以说明复杂场景还有明显成本。跳过无贡献细节计算的夹测为 15.632 → 15.325 → 15.625 ms；分离缓存未见稳定收益 | 不足以合入。把 5×5 donor 搜索缩小后，运镜草区 **0.003583 → 0.004276**（约差 19%）；缩小源色认证也小幅变差，均未合入 |
| `C2B1E470` 首帧／Reset 与计时 | 无可用历史时仍写历史种子，但直接交付当帧 resolve，省全尺寸 compose／copyback；固定模型输出的运镜草区、同叶、露石为 0.003583／0.005064／0.005577，与此轮基线一致 | 首帧冗余已除；未证明持续帧显著降耗或草闪改善。数值来自固定输出回放，不与第 3 节跨夹具排名 |

常规 SourceOutput 调用链未发现同一帧重复生产重构；启用 inspector 时可能有独立诊断 dispatch。`DlssNr_Dx12.cpp` 的 base resolve 后调用 `DetailHistory::AfterScene`，依次执行工作网格 encode、反馈、必要时全尺寸 compose 与 copyback。因此旧 `F6 NR GPU partition` 的 **`history_ms=0` 不代表没有场景历史开销**。新 `F6 NR GPU scene history` 输出实际 `feedbackMode` 和 `scene_history_ms`，含 encode／反馈／可选 inspector／compose／copy；它是 **`resolve_ms` 子区间**，不能再加到总计。采样沿用真实 recording、queue 和 fence，无新增 Signal 或 CPU 等待。

重点源码：[Dx12 调用与 GPU 打点](../OptiScaler/shaders/dlssnr/DlssNr_Dx12.cpp)、[场景历史调度与生命周期](../OptiScaler/shaders/dlssnr/DlssNr_DetailHistory.inl)、[工作网格／全尺寸合成](../OptiScaler/shaders/dlssnr/precompile/dlssnr_scene_history.hlsl)、[重构细节](../OptiScaler/shaders/dlssnr/precompile/dlssnr_reconstruction.hlsli)、[低频认证和 donor](../OptiScaler/shaders/dlssnr/precompile/dlssnr_illumination.hlsli)。先按实机计时拆出反馈与全尺寸搬运的收益空间，再决定收敛哪段工作；不先叠邻域、全屏 pass 或历史分支。

## 5. 产物、现装和证据入口

| 对象 | 核验状态 |
| --- | --- |
| 安装磁盘 DLL | `D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/OptiScaler/local/F6-ASI/OptiScaler.dll`；本次读回 SHA256 `337F6E4C6640DB7A42540B66A0DE7FC945602FC6811E1D5A4D44A3E64C32A1F2`，同目录无 `.next`。并行滤镜合版，并非 `C2B1E470`，也不能用磁盘哈希替代当局加载身份证据 |
| 隔离候选 | [OptiScaler.dll](../build/nr-reconstruction-20261119/tree/build/out/OptiScaler.dll)，SHA256 `C2B1E47061550B15BD81489556F4D3E69A5750F6085168C3AC62516F4AE31501`。Release x64、30,124 项生产 HLSL WARP、27 项历史生命周期、917 项 GPU 计时 WARP 通过；同一 DLL 经压缩 Auto HDR 宿主完成 90 帧写回，Vulkan SPIR-V 字节不变。**未部署，未跑完整公共回归，未验证实机加载、持续帧耗时或草闪改善** |

- 实机原件：本机启动器 `log/sessions/20261119-023210_YuanShen_54648` 下的 `opti-configured-784CEF0274B47D8E-OptiScaler.log`、`cfg-784CEF0274B47D8E-OptiScaler.ini`；路径以快照 `[Log] LogFileName` 指向的日志及同局归档为准。汇总见[场景历史计时与种子帧](F6-NR-SCENE-HISTORY-COST-20261119.md)。
- 画质、配置与复现：[草地五阶段与 9B5A087B](F6-NR-GRASS-20261118.md)、[五阶段原始指标](../build/nr-grass-stage-replay-20261118/stage-metrics.json)、[读回脚本](../build/nr-grass-stage-replay-20261118/run_stages.py)、[真实 DLL 对照日志](../build/nr-reconstruction-cost-20261118/replay-merged.log)。最终稳定实现背景见[时域降噪与预览](F6-NR-TEMPORAL-PREVIEW-20261116.md)及[项目交接](F6-HANDOFF.md)。
- 性能及验证：[B82BB5C8 夹测和实际部署](F6-NR-RECONSTRUCTION-COST-20261118.md)、[混深度夹具源码](../build/nr-reconstruction-20261119/timing-mixed.cpp)、[混深度 A/B/A 和候选构建目录](../build/nr-reconstruction-20261119/)、[候选定向回归日志](../build/nr-reconstruction-20261119/focused.log)、[种子帧像素回放](../build/nr-reconstruction-20261119/seed-pixels.log)、[压缩 HDR 回执](../build/nr-reconstruction-20261119/hdr-verified/receipt.json)。混深度夹测入口为同目录的 `timing-mixed.exe --timing <CSO绝对路径>`，比较同 GPU 的旧／新／旧，不与平面夹具混算。

## 6. Astra 接手与验收顺序

1. **先确认合版权与 DLL 身份。** 并行滤镜会话持有合版／部署，合并前重新读盘 SHA、`.next` 和源码差异，只带走已验证的 NR 增量。切勿整包覆盖并行 MI／滤镜改动。保持现有硬链接、用户配置、真实 queue/fence/Reset 退休，以及 Vulkan 原生和 Vulkan-w-DX12 两条路线。用户手动启动、调菜单、复现和退出，不代操作游戏或启动器配置。
2. **同一版本、同一场景做三组。** A：NR 正常推理、关历史与 DetailReuse；B：普通历史＋用户原有「最终稳定」；C：实验重构。锁定 Look 1.40、模型/分辨率/压缩/HDR、FG/Reflex、预览和 inspector（性能组关闭诊断显示），核对**日志实际模式**和加载证据。先分别测定点风摆、等速横移与露石；将 FG 恢复、失焦、Reset、预热从稳定段分开。需要量化「最终稳定」自身的贡献时，再在离屏宿主补同配置仅切 `StabilityMs=0` 的对照，不把 403 ms 和 1371 ms 的数据混在一起。
3. **把画面与延迟都列为验收项。** GPU 用同 dispatch/epoch/list/queue/fence 关联 NR 总计、模型、resolve、`scene_history_ms`，对比稳定段 P50/P95 和尾部；独立报告 Reflex 分布、GPU 起始前区间、可证实的 CPU 等待和 Present。画面用同录制读回连续颜色／深度／运动，分别比较草区、同叶、新露石面和真实变光／跨层／Reset。接受条件：持续帧成本下降，草闪至少逼近最终稳定，同时不退化露石、光照风格及拒绝控制；离屏通过后仍要用户实机确认。

本交接只整理证据和接手步骤，没有改产品源码、用户配置或安装 DLL。
