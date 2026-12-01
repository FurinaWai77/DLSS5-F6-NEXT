# 2026-12-01 原神与崩铁卡顿取证

## 原神：启动、MOD 生效和普通运行的长帧不是同一个问题

会话 `20261201-192315_YuanShen_91464`，PID `91464`，实际加载 `10dc52c5`；会话 DLL 路径核对 SHA256 `1FC9C43194F492D649F22B475E9FA5B952E68CAB51B547E011D53A1B60AF2D6D`。数据来自该会话的 `opti-configured-784CEF0274B47D8E-OptiScaler.log`，时间均为北京时间。以下为调用线程墙钟，不是 GPU 独占时间；嵌套项不可相加。

| 时间 | 实测 | 结论与证据边界 |
|---|---|---|
| 19:23:52–59 | `srEvaluate` 6631.8 ms，内层 `srProviderEvaluate` 6259.7 ms，`srNrBefore` 78.1 ms | 首次 SR provider 调用是启动大卡的主要已知区间，内部原因未知。 |
| 19:25:28 | 源间隔 438.9 ms；`interopPresent` 396.7 → `nativeCopyInclusive` 394.5 → `nativeProducer` 394.5 ms | 同刻 GIMI 请求 3 应用完成，距内层结束约 35 µs。`nativeProducer` 包住 `OnFGPresent`，不是具体深度算法的计时。包解析已在 worker；尚不能区分状态保存、`BuildSession` 设备准备和发布各占多少。 |
| 19:26:31 / 19:26:33 | FG Present 157.4 ms（SDK Present 157.3 ms）；另一次 SR 准备 69.3 ms（信号提交 69.2 ms） | 有独立于 MOD 切换的长帧；提交耗时不证明在 CPU 等待某个 fence。 |

19:25:00 至 19:26:35（不含结束点），2271 个源帧，中位 41.21 ms、P95 48.89 ms，9 帧超过 100 ms。下一步在 MOD 生效线程分开量旧状态保存、设备资源创建与发布；不要按外层名称归因或移除真实退休同步。

## 崩铁：首次 NR 层准备阻断，不是原神的首次 SR Evaluate

会话 `20261201-192840_StarRail.exe_110864`，PID `110864`，以会话内完整 `diagnostics/hkrpg_bilibili/OptiScaler.log`（45,276,744 字节）为准，而非 16 MiB 裁剪件。启动行确认 `10dc52c5`，该游戏缓存 DLL 当前 SHA256 与上文相同。

| 时间 | 实测 | 定位 |
|---|---|---|
| 19:28:51–56 | 首次 NR dispatch 的源间隔 5340.3 ms；`interopPresent` 5316.5 → `nrPresentInclusive` 5309.6 → `ModelLoop` 5294.55 → `Layer` 5294.52 ms | R835 `stage=2` 的 CPU 包含及排他墙钟均为 5294.52 ms；`stage=3`（ProviderCall）计数 0、`modelCallsThisDispatch=0`，空间打包已记录但最终 resolve 未记录，`model_result=0xBAD00000`、`ran=false`。这次未进入计数的模型 Evaluate，不是 GPU 用了 5.3 秒。 |
| 19:29:36 | 源间隔 2580.7 ms，`presentOutsideUnknown` 2574.5 ms | 几乎整个长间隔在两次 Present 调用之间、现有探针未覆盖的范围，不能据此归因于 FG SDK 或 NR。 |
| 19:33:00–19:37:00 | 7988 个源帧，中位 29.83 ms、P95 34.08 ms，3 帧超过 100 ms | 稳态有偶发尖峰，但没有持续重复首帧的 5 秒级阻断。 |
| 19:37:23–27 | 出现 711、1102、1067 ms 的源间隔；19:37:24 有 `presentOutsideUnknown` 1084.0 ms；19:37:23 的节拍样本 `fg_active=false`，SDK Present 1.18 ms | 已接近会话收尾，单列，不拿失活阶段当成稳态 FG 性能。 |

**持续调查优先级：** 按实机提交 `10dc52c5` 的 `DlssNrCadenceLedger.h` 枚举解码。`DlssNr_Dx12.cpp` 的 Layer 到 ProviderCall 之间，尺寸转换失败和 FP8 `BeginDx12` 未就绪都可以提前退出；现有回执没有给出这次命中的分支。应在原有采样的首 dispatch 记录 `pass/preset/resized`、提前返回原因及转换、预览、FP8 准备的独立墙钟，再决定修哪条路径。全局还观察到 61 次外层 DX11 CreateFeature 完成记录；次数不能证明每次都造成可见卡顿，不据此引入 SR 对象池。
