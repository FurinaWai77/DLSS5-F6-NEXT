# MI 材质按需加载

这是独立于换装选择的 DX11 功能：优先在原神验证，现有崩铁和绝区零的 DX11 游戏源也可使用同一入口。原生 DX12 ZZMI 使用后台准备原有换装包，不把 DX11 纹理哈希当作 DX12 身份。FSR 桥只负责超分输入；不要让其他纹理替换器与 F6 同时加载同一份包。

## 候选与验证（2026-11-22）

- Release x64 候选 [`OptiScaler.dll`](../build/mi-texture-stream-20261122/isolated-20C64F41/build/out/OptiScaler.dll)，SHA256 `62A23719B4F016A2D00FF2F9044707C72F15603A51E0EB2CAAD9B38F85E4E364`。从当前在位 `20C64F41` 的冻结源码合入材质改动，保留原神外部桥、两条 Vulkan 后端、崩铁 SRMI 和绝区零菲欧妮 Body D 开关。未部署；安装位和三个既有硬链接均为 `20C64F41`，无 `.next`。[源码、产物与测试回执](../build/mi-texture-stream-20261122/isolated-20C64F41/source-verification.json)
- 同一 DLL **80/80** 项离屏通过：原神 48（四条 DX11 路线、真实 Mini PNG、真实 4K DDS、两路 DirectStorage 后备），崩铁 20（含原版知更鸟包 4/4 和计算蒙皮 8/8），绝区零 12（DX11 4，原生 DX12 8，含两路 FG 代理）。独立 WARP 回归验证菲欧妮开关和原生材质；未运行全量公共套件。生成的独立 BC3 sRGB 夹具在四路逐像素读回 mip 0、1、2、3；写入源纹理尾 mip 后立即恢复原画。无 MOD 对照验证停用行为和原版像素，不是性能数据。
- 未验收原神实机命中、同源帧 SR 输入/输出、地图覆盖，或崩铁和绝区零有／无 MOD 的实际 P95/P99。崩铁实机仍应先按[现有原版 Rocket 对照](F6-SRMI-ROCKET.md#实机复测暂停发布先做-rocket-原版对照)辨别包兼容与 F6 的分歧，不用此次离屏通过替代角色验收。

## 使用与导入

1. 在「Pro → MI → 材质包（按需加载）」添加一个或多个绝对 INI 路径，勾选启用，在底部保存设置。同 `match_priority` 时列表上方优先；缺失文件不占用哈希。同一绘制中换装包显式写入的槽（包括置空）优先。
2. 首次启用后重新进入场景或重启，以便记录游戏实际创建的纹理。入口解释静态 `[TextureOverride] hash/this/match_priority` 和 `[Resource] filename`，不执行作者通知或读入附带 DLL、PS1、BAT。模型、着色器、包含条目或材质命令应留在原换装入口。未录到初始字节、写入后身份失效、不完整视图或不可覆盖的命令列表仍画原图。
3. Texture++ Mini 直接选择 `Mini.ini`。仅有 Texture++ Core 4K 增量时，运行下面的离线工具，把两个增量中实际存在、仍由最新 INI 引用的 DDS 复制到新的目录。原 ZIP 不变，也不需要基础包才能验证这批样本。输出的 `import.json` 区分有文件和缺件；该结果不等于完整 Core 4K／地图包。

```powershell
python tools/runtime/Import-F6TextureCore.py <7.0-7.1外层ZIP> <7.1-7.2外层ZIP> <新的输出目录>
```

两份已下载增量合计生成 211 条可用映射，其中 105 张 4096²，7 张 8192²；3,079 条缺文件。真实 DDS 均为单 mip 的 BC3／BC1 sRGB。Mini 为 373 张 PNG。运行时原样读取 DDS 有效 mip 和 BC 数据；未声明颜色空间的 PNG 按实际源 SRV 使用线性或 sRGB 视图。不在热路径补 mip、解包或读回游戏纹理。

已导入的增量入口在 [`build/mi-texture-stream-20261122/Core4K-deltas/Core4K.ini`](../build/mi-texture-stream-20261122/Core4K-deltas/Core4K.ini)，Mini 原包入口是 `D:/DL/modtest/Texture++ Mini/Mini.ini`。两份包有 38 个可用重叠映射。可在实机找到 `e5d256af` 对应物件后，交换两行并对比同一画面；没有实际命中之前，不能用索引交集代替覆盖验收。

## DirectStorage（实验）

- 可选构建：`build.ps1 -DirectStorageSdkRoot <已解包的 Microsoft.Direct3D.DirectStorage 1.3.0>`。普通 build 不需要该 SDK，仍支持后台 PNG/DDS。[官方 NuGet](https://www.nuget.org/packages/Microsoft.Direct3D.DirectStorage/1.3.0) 的示例包 SHA256 为 `8AB6C1082537565388B79050D94FDD7F5F437CD0F1D909E7B19F786042B97177`。SDK 二进制不打入 F6，用于本地测试时须将同版 Microsoft 签名 `dstorage.dll`／`dstoragecore.dll` 放在候选 DLL 旁的 `OptiScaler/DirectStorage/`，并遵守 SDK 分发条款。
- 用 `tools/runtime/Build-F6TexturePacker.ps1 -DirectStorageSdkRoot <SDK> -OutputRoot <工具目录>` 构建打包器，再运行 `F6TexturePacker.exe <SDK/native/bin/x64> <DX10 BC DDS>`。旁生成 `.dds.f6ds`；保留 DDS 原件。每个压缩条带均由官方 CPU codec 逐字节往返核对，不把原有单 mip 补成多 mip，不支持第三方私有 GDDS。
- 同适配器 BC 纹理及共享 fence 在实际原 DX11 设备上成立，且文件队列报告 GPU GDeflate、请求状态成功，才发布替换 SRV。默认选用后台 DDS；SDK 不可用、旁缓存不匹配或共享失败均回退。`storageFlags` 只表示队列能力；帧时与是否成功采样以各自证据为准。
- 本机 RTX 4060 Laptop 的离屏原生 DX11 与 DX11→DX12 两条路线，队列返回 `storageFlags=25`，但原 DX11 设备 `OpenSharedResource1` 对真实 4K BC3 sRGB 纹理返回 `0x80070057`。两路都回退 DDS，实际采样像素一致。该快路当前不作为本机提速；没有通过 RGBA 解码或 GPU 回读绕开这个限制。
- 这次失败发生在提交 GDeflate 请求之前，支持度标志不代表内容已经解压。Microsoft 的[跨 API 共享格式级别](https://learn.microsoft.com/windows/win32/api/d3d12/ne-d3d12-d3d12_shared_resource_compatibility_tier)不保证 BC3／BC7；[官方多 mip 示例](https://github.com/microsoft/DirectStorage/tree/bd8afed283f809ccc5be71cfd18c02df1572bed5/Samples/BulkLoadDemo)只验证 DX12 目标，不保证 DX11 能消费。先测后台 DDS，只有它确实成为瓶颈才值得重新评估共享路线。

## 性能验收

- **原神：** 固定路线、分辨率、贴图、桥和 SR／NR／FG。分别比较停用、后台和 DirectStorage，区分冷进图、热缓存与移动穿越。采集源帧 P95/P99、首张高清贴图时间、磁盘、CPU 阻塞、GPU 排队和显存，检查替换进入同源帧的 SR 实际输入和输出。离屏样本不代表地图覆盖。
- **崩铁和绝区零：** 分别做无 MOD 的旧／新 F6、有 MOD 的旧／新 F6。无 MOD 不实例化材质 worker；用 Windows Performance Recorder 分离文件请求、物理磁盘、上传和 CPU／GPU 等待。工具 `tools/runtime/Measure-F6TextureRoute.ps1` 提供 `-Start`／`-Stop`，记录工件哈希、阶段、场景和 ETL；它不启动游戏、不修改配置、不证明进程加载身份。未测出本体读盘收益时，不宣布原版提速。
- `MI texture ready` 日志记录前几张贴图的读取、创建与请求到就绪时间；DirectStorage 的 `read_us` 包含当批 GPU 生产完成等待，不能与独占 GPU 解压或纯磁盘时间混用。按真实消费 fence 退休，VRAM 预算紧张时让原图先出。

每款游戏第一轮把 FG 关掉，固定 API、SR／NR、分辨率、限帧及相机路径，交错跑三对，冷进图、热缓存、走图分开。重启游戏不等于清空系统文件缓存。按本局 PID 和主交换链取样，先确认实际加载身份再对比：

| 指标 | 核对方法 |
|---|---|
| 源提交 P50/P95/P99 | [PresentMon CLI](https://github.com/GameTechDev/PresentMon/blob/v2.6.0/README-ConsoleApplication.md)用 `--etl_file` 试读同一 ETL，以 `--v1_metrics --qpc_time` 导出 `msBetweenPresents`。保留应用提交但未显示的帧，并报样本数。缺图形事件时另录 PresentMon、按 QPC 对齐。不要混入 FG 或把提交间隔当显示 FPS。 |
| 物理磁盘 | WPA 的 [Disk Usage](https://learn.microsoft.com/windows-hardware/test/wpt/optimizing-performance-and-responsiveness-exercise-2#step-5-analyze-process-disk-usage)看读字节、I/O 时长和磁盘服务时间；用 File I/O 按游戏文件及 MOD 路径归因。两者不是同一个计数。 |
| CPU 执行与阻塞 | WPA 的 [CPU Usage (Precise)](https://learn.microsoft.com/windows-hardware/test/wpt/optimizing-performance-and-responsiveness-exercise-3)用等待和唤醒栈定位阻塞；正在执行的解码、驱动和 hook 则看 Sampled。 |
| GPU 排队与执行 | [GPUView](https://learn.microsoft.com/windows-hardware/drivers/display/context-cpu-queue)在同一上下文与引擎配对提交、开始、完成。区别队列等待与执行时长，不拿帧显示队列替代。 |

用管理员 PowerShell 开始和停止同一局的 WPR 录制，`-OutputRoot` 每次选新目录；建议选与游戏不同的物理盘，用短路线避免录制写盘影响基线。本机普通权限验证了拒绝分支（`0xc5585011`），没有采到游戏 ETL。

## 公开实现对照

- [Special K](https://github.com/SpecialKO/SpecialK/blob/6418ae3463aba64faed8c23d5a2cf6a34d4aee60/src/render/d3d11/d3d11.cpp#L6133-L6215)复用已创建纹理，但普通 DDS 缓存未命中时仍同步读盘；不照搬它的加载位置。[PPSSPP](https://github.com/hrydgard/ppsspp/blob/2e7e6ab5a7b3af5ae7cc053506c148f84f39f119/GPU/Common/TextureCacheCommon.cpp#L617)把替换就绪和当帧是否准许重建分开，DX11 仍整张创建。后续先用单图 `create_us` 和 CPU 等待确定是否需要改变上传预算。
- [Wicked Engine](https://github.com/turanszkij/WickedEngine/blob/4c03c9a2a7632136f0284025c6449c353309f3a1/WickedEngine/wiResourceManager.cpp#L1048-L1275)按文件偏移读取需要的 mip 尾段，[O3DE](https://github.com/o3de/o3de/blob/65bc1e40e57400cf8352343135c62044b8342838/Gems/Atom/RHI/DX12/Code/Source/RHI/StreamingImagePool.cpp#L594-L650)有引擎级分级驻留和上传完成发布。F6 首版按整张回收；若实测定位到 4K/8K 创建或驻留拉高 P99，优先给有完整 mip 的包做低清先到、高清就绪再换，不改写现有单 mip Core 增量。
