# 绝区零 GPU 挂起：会话 59404

2026-11-30，本机时间。实机会话 `20261130-165112_ZenlessZoneZero_59404`，F6 `c51a14e0`。结论分两层：本局 Unity 因 D3D12 设备挂起主动退出；同一提交在 ReShade 提交监控器里引入了可复现的双队列死锁，但现有现场记录不能把两者等同。

## 实机时间线

| 时间 | 证据 | 可以判定什么 |
| --- | --- | --- |
| 16:53:26.514 | 会话 OptiScaler 日志第 78258 行，NR 的 6362 号样本在实际队列上 `fenceCompleted=1`、目标 1 | 此次 NR 工作确实完成；不代表后续每帧都完成。 |
| 16:53:27.169 | 第 78303 行，外部 BeforeSR 遇到上一批未完成 | 这里观察到积压，未记录是哪一条队列依赖造成。 |
| 16:53:27.676 / 28.228 | 第 78321、78367 行，Streamline 对值 6365、6366 的 GPU fence 各等了 500 ms | SDK 等不到 GPU。没有记录等待 fence 的对象身份，不能用数值拼接不同队列的完成记录，也不能据此判定 FG 引起挂起。 |
| 16:53:28.380 | 同一时间窗口系统日志，`nvlddmkm` 事件 153 | 驱动亦报告 GPU 错误；事件没有给出故障命令列表。 |
| 会话结束 | 本地化的 `miHoYo/绝区零/Player.log` 第 335–337 行：读时间戳缓冲区返回 `0x887A0005`，设备移除原因为 `0x887A0006`，随后引擎报告 hang 并终止 | `Map` 是观察到设备丢失的位置，不是造成故障的 GPU 指令。 |

菜单打开前，第一次 500 ms 超时已经发生。较早的 native FG guide 提交样本和本局 SDK 状态查询记录的是同一队列地址 `0x17FFBA78B00`；这不是崩溃帧的逐提交跟踪，也不是下述 ReShade 队列环的证据。较早的 `c408f86b` 局也有驱动错误，不能用后来的代码回归一并解释。

## 可复现的代码回归

`OptiScaler/integration/HoYoShadeExternalBatch.h` 中的 `Monitor::Begin` 遍历 `sharedTails_`，在执行匹配的外部命令列表前，对其他队列尚未完成的 tail 发出 GPU `Wait`（该提交第 646–658 行）。范围不只包括本次重放的录制。D3D12 WARP 父子版本对照步骤：

1. 在 Q1 完成外部录制 A，保留已关闭但未 Reset 的命令列表，使 A 可以重放；准备 fence 已完成。
2. 在 Q0 排入 `Wait(G,1)`，随后提交另一份外部录制 B。Q0 的 B 尚未完成。
3. 在 Q1 提交不相关列表并确认能完成，然后在 Q1 重放 A，在它之后排入 `Signal(G,1)`。
4. 父提交 `7acb9cdd`：Q1 到达 Signal，两个队列自行完成。`c51a14e0`：监控器让 Q1 先等 Q0 的 B，Q0 又在等 Q1 发 G。独立第三条队列仍可前进；测试专用的 CPU 发 G 后两条队列均恢复。两次测试都没有移除 WARP 设备。

这证明的是新增等待边可使两条实际队列永远无法互相放行，并非复现了驱动设备丢失。不要直接删去 `Wait`：不同录制仍可能引用同一 scratch、效果堆或深度绑定，失去保护会引入并发覆写。修复需让尚可重放的录制拥有独立且能安全退休的可写状态，或在录制前安全拒绝无法隔离的工作，并保留真实队列 fence 与 Reset 契约。

**现场归因所缺的证据：** 对匹配的外部列表保留有限的提交序列，记录录制代次、提交队列、插入的等待 fence/值及其生产队列、tail signal 和实际完成值；与设备丢失时的 DRED breadcrumbs（若可用）对齐。若故障窗口没有跨队列重放等待，就排除此环，转查挂起时最后推进的 GPU 列表。无需先改用户预设、关 FG 或降低 MXAO 采样。

## 修复与验收

- 提交监控器不再让宿主队列等待另一宿主队列的退休 fence。私有队列准备数据的依赖保留，每次执行仍在真正提交的队列上发出退休 signal。
- 当前生产路径的 scratch、效果堆和 DEPTH 是一套共享可写资源。在旧列表 Reset（或销毁）、未结束的提交完成登记、所有相关 fence 实际完成前，不借出这套 runtime，不执行编辑器更新，也不录入新效果。不同资源域的列表仍支持合批提交。已经完成过的同一 DIRECT 列表由宿主按 D3D12 契约合法重放。
- 这是以保真和安全优先的修复，不是逐帧滤镜保证。环形命令列表延迟 Reset 时，冲突帧保持当帧原图，可能出现滤镜间歇。`replayable_owner=true` 与限频的 `BeforeSR pending`、`BeforeSR retirement` 可区分未封口的列表、私有准备和宿主队列尾 fence。日志不是 DRED，也不提供挂起指令的地址。
- 可复现回归：在项目根运行 `./OptiScaler/integration/tests/before-sr/run.ps1 -Mode external-batch` 检查同域准入、重放不成环、异域合批、准备/退休；`-Mode single-external-preview` 用实际 ReShade core 校验拒绝帧保持原像素、重放读旧深度、退休后新列表能写回。均不需要启动游戏或修改预设。

## 后续：绝区零滤镜闪烁（PID 80316）

`d15a878b` 的 17:50:18 会话既记录过 `depth_bound=true techniques=2`，也反复记录 `replayable_owner=true techniques=0`。当局编辑器的 `Live-1.ini` 选择 Launchpad + MXAO，`NORMALS_MODE=1`、`SHADING_RATE=0`、预览关闭。这里处理的是滤镜有无交替，不是证明上一局设备挂起的成因。

绝区零的外部 BeforeSR 在主列表已实际提交且仍可重放时，允许已核对的空间 MXAO 使用最多两个辅助 runtime。每个 runtime 有自己的准备队列、效果资源、颜色/深度副本和私有预设；设置由主编辑器维护，辅助槽确认新预设和重载后再出图。未提交的列表、满槽、半速/四分之一速 MXAO、时域组合及未知滤镜均不放宽复用条件。首次编译或切换预设期间不保证每帧写回。

运行 `OptiScaler/integration/tests/before-sr/run.ps1 -Mode single-external-mxao -ZenlessRingSlots 3 -OutputDirectory build/zzz-real3` 测实际 shader；可用 `-RingPreset` 指定当局只读预设。二槽/三槽分别要求预热后连续 6/9 帧写回、满槽保留原图、跨队列真实退休及恢复；编辑器测试要求旧录制仍有 AO、新录制的零强度不再压暗像素，并拒绝半速历史跨槽。`single-external-preview` 同参数逐像素检查换帧和重放时的颜色、深度。以上均为离线 WARP 结果，游戏画面和性能另验。
