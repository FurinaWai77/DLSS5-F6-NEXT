# 2026-12-01 原神与崩铁卡顿取证

## 平均帧基线：区分 CPU 工作、节拍等待与 GPU 区间

两列分别取下文两个稳态窗口：北京时间，左闭右开。数据是实际运行配置的描述，不是两个游戏间的性能 A/B。帧耗时为 FG 源 Present 间隔；平均源 FPS = 1000 / 间隔算术平均值，不是逐帧 FPS 平均，也不是屏幕扫描输出。主结果保留所有尖峰。

| 指标（时间单位 ms；均值 / P95） | 原神 19:25:00–19:26:35 | 崩铁 19:33:00–19:37:00 |
|---|---:|---:|
| 源帧耗时；平均源 FPS | 41.83 / 48.89；23.91 FPS，2271 帧 | 30.04 / 34.08；33.28 FPS，7988 帧 |
| 源帧 P99；>50 ms / >100 ms 帧数 | 72.01；91 / 9 | 52.54；89 / 3 |
| Reflex 有效、去重报告 GPU active | 35.57 / 38.60，170 份 | 25.23 / 27.77，428 份 |
| NR 完成队列区间：总计 | 19.73 / 23.72，36 份 | 13.41 / 16.47，124 份 |
| 其中：模型；resolve | 15.32 / 20.11；3.85 / 7.19 | 11.39 / 14.33；1.54 / 2.72 |
| CPU 日志边界：DX11 Evaluate 入口 → 紧随的 FG StartNewFrame | 6.14 / 9.33，2269 对 | 7.53 / 12.37，7598 对 |
| CPU 节拍：SDK Present 调用；Reflex Sleep 调用 | 7.04 / 24.42；19.08 / 28.26，19 份 | 7.40 / 15.91；10.48 / 21.99，46 份 |

GPU active 要求报告与 active 均有效，以报告帧、设备代际和起止戳去重。NR 分区是同次录制的 GPU 区间，并非排他的 GPU 忙时。CPU 日志边界仅按相邻入口配对、不是线程运行时间、也不等于纯 SR；未成功配对者不填零。节拍只取 FG 活动且 SDK 调用已知的样本（均为已应用 5 个生成帧），不把等待当作 CPU 算力消耗。以上各行采样频率和时钟不同，不相加、不相减推导“游戏 CPU”。

**平均帧方向：** 单独剔除 >100 ms 的源帧仅作敏感性检查，均值仍分别为 41.30 和 30.01 ms；只修大卡不足以提升稳态吞吐。两局均先追 NR 模型的重复 GPU 工作，原神另追 resolve；CPU 侧按同线程拆 Evaluate 入口至 StartNewFrame 内的资源准备、provider 调用和提交，另列节拍。固定场景、画质、模型、FG 倍率和菜单状态，用平均源 FPS、GPU active、NR 分区和 CPU 分段检验收益，P95 及长帧数作独立门槛。

## 原神：启动、MOD 生效和普通运行的长帧不是同一个问题

会话 `20261201-192315_YuanShen_91464`，PID `91464`，实际加载 `10dc52c5`；会话 DLL 路径核对 SHA256 `1FC9C43194F492D649F22B475E9FA5B952E68CAB51B547E011D53A1B60AF2D6D`。数据来自该会话的 `opti-configured-784CEF0274B47D8E-OptiScaler.log`，时间均为北京时间。以下为调用线程墙钟，不是 GPU 独占时间；嵌套项不可相加。

| 时间 | 实测 | 结论与证据边界 |
|---|---|---|
| 19:23:52–59 | `srEvaluate` 6631.8 ms，内层 `srProviderEvaluate` 6259.7 ms，`srNrBefore` 78.1 ms | 首次 SR provider 调用是启动大卡的主要已知区间，内部原因未知。 |
| 19:25:28 | 源间隔 438.9 ms；`interopPresent` 396.7 → `nativeCopyInclusive` 394.5 → `nativeProducer` 394.5 ms | 同刻 GIMI 请求 3 应用完成，距内层结束约 35 µs。`nativeProducer` 包住 `OnFGPresent`，不是具体深度算法的计时。包解析已在 worker；尚不能区分状态保存、`BuildSession` 设备准备和发布各占多少。 |
| 19:26:31 / 19:26:33 | FG Present 157.4 ms（SDK Present 157.3 ms）；另一次 SR 准备 69.3 ms（信号提交 69.2 ms） | 有独立于 MOD 切换的长帧；提交耗时不证明在 CPU 等待某个 fence。 |

