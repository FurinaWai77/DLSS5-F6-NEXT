# 原神手测后交接

## 本局身份

- 会话目录为 `D:\APPS\test\TEST\HoYoShadeHub_Portable_1.4.5.0_x64_Full\log\sessions\20261124-145224_YuanShen_210864`。PID `210864` 于北京时间 2026-11-24 14:52:24 启动，HoYoShadeHub 在 14:56:13 记录游戏退出。
- OptiScaler 日志为 `opti-configured-784CEF0274B47D8E-OptiScaler.log`，SHA256 `06701D64442ABF04F035100EF1F998656F51FA425544A42F2696DC7CAB4A465E`，共 157,596 行。`Get-F6RunEvidence.ps1` 确认 PID `210864` 和加载版本提交 `0db5440`。
- 会话使用 `Dx11Upscaler=dlss_12`、NR、DLSSG FG 和 5 倍插帧。部署回执及会话对应的 `OptiRuntime\784CEF0274B47D8E\OptiScaler.dll` 当前 SHA256 均为 `1EF34AD3ACB9FC37062EF8CD43FDF57796A09A9BAA3CBEC2DEC6809F8FAF1FC0`。进程内存映像哈希没有记录。
- 会话清单记有旧目录中的 `Dx11FsrBridge.dll`，Hub 同局日志同时报告找不到配置所选的 FSR Bridge。实际运行的桥接路径和 NR 输入所有权仍需根据模块加载日志核实。

## 角色回退

- 14:54:06.647，奥黛塔 body A/B/C/D/E、eye A、hair A 共 7 个替换绘制被拒绝。日志行 58741–58747 的 `bindingStage=resource-identity`，源资源虽 tracked 且 `gpuOrdered=true`，但 `currentWrite=false`、`writerFrame=0`。对应包记录的 writer draw 为 283784、283786、283788，随后游戏 draw 284117–284127 无法解析为可用的当前顶点绑定。安全回退到原始绘制与用户看到的偶发模型回退一致。
- 14:54:31.733 另有 `input vertex outside published stream` 拒绝。14:55:28.729 又有 `package index requires current replacement stream` 拒绝。这些事件说明触发回退的是替换顶点绑定或当前 stream 覆盖校验失败。为何已跟踪资源在后续 draw 中丢失可用身份，仍未闭合。
- 14:52:44.130 另记录奥黛塔 `OdetteEyeAHighlightDiffuse.dds` 缺失并以 null 纹理继续。这是眼部高光贴图缺项，和上述几何绑定拒绝分开调查。
- 下一步沿 `GimiRuntime.cpp` 的 `ReadBinding`、`ResourceBinding`、`PreviousDispatchVertex` 和 mesh writer 收据追踪对象身份、代次、SO 字节区间及包索引覆盖。复现应按角色切换前后同一设备的多部件绘制顺序比较，并保留旧资源过期或覆盖不足时的拒绝条件。

## 卡顿与 CPU 阻断

