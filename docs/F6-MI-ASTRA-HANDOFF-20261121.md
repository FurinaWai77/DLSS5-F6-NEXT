# F6 → Astra：绝区零 MOD 加载器与 MI 性能（2026-11-21）

**接手目标：** 让绝区零在 F6 的共享 MI 加载器中直接使用 Rocket 的 ZZMI 原包；建立可归因的 MI 基线，再优化开销最大的可复现路径。以 Rocket 的实际行为为兼容参照。原包是回归样本，不是逐包适配清单；不另起加载器。崩铁和原神只做共享行为回归，不抢绝区零优先级。

## 当前基线

- `local/F6-ASI` 于北京时间 2026-11-21 14:15:24 原位更新为 `4744D8876F2F6C9D16A4572570DD2B88E6EBF1113A3958AE14CFA9F075BEAA61`。在位文件及 `hk4e_cn`、`hkrpg_bilibili`、`nap_cn` 三条缓存硬链接读回一致、File ID `0x000000000000000000020000001b42ff` 不变，无 `.next`。以[冻结源码](../build/nr-reconstruction-finish-20261121/combined/src/)、[冻结 DLL](../build/nr-reconstruction-finish-20261121/combined/bin/OptiScaler.dll)与[部署回执](../build/nr-reconstruction-finish-20261121/combined/deployment-receipt.json)为准，不直接以含并行改动的共享工作树为起点。这是磁盘身份，不是已运行进程的加载身份。
- 在位合版仅在 `7D8DC1E7` 上叠加 NR 菜单与按需调试读回，保留四项 MI 连续性修改；[六组生产 NR 字节码](../build/nr-reconstruction-finish-20261121/combined/embedded-shader-parity.json)与 `B0BF9909` 一致。合版通过[四路 MI 目标切换](../build/nr-reconstruction-finish-20261121/combined/mi-regression/results.json)和[原神 NR 参数 90 帧离屏回放](../build/nr-reconstruction-finish-20261121/combined/replay/result.json)。上一版 `7D8DC1E7` 修复不同 RTV 对象但描述相同导致的 `copy_desc` 回退，在该版通过四路目标切换 4/4、双包矩阵 48/48 和新进程重开 1/1；不将后两项冒充合版复测。详见[上一批 MI 记录](F6-MI-ROCKET-LIVE-20261119.md)。
- 未取得本版的新局画面或 MI 性能验收。已有离屏计数不是毫秒数，NR/Reflex 历史数字也不是 MI 基线。

## 任务一：绝区零原包加载

1. **复现第一个拒绝。** 用本机 Rocket 的 ZZMI 1.52 原始 `d3dx.ini` 和未改 Phoenix 包重放 `packages` / `hostRoot` / `modsRoot` / `package=true`，使用已有 [corpus 请求与结果](../build/mi-core-handoff-20261121/corpus/)。18 个 INI 已导入（含 TTLib、SlotFix、血条、UIPlacement），`hostImported=true` 只证明依赖闭包加载。整包首个拒绝是 `Phoenix.ini:1549` 的 `cs = null` 被当成 HLSL 文件；该节实际声明 VS/PS、`triangle_strip` 及绘制。
2. **在共享层实现语义。** 沿 `GimiConfig` / `GimiHostConfig` → `GimiPlan.cpp` 的 `ProgramOf` → 现有执行器，分别表达启用阶段、显式置空阶段和按序动作；按真实绑定和顺序绘制、恢复。修完复跑原包，再记下一条拒绝。单跑 Core 有独立拒绝：`TTLib.ini:1277` 的 `o0 = set_viewport no_view_cache bb`。用真实 backbuffer、动态场景目标和实际 RTV 验证视口尺寸、绑定及恢复；它不一定是整包的下一个阻塞。崩铁的 `cs = null` 可作公共回归，带 `cs-t0/t1`、`cs-u0` 的有序 Dispatch 需独立验证。详见[原包专项记录](F6-MI-SRMI-ZZMI-HANDOFF-20261121.md)。
3. **以实际输出为准。** 先让 Phoenix 整包生成可对照的替换像素，再用第二个未改 ZZMI 原包验证同一实现。对照原宿主行为：冷启、热应用、保存后重开、关闭恢复原画、非目标绘制不变、视口恢复、血条更新及角色切换。不改包、不按角色或文件名分支，保留命名空间和用户配置。两份原版血条 HLSL 的计算和标量读回已有[离屏正对照](F6-MI-COMPUTE-20261118.md)，不等于 Core 或整包已可用。