19:25:00 至 19:26:35（不含结束点），2271 个源帧，中位 41.21 ms、P95 48.89 ms，9 帧超过 100 ms。复测用切包分段定位旧状态保存、设备资源创建与发布；不要按外层名称归因或移除真实退休同步。

## 崩铁：首次 NR 层准备阻断，不是原神的首次 SR Evaluate

会话 `20261201-192840_StarRail.exe_110864`，PID `110864`，以会话内完整 `diagnostics/hkrpg_bilibili/OptiScaler.log`（45,276,744 字节）为准，而非 16 MiB 裁剪件。启动行确认 `10dc52c5`，该游戏缓存 DLL 当前 SHA256 与上文相同。

| 时间 | 实测 | 定位 |
|---|---|---|
| 19:28:51–56 | 首次 NR dispatch 的源间隔 5340.3 ms；`interopPresent` 5316.5 → `nrPresentInclusive` 5309.6 → `ModelLoop` 5294.55 → `Layer` 5294.52 ms | R835 `stage=2` 的 CPU 包含及排他墙钟均为 5294.52 ms；`stage=3`（ProviderCall）计数 0、`modelCallsThisDispatch=0`，空间打包已记录但最终 resolve 未记录，`model_result=0xBAD00000`、`ran=false`。这次未进入计数的模型 Evaluate，不是 GPU 用了 5.3 秒。 |
| 19:29:36 | 源间隔 2580.7 ms，`presentOutsideUnknown` 2574.5 ms | 几乎整个长间隔在两次 Present 调用之间、现有探针未覆盖的范围，不能据此归因于 FG SDK 或 NR。 |
| 19:33:00–19:37:00 | 7988 个源帧，中位 29.83 ms、P95 34.08 ms，3 帧超过 100 ms | 稳态有偶发尖峰，但没有持续重复首帧的 5 秒级阻断。 |
| 19:37:23–27 | 出现 711、1102、1067 ms 的源间隔；19:37:24 有 `presentOutsideUnknown` 1084.0 ms；19:37:23 的节拍样本 `fg_active=false`，SDK Present 1.18 ms | 已接近会话收尾，单列，不拿失活阶段当成稳态 FG 性能。 |

**仍需复测：** 按实机提交 `10dc52c5` 的 `DlssNrCadenceLedger.h` 枚举解码。旧版从 Layer 到 ProviderCall 之间，尺寸转换失败和 FP8 `BeginDx12` 未就绪都可以提前退出；旧回执没有给出这次命中的分支。复测用首层分段区分转换、预览、权重状态与提前退出。全局还观察到 61 次外层 DX11 CreateFeature 完成记录；次数不能证明每次都造成可见卡顿，不据此引入 SR 对象池。

## 修复与复测口径

