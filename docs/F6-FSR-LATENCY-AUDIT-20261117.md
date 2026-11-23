# FSR/F6 独立性能审查（2026-11-17）

用户明确要求独立性能子智能体审查。本轮由当前会话新建 `gpt-6.1-sol high` 只读审查员完成，主会话复核关键源码、121ms 日志原行及文件 SHA。没有修改性能链路、配置、运行库选择或游戏状态。

## 证据身份与计时口径

- 源码审查时间：2026-11-17 02:07–02:12 +08；根为 `D:/CODE/DLSS5_NEXT-workers/f6-rewrite`、`D:/CODE/DLSS5_NEXT-workers/Neo-FSR-Bridge`。11 个关键文件的主会话副本及 SHA/mtime 固定在 `build/fsr-multicamera-fix-20261117/performance/source/`、`source-manifest.json`，复制复读零漂移。
- 实测基线：PID40244，日志版本 `e9c1d0e`，完整固定日志 `build/genshin-latency-40244-20261117/OptiScaler-full.log`，17,682,671 B、173,209 行，SHA256 `73C483B24205315F6EDD0600F65616E8581EA6E3A7ECCC069A2186E2082AE784`。
- 当局磁盘 intake 为 F6 `F036E363…`、桥 `D970EADB…`；加载内存 SHA 与进程创建身份未知。后续 F6 安装/候选及桥候选不是该局的实测对象。
- 统计复用同目录 `run-evidence.json`；没有重复运行 CPU 宿主基准，也没有采集新的游戏运行。

| PID40244 已有统计 | 样本 | 中位 / P95（ms） |
|---|---:|---:|
| 去重 Reflex report 区间 | 330 | 79.253 / 129.494 |
| GPU 开始前排队区间 | 330 | 22.0535 / 62.434 |
| GPU span | 330 | 53.575 / 58.664 |
| NR total / model / history | 56 | 中位 34.9092 / 29.08365 / 4.2025 |
| source pacing 中 ReflexSleep | 已采样 source Present | 26.631 / 45.1611 |

这些是各自原始区间的 elapsed/抽样统计，不能相加推导点击到显示延迟。ReflexSleep 被 Present tail 包含；NR GPU 区间不是独占算力成本。现有统计没有同帧跨 CPU/Reflex/GPU 时钟的完整连接。

## 六项发现

### 1. 已观测：DX11 Signal API 内出现 121ms CPU 长调用

`OptiScaler/with_dx12/dx11_with_dx12.cpp:242–277` 在 `InputReadMutex`、`SyncMutex` 内执行 DX11 Context4 Signal、Flush、DX12 queue Wait。固定日志 **168636** 行记录 PID40244/TID52836、`srSyncSignalSubmit=121.346ms`、fence target9916、HRESULT0；下一行 `srPrepareResources=121.430ms` 包含前者。

已证实的是 Signal 的 CPU wall time，尚不能区分驱动背压、内部锁、调度停顿或 GPU 排队。下一轮应将 Signal、Flush、queue Wait 各自的 CPU 提交与实际 queue/fence 进度及外部调度轨迹对齐。不能把该样本归因于 allocator 事件等待，也不能删除共享资源依赖。

### 2. 源码可触发：桥全局锁覆盖完整 provider 求值及其 CPU 等待

桥 `Dx11FsrBridge/Ffx12Backend.cpp:1546–1558` 获取 `g_mutex` 后同步进入 `ngx::dispatch`；`NgxBackend.cpp:3357` 同步调用 F6。因此 BeforeSR、provider 初始化、F6/NR 录制和内部 CPU 等待都在外层桥锁生命周期内，可把其他实例或线程串行化。

F6 `OptiScaler/upscalers/IFeature_Dx11wDx12.cpp:406,429–431,457–504` 固定使用 `_frameCount % 3`，先交接共享输入，再对实际待复用 allocator 的 fence 最多等待5秒。复制路径 `OptiScaler/with_dx12/dx11_with_dx12_sc.cpp:1591` 在既有 recording 槽全忙时也保留有限等待。

