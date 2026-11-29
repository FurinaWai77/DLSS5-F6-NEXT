# F6 交接记录（交由 GPT 继续执行）— 2026-11-24 23:45

- **工作树**：`D:\CODE\DLSS5_NEXT-workers\f6-rewrite`（分支 `audit/f6-perf-hardening-20261123`，`HEAD = 0db5440`，工作树含未提交改动）
- **当前已部署到实机的版本（用户本轮测原神/崩铁/绝区零所跑版本）**：
  - SHA256：`DA89A267C1C2E86908B0459A5F646FE964884D4C73C5F7B6F62CDF34289E6CEC`（已于本轮早些时候按用户明确要求通过 `tools/runtime/Deploy-F6.ps1 -BuildId local/F6-ASI` 原位部署）
- **本会话最新已编译 Release x64 产物（未部署，不含下方第 3 节刚落盘的崩铁 3 项代码改动）**：
  - 路径：`D:\CODE\DLSS5_NEXT-workers\f6-rewrite\build\out\OptiScaler.dll`（`35,061,248 bytes`）
  - SHA256：`B002810B12C5DAAE65D38031857F4B2497E1976A700CAC1C1BFA0BA656719615`
  - **注意**：`B002810B...` 编译于崩铁 3 项改动之前；**必须先完成绝区零地图闪烁调查/修复，再重新执行 `pwsh -NoProfile -File build.ps1` 编译并定向测试**。未经用户明确要求不要执行 `Deploy-F6.ps1`。

---

## 一、已完成且已通过测试的改动（均已合入工作树）

### 1. 原神 5 项实机问题修复（证据绑定会话：`20261124-221512_YuanShen_204208`）
会话目录：`D:\APPS\test\TEST\HoYoShadeHub_Portable_1.4.5.0_x64_Full\log\sessions\20261124-221512_YuanShen_204208`

1. **NR 重构深度 / 运动 / 颜色阈值上限 ×4 并移除 HLSL 隐形硬帽**：
   - 文件：
     - `OptiScaler/dlssnr/HistoryThresholds.h`：`ReconstructionDepthMax` `0.40 -> 1.60`、`ReconstructionMotionMax` `64 -> 256`、新增 `ReconstructionColourMax = 2.0` 与 `Colour(const Config&)`。
     - `OptiScaler/Config.h`、`OptiScaler/Config.cpp`：新增 `[DlssNr] ReconstructionColourTolerance`。
     - `OptiScaler/menu/GuideDiagnosticsMenu.cpp`：三个重构滑条上限全部 ×4，颜色滑条独立绑定 `DlssNrReconstructionColourTolerance`。
     - `OptiScaler/shaders/dlssnr/DlssNr_DetailHistory.inl`、`OptiScaler/shaders/dlssnr/DlssNr_Dx12.cpp`、`OptiScaler/shaders/dlssnr/tests/detail-history-runtime/fixture.cpp`：统一通过 `HistoryThresholds::Colour(*cfg)` 读取重构颜色阈值。
     - `OptiScaler/shaders/dlssnr/precompile/dlssnr_scene_signal.hlsli`、`dlssnr_scene_residual.hlsli`、`dlssnr_scene_history.hlsl`、`dlssnr_illumination.hlsli`：
       - 移除 `min(motionLimit, fallback)`（此前将局部摇曳草叶的运动阈值从 `34.17 px` 静默压到 `1.25–2.0 px`，导致草地大面积紫 `reason=5`）；
       - 移除颜色 `0.06/0.065/0.025`、运动 `0.65/0.75/1.5`、深度坡度 `0.045` 硬截断（保留前景遮挡保护 `old.w > key.w && span == 0`）；
       - `SceneVisibilityReason` 跳过屏幕边缘越界双线性邻点，避免 `oldUv` 在屏内时边缘误扩红；
       - 已运行 `build_detail_reuse.ps1` 与 `tools/shaders/regenerate-look-shaders.py` 重新编译并嵌入全部 DXIL/SPIR-V 预编译头。
     - `OptiScaler/runtime/tests/NrReconstructionWarpCases.inl`：更新原“64px 下仍拒绝 40px 局部运动”的旧断言，改为验证 `32px 拒绝 / 64px 放行 / 256px 上限外拒绝`。