- **稳态 SR CPU：** 同一强持有的 DX11 immediate context 不再重复查询 `Context4`；共享缓存仍每次检查绑定。D3D11 管线状态守卫改用栈；DX12 最多三个后处理 pass 不再为临时容器分配，保留原顺序；正常返回只恢复一次输出参数。普通帧 `CallerCPU window` 按线程报告调用数与墙钟和／均值；`cpu_wait`（如 allocator fence、Reflex Sleep）、驱动／SDK 调用和包含子阶段的调用分别统计。`srFirstVendorEvaluate` 与 `srVendorEvaluate` 区分同 feature 首次、随后实际 DLSS 调用，不把外层后处理或参数准备算进闭源调用，也不伪造预跑帧。原神历史 6.26 s 仍只是 provider 边界，不是本次已修复的阻断。
- **崩铁 FP8 启动：** 同局确认实际预设 24 / 权重集 6。旧版确实会在首个 Layer 同线程读权重、分配和提交私有 COPY 队列；5.29 s 尚不能细分为哪一步，尺寸转换 PSO 也在旧 Layer 内。本版在真实 DX12 NR feature 创建前按设备／所选预设／权重目录启动一次后台准备；源线程不读盘、不等待 COPY fence。全部所需权重可用前，不录可被丢弃的模型前缀、层缩放或模型预览，不发表旧帧或普通预设代替。实有 COPY `fence==1` 后才允许 Evaluate，未证明完成的上传保留；录制 token 继续独立持有目标权重供真实模型队列退休。`F6 NR FP8 preparation` 中 `retire_worker_ms` 是后台线程等待／检查窗口，不算源线程阻断；`F6 NR first layer` 增加尺寸转换、预览、arm 和退出点。实机另量首次有效 NR 出图时间、这之前的源帧流畅度和超长帧，不能用“先跳模型”宣称首张 NR 提前。
- **稳态 NR GPU：** 两局启动记录为一层，原神模型输入 1584×992（预设 1），崩铁 1408×880（预设 24）；有效首批回执均是该层 1 次实际调用。原神稳态 `resolve_ms` 的 36 份有效总区间中有 33 份场景历史子区间，均值 **2.374 ms**、P95 **4.390 ms**，不能把整个 3.85 ms 归给 resolve shader。可直接写 UAV 时路径已避免回拷；保留成对解包、跨 API 输出交付和当前帧历史。新增 `F6 NR GPU resolve detail`，在原 `首3/每64` 的同录制采样内拆前置工作、resolve dispatch 与非 UAV 目标回拷，场景历史另列；缺项不补零。不改模型次数、尺寸、预设、画面或同步，不将本版宣称为 GPU 加速。
- **GIMI 切包：** 独立 release 工作树的 `F6 MI apply timing` 按修订和捕获代际区分 worker 排队／准备、旧状态保存、构建（准入、设备所有者、资源和 shader、sidecar）、发布。`sidecar save` 单列实际保存调用；没有调整包的准备线程、提交顺序、资源预算或失败后的旧会话保留。待抓同一请求的分段数据再决定搬哪一步。
- **实机验收：** 各游戏用固定机位、场景、画质、FG 倍率、MOD／滤镜与 NR 模型，基线和候选各三段、每段至少 60 秒。报告平均源 FPS、P50／P95／P99、CPU 调用／显式等待、GPU active 与同录制分区；启动、切包单独各测冷暖并列 >50／100 ms 数。各自核对 PID、会话记录的加载版本与配对 SHA256；构建和部署均不代表帧率、画面或卡顿已验收。

复测工具：`python -B tools/runtime/Measure-F6PresentWindows.py <会话单个日志> --pid <PID> --commit <加载提交> --window 19:33:00 19:34:00`。Present flags 按十六进制解析，崩铁的 `0x200` 计入、`DXGI_PRESENT_TEST` 排除。遇不到源 Present 记录时不从 FG 倍率推算。CPU 5 s 窗口按导出时刻入选，边界可能包含窗外样本；调用均值按调用数加权，不从窗口均值推导 CPU P95。GPU 样本在观察到真实 fence 完成时入选，resolve 分项和场景历史仍是总区间的子集，前置阶段可能包含提前运行的重构，不能与其它子区间直接相加。

## 追加交接：通用 CPU 路径

处置 `F6-COMMON-CPU-AUDIT-HANDOFF-20261201.md` 中的 #6a、#6b、#7 与 `60ab9983`，使用隔离发布提交 `259cc444`，不在主工作树混入其他会话的 DX11 输出拷贝、NR profiling 或 GIMI 工作。

