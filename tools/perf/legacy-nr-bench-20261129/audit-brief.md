你是独立审查员（group/astra-6.2）。请只读核实我们在 `D:\CODE\DLSS5_NEXT-workers\f6-rewrite` 当前工作树（2026-11-29）中得出的 F6 性能结论与改造/基准计划。要求严格、挑刺、以当前代码为准，不盲从文档也不脑补未验证的事实。

### 我们目前的性能结论（请逐条核实真伪、影响量级、边界风险与遗漏）

1. **[P0 / GPU+CPU] `DlssNr_Dx12` 每 Dispatch 切换独立 `ID3D12DescriptorHeap` + 每 Dispatch `Map/Unmap` + 未合并连续单屏障**
   - `OptiScaler/shaders/dlssnr/DlssNr_Dx12.h:56` (`FrameDescriptorHeap _frameHeaps[DLSSNR_NUM_OF_HEAPS]`) 与 `OptiScaler/shaders/Shader_Dx12Utils.h:31-46`：64 个槽位各自 `CreateDescriptorHeap` 创建了 64 个独立的 shader-visible `ID3D12DescriptorHeap`。
   - `OptiScaler/shaders/dlssnr/DlssNr_Dx12.cpp:2347-2395, 2766-2850, 2988-3175`：单帧 NR（Meter / AutoExposure / Adapt / Encode / Down / Spatial / DetailReuse / Resolve / SceneHistory 等 6–14 次 compute dispatch）每次 `AcquireSlot` 都切到另一个 `ID3D12DescriptorHeap*` 并调用 `SetDescriptorHeaps(1, heaps)`，在 NVIDIA D3D12 硬件上容易造成跨 dispatch 的 context roll / 管线冲刷；同时每次 `UploadNrConstants` (`DlssNr_Dx12.cpp:2191-2206`) 都对独立 256B upload buffer 做 `Map`/`memcpy`/`Unmap`，每次创建 9 SRV + 3 UAV。
   - `DlssNr_Dx12.cpp:4485-4488, 4894-4902, 4988-4990, 5032-5046, 5235-5238, 5296-5303, 5371-5376`：多处相邻 `Barrier(cmdList, ...)` 逐条调用 `ResourceBarrier(1, &b)` 未合并。
   - 拟改方案：将 `_frameHeaps[64]` 合并为**单个** shader-visible `ID3D12DescriptorHeap`（64×13=832 描述符，按槽位偏移切分，完全保留现有 `DlssNrGpuLifetime::AcquireSlot` / `Retain` 退休契约）；将 64 个独立 CB upload buffer 合并为**单个持久映射**的环形 upload buffer（64×sizeof(DlssNrConstants)）；并将相邻无依赖 `Barrier()` 合并为批量 `ResourceBarrier(N, ...)`。

2. **[P0 / CPU — DX11 每 Draw 路径] `TaaInputDx11.cpp` 在过滤前对每次 Draw 做堆分配、全局锁、`PSGetShader`/`GetPrivateData` 与 `atomic<shared_ptr>` 自旋锁**
   - `OptiScaler/inputs/taa/TaaInputDx11.cpp:641-656` (`Scope::Scope`)：每次 DX11 Draw/DrawIndexed/Dispatch（原神/崩铁每帧数千次）先 `request.load()`（MSVC `std::atomic<std::shared_ptr>` 自旋锁），再无条件调用 `context->PSGetShader` + `DrawObservationDx11::Identity` (`GetPrivateData`)，再 `std::make_unique<Transaction>(StateOf())`（堆 new + `std::mutex r.mutex` 加锁 + 堆 delete），**最后**在第 656 行才检查 `if (!matches && !candidate) return;`！
   - `TaaInputDx11.cpp:122-160, 571-572`：`RasterConsumer` 在 `mode != Off` 时即使 `rasterRequest == nullptr` 也保持订阅，导致 `DrawObservationDx11::Scope` 每次 Draw 额外触发 2 次 `rasterRequest.load()`；`ProjectionBefore` 也在检查 `draw.count != 3` 前调用 `request.load()`。
   - 拟改方案：无 `rasterRequest` 时不订阅 `RasterConsumer`（或用纯原子快路径）；`ProjectionBefore` 先检 `draw.count == 3` 和原子标志；`Scope::Scope` 引入锁无关原子快滤字段（由 `r.mutex` 在 `Configure`/`OnPresent` 更新：`ownerContext`/`ownerThread`/`hasActiveProfile`/`activeProfileIsCandidateOnly` 等），非候选 Draw 在不碰 `PSGetShader`/`GetPrivateData`/`new`/`r.mutex` 的情况下直接返回，且把 `Transaction` 堆分配改为仅在匹配/候选后才分配（或栈上构造）。