| 观测 | 本局数据 | 解释边界 |
|---|---:|---|
| NR GPU 录制 | 55 个同 recording 且实际 queue fence 已完成的样本。总耗时中位数 `22.485 ms`、P95 `23.5899 ms`、最大 `25.9697 ms`。其中模型中位数 `18.5242 ms`，resolve 中位数 `3.3987 ms`。 | 这是明确的 GPU 帧成本。模型输入为 `2048x1280`，场景输出为 `2560x1600`。画面重构效果仍需结合像素对照和实机观察确认。 |
| Reflex 延迟报告 | 264 个有效报告。报告区间中位数 `60.729 ms`、P95 `87.131 ms`、最大 `556.488 ms`。GPU-before-start queue P95 `36.336 ms`，GPU span P95 `67.721 ms`，GPU active P95 `41.123 ms`。 | 这些数据描述 Reflex 报告端点，尚无输入到光子测量。最大报告的 `525.924 ms` 位于 GPU end 之后，CPU 阻断原因仍待线程状态或调用内分段证据确认。 |
| Source Present pacing | 38 个配对样本。Present tail P95 `22.343 ms`、最大 `23.245 ms`。其中 Reflex sleep P95 `22.270 ms`、最大 `23.196 ms`。 | Reflex sleep 是已观测到的刻意等待，能解释部分源线程停留时间。其它已测 Present tail 阶段最大约 `1.051 ms`。 |
| SR 资源同步 | `srSyncSignalSubmit` 13 个样本，中位数 `26.804 ms`，P95/最大 `100.288 ms`。在 14:54:00.156、frame 434 测得 `100.288 ms`。父级 `srPrepareResources` 同一时段 `100.388 ms`。 | 源码将子跨度放在 `Dx11DeviceContext->Signal` 调用周围，说明该 D3D11 同步 API 存在长 CPU 墙钟跨度。API 内线程是在驱动执行、等待还是被系统调度暂停，当前记录没有区分。父子跨度重叠，不能相加。 |
| FG Present | 最大 `568.461 ms`，发生于 14:53:58.146。 | 目前计时包住整段 FG Present，缺少内部阶段拆分。需继续区分 Streamline 调用、互斥、等待和驱动时间。 |

本局另有 Streamline 警告，称同步 Present 未取得 mutex 并跳过该次呈现，时间为 14:53:41。该事件需要与生成帧连续性对照，日志没有把它与 568 ms 的 FG Present 跨度直接关联。

`srEntryInterval` 与 `presentEntryInterval` 是相邻调用之间的墙钟间隔。它们的最大值分别为 `9.972 s` 和 `17.493 s`，不能解释成函数内 CPU 工作或单帧阻断。启动期 `srProviderEvaluate`、`srNrAfter` 的秒级跨度也需要按初始化阶段与稳定帧分组后再归因。

## 当前代码状态

- 前一轮代码变更仍在未提交工作树中，包含 MI stream-output revision 修正和诊断增强，以及 Source、NR Model、FG、NR History 的同 Evaluate 对齐导出与分析测试。当前工作树还有其他 SR/MI 变更，接手时先检查 `git status --short`，不要清理或重置这些改动。
- 本局没有导出同一 Evaluate 的 FG/NR 深度与运动向量对照。预览中的正反方向差异仍未判定是显示变换还是实际输入方向。
- NR 模型调用记录为成功，但本局日志没有最终画面贡献或同 Evaluate fresh/final 像素比较。移动场景重构质量仍待闭合。
- 本轮新增调查交接文档，没有产生产品代码变更或部署动作。

## 后续工作

1. 复核 7 次奥黛塔拒绝对应的资源 ID、mesh writer 收据和完整 SO 写入区间，再设计不跨设备、不越过真实 fence 的身份延续修复及回归。
2. 给 D3D11 `Signal`、同步锁、`Flush`、D3D12 queue `Wait` 和 FG Present 子阶段增加同一 QPC 区间证据，统计稳定帧 P50/P95/P99，并将采样与日志开关分开做成本对照。
3. 以已验收 NR 配置复核 GPU 成本，避免把模型本身的约 `18.5 ms` 中位耗时与 CPU 阻断混算。
4. 在下一次用户手测中导出同一 Evaluate 的四路 guide pair，再决定深度/运动方向修正。部署、游戏加载和画面验收继续分别记录。

## 主要证据

- 会话索引 `session.txt`、`digest.txt` 与 `background-handoff.json` 位于上述会话目录。
- 分析入口为 `tools/runtime/Get-F6RunEvidence.ps1`，本局调用使用 PID `210864` 和加载版本 `0db5440`。
- CPU 区间定义见 `OptiScaler/upscalers/CallerCpuTrace.h`。SR 同步调用见 `OptiScaler/with_dx12/dx11_with_dx12.cpp` 的 `SyncDx11ToDx12`。MI 绑定拒绝见 `OptiScaler/mods/gimi/GimiRuntime.cpp` 的 `ReadBinding` 与 raster admission。