2. **GIMI 模型替换 ~4s 慢 & “替换后回退又替换”**：
   - 文件：`OptiScaler/mods/gimi/GimiRuntime.cpp`
   - 改动：
     - `PipelineCache::Capacity` `512 -> 1024`，`PipelineRequests::items` `16 -> 64`，`PreparePipelines()` 每 Present 预算 `500 µs / 4 -> 4000 µs / 16`（解决 130+ 管线每帧只编 1 个导致 ~4.3s 慢替换）。
     - 将 `LayoutCreated`（含 `CaptureLayoutRegisters` / `D3DReflect`）与 `ViewCreated`（含 `GetDesc` 与对象构造）移出 `ownerMutex`，消除切角色后台线程持锁导致渲染线程 `StreamOutputTargets`/`StreamOutputDrawn` `try_to_lock` 失败触发 `NoteStreamGap`（`StreamGapEpoch++`）从而作废全部已蒙皮 SO 缓冲、瞬间回退原皮的问题（见 `204208` 日志 `L150227-150239` `bindingStage=resource-identity`）。

3. **左上角 Reflex 条状统计**：
   - 文件：`OptiScaler/menu/menu_common.cpp`（统一 `RenderOverlayTimingBars`，覆盖 `LOW_LATENCY_INPUTS` 宏内外双分支）
   - 改动：新增 `CPU 阻断` 条；将 `MOD` → `ReShade` → `SR` → `NR GPU` 锚定在 `GpuRender.position`（GPU 忙时起点）顺序粗略叠加；无 Reflex Sim/Submit 标记时将 `呈现` 条对齐至 GPU 忙时/子阶段末端而非 0ms 最左侧。

4. **ReShade（HoYoShade）滤镜鼠标拖动排序**：
   - 文件：`OptiScaler/menu/HoYoShadeControls.h`、`OptiScaler/integration/HoYoShadeEditorRuntime.h`
   - 改动：移除 `ArrowButton("up"/"down")`，改为 ImGui 拖拽排序（`F6_HS_TECH_MOVE` + 插入线高亮）；`Action::Move` 支持任意非零 `direction` 步长并以 `std::rotate` 精确移动。

5. **已验证测试（对应 `B002810B...`）**：
   - `Run-CommonCoreTests.ps1 -Scope Changed -Fast`：**89/89 PASS**
   - `NrLayerLookWarp`：922 checks, 0 failures
   - `NrDetailHistoryWarp`：30,226 checks, 0 failures
   - `NrDetailHistoryRuntime`：30 isolated cases PASS
   - `test_capture_routing.py`：364 checks + 100,000 concurrent publications PASS
   - `GuideDiagnostics`、`GimiDx11Plan`、`GimiLanguage`、`MiUserState`、`PipelineTiming`：全部 PASS

---

### 2. 另一用户《绝区零》秒闪退取证 + 仓库侧 Streamline 修复（已完成）
- 上传包：`C:/Users/thx11/.gemini/antigravity/brain/b15bead4-df83-42f3-99c1-1736d6e026f9/.user_uploaded/media_1795530462018_8993f423.zip`（已解压至 `C:/Users/thx11/.gemini/antigravity/brain/b15bead4-df83-42f3-99c1-1736d6e026f9/scratch/zzz_crash_log/`）
- **仓库已修复（Chain 1）**：
  - `OptiScaler/nvapi/NvApiHooks.cpp:72-82`：将拦截 DRS `SL_DLSS_OVERRIDE (0x10E41E06)` 从仅 `KCD2` 放宽至所有 OptiScaler 自管 `DLSSG` 场景，防止双 Interposer 共用 OTA `sl_common_override_0` 导致 `sl.dlss_g.dll+0x58f50` 空指针崩溃。
  - `OptiScaler/proxies/Streamline_Proxy.h:221-337, 385`：新增 `_isD3D12InitFailed` 熔断，避免 `SetD3DDeviceAndBind` 失败后重复进入 `slInit()` 抛 `device or resource busy`。
- 其余两条用户侧原因（目录残留 `sl.common - 副本.dll`/`sl.dlss - 副本.dll`；以及首次 Present 后 `11.15–11.78s` 退出码 `886010` 硬杀排查步骤）已完整汇报给用户。

---

## 二、已落盘但尚未重新编译的改动：崩铁局内大量卡顿 3 项根因修复

