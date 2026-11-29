# F6 全链路性能加固、稳定性审计与外研总结（2026-11-24）

> **隔离分支**：`audit/f6-perf-hardening-20261123`（基线保存点 `e6f7609`，原 `codex/f6-rewrite` 未改动）  
> **当前已验证构建**：`build/out/OptiScaler.dll`（提交 `985847c`，Release x64，`35,013,120 B`，SHA256 `B39018D763634BD43C35E79FD0CAA435FF204199ED56DD0453C480D04F1CF2EA`，`build.ps1` 退出码 `0`）  
> **覆盖范围**：Pre-GPU 排队 → MOD（GIMI / SRMI DX11、ZZMI 原生 DX12）→ 滤镜（HoYoShade BeforeSR）→ SR（DX11 / DX12 / DX11-w-DX12 / Vulkan / VK-w-DX12）→ NR（DX12 / VK / NVFP4）→ FG（DLSS-G / FSR-FG / XeFG）→ 菜单 / 生命周期 / 可维护性。  
> **验收边界**：本文档中“已完成”项仅代表**源码修改 + Release x64 构建 + 离线/WARP 自动化回归**已通过，**尚未执行原位部署或实机游戏验收**；“待修复”项已完整核实代码行号与外研依据，暂未修改代码，待确认后按批次实施。

---

## 一、前两轮已完成改动与回归收据

### 第一轮（提交 `495f166`）：ZZMI 复用池、三后端计时器修复、VK 死锁修复与无阻断全链路时间戳
1. **ZZMI 原生 DX12 围栏退休复用池与 GPU 时间戳**（[ZzmiSkinPlayback.h](../OptiScaler/mods/zzmi/ZzmiSkinPlayback.h)、[ZzmiRecording.h](../OptiScaler/mods/zzmi/ZzmiRecording.h)、[ZzmiDx12.cpp](../OptiScaler/mods/zzmi/ZzmiDx12.cpp)）
   - 新增设备绑定、有界容量的 `SkinScratchPool`（上限 48 块 `DEFAULT+UAV` 缓冲 / 64 MiB、16 组 `CommandAllocator + CommandList + QueryHeap + Readback`）。
   - 通过 `std::shared_ptr` 自定义删除器确保**仅在 `Retirement::Collect()` 实测队列围栏完成且历史姿态释放后**才归还池中，消除 `ExecuteCommandLists` 钩子内每帧 `CreateCommittedResource` / `CreateCommandAllocator` / `CreateCommandList` 引发的 WDDM 内核停顿（实机曾录得 9.21 ms 中位 / 64.01 ms 峰值）与 VRAM 抖动 / `DXGI_ERROR_DEVICE_HUNG (0x887A0006)` 风险。
   - 复用缓冲按记录状态自动插入 `Transition(lastState -> UAV)`；复用命令列表经原始未钩跳板 `allocReset` / `reset` 重置；异常路径置 `recyclable = false` 绝不复用脏对象。
   - 在 `SkinPreparation` 上挂接硬件 GPU 时间戳，仅在既有 `Retirement` 围栏完成后非阻塞读回。
   - 合并 `Barriers()` 钩子内两次重复 `Record::Get` 为单次查找。
2. **修复三后端 GPU 计时器阻塞 / 空指针 / 未初始化读回缺陷**
   - [GpuTime_Dx11.cpp](../OptiScaler/gpu_time/GpuTime_Dx11.cpp)：`GetData` 全部改用 `D3D11_ASYNC_GETDATA_DONOTFLUSH` 消除未就绪时的隐式 GPU Flush；所有 `CreateQuery` 全部成功才置 `_init = true`。
   - [GpuTime_Dx12.cpp](../OptiScaler/gpu_time/GpuTime_Dx12.cpp)：补齐 `commandQueue == nullptr` 守卫、`GetTimestampFrequency` / 除零检查、`Map` 失败防非法 `Unmap` 及无效区间清理 `_trigger`。
   - [UpscalerTime_Vk.h](../OptiScaler/upscaler_time/UpscalerTime_Vk.h) / [UpscalerTime_Vk.cpp](../OptiScaler/upscaler_time/UpscalerTime_Vk.cpp)：升级为 4 槽环形 `VkQueryPool`，严格检查 `vkGetQueryPoolResults == VK_SUCCESS`（非阻塞，不带 `VK_QUERY_RESULT_WAIT_BIT`），防止 `VK_NOT_READY` 读出未初始化栈垃圾。
3. **修复 `IFeature_VkwDx12` 永久死锁风险**（[IFeature_VkwDx12.cpp](../OptiScaler/upscalers/IFeature_VkwDx12.cpp)）
   - 替换两处 `WaitForSingleObject(..., INFINITE)` 为 5000 ms 有界等待，增加 `UINT64_MAX` 设备移除检测、`SetEventOnCompletion` 与 `Reset` HRESULT 检查。
4. **新增纯硬件时间戳 / QPC 无阻断全链路诊断中心**（[PipelineTiming.h](../OptiScaler/runtime/PipelineTiming.h)、[PipelineTimingTests.cpp](../OptiScaler/runtime/tests/PipelineTimingTests.cpp)、[menu_common.cpp](../OptiScaler/menu/menu_common.cpp)）
   - 零锁、零堆分配、零 GPU 等待/Flush，汇聚 6 段链路数据：`PreGpuQueue`（Reflex 前排队）、`ModGpu`/`ModCpu`（GIMI DX11 `DONOTFLUSH` + ZZMI DX12 围栏读回）、`FilterGpu`（HoYoShade BeforeSR 围栏读回）、`SrGpu`（三后端硬件时间戳）、`NrGpu`（NR 围栏读回）、`FgPresentCpu`（FG Present QPC）。
   - 新增 6 类 CPU 阻断源 QPC 实时告警（`BeforeSrWait`、`Dx11wDx12AllocatorWait`、`InteropCopyWait`、`FgUiAllocatorWait`、`GimiSyncReadback`、`VkwDx12FenceWait`），在 `FpsOverlay_ReflexTimings` 面板直接显示 `TS(ms)` 汇总与阻断告警。
   - 同步修复 [menu_common.cpp](../OptiScaler/menu/menu_common.cpp) 读取 `state.frameTimes.back()` / `state.upscaleTimes.back()` 未加 `frameTimeMutex` 且未判空的数据竞争。
5. **死目录与失效工程项清理**：删除已废弃的空目录树 `OptiScaler/genshin/`（54 个空目录）及 `OptiScaler.vcxproj` 中失效的 `DlssNr_GenshinPresentation.inl` 引用。

### 第二轮（提交 `985847c`）：ABI 冲突、崩铁冻屏初版、脱离线程与死文件清理
1. **消除 `LINK C4744` 跨编译单元 ABI 对齐冲突**（[input_common.h](../OptiScaler/low_latency/input/input_common.h)、[input_common.cpp](../OptiScaler/low_latency/input/input_common.cpp)）
   - 将 `InputCommon::currently_active_tech` 从头文件 `inline static` 移入 `input_common.cpp` 单一定义，构建确认 `C4744` 彻底清零，消除 `CMPXCHG16B` 对齐崩溃隐患。
2. **崩铁重复 `eWarnOutOfVRAM` 降级释放初版**（[DlssgOptionsPolicy.h](../OptiScaler/framegen/dlssg/DlssgOptionsPolicy.h)、[DLSSG_Dx12.cpp](../OptiScaler/framegen/dlssg/DLSSG_Dx12.cpp)、[test_starrail_gap_suppression.py](../OptiScaler/hooks/tests/test_starrail_gap_suppression.py)）
   - 保留首帧 `eWarnOutOfVRAM` 后的次帧 `Off+retain` 重试；若次帧重试仍返回 `eWarnOutOfVRAM`，自动尝试降级为清除 `eRetainResourcesWhenOff` 的 `eOff`。
   - **重要补充（见第三节外研 #2）**：拉取 Streamline 官方源码后证实，该初版仍有两个缺口待在 Round 3 补齐（见下方 P0-1）。
3. **移除 `Util::DelayedDestroy` 脱离线程裸睡 2 秒**（[DeferredDestroy.h](../OptiScaler/runtime/DeferredDestroy.h)、[DeferredDestroyTests.cpp](../OptiScaler/runtime/tests/DeferredDestroyTests.cpp)、[Util.h](../OptiScaler/Util.h)）
   - 替换为无脱离线程、受 `ModuleLifetime` 加载器上下文与退出门控保护的延迟退休队列，在 DX12 / DX11-w-DX12 / FG / Vulkan 的 4 个 Present 边界非阻塞回收，析构在锁外执行防死锁。
4. **HoYoShade BeforeSR 彻底复用内核 Event**（[HoYoShade.cpp](../OptiScaler/integration/HoYoShade.cpp)）
   - 在 `ClearTransaction` 中保留固定槽位的 `completionEvent` 句柄，仅在复用前 `ResetEvent`，消除稳态下每帧 `CreateEventW`/`CloseHandle` 内核调用。
5. **删除 5 个全仓零引用死文件**：`FSR_RCAS_Shader.h`、`DrawUidPanel.h`、`ScreenSpaceMidpoint.{cpp,h}`、`ScreenSpaceMidpointWarpTests.cpp`（净减 606 行）。

### 已通过的离线回归收据（基线 `985847c`）
- Release x64 `build.ps1`：退出码 `0`，`C4744` 清零，产物 SHA256 `B39018D763634BD43C35E79FD0CAA435FF204199ED56DD0453C480D04F1CF2EA`。
- `test_starrail_gap_suppression.py`（29 场景 / 344 项 PASS；`--negative-no-cleanup` 负对照退出码 17）、`test_starrail_present_contract.py`（52 项 PASS）、`check-dlssg-options-wiring.py`（100 项 PASS）。
- `Run-CommonCoreTests.ps1` 11 套件全绿：`DeferredDestroy`、`PipelineTiming`、`ZzmiDx12MeshWarp`、`FgHandoffWarp`（1,412 项）、`BridgeRetirementWarp`（571 项）、`NrGpuTimeWarp`（917 项）、`DlssgPacingLifetime`（323 项）、`NativePrepGpuTiming`（100 项）、`ReflexQueueTiming`（12 项）、`FeatureTransition`（7 组）、`HookCpuTiming`。

---

## 二、目前剩下的全链路风险矩阵（按优先级汇总）

