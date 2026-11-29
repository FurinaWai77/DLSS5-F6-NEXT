# 2026-11-29 NR 性能夹具

从 `build/f6-perf-bench-20261129` 迁出。三份历史审查材料不是运行指令。此宿主是离屏 DX11、显式 TAA shader hash、单次匹配 Draw 的合成场景；不覆盖真实原神 Bridge、自动 TAA 候选、其他图形后端或显示延迟。没有已验证的 A/B/A 或实机性能结果。

## 安全前置条件

- 编译可用 MSVC x64 C++20，包含 `OptiScaler`，链接 Windows SDK 的 `d3d11.lib`、`d3dcompiler.lib`、`user32.lib`。EXE、中间文件和编译进程的 `TEMP` / `TMP` / `TMPDIR` 都在当前工作树 `build` 下专用 D 盘 scratch；不构建、不复制 F6 DLL。
- 参数为 `width height sourceFrames runFrames --dll <绝对路径> --input <绝对路径> [选项]`。宿主只接受解析后位于项目指定 F6-ASI `Lib` 内的 `OptiScaler.dll` 与 `grass-input.bin`；直接加载前者，仅以二进制只读打开后者。每帧输入依次为紧密排列的 RGBA16F 色彩、R32F 深度、RG16F 运动向量三个平面，共 16 字节/像素。可用 `--scale-from WxH` 声明不同的源尺寸。不要把资产复制、改名或硬链接进 scratch。
- 若将来安全复跑，工作目录须是当前工作树 `build` 下独立的新子目录。宿主只新建 `taa-profile.ini`，绝不覆盖已有文件。F6 配置必须显式指向该 profile；**F6 默认从 DLL 同目录读 `OptiScaler.ini`，仅换工作目录不会隔离配置。** 不借用现用槽或修改启动器/游戏配置。
- **未审核具体候选及其配置、依赖与写入链，不运行。** `LoadLibraryExW` 限制宿主此次加载的依赖搜索，并回查主模块路径，但不限制 DLL 初始化、后续插件或模型/驱动运行时的文件写入。运行前核实实际模块与输入 SHA256、禁用所有捕获/导出及未批准插件，并确认缓存、日志、临时路径及所有加载链遵守项目限制。例如旧 NR forwarder 的 `loadD3D11Snippet` 会把运行库复制到 `GetTempPathW` 下，未经消除此写入路径不得使用该路线；改 `TEMP` 或把副本改名都不能绕过限制。本轮没有运行宿主。

## 计时与校验口径

- `end-drain`（默认）以 `--max-in-flight` 限制 DX11 事件在途数（默认 2）。从第一次绕环起，重用前先确认目标槽退休，再发出下一帧的任何命令；预热也受限，且在开始计时前排空。`per-frame` 固定深度 1，逐帧等事件而非逐帧读回。
- 只接受事件查询 `S_OK` 且 `TRUE`；`S_FALSE` 继续有限轮询，错误、设备移除或单次等待超时（10 秒）令夹具失败。必要时显式 `Flush` 一次，随后按约 1 ms 间隔轮询；上限针对轮询，不是整个进程的 watchdog，也不能打断卡死的驱动调用。
- `BENCH_JSON` 中的 `total_submit_ms` 截止于末帧 `Present` 后的事件 `End` 返回，包含此前的背压和帧间限速，不是纯 CPU 提交成本。`d3d11_event_complete_ms` 和对应 FPS 截止于观测到末帧事件完成；不包括末帧后的限速或尾帧读回，也不证明其他队列、NR 模型或显示完成。
- 分项是宿主 QPC 墙钟：槽位退休等待、上传、额外 Draw、TAA Draw（含绑定和 `ClearState`）、Present、事件 `End`、逐帧同步等待。CPU 帧窗口不含帧间限速和最终排空，帧起点间隔则包含帧间限速（`frame_interval_samples` 为 0 时无样本）；这些数值可能包含驱动或 hook 阻塞，不是 GPU 时间。`--pace-us` 会改变帧节奏及可能的 NGX `deltaMs`，对比应固定并核对实际输入时序。
- 尾帧在计时结束后通过独立事件等待 staging 拷贝，再用 `DO_NOT_WAIT` 映射。`BENCH_VERIFY` 只报告帧数和按有效行字节（排除 `RowPitch` 填充）计算的 FNV-1a 64 位摘要；逐帧拒绝非有限值或中心像素仍为原始品红回退。`--verify-out` 逐个校验测量段的帧，不输出性能数字；两种模式都不落原始像素。摘要/回退检测不是当前帧来源、模型调用或视觉正确性证明。
- 对比优化时固定宿主、DLL/模型/输入身份、配置、适配器与功耗，交错重复 A/B/A 和 B/A/B；另核对输出帧、跳帧、模型调用、历史命中与已加载模块。GPU 分区需独立的同次采样及实际队列退休证据。