- **实机证据日志**：`D:\APPS\test\TEST\HoYoShadeHub_Portable_1.4.5.0_x64_Full\log\sessions\20261124-230214_StarRail_159256\opti-configured-784CEF0274B47D8E-OptiScaler.log`
- **用户同步上传的参考包**：`C:/Users/thx11/.gemini/antigravity/brain/b15bead4-df83-42f3-99c1-1736d6e026f9/.user_uploaded/media_1795533139811_5bb7367f.zip`（已解压至 `.../scratch/sr_patch/`，内容为社区外部 `NgxFeatureCache.asi` + `.ini` + `README.md`）。
  - **严格遵守 `AGENTS.md`**：禁止在 OptiScaler 内重新引入内置 SR 对象池。

### 日志实证的 3 个级联卡顿根因（每次 `NVSDK_NGX_D3D11_ReleaseFeature` → `CreateFeature` 引发 1,500–2,000 ms 卡死，70 秒内触发 25 次）

1. **卡顿源 #1（`400–600 ms` × 25 次）：DLSS-NR 在 1 帧 `fresh-current-color` 空窗期反复毁灭重建双 Pass 模型**
   - 证据：`159256` 日志 `L26506-26508`、`L41135-41138`、`L63017-63019` 等处，`ReleaseFeature` 后紧接着一帧走 `fresh-current-color`（无深度），`slot.frame.FrameGenerationInput` 为 `false`，而正常帧（`DlssNr_Late.inl:908`）为 `dx11Bridge = true`。这导致 `EdgeCompression::Begin` 在 `OFF -> ON -> OFF` 间反复翻转、`modelFormat` 在 `28 -> 10 -> 28` 间震荡，`ReleaseSurfacesIfFormatChanged` 每次都 Park 并从头重建 Pass 1 + Pass 2（`nrPresentInclusive` 每次 `200–350ms` + `160–250ms`）。
   - **已改**：`OptiScaler/shaders/dlssnr/DlssNr_Late.inl:1862` 新增：
     `frame.FrameGenerationInput = frame.FrameGenerationInput || dx11Bridge;`

2. **卡顿源 #2（`900–1,317 ms`）：HoYoShade BeforeSR 以临时 `IFeature_Dx11wDx12*` 指针为 `stream` 键，每次重建 SR 强拆 ReShade64**
   - 证据：`159256` 日志 `L29375-29376`、`L35281-35282`：`old_stream != stream`，但 `device=2037676009584 queue=2025221844144 size=1280x800 format=10` 完全一致，触发 978ms ReShade 运行时销毁 + 1.6s `MartysMods_MXAO.fx` 重编译（`shade-ReShade.log` 实证）。
   - **已改**：`OptiScaler/upscalers/IFeature_Dx11wDx12.cpp:734-740, 1007-1013` 改为以持久桥接队列 `Dx12CommandQueue` 指针为 `beforeSrStream`。

3. **卡顿源 #3（`230–695 ms` + `FGPresent non-OK hr=0x887A0001` × 16 次）：DLSSG 在 1 帧空窗期强行 `Deactivate()` + `slFreeResources()`**
   - 证据：`159256` 日志 `L41142-41149`、`L31346`、`L44445`：`ReleaseFeature` 令 `FeatureProvider_Dx11::ActiveBackend()` 短暂变 `nullopt`，`DLSSG_Dx12::IsStarRailContinuousOwner()` 返回 `false`，触发 `Deactivate()` + `slFreeResources()` 拆掉整个 DLSS-G 实例，50ms 后 `CreateFeature` 再花 `230–695 ms` 重建。
   - **已改**：
     - `OptiScaler/framegen/dlssg/DLSSG_Dx12.h:344`：新增 `uint64_t _starRailBackendRevision = 0;`
     - `OptiScaler/framegen/dlssg/DLSSG_Dx12.cpp:542-569, 622-624, 1962`：记录 `_starRailBackendRevision = BackendSelection::Dx11Revision()`；当 `_starRailRuntimeOwner && BackendSelection::Dx11Revision() == _starRailBackendRevision && !ActiveBackend() && CurrentInputOwner() == _runningInputOwner && eRetainResourcesWhenOff` 时保持 `IsStarRailContinuousOwner() == true`，走既有 `PresentStarRailInputGap()` / `SuppressStarRailGapForPresent()` 保留暂停路径；真正切后端/设备时仍正常 `Deactivate()` + `slFreeResources()`。
     - `OptiScaler/framegen/dlssg/DLSSG_Dx12_Lifetime.cpp:500`：在 teardown 完成后归零 `_starRailBackendRevision = 0;`。

