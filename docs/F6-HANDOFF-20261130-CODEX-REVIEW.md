# 给新会话的 Codex：独立审查交接（2026-11-30）

用户已将主要实现交给 Gemini。你的默认职责是**审查 Gemini 的变更与证据，不接管实现、不自行部署**。先请 Gemini 提供提交号/补丁及测试回执；若没有新提交，就报告基线和证据缺口，不把待办当成既成修复。工作树 `D:\CODE\DLSS5_NEXT-workers\f6-rewrite`，遵守当前 `AGENTS.md`。以下信息足以单独开始审查。

## 先排除审错版本

1. 起点 `audit/f6-perf-hardening-20261123`，源码基线 `51aaf0d7c7730243f17b277a52d764f8d86a0b38`，父提交 `011ced2c`。以 `git status -sb`、`git log`、`git diff 51aaf0d7..<Gemini提交> -- <相关路径>` 核实。不要将交接文档计入产品修复。
2. `51aaf0d7` 是**构建过、未部署**的绝区零修复。构建回执 `build/f6-lib-release-51aaf0d7-019580eb6b36/release-receipt.json`；最近尝试 `build/f6-lib-pair-20261130T114643533Z-43f59afee47442ca8f9e2babde9c2789/deployment-receipt.json` 明示 `DEFERRED_PAIR_IN_USE`、`InstalledChanged=false`。交接时安装 DLL/ASI SHA256 分别为 `BE555487AC9C003CCA6E23B699AB06E620AA7CAD38891F81742F24CA4B65D42A` / `DD6E7ACD3ACF261E180E37AD75BA6FA204DF8E755484657A43CC82E12401838F`。候选分别为 `DF3BA7E99153DFC50CC276C5E7104982BEC127CA82CA57277EA574DEBB67DDDB` / `EAADEB2DA23D8EC047D835B79F63C91E05AAB894DDFA2E27B8254DCAB689D05D`。之后若有新回执，以重新核验为准。
3. 只读下面两局对应的单文件，根为 `D:\APPS\test\TEST\HoYoShadeHub_Portable_1.4.5.0_x64_Full\log\sessions`。没有新局时不以旧局验收。不要查游戏进程、启停游戏、改配置或 profiles。

## 独立审查清单

