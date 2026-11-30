# 给 Gemini：绝区零闪烁、蓝色星原 FG 与卡顿（2026-11-30）

你的职责是实现和定向验证。蓝色星原（`AzurPromilia.exe`）是用户指定的第四个测试游戏。先读当前工作树 `AGENTS.md`；下列源码行按 `51aaf0d7`，工作目录为 `D:\CODE\DLSS5_NEXT-workers\f6-rewrite`。三件事分开交付，不要以一个游戏或一项快测代替另一项验收。

## 先核身份，不要从头重做

| 层次 | 已核事实 |
|---|---|
| 源码 | 分支 `audit/f6-perf-hardening-20261123`，HEAD `51aaf0d7c7730243f17b277a52d764f8d86a0b38`；父提交 `011ced2c`。本次交接没有新增产品代码或测试补丁。 |
| 已装 `local/F6-ASI` | 交接时回读 DLL `BE555487AC9C003CCA6E23B699AB06E620AA7CAD38891F81742F24CA4B65D42A`、ASI `DD6E7ACD3ACF261E180E37AD75BA6FA204DF8E755484657A43CC82E12401838F`，为 `011ced2c` 配对。 |
| 已构建未部署 | `lib/Candidate-51aaf0d7`：DLL `DF3BA7E99153DFC50CC276C5E7104982BEC127CA82CA57277EA574DEBB67DDDB`、ASI `EAADEB2DA23D8EC047D835B79F63C91E05AAB894DDFA2E27B8254DCAB689D05D`，`F6ModGetApiV5` 已验证。构建回执 `build/f6-lib-release-51aaf0d7-019580eb6b36/release-receipt.json`。 |
| 上次部署 | `build/f6-lib-pair-20261130T114643533Z-43f59afee47442ca8f9e2babde9c2789/deployment-receipt.json`：`DEFERRED_PAIR_IN_USE`，安装和 profiles 均未改变。保留整对候选，不是等待自动生效的 `.next`。 |

## 1. 绝区零：先测已有候选，再决定是否要新补丁

- 最新已查会话 `20261130-195726_ZenlessZoneZero_72036`，日志 `opti-configured-784CEF0274B47D8E-OptiScaler.log` 首行明确加载 **`011ced2c`**。19:59:23–32，同一 stream 的抽样反复出现副槽 2 `selected-effects-not-ready / depth_bound=false / techniques=0`，夹着槽 0/1 的 `depth_bound=true / techniques=2`。用户确实仍见闪烁，但不是 `51aaf0d7` 实机失败。记录两项技术不证明显示；抽样不代表发生比例。
- `51aaf0d7` 已把普通参数编辑和图重载拆开；空闲副槽用同名、同形状静态值同步并读回，主槽空闲时提前推进副槽目录。完整 shader 库 + PID 40980 当局预设的三槽 WARP 验证连续 9 帧、参数编辑后副槽首帧零 AO、旧录制仍有 AO、编辑不重编；双槽探针连续 6 帧通过。结果在 `build/zzz-40980-full/zzz-result.log`、`build/zzz-40980-preview2/zzz-result.log`。**尚不能证明跨槽同一输入的像素一致，或游戏不再闪。**
- 用户自行退出并释放文件后，先复核旧 SHA，使用 `tools/runtime/Deploy-F6LibPair.ps1` 成对重试上述原候选；获取部署回执和下一局首行。不要查询或终止游戏进程，也不要重建一个同功能候选绕过占用。
- 如果新版仍闪，先在 `OptiScaler/integration/tests/before-sr/ExternalPreview.inl` 扩真实 MXAO 夹具：① 普通模式下稳态三槽输入固定颜色、深度、参数；让其他列表保持可重放，当前槽真实执行后逐行比 `Width*4` 有效字节，不比行填充，报告差异像素及最大差值。② 真实 debug 模式下主槽已通过七次探测，再轮到未取得资格的副槽，区分 warmup/preview-only/真正写回。③ 主槽列表已 Reset、真实队列 tail 尚未完成，但存在一个确已退休且可用的副槽；和「所有槽满」分开测。
- 源码入口：`OptiScaler/integration/HoYoShade_ExternalBeforeSr.inl:415`（副槽目录准备）、`:448`（主槽可重放条件）、`:712`（真实 Launchpad 输入预热）、`:731`（每槽预览资格）。原测试允许副槽首帧预热；真实 MXAO 的像素判定多为暗化数量零/非零。以上是三个**待证伪**断点，不是已经复现的三项缺陷。不要复用旧画面或跨队列挪用退休资格。

