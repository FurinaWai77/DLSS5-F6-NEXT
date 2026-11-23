# F6 两场实测后的执行计划（2026-11-15，UTC+08）

给下一执行模型的续接点。此前的结构、部署和验收边界继续适用；先读 [AGENTS.md](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/AGENTS.md)、[11 月 15 日交接快照](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/docs/F6-HANDOFF-20261115.md)，再按本文执行。本文不是部署回执。调查只读取源码和日志并封存证据；未修改产品代码、未构建／部署、未操作游戏。当前主会话的三个 Sol high 只读子智能体已关闭。

## 1. 已锁定的基线

- F6 源码 `d23dc03df0fd965dedc50a2f094a8f85454c3efc`；既有安装 DLL 磁盘 SHA256 `B5734531228320FA2610CE14E9E48B0401AA7F7E85DA4CF440F6E2F1FAE9F515`，历史产品标记 `e4d535c`。外桥工作树 `f30747cdfba45b53c592b596a28e9e65ccbe68e4`；既有安装桥磁盘 SHA256 `3380716A4BCD3870562CB21C6F2476726D1163703468D31C3592671F47C1BA2F`。磁盘证据不是进程内映像哈希。
- 不触碰已有未提交的 `CURRENT-STATE.md`、`F6-HANDOFF.md`、`F6-STATUS.md`、`F6-HANDOFF-20261115.md`、`Invoke-ExactGameEntry.ps1` 和 `pelican_bicycle.html` 的既有内容。开发前重新看状态；不用 reset／checkout 覆盖并发改动，代码保存点与文档身份分开。
- 两场日志已封存于 [build/manual-ab-20261115](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/manual-ab-20261115)。这些是用户场次，不是对两种组合在同一稳态场景、同设置下的性能 A/B。

| 场次 | 实际证据 | 尚无证据 |
|---|---|---|
| FSR + F6，无 ReShade；PID **196688**，09:01–09:02 | [F6 日志:1](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/manual-ab-20261115/opti-196688.log:1) 确认加载 `e4d535c`。同 PID [桥日志:2](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/manual-ab-20261115/bridge-196688.log:2) 记录系统工厂安装、成功创建观察、ForHwnd。该桥日志无 `draw_hook_active`／`draw_indexed_hook_active`、FSR 候选或 `DISPATCH_OK`；F6 日志无外桥 DX11 NGX Init／Create／Evaluate。 | 哪个 device/context 真正执行了游戏 Draw、Observe 是否在该 context 挂成功；不能把“缺日志”直接指定为某一种 hook 失败。也不能把 SDK 自身加载 `_nvngx.dll` 当作外桥输入。 |
| FSR + F6 + ReShade；PID **270112**，08:52–08:58 | [F6 日志:17010](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/manual-ab-20261115/opti-270112.log:17010) DX11 NGX Init 成功，17037–17038 创建 DLSS w/DX12，17694 到 157080 有 Evaluate。[ReShade 日志](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/manual-ab-20261115/reshade-270112.log) 记录 ReShade 6.8.0.2155，166–167 有 MXAO 编译；F6 144201 记录 MXAO 已选中。 | F6 头部因日志上限被截断，缺编译标记；同 PID 桥原始日志已覆盖。不能借 196688 的桥日志，也不能据磁盘 SHA 声称本局加载内容已证实。 |

PID270112 中进一步确定：

1. [18169–18172](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/manual-ab-20261115/opti-270112.log:18169)：设备域探针接受了真实 D3D11 runtime；BeforeSR `color-transfer-unknown-or-hdr`、`sdr=false`、`techniques=0`、`depth_binding_at_render=not-observed`。保留的 8 条 stage decision 全是该拒因。后续 association 报表的 `match=not-reached` 是没执行，不是 association 已验证失败；MXAO 编译／选中也不代表执行或采样到深度。
2. [133632](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/manual-ab-20261115/opti-270112.log:133632)：持续保留关闭时 `Requested/Active/Recorded=false`、`not-requested`，NR 模型仍 `success`。[155599–155600](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/manual-ab-20261115/opti-270112.log:155599)：重新开启后历史发布／融合恢复、`completed=reset=3599`、`awaitingReset=0`。这次不把旧 token blocker 当根因；开关关掉后仍有轻微残影是用户观察，不归因给已关闭的 F6 历史融合。
3. [157100–157102](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/manual-ab-20261115/opti-270112.log:157100)：已完成 NR `sampleDispatch=3648` 的一次采样，跨度 **25.9912 ms**，model 约 **21.4 ms**、history **3.1396 ms**，同录制且有实际 fence；不是 GPU 独占时间或全局分布。[157113](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/manual-ab-20261115/opti-270112.log:157113)：Reflex **frame3646** 的 queue/range 60.635 ms 内含 37.395 ms GPU span；同报告内 queue start→GPU start 为 23.240 ms，`physical_queue`／`display_owner` 未知。不可将两个独立编号相减拼成同帧物理成本，也不可把 60.635 ms 全算为排队或完整含 FG 的显示延迟。