| 编号 | 已有证据 | Gemini 的结果必须能回答什么 |
|---|---|---|
| Z1 绝区零身份 | `20261130-195726_ZenlessZoneZero_72036/opti-configured-784CEF0274B47D8E-OptiScaler.log` 首行是 `011ced2c`。19:59:23–32，槽 2 尚未就绪和其他槽记录两项技术交替出现在样本中。 | 用户「仍然闪」成立，但不能据此判 `51aaf0d7` 无效。新版是否有成对部署回执、新 PID 的加载证据与用户同场景观察？ |
| Z2 绝区零漏写 | 已有三槽真实 MXAO WARP 连写 9 帧、双槽合成探针 6 帧；真实 MXAO 的断言主要区分「有暗化 / 无暗化」。副槽首用允许预热。 | 正常模式与调试预览分开；检测同一源输入、参数跨槽的逐像素差异，而非仅检查技术数。首争用、七探测、暂时受阻、全槽可重放、主列表已 Reset 但 tail 未退休且另有空槽，分别是什么结果？ |
| Z3 GPU 安全 | 源序号只在回写记录成功时递增；稀疏日志不构成所有 Evaluate 的分母。Launchpad 及 debug 探测需要真执行。 | 丢弃未提交的录制、在另一队列重放、fence 未结束时仍必须安全。拒绝用旧帧填空、用 CPU 返回计入探测、为修闪烁移除退休门槛。 |
| A1 蓝色星原输入 | `20261130-194626_AzurPromilia_61792/opti-configured-F6-ASI-OptiScaler.log`：19:56:25，FG provider 帧 12602 的 Velocity、Depth 打标签均 `eOk`，Dispatch `Ok`；同场截图面板 FG「尚未观测」。没有该 PID 的已验证加载 SHA。 | 应先审通用 DX11-w-DX12 → DLSSG 的被动观测，不接受「从未收到输入」或「生成画面已正确」的推论。是否直接来自实际 SDK 调用、实际变换后的描述和范围？不能复制 NR 状态或把游戏加入旧白名单了事。 |
| A2 配对与完成 | 源码基线 `Upscaler_Inputs_Dx11wDx12.cpp:152`、`:196` 的专用分支才有 FG 观测；通用 `SetTagForFrame` 在 `DLSSG_Dx12.cpp:3058`，`:3098` 的回执有专用判断。 | 双输入必须同源、同 owner/代次、同槽、同 list 和返回 token。单边或跨帧不升级；失败、重入换 owner 不升级。`Recorded` 不等于 `Submitted`；只有真 Execute + 成功 Signal 后可报提交，真实 fence 完成才报 GPU 完成。迟到的完成不能让旧数据看似新鲜。 |
| A3 无副作用 | `_guideTags` 也能授权读回/预览和资源生命周期，并非 UI 缓存；菜单读取 `GuideDiagnostics::View`。 | 关闭菜单时不新增每帧反射/描述分配、SDK 查询、等待、磁盘 I/O。通用诊断不得改变调度、生成倍数、颜色准入或其他三款游戏；深度行翻转和运动单位若未实测，保留未知。 |
| P1 卡顿 | PID 61792 有 5 次成功但慢的 SDK Present：102.201–236.088 ms；19:53:14 的单独样本在释放 FG 锁后 Reflex 调用 28.3111 ms，SDK Present 0.9821 ms。另有 GPU active 约 31–35 ms 的样本。 | 分开报告源节奏、CPU 阻塞、GPU 活动/排队、显示间隔。不要相加包含项，不能从单样本、菜单的 130 ms 年龄或成功 tag 推断卡顿原因。若称性能改善，要求相同场景/设置、同口径 A/B 的样本量、p50/p95/p99 与慢帧窗口；没有前后实测就写未验证。 |

## 如何复核结果

- `build/zzz-40980-full/zzz-result.log` 和 `build/zzz-40980-preview2/zzz-result.log` 是**既有**离线结果。交接时未新增或启动跨槽固定输入逐像素测试。检查 Gemini 新测试是否允许重试掩盖应当成功的首帧，以及 host 手工 Reset/Execute 的边界；不能用 WARP 替代真实 Present 或用户肉眼验收。
- 蓝色星原重点核 `OptiScaler/framegen/dlssg/DLSSG_Dx12.cpp:1350`、`OptiScaler/framegen/dlssg/DLSSG_Dx12_Inputs.cpp:191`、`OptiScaler/menu/GuideDiagnosticsMenu.cpp:525`。建议重跑 `python -B OptiScaler/framegen/dlssg/tests/GuideFgWiringTests.py`、`./tools/tests/Run-CommonCoreTests.ps1 -SuiteName GuideDiagnostics,FgRuntimeStatus -SkipSharedRegression` 及相应 `-CheckSources`；字符串布线测试不能代替正负例行为测试。
- 性能核 `OptiScaler/hooks/FG_Hooks.cpp:2474`、`:2944` 的计时边界。必要时同 PID、同 swapchain 用 PresentMon/ETW 对齐 QPC；`queue->Wait` 是 GPU 依赖，不等于 CPU 在等 fence；SDK wall 也不包含隐藏 DX11 Present 或解锁后的 Reflex。

**交给用户的审查格式：**逐项列 `通过 / 需修改 / 证据不足`，附提交号、具体行和可复现证据。最后单列「源码、离线测试、构建、部署、实际加载、实机画面、性能」七项状态。若新版实机仍闪且没有新的分槽证据，应先补同源观测，不要再发一版只靠猜测的修复。
