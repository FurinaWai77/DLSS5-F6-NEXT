# 通用／原神／崩铁线交接：CPU 二次审查（建议，未实施）

对应 Gemini #6、#7 和 `60ab9983` 追问。按 `492c8524` 源码和关联会话分工整理；这是给另一条线的建议，不表示对方已接手或已部署。ZZMI、HoYoShade ExternalState/ExternalBatch/BeforeSR 和 CPU 表仍由 ZZZ 线维护，不在本清单重做。

| 项目 | 已核实 | 建议处理及验收 |
|---|---|---|
| #6a 通用 Execute 回调（先测） | `OptiScaler/resource_tracking/ResTrack_dx12.cpp:664`：最前面的低延迟和 FG 来源通知在门控前；`executeTracking=false` 原样转发并返回，开启才有 RTTI、guide、preview、ExternalBatch 等，部分另有功能门控。RTTI 路径在 11 月 12 日的 `8df406c4` 已有。高频入口不等于所有子调用同频；没有 RTTI 耗时占比。 | 分开测原生 Execute、门控、guide/preview 参与、CPU 回调自身及原生驱动调用。若公共分派显著，可由当前 provider 生命周期提供受保护的能力入口；不缓存跨 FG 切换／同址重建／销毁的裸 `DLSSG_Dx12*`。保留首提交、前后配对与真实退休。HoYoShade 批次内部优化归 ZZZ 线。 |
| #6b 根签名恢复（默认路径非缺陷） | `OptiScaler/Config.h:1106` 三个恢复选项默认 false；`OptiScaler/inputs/NVNGX_DLSS_Dx12.cpp:753` 和 `:1116` 的 late 调用都以 compute 或 graphics restore 为条件。`OptiScaler/hooks/D3D12_Hooks.cpp:1247` 还按 extended、persistent bindings 等决定具体 attach；实际 setter 使用多把分类锁，并非一把总写锁。PID 106352 的会话 ini 中三个 `[Hotfix]` 项均为 `auto`。 | 不把 ZZZ 默认配置计成已装全部 late hooks；另分 early/HUD persistent 路径与实际 attach 状态。只在真实启用、setter 命中及锁争用可测时优化。回归覆盖 restore 关／单开／extended、持久绑定及 provider 切换，不改用户开关。 |
| #7 OptiInput 健康日志（可独立小修） | `OptiScaler/menu/input/input_system.cpp:230` 将 AcquisitionMode 等短时变化并入 `stateChanged`，绕过 Debug 周期；`:338` 起几类 Warn 各已有 600 次采样间隔。此逻辑早于五笔提交。PID 106352 完整 `diagnostics/nap_cn/OptiScaler.log` 实数 10,053 条含 `health frame:` 和 `mode:` 的行、96 条指定未 subclass 警告；该会话 `LogLevel=1`。不是 PID 101712 的计数，行数不能换算出 CPU 毫秒。 | 仅对模式/轮询噪声用单调时钟合并（如每秒一条并报折叠数）；首报、真实窗口/目标变化、关键状态故障即时可见，周期心跳和独立 Warn 策略保留。固定输入回放测试抖动、窗口切换、故障/恢复、无 Debug 输出；比较同窗条数和日志调用墙钟，不改输入行为或用户 ini。 |
| `60ab9983` DX11 多 context Flush（待证） | `OptiScaler/with_dx12/dx11_with_dx12.cpp:519` 对同一 context 有快速路径；真实切换、有相应同步对象且校验通过时，旧 context `Signal → Flush`，新 context `Wait`。这是跨 context 排序，不是每帧必 Flush；`Wait` 调用不等于 CPU 等 GPU 完成。 | 原神、崩铁分别记录 context 身份/代际变化次数、实际 Flush 次数与调用墙钟，区分切场景/切包与稳态；同 context 走这条 Flush 的预期为零。先跑既有 context-rebind 覆盖；若无实际切换就关闭这一调查，不取消真实排序。 |

与已完成工作分开：`b4f584a8` 减少稳定 SR caller 工作；`2087fb18` 将 FP8 准备移出源线程并拆计时。旧崩铁首个 Layer 的 5.29 s 是包含区间，不是已证明全耗在 FP8，亦不是新版本已验收消除 5.29 s。后继 NR profiling 提交不是上述 #6/#7 的修复。沿用 `F6-GENSHIN-STARRAIL-STUTTER-20261201.md` 的同场景、绑定加载身份的验收，不用 ZZZ 的 200 FPS 目标替代这两款游戏的验收。