PID40244 没有 `srAllocatorCpuWait`、`copyAllocatorCpuWait` 的阈值长样本，因此不能称为该局已测主因。优化需要先拆清实例资源、共享参数袋、provider/context 与 F6 cache 的所有权，再收窄锁范围。三槽同 queue 顺序提交时，固定待复用槽通常最老；扫描任意空闲槽没有已知收益。真实 fence 完成前禁止 Reset/退休。

### 3. 已观测常态成本：NR 模型仍逐次执行，持续细节不会跳过模型

`OptiScaler/shaders/dlssnr/DlssNr_Dx12.cpp:5821,5842,6158,7844` 的 model 区间与 `reused=0` 明确持续细节不是模型节流器。PID40244 model 中位29.08365ms、history中位4.2025ms，应分别跟踪。

日志42033行另有首帧 `srNrAfter=6377.733ms`；现有外层计时无法将它拆成 vendor 初始化、模型上传或 shader 创建。后续按冷启动、稳定帧、配置重建分别采样；保持用户参数及实际模型语义，不用旧帧复用伪装为当前帧提速。

### 4. 已确认计时盲区：SDK query 的计时不含取全局锁

`OptiScaler/framegen/DlssgStateSample.h:95` 先取 `queryMutex_`，**107** 行之后才记录 `queryBeginNs`。`SubmitOptions` 共用此锁，因此 query 样本只能度量拿锁后的 SDK 区间，无法排除锁排队。NR 的 `g_nrMutex` 也覆盖录制过程，尚无实际争用量。

可在极低采样率下分别采门外、拿锁后、SDK返回三个边界，并先核探针扰动。该锁保护消耗型计数与 SDK 状态，不能直接删除。已复核 `OptiScaler/hooks/FG_Hooks.cpp:2582` 的源 pacing 在释放本次FG锁/执行保护后 Sleep，不能写成锁内 Sleep。

### 5. 源码已确认、耗时未测：每次求值堆分配 guard 和整组 DX11 状态快照

`OptiScaler/upscalers/IFeature_Dx11wDx12.cpp:816` 每次 Evaluate `make_unique<Dx11BridgeStateGuard>`。guard 读取全部 CS SRV/sampler/CB、UAV 和 OM RTV/DSV，解除写绑定并在退出时恢复。

局部值对象可消除堆分配；统一 pipeline-state 所有者可能减少重复获取，但游戏收益尚未测量。必须保留11月17日新增的 OM/UAV 写绑定解除，否则输入 SRV 可能被 D3D11 静默置空。验证覆盖写绑定输入、早退、BeforeSR、provider失败和原游戏状态恢复。

### 6. 公共 Vulkan-w-DX12 边界：等待上一帧及无限CPU等待

`OptiScaler/upscalers/IFeature_VkwDx12.cpp:1013–1019` 在两槽环复用前等待 `_frameCount-1`，而非待复用 allocator 自身的提交值；`SetEventOnCompletion` 和无限事件等待的结果未核验。1703行在本帧工作后 Signal `_frameCount`。

这比单纯复用N-2槽更严格，可能限制在途工作；完整 Vulkan semaphore/copyback 依赖仍需审清，不能直接把目标改成N-2。该发现与原神DX11当局无关，需独立后端验证。

## 热链路与后续验证

```text
FSR Draw → 实例归属 → 桥 g_mutex → ngx/provider
  → BeforeSR → DX11 Signal/Flush → DX12 queue Wait
  → allocator 真 fence 完成 → SR/NR 录制与提交 → DX11 回交
  → FG tag/SDK Present/GetState → 释放FG保护 → Reflex pacing
```

下一轮优先连接同 source 的桥锁等待/provider、Signal/Flush、共享 fence、SR/NR/BeforeSR GPU timestamps、GetState门等待、SDK Present 与锁外 pacing。先核候选加载身份，再固定场景、焦点和用户参数作对照。

当前 CPU WARP Draw/DrawIndexed 基准仅证明指定宿主路径的 CPU 开销。实际 GPU 排队改善、FG生成像素、物理显示更新及完整点击到显示延迟仍待新局采样。本轮性能交付为独立审查，没有据此删除同步或修改NR/FG策略。