离屏入口：[Core corpus](../tools/tests/Get-MiCoreCorpus.ps1) 与 [GPU 绘制宿主](../tools/tests/Test-MiRaster.ps1)。后者使用 `-Artifact`、`-Game ZZZ`，可指定 `-GimiHostRoot`、`-GimiModsRoot` 及 `native`、`wrapped`、`interop`、`interop-wrapped`；现有夹具不能替代整包像素测试。离屏回归与用户手动新局的报告分开，实机报告绑定 DLL、PID、MI 会话、包、部位与第一个生产或消费断点。

## 任务二：MI 性能

1. **先量再改。** 固定基线和候选 SHA、GPU/后端、分辨率、原包版本、场景与相机路线、菜单焦点和 TAA/SR/NR/FG 设置；同条件比较「MI 关」「MI 开、无匹配」「MI 开、真实包匹配」。把冷启、导入和热应用单独记账，稳态做 A/B/A 或交叉顺序复测。Phoenix 还未出替换像素时，不把它的拒绝路径当作完整 ZZMI 开销；可先用已有原神双包覆盖共享热路径。
2. **按源帧归因。** 分开记录 CPU hook 的过滤/匹配和缓存命中、Present 准备、状态保存/恢复与提交、Map/读回/围栏的 CPU 阻塞；GPU 侧分开记录 Copy、SO、Compute 等工作和 GPU 前排队。ZZMI 血条的同步读回不并入普通栅格样本。使用同源帧 ID、真实队列和时间边界，报告样本数、P50/P95/P99、匹配和提交量、回退、槽忙及资源预算。用 [运行证据入口](../tools/runtime/Get-F6RunEvidence.ps1) 关联日志；缺少归因用的时间边界就加定向观测，不把总帧时或限频日志计数当 MI 成本。计时分类可参考[性能审查](F6-PERFORMANCE-REVIEW.md)，不沿用其中数值。
3. **先优化最大、可复现的项。** 保留现有的同一 immediate context 内批次去重、纯隐藏不占异步槽、槽满才查实际完成值、Present 准备精确管线，以及按命令顺序更新参数。优化后在同功能、同场景下复验替换像素、合法隐藏、原画回退、绑定恢复与预算；不得用关闭效果、扩大池、删除真实退休同步、沿用未经验证的旧帧换取速度。

## 已知画面问题与取证

| 用户观察 | 接手时的证据与验收 |
| --- | --- |
| 胸部极少数帧闪回原模；应隐藏的网格反复显示/隐藏 | 最新 DLL 只证明修复等描述 RTV 轮换导致的 `copy_desc` 回退。旧局另见原版 SO 写入覆盖和独立 `vb2` 姿态凭证拒绝，不是同一个原因，也未证明对应用户所见胸部。按部位对齐相邻源帧，分别核对替换生产、姿态读取、替换提交和原绘制 `skip`。 |
| MOD 锯齿，疑似未进 SR | 验收的是替换网格与材质进入 SR 实际消费的同源帧场景颜色，并比较 SR 输入和输出像素；调用顺序、Present 有替换画面不算证明。 |
| 开 FG 后模型位置果冻；运动图疑有原模型残留及近固定色的异常值 | 同场景固定镜头，以相同方向移动角色，MI 开/关各采真实相邻源帧，核对 FG 实际读取的运动、深度和对应颜色，验证轮廓、原模区域、符号、尺度、有效区域与代次。不从调试配色直接推断原始数值。 |
| 无法导出连续源帧对 | 用户截图显示 `Preview off`、`Waiting for authenticated physical output`，录制/提交/GPU 完成均为 0，连续源帧对按钮置灰。截图没有锁定具体缺失的条件。此前离屏已修采集早于最终颜色时整对丢弃 guide 的路径，不代表实机可导出；先用「导出当前诊断快照」和[诊断说明](F6-GUIDE-DIAGNOSTICS.md)核对物理输出身份、源帧和 guides 是否就绪。只有 trace 或缺颜色时不做像素结论。 |

以上问题纳入 MI 相关回归，不以逃避回退或放行未证实资源来修视觉。报告要区分「可复现的首断点」「同帧像素已验证」和「实机外观已验收」。

## 交付给部署会话

提交冻结候选路径、完整 SHA256、预期在位基线的完整 SHA256、作用范围、离屏与实机证据、已知缺口。指定 F6 部署会话串行核对精确候选和最新在位版本，基线漂移先停、确认合版；回执分开记原位部署、`.next` 暂存、失败以及实机加载。不要切换启动器配置、替换 Rocket/Neo、动游戏进程或丢掉任一 Vulkan 后端。本轮仅记录交接并部署已验证产物，未改生产代码、未构建、未启动游戏；实机由用户复测。