- **崩铁改动已跑过的静态/单测**：
  - `OptiScaler/framegen/dlssg/tests/check-dlssg-options-wiring.py`：**100 passed**
  - `OptiScaler/hooks/tests/test_starrail_gap_suppression.py`：**29 scenarios, 343 CPU checks PASS**
  - `OptiScaler/dlssnr/tests/test_direct_dlss_scene_wiring.py`：**41 checks PASS**
- **崩铁尚待补充核查**：
  - 除上述 3 项外，崩铁每次 `CreateFeature` 仍有 `~55–145ms` `srProviderInit`（含 `RCAS_Dx12`/`Bias_Dx12`/`Magnifier_Dx12` 构造约 26ms + `NVSDK_NGX_D3D12_CreateFeature`）及零星 `srSyncSignalSubmit` `~54ms`（`L19506`/`L23617`）；可按需进一步排查 `srSyncSignalSubmit` 54ms 原因及 `RCAS/Bias/Magnifier` 是否可减少无谓重编译，同时注意遵守 `AGENTS.md` 不引入内置 SR 对象池。

---

## 三、待 GPT 接手的核心未完成任务：绝区零偶发地图闪烁（地面与建筑被 mod 搞闪烁）

- **用户原话**：“另，我还测了绝，那个有偶发的地图闪烁（地面和建筑被mod搞闪烁几次）”
- **实机日志目录**：`D:\APPS\test\TEST\HoYoShadeHub_Portable_1.4.5.0_x64_Full\log\sessions\20261124-222706_ZenlessZoneZero_214584`
  - 核心日志：`opti-configured-784CEF0274B47D8E-OptiScaler.log`（143,374 行）、`cfg-784CEF0274B47D8E-OptiScaler.ini`、`digest.txt`
- **已中止的只读子智能体半成品线索（已按用户要求 kill，可参考其 transcript）**：
  - Transcript：`C:/Users/thx11/.gemini/antigravity/brain/6f1f1b5e-cca1-4f20-93be-4a54a233376c/.system_generated/logs/transcript.jsonl`（运行至 step 131）
  - 其最后阶段已观察到的线索：
    - 日志中 `ZZMI skin draw`、`ZZMI skin pose`、`ZZMI skin indirect`（`draw_only=true read_only_graphics=true`）在特定 `evalIdx`（约 196–204 附近）出现命令列表复用/池位移及 `fIndex` 异常；
    - 重点排查 `OptiScaler/mods/zzmi/` 中 D3D12 命令列表状态恢复（RootSignature / DescriptorHeaps / RootParameters / VB / IB / PSO / ResourceBarriers）、`ExecuteIndirect` 路径、以及非角色 draw（地面/建筑）是否被 ZZMI 替换状态泄漏或哈希/槽位误命中影响。

---

## 四、建议 GPT 接手后的执行顺序

1. **调查并修复绝区零 `214584` 地图/建筑偶发闪烁**（核查 `214584` 日志 + `OptiScaler/mods/zzmi/` 代码，必要时复用上述子智能体 transcript 中的精确行号与线索）。
2. **可选复核崩铁 `159256` 剩余小尖峰**（`srSyncSignalSubmit` ~54ms 与 `RCAS/Bias/Magnifier` 重复创建开销，确保不引入内置 SR 对象池）。
3. **定向回归 + 全量 Release 编译**：
   - `pwsh -NoProfile -File tools/tests/Run-CommonCoreTests.ps1 -Scope Changed -Fast`
   - 若改动了 `OptiScaler/mods/zzmi/`，加跑 `-Scope ZZMI` 及相关 WARP/Python 测试；
   - 若验证崩铁改动，确保 `BeforeSR`、`DlssgOptionsPolicy`、`InteropSwapchainWarp`、`FgHandoffWarp` 全部通过；
   - 执行 `pwsh -NoProfile -File build.ps1` 生成最新 `build/out/OptiScaler.dll` 并报告路径与 SHA256。
4. **部署边界**：遵循 `AGENTS.md`，**不要**主动运行 `Deploy-F6.ps1`，等用户明确要求再原位部署。
