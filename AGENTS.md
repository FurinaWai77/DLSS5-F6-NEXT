# F6 项目协作规则

## 日志与检索边界

- 当前实机日志根目录为 `D:\APPS\test\TEST\HoYoShadeHub_Portable_1.4.5.0_x64_Full\log\sessions`。优先使用目标 PID 对应的单个会话目录和其中明确的日志文件。
- 本工作树中的构建、测试和分析日志放在 `build\`。不得扫描整个 `D:\APPS`、整个会话根目录或整个仓库来找日志。
- 禁止无范围的大范围 `rg`。检索必须指定单个文件、单个会话目录或明确的源码子目录，并优先使用 `-m`、时间窗口、关键词和 `Select-Object -First` 限制输出。
- 日志检索命令默认使用不超过 10 秒的短超时。PowerShell 示例为 `$job = Start-Job { ... }; Wait-Job $job -Timeout 10; Receive-Job $job`，超时后停止任务，不继续扩大扫描范围。
- 不得为日志检索启动后台 agent 或长时间运行的递归扫描。需要更大范围时，先缩小目标并说明原因。

本仓库用于 OptiScaler F6（Windows x64 / C++20 / MSVC）。所有分析、实现、测试与文档工作均以当前 F6 工作树为准；旧根或其他分支资料仅作历史参考，不把其中的路径、状态或测试结论当作当前事实。

## 架构与工程原则

- **高可维护性优先**：优先消除历史债、收敛状态机、保持清晰职责边界与低锁竞争，不做堆叠分支复杂度或掩盖问题的胶水修复。
- **授权精简与重写**：允许直接删除已废弃或无实际价值的历史功能、重写高耦合巨型模块、合并精简跨层调用链路，并允许联网检索 OptiScaler 上游及同类公开仓库吸纳成熟设计。
- **四后端语义闭合**：已废弃的内部原神 FSR 捕获链保持移除（原神统一走外部 `genshin_fsr_brigde` 直连 NGX/DLSS 输入）；**DX11 / DX12 / DX11-w-DX12 / Vulkan（含原生 Vulkan 及 Vulkan-w-DX12）四后端必须保持编译与语义闭合**。
- **真实 GPU 退休契约**：资源只有在所属实际 queue/fence 完成后才允许退休或复用；CPU 返回、Ready、窗口 ACK 或无关对象的 fence 不能替代。保留 SR / NR / FG 各自语义及用户配置，不得靠删拒绝条件或复用旧帧掩盖断链。
- **高效批量执行**：合并相关检索、编辑与验证步骤，避免无意义的多次零散调用和长时轮询。

## 测试与构建流程（定向快测优先）

- **Git 是源码版本库**：将源码、复现脚本、构建配方和必要的验收结论放在受 Git 管理的位置，按工作单元提交。不要用 `build`、临时目录、复制的源码树、DLL 或 ZIP 做版本管理；不得把新 Git 工作树放进 `build`。本地提交不等于发布、部署或验收。不要提交凭证、机器私有配置、二进制备份或原始实机日志。
- **MI / ReShade 产物**：ZZMI、SRMI、GIMI 与 ReShade 的必要构建产物每项在下述 `F6-ASI\Lib` 中仅保留一份。共享同一文件的模块不按游戏复制。现用入口与硬链接不作为归档位置，不触碰启动器和安装槽。

- **C 盘 Temp 随时清空**：不得在 C 盘存放项目源码、工作树、候选、测试夹具或下列受限文件，不依赖剪贴板/Temp 文件作为唯一证据。不受限的编译临时文件应使用当前 D 盘工作树 `build` 下有界的任务目录；仅对该工具进程设置 `TEMP` / `TMP`（需要时 `TMPDIR`），不要修改用户或系统环境。不能控制临时输出位置的工具先不运行。此规则不授权删除系统或其他程序的临时文件。

- **受限大文件优先于下列旧产物路径**：`ffn*.bin`、`ffn*.cubin`、`OptiScaler.dll`、`nvngx_dlssnr.dll`、`MFGUnlocker.asi`、`nvngx_dlssg.dll`、`nvngx_dlss.dll`、`nvngx_dlssd.dll`、`grass*.bin`、`*.rgba16f`、`fxx*.lib`、`dxcompiler.dll` 的开发用文件只能放在 `D:\APPS\test\TEST\HoYoShadeHub_Portable_1.4.5.0_x64_Full\OptiScaler\local\F6-ASI\Lib` 下。按实际用途和 SHA256 去重，同一文件最多保留两个必要版本；不能改名、打包或在测试/Temp 目录建硬链接绕过限制。运行前核实实际链接、复制、回放输出位置；尚未适配的脚本不得执行。不要移动已部署的运行入口、游戏硬链接或用户预设。旧回放只保留所需指标、哈希与源码，不为每次运行保留原始像素或 DLL。

- **构建预检**：仅标准 Release x64 使用 `build.ps1 -Candidate Candidate-<当前洁净 HEAD 的前八位> -WhatIf` 检查保留位；确认通过后用相同参数去掉 `-WhatIf` 构建。DLL 和 ASI 直接链接到 `Lib` 中新的候选目录；编译中间件、版本头、日志与工具临时文件留在 D 盘。默认输出、Hosted Neo、Clean 和任意路径覆盖不准入。详见 `Get-Help .\build.ps1 -Full`。
- **C++ 语法快测**：在 PowerShell 中运行 `.\build.ps1 -CheckSources OptiScaler/Config.cpp,OptiScaler/menu/menu_common.cpp`，最多 8 个 `OptiScaler` 下的 `.cpp`（路径相对仓库或绝对）。从项目 XML 读取标准 Release x64 宏和 include，用 `D:\VS2022BuildTools` 的 `cl.exe /Zs /Y-`，不运行 MSBuild、不产目标文件、不链接、不部署；仅子进程使用 `build\syntax-*` 临时目录，结束后移除空目录。不与构建选项或 `-WhatIf` 混用。
- **加速定向测试（默认）**：日常改动只测受影响模块，禁止每次都串行全跑上百个无关套件：
  - 自动按 `git diff` 改动范围快测：`pwsh -NoProfile -File tools/tests/Run-CommonCoreTests.ps1 -Scope Changed -Fast`
  - 按领域定向测：`pwsh -NoProfile -File tools/tests/Run-CommonCoreTests.ps1 -Scope FG,MI,Menu`（支持 `Changed`、`Core`、`FG`、`MI`、`Menu`、`NR`、`Interop`、`Runtime`、`TAA`、`ZZMI`、`All`）
  - 指定单套件：`pwsh -NoProfile -File tools/tests/Run-CommonCoreTests.ps1 -SuiteName PipelineTiming,DlssgOptionsPolicy -SkipSharedRegression`
  - 并行度控制：默认 `-MaxParallel 8` 且全局仅初始化一次 VS 编译环境。
- **全量回归（按需）**：仅在重大跨层重构或发版前按需运行 `Run-CommonCoreTests.ps1 -Scope All`；普通修复优先做定向测试，再通过获准的候选槽验证 Release 编译链接。

## 部署与实机验收边界

- **原位部署**：标准 Release 配对使用 `tools/runtime/Deploy-F6LibPair.ps1`，显式指定 Lib 中同一次构建的 DLL、ASI、双方新旧 SHA256 与 ASI 导出。通过定向验证后，默认在既有 `local/F6-ASI` 原位部署并保留硬链接。用户另行指定目标或要求暂缓部署时按当次指示执行。不能使用旧单 DLL 脚本在项目中留二进制回滚副本。
- **占用处理**：部署不查杀、不判断游戏进程状态，仅按目标文件实际占用处理。独立 DLL 更新可写 `.next`；当 DLL 与 `F6Mod.asi` 必须配对时，仅在所有目标均已锁定且身份匹配后原位更新。任一被占用则整对保留在 Lib，不单独发布 `.next`，待可写后应用同一配对。缓存中与 DLL 硬链接同目录的既有独立 ASI 也必须匹配；不创建额外运行槽，不改 profiles。
- **配置与游戏操作边界**：OptiScaler 构建选择与所有启动器选项由用户维护，未经用户明确要求不修改启动器数据库、配置或 profiles；游戏启停、场景切换与选项操作由用户手动完成，开发会话仅做构建、日志/采样分析（如 `tools/runtime/Get-F6RunEvidence.ps1`）。
- **证据绑定**：构建、部署、实际加载、画面正确性与性能是独立验收项；实机结论必须绑定当局 PID、加载版本/SHA256 与日志证据，不拿旧 PID 或旧日志证明新版本。
- **可回退**：指代码层面的 Git 提交/保存点回退，不据此创建部署版本或修改启动器选项。

## 子智能体协作

- 创建子智能体时必须显式指定 `group/` 前缀的 routing group，例如 `group/astra-6.2` 或 `group/sol-6.2`。不得省略 `model` 来继承默认模型，也不得改用非 `group/` 路由；所需路由不可用时，说明情况，不自动降级。
- 按任务复杂度按需派生只读研究、日志取证或独立复核子智能体并行加速；核心架构设计与代码集成由主会话统一核实落地。
- 简单定向查找直接由主会话完成，不为轻量任务额外起子智能体。

## 产品边界与关键路径

- **产品边界**：
  - 40 系 6 倍帧生成由外部 asi 提供，本仓库不含相关代码也不分发 asi。
  - 崩铁已移除 `NgxFeatureCache.asi`，保留普通 NGX 生命周期、NR 历史与真实 GPU 退休同步，禁止重新引入内置 SR 对象池。
- **核心路径**：
  - 文档：`README.md`、`docs/CURRENT-STATE.md`、`docs/F6-HANDOFF.md`、`docs/F6-STATUS.md`、`docs/F6-PERF-HARDENING-20261124.md`。
  - 公共链路：`OptiScaler/hooks/`、`OptiScaler/inputs/`、`OptiScaler/upscalers/`、`OptiScaler/native/`、`OptiScaler/with_dx12/`、`OptiScaler/framegen/`、`OptiScaler/dlssnr/`、`OptiScaler/shaders/dlssnr/`、`OptiScaler/menu/`、`OptiScaler/mods/gimi/`、`OptiScaler/mods/zzmi/`。
- **外部参考**：
  - 原神 FSR Bridge：`https://github.com/AizawaHikaru233/genshin_fsr_brigde`
  - GIMI ReShade DLSS integration：`https://github.com/CXP-2024/GIMI_reshade_dlss_integration`
  - GIMI-Package（原神 GIMI 配置与 MOD 加载流程）：`https://github.com/SilentNightSound/GIMI-Package`
  - ProjectBunny（3Dmigoto 的 DX11／DX12 运行时与模型替换参考）：`https://github.com/StarBobis/ProjectBunny`