## 2. 蓝色星原：修 FG 诊断发布，别先重接输入

会话 `20261130-194626_AzurPromilia_61792`，文件 `opti-configured-F6-ASI-OptiScaler.log`。用户截图的源号为 12602；日志在 19:56:25.052634/052648 给 FG 帧 12602 的 `Velocity` 和 `Depth` 打标签，均为 `eOk`；19:56:25.060397 `Dispatch Result: Ok`。这说明 SDK 收到了两次调用，不说明像素方向、单位、实际插帧或屏幕画面正确。NR 源号与 provider 帧号恰好相同也不是跨时钟关联证据。该日志从运行中段开始，未核实此 PID 的加载提交/SHA。

已定位：`OptiScaler/inputs/FG/Upscaler_Inputs_Dx11wDx12.cpp:152`、`:196` 只在专用契约发布观测；蓝色星原走 `:250` 后的通用 `SetResource`。`OptiScaler/framegen/dlssg/DLSSG_Dx12.cpp:3058` 有实际 SDK 调用，但 `:3098` 只为专用契约保存回执。`OptiScaler/menu/GuideDiagnosticsMenu.cpp:525` 读不到 FG 的 `lane.latest`，所以显示「尚未观测」。**不要只把新游戏加入专用契约白名单，也不要把 NR 的资源拷给 FG 面板。**

建议最小实现：在通用 DX11-w-DX12 → DLSSG 的成功 Evaluate/当前 FG 输入边界收集**被动诊断回执**。只在菜单请求时构造描述；取实际送入 SDK 的资源、范围和返回 token，不用变换前缓存猜测。按同一次 Evaluate、owner/generation、槽、list 和 token 归并两次成功 tag；单边、跨帧、失败、重入换 owner 都不能报双输入接受。第一版可只报 `Recorded`；若报 `Submitted/Completed`，必须分别连接真实 Execute+Signal（`DLSSG_Dx12.cpp:1350`）和实际 fence 完成（`DLSSG_Dx12_Inputs.cpp:191`）。不要写 `_guideTags`：那不是纯诊断，还授予预览/读回权限。不要引入额外 SDK 查询、GPU 等待或改动 FG 准入。

## 3. 蓝色星原：把卡顿单独交付

- 当前证据已有两类。① 19:53:14 的源节奏样本：`applied_generated_snapshot=5`、显式 limiter 关闭，SDK Present 0.9821 ms，解锁后的 Reflex 调用 28.3111 ms。② 同局五次成功返回但慢的 SDK Present：124.390、236.088、133.651、155.068、102.201 ms。另有 Reflex GPU 活动样本约 31–35 ms。这些是不同时间或包含关系的指标，**不能相加，不能归咎于 FG 缺深度，更不能当显示帧率**。
- 首选同 PID、同时间窗分出 SDK Present、解锁后 Reflex、CPU 真 fence wait 和 GPU 排队。入口 `OptiScaler/hooks/FG_Hooks.cpp:2474`、`:2944`，`CallerCpuTrace.h` 中的 `hiddenRealPresent`、`fgUiAllocatorCpuWait` 等。需要新证据时再用 `tools/runtime/Collect-F6DisplayTiming.ps1`，按交换链分组。未做性能修复，不要先关 Reflex、改帧数或改用户的日志设置。

## 定向验证及交付物

```powershell
python -B OptiScaler/framegen/dlssg/tests/GuideFgWiringTests.py
./tools/tests/Run-CommonCoreTests.ps1 -SuiteName GuideDiagnostics,FgRuntimeStatus -SkipSharedRegression
./OptiScaler/integration/tests/before-sr/run.ps1 -Mode single-external-mxao -ZenlessRingSlots 3 -FullRingLibrary -OutputDirectory build/zzz-72036-crosslane
```

上述为**建议运行**，不是本次已通过的新增测试。对实际改动 C++ 再跑 `build.ps1 -CheckSources`。给审查者：提交号和 diff 范围、复现红/绿证据、负例、候选/部署回执、实机 PID/首行与证据窗口、仍为未知的项目。会话目录均相对项目规则指定的 `log/sessions` 根；只读指定文件，不扫描整个日志根。