## 2. 执行顺序与停判条件

### P0：无 ReShade 的桥 → NGX，把接入从 ReShade 有无中解耦

**先复现，后改路由。** 复用外桥 `CreateRouteIntegrationTest` 和既有 F6 + 桥混合硬件宿主；不要重跑无变化的整套。新增一个与本局相邻的负控：设备／即时 context 在桥观察前已创建，再经过真实 ForHwnd 并从该 context Draw。它不同于上一轮“仅提前缓存 factory 地址”的测试。并覆盖桥先/F6 先、native DX11 和受支持的 wrapper、两种 Draw 入口；比较同一实际 context 的安装结果、候选计数和已写像素。仅在已观察到漏接路径时改生产代码。

- 最短链：工厂调用成功 → **实际执行 context** → `Draw/DrawIndexed` → FSR 形状/IL2CPP 实例代次 → provider 模块 → NGX Init/Create/Evaluate → 实际当帧输出。在这几个边界加按状态变化或低频的证据（device/context 同一身份、provider 模块和构建标、派发结果），不要记逐帧大日志。桥工厂报 `hooked` 不是 context 安装成功；F6 的“未检测到 DLSS”检查当前 feature 是否就绪，不证明进程没加载 NGX。
- 源码：[外桥 `observe_created_device`](D:/CODE/DLSS5_NEXT-workers/fsr-bridge-sync-20261114/Dx11FsrBridge/Dx11FsrBridge.cpp:15117) 观察成功创建的返回对象，[ForHwnd](D:/CODE/DLSS5_NEXT-workers/fsr-bridge-sync-20261114/Dx11FsrBridge/Dx11FsrBridge.cpp:15311) 只记录/接管 swapchain；本局已见两者发生，但未对齐所用 context。优先证伪“游戏 context 未被观察或比桥先创建”及“观察的是包装层／其他设备”。若证实，选择唯一、可重复且有类型来源的加入边界（例如成功的 DX11 swapchain 从其实际 device 定位 immediate context），复用同一个观察入口；不加第二套 Draw 逻辑、全局 Draw detour、轮询或 F6 内部 FSR 捕获。**如果新探针显示已到 Draw，转查 FSR/IL2CPP 资格；已经到派发才追 provider。**
- 若最终落到 provider，对比首次绑定真实 DLL 的 Init／Create／Evaluate 地址归属、F6 是否在首绑前就绪、`EnableDlssInputs` 入口状态。不通过改用户 INI/选择纠正。若复现 F6 返回 NGX Success 但没写输出，先用哨兵像素负控，再做仅外桥显式协商的当帧输出回执；不改无关调用者的 NGX ABI，不以旧帧冒充本帧。
- **离线通过门**：旧代码特定用例失败、新代码通过，两个加载顺序无重复处理，无 ReShade 时有实际当帧写出；桥若有修改，验证 NGX ON 与 OFF。**实机通过门**：用户自然开启无 ReShade 场，同 PID 的桥和 F6 日志贯通至运行时 SR 有效输出，加上用户清晰度确认。未证明桥独立缺陷，不扩大到独立仓库改版；如确需改桥，在其既有工作树单独保存和验证，不默认推送或发布。

### P1：ReShade / MXAO，按拒绝顺序恢复颜色与深度