| 项目 | 本轮处置 | 实机验收 |
|---|---|---|
| #6a 通用 Execute | 保留两条首提交通知、现有门控、实际调用恰好一次及所有前后通知。新增默认关闭的 `F6 common CPU audit`，按 `tracking_off/on` 分别累计调用数并抽样实际原生 API 和外层回调墙钟；guide 的票据命中按调用计，preview 的非零票据仅按抽样检查。没有改 RTTI／缓存或 HoYoShade 批次。 | 固定条件对比门控两路、source notice、guide、preview 参与与各段墙钟；高频进入不代表每次均命中 guide 或 preview。 |
| #6b 根签名恢复 | 未改逻辑、默认或开关。当前没证据能把三项默认关闭的 late restore 归为已安装的热钩子。 | 只在真实开关启用、setter 命中且可验证锁争用时另测。 |
| #7 OptiInput 健康日志 | 只由临时 mode／polling 变化触发的 Debug 最多每秒发一条，`foldedModePoll` 报合并次数；首报、窗口／焦点／附着等真实状态变化、原心跳和独立 Warn 保留。关闭 Debug 不准备 Debug 日志的前台窗口信息；不改变输入处理。 | 固定 `LogLevel`、菜单状态和输入回放，比同窗健康行数、合并数、`InputHealthDebugLog` 的抽样调用墙钟。构造压力回放中 750 次变化对应 3 条摘要、折叠 747 次；不是实机 FPS 数据。 |
| `60ab9983` 跨 DX11 context | 记录实际切换尝试／成功、低频身份与绑定代际、旧 context 的真实 Signal／Flush 及新 context 的 GPU Wait 入队 API。相同 context 保持原快路径；拒绝不发布，真实队列顺序不变。 | 分开看稳定窗口与换场景／切包；同一 context 此路径的 Flush 应为零。GPU Wait 入队墙钟不等于 CPU 等 fence。 |

用已经存在的进程级 `OPTISCALER_HOOK_CPU_TIMING=1` 在单独的诊断局启用，共用自有 FG 源 Present 的汇出，不改用户配置。审查行按线程／项目／路径累计；工具只在同窗中至少有两份且时基一致时报告观察区间的差量，没有样本或无完整区间不填零。`wall` 是抽样线程墙钟，`original` 是被保存的原生 API 墙钟，`wrapper` 包含回调，嵌套指标不相加。默认关闭的正常局用于对比平均源 FPS，开启统计的诊断局用于定位调用开销。

旧稳态窗口可复现的输入健康 Debug 行数为原神 **2206**、崩铁 **348**；两局都没有新版的抽样日志调用耗时，不能从行数倒推毫秒。两款游戏单独比较，不以原神的日志频率代替崩铁的输入路径。

## 构建与部署

- 独立发布工作树 `f6-release-gs-sr-20261201`：标准 Release x64 `259cc444b8094af4f0edb92b2e55cc9a6bee8817`，以已部署的 `94d00c72` 为祖先，保留其 ZZMI／BeforeSR 与 CPU 表。五个追加改动编译单元语法快测、同提交 13 个定向套件和主工作树的两个日志统计测试通过；未声称全量回归。
- `OptiScaler.dll` SHA256 `C22386B94B9757E19168AF4461BE551D78BB15DA108C7A8DC9B8206088C16995`；`F6Mod.asi` SHA256 `126EAF3D014FBDB409A10645D0112E95D7FCB37EFB8A2AFCAD5A5D4A6C16BCF7`，导出 `F6ModGetApiV7`。构建回执 `build/f6-lib-release-259cc444-8c9c2cca5dfa/release-receipt.json`（发布工作树内）。
- `local/F6-ASI` 原位部署回执状态 `DEPLOYED_PAIR_IN_PLACE`；复核安装和缓存共 10 个路径的 SHA256，无 `.next`，未改 profiles。部署回执 `build/f6-lib-pair-20261201T125211377Z-ff03349eae1242ec92cc41930c3e03f4/deployment-receipt.json`（发布工作树内）。
- 新进程加载、画面和实机性能尚未验证。旧基线仍为原神 23.91、崩铁 33.28 平均源 FPS；不把旧日志、WARP 或已部署状态当成候选实测。原神优先复测首次 SR 与切包，崩铁优先复测首次有效 FP8 NR 和此前长帧，两款再分别对比稳态三段数据。