## Gemini 复审追加：`259cc444`（2026-12-01）

- **A 成立：原发布版的通用 CPU 审计会漏源帧。** `259cc444` 的 `OptiScaler/hooks/FG_Hooks.cpp:1995` 仅在 `willPresent && !state.externalFrameGeneration && This == state.currentFGSwapchain` 时发布 `HookCpuTimingEnabled` 并汇出通用窗口。外部 FG（含 6× ASI）会被排除；关闭 FG 后未走当前 FG swapchain 的对照局也会缺少通用 `ExecuteCommandLists`、`Dx11Context*`、`InputHealthDebugLog` 数据。缺样不是零耗时。当前工作树的修复见下方「A 实施」。
- **B 不成立，不改。** `OptiScaler/with_dx12/dx11_with_dx12.h:45` 的 `InputReadMutex` 是 `inline static std::recursive_mutex`，所有实例共用。`BindUpscalerContext` 在同一把锁内变更 `bindingGeneration` 和 `observedChanges`，设备重建也不产生另一把锁；无需改原子或改成实例计数。
- **其余不重做。** #7 健康日志限流通过；#6a 与 `60ab9983` 是按需观测，未裁剪 RTTI／Execute 回调或改变 DX11 跨 context 排序；#6b 暂无实际启用全部 late hooks 的证据。等实机有可比数据再决定是否削减热路径，不重做 ZZMI、HoYoShade BeforeSR 或 CPU 表。

### 接手与验收

1. 定向覆盖内置 FG、外部 FG、关闭 FG 三种真实主源 Present：通用开关能生效、每源帧只进入一次发布逻辑，日志仍按窗口聚合；`DXGI_PRESENT_TEST`、非主链和内部／代理或 SDK 输出重复 Present 不发布。覆盖 `Present`／`Present1`，确认默认仍关闭、崩铁专用行不扩大。跑 `HookCpuTiming`、`HookTimingPublication`、`SourcePresent` 及相关 Present 路由测试。
2. `259cc444` 的 13 套定向测试和 2 项日志工具测试已通过，详见 `F6-GENSHIN-STARRAIL-STUTTER-20261201.md` 的发布回执。复审时，安装已被包含该提交及 ZZMI 后续修复的 `98f51e50` 替代；当时逐一核对 `local/F6-ASI` 和回执列出的缓存共 10 个路径，DLL／ASI SHA256 均符合 `F6-ZZZ-CPU-AUDIT-20261201.md` 的配对回执。`98f51e50` 仍存在 A。若发修复版，保留该配对的改动并重新校验新旧指纹，不用旧通用版覆盖；如占用，整对留在 Lib，不单挂 `.next`。
3. 构建、部署、实际加载和实机帧率分开验收。报告固定场景平均源 FPS、P95／P99 帧间隔、CPU 调用墙钟、明确的 CPU 等待，以及 GPU 队列／执行耗时；将首跑或切场景尖峰单列。原神 **23.91**、崩铁 **33.28** 平均源 FPS 只属于旧基线。

### A 实施（仅源码，未部署）

- 通用开关和窗口汇出移到已登记的游戏源 Present：普通 DXGI wrapper（含内置／外部／关闭 FG）、DX11-w-DX12 外层 wrapper、没有外层 wrapper 的主 FG 代理，以及 Vulkan-w-DX12 的 Vulkan 源端。排除 TEST、非主 swapchain 和内部输出；诊断所有权单独防重入，不改帧时钟或渲染所有权。原生 Vulkan 不新增采样入口，崩铁专用统计保留原 FG 门控。
- 当前 `f6-rewrite` 未含隔离发布提交 `259cc444`，同步了其中已有的 Execute／DX11 context／输入健康采样与测试；没有重做 #7、B、ZZMI、BeforeSR 或 CPU 表。`HookCpuTiming` 仍默认关闭。
- `SourcePresent`、`HookCpuTiming`、`HookTimingPublication`、`InputHealthLog`、`Dx11ContextRebindWarp`、`HookCpuProcessOverride` 六套通过。另通过 FG SDK Present、FG source scheduling、FG Reflex ownership 和 interop swapchain 四项验证。七个改动生产编译单元的 MSVC 语法检查无编译错误；快测脚本因 `VSApplicationInsights` 临时目录残留而返回非零。未构建链接配对、未部署、未跑实机。