1. [DX11→DX12 BeforeSR](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/upscalers/IFeature_Dx11wDx12.cpp:869) 当前 `sdr` 把 provider NGX flags 和全局**输出**色彩空间合并成单一布尔；[`RenderStage`](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/integration/HoYoShade.cpp:3856) 在自然 runtime 关联及深度处理前拒绝。本轮只确定拒绝点，没确定是缺声明、有效 flags 被改写，还是实际 HDR。先采同一评估的原/有效 flags、实际 Source.Color 的格式和 view、来源可证明的 transfer、active rect；拆出独立拒因。自然 backbuffer 只负责关联，不提供 SR 输入 transfer 证明。
2. 若复现已知输入被错误拒绝，**统一成一个 frame-scoped 输入契约**，从真实外桥/NGX producer 经过现有 `SharedInputRead` 到 stage；收敛重复身份判断，不从 UNORM、DXGI 输出或 `IsHDR` 缺位猜来源颜色。不伪造 `sdr=true`、不去掉 HDR/unknown 拒绝、不强改桥 HDR 选项。若真实输入是目前 pinned ReShade API20 不支持的格式/传递域，先验证受支持的颜色端点与像素，再决定是否需要独立 HDR 设计；不要靠静默退回 Present 改变用户所选 BeforeSR。
3. 颜色准入后再追 runtime 唯一关联 → [`Depth::FromBridge`](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/integration/HoYoShadeBridgeDepth.h:25) → `Depth::Semantics::Project` → `Depth::Prepare`/`DEPTH`/`bufready_depth` → LAUNCHPAD/MXAO 实际渲染。以同一 producer、frame/generation、active rect、depth format/direction、queue/fence 查缺；没有合约不读，不借旧帧。避免因 BeforeSR 拒绝而保留上一帧深度或谎报滤镜执行。
4. **离线通过门**：复用 [pinned ReShade 真核宿主](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/integration/tests/before-sr/run.ps1) 的 `color` / `depth` / `launchpad` 加本局负控；用有效/缺深度、反向 Z、异设备/代次、非支持格式验证实际像素与 readiness，不是只看菜单或编译。**实机通过门**：同 PID 的 BeforeSR 渲染、深度绑定和生产者读者退休可关联；MXAO 在用户实测有正确遮蔽和轮廓，无重复叠加。深度、NR/FG 调试预览是独立验收项。

### P2：分开修持续历史错代与关闭后残影

- **开启时的确定缺陷**：[长历史](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/shaders/dlssnr/precompile/dlssnr_detail_history.hlsli:373) 把各通道残差的出生 RGB 放 `t3.rgb`；[短稳定器](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/shaders/dlssnr/precompile/dlssnr_detail_history.hlsli:446) 以该 RGB 当上一帧 `oldRaw`，与 `t6` 的上一帧稳定残差混代。修正采样契约：短稳定器应使用与其残差**同代发布**的上一源帧 raw RGB，长历史保留出生指纹；保留同帧深度、遮挡、motion 足迹和失效条件。优先复用生命周期吻合的已有存储；若不得不增加 optional payload，只在短稳定开启时分配并量化增量，不扩 slot/pool，不加跨队列等待。维护单一发布、取消与退休所有者；尺寸/参数切换、退出和设备重建不继承旧代。
- **先加会红的像素用例**：三帧逐步变光，长残差继续携带且出生色与相邻帧色分离；另测相邻帧突变、遮挡/跨深度、尺寸重建、关闭→开启。`NrDetailHistoryWarp` 检查实际生产 HLSL，`NrDetailHistoryRuntime` 验证发布/队列/fence/Reset，`NrDetailContinuity` 验证连续性。分别测试总开关关闭和仅长历史长度/强度为零；后者可能有独立短稳定。不要靠整体降强度、删除拒绝或强制逐帧 Reset 得到“没有拖影”。
- **关闭后的残影独立定位**：尽量复用现有密封预览/采集，在同一输入序列对照 SR 输出 → NR 原始模型输出（融合前）→ FG 基帧 → 实际生成帧。NR 求值和 SR/FG 不由持续开关关闭；不能从黑盒源码假定模型有或没有内部历史。[最终 Present 接线](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/shaders/dlssnr/DlssNr_GenshinPresentation.inl:219) 使用 earlier SR guides，metadata known 不证明 HUD/ReShade 后颜色逐像素对齐。先用 HUD+运动背景、位移滤镜做有/无对应的负控；只有证实错配才分离“源标识已知”和“最终画面 guides 对应已验证”，不静默切到另一个 NR 阶段，不把关功能当性能修复。