3. **[P0 / CPU — DX12 多线程录制竞争] `D3D12_Hooks.cpp` 全局排他 `unique_lock` 串行化录制 + `ResTrack_dx12.cpp` 高频路径**
   - `OptiScaler/hooks/D3D12_Hooks.cpp:512-518`：`GetRootParameterCount` 只读 `find()` 却拿 `unique_lock<std::shared_mutex>`。
   - `D3D12_Hooks.cpp:473-482, 584-805`：`hkSetComputeRoot*` / `hkSetGraphicsRoot*` 未先检查 `RestoreComputeSignature` / `RestoreGraphicSignature`，直接拿全局 `unique_lock(rootStatesMutex)` 并用 `rootStates[commandList]` 对未追踪列表插入空 vector。
   - `OptiScaler/resource_tracking/ResTrack_dx12.cpp:665, 687-705`：`hkExecuteCommandLists` 每次做 `dynamic_cast<DLSSG_Dx12*>`；`hkHeapRelease` 每次 `Release()` 都拿 `shared_lock` 扫描 `fgHeaps`（即使为空）。

4. **[P1 / 资源泄漏与隐藏问题]**
   - `OptiScaler/dlssnr/DlssNrNative.cpp:103, 129`：`*new UploadBatch(device)` 永不 delete，泄漏整套 DX12 Queue/Allocator/CmdList/Fence。
   - `OptiScaler/native/VkFrameSource.cpp:394, 601`：`vkWaitForFences(..., UINT64_MAX)` 忽略返回值。
   - `OptiScaler/integration/HoYoShade.cpp:1567`：BeforeSR 跨帧 50ms 围栏等待（受限于 ReShade 6.x 无环形 uniform buffer，不可简单删 wait）。

### 我们的实测方案（改造原神 NR 重构夹具）
- 复用 `OptiScaler/inputs/taa/tests/NrOrbitHost.cpp` + `build/nr-orbit-20261119/` 现成资产与真实 NGX DLL（`nvngx_dlss.dll` / `nvngx_dlssnr.dll` / `nvngx.dll_dlssnr.dll`，本机 RTX 4060 Laptop）。
- 在不破坏原 `NrOrbitHost.cpp` 契约的前提下扩展性能测速模式（移除每帧 33.3ms sleep 与每帧同步 `Map(READ)`，仅保留尾帧输出校验，并增加可配置分辨率和每帧场景 Draw 数量以还原原神每帧数千次 DX11 Draw + 真实 TAA→DX11wDX12→DLSS SR→DLSS-NR+Reconstruction 全链路），执行严格 `A -> B -> A` 交错对比，同时采集：
  1) CPU Draw/TAA 提交耗时与无锁帧墙钟时间（P50/P95）；
  2) `OptiScaler.log` 中 F6 自身真实 GPU 时间戳（`F6 NR GPU partition`: `total_ms` / `model_ms` / `resolve_ms` 与 `F6 NR GPU scene history`: `scene_history_ms`）；
  3) 尾帧像素哈希/RMS 一致性校验，确保性能优化不改变画面语义。

### 请你输出简明、硬核的审查报告（不超过 45 行）：
1. 逐项判定 1–4 是否成立、哪些收益最大、哪些可能是误判或收益极小；
2. 指出我们在上述改造中必须守住的并发/生命周期/语义不变量（特别关注 `_frameHeaps` 单堆改造、`TaaInputDx11` 原子快路径、`D3D12_Hooks` 跳过条件）；
3. 指出我们是否遗漏了当前 F6 代码里更显著的真实性能瓶颈（给出精确文件路径与行号）；
4. 审查用 `NrOrbitHost` 改造测性能的盲区与必须注意的实验控制项。