| 编号 | 级别 | 链路环节 | 精确位置 | 风险与根因 | 解决策略 |
|---|---|---|---|---|---|
| **R-01** | **P0** | FG（崩铁 DLSS-G） | [DLSSG_Dx12.cpp:659-672](../OptiScaler/framegen/dlssg/DLSSG_Dx12.cpp#L659-L672)<br>[DlssgOptionsPolicy.h:83-90](../OptiScaler/framegen/dlssg/DlssgOptionsPolicy.h#L83-L90) | **显存警告→阻断 Present 死锁环未完全断开**：外研 #2 实锤 Streamline 的 `eWarnOutOfVRAM` 仅在 `Present()` 内刷新且 `collectGarbage()` 需 ≥4 帧 `Present()`；当前 L670 仅接受 `releaseResult == eOk`，若降级时仍报 `eWarnOutOfVRAM` 仍会阻断 `Present()`；且 `StarRailReleasePauseOptions` 未清除 `eEnableFullscreenMenuDetection`（该标志会强制保留显存）。 | 同时清除 `eRetainResourcesWhenOff \| eEnableFullscreenMenuDetection`，降级路径接受 `{eOk, eWarnOutOfVRAM}` 让 `Present()` 真正运行以驱动 `collectGarbage()` 释放显存。 |
| **R-02** | **P0** | NR（DX12 实时切换） | [DlssNr_Dx12.cpp:4800-4805](../OptiScaler/shaders/dlssnr/DlssNr_Dx12.cpp#L4800-L4805) | **运行时切换 NR 下采样器触发 GPU UAF / TDR**：修改 `DlssNrScalingDownscaler` 时直接 `delete g_nr.superUp; delete g_nr.superDown;`（析构其 PSO/RootSig/DescriptorHeap/CB），**未等在途 GPU 围栏完成**（对比 VK 版 [DlssNrFeature_Vk.cpp:2397](../OptiScaler/dlssnr/DlssNrFeature_Vk.cpp#L2397) 明确注明旧 pipeline 仍在途并做了等待）。 | 改为挂入按真实 NR 队列围栏退休的延迟销毁（或经 `DeferredDestroy` 延迟释放）。 |
| **R-03** | **P0** | Inputs（Vulkan NGX） | [NVNGX_DLSS_Vk.cpp:703-725](../OptiScaler/inputs/NVNGX_DLSS_Vk.cpp#L703-L725) | **空函数指针解引用崩溃 + 确定性内存泄漏**：L717 检查 `NVNGXProxy::D3D12_GetFeatureRequirements() != nullptr`，L720 却直接调用 `NVNGXProxy::VULKAN_GetFeatureRequirements()(...)`（未判空！）；L704 `OutSupported = new NVSDK_NGX_FeatureRequirement()` 仅改局部形参必泄漏；L725 未判空解引用 `OutSupported`。 | 改为检查 `VULKAN_GetFeatureRequirements() != nullptr`；`OutSupported == nullptr` 时用栈局部对象或判空返回；同步修复 DX11 同款泄漏（[NVNGX_DLSS_Dx11.cpp:744-745](../OptiScaler/inputs/NVNGX_DLSS_Dx11.cpp#L744-L745)）。 |
| **R-04** | **P0** | NR（NVFP4 原生钩子） | [DlssNrNative.cpp:103, 129-132](../OptiScaler/dlssnr/DlssNrNative.cpp#L103-L132) | **确定性 COM 队列/围栏/列表 + 句柄永久泄漏**：`Prepare()` 与 `AllocateSession()` 均执行 `auto& uploadBatch = *new UploadBatch(dev); ... uploadBatch.Finish();` 且永不 `delete`，每次初始化/新建会话泄漏整套 DX12 Queue/Allocator/CmdList/Fence。 | 改为栈对象 `UploadBatch uploadBatch(dev);`（`Finish()` 已确认围栏完成后安全析构）。 |
| **R-05** | **P0** | Native（Vulkan 帧源） | [VkFrameSource.cpp:393, 404-410, 600, 806, 846](../OptiScaler/native/VkFrameSource.cpp#L595-L606) | **热路径无限等待 + 忽略 `VK_ERROR_DEVICE_LOST` + 3 处设备移除漏检**：`Acquire()`（L600）与 `WaitRingIdle()`（L393）调用 `vkWaitForFences(..., UINT64_MAX)` 且忽略返回值，设备丢失后继续 `vkResetFences` / `vkResetCommandPool`；L404/806/846 均未判断 `GetCompletedValue() == UINT64_MAX` 及 `CreateEventW` / `SetEventOnCompletion` / `Reset` 失败。 | 改为 5 s 有界超时并检查 `== VK_SUCCESS`；所有 DX12 围栏查询统一先判 `UINT64_MAX`，补齐 `CreateEventW` 与 `HRESULT` 校验。 |
| **R-06** | **P0** | 滤镜（HoYoShade BeforeSR） | [HoYoShade.cpp:1544](../OptiScaler/integration/HoYoShade.cpp#L1544) | **ReShade 6.x 无多帧环形 uniform buffer，迫使跨帧等待围栏**：外研 #1 证实不可删 wait，否则 MXAO/Launchpad 跨帧覆写 uniform；代码写死 `constexpr DWORD WaitBudgetMs = 50;`（**50 ms 来源为代码常量，且在崩铁 PID 200236 实机实测命中 3 次超时 `49.815–50.421 ms` 与 `600–1,199` 次实际等待**，见第七节 #3）。 | 短期维持 fence 等待（已消除每帧 `CreateEventW` 并接入 `PipelineTiming` 告警）；中期将高频重滤镜（MXAO/Launchpad）抽离为 F6 原生 DX12 Pass + 3 帧环形 CB，或轻量维护 F6 托管 ReShade Core 的 uniform ring 分支。 |
| **R-07** | **P0** | MOD（GIMI / SRMI DX11） | [GimiBufferCompute.cpp:568-574](../OptiScaler/mods/gimi/GimiBufferCompute.cpp#L568-L574) | **主线程同步 `CopyResource` + 阻塞 `Map(D3D11_MAP_READ, 0)`**：仅在 MOD INI 使用 `store = $var, Resource..., idx`（`CommandOp::StoreBuffer`）时触发（原注“8–20 ms”为通用 DX11 管线清空估算，**非崩铁 PID 200236 实测值；PID 200236 晴歌 MOD 实测 0 次调用、0 ms 贡献**，见第七节 #3）。 | 已接入 `PipelineTiming::GimiSyncReadback` 实时告警；按优先级排在 HoYoShade BeforeSR / NR 热重建 / DX11 Signal 反压之后，待有真实 `StoreBuffer` MOD 实测采样后再改造为 3 槽 staging + `D3D11_QUERY_EVENT` 非阻塞轮询。 |
| **R-08** | **P1** | MOD（ZZMI 原生 DX12） | [ZzmiDx12.cpp](../OptiScaler/mods/zzmi/ZzmiDx12.cpp)（13 处热钩子）<br>[ZzmiRecording.h](../OptiScaler/mods/zzmi/ZzmiRecording.h) | **高频 `GetPrivateData` 内部锁 + 锁式 `atomic<shared_ptr>`**：每次 `Draw` / `Vertices` / `Index` / `Barriers` / `Pipeline` / `Heaps` / `Root` / `Table` / `Dispatch` 均走 `ID3D12Object::GetPrivateData`（50–150+ ns + D3D12 内部锁）；`data.mesh` / `mesh->variant` 走 MSVC 1-bit 自旋锁式 `atomic<shared_ptr>`。 | 按外研 #3（ProjectBunny 模式）实现 **4 槽 move-to-front TLS `weak_ptr`（含负缓存与 `alive` 原子位）+ 64 分片 `SRWLOCK` + 一次性 COM `DestructionSentinel`**，热路径降至 ~2–5 ns 且绝不跨线程钉死 `Epoch`/`SkinPacket`。 |
| **R-09** | **P1** | NR（NVFP4 热路径与线程） | [DlssNrNative.cpp:116-128, 136, 147-155, 176](../OptiScaler/dlssnr/DlssNrNative.cpp#L116-L176) | 1. `Launch()` 每次 NVAPI CUDA 调用无条件抢全局 `recursive_mutex` + 构造 `std::vector`，即便 FP8 未启用；<br>2. `Vendor()` 每帧 8 次分配 6 节点 `std::map<std::string,...>`；<br>3. `KickDeviceInit()` 脱离 `std::thread` 未钉住 DLL 模块且无退出守卫；<br>4. `s.graveyard` 永久只进不出。 | 增加原子无锁旁路（`!enabled && !profRecording && !vit.Evaluating()` 直接透传 `s.launch`）；`Vendor()` 改为栈 `std::array<..., 6>`；`KickDeviceInit` 增加 `GET_MODULE_HANDLE_EX_FLAG_PIN`；长期将 `graveyard` 改为按实际命令队列围栏退休回收。 |
| **R-10** | **P1** | 生命周期 / 崩溃风险 | [dllmain.cpp:2165-2183](../OptiScaler/dllmain.cpp#L2162-L2185)<br>[version_check.cpp:254-278](../OptiScaler/version_check.cpp#L254-L278)<br>[menu_overlay_vk.cpp:562](../OptiScaler/menu/menu_overlay_vk.cpp#L555-L570) | 1. `dllmain.cpp` 开启 Trace 日志时脱离线程睡 10 分钟后**跨线程调用 `ImGui::InsertNotification`**（卸载崩溃 + ImGui 数据竞争）；<br>2. `version_check.cpp` 脱离线程未钉模块且 `Sleep(10s)` 重试期间无退出退出点；<br>3. `menu_overlay_vk.cpp:562` 在 `QueuePresent` 中无限 `vkWaitForFences(..., UINT64_MAX)` 且不检查 `VK_ERROR_DEVICE_LOST`。 | 将 10 分钟日志提醒移入 `menu_common.cpp::RenderNotifications()` 渲染线程按 `GetTickCount64()` 一次性检查；`version_check` 钉住模块或接入退出事件；`menu_overlay_vk` 改用 5 s 超时并校验 `VK_SUCCESS`。 |
| **R-11** | **P1** | 设备移除漏检（TDR） | [DepthResolveDx12.cpp:34, 197](../OptiScaler/native/DepthResolveDx12.cpp#L192-L205)<br>[wrapped_swapchain.cpp:243](../OptiScaler/wrapped/wrapped_swapchain.cpp#L238-L250)<br>[VkPresentBridgeCore.cpp:29](../OptiScaler/native/VkPresentBridgeCore.cpp#L27-L45) | 均以 `GetCompletedValue() < target` 或 `>= value` 判断，未先排除 `UINT64_MAX`（D3D12 设备移除返回值），发生 TDR 时把 `UINT64_MAX` 误判为“GPU 已完成”，直接 `Reset` 仍在途的命令分配器或释放共享资源。 | 统一抽取公共无依赖内联函数（如复用 `FramePipeline::ObserveFence` 语义），所有 `GetCompletedValue()` 均先判定 `== UINT64_MAX` 为 `DeviceRemoved/Invalid`。 |
| **R-12** | **P1** | Reflex / HUD 计时对齐 | [menu_common.cpp:2986-3004](../OptiScaler/menu/menu_common.cpp#L2978-L3004)<br>[GpuTime_Dx12.cpp](../OptiScaler/gpu_time/GpuTime_Dx12.cpp) | 1. 已知问题“模拟错误计入排队/等待”：合成标记把帧间 Sleep/反压吞入 `Simulation`，但 HUD 仍一律显示“模拟”；未展示 `gpuSpanMs - gpuActiveMs`（GPU 空闲气泡）；<br>2. `GpuTime_Dx12` 仍靠固定 3 槽环偏移读回而非真实围栏门控，多帧生成（4x/6x）高队列深度下可能读旧槽。 | 按外研 #4：仅在 `timingReport.simulation == ReflexMarkerTiming::Source::Application` 时标“模拟”，其余明确标注“CPU/等待(估算)”；并展示 `GPU 气泡`；中期给 `GpuTime_Dx12` 接入队列围栏值门控。 |
| **R-13** | **P1** | Vulkan / VK-w-DX12 性能与阻塞 | [NVNGX_DLSS_Vk.cpp:981-996](../OptiScaler/inputs/NVNGX_DLSS_Vk.cpp#L981-L996)<br>[CommandBuffer_StateTracker.h:313-328](../OptiScaler/hooks/CommandBuffer_StateTracker.h#L313-L328)<br>[DlssNrFeature_Vk.cpp](../OptiScaler/dlssnr/DlssNrFeature_Vk.cpp#L2394-L2415) | 1. `NVSDK_NGX_VULKAN_ReleaseFeature` 在 `vkDeviceWaitIdle`（未判 `VK_NULL_HANDLE`）后连续两次硬睡 `500 ms`（共 1000 ms 卡顿），且用 `VkContexts[handleId]` 越界插入默认项；<br>2. VK-w-DX12 活跃期每次 `vkCmd*` 钩子（~250 个入口）均对单一全局 `std::shared_mutex` 做 1~2 次加锁 + `shared_ptr` 原子计数拷贝；<br>3. `DlssNrFeature_Vk.cpp` 运行时切换下采样器调用 `vkDeviceWaitIdle` 全管线停顿（全文件共 8 处）。 | 移除 `ReleaseFeature` 多余硬睡并改用 `.find()` + `vkDevice` 判空；为 `CommandBuffer_StateTracker` 引入 4 槽 TLS 缓存消除录制期全局 `shared_lock`；将 VK NR 切换 `vkDeviceWaitIdle` 改为按提交 `VkFence` 延迟销毁。 |
| **R-14** | **P2** | 杂项硬睡 / 句柄泄漏 / 监控盲区 | [NativeLowLatency.cpp:719-731](../OptiScaler/native/NativeLowLatency.cpp#L716-L734)<br>[wrapped_swapchain.cpp:1357, 1674, 2283](../OptiScaler/wrapped/wrapped_swapchain.cpp#L2280-L2288)<br>[Dxgi_Hooks.cpp:117, 180, 250](../OptiScaler/hooks/Dxgi_Hooks.cpp#L113-L118)<br>[IFGFeature_Dx12.cpp:90](../OptiScaler/framegen/IFGFeature_Dx12.cpp#L77-L102) | 1. `NativeLowLatency` 250 ms 超时后置 `event = nullptr` 泄漏句柄并提前 `fence->Release()`；<br>2. `wrapped_swapchain`（ResizeBuffers/ResizeBuffers1）与 `Dxgi_Hooks` 仍有多处 `sleep_for(100ms)`；<br>3. `IFGFeature_Dx12::WaitForUIAllocator` 尚未上报 `PipelineTiming::BlockSource::FgUiAllocatorWait`（非崩铁 DX12 FG 路线盲区）。 | `NativeLowLatency` 保留静态/成员事件或待队列退休再释放围栏；补接 `IFGFeature_Dx12` 的 `PipelineTiming` 阻断统计；逐项评审移除无依据的 `100ms` 盲睡。 |

---

## 三、四项外部源码核研结论汇总

> 全部外研参考仓库均克隆于会话临时目录 `scratch/refs/`（未污染 F6 工作区），以下结论均逐行核实原始源码。

### 外研 #1：ReShade 6.x DX12 `render_effects` 多帧并发与 Uniform Buffer 竞争
- **来源**：Grok 检索 + `crosire/reshade` 官方源码结构与论坛说明（`source/runtime.cpp`、`source/runtime.hpp`、`source/d3d12/`、`examples/13-effects_during_frame/effects_during_frame_addon.cpp`）。
- **核心结论**：截至 2026-11，**ReShade 6.x 官方与主流第三方（Special K / OptiScaler / 常见 addon）均未为宿主自定义 DX12 命令列表上的 `effect_runtime::render_effects` 提供多帧环形 uniform/constant buffer 或并发录制机制**。
- **底层原因**：
  - `render_effects()` / `update_effects()` 将每个 effect 的 `uniform_storage` 直接写入同一份 CPU/上传缓冲并绑定到 GPU；`_effects_rendered_this_frame` 仅防单帧重入，不保护跨帧并发。
  - DX12 后端自带的 back-buffer / fence 管理仅服务于 swapchain `Present`，不服务于宿主自定义 command list。
- **对 F6 的架构指导**：
  1. **短期**：保持 [HoYoShade.cpp](../OptiScaler/integration/HoYoShade.cpp) 等待上一批滤镜围栏（不可盲删等待），已消除每帧 `CreateEventW`/`CloseHandle` 并纳入 `PipelineTiming` 监控。
  2. **中长期零等待**：仅宿主侧外部建环形 CB 不够（ReShade 内置 `framecount`/`timer`/`frametime` 与 effect 内部 uniform 仍竞争）；需二选一：
     - **方案 B1（推荐，性能最优）**：将高频重效果（iMMERSE MXAO / Launchpad）拆成 F6 原生 DX12 Compute/Graphics Pass + 3 帧环形 Constant Buffer；
     - **方案 B2**：轻量维护 F6 托管 ReShade Core 分支，改造 `uniform_storage` 按 `frame_index % frames_in_flight` 索引。

### 外研 #2：Streamline DLSS-G `eWarnOutOfVRAM` 底层状态机与 `0x887A0001` 冻屏根因
- **来源**：拉取 `NVIDIAGameWorks/Streamline` 与 `optiscaler/OptiScaler` 核实。
- **源码实锤**：
  - `sl.dlss_g.dll` 闭源，但共享的显存预算管理与延迟回收位于开源 `source/plugins/sl.common/commonInterface.cpp:549-626, 719-725` 与 `source/platforms/sl.chi/generic.h:280-286`、`generic.cpp:848-972`。
  - **`Result::eWarnOutOfVRAM`（枚举值 39）是进程级显存压力警告（`CurrentUsage >= Budget`），不是对 `slDLSSGSetOptions` 的拒绝**；但 `SL_FAILED` 宏把所有 `!= eOk` 当失败。
  - **Catch-22 死锁环**：
    1. `m_vramUsageBytes` / `m_vramBudgetBytes` **仅在 `presentCommon()`（即 `slHookPresent`）内通过 `IDXGIAdapter3::QueryVideoMemoryInfo` 刷新**；
    2. `sl.chi::Generic::destroyResource(res, frameDelay = 3)` 必须等 **`presentCommon()` 实际执行 ≥ 4 帧** 才由 `collectGarbage()` 真正 `Release()`；资源池标签克隆释放延迟 1000 ms；
    3. 一旦 F6 因 `eWarnOutOfVRAM` 阻断 `Present()`，`presentCommon()` 停转 → `collectGarbage()` 永不释放显存 → `availableBytes` 永停 0 → 后续每帧重试继续报 `eWarnOutOfVRAM` → 进入 898 次 `0x887A0001` 冻屏。
  - **释放显存规则**（`docs/ProgrammingGuideDLSS_G.md:487-488, 588-615`）：`slDLSSGSetOptions` 在下一次 `Present()` 生效；非保留 `eOff` **必须同时清除 `eRetainResourcesWhenOff` 和 `eEnableFullscreenMenuDetection`**（后者在自动暂停时仍强制保留内部显存），并放行 ≥ 4 帧 `Present()` 完成回收。
  - **`DXGI_ERROR_INVALID_CALL (0x887A0001)` 触发源**（`source/core/sl.interposer/dxgi/dxgiSwapchain.cpp:253-298`、`sl.chi/d3d12.cpp:780-826`）：任一 `beforeHook` 返回失败即短路跳过 `m_base->Present()`；另外 tearing 标志错配或 FG 运行期窗口尺寸/全屏切换亦会触发。

### 外研 #3：DX12 MOD 低开销 Hook 索引与替代 MSVC 锁式 `std::atomic<std::shared_ptr>`
- **来源**：拉取 `StarBobis/ProjectBunny`、`baldurk/renderdoc`、`SpecialKO/SpecialK`、`microsoft/DirectX-Graphics-Samples (MiniEngine)`、`microsoft/STL` 核实。
- **高频 `ID3D12GraphicsCommandList*` 索引**：
  - RenderDoc 依赖全套 COM Wrapper，不适配 F6 ZZMI 的 Detours 原位钩子；Special K 不钩绘制/屏障。
  - **`StarBobis/ProjectBunny`**（`Core/CommandState/DX12CommandListRuntime.h/.cpp`）给出最契合 F6 的蓝图：**2 级索引 = 每线程 4 槽 move-to-front TLS 缓存 + 64 分片 cache-line 对齐 `SRWLOCK` 表 + 首次注册一次性 COM `DestructionSentinel`（`SetPrivateDataInterface`）**。
  - 结合 F6 `ZzmiDx12MeshWarp` 严格的卸载归零约束（`"all old skin packets and materials released"`），TLS 槽应存 **`std::weak_ptr<Recording>` + 负缓存代数 `negativeGen`**（配合 `Recording::alive` 原子标志）：
    - 正/负命中均为 **~2–5 ns（0 `SRWLOCK`、0 `GetPrivateData`）**；
    - 绝不会在空闲录制线程的 TLS 中钉死已卸载的 `Epoch`/`SkinPacket`/`MeshVariant`；
    - 同一命令列表跨帧 `Reset` 复用既有分片条目，**首帧后永不再调用 `SetPrivateDataInterface`**。
- **MSVC `std::atomic<std::shared_ptr<T>>` 性能陷阱**（实锤 `microsoft/STL` `stl/inc/memory:4099-4138`）：
  - MSVC 下 `is_always_lock_free == false`，每次 `.load()` 均抢占控制块内 1-bit 自旋锁 + `InterlockedIncrement` + 解锁 + 析构 `InterlockedDecrement`（3 次原子 RMW + 跨核缓存行乒乓）。
  - 读多写少场景可用 **TLS 缓存 + 单调 `std::atomic<uint64_t> gen`**（读路径单条普通 `MOV`）或非对称 RCU（`FlushProcessWriteBuffers()`）替代。
- **DX12 蒙皮复用池印证**（`MiniEngine/Core/LinearAllocator`、`ProjectBunny/DX12ImmutableUploadAllocator`）：确认 F6 第一轮落地的围栏退休复用池（`SkinScratchPool`）与业界成熟架构一致。

### 外研 #4：DX11-on-DX12 + DLSS-G 下的 Reflex 标记对齐与多队列 GPU 时间戳校准
- **来源**：拉取 `Streamline`（`ProgrammingGuideReflex.md`）、`OptiScaler`、`Special K`（`src/render/dxgi/dxgi.cpp:3566-3625`、`latency.cpp:886-898`）、`PresentMon`、`Tracy` 核实。
- **为何「模拟」会吞入排队/等待时间**：
  - NVAPI 规范要求 `SIMULATION_START` 紧随 `Sleep` 返回之后、`RENDERSUBMIT_START` 在首笔绘制之前、`PRESENT_START/END` 紧包 `Present`。当游戏无原生 Reflex 标记、由注入器在 `Present` 边界合成 `SIMULATION_START/END` 时，帧间所有限帧休眠、DXGI Waitable 等待、DX11→DX12 围栏反压都会被计入 `simStart..simEnd`。
  - 正确呈现策略：**仅当 `ReflexMarkerTiming::Source::Application`（游戏原生标记）时标为“模拟”**，否则明确标注“CPU/等待(估算)”，且保持 `useMarkersToOptimize = false`（F6 已做到）。
- **`osRenderQueue` 重叠与 GPU 空闲气泡**：
  - `ProgrammingGuideReflex.md:381-383` 明确 D3D NVAPI 中 `osRenderQueueEndTime` 延伸至 `gpuRenderEndTime`；F6 现有 `ReflexQueueTiming::Split` 已正确截断 `BeforeGpu = gpuRenderStart - osRenderQueueStart`。
  - `gpuRenderSpan - gpuActiveRenderTimeUs` 即 **GPU 空闲气泡（`gpuBubbleMs`）**，可直接暴露 DX11→DX12 跨队列同步空泡。
- **多队列 `GetClockCalibration` 避坑**：
  - 阶段耗时必须严格用所属队列自身 tick 差值 / 自身 `GetTimestampFrequency` 计算，绝不混入 `GetClockCalibration`；
  - 校准按队列限频 250–1000 ms，丢弃 `gpuDelta == 0`（GPU 空闲停钟）或调用耗时长于 50–100 µs 的样本，并坚持用 `ID3D12Fence::GetCompletedValue()` 门控读回。

---

## 四、全仓深度只读审计补充细节

> 经全仓静态扫描（覆盖 `OptiScaler/` 全部 30 个子模块，排除 `include/` 与 `tests/`）及逐行核读源码确认：

### 1. `dlssnr/DlssNrNative.cpp` & `shaders/dlssnr/DlssNr_Dx12.cpp`
- **确定性 DX12 对象泄漏**：[DlssNrNative.cpp:103](../OptiScaler/dlssnr/DlssNrNative.cpp#L103)（`Prepare`）与 [DlssNrNative.cpp:129](../OptiScaler/dlssnr/DlssNrNative.cpp#L129)（`AllocateSession`）均为 `auto& uploadBatch = *new UploadBatch(dev);` 后永不释放。
- **热路径全局锁 + 堆分配**：[DlssNrNative.cpp:147-155](../OptiScaler/dlssnr/DlssNrNative.cpp#L147-L155) 每次 CUDA 内核启动无论是否启用 NVFP4/ViT/Profiler 均抢 `s.mutex` 并构造 `std::vector`；[DlssNrNative.cpp:136](../OptiScaler/dlssnr/DlssNrNative.cpp#L136) `Vendor()` 每帧 8 次在渲染线程构造 6 节点 `std::map<std::string,...>`。
- **脱离线程与永久墓地**：[DlssNrNative.cpp:120-127](../OptiScaler/dlssnr/DlssNrNative.cpp#L120-L127) 未 `GET_MODULE_HANDLE_EX_FLAG_PIN` 钉住 DLL；[DlssNrNative.cpp:176](../OptiScaler/dlssnr/DlssNrNative.cpp#L176) `s.graveyard` 永不按围栏回收。
- **DX12 NR 下采样器运行时切换 GPU UAF**：[DlssNr_Dx12.cpp:4800-4805](../OptiScaler/shaders/dlssnr/DlssNr_Dx12.cpp#L4800-L4805) 切换 `DlssNrScalingDownscaler` 时直接 `delete g_nr.superUp / superDown`，无 GPU 围栏退休保护（而 VK 版 [DlssNrFeature_Vk.cpp:2394-2415](../OptiScaler/dlssnr/DlssNrFeature_Vk.cpp#L2394-L2415) 因同样原因执行了 `vkDeviceWaitIdle`）。

### 2. `inputs/`（DX11 / Vulkan NGX 接口）
- **Vulkan 空指针崩溃 + 内存泄漏**：[NVNGX_DLSS_Vk.cpp:703-725](../OptiScaler/inputs/NVNGX_DLSS_Vk.cpp#L703-L725) `if (NVNGXProxy::D3D12_GetFeatureRequirements() != nullptr)` 错检了 DX12 指针却调用 `VULKAN_GetFeatureRequirements()`；同函数 L704 `OutSupported = new ...` 泄漏且 L725 未判空解引用。
- **Vulkan 释放硬睡 1 秒 + 越界插入**：[NVNGX_DLSS_Vk.cpp:981-996](../OptiScaler/inputs/NVNGX_DLSS_Vk.cpp#L981-L996) 先 `VkContexts[handleId]` 隐式插入，再对未判空的 `vkDevice` 调 `vkDeviceWaitIdle`，再连续两次 `sleep_for(500ms)`（另外 L907 也有 1 处 `sleep_for(500ms)`）。
- **DX11 同款小泄漏与硬睡**：[NVNGX_DLSS_Dx11.cpp:744-745](../OptiScaler/inputs/NVNGX_DLSS_Dx11.cpp#L744-L745) `OutSupported = new ...` 必泄漏；L723 保留 `sleep_for(500ms)`；[FeatureProvider_Dx11.cpp:319](../OptiScaler/upscalers/FeatureProvider_Dx11.cpp#L315-L320) 在开启 `Dx11DelayedInit` 时硬睡 1000 ms（属于可配置项）。

### 3. `native/`、`menu/`、`wrapped/`、`hooks/`、`dllmain.cpp`
- **Vulkan 无限等待与 TDR 漏检**：[VkFrameSource.cpp:393, 600](../OptiScaler/native/VkFrameSource.cpp#L387-L412) `vkWaitForFences(..., UINT64_MAX)` 忽略返回值；L404/806/846 共 3 处 `GetCompletedValue()` 漏判 `UINT64_MAX` 且 `CreateEventW`/`SetEventOnCompletion`/`Reset` 未检错；[menu_overlay_vk.cpp:562](../OptiScaler/menu/menu_overlay_vk.cpp#L557-L567) 同样在每帧 `QueuePresent` 中无限 `vkWaitForFences(..., UINT64_MAX)` 且忽略返回值。
- **DX12 TDR 误判为已完成**：[DepthResolveDx12.cpp:34, 197](../OptiScaler/native/DepthResolveDx12.cpp#L194-L205)、[wrapped_swapchain.cpp:243](../OptiScaler/wrapped/wrapped_swapchain.cpp#L240-L250)、[VkPresentBridgeCore.cpp:29](../OptiScaler/native/VkPresentBridgeCore.cpp#L27-L45) 均未过滤 `UINT64_MAX`。
- **脱离线程安全盘点**（全仓仅剩 4 处 `.detach()`）：
  - [dllmain.cpp:2183](../OptiScaler/dllmain.cpp#L2162-L2185)：**高危**，睡 10 分钟后跨线程写 `ImGui::InsertNotification` 且未钉模块；
  - [version_check.cpp:278](../OptiScaler/version_check.cpp#L254-L278)：**中危**，启动联网重试 10 秒，未钉模块、无退出取消；
  - [DlssNrNative.cpp:127](../OptiScaler/dlssnr/DlssNrNative.cpp#L116-L128)：**高危**，捕获 `std::map` 裸引用且未钉模块；
  - [HoYoShade.cpp:3307](../OptiScaler/integration/HoYoShade.cpp#L3283-L3307)：**设计合规**，已正确使用 `GET_MODULE_HANDLE_EX_FLAG_PIN` 钉住模块并检查配置代数。
- **Vulkan-w-DX12 录制热路径双锁**：[CommandBuffer_StateTracker.h:313-328](../OptiScaler/hooks/CommandBuffer_StateTracker.h#L313-L328) 在 `_virtualCommandBufferCount > 0` 时，[VulkanwDx12_Hooks.cpp](../OptiScaler/hooks/VulkanwDx12_Hooks.cpp) 的 ~250 个 `vkCmd*` 入口每次调用都要抢 1~2 次全局 `std::shared_mutex`（无分片、无 TLS 缓存）。
- **设计良好的模块（无需大改）**：
  - `inputs/taa/`：`TaaGeometryReadbackDx11.h` 严格使用 `DONOTFLUSH` + `DO_NOT_WAIT`，异步导出采用线程池 + `FreeLibraryWhenCallbackReturns` 钉住模块；
  - `upscalers/IFeature_Dx11wDx12.cpp` & `with_dx12/dx11_with_dx12_sc.cpp`：已使用 `FramePipeline::ObserveFence` 校验 `UINT64_MAX`、有界 5000 ms 等待，并已接入 `PipelineTiming`；
  - `menu/menu_overlay_dx.cpp`：`WaitForSlotFence` 使用高精度 `CreateWaitableTimerExW` 2 ms 预算防止 15.6 ms 系统切片抖动，且通过 `Poll()` 校验设备状态；
  - `mods/textures/MiTextureStorage.cpp`：DirectStorage 侧车加载超时后安全隔离 `quarantined_` 防 UAF；
  - `resource_tracking/`：`GenericDepth_Dx11.cpp` 仅 5 锁；`ResTrack_dx12.cpp` 仅在 `IsHudFixActive()` 时激活并已支持分片锁。

---

## 五、代码可维护性、死代码与架构精简审计

### 1. 模块规模与巨石文件热点（排除 `tests/` 与第三方/预编译着色器）
| 模块 / 文件 | 代码规模 | 锁调用数 | 主要维护性问题与拆解建议 |
|---|---|---|---|
| [hooks/VulkanwDx12_Hooks.cpp](../OptiScaler/hooks/VulkanwDx12_Hooks.cpp) | **11,014 行** | 7 | ~250 个高度重复的 `vkCmd*` 钩子样板（每段 20–40 行几乎完全相同）；可用宏/模板表收口并按 Core/EXT/NV/KHR 拆文件，同时为 `CommandBuffer_StateTracker` 加 TLS 缓存 |
| [menu/menu_common.cpp](../OptiScaler/menu/menu_common.cpp) | **9,181 行** | 2 | 融合菜单渲染、快捷键、FPS/Reflex HUD、超分器预设、NR/FG/MOD 控件；按子页签拆为独立 `.cpp` |
| [shaders/dlssnr/DlssNr_Dx12.cpp](../OptiScaler/shaders/dlssnr/DlssNr_Dx12.cpp) | **8,273 行** | 7 | 集成了资源分配、NVFP4、细节复用、空间引导、超采样器（含 UAF 隐患）、历史管理；需抽离资源生命周期与子 Pass |
| [mods/gimi/GimiRuntime.cpp](../OptiScaler/mods/gimi/GimiRuntime.cpp) | **7,389 行** | **62** | 全仓锁密度最高之一，状态机与 DX11 Hook 混杂；拆出命令槽状态机与日志诊断 |
| [integration/HoYoShade.cpp](../OptiScaler/integration/HoYoShade.cpp) | **5,072 行** | **77** | 全仓锁数量最高；将 BeforeSR 事务/围栏状态机、ReShade 进程连接与 UI 桥接分拆 |
| [dlssnr/DlssNr_Menu.cpp](../OptiScaler/dlssnr/DlssNr_Menu.cpp) | **4,096 行** | — | NR 专属 UI 逻辑过重，可提取数据绑定与预设表 |
| [framegen/dlssg/DLSSG_Dx12.cpp](../OptiScaler/framegen/dlssg/DLSSG_Dx12.cpp) | **3,056 行** | — | 含大量 StarRail 专用状态逻辑，可进一步下沉到 `StarRailResidencyPolicy` / `DlssgOptionsPolicy` |
| [resource_tracking/ResTrack_dx12.cpp](../OptiScaler/resource_tracking/ResTrack_dx12.cpp) | **2,900 行** | **38** | 仅 HUDFix 激活；保持分片锁默认开启 |

### 2. 全仓死代码 / 零引用清理清单
- **已清理（前两轮）**：`OptiScaler/genshin/`（54 个空目录）、`OptiScaler.vcxproj` 失效项 `DlssNr_GenshinPresentation.inl`、以及 5 个零引用文件（`FSR_RCAS_Shader.h`、`DrawUidPanel.h`、`ScreenSpaceMidpoint.{cpp,h}`、`ScreenSpaceMidpointWarpTests.cpp`，净减 606 行）。
- **新核实零引用待删文件**：
  - [OptiScaler/uid/DrawUid.h](../OptiScaler/uid/DrawUid.h)（408 行，全仓 O(N) 交叉检索 0 处引用，为第二轮删除 `DrawUidPanel.h` 后遗留的孤立头文件；其所在目录 `OptiScaler/uid/` 也无其他文件）。

### 3. 全仓 12 套重复 GPU 时间戳子系统盘点
目前全仓存在 **12 个独立手写时间戳查询实现**（已通过 `runtime/PipelineTiming.h` 统一汇总显示，但底层 QueryHeap/Readback/Fence 门控逻辑高度重复）：
1. DX11 SR：`gpu_time/GpuTime_Dx11.cpp`（已修 `DONOTFLUSH`）
2. DX12 SR：`gpu_time/GpuTime_Dx12.cpp`（待补围栏门控）
3. VK SR：`upscaler_time/UpscalerTime_Vk.cpp`（已修 4 槽环 + `VK_SUCCESS`）
4. DX12 NR：`shaders/dlssnr/DlssNr_GpuTime.h`（围栏门控 + 时钟校准，标杆实现）
5. VK NR：`dlssnr/DlssNrFeature_Vk.cpp`
6. DX12 NR Kernel Profiler：`dlssnr/DlssNrKernelProfile.h`（90 帧盲等读回，仅诊断开关启用）
7. DX12 NVFP4 Swin4：`dlssnr/nvfp4/NrSwin4.cpp`
8. DX12 HoYoShade：`integration/HoYoShadeGpuTiming.h`（围栏门控）
9. DX11 GIMI：`mods/gimi/GimiDx11FrameTiming.h`（`DONOTFLUSH`）
10. DX12 ZZMI：`mods/zzmi/ZzmiSkinPlayback.h`（围栏门控）
11. DX12 Native Prep：`runtime/NativePrepGpuTiming.h`
12. DX12 OpticalFlow：`motion/OpticalFlow_Dx12.cpp`

> **收口建议**：中期抽取一个共享头文件 `runtime/Dx12FenceTimestamp.h`（统一 QueryHeap + Readback + 真实 `ID3D12Fence` 门控 + `UINT64_MAX` 校验 + 频率缓存），供 `GpuTime_Dx12`、`HoYoShadeGpuTiming`、`ZzmiSkinPlayback`、`NativePrepGpuTiming`、`OpticalFlow_Dx12` 共用，彻底消除“缺围栏门控 / 漏检 `UINT64_MAX` / 除零”的同类重复 bug。

### 4. 全仓 `std::atomic<std::shared_ptr<T>>` 分布（共 7 个实例，MSVC 下均走自旋锁）
- **热路径（优先优化）**：`mods/zzmi/ZzmiDx12.cpp:121`（`mesh`）、`mods/zzmi/ZzmiMesh.h:77`（`variant`）、`low_latency/input/input_common.cpp:11` & `nvapi/fakenvapi/low_latency.h:14`（`currently_active_tech`）。
- **低频配置路径（风险较低）**：`ui_mask/DrawUiMask.cpp:28`（`configured`）、`inputs/taa/TaaInputDx11.cpp:35, 119`（`request`、`rasterRequest`）。

---

## 六、后续分批实施路线图（待确认后执行）

### Round 3（高收益、低回归风险：根治全部已核实 P0/P1 稳定性与热路径缺陷）
1. **R-01 崩铁 `eWarnOutOfVRAM` 死锁彻底闭合**：`DlssgOptionsPolicy.h` + `DLSSG_Dx12.cpp` + `test_starrail_gap_suppression.py`（增加持久化 `eWarnOutOfVRAM` 与 `eEnableFullscreenMenuDetection` 清除断言）。
2. **R-02 DX12 NR 下采样器切换防 GPU UAF**：`DlssNr_Dx12.cpp:4800-4805` 改用围栏/延迟退休释放 `superUp`/`superDown`。
3. **R-03 Vulkan/DX11 NGX 空指针与内存泄漏修复**：`NVNGX_DLSS_Vk.cpp:703-725, 981-996` + `NVNGX_DLSS_Dx11.cpp:744-745`。
4. **R-04 & R-09 `DlssNrNative.cpp` 泄漏与热路径加固**：栈上 `UploadBatch`、无锁原子透传旁路、零分配 `Vendor()`、模块钉住。
5. **R-05 & R-10 & R-11 无限等待 / TDR / 脱离线程修复**：`VkFrameSource.cpp`、`menu_overlay_vk.cpp`、`DepthResolveDx12.cpp`、`wrapped_swapchain.cpp`、`VkPresentBridgeCore.cpp`、`dllmain.cpp` → `menu_common.cpp`。
6. **R-08 ZZMI 2 级 TLS `weak_ptr` + 64 分片 `SRWLOCK` 索引缓存**：`ZzmiRecording.h` + `ZzmiDx12.cpp`（用 `ZzmiDx12MeshWarp` 验证 0 泄漏与卸载完全释放）。
7. **R-12 & R-14 Reflex HUD 真实标签与 GPU 气泡 + `IFGFeature_Dx12` 阻断统计 + 删 `OptiScaler/uid/DrawUid.h`**。

### Round 4（结构性与中长期性能工程）
1. **R-07 GIMI DX11 异步非阻塞读回**：3 槽 staging + `D3D11_QUERY_EVENT` 消除 8–20 ms 主线程 `Map` 管线停顿（需先确认血条等 MOD 1 帧延迟可接受）。
2. **R-13 Vulkan-w-DX12 `CommandBuffer_StateTracker` TLS 缓存 & VK NR `VkFence` 延迟销毁**。
3. **R-12 统一 `Dx12FenceTimestamp.h` 并给 `GpuTime_Dx12` 补真实围栏门控**。
4. **R-06 HoYoShade BeforeSR 零等待架构演进**：按实机 `PipelineTiming` 录得的 `BeforeSrWait` 真实占比决定是否将 MXAO/Launchpad 抽离为原生 DX12 环形 CB Pass，或维护轻量 ReShade uniform-ring 分支。
5. **巨石文件分批拆分**：优先拆 `VulkanwDx12_Hooks.cpp` 样板与 `menu_common.cpp` 子页签。

---

## 七、实机日志专项取证（对齐 6.2 Astra 四项核查任务，2026-11-24）

> **本节全部结论均严格绑定真实日志与源码行号，不以估算冒充实测**：  
> - **崩铁实机日志（PID `200236`）**：`D:\APPS\test\TEST\HoYoShadeHub_Portable_1.4.5.0_x64_Full\OptiScaler\local\F6-ASI\logs\hkrpg_bilibili\OptiScaler.log`（`33,402,089 B`，`280,686` 行，加载 `OptiScaler v0.1.29-final (0bd40fa)`，时间跨度 `08:28:03.364 → 08:35:21.406`，渲染/呈现主线程 `tid=199888`，`QPC hz=10,000,000`）。  
> - **崩铁运行配置**：`...\cache\games\hkrpg_bilibili\OptiRuntime\784CEF0274B47D8E\OptiScaler.ini`（MOD：`D:/APPS/Rocket 管理器最新版/backing/Mods/SR/知更鸟•晴歌`；BeforeSR 预设：`C:\Users\thx11\AppData\Local\OptiScaler\HoYoShade\StarRail\BeforeSR.ini`）。  
> - **绝区零实机故障证据**：[runtime-94560.txt](../build/zzmi-crashes-20261123/runtime-94560.txt)、[runtime-evidence.txt](../build/zzmi-crashes-20261123/runtime-evidence.txt)、[memory-pressure-evidence.txt](../build/zzmi-crashes-20261123/memory-pressure-evidence.txt) 与 [F6-ZZMI-DX12.md](F6-ZZMI-DX12.md)。

---

### 专项 1（P0）｜崩铁 PID `200236`（`08:32–08:34`）卡顿究竟耗在哪里

#### 1.1 首先确认：`dx11Sync` 与 `dx11SignalSubmit` 257 ms 峰值是否为同一次父子嵌套调用？
**结论：是，100% 为同一次直接父子嵌套调用（全运行 `22/22` 次高耗时样本全部严格嵌套，绝不可相加）。**
- **源码证明**（[dx11_with_dx12_sc.cpp:1778-1817](../OptiScaler/with_dx12/dx11_with_dx12_sc.cpp#L1778-L1817)）：
  - 父作用域 `Dx11wDx12SC::_WaitDx11ThenDx12()` 创建 `CallerCpuTrace::Op::Dx11Sync`（L1781）；
  - 内部依次顺序嵌套 3 个子作用域：`Op::Dx11Signal`（`_dx11Context4->Signal`，L1789）→ `Op::Dx11Flush`（`_dx11Context4->Flush`，L1800）→ `Op::CopyQueueWaitSubmit`（`_dx12CommandQueue->Wait`，L1807）。
- **PID `200236` 实机 257 ms 峰值 QPC 对齐证据**（全部位于 `tid=199888`）：
  - 子调用 `L165367` [`08:32:58.268742`] `op=dx11SignalSubmit`：`qpc=5380202159069..5380204734538` = **`257.547 ms`**（`requiredFence=4913`）
  - 父调用 `L165368` [`08:32:58.268774`] `op=dx11Sync`：`qpc=5380202159069..5380204734996` = **`257.593 ms`**
  - 两者 `qpcStart` **逐 tick 完全一致**，子调用结束后仅余 **`0.046 ms`**（`Flush` + `QueueWait`）。全段 `08:32–08:34` 内 `dx11Flush` 无一次 `>= 20 ms`（仅早段 `08:29:59.653` 出现过一次 `dx11Sync=417.126 ms` = `dx11SignalSubmit 282.079 ms` + `dx11Flush 134.992 ms` + `0.055 ms`）。

#### 1.2 `08:32–08:34` 最慢 10 个源帧 QPC 嵌套与归因表（均位于 `tid=199888`，`hz=10 MHz`）

> 表格按类别分为 **A. 活跃渲染/交互期最慢源帧（7 帧）** 与 **B. 场景加载/切图无 SR 停顿期最慢源帧（3 帧）**，逐帧按真实 `qpcStart..qpcEnd` 嵌套展开，绝不把父子 span 重复累加。

| # | 类别 / 时间与日志行 | 源帧总间隔（`presentEntryInterval` / `FGPresent Frametime`） | QPC 嵌套调用链（按实际执行顺序，单位 ms） | 最长已知 CPU 阻断 | 尚未归属间隔 | 独立 GPU 排队证据（邻近 `R858 Reflex raw`） |
|---|---|---|---|---|---|---|
| **1** | **A. NR 运行时重建**<br>`08:33:59.689` (`L212404–L212425`) | `792.302 ms` (`FGPresent Frametime`, `frame=5616`) | `presentOutsideUnknown` (`766.829 ms`, `5380811281437..5380818949730`) 内含：<br>└─ `srEvaluate` (`749.548 ms`, `5380811442554..5380818938029`)<br>&nbsp;&nbsp;&nbsp;└─ **`srNrAfter` (`742.917 ms`, `5380811504168..5380818933335`)**（`L212400–212402` 现场重新加载 `nvngx_dlssnr.dll` 并同步创建 NR 模型 feature `epoch 5617`） | **`srNrAfter` = `742.917 ms`**（主线程同步重建 DLSS-NR 模型） | **`17.281 ms`**（`766.829 - 749.548`，游戏侧 DX11 渲染录制与前后间隔） | **有**：紧后 `L212434` (`frame=5616`) `queue_ms=81.237`, `gpu_ms=44.790`, `gpu_active_ms=40.231`, **`before_gpu_ms=36.447 ms`**（且 `present_ms=20.393`, `driver_ms=7.763`），显示中度 GPU 排队，但远小于 `742.9 ms` CPU 重建本身。 |
| **2** | **A. 跨 API 同步+复制双阻断**<br>`08:33:06.628` (`L166364–L166380`) | `305.541 ms` (`presentEntryInterval`, `qpc=5380285278877..5380288334283`) | `interopPresent` (`304.186 ms`, `+0.000..+304.186`) 内含：<br>├─ `dx11Sync` (`174.779 ms`, `+0.151..+174.930`) → **`dx11SignalSubmit` (`174.708 ms`)** + `0.071 ms`<br>└─ `interopCopyInclusive` (`128.008 ms`, `+174.937..+302.946`) → **`copyExecuteSubmit` (`127.805 ms`)** + `0.203 ms` | **`dx11SignalSubmit` = `174.708 ms`**（次长 `copyExecuteSubmit` = `127.805 ms`，两段串行共占 `302.79 ms`） | **`1.355 ms`**（几乎 100% 归属完毕） | **无显著 DX12 排队**：`L166374` (`frame=4560`, 无 SR 期间空帧) `gpu_ms=0.093`, `before_gpu_ms=4.126`, `range_ms=521.216`；此前活跃帧 `L166218` (`frame=4559`) `before_gpu_ms=40.586 ms`。说明卡顿是 WDDM/DX11 提交反压而非该空帧 DX12 GPU 满载。 |
| **3** | **A. MI 停用拆迁 + DX11 Signal**<br>`08:34:58.409` (`L264734–L264781`) | `304.664 ms` (`presentEntryInterval`, `qpc=5381403091863..5381406138507`) | `interopPresent` (`290.182 ms`, `+0.000..+290.182`) 内含：<br>├─ **`PresentFrame`→`_CopyDx11BackBufferToShared` (`177.550 ms`, `08:34:58.104650→.282200`)**：`L264735` 触发 `MI session quarantined (tracking-disabled)` → `SaveUserState` + `Park` + `s.capture.reset()` 析构<br>├─ `dx11Sync` (`100.093 ms`, `+177.758..+277.850`) → **`dx11SignalSubmit` (`99.704 ms`)** + `0.389 ms`<br>└─ Copy + FG Present (`12.332 ms`, `+277.850..+290.182`) | **MI Present 准备/拆迁 = `177.550 ms`**（无独立 CallerCPU 子 span，由日志时间戳与代码路径闭合定位；次长 `dx11SignalSubmit` = `99.704 ms`） | **`14.482 ms`**（`304.664 - 290.182`，下帧游戏侧间隔；若仅看 CallerCPU 统计则前 `177.758 ms` 尚未打点） | **轻度排队**：同秒 `L264753` (`frame=6849`) `gpu_ms=45.032`, `gpu_active_ms=40.958`, `before_gpu_ms=9.034 ms`；下秒 `L265208` (`frame=6861`) `before_gpu_ms=30.023 ms`。 |
| **4** | **A. NR 二次重建**<br>`08:33:59.965` (`L212451–L212473`) | `275.784 ms` (`FGPresent Frametime`, `frame=5617`) | `presentOutsideUnknown` (`273.961 ms`, `5380818960118..5380821699724`) 内含：<br>└─ `srEvaluate` (`258.484 ms`) → **`srNrAfter` (`250.141 ms`)**（`L212449` 再次加载/构建 `nvngx_dlssnr.dll`） | **`srNrAfter` = `250.141 ms`** | **`15.477 ms`**（`273.961 - 258.484`） | 沿用 `L212434` (`frame=5616`) `before_gpu_ms=36.447 ms`；该帧本身无单独 Reflex 行。 |
| **5** | **A. NR 三次重建**<br>`08:34:01.616` (`L213641–L213663`) | `271.038 ms` (`presentEntryInterval`, `qpc=5380835503383..5380838213762`) | `presentOutsideUnknown` (`245.320 ms`) 内含：<br>└─ `srEvaluate` (`234.111 ms`) → **`srNrAfter` (`228.404 ms`)**（`L213637–213639` 重建 NR `epoch 5647`） | **`srNrAfter` = `228.404 ms`** | **`36.927 ms`**（含前段 `25.718 ms` 上帧 Present 收尾 + `11.209 ms` 游戏逻辑） | 邻近无异常高排队（稳态 GPU 约 `33–45 ms`），核心耗时完全在 CPU 侧 NR 同步重建。 |
| **6** | **A. 257 ms `dx11Signal` 峰值**<br>`08:32:58.270` (`L165363–L165376`) | `281.315 ms` (`FGPresent Frametime`) / `interopPresent = 259.486 ms` | `interopPresent` (`259.486 ms`, `5380202158187..5380204753042`) 内含：<br>├─ `dx11Sync` (`257.593 ms`, `+0.088..+257.681`) → **`dx11SignalSubmit` (`257.547 ms`)** + `0.046 ms`<br>└─ Copy + FG Present (`1.805 ms`) | **`dx11SignalSubmit` = `257.547 ms`**（`ID3D11DeviceContext4::Signal` 内核/驱动提交反压） | **`21.829 ms`**（`presentOutsideUnknown` 位于 `L165365` = `22.013 ms`） | **无当帧 Reflex 样本**（处于 `08:32:48–08:33:05` 无 SR 阶段，最近 Reflex `L165164` 停在旧 `frame=4557`），无独立证据表明是 DX12 侧 GPU 排队，指向 DX11 侧积压/加载提交反压。 |
| **7** | **A. NR 四次重建 + BeforeSR 超时代表帧**<br>`08:34:24.910` (`L234440–L234464`) / `08:33:09.406` (`L167793–L167800`) | `233.559 ms` (`frame=6136`) / `srEvaluate=52.809 ms` (`frame=4574`) | - `08:34:24`：`presentOutsideUnknown` (`229.045 ms`) 内含 `srEvaluate` (`217.204 ms`) → **`srNrAfter` (`199.642 ms`)**（`L234441` 切 `skin_requested=1` 重建 NR `epoch 6137`）<br>- `08:33:09`：`srEvaluate` (`52.809 ms`) 内含 **`HoYoShade BeforeSR prior batch wait` (`50.421 ms`, `WAIT_TIMEOUT=258`)** | `srNrAfter` = **`199.642 ms`** / `BeforeSrWait` = **`50.421 ms`**（另有 `08:32:24.088` `fgSdkPresent` 峰值 **`60.569 ms`**） | `11.841 ms` (`229.045 - 217.204`) / `2.388 ms` (`52.809 - 50.421`) | `08:33:09` 超时行 `L167793` 自带独立围栏证据：`prior_producer_value=7079`（等待前 `7078` → 等待后 `7079` 已完成），而 **`filter_fence_value=2505` 全程停在 `2504`**，直接证明 DX12 GPU 滤镜队列未在 50 ms 内完成！ |
| **8** | **B. 切图/无 SR 停顿 #1**<br>`08:32:50.817` (`L165118–L165130`) | `2,576.691 ms` (`presentEntryInterval`, `qpc=5380104456966..5380130223876`) | 本帧处于长达 `18,226.440 ms` 的无 SR 区间（`L166070 srEntryInterval`）；`L165089` 已执行 `StarRail FG input gap: SDK Off+retain`。`L165130` `sdk_wall_ms=1.191 ms`，全段仅 `2.080 ms` 在 F6 Present 内 | F6 侧无 CPU 阻断（`interopPresent` = **`2.080 ms`**） | **`2,574.611 ms`**（`presentOutsideUnknown`，游戏主线程自身切图/加载/资产解压） | **无 GPU 排队**：`L165126` 仍停留在旧 `frame=4557`（`before_gpu_ms=2.673 ms`），证实此时 GPU 无新渲染提交，纯游戏主线程停顿。 |
| **9** | **B. 场景卡顿 #2**<br>`08:32:23.437` (`L147455–L147474`) | `1,279.603 ms` (`presentEntryInterval`, `qpc=5379843622844..5379856418877`) | `interopPresent` 仅占 `+0.000..+29.084 ms`（`29.084 ms`），随后 `srEntryInterval` (`1,167.307 ms`) 与 `presentOutsideUnknown` (`1,250.519 ms`) 同步空悬 | F6 侧仅 `29.084 ms`（无 `ge50` 阻断） | **`1,250.519 ms`**（`presentOutsideUnknown`，其中 `1,159.063 ms` 为 `srOutsideUnknown`，纯游戏引擎/Unity 主线程卡顿） | **有后续轻中度排队**：`L147471` (`frame=4014`) `before_gpu_ms=7.832 ms`；紧随其后 `08:32:23.988` (`frame=4022`) `before_gpu_ms` 升至 `24.581 ms` 并于 `08:32:24.088` 触发 `fgSdkPresent = 60.569 ms`。 |
| **10** | **B. 切图/无 SR 停顿 #3**<br>`08:32:52.489` (`L165156–L165164`) | `1,064.918 ms` (`presentEntryInterval`, `qpc=5380136292770..5380146941945`) | 同样处于 `08:32:48–08:33:05` 的 `18.2 s` 无 SR 切图期；F6 `interopPresent` 仅 **`2.564 ms`** | F6 侧无 CPU 阻断（`2.564 ms`） | **`1,062.353 ms`**（`presentOutsideUnknown`，游戏主线程加载） | **无 GPU 排队**：`L165164` 仍为旧 `frame=4557`（`before_gpu_ms=2.673 ms`）。 |

#### 1.3 本局崩铁卡顿归因总结
1. **秒级大卡（1.0–2.6 s，`08:32:23`、`08:32:48–08:32:52`）**：**97%+ 为 `presentOutsideUnknown` / `srOutsideUnknown`**（游戏主线程自身切图/场景加载），F6 本身仅耗 `2–29 ms`。
2. **百毫秒级 F6 侧真实卡顿（4 大可定位真因）**：
   - **第一名：`DlssNr_Dx12::Dispatch` 同步重建 NGX DLSS-NR feature**（`srNrAfter` 实测 `742.9 ms`、`250.1 ms`、`228.4 ms`、`199.6 ms`，每次调整 NR 参数/皮肤独立开关/自动遮罩都卡死主线程 `tid=199888`）；
   - **第二名：DX11→DX12 跨 API 同步提交反压**（`dx11Sync` 内嵌套 `dx11SignalSubmit` 实测 `257.5 ms`、`174.7 ms`、`104.7 ms`、`99.7 ms`，并伴随 `copyExecuteSubmit` `127.8 ms`，集中爆发在 `08:32:55–08:33:06` 切图重绘密集期）；
   - **第三名：MI 开关停用时的同步 Present 准备/拆迁**（`08:34:58.104→.282`，`177.55 ms` 落于 `PresentFrame` 到 `_CopyDx11BackBufferToShared` 之间，当前缺少独立 CallerCPU span）；
   - **第四名：FG SDK Present 与 HoYoShade BeforeSR 围栏等待**（`fgSdkPresent` 峰值 `60.569 ms` / `50.994 ms`；`HoYoShade BeforeSR` 3 次命中 `50 ms` 超时 `49.8–50.4 ms` + `600–1,199` 次数毫秒级等待）。

---

### 专项 2（P0）｜顶部“启用所选入口”关掉再打开，为什么同局难以恢复

#### 2.1 完整状态机链路追踪（与管线排队为完全独立的问题）
1. **关闭入口**（[menu_common.cpp:3512-3521](../OptiScaler/menu/menu_common.cpp#L3512-L3521) → [GimiRuntime.cpp:4816-4834](../OptiScaler/mods/gimi/GimiRuntime.cpp#L4816-L4834) `Configure`）：
   - `Configure()` 置 `contractRevision = 0`、`enabled = false`，并在 L4828–4829 执行：
     ```cpp
     if (!want && !mi::textures::Enabled() && mapCaptureLive.exchange(false, std::memory_order_acq_rel))
         captureRouting.LoseAll(CaptureLoss::TrackingDisabled);
     ```
   - `CaptureEnabled()`（`Enabled() || mi::textures::Enabled()`）瞬间变 `false`，所有 D3D11 创建钩子与上下文写/拷贝/映射/SO/Dispatch 监听全部短路退出。
2. **关闭后的首次源 Present**（[GimiRuntime.cpp:7015, 7044, 7053-7058](../OptiScaler/mods/gimi/GimiRuntime.cpp#L7015-L7058)）：
   - L7015：`if (captureRouting.Lost()) LostCoverage(s);` → 将 `s.capture->opaque = true` 并隔离旧 Session，产出 PID `200236` 实机日志 **`L264735` [`08:34:58.104650`]：`MI session quarantined: captureGeneration=1 sessionGeneration=1241 firstLoss=tracking-disabled matched=106565 executed=104997`**。
   - L7044：`Park(s)`（L4678）关掉 `dispatchCaptureLive`、置 `accepting = false`、将 `s.active` 移入 `s.retired` 或释放。
   - **L7053–7058（全量清零断点）**：只要按需贴图 `mi::textures::Enabled()` 为 `false`，立即执行 **`captureRouting.Clear(); s.capture.reset(); s.candidates = {}; s.captureConfirmed = false;`**，彻底销毁 `captureGeneration = 1` 的 `Capture` 上下文！
3. **重新打开入口**（`Configure(enabled=true)` → [GimiRuntime.cpp:5008-5076](../OptiScaler/mods/gimi/GimiRuntime.cpp#L5008-L5076) `DeviceCreated(..., PresentOwner)` → [GimiRuntime.cpp:4700-4782](../OptiScaler/mods/gimi/GimiRuntime.cpp#L4700-L4782) `ApplySelection`）：
   - 下一次源 Present 进入 `DeviceCreated(..., CaptureSource::PresentOwner)`，因 `s.capture` 已为 `nullptr`，L5034–5036 分配一个**全新空白 `Capture`** 并赋予全新代次（PID `200236` 实机日志 **`L267698` [`08:35:02.663339`]：`MI request 4 applied: captureGeneration=69742 sessionGeneration=69751`**）。
   - 然而，游戏里早已创建并持续复用的所有 D3D11 COM 对象（VS/PS/CS、InputLayout、IB、纹理、SRV、蒙皮 VB），其 `SetPrivateDataInterface` 挂接的 `GameTag` 里记录的全是旧代次 `generation = 1`！
   - `FindGameResource`（L521）、`FindGameView`（L526）、`FindGameShader`（L620）、`FindGameLayout`（L660）**全部强校验 `owner->generation == capture->generation`（`1 != 69742`）**，导致重开后所有现存对象全部返回 `nullptr`！PID `200236` 实机 `L267751–L267752` 直接印证：**`capture=69742 session=69751 draws=315 probes=0 candidates=0 indexBytes=0 ready=0`（`matched`/`executed` 永久卡死在关前的 `106565 / 104997`）**。

#### 2.2 六类对象逐项对照：关闭期间失效内容 vs 重开后真实重建事件

| 对象类别 | COM 标签与代次校验位 | 关闭期间会失效什么 | 现行代码下重开时能从哪个真实事件重建 | 架构层面的客观可保留边界（设计参考） |
|---|---|---|---|---|
| **1. 着色器（VS/PS/CS）** | `ShaderTag`（L486）<br>`FindGameShader`（L620）：`identity.generation == capture->generation` | 旧代次标签被 `1 != 69742` 拒收；关闭期间新建的着色器因 `!CaptureEnabled()` 未挂标签且未做字节码反射。DX11 **无法**从既有 `ID3D11*Shader` 读回原始 DXBC。 | **仅限游戏重新调用 `CreateVertexShader / CreatePixelShader / CreateComputeShader`**（通常需切大场景或重启；角色在场时几乎不会重建）。 | D3D11 着色器字节码创建后**100% 不可变**；只要创建钩子在停用期间仍保持轻量登记（或跨 `captureGeneration` 承认同一 `ID3D11Device` 上的不可变创建标签），现存着色器永不失效。 |
| **2. 输入布局（InputLayout）** | `LayoutTag`（L485）<br>`FindGameLayout`（L660）：`owner->generation == capture->generation` | 同上，旧代次被拒收；关闭期间新建布局未登记。DX11 **无 API** 从既有 `ID3D11InputLayout` 反查 `D3D11_INPUT_ELEMENT_DESC`。 | **仅限游戏重新调用 `CreateInputLayout`**。 | 同为创建后**100% 不可变**对象；保持设备级不可变创建元数据即可免重建。 |
| **3. 索引缓冲（IB）** | `ResourceTag`（L483）<br>`FindGameResource`（L521）+ L2999 `OldGeneration` | 1. 旧代次 `readGeneration=1 != 69742` 全拒；<br>2. 对**可变 IB**（`DEFAULT`/`DYNAMIC`），关闭期间因 `mapCaptureLive=false` 漏看 `Map`/`UpdateSubresource`/`CopyResource`，其 CPU 内容快照与内容哈希实质不可信。 | **新建 `CreateBuffer`**；或（若放开可变重建）重开后对整块缓冲发生一次**完整覆盖写入**（`MAP_WRITE_DISCARD` / 整缓冲 `UpdateSubresource` / 从已知源整块 `CopyResource`）。 | `D3D11_USAGE_IMMUTABLE` IB 创建后永不可写，关停期间不可能被修改；可变 IB 必须在关闭期间标记脏/不可信，重开后仅在观测到新的完整写入或重建后才重新生效。 |
| **4. 材质（纹理 & SRV）** | `ResourceTag`（L483）+ `ViewTag`（L484）<br>`FindGameView`（L526）：校验 `resource->readGeneration == capture->generation` | 1. 旧代次全部被拒；<br>2. 关闭期间对可变 `DEFAULT`/`DYNAMIC` 纹理的流式上传（`UpdateSubresource`/`CopySubresourceRegion`/`Map`）或 RT/UAV 写入被漏看，`contentKnown`/`streamTextureValid` 失效。 | **纹理流式卸载后重新 `CreateTexture2D` + `CreateShaderResourceView`**，或重开后收到来自已验证 CPU 源的完整表面上传。 | `SRV` 描述符本身与 `IMMUTABLE` 纹理均不可变；仅可变纹理的内容哈希在关闭期间失效（若关停期间保持极轻量的“写入置脏”监听，未写入过的纹理内容仍可信；已写入的必须等重建/全覆写）。 |
| **5. 当前姿态（Current Pose，CS 蒙皮 / SO 输出 VB0）** | `GameResource::HasDispatchWrite(sessionGeneration, meshFrame)`（L2436, L2665）<br>SO：`soCursorKnown` + `streamCoverage`（L1686） | 关闭期间 `dispatchCaptureLive=false`、`streamCaptureLive=false`，期间所有 CS 蒙皮派发与 SO 写入未观测；且新 Session 换了 `sessionGeneration=69751`。 | **重开后下一帧游戏真实执行的蒙皮 `Dispatch`（或 SO 写入）即可天然重建**——但前提是该 Dispatch 的 **CS 着色器 + 输入位置/权重缓冲 + 输出 UAV/VB0** 未因旧 `captureGeneration` 被拒！在现行全清 `captureGeneration` 下，因前置 CS/缓冲被拒，当前姿态也连锁无法重建。 | 每帧由 GPU 蒙皮重新生成，本身**天然具备次帧自愈能力**，唯一阻塞是前置 CS/缓冲/布局代次断裂。 |
| **6. 历史姿态（History Pose，上帧运动矢量 VB3）** | `PreviousDispatchVertex`（L2680–2701）：强校验 `previous.HasDispatchWrite(generation, previousPresentedMeshFrame)` + `isolated` + `meshInputs` 一致 + `deviceGeneration == capture->generation` | 关闭前及关闭期间写入的姿态均不带新 `sessionGeneration`，也不匹配重开后的 `previousPresentedMeshFrame`。 | **重开后经过 1 个完整源帧即可自动重建**：重开第 `N` 帧执行新蒙皮写出当前姿态（`session=new, frame=N`）并完成真实源 Present（推进 `previousPresentedMeshFrame = N`）；第 `N+1` 帧写出新当前姿态（`frame=N+1`），此时 VB3 持有的第 `N` 帧姿态天然满足 `HasDispatchWrite(new, N)`！ | 第 `N` 帧（重开首帧）**必须**拒绝把关前/关中旧姿态冒充历史姿态（安全回退），到第 `N+1` 帧自然恢复完整运动矢量历史。 |

#### 2.3 最小回归场景设计（验证“关前已创建、关闭期间被更新、重开后仍使用同一对象”且不读旧姿态）
- **宿主与对象准备（单 DX11 设备 / WARP 离线可执行，无需游戏进程）**：
  1. **关前阶段（Enabled=true，帧 `F1`、`F2`）**：
     - 创建并保留全程复用不销毁的 COM 对象：`VS`/`PS`/`CS`（蒙皮着色器）、`InputLayout`、`IMMUTABLE` 角色 `IB`、1 张 `IMMUTABLE` 贴图 `TexStatic` + SRV、1 张 `DEFAULT` 可变贴图 `TexMut` + SRV、2 块动态双缓冲姿态输出 `VB_PoseA` / `VB_PoseB`（带 UAV+VB）。
     - `F1` 写入姿态标记值 `pose=1.0` 到 `VB_PoseA` 并 Present；`F2` 写入 `pose=2.0` 到 `VB_PoseB`（VB3 绑 `VB_PoseA`），校验像素替换与运动矢量匹配成功（`executed > 0`）。
  2. **关闭阶段（`Configure(enabled=false)`，帧 `F3`、`F4`）**：
     - Present 触发 `tracking-disabled` 与 `Park`；
     - **在关闭期间对同一 COM 对象原地更新**：用 `UpdateSubresource` 把 `TexMut` 覆写为新颜色（哨兵色 `0xDEADBEEF`），并在 `F3`/`F4` 用蒙皮 CS 把**旧/停用期姿态哨兵值 `pose=99.0`（错位顶点偏移）**写入 `VB_PoseA` / `VB_PoseB` 并 Present。
  3. **重开阶段（`Configure(enabled=true)`，帧 `F5`、`F6`，全程继续绑定同一个 `VS/PS/CS/Layout/IB/TexStatic/TexMut/VB_PoseA/VB_PoseB`）**：
     - **`F5`（重开第 1 帧）**：游戏蒙皮 CS 写入新姿态 `pose=5.0` 到 `VB_PoseA`，历史槽 `VB3` 仍绑着关闭期间被更新为 `99.0` 的 `VB_PoseB`。
     - **`F6`（重开第 2 帧）**：游戏蒙皮 CS 写入新姿态 `pose=6.0` 到 `VB_PoseB`，历史槽 `VB3` 绑 `F5` 的 `VB_PoseA`（`pose=5.0`）。
- **断言清单（如何证明既能恢复又绝不读到旧姿态）**：
  1. **`TexMut`（关闭期间被更新的可变对象）**：在 `F5`/`F6` 必须被判定内容未知/失效（不按关前旧内容哈希误替换），除非在重开后再次发生完整 CPU 覆盖写入。
  2. **`VS/PS/CS/Layout/IB/TexStatic`（不可变对象）**：重开后在 `F5` 即可恢复识别（`probes > 0`、`pipeline ready > 0`）。
  3. **绝不读到旧姿态（核心验证点）**：
     - 在 `F5`（重开首帧）：读取 `SRMI physical pose` 与像素/输出缓冲，**断言 `slot=3`（历史姿态 `VB_PoseB`，内含 `99.0` 哨兵偏移）被 `PreviousDispatchVertex` 严格拒绝**（`writer.session != newSession || writer.frame != previousPresentedMeshFrame`），输出像素/运动矢量中**绝不出现 `99.0` 哨兵位移**；
     - 在 `F6`（重开次帧）：`slot=0` 实测 `pose=6.0`（`writerFrame=F6`），`slot=3` 实测 `pose=5.0`（`writerFrame=F5 == previousPresentedMeshFrame`），全链路恢复正常替换且零残留 `99.0` 哨兵！

---

### 专项 3（P1）｜核实 `GimiBufferCompute` 与 `HoYoShade BeforeSR` 对 PID `200236` 的实际贡献

#### 3.1 `GimiBufferCompute::ReadScalar`（同步 `Map`）对 PID `200236` 的实际贡献：**0 次调用 / 0 ms**
- **语法与代码入口核实**：[GimiPlan.cpp:923-943](../OptiScaler/mods/gimi/GimiPlan.cpp#L923-L943) → [GimiCommands.cpp:814-827](../OptiScaler/mods/gimi/GimiCommands.cpp#L814-L827) → [GimiRuntime.cpp:2850-2870](../OptiScaler/mods/gimi/GimiRuntime.cpp#L2850-L2870) → [GimiBufferCompute.cpp:557-578](../OptiScaler/mods/gimi/GimiBufferCompute.cpp#L557-L578)。触发 `ReadScalar`（即同步 `CopyResource + Map(D3D11_MAP_READ, 0)`）的唯一 INI 指令是 `store = $var, Resource..., floatIndex`（`CommandOp::StoreBuffer`）。
- **追查晴歌全部实际 INI 与 SRMI 宿主库**：
  - `D:\APPS\Rocket 管理器最新版\backing\Mods\SR\知更鸟•晴歌\...\Robin•Summeretto_SFW.ini`（1,338 行）与 `Robin_MaskTransparency.ini`（191 行）：**0 条 `store =` 指令**。其计算相关命令仅为绑定 `Resource\SRMI\PositionBuffer = ref ResourceRobin•Summeretto*PositionCS` / `BlendBuffer`（交给 `Config/SR/SRMI/BatchedPose.ini` 做纯 GPU 侧 `cs-u0`/`cs-u7` 计算蒙皮），以及 `[CustomShaderElement]` 绘制开关 UI。
  - `Config/SR/d3dx.ini`、`SRMI/BatchedPose.ini`、`SRMI/main.ini`：**均无 `store = $var, Resource...` 指令**。
- **PID `200236` 当局日志实测**：
  - `bufferReads` 记录数：**`0`**；
  - `SRMI GPU timing`（36 帧真实硬件时间戳采样）：`originalDispatch` 中位 `0.0539 ms`（最大 `0.4221 ms`）、`skinning` 中位 `0.1372 ms`（最大 `0.4536 ms`）、`vertexCopy` 中位 `0.0524 ms`（最大 `0.3732 ms`）、`draw` 中位 `0.0225 ms`（最大 `0.0256 ms`）——**晴歌蒙皮全套 GPU 耗时总计仅 ~`0.27 ms/帧`**。
- **审查稿“8–20 ms”来源标明**：为 **通用 DX11 即时上下文同步 `Map(READ)` 清空管线的工程估算值**（仅当未来加载确实含 `store = $var, Resource...` 的 MOD，例如血条/数值计算读回类 MOD 时才成立），**并非 PID `200236` 实测值**。
- **低成本补测点**：第一轮已在 [GimiBufferCompute.cpp:574](../OptiScaler/mods/gimi/GimiBufferCompute.cpp#L574) 接入零锁 QPC 采样 `PipelineTiming::RecordCpuBlock(GimiSyncReadback, ms)`（每次 `ReadScalar` 仅加两次 QPC 差值与 1 次原子写入，未调用时 0 开销）；只需在实机载入含 `StoreBuffer` 的 MOD 时读取 HUD/日志计数即可获得当局实测值。

#### 3.2 `HoYoShade BeforeSR` 对 PID `200236` 的实际贡献：**确实启用、真实等待 `600–1,199` 次、超时 3 次（每次 ~50 ms）**
- **是否启用**：启动时 `08:28:03` 为 `HoYoShade.Enabled: false`（`L111`），但用户在 **`08:30:38.589`（`L80016`）局内热开启 `enabled=true stage=before-sr`**，加载 `BeforeSR.ini` 中的 **2 个重滤镜**：`MartysMods_Launchpad@MartysMods_LAUNCHPAD.fx` + `MartysMods_MXAO@MartysMods_MXAO.fx`（`MXAO_USE_LAUNCHPAD_NORMALS=1`，`techniques=2 depth_bound=true`），随后持续交付 **`> 4,200` 帧**（`L261447` `report_count=4200` @ `08:34:54`，持续到 `08:35:16` 源帧 `7215`）。
- **GPU 硬件时间戳实测**（`HoYoShade BeforeSR GPU`，`L99495`–`L261485`）：`input_ms = 0.100–0.171 ms`，`effects_ms = 1.567–2.743 ms`，`copyback_ms = 0.040–0.046 ms`（总 GPU 约 `1.7–3.0 ms`）。
- **哪些帧真的等了 fence（CPU 阻断实测）**：
  - **命中等待并成功放行**（`wait_result=0`，因 `HoYoShade.cpp:1559` 周期限频仅打印 `report_count=1, 2, 3, 600, 1200...`）：
    - `L99455` (`frame=2571`, `wait_ms=3.012 ms`, `report_count=1`)
    - `L99494` (`frame=2572`, `wait_ms=3.011 ms`, `report_count=2`)
    - `L99534` (`frame=2573`, `wait_ms=4.484 ms`, `report_count=3`)
    - `L278581` (`frame=7215`, `wait_ms=0.792 ms`, `report_count=600`)
    - → 实锤本局 `08:31:12–08:35:16` 期间**实际触发 `BeforeSR` 围栏等待的帧数在 `600–1,199` 帧之间**（约占总滤镜帧的 13%–26%）。
  - **命中 50 ms 超时回退原色**（`wait_result=258 = WAIT_TIMEOUT`，独立计数，精确 **3 帧**）：
    1. `L167793` [`08:33:09.403`] `source_frame=4577`：`wait_ms=50.421 ms` → 同帧 `L167800 srEvaluate=52.809 ms`；
    2. `L175528` [`08:33:18.154`] `source_frame=4756`：`wait_ms=49.936 ms` → 同帧 `L175535 srEvaluate=52.547 ms`；
    3. `L277640` [`08:35:14.434`] `source_frame=7186`：`wait_ms=49.815 ms` → 同帧 `L277646 srEvaluate=52.323 ms`。
- **审查稿“50 ms 等待预算”来源标明**：精确代码常量 [HoYoShade.cpp:1544](../OptiScaler/integration/HoYoShade.cpp#L1544) `constexpr DWORD WaitBudgetMs = 50;`，且在 PID `200236` 中**3 次真实撞线**。
- **低成本补测点**：第一轮已在 [HoYoShade.cpp:1551](../OptiScaler/integration/HoYoShade.cpp#L1551) 接入无锁 `PipelineTiming::RecordCpuBlock(BeforeSrWait, waitMs)`；若需统计全量分位数（p50/p95/total），只需在 `ManagedBeforeSrBatchBlocker` 的每 600 次汇总日志里附带 `sum_wait_ms` 与 `max_wait_ms` 两个累加器（零分配、零锁、每 600 帧打印一次）。
- **结论（谁先做）**：按 PID `200236` 实证，**`HoYoShade BeforeSR` 是当局真实高频阻断（600+ 次等待 + 3 次 50 ms 超时），而 `GimiBufferCompute::ReadScalar` 在晴歌当局贡献为 0**；因此工程优先级上，**BeforeSR 零等待改造（以及更靠前的 NR 异步重建 + DX11 Signal 反压 + MI Park 拆迁减抖）明确优先于 `GimiBufferCompute` 异步读回**。

---

### 专项 4｜绝区零原生 DX12 `DEVICE_HUNG (0x887A0006)` 证据审计（`runtime-94560.txt` 及同批三局）

#### 4.1 逐局核实已归档硬证据（严格区分“已证明”与“缺口”）
| 局次（PID / 构型） | 最后正常 Present 与时间线 | 驱动/系统事件与游戏报错 | 已知队列/围栏信息 |
|---|---|---|---|
| **PID `94560`**（[runtime-94560.txt](../build/zzmi-crashes-20261123/runtime-94560.txt)，`F2206B25`，加载 `RemielleDX12.ini`） | `15:26:55.793` 记录单次 `ZZMI skin submit` `prepare_ms=64.013 ms`（`queue=0x2b078521300`, `producers=17`, `snapshots=2`, `replacements=0`）；<br>`15:27:40.741` 失焦 → `15:27:40.818` Streamline 关 DLSS-G 并把 `SetMaximumFrameLatency` 从 `6 → 1`；<br>`15:27:42.645` 最后一次成功 `FGPresent Result: 0`；<br>`15:27:42.688` `F5 actual MFG: presented 1, status 0`。 | `15:27:43.904`（距末次成功 Present 仅 **1.26 s**）Windows System Event **153**（`nvlddmkm`, `\Device\Video3`, `GPUID: 100`）；<br>Unity `Player.log:258`：`ID3D12Resource::Map (timestamp query buffer)` 返回 `0x887A0005`，`GetDeviceRemovedReason() = 0x887A0006`（`DXGI_ERROR_DEVICE_HUNG`）。 | 仅知 `queue=0x2b078521300`；`15:27:16.890` VRAM 用量 `4.62 GB`（无 OOM）。**未记录**末次完成的围栏号、首个未完成命令列表或 DRED 面包屑。 |
| **PID `161836`**（[runtime-evidence.txt](../build/zzmi-crashes-20261123/runtime-evidence.txt)，加载 `RemielleDX12.ini`） | `14:25:51–52` 正常替换 `replacements=14, textured=8`（`prepare_ms=0.89–1.32 ms`）及一次 `prepare_ms=48.299 ms`（`snapshots=2`）；<br>`14:27:14.871` 最后一次正常 `FGPresent Result: 0`；<br>`14:27:21.998` F6 返回 `sdk_result=0x887A0001`（未调用 SDK Present，`provider_frame=2592`）。 | `14:27:17.179`（距末次正常 Present **2.31 s**）`nvlddmkm` Event **153**；<br>Unity `Player.log:264`：`IDXGISwapChain::Present1` 失败 `0x887A0001`，`device removed reason = 0x887A0006`。 | 同上，仅知 `provider_queue=0x166798236F0`，无 DRED / 故障命令列表证据。 |
| **PID `140616`**（[memory-pressure-evidence.txt](../build/zzmi-crashes-20261123/memory-pressure-evidence.txt)，`F2206B25`） | `16:05:19.106` Streamline `d3d12.cpp:1427[waitCPUFence]` 等待 GPU fence **`5662`** 超时 `500 ms`；<br>`16:05:19.680` 再次等待 GPU fence **`5663`** 超时 `500 ms`（VRAM `3.66 GB / 7188 MB`，无 OOM）。 | 同秒 `nvlddmkm` Event **153**；`16:05:47` Application Hang 1002；<br>Unity `Player-prev.log:247`：`Map (timestamp query buffer)` `0x887A0005` / `0x887A0006`。 | **最接近故障点的围栏证据**：Streamline 呈现队列首个未完成围栏停在 **`5662 / 5663`**（500 ms 未推进），但仍无 DRED 指向该围栏区间内的具体命令列表是 ZZMI 蒙皮写入还是 FG/游戏绘制。 |

#### 4.2 沿实际提交队列定位的诚实边界与最高嫌疑链路
1. **证据缺口（必须明确，不编造归因）**：
   - `runtime-94560.txt` 仅有 21 行摘录，原 `nap_cn\OptiScaler.log` 已被后续 PID `131404` 覆写；三局存档均**未开启 DRED（`ID3D12DeviceRemovedExtendedData1`）**，且未在 `DEVICE_REMOVED` 时打印 `ZzmiRecording::Retirement` 各队列的 `issued / completed` 与在途 `Epoch` 清单。
   - 因此，**当前已存档证据尚不足以把 `94560 / 161836 / 140616` 的 `0x887A0006` 唯一指认到某一笔具体的 ZZMI 蒙皮写入、FG 读取或游戏原绘制**（与 [F6-ZZMI-DX12.md:3, 106](F6-ZZMI-DX12.md#L3) 的既有判断一致）。
2. **源码级静态排查发现的 3 条可验证嫌疑路径（均沿真实提交队列）**：
   - **嫌疑 A（ZZMI 蒙皮提交与 `ExecuteCommandLists` 注入顺序）**（[ZzmiDx12.cpp:1550-1580, 1669-1680](../OptiScaler/mods/zzmi/ZzmiDx12.cpp#L1550-L1580)）：
     - 在 `F2206B25`（未合入第一轮 `SkinScratchPool` 之前），每次 `SnapshotPalettes` / `PreparePose` 都在 `ExecuteCommandLists` 内现造 `CreateCommittedResource` + `CreateCommandAllocator` + `CreateCommandList`（实测 `prepare_ms=48.30 ms` / `64.01 ms`），并把 `[preparationList, gameList, snapshotList]` 插队提交到游戏 `queue` 上；
     - 特别注意 `ZzmiDx12.cpp:1506-1541`：`PreparePose` 读的是游戏原缓冲 `palette->address`（在 `SnapshotPalettes` 写入 `snapshot` 后才 `Transition(UAV -> NON_PIXEL_SHADER_RESOURCE)`），而 `preparationList` 插在 `gameList` **之前**执行、`snapshotList` 插在 `gameList` **之后**执行。若同一批次内 `gameList` 中的资源状态/屏障、或跨队列（Compute 队列写骨骼 → Direct 队列读骨骼）在失焦/切角色/延迟从 6 降到 1 时出现栅栏/状态竞态，GPU 会在 `preparationList` 或 `gameList` 的 `ExecuteIndirect` 处挂起。
   - **嫌疑 B（失焦瞬间 Streamline `SetMaximumFrameLatency 6 → 1` + DLSS-G 开关切换）**：
     - PID `94560` 在挂起前 `1.9 s` 恰好发生 `shouldInterpolate -> disabled` 与 `SetMaximumFrameLatency 6 -> 1`（`L89560–89564`），与 `161836` 切角色、`140616` Streamline `waitCPUFence(5662/5663)` 超时 500 ms 高度重合。
   - **嫌疑 C（历史 `F2206B25` 尚缺 `SkinScratchPool` 与无 DRED 证据）**：第一轮 `495f166` 已落地围栏退休复用池，消除了 `48–64 ms` 同步内核分配尖峰，但尚待实机复验是否消除 `0x887A0006`。
3. **下次复现即可一击定位的最低成本取证方案（不阻塞正常帧）**：
   - **① 启动期自动开启 DRED**（可选 INI 开关 `[Debug] EnableDred=true`，在 `D3D12CreateDevice` 前调用 `ID3D12DeviceRemovedExtendedDataSettings1::SetAutoBreadcrumbsEnablement(ENABLE_ONLY)` + `SetPageFaultEnablement(ENABLE_ONLY)`，正常帧几乎零开销）；
   - **② 设备移除一次性捕获钩子**：当任意 `GetCompletedValue() == UINT64_MAX` 或 `Present` 返回 `0x887A0005 / 0x887A0006` 时，立即从 `ID3D12Device::QueryInterface(ID3D12DeviceRemovedExtendedData1)` 转储：
     1. 故障队列的 **Last Completed Auto-Breadcrumb Op** 与 **First Incomplete Command List 名称/指针**（同时给 `ZZMI` 的 `preparation->list` / `snapshot->list` 和 `DLSSG` 的自建命令列表打 `SetName(L"F6_ZZMI_POSE_...")` / `L"F6_ZZMI_SNAP_..."` / `L"F6_FG_..."`）；
     2. `zzmi::Retirement` 所有未退休 `Epoch` 的 `queue / issued / completed / target` 与关联 `SkinPacket` 列表；
     3. DRED `PageFaultOutput` 故障 GPU VA 与 `zzmi::BufferRanges` / `SkinScratchPool` VA 区间比对（直接判断是 ZZMI 缓冲、游戏原缓冲还是 FG 缓冲越界/UAF）。


---

## 八、崩铁 PID `204064`（`985847c`）实机画面卡死根因与全链路性能取证（2026-11-24 `09:29–09:33`）

> **当局实机证据绑定**：  
> - **进程与构建**：`StarRail.exe` PID `204064`，加载 `OptiScaler v0.1.29-final (985847c)`，时间跨度 `09:28:59.925 → 09:33:57.539`，渲染主线程 `tid=181408`，物理呈现/菜单线程 `tid=206624`。  
> - **日志与系统证据**：`D:\APPS\test\TEST\HoYoShadeHub_Portable_1.4.5.0_x64_Full\OptiScaler\local\F6-ASI\logs\hkrpg_bilibili\OptiScaler.log`（`28,124,944 B`，`199,412` 行）、`C:\Users\thx11\AppData\LocalLow\miHoYo\崩坏：星穹铁道\Player.log`（`09:33:57` 正常退出）、Windows System/Application 事件日志（`08:51–09:36` 零 `nvlddmkm`/TDR/Event 153、零 Application Error 1000 / Hang 1002、零 CrashDump）。  
> - **运行配置**：`Upscalers.Dx11Upscaler=dlss_12`、`DLSSG.InterpolationCount=5`（6x）、`FrameGen.StarRailForceResident=true`、`DlssNr.Enabled=true / FinishedPicture=true / Precision=4 / VitEvery=1 / DetailReuse=false`、`HoYoShade.Enabled=true / Stage=1 (BeforeSR: Launchpad + MXAO)`。

---

### 1. 画面卡死根因（非崩溃、非 TDR、非系统未响应）

**结论**：卡死期间游戏底层仍在以 `~23.8 FPS`（`p50 = 42.03 ms`）持续渲染 SR / NR / 跨 API 复制，但因 **Streamline 返回 `result=39 (eWarnOutOfVRAM)` 触发了 F6 三个连环 Bug**，导致 `FG_Hooks::FGPresent` 永久置位 `_starRailUiFailed = true` 并触发 `QuarantineFailedTeardown`，随后连续 **556 帧（`09:33:30.600 → 09:33:54.773`，24.2 秒）直接跳过底层 `o_FGSCPresent` 并返回 `0x887A0001 (DXGI_ERROR_INVALID_CALL)`**，屏幕画面永久定格在最后一帧 `frame=4652`（`09:33:30.504`）直到用户手动关闭窗口。

#### 1.1 逐行实锤时间线
| 时间 / 日志行 | 事件与源码位置 |
|---|---|
| `09:33:27.295` | 物理显示端打开 OptiScaler 菜单（`menu_visible=false → true`，6x 物理端 `133 FPS`）。 |
| `09:33:30.504` (`L190074`) | 最后一次正常送显：`FGHooks::FGPresent Result: 0`（`frame=4652`）。 |
| `09:33:30.546 → .595` (`L190089`) | `HoYoShade BeforeSR` 命中 `50 ms` 围栏等待超时（`result=previous-effect-batch-still-pending`, `observation=4653`）。 |
| `09:33:30.600` (`L190116`) | `DLSSG_Dx12::Dispatch` 调用 `slDLSSGGetState` 返回 **`result=39 (eWarnOutOfVRAM)`**（`frame=4653, reportedMax=5, status=0`），`Dispatch` 返回 `false`。 |
| `09:33:30.600` (`L190117–L190119`) | `PrepareStarRailPresent(true)` → `SuppressStarRailGapForPresent`（[DLSSG_Dx12.cpp:626-658](../OptiScaler/framegen/dlssg/DLSSG_Dx12.cpp#L626-L658)）发送 `eOff \| eRetainResourcesWhenOff`，收到 **`result=39`** → `PrepareStarRailPresent` 返回 `StarRailPresent::Failed` → [FG_Hooks.cpp:2410-2411](../OptiScaler/hooks/FG_Hooks.cpp#L2410-L2411) **跳过 `o_FGSCPresent` 直接返回 `0x887A0001`**。 |
| `09:33:30.646` (`L190148–L190158`) | 次帧 `frame=4654`：`eOff+retain` 再收 `39`（`L190148`）→ 进入 `985847c` 的 `StarRailReleasePauseOptions`（清 `eRetainResourcesWhenOff`）同帧再发 `eOff` **仍收 `39`**（`L190149`）→ [DLSSG_Dx12.cpp:1371](../OptiScaler/framegen/dlssg/DLSSG_Dx12.cpp#L1371) 调用 **`FailStarRailUiFrame()`**（[DLSSG_Dx12.cpp:1127-1135](../OptiScaler/framegen/dlssg/DLSSG_Dx12.cpp#L1127-L1135)）永久置 **`_starRailUiFailed = true`** → `Deactivate()` → **`DisableRetainedProvider()`**（[DLSSG_Dx12_Lifetime.cpp:79-94](../OptiScaler/framegen/dlssg/DLSSG_Dx12_Lifetime.cpp#L79-L94)）继续硬编码 `eRetainResourcesWhenOff`，同帧连续 2 次以 `39` 失败（`L190150`、`L190154`，并触发 SL 警告 `L190155: Repeated slDLSSGSetOptions() call for the frame 4713`，印证前次 `set()` 已写入该帧选项但仍带回 `39` 警告）。 |
| `09:33:30.694` (`L190167–L190168`) | `DisableRetainedProvider()` 第 3 次 `Off+retain` 失败（`result 39`）→ 触发 **`QuarantineFailedTeardown`**（永久隔离 FG 直到进程退出）。 |
| `09:33:30.600 → 09:33:54.773` | 因 `_starRailUiFailed == true`，[DLSSG_Dx12.cpp:1312](../OptiScaler/framegen/dlssg/DLSSG_Dx12.cpp#L1312) 此后每一帧直接返回 `StarRailPresent::Failed`，[FG_Hooks.cpp:2410-2411](../OptiScaler/hooks/FG_Hooks.cpp#L2410-L2411) **连续 556 帧拒调 `o_FGSCPresent` 返回 `0x887A0001`**；直至 `09:33:56` 手动关窗（退出时 `L199412` `Dx11wDx12SC Release vetoed`）。 |

#### 1.2 修复必须同时闭合的三处逻辑（交 6.2 Astra 修复）
1. **绝不因 `eWarnOutOfVRAM (39)` 置永久 `_starRailUiFailed = true` 封杀基础 `Present`**：`FG_Hooks.cpp:2410` 的 `DXGI_ERROR_INVALID_CALL` 拒显仅适用于未验证导引输入会污染插帧的场景；FG 已停用/退避时必须放行基础 `o_FGSCPresent` 透传显示，杜绝画面锁死。
2. **`DisableRetainedProvider()` 遇 `eWarnOutOfVRAM` 必须退避清掉 `eRetainResourcesWhenOff`（且不与同帧 `SuppressStarRailGapForPresent` 重复调用 `slDLSSGSetOptions`）**：否则必然 3 连 `39` 送进 `QuarantineFailedTeardown`。
3. **正确处理 `mode == eOff`（已清 `eRetainResourcesWhenOff` 与 `eEnableFullscreenMenuDetection`）返回 `eWarnOutOfVRAM` 的语义**：`slDLSSGSetOptions` 本身不同步释放显存，需允许当前/下帧基础 `Present` 推进并由安全退休路径释放资源，避免单帧连续重入 4 次直接判终态隔离。

---

### 2. PID `204064` 全链路性能拆解（稳态 `09:31:00–09:33:25`，`n = 3,055` 源帧）

#### 2.1 帧时间与 Reflex 延迟实测（`n = 264` 有效 `estimated=false` 样本）
| 指标 | `p50` | `p90` | `p95` | `max` | 结论 |
|---|---:|---:|---:|---:|---|
| 源帧间隔 `FGPresent Frametime` | **`47.22 ms`** (`21.2 FPS`) | `52.57 ms` | `58.97 ms` | `151.71 ms` | 6x 物理端 `126–133 FPS` |
| Reflex `gpu_active_ms` | **`40.17 ms`** | `42.17 ms` | `42.72 ms` | `58.37 ms` | GPU 持续极度满载 |
| Reflex `gpu_ms` | **`45.16 ms`** | `47.27 ms` | `48.45 ms` | `63.05 ms` | 决定 `21.2` 源帧 FPS 的硬件天花板 |
| Reflex `before_gpu_ms` | **`16.55 ms`** | **`38.76 ms`** | **`40.01 ms`** | `66.39 ms` | GPU 队列长期积压 `0.4–0.9` 帧 |
| Reflex `queue_ms` / `range_ms` | **`61.66 / 62.50 ms`** | `84.46 / 84.92 ms` | `86.04 / 91.63 ms` | `109.06 / 132.63 ms` | 超过 `60 ms` 延迟目标 |
| Reflex `present_ms` / `driver_ms` | `0.18 / 4.59 ms` | `22.66 / 5.80 ms` | `23.53 / 21.77 ms` | `33.39 / 63.34 ms` | 重载尾帧出现 `22–24 ms` 驱动/呈现反压 |

#### 2.2 47.22 ms 源帧 GPU / CPU 逐段归因
1. **GPU 头号瓶颈 — `DLSS-NR` 独占 `59.1%` GPU 活跃算力**：
   - 稳态实测总 GPU **`p50 = 23.73 ms` / `p95 = 24.52 ms`**（`model_ms = 20.17 ms` + `resolve_ms = 3.07 ms` + `model_prepare = 0.34 ms`，`n=47`），配置为最重档位 `Precision=4, VitEvery=1, DetailReuse=false, 1440x896, passes=2`。
   - `HoYoShade BeforeSR`（`Launchpad + MXAO`）GPU 实测 **`p50 = 2.51 ms`**（`input 0.16 + effects 2.31 + copyback 0.05`，`max 3.64 ms`）。
   - 其余 `~14 ms` 活跃 GPU 承载游戏 DX11 渲染 + SRMI 晴歌（前局实测 `~0.27 ms`）+ `DLSS SR`（`2048×1280 → 2560×1600`）+ `RCAS` + `DLSSG 6x`（每源帧生成 5 张插帧）。
2. **CPU 主线程（`tid=181408`）逐段耗时**：
   - 游戏 DX11 渲染录制（`FGPresent finished → EvaluateDx11`）：`p50 = 11.42 ms`, `p95 = 16.22 ms`（场景加载期 `srOutsideUnknown` `3.0–8.3 s`）；
   - SR 跨 API 同步（`srSyncSignalSubmit`）：常态 `< 0.5 ms`，偶发 4 次 `ge50` 尖峰（`106.7 ms`、`70.8 ms`、`52.8 ms`）；
   - **`HoYoShade BeforeSR` CPU 墙钟（`EvaluateWithOutput → ProcessEvaluateParams`，头号高频 CPU 阻断）**：稳态 **`p50 = 4.85 ms`, `mean = 5.58 ms`, `p95 = 9.40 ms`, `p99 = 17.36 ms`, `max = 50.15 ms`**（`37.2%` 帧 `>= 5 ms`、`4.0%` 帧 `>= 10 ms`）；全运行 **`> 1,200` 次真实围栏阻塞**（`report_count=1200` @ `09:33:46` `wait_ms=27.482 ms`）+ **4 次撞 `50 ms` 超时墙**（`L40194`、`L55142`、`L140578`、`L190089`）；冻屏期无 `ReflexSleep` 缓冲时立刻暴露为 **`p50 = 29.56 ms` / `max = 65.87 ms`**；
   - SR + RCAS + NR CPU 录制 + 游戏后处理（`ProcessEvaluateParams → CopyDx11`）：`p50 = 2.51 ms`, `p95 = 3.24 ms`（冷启动/重建 `srNrAfter` 尖峰 `2,788.4 ms`、`411.4 ms`、`275.2 ms`）；
   - 跨 API 复制（`CopyDx11 → hkFGPresent`）：`p50 = 0.39 ms`, `p95 = 0.50 ms`（本局 `dx11Sync` 最大仅 `26.1 ms`）；
   - FG Dispatch + `o_FGSCPresent`：`p50 = 0.29 ms`, `mean = 6.29 ms`, `p95 = 23.48 ms`（切图期 `fgSdkPresent` 峰值 `361.1 ms` / `249.0 ms`）；
   - `ReflexSleep`（`FGPresent Result:0 → finished`）：`p50 = 24.13 ms`, `p95 = 30.66 ms`（最大 `31.40 ms`，因 GPU `45.16 ms` 满载而主动限速等待）。
3. **物理显示线程（`tid=206624`）6x 放大下的 `MenuOverlayDx` 重建开销（新发现）**：
   - `DLSSG 6x` 下每秒触发 **`126–133` 次物理 `LocalPresent`**，每次都重建 ImGui 树并录制提交 DX12 CommandList：
     - `menu_visible=false`（仅 FPS Overlay + 通知，`n=144`）：`ui_build` `p50 = 35.1 ms/s`（`max 112.8 ms/s`），单帧 `execute_cpu_ms_max` 最高 **`74.9 ms`**；
     - `menu_visible=true`（打开菜单，`n=100`）：`ui_build` `p50 = 49.3 ms/s`（`max 139.1 ms/s`），单帧 `ui_build_cpu_ms_max` 最高 **`100.96 ms`**，`execute_cpu_ms_total` 最高 **`155.18 ms/s`**。
   - **优化方向**：高倍率插帧下按源帧或 30/60 Hz 节流重建 `ImDrawData` / 复用离屏合成纹理，可削减 80%+ 物理呈现线程 CPU 开销并消除 `75–101 ms` 菜单尖峰。


---

## 九、两份 2026-11-24 交接落地与 F6 全局性能加固

### 9.1 根因定位（绑定实机日志）

1. **原神 PID `210864` 奥黛塔（7 部件，`L58741–L58747`）与沃雅妮莎（13 部件，`L127668–L127680`）偶发整套模型回退**：
   - 失败点均为 `bindingStage=resource-identity`，且同一帧 `packageWriterFrame == frame`、`packageWriterRev == revision`，但 `GameIdentity()` 中 `StreamProofCurrent()`（`soGap == captureRouting.StreamGapEpoch(soRouteSlot)`）失效。
   - 根因是 `GimiRuntime.cpp` 的 `StreamOutputTargets` / `StreamOutputDrawn` / `StreamOutputCleared` 使用 `try_to_lock(state.ownerMutex)`，一旦与其他线程撞锁即调用 `NoteStreamGap` 递增 `StreamGapEpoch`，导致同帧所有已写 SO 缓冲区集体失效；而同时有两个跨线程大户高频/长时持有 `ownerMutex`：
     - `InputFrame()`（L4870）在 Streamline 物理 Present 线程（120–140 Hz）上无条件 `std::lock_guard lock(s.ownerMutex)`；
     - `BufferCreated()`（L5408）和 `GeometryShaderCreated()`（L5741）在持有 `ownerMutex` 期间执行大块 `memcpy`、全量内容哈希和 `D3DReflect`。
2. **崩铁 PID `75740` 卡死与物理 Present 线程阻塞（`L59414`、`L64440`、`L65502`、`L66258`）**：
   - `L59411–L59414`：`PrepareStarRailPresent` 在 `Deactivate()` 已干净完成 `slFreeResources=eOk` 后仍硬编码返回 `StarRailPresent::Failed` (`0x887A0001`)，错误拦截本应透传源帧的可见 Present。
   - `L64440` / `L65502`：物理 Present 线程（`tid=7212`，120–140 Hz）中 `MenuOverlayDx` 无节流每帧全量重建 ImGui，单秒 `ui_build` 高达 `205.17 ms`（单帧尖峰 `89.866 ms`）+ `execute` `64.62 ms`（单帧 `29.435 ms`），且在 `InputFrame()` 阻塞等待主线程 `ownerMutex`，制造跨线程长停顿与互锁风险。

### 9.2 代码改造清单

| 模块 | 文件 | 改动内容 |
|---|---|---|
| StarRail FG 生命周期 | `OptiScaler/framegen/dlssg/DLSSG_Dx12.cpp` | `PrepareStarRailPresent` 在 `Deactivate()` 确认完成（`!_isActive && !_teardownPending && !_teardownCompleting && !_teardownQuarantined && !g_dlssgTeardownQuarantined && !_starRailUiFailed && !_managedRetained && !_starRailRuntimeOwner` 且设备未移除）时返回 `NativeFallback` 透传源帧；异常/隔离/未完成仍严格返回 `Failed`。 |
| FG Present 异常分类 | `OptiScaler/hooks/FG_Hooks.cpp` | 对 `FGPresent` 非 `S_OK`（区分 `device-removed` / `sdk-invalid-call` / `f6-invalid-call` / `was-still-drawing`）及 `>=100 ms` 慢 SDK Present 记录同帧 `pid/tid/sc/frame/flags/sdk_wall_ms/hr` 对齐日志。 |
| MI 锁粒度与缓存 | `OptiScaler/mods/gimi/GimiRuntime.cpp` | (1) `InputFrame()` 改为 `try_to_lock(s.ownerMutex)`，绝不阻塞物理 Present 线程；(2) `BufferCreated()` 与 `GeometryShaderCreated()` 将 `memcpy`/全量哈希/`D3DReflect` 移出 `ownerMutex`（与 `TextureCreated`/`ShaderCreated` 对齐）；(3) `PipelineCache::Capacity` 从 `256` 扩至 `512` 减少多角色/多 Pass 驱逐 `pipelineMiss`。 |
| MenuOverlayDx 6x 物理帧节流 | `OptiScaler/menu/menu_overlay_dx.cpp`, `menu_overlay_base.{h,cpp}`, `menu_common.{h,cpp}` | 对 `physicalOutputMenu && !IsVisible()` 启用 `PhysicalUiReuseCache`（33 ms / ~30 Hz 重建上限）：窗口尺寸与 generation 未变且无待更新纹理时，跳过 `ImGui_ImplDX12_NewFrame` / `RenderMenu` / `ImGui::Render`，仅调用 `RecordPhysicalFrameTiming()` 维持准确 FPS 统计并直接将有效 `ImDrawData` 重放到当前 `frameSlot`；`CleanupRenderTargetDx12` 时立即失效缓存。 |
| CPU 采样与日志解耦 | `OptiScaler/upscalers/CallerCpuTrace.h` | 分离 `samplingEnabled` 与 `loggingEnabled` 原子开关，支持独立对比采样开销与日志 I/O 开销。 |

### 9.3 定向验证与构建产物

- 定向契约与并发测试全部通过：
  - `OptiScaler/mods/gimi/tests/test_capture_routing.py`：`PASS: 354 production routing/content checks; 100000 concurrent publications`
  - `OptiScaler/framegen/dlssg/tests/check-dlssg-options-wiring.py`：`100 passed`
  - `OptiScaler/hooks/tests/test_starrail_gap_suppression.py`：`PASS 29 actual suppression scenarios, 343 CPU checks`
  - `OptiScaler/menu/tests/test_preview_output_wiring.py`：通过
- 全量 Release x64 构建（`build.ps1`，涵盖 DX11 / DX12 / DX11-w-DX12 / Vulkan）通过：
  - 产物：`build/out/OptiScaler.dll`（`35,036,160 B`，`2026-11-24 16:17:49`）
  - SHA256：`F7C17F02DE6D69F1C941AC48E23B6E31EE2E2C7291DDDB6D2050D5DAF0AAA739`
  - 说明：按部署约定，本会话未执行原位覆盖部署；如需部署请提交上述产物路径与 SHA256 给部署会话。