### P3：GPU 排队与 Reflex，仅做这次问题的可证伪测量

- 长期性能目标保持 **paused**。不恢复已搁置的 Execute/Reset 重写，不因为两场功能不同就宣称 T/P 提升。先利用现有 `Get-F6RunEvidence.ps1`／NR 分段 timestamps；自然新的有效场次才用既有只读 `Collect-F6DisplayTiming.ps1`、固定场景和相同 SR/NR/FG/预览状态。原始／生成／实际显示帧分别计数；报告中注明 PID、build、帧/报告实例、实际 queue/fence、时钟、有效样本、P50/P95；Reflex 及格线沿用用户给的 60 ms，与显示延迟分列，不补猜缺失样本。
- [Reflex 现有 `Split`](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/runtime/ReflexQueueTiming.h:11) 已会分同一报告的 before-GPU/设备 span，不重复造一个计时器。先查 UI 是否把 nested totals 当可相加分段，以及 [NativeLowLatency Present 兜底 marker](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/native/NativeLowLatency.cpp:438) 是否命中。缺 submit 时 Simulation/Submit 可能错分，不能证明这局有真实额外排队。若复现，既有 `ReflexQueueTiming`/report 测试加真实/估计/缺 endpoint/缺 submit 对照，区分估计和实测。只能在同帧时钟与真实 queue 归属证明后，才针对额外的 Wait/submit 或具体 pass 修复；不调整用户 Reflex/FG 配置或抹掉安全同步。

## 3. 交付闸门（不变）

1. **范围与人机分工**：F6 为主；允许对已证实的问题做有边界的重写、删旧功能、收敛状态，而不是继续堆补丁。核心设计与改动由执行主会话核实，只读 Sol 6.1 high 子智能体做定向检索/复核、给短结论和路径；不使用 DS，不回原会话派任务，不复用超 30 分钟的实例，做完及时关闭。并行读取互不依赖的证据，合并调用。
2. **后端与所有权**：保留 SR/NR/FG、DX11、DX12、DX11-w-DX12、Vulkan 原生及 Vulkan-w-DX12。公共接口变更查齐所有消费者并做定向相关回归。实际 queue/fence 完成以及资源/录制所需的成功 Reset 才能授权退休。保留原神外桥路线、星铁外部 `NgxFeatureCache.asi`、40 系 6× ASI 产品边界，不加回已删除的内部捕获/对象池。
3. **验证与部署**：每批把产品改动独立保存并先拿到定向回归和 Release x64 `build.ps1` 成功；涉及 HLSL 同步生产编译的字节码/绑定检查，记录是哪些测试和实际 compiler exit。不把共享回归跳过写成全过。确认产物标记、SHA256、字节数、mtime；用 [Deploy-F6.ps1](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/tools/runtime/Deploy-F6.ps1) 的既有 `-BuildId local/F6-ASI` 原位覆盖，核对文件 ID / 硬链接；打开文件被占用只写 `.next`，等待用户自行退出后再用同入口，不判进程、不强退、不建新 runtime/包装版本。桥只有在另有经验证的故障与候选时才用既有原位入口，显式指定真实桥 DLL，避免误用 F6 artifact。
4. **实机**：不启停/操控游戏，不改构建选择、CLI 配置、数据库、profiles/INI、ASI、ReShade core，不催测。新局先绑定本次 PID/日志起点、F6/桥实际标记，保留 A/B 两组原始日志，避免桥共用日志覆盖或 F6 截头；之后分别报告：已构建、已部署/待替换、实机加载、SR/NR/FG 与 MXAO 画面、显示 FPS/延迟。离线通过与实机通过不能互代。

**下一步立即做 P0 的负控复现。** 并行只读准备 P1 输入契约检查与 P2 三帧测试设计；若 P0 在限定宿主内不能复现或只能定位到某一阶段，留下该证据退出该分支，继续 P1/P2 能验证的工作，不循环改工厂 hook 等待游戏。本文不授权启动游戏或恢复暂停的目标。
