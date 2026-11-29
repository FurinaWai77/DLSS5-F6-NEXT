# F6 实机根因与修复交接（给 Astra）

- **日期**：2026-11-24
- **工作区**：`D:\CODE\DLSS5_NEXT-workers\f6-rewrite`（分支 `audit/f6-perf-hardening-20261123`，`HEAD = 0db5440`，工作树含上一轮性能优化未提交改动）
- **版本证据**：两局日志记录 `OptiScaler v0.1.29-final (0db5440)`。本轮读回 `build/out/OptiScaler.dll` 和两游戏会话所指的 `OptiRuntime/784CEF0274B47D8E/OptiScaler.dll`，三处磁盘 SHA256 均为 `F7C17F02DE6D69F1C941AC48E23B6E31EE2E2C7291DDDB6D2050D5DAF0AAA739`。会话未记录进程内模块哈希。
- **协作约定**：严格遵守仓库 [AGENTS.md](../AGENTS.md)（四后端语义闭合、真实 GPU fence 退休契约、定向快测优先、未经用户明确要求不部署/不改启动器配置）。

---

## 一、可回溯实机日志索引

| 游戏 | PID | 会话时间（北京时间） | 主日志与摘要路径 | 本局已验证状态 |
| :--- | :--- | :--- | :--- | :--- |
| 原神 (`YuanShen.exe`) | `132036` | `17:00:45`–`17:04:54` | [opti-configured-784CEF0274B47D8E-OptiScaler.log](file:///D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/log/sessions/20261124-170045_YuanShen_132036/opti-configured-784CEF0274B47D8E-OptiScaler.log)（166,234 行）<br>[digest.txt](file:///D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/log/sessions/20261124-170045_YuanShen_132036/digest.txt)<br>[cfg-784CEF0274B47D8E-OptiScaler.ini](file:///D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/log/sessions/20261124-170045_YuanShen_132036/cfg-784CEF0274B47D8E-OptiScaler.ini) | 奥黛塔本局观察稳定；沃佳妮察上半身可见闪烁，部件提交比例见第二节；GPU 前时间显示不清晰 |
| 崩铁 (`StarRail.exe`) | `209184` | `17:05:07`–`17:07:03` | [opti-configured-784CEF0274B47D8E-OptiScaler.log](file:///D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/log/sessions/20261124-170507_StarRail_209184/opti-configured-784CEF0274B47D8E-OptiScaler.log)（78,610 行）<br>[digest.txt](file:///D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/log/sessions/20261124-170507_StarRail_209184/digest.txt)<br>[shade-ReShade.log](file:///D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/log/sessions/20261124-170507_StarRail_209184/shade-ReShade.log)<br>[cfg-784CEF0274B47D8E-OptiScaler.ini](file:///D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/log/sessions/20261124-170507_StarRail_209184/cfg-784CEF0274B47D8E-OptiScaler.ini) | 物理帧 UI 复用生效；进场存在长帧；进入大世界后日志在 17:06:45.604 截断，17:07:02 记录 Application Hang（事件 1002） |

*(注：上一轮已修并经本局验证有效的改动——`GimiRuntime` `ownerMutex` 降竞争与 `MenuOverlayDx` `PhysicalUiReuseCache`——请继续保留，不要回退。)*

---

## 二、审查决议与实施顺序

六路 GPT-6.2 Sol 只读核查两局原始日志、Mod、现有测试和当前工作树。以下为主会话复核后的修复计划。表中“奥黛塔稳定”和“沃佳妮察闪烁”来自本局画面反馈；日志统计粒度为 draw 或采样窗口。上一轮已交付的 MI 锁粒度和物理帧 UI 复用均应保留。

### P0-1 崩铁进大世界挂起

**定位。** Windows Application 事件 1002、记录 18498 明确对应 PID 209184，时间为 17:07:02。源帧 1902 的 SDK Present 已返回成功（17:06:45.550554），随后 UpdateTarget、Deactivate 与异步物理 Present 重叠。最后一条 LocalPresent 是 .553914。主线程等待 interop copy fence 1911 用了 36.034 ms，Resize 于 .604666 结束，耗时 53.026 ms，原生返回成功、FG 子链跳过。L78609 的 `caller_role=0 target=3` 表示 Unknown/Preserve，记录位置在 Resolve **之前**；L78610 截断于 `provider_fl`。源日志与归档同为 7,426,326 字节且末行相同。8,865.516 ms 的 `presentOutsideUnknown` 跨越两次 Present，仅界定未覆盖的墙钟区间。实际发生阻塞的线程和调用仍待挂起栈或成对调用记录确定。

1. **先修三个延迟 API 的接收者。** 已由工厂认领的崩铁源包装器有 R807 生命周期契约；当前 `Preserve` 随 DLSS_on12 绑定从原生切到 provider，测试也编码了这个变化。把应用对源对象的 GetWaitable、SetMaximum 和 GetMaximum 绑定到同一原生接收者，覆盖调用者被分类为 Unknown 的源包装器入口；同时检查显式应用请求在原生不支持 WAITABLE 时的 provider 回退。保留无 WAITABLE 请求的拒绝语义、缺失对象的失败和 SDK 对自有子链的直接访问。记录方法、线程、包装器、最终接收者、返回结果或句柄标识，以验证 SR 绑定前后、FG Off 和 resize 后的身份。[路由](../OptiScaler/with_dx12/dx11_with_dx12_sc.cpp#L1091) · [选择策略](../OptiScaler/framegen/FrameLatencyOwnership.h#L16) · [实际方法的测试](../OptiScaler/hooks/tests/frame_latency_access.cpp#L170)
2. **再闭合同尺寸 resize 的挂起退休。** 两个 resize 入口共用一项准入判断。在变更原生缓冲前，核实本子链 owner，若有待处理 teardown，在现有生命周期串行化范围内推进该 owner 的退休；未完成则按现有可重试语义返回，设备丢失和隔离保留各自错误。正常等尺寸调用继续跳过 FG resize，真实尺寸变化继续走完整协议。client copy queue 与 SDK 物理输出 queue 在本局地址不同；只认可对应工作实际所属的 queue/fence 以及 provider 生命周期完成条件。覆盖两个 API 的健康跳过、退休未完成、完成后重试、真实换链和旧 owner。[ResizeBuffers](../OptiScaler/with_dx12/dx11_with_dx12_sc.cpp#L890) · [ResizeBuffers1](../OptiScaler/with_dx12/dx11_with_dx12_sc.cpp#L1213) · [DLSSG 退休](../OptiScaler/framegen/dlssg/DLSSG_Dx12_Lifetime.cpp#L535)
3. **单独验证隐藏链推进。** 首批保持 F5DS 隐藏 Present 的策略。对真实可见窗口同时记录源句柄等待、隐藏 Present 结果、原生 backbuffer index 与子链成功呈现。当 `DO_NOT_WAIT` 返回 `WAS_STILL_DRAWING` 时本次没有提交原生 flip；需要证明下一源帧仍能推进，再决定是否启用。挂起若重现，以同 PID 等待栈和最后一对方法入口/出口决定后续修复。[隐藏 Present](../OptiScaler/with_dx12/dx11_with_dx12_sc.cpp#L749)

### P0-2 沃佳妮察上半身回退

**定位。** PID 132036 的三个连续 600 帧区间各有 UpperbodyD 匹配 3,600、提交 1,800，AccessoryIB 匹配 3,000、skipOnly 1,500。同期 pipelineMiss 和 executionRefused 无增量。该计数不能区分“每帧半数 pass 失败”和“隔帧整组失败”。较早的 L65843 和 L65850 记录两部件在同一帧因 VB0 的 `resource-identity` 被拒，此时尚未查询 index window；同时其他部件也被拒。两行里的 object 是 VB。当前日志没有目标 IB 的完整键和驱逐记录，不能据此认定后续稳定区间也有相同的首个失败点。

1. **第一项交付是能区分两条路径的回放。** 在现有 raster admission 增加按部件、pass 和终止阶段汇总的计数；在失败及紧随的成功样本里限量记录相邻源帧、draw、VB 身份判定、IB 对象/内容代次/格式/offset/first/count、桶与驻留键、待准备队列结果。用现有 Vodyanitsa WARP 夹具按多个 pass 连续 draw 并跨 Present。若每帧固定某组 pass 失败，按 pass 的绑定与覆盖定位；若同桶出现交替精确键替换，再落缓存修复。[首个失败位置](../OptiScaler/mods/gimi/GimiRuntime.cpp#L4085) · [索引准备](../OptiScaler/mods/gimi/GimiRuntime.cpp#L3390)
2. **按首个失败位置改生产代码。** 同桶覆盖可以独立回放：固定四路、精确键优先、空位次之、满组有界替换；保留内容代次、设备/会话隔离、Present 准备与热路径容量上限。现有 Bucket 已包含混合步骤。回归覆盖冲突键预热后连续命中、满组、写入换代和 reset 后旧窗口拒绝。若 VB 身份先失败，则对同一 draw 核对 SO 写入、覆盖、流代次和资源身份失效原因，再修最早失效的生产者。任一方案均须保留对过期资源的拒绝。[身份构造](../OptiScaler/mods/gimi/GimiRuntime.cpp#L580)
3. **实机验收按部件和 pass。** 上半身 D 在符合条件的稳态 pass 持续提交，AccessoryIB 的对应 pass 正确抑制原版，A/B/F 和奥黛塔保持原有行为；用户观察沃佳妮察移动、角色切换均无回退。用同局逐帧计数确认画面结论。

**另列 Mermaid 尾部。** L150086 累计 1,868 次匹配、1,854 次执行拒绝、0 次提交。INI 中 917031 是纹理 7a7b1d1f 的 `filter_index`。t2/t4/t7 的失败已定位到条件的 metadata 查询。实际 DX11 getter 返回 null 时，现有实现已产生已知空槽和 -0.0，条件可继续。给 metadata 失败增加上下文/视图标签/资源代次/pin 原因；只在能证明绑定或已证明无候选的分支修正解析。用真实槽覆盖空、匹配后恢复、已绑定无匹配和失效未知四种情况，语言层继续区分已知空与未知。[条件求值](../OptiScaler/mods/gimi/GimiCommands.cpp#L534) · [实际元数据查询](../OptiScaler/mods/gimi/GimiRuntime.cpp#L2784)

### P1 崩铁进场停顿

| 修复项 | 本局能定位的成本 | 实施与验收 |
| --- | --- | --- |
| BeforeSR 冷启动与 ReShade 重绑 | 首次 1,404.866 ms Evaluate 中，L3172–3183 的 BeforeSR 占约 1,391.8 ms，ReShade 在同一 render TID 创建 runtime。第二次 L67734–67746 出现新 stream、旧 runtime 销毁、新 runtime 注册。17:05:57 的 MXAO 变体编译在约 8.45 s 的 Present 间隔结束后开始。 | 单列 EnsureNativeBinding 的创建、退休、等待及提交耗时，记录旧/新 stream、device、queue、尺寸、格式。核查产生新 stream 的原因；同一可信绑定复用，真正变更仍安全退休。按首次、重绑、稳态分别比较，worker 编译成本另计。[绑定条件](../OptiScaler/integration/HoYoShade.cpp#L1230) |
| FG 同后端暂时失去 SR 输入 | ChangeFeature 的 retire 设置 fgChanged 并清除已绑定后端，使既有 gap 保留路径失去资格。L66450 的 INVALID_CALL 发生在 SDK Present 前，此后确有 release Off、slFreeResources；约 5.55 s 后 L70211 的 SDK Present 为 402.895 ms。日志没有拆出该次调用内部的 CUBIN 分配耗时。 | 优先在既有切换状态中表达同 DX11 owner、同 DLSS_on12 目标、同 provider/queue/子链的一次有效重建。确认 retained Off 成功并清理旧标签后才放行可见源帧，以新输入和成功 Dispatch 恢复 FG。失败、被取代、换设备或换链走完整退休。验收临时缺输入期间能显示源帧、没有重复释放分配，真正换链仍等真实 fence。[FG 准入](../OptiScaler/framegen/dlssg/DLSSG_Dx12.cpp#L1319) |
| AutoExposure 与 XeFG 保存 | 配置为 auto，两个新 handle 首评估都触发缺曝光贴图的重建。每次创建重置运行时探测；切换分三次 Evaluate 推进。XeFG 保存涉及 DepthInverted、JitteredMV、HighResMV；最后一次保存尝试早于上述 1,404.866 ms 区间。 | 仅在 auto、同设备/来源/后端的后续创建复用已观测的曝光输入情况；显式选项优先，资源重新出现或身份变化时重新判定。覆盖首见缺失、重复创建、重新出现、显式 true/false 和跨设备隔离。独立按实际持久化值变化合并 XeFG 保存，保留首次必要写入和显式保存；计数并实测写盘跨度。[创建入口](../OptiScaler/inputs/NVNGX_DLSS_Dx11.cpp#L653) · [曝光判定](../OptiScaler/upscalers/IFeature_Dx11wDx12.cpp#L438) · [派生配置](../OptiScaler/upscalers/IFeature.cpp#L75) |

帧号跳变警告可在源 ordinal 连续、dispatch 水位落后三帧时出现。把源帧、最后 dispatch、暂停代次和下一次成功插帧一起记录；保留真实源帧断续后的历史清理，不把每条警告计为掉帧。

### P2 原神 GPU 前时间与外部 SR 计时

原神 Reflex 报告 311 条，GPU 前时间有效 307 条，中位 3.204 ms；崩铁 81 条中有效 79 条，中位 0.139 ms。两局均无有效 simulation/submit。两局都频繁出现队列起点等于报告起点。原神确有独立的图表问题：NR GPU 耗时被追加到 Reflex 轴右端，且标签用按字节的字符串宽度填充。实际可读性待目标宽度截图验证。[绘图代码](../OptiScaler/menu/menu_common.cpp#L2457)

1. 将 NR 绘为独立时长行，按实际翻译文本和数值测量标签宽度。覆盖 300/450 px、中英文、0.1/3/36 ms、缺失标记和开启 NR；同一 Reflex 样本切换 NR 后端点比例应一致。前排队、CPU 等待、SR/NR GPU 和 FG CPU 的来源分别标明，缺测显示不可用。
2. 外部 DX12 Evaluate 已录制 SR 起止时间戳。原神 L23016 的 BeforeSR 提示涉及 producer submit 权限。现有 DX12 双槽以录制标志触发读回，缺少该次 resolve 已在实际队列完成的证明。只有能将具体 command list 录制代次、实际提交 queue、该 queue 的频率和完成 fence 关联后才发布外部 SrGpu，并按完成条件复用槽位；无权威关联、reset、异队列或 fence pending 时保留缺测。不得在 Evaluate 内强制提交或等待。用延迟提交、reset 未提交、不同队列和完成后读取四种情况验证。[时间戳实现](../OptiScaler/gpu_time/GpuTime_Dx12.cpp#L70)

### 验证与交付

1. 第一批是崩铁源链所有权和两种 resize、原神按部件的失败计数与回放。分别形成可回退改动。第二批按原神实测首个失败位置修补，再处理 FG 保留、曝光与 BeforeSR 的独立成本。P2 的图表排布可单独验收；外部 SR 时间戳发布依赖实际队列退休证明。
2. 对应的现有入口如下。每批选受影响的入口，增加上述具体场景。CommonCore 的 Fast 模式不会替代实际方法适配测试、WARP 回放或可见窗口验收。

```powershell
python -B OptiScaler/hooks/tests/test_fg_source_scheduling.py --cpu
python -B OptiScaler/hooks/tests/test_starrail_gap_suppression.py
pwsh -NoProfile -File tools/tests/Run-CommonCoreTests.ps1 -SuiteName InteropSwapchainPolicy,DlssgOptionsPolicy,FeatureTransition,Dx11BackendBinding,GimiLanguage,PipelineTiming,ReflexQueueTiming,ReflexReportPolicy -SkipSharedRegression
pwsh -NoProfile -File tools/tests/Run-CommonCoreTests.ps1 -Scope Changed -Fast
pwsh -NoProfile -File build.ps1
$artifact = (Resolve-Path 'build/out/OptiScaler.dll').Path
$hostIni = 'D:/APPS/Rocket 管理器最新版/backing/Config/YS/d3dx.ini'
$modRoot = 'D:/APPS/Rocket 管理器最新版/backing/Mods/YS/沃雅妮莎/Summer Bikini Vodyanitsa no toggle'
& ./tools/tests/Test-MiRaster.ps1 -Artifact $artifact -Game Genshin -Routes native,wrapped -Cases vodyanitsa-pipeline-recovery -GimiHostRoot $hostIni -GimiModsRoot 'D:/APPS/Rocket 管理器最新版/backing/Mods/YS' -VodyanitsaSource $modRoot
# 使用含厂商 DLSS/NR 和 streamline-starrail-2.13 的夹具目录，加载上面刚构建的产物。
$runtimeDirectory = (Resolve-Path 'build/sr-recovery139912-starrail-probe').Path
& ./tools/tests/Test-F6Presentation.ps1 -Artifact $artifact -RuntimeDirectory $runtimeDirectory -StarRailRecovery
```

3. 构建覆盖 DX11、DX12、DX11-w-DX12、原生 Vulkan 与 Vulkan-w-DX12。实机由用户操作，按新 PID、加载版本及对应磁盘 SHA256 分局记录。崩铁走登录 3D、进大世界、再切场：核对三个 API 的实际接收者、首个源帧及后续物理呈现、FG 恢复、无新 Hang，再对照各阶段成本。原神按上述部件逐 pass 核对并检查叠加层。文中命令是实施后的验收入口；本次为审查和计划。

---

<details>
<summary>审查前的原始交接（留作追溯，实施以第二节决议为准）</summary>

## 原始问题 1（P0）：崩铁进入大世界永久卡死（`Application Hang`）

### 1. 可回溯日志证据（`StarRail_209184`）

- `17:05:19`（`L1491`）& `17:05:24`（`L1963`）：启动创建交换链时，DLSS SR 尚未绑定，`StarRailF5DsTransport()` 为 `false`，`GetFrameLatencyWaitableObject()` 正确路由到原生 DX11 `_real2`（`Target::Native`）。
- `17:06:36.685 → 17:06:45.517`：大世界加载阶段 `presentOutsideUnknown` 阻塞渲染线程 `tid=148320` 达 `8,865.516 ms`。
- `17:06:45.550248`（`tid=148320`）：源帧 `1902` 走 `FGPresent`（`Flags=0x200`，`numFramesToGenerate=5`）并交由 Streamline 异步呈现线程 `tid=192672` 逐帧输出。
- `17:06:45.550613`（仅 **59 µs 后**，Unity 主线程 `tid=143540`，`L78591` 附近）：大世界窗口/显示状态同步触发 `fg->UpdateTarget()`（`1902 → 1912`）与 `DLSSG_Dx12::Deactivate()`（置 `_teardownPending = true`，`off_accepted=false`），同时 `tid=192672` 仍在并发执行 `LocalPresent 0`（`.551094`–`.553914`）。
- `17:06:45.551635–17:06:45.604666`（`tid=143540`，`L78605–78608`）：调用 `Dx11wDx12SC::HookResizeBuffers(2, 2560, 1600, 28, 0x842)`，日志打印 `Skipping FG ResizeBuffers`。
- **`17:06:45.604670–17:06:45.604674`（全日志最后两行 `L78609–78610`，紧接着永久死锁）**：
  - `L78609`: `StreamlineHooks::ReportFrameLatencyAccess F6 frame-latency ownership: receiver=2AEC7E729C0 ...`
  - `L78610`: `StreamlineHooks::ReportFrameLatencyAccess F6 frame-latency ownership: receiver=2AEC87B7CA0 ...`（即 `_fgSwapChain`！）
- `17:07:02`：Windows Application 日志记录 Event ID `1002` (`Application Hang`, `StarRail.exe`)。

### 2. 代码根因

1. **违背 `R807` 帧延迟句柄所有权契约（直接死锁根因）**：
   - [dx11_with_dx12_sc.h](../OptiScaler/with_dx12/dx11_with_dx12_sc.h#L99-L102) 明确声明 `R807`：**崩铁源交换链包装器在其整个生命周期内（含 FG 关闭与 Resize）必须始终保持原生 DX11 `_real` 为帧延迟 Waitable 对象所有者**。
   - 但 [dx11_with_dx12_sc.cpp](../OptiScaler/with_dx12/dx11_with_dx12_sc.cpp#L1126-L1138) 中 `_SelectFrameLatencyTarget` 的实现却是：
     ```cpp
     const auto preserved = (!_sourceFrameLatencyOwner || StarRailF5DsTransport()) &&
         _fgSwapChain != nullptr ? framegen::latency::Target::Provider : framegen::latency::Target::Native;
     ```
   - 进大世界触发 `ResizeBuffers` 时，DLSS SR（`handle=1000002`）已绑定，`StarRailF5DsTransport()` 为 `true`，导致 Unity 的 `SetMaximumFrameLatency` / `GetFrameLatencyWaitableObject()` **中途被切到 `_fgSwapChain`（`Target::Provider`）**——与 Streamline `sl.dlss_g` 的 `throttleFlipQueue`（`tid=192672`）争抢同一个 DXGI Waitable 信号量（且 FG 关闭态下 Streamline 会把最大延迟压为 `1`）。
   - 同时 [dx11_with_dx12_sc.cpp](../OptiScaler/with_dx12/dx11_with_dx12_sc.cpp#L754) 在 `starRailF5DsTransport == true` 时关闭了隐藏链 `_real->Present` 的 `DXGI_PRESENT_DO_NOT_WAIT`（`noWaitHidden = _sourceFrameLatencyOwner && !starRailF5DsTransport && ...`），进一步放大阻塞风险。
2. **`HookResizeBuffers` 在 `skipFgResize == true` 时绕过挂起 teardown 排空**：
   - [dx11_with_dx12_sc.cpp](../OptiScaler/with_dx12/dx11_with_dx12_sc.cpp#L890-L891) 在尺寸未变时跳过 `lifecycleOwner->PrepareForSwapchainChange()` 与 `CompletePendingTeardown()`，放任 `_teardownPending == true` 与异步 `LocalPresent` 并发穿过 `ResizeBuffers` 边界。

### 3. 解决方法

1. **严格恢复 `R807` 不变量**：
   - 在 [dx11_with_dx12_sc.cpp](../OptiScaler/with_dx12/dx11_with_dx12_sc.cpp#L1135-L1137) 中移除 `|| StarRailF5DsTransport()`，确保只要 `_sourceFrameLatencyOwner == true`，应用侧（非 Streamline 内部调用者）的 `SetMaximumFrameLatency` / `GetMaximumFrameLatency` / `GetFrameLatencyWaitableObject` **恒定路由到 `Target::Native`（`_real2`）**，永不中途切换所有权。
   - 检查 [dx11_with_dx12_sc.cpp](../OptiScaler/with_dx12/dx11_with_dx12_sc.cpp#L754) 中 `noWaitHidden` 条件，恢复 `_sourceFrameLatencyOwner` 路径上隐藏链 `_real->Present` 的非阻塞提交（避免 `_real` 反向卡死渲染线程），同时保留 `_real->Present` 对原生 Waitable 对象的逐源帧发信号契约。
2. **闭合 `HookResizeBuffers` 并发 teardown 窗口**：
   - 在 [dx11_with_dx12_sc.cpp](../OptiScaler/with_dx12/dx11_with_dx12_sc.cpp#L885-L915)，即使 `skipFgResize == true`（尺寸/格式未变），只要 FG 存在待排空的挂起 teardown（`HasPendingTeardown()`）或正处于切场/Deactivate 边界，必须在 `ResizeBuffers` 返回前按真实 GPU fence 退休顺序完成排空或确保异步 `LocalPresent` 不会与后续首帧互相踩踏。
3. **补充单测**：
   - 在 [InteropSwapchainPolicyTests.cpp](../OptiScaler/with_dx12/tests/InteropSwapchainPolicyTests.cpp) 补充用例：验证 `_sourceFrameLatencyOwner == true` 且 `StarRailF5DsTransport() == true` 时，应用侧 Waitable 句柄与 `SetMaximumFrameLatency` 仍严格保持 `Target::Native`。

---

## 三、问题 2（P0）：原神 沃佳妮察上半身不断回退闪烁

### 1. 可回溯日志证据（`YuanShen_132036`）

- 对应 Mod 文件：
  - `D:\APPS\Rocket 管理器最新版\backing\Mods\YS\沃雅妮莎\Summer Bikini Vodyanitsa no toggle\Vodyanitsa.ini`
  - `D:\APPS\Rocket 管理器最新版\backing\Mods\YS\沃雅妮莎\VodyanitsaMermaidMod\VodyanitsaMermaid(5).ini`
- 连续三个 600 帧 `ReportAdmission` 窗口（`L105960 → L128080 → L150070`，期间 `pipelineMiss` 增量 = `0`，`executionRefused` 增量 = `0`）：
  - `vodyanitsaupperbodya` (`first=0, count=25002`)：`matched +3600` / `submitted +3600`（`100%`）
  - `vodyanitsaupperbodyb` (`first=25002, count=18057`)：`matched +3600` / `submitted +3600`（`100%`）
  - `vodyanitsaupperbodyf` (`first=70257, count=849`)：`matched +3600` / `submitted +3600`（`100%`）
  - **`vodyanitsaupperbodyd` (`first=46005, count=23994`，上半身躯干 + 泳衣主网格)**：`matched +3600`（6/帧），**`submitted +1800`（3.000/帧 = 严格 `50.000%`）**，`skipOnly = 0`（`L150080` 累计 `matched=14866, submitted=7327`）。
  - **`vodyanitsaaccessoryib` (`first=5694, count=30`)**：`matched +3000`（5/帧），**`skipOnly +1500`（2.500/帧 = 严格 `50.000%`）**（`L150075` 累计 `matched=12372, skipOnly=6082`）。
- *(附带次要问题)*：`L144485–146083` 显示 `VodyanitsaMermaid(5).ini` 的 `vodyanitsamermaidtaila` 累计 `matched=1868, submitted=0, executionRefused=1854, lastExecutionError=8 (Prepare), lastPrepare=6 (UnknownBinding)`，源于 `CommandListMermaidTailDiffuseBind` 中 `if ps-t2 / ps-t4 / ps-t7 == 917031` 查询了未绑定/未追踪的 PS 贴图槽位。

### 2. 代码根因

- [GimiRuntime.cpp](../OptiScaler/mods/gimi/GimiRuntime.cpp#L50)、[GimiRuntime.cpp](../OptiScaler/mods/gimi/GimiRuntime.cpp#L1326)、[GimiRuntime.cpp](../OptiScaler/mods/gimi/GimiRuntime.cpp#L3390-L3427)：
  - `Session::windows` 定义为 `std::array<WindowEntry, 512> windows{}`，是一个 **1-way 直接映射哈希表（无任何冲突探测或组相联路数）**：
    ```cpp
    const auto at = Bucket(view.identity.object ^ (std::uint64_t(first) << 20) ^ count ^ offset ^ format, WindowCapacity);
    if (SameWindow(windows[at].key, key)) { out = windows[at].window; return out.known; }
    ```
  - 当两个同帧活跃子网格 `UpperbodyD` 与 `AccessoryIB` 落入同一个槽位 `at`：
    - 第 $t$ 帧：`windows[at]` 存着 `AccessoryIB`，`UpperbodyD` 在 [GimiRuntime.cpp](../OptiScaler/mods/gimi/GimiRuntime.cpp#L4083-L4086) 调用 `Indices(...)` 返回 `false`，直接 `return SrmiFallback("index-window")`，**既跳过 Mod 绘制也跳过 `UpperbodyIB` 的 `handling = skip`，整帧回退画出原版上半身**，并在帧末 `PrepareWindows()` 里 CPU 重扫 142 KB IB 覆盖 `windows[at] = UpperbodyD`（踢出 `AccessoryIB`）。
    - 第 $t+1$ 帧：`UpperbodyD` 命中画出 Mod，轮到 `AccessoryIB` 未命中并在帧末覆盖 `windows[at] = AccessoryIB`（踢出 `UpperbodyD`）。
    - 形成**严格奇偶帧 1:1 乒乓驱逐**（上半身高频闪烁 + 每帧浪费全 IB CRC32C 扫描）。

### 3. 解决方法

1. **将 `Session::windows` 升级为多路组相联缓存（或带高质量混合哈希的开放定址表）**：
   - 在 [GimiRuntime.cpp](../OptiScaler/mods/gimi/GimiRuntime.cpp#L50) / `L1326` / `L3390–3427`：
     - 将 1-way `windows[512]` 改为 **4-way 或 8-way 组相联缓存**（例如 `WindowSets = 512, WindowWays = 4`，总容量 `2048` 项），每个 `WindowEntry` 记录 `lastUsedFrame`（或简单 LRU/轮换指针），查询时遍历所属 set 的 4 路，写入时优先填空闲路，满时淘汰最久未命中的路。
     - 同时用 SplitMix64 风格的 64-bit 混合函数替代简单 XOR 计算 set 索引，彻底消除相似 `(first, count)` 组合的聚集冲突。
   - 保留所有原有失效逻辑（`ResourceChanged` / `Reset` 时清理对应 `object` 的全部路）。
2. **评估次要问题（`UnknownBinding`）**：
   - 核对 `VodyanitsaMermaid(5).ini` 的 `if ps-tN == hash` 语义：在 3DMigoto 语义中，未绑定的贴图槽位 hash 为 `0`（不等于非零常量 `917031`，条件为 `false` 而不是报错拒绝整条绘制）。在 [GimiRuntime.cpp](../OptiScaler/mods/gimi/GimiRuntime.cpp) / `GimiCommands.cpp` 的绑定求值路径确认：对合法槽位号但当前上下文确认为 `nullptr`（未绑定）的情况，返回 hash `0` 而非 `UnknownBinding` 拒绝整条 draw（仅当设备上下文状态未知/无法读取时才拒绝）。
3. **补充单测**：
   - 在 `OptiScaler/mods/gimi/tests/` 增加回归测试：构造两个故意映射到同一 set 的 `(object, first, count)` IB 切片，连续跑多帧 `PrepareWindows` + `Indices`，断言两者命中率均为 `100%`、零驱逐、零回退。

---

## 四、问题 3（P1）：崩铁进入阶段仍有明显卡顿

### 1. 可回溯日志证据（`StarRail_209184`）

1. **无曝光贴图导致每次创建 DLSS Feature 后首帧二次重建（单次停顿 `1.40s`）**：
   - `17:05:25.375`（`L2706`，`handle=1000001`）与 `17:06:16.900`（`L66409`，`handle=1000002`）：每次新建 DLSS Feature 后，`EvaluateDx11` 立即打印：
     `IFeature_Dx11wDx12::ProcessDx11Textures AutoExposure disabled but ExposureTexture does not exist, enabling auto exposure and changing backend`
   - 触发 `FeatureProvider_Dx11::ChangeFeature` 同步销毁并重建 NGX Feature（`L6509` `srEvaluate maxMs=1404.866 ms`），同时连续执行 4 次 `Config::SaveXeFG` 同步落盘写 `OptiScaler.ini`。
2. **切场景 FG 延迟销毁未立即排空，仍触发 `0x887A0001` 并释放 390MB CUBIN（4 秒后重分配卡顿 `402.9 ms`）**：
   - `17:06:18.319`（`L66448–66450`）：`ChangeFeature` 期间 `PrepareStarRailPresent`（[DLSSG_Dx12.cpp](../OptiScaler/framegen/dlssg/DLSSG_Dx12.cpp#L1319-L1331)）调用 `Deactivate()` 后检查 `!_teardownPending`。
   - 因崩铁 `_managedRetained == true`，[DLSSG_Dx12_Lifetime.cpp](../OptiScaler/framegen/dlssg/DLSSG_Dx12_Lifetime.cpp#L171-L177) 的 `Deactivate()` 仅设 `_teardownPending = true`，将 `CompletePendingTeardown()` 推迟到 `FG_Hooks.cpp:2639`（SDK Present 之后），导致当帧仍返回 `StarRailPresent::Failed`（`hr=0x887A0001`）并在 `17:06:18.320` 执行了 `slFreeResources`。
   - `17:06:23.885`（`L70211`）：重新激活 DLSS-G 时重新分配约 `390 MB` NGX CUBIN，`FGPresent` 同步停顿 **`402.895 ms`**（`FGPresent slow SDK Present ... sdk_wall_ms=402.895`；登录 `L3480` 同样停顿 `125.141 ms`）。
3. **HoYoShade ReShade 运行时重建与同步着色器编译（单次 `1.3s–2.0s`）**：
   - [shade-ReShade.log](file:///D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/log/sessions/20261124-170507_StarRail_209184/shade-ReShade.log) 记录：`17:05:31` 编译 `MartysMods_MXAO.fx`（`2.0s`）、`17:05:50` 编译 `DO_NOT_ENABLE.addonfx`（`1.65s`）、`17:05:57` 编译 `MXAO` 变体（对应 `L26602` `8,450 ms` 长帧）、`17:06:18–19` 销毁并重建 ReShade runtime、`17:06:22` 重编 `MXAO`（`1.6s`）、`17:06:38` 重编 `DO_NOT_ENABLE`（`1.34s`）。
4. **切场暂停窗口内的帧号跳变重置**：`L3301–3642`、`L67907–68589` 反复出现 `IFGFeature::StartNewFrame Frame count jumped too much!`。

### 2. 解决方法

1. **消除 `AutoExposure` 必然触发的二次重建与热路径写盘**：
   - 在 DX11-w-DX12 创建 DLSS Feature（或首次收到缺失 `ExposureTexture` 后记住同进程/同配置已自动开启 `AutoExposure`）时，若游戏未提供 `ExposureTexture` 且用户未显式强制关闭 `AutoExposure`，直接以 `AutoExposure = true` 创建后端，避免每次切场景都“先建关着 AutoExposure 的 Feature → 首帧 Evaluate 失败 → 销毁重建 1.4 秒”。
   - 清理 `ChangeFeature` 热路径上不必要的同步 `Config::SaveXeFG` 磁盘写入。
2. **修复 `PrepareStarRailPresent` 保留态切场暂停，避免 `0x887A0001` 与 `403 ms` CUBIN 重分配**：
   - 在 [DLSSG_Dx12.cpp](../OptiScaler/framegen/dlssg/DLSSG_Dx12.cpp#L1319-L1331) 与 [DLSSG_Dx12_Lifetime.cpp](../OptiScaler/framegen/dlssg/DLSSG_Dx12_Lifetime.cpp#L146-L200)：区分“SR 切场景临时无输入（保留态暂停：仅停发插帧、直通源帧、**保留已分配的 CUBIN/实例**）”与“真实设备/交换链销毁（执行 `slFreeResources`）”。
   - 若确实进入 `Deactivate()` 且 `_teardownPending == true`，`PrepareStarRailPresent` 应走受控源帧直通分支（先安全完成排空或按暂停态直通），不再返回误报的 `0x887A0001`。
3. **核查 `17:06:18.985` HoYoShade Runtime 被销毁重建的触发源**：
   - 确认该次重建是否是由上一步 `ChangeFeature` 销毁旧 SR 后端连带触发；若解决 `AutoExposure` 二次重建后不再重复销毁重建 runtime，则 `17:06:22` 的 `1.6s` 重编也会同步消失。

---

## 五、问题 4（P2）：原神“似乎没有标记 GPU 前时间，而崩铁有”

### 1. 可回溯日志对比（`YuanShen_132036` vs `StarRail_209184`）

- 底层 `R858 Reflex raw` 统计：
  - **原神 (`132036`)**：`total=311, sim=0, sub=0, present=311, driver=307, before_gpu=307`（中位 `3.07 ms`，高负载 `20–36 ms`；`L160221` 起 `report_begin_us == queue_begin_us`，部分帧如 `L29094`、`L165316–166197` `driver_ms=-1.0000`）。
  - **崩铁 (`209184`)**：`total=81, sim=0, sub=0, present=81, driver=81, before_gpu=79`（`L25325`: `driver_ms=21.46 ms`, `queue_ms=16.75 ms`, `before_gpu_ms=0.11 ms`）。
- 造成肉眼“原神没有、崩铁有”的 3 处代码差异：
  1. **`OverlayTimingPlot` 量程被 `NR GPU` 拉爆 + `FpsScale=1.0` 压缩**：
     - 原神启用了 `DlssNrEnabled = true` 且 `FpsScale = 1.0`（叠加层宽 `300 px`，崩铁 `FpsScale=auto → 1.5` 宽 `450 px` 且无 NR）。
     - [menu_common.cpp](../OptiScaler/menu/menu_common.cpp#L2457) 执行 `rangeMs = std::max(rangeMs, presentEndMs + nr.milliseconds)`，把 15–20 ms 的 `NR GPU` 示意条拼在右端导致 `rangeMs` 膨胀到 `65–105 ms`；而原神 `osRenderQueueStartTime == range.begin`（左侧无 `驱动`/`模拟`/`渲染提交` 前置段），正常 `0.1–3 ms` 的 `GPU 前时间` 被压成贴死最左端仅 `2 px` 的细线；此外 `menu_common.cpp:2495` 的 `"%-12s"` 按 UTF-8 字节计数（`"GPU 前时间"` 占 13 字节），中文标签对齐也存在挤压。
  2. **原神外部 Bridge 不走内部 `BeforeSR` 与 `upscalerTime` 采样**：
     - 原神日志 `L19991`：`IFeature_Dx12::EvaluateWithContext HoYoShade BeforeSR unsupported: external DX12 Evaluate recording has no producer submit authority`。
     - 崩铁叠加层底部（[menu_common.cpp](../OptiScaler/menu/menu_common.cpp#L3013-L3081)）有 `滤镜` 与高亮的 **`CPU 阻断: 超分前滤镜围栏等待 X.XXms`**，原神无此项。
  3. **CPU 阶段打点差异**：崩铁有 `StarRailInvocationScope` 细分阶段标记，原神仅记 `presentOutsideUnknown`。

### 2. 解决方法

1. **修正 `OverlayTimingPlot` 量程与中文标签宽度**（[menu_common.cpp](../OptiScaler/menu/menu_common.cpp#L2434-L2498)）：
   - `NR GPU` 仅作为独立时长示意行绘制，不再用 `presentEndMs + nr.milliseconds` 强行拉大 Reflex 真实时间轴的 `rangeMs`（或单独做上限裁切），避免把 `GPU 前时间` 压缩到不可见。
   - 计算 `labelWidth` 时把中文标签 `"GPU 前时间 99.9ms"` 也纳入 `ImGui::CalcTextSize` 取最大值，替换固定 `"%-12s"` UTF-8 字节宽度假设，确保标签与时间条在 `FpsScale = 1.0` 下清晰分离、不挤压。
2. **补齐外部 DX12 Bridge 路径的 `PipelineTiming` 观测**：
   - 在不影响零阻塞约束的前提下，核对原神 `IFeature_Dx12::EvaluateWithContext` 路径是否可非阻塞发布 `Stage::SrGpu`（硬件时间戳），并在 [menu_common.cpp](../OptiScaler/menu/menu_common.cpp#L3020-L3033) 确保 `时间戳(ms): 前排队 ... MOD ... SR ... NR ... FG` 完整显示。

---

## 六、建议实施顺序与定向验证命令

1. **优先修复两个 P0**：
   - ① `Dx11wDx12SC` `R807` 帧延迟所有权 + `HookResizeBuffers` 挂起 teardown 排空（崩铁大世界卡死）。
   - ② `GimiRuntime` `windows` 升级为 4-way 组相联缓存 + `UnknownBinding` 未绑定槽位核对（原神沃佳妮察闪烁）。
2. **随后修复 P1 / P2**：
   - ③ 崩铁 `AutoExposure` 预判 + `DLSSG_Dx12` 保留态切场暂停（消除 `1.4s` 重建与 `0x887A0001` / `403 ms` 重分配）。
   - ④ `OverlayTimingPlot` 量程与中文标签宽度修正（原神 `GPU 前时间` 可视性）。
3. **定向快测与构建（遵循 `AGENTS.md`）**：
   - 定向测试：`pwsh -NoProfile -File tools/tests/Run-CommonCoreTests.ps1 -Scope MI,FG,Interop,Menu -Fast`
   - 变更范围快测：`pwsh -NoProfile -File tools/tests/Run-CommonCoreTests.ps1 -Scope Changed -Fast`
   - 完整构建：`pwsh -NoProfile -File build.ps1`（产物 `build/out/OptiScaler.dll`，日志 `build/msbuild.log`）
4. **实机复测要点（由用户手动执行）**：
   - 原神：切出奥黛塔 + 沃佳妮察，核对 `MI mesh totals` 中 `vodyanitsaupperbodyd` 与 `vodyanitsaaccessoryib` 是否回到 `100%` 命中且无闪烁；查看叠加层 `GPU 前时间` 与 `时间戳(ms): 前排队 ...` 是否清晰显示。
   - 崩铁：登录 3D → 进大世界 → 切场景，核对无 `Application Hang`、`F6 frame-latency ownership` 始终保持 `Native`、无 `0x887A0001` 与 `403 ms` 重分配停顿。

</details>
