# F6 项目协作规则

本仓库用于 OptiScaler F6（Windows x64 / C++ / MSVC）。实现、分析和文档工作均以 F6 为范围；旧根或其他分支资料只在明确需要时作为历史参考，不把其中的路径、状态或测试结论当作当前事实。

## 架构与工程原则

- **高可维护性优先**：评估与实现需求时优先消除历史债、收敛状态机并保持清晰职责边界，不做继续堆叠分支复杂度或掩盖问题的最小胶水修复。
- **授权精简与重写**：允许直接删除已废弃或无实际价值的历史功能、重写高耦合巨型模块、合并精简跨层调用链路，并允许联网检索相似公开仓库吸纳成熟设计。
- **后端保留边界**：已废弃的内部原神 FSR 捕获链应整体移除（原神统一走外部 `genshin_fsr_brigde` 直连 NGX/DLSS 输入）；**Vulkan 后端（含 Vulkan 原生及 Vulkan-w-Dx12）保持完整可用**，修改公共接口时须同步兼顾 DX11 / DX12 / DX11-w-Dx12 / Vulkan 编译与语义闭合。
- **高效批量执行**：合并相关检索、分析与验证操作，减少无意义的多次零散调用与重复循环。

## 部署约定

- F6 有部署需求时，由当前会话将已验证的产物路径、SHA256 和既有目标位置提交给 [部署](codex://threads/01a1f1b3-e3d9-7162-9c72-729a026fd9e1) 会话。原位覆盖由该会话执行，按实际部署回执报告结果。
- 部署只在既有目标位置原位覆盖 DLL（如 `tools/runtime/Deploy-F6.ps1`），保留硬链接；不为每次构建创建新的 Opti 包、版本或 runtime。
- OptiScaler 构建选择与所有启动器选项由用户设置；未经用户明确要求，不调用构建选择或配置修改 CLI，不修改相关数据库、配置或 profiles。
- 游戏测试由用户手动完成，包括启动、进入场景、操作、调整选项和退出；开发会话负责构建、读取日志和分析采样，不控制桌面或通过 CLI 启停游戏。确需读取管理员进程且普通权限不足时，仅使用经过系统授权的提权只读工具。
- 部署不查询或判断游戏是否运行，只按目标 DLL 的实际文件占用处理：可写则原位部署并保留硬链接；被占用则写同目录 `OptiScaler.dll.next`，记录为待替换，不冒充已部署。不因游戏进程存在阻止部署，不为部署强制终止游戏进程。需要重启加载时由用户手动退出及重开，再执行同一原位部署入口。
- “可回退”指代码层面的可回退，保留源码提交/保存点；不据此创建部署版本、切换包或恢复启动器选项。

## F6 路径

- 接手先读 `README.md`、`docs/CURRENT-STATE.md`、`docs/F6-HANDOFF.md`；来源统一见 `D:/CODE/DLSS5_NEXT/docs/REFERENCE-REPOSITORIES.md`，历史进度与验收边界见 `docs/F6-STATUS.md`。
- SR/NR/FG 公共链路：`OptiScaler/hooks/`、`OptiScaler/inputs/`、`OptiScaler/upscalers/`、`OptiScaler/native/`、`OptiScaler/with_dx12/`、`OptiScaler/framegen/`、`OptiScaler/dlssnr/`、`OptiScaler/shaders/dlssnr/`。
- 构建入口：`build.ps1`；产物和日志：`build/out/`、`build/msbuild.log`；原位部署：`tools/runtime/Deploy-F6.ps1`；运行证据工具：`tools/runtime/Get-F6RunEvidence.ps1`；公共回归：`tools/tests/Run-CommonCoreTests.ps1`。

## 外部参考

- 原神 FSR Bridge：`https://github.com/AizawaHikaru233/genshin_fsr_brigde`。原神通过该外部桥接入 NGX/DLSS 输入。
- GIMI ReShade DLSS integration：`https://github.com/CXP-2024/GIMI_reshade_dlss_integration`。参考其与 GIMI/ReShade 的兼容实现；不要据此假定 F6 的 SR/NR/FG 资源生命周期相同。
- 允许联网检索并参考 OptiScaler 官方上游及同类公开仓库（NR 历史、XeFG、低延迟/计时、多后端 NR 等），记录参考来源与边界，不盲目整枝照搬。

## 子智能体协作

- 所有子智能体统一使用 `gpt-6.2-sol`（`high`），不得使用其他模型（含 6.1 Sol 和 DS）。子智能体只读，可并行执行代码审计、依赖闭包梳理、日志分析、外部仓库检索与独立复核；核心设计与代码修改由主会话核实并统一集成。
- 子智能体必须由当前主会话创建和管理；不得到之前的会话创建、调用、恢复或派发子智能体任务；任务完成后及时关闭回收。
- 创建已超过 30 分钟的子智能体不得再调用或复用；默认每次独立子任务新建实例，仅当当前会话内未满 30 分钟且上下文直接有用时才复用。

## 产品边界

- 40系6倍帧生成由asi提供，本项目无相关代码，也不分发asi。
- 崩铁已移除 `NgxFeatureCache.asi`。保留普通 NGX 生命周期、NR 历史与实际 GPU 退休同步，禁止重新引入内置 SR 对象池。

## 问题与进度

用户确认的 [已知问题](README.md#已知问题) 和 [开发计划](README.md#开发计划) 统一在 README 维护。按游戏、设备和功能分别验收。部署身份与验收证据见 [交接](docs/F6-HANDOFF.md)。

## 实施与验证

- 先沿 F6 的实际调用链确认所有权、资源身份、队列和退休条件，再调整抽象；优先使用统一公共接口和测试，不为单个游戏复制整套项目线路。
- 资源只有在实际所属 queue/fence 完成后才能退休；CPU 返回、Ready、窗口 ACK 或其他对象的 fence 不能替代。
- 保留 SR、NR、FG 各自语义及用户配置。不得通过删拒绝条件、复用旧帧或扩大资源池掩盖断链。
- 构建、部署、实际加载、画面正确性和性能是不同验收项。当前加载内容须绑定当局 PID、加载身份与证据，旧 PID、旧日志或旧部署快照不能证明本次加载或性能；用户体感与显示采样分别记录。
