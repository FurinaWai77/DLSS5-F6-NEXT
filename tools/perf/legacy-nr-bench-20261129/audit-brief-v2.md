【只读约束】你必须严格只读，不得修改、创建、删除或提交任何文件。

你是独立审查员（group/astra-6.2）。请直接读取 `D:\CODE\DLSS5_NEXT-workers\f6-rewrite` 当前工作树中的源码，核实我们得出的 F6 性能结论与实测方案。要求严格、挑刺、只以当前源码为依据。

### 我们目前的性能结论
1. **[P0 / GPU+CPU] `DlssNr_Dx12` 每 Dispatch 切换独立 `ID3D12DescriptorHeap` + 每 Dispatch `Map/Unmap` + 未合并连续单屏障**
   - `OptiScaler/shaders/dlssnr/DlssNr_Dx12.h:56` (`FrameDescriptorHeap _frameHeaps[DLSSNR_NUM_OF_HEAPS]`) + `OptiScaler/shaders/Shader_Dx12Utils.h:31-46`：64 槽位各自创建 64 个独立 shader-visible `ID3D12DescriptorHeap`；单帧 NR（6–14 次 compute dispatch）每次 `AcquireSlot` 都切换到不同 heap 并调用 `SetDescriptorHeaps(1, heaps)`；`UploadNrConstants` (`DlssNr_Dx12.cpp:2191-2206`) 每次 dispatch 对独立 256B upload buffer 做 `Map/Unmap`；`DlssNr_Dx12.cpp` 多处连续单条 `Barrier()` 未合并。
   - 拟改：合并 `_frameHeaps[64]` 为**单个** shader-visible `ID3D12DescriptorHeap`（64×13=832 描述符，按槽位偏移切分，保留现有 `DlssNrGpuLifetime::AcquireSlot` / `Retain` 退休契约）；合并 64 个 CB upload buffer 为**单个持久映射**环形 upload buffer；合并相邻无依赖 `Barrier()`。

2. **[P0 / CPU — DX11 每 Draw 路径] `TaaInputDx11.cpp` 在过滤前对每次 Draw 做堆分配、全局锁、`PSGetShader`/`GetPrivateData` 与 `atomic<shared_ptr>` 自旋锁**
   - `OptiScaler/inputs/taa/TaaInputDx11.cpp:641-656` (`Scope::Scope`)：每次 DX11 Draw/Dispatch 先 `request.load()`（MSVC `atomic<shared_ptr>` 自旋锁），再调用 `PSGetShader` + `Identity`(`GetPrivateData`)，再 `std::make_unique<Transaction>(StateOf())`（堆分配 + `r.mutex` 加锁），最后在第 656 行才检查 `if (!matches && !candidate) return;`。
   - `TaaInputDx11.cpp:122-160, 571-572`：`RasterConsumer` 在 `rasterRequest == nullptr` 时仍订阅，每 Draw 多 2 次 `rasterRequest.load()`；`ProjectionBefore` 也在检 `draw.count != 3` 前调 `request.load()`。
   - 拟改：按需订阅 `RasterConsumer`；`ProjectionBefore` 先检 `draw.count == 3`；`Scope::Scope` 用锁无关原子快滤字段过滤非候选 Draw（不碰 `PSGetShader`/`GetPrivateData`/`new`/`r.mutex`），仅在匹配/候选后才构造 `Transaction`。

3. **[P0 / CPU — DX12 多线程录制竞争] `D3D12_Hooks.cpp` 全局排他 `unique_lock` + `ResTrack_dx12.cpp` 高频路径**
   - `OptiScaler/hooks/D3D12_Hooks.cpp:512-518`：`GetRootParameterCount` 只读 `find()` 拿了 `unique_lock`。
   - `D3D12_Hooks.cpp:473-482, 584-805`：`hkSetComputeRoot*` / `hkSetGraphicsRoot*` 未先检查 `RestoreComputeSignature` / `RestoreGraphicSignature`，直接拿全局 `unique_lock(rootStatesMutex)` 并 `rootStates[commandList]` 插入空 vector。
   - `OptiScaler/resource_tracking/ResTrack_dx12.cpp:665, 687-705`：`hkExecuteCommandLists` 每次 `dynamic_cast<DLSSG_Dx12*>`；`hkHeapRelease` 每次 `Release()` 拿 `shared_lock` 扫 `fgHeaps`。

4. **[P1 / 资源泄漏与阻塞风险]**
   - `OptiScaler/dlssnr/DlssNrNative.cpp:103, 129`：`*new UploadBatch(device)` 永不 delete。
   - `OptiScaler/native/VkFrameSource.cpp:394, 601`：`vkWaitForFences(..., UINT64_MAX)` 忽略返回值。
   - `OptiScaler/integration/HoYoShade.cpp:1567`：BeforeSR 50ms 跨帧围栏等待（受限于 ReShade 6.x 无环形 uniform buffer）。

### 实测方案（改造原神 NR 重构夹具）
- 改造 `OptiScaler/inputs/taa/tests/NrOrbitHost.cpp`（复用 `build/nr-orbit-20261119/` 资产与真实 NGX DLL，RTX 4060 Laptop），增加性能测速模式：移除 33.3ms sleep 与每帧同步 `Map(READ)`，增加可配置每帧场景 Draw 数与分辨率，执行 `A -> B -> A` 交错对比，同时采集 CPU 耗时、帧墙钟 P50/P95、F6 日志 GPU 时间戳（`total_ms` / `model_ms` / `resolve_ms` / `scene_history_ms`）和尾帧像素校验。

### 请输出简明、硬核的审查结论（控制在 40 行内）：
1. 逐项判定 1–4 真伪与真实收益排序（特别指出哪些是伪热点或收益极小）；
2. 指出每项改造最容易踩雷的并发/生命周期/语义不变量；
3. 指出当前 F6 代码里我们是否漏掉了更显著的真实性能瓶颈（给精确文件与行号）；
4. 指出改造 `NrOrbitHost` 测性能的关键盲区与实验控制要求。
