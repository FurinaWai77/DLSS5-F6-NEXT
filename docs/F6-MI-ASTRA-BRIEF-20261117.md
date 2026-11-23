# 给 6.2 Astra 的 MI／XXMI 集成执行简报

请先读本简报，再读 [完整研究报告](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/docs/F6-MI-ASTRA-RESEARCH-20261117.md)。本简报是用户要求的研究交接；没有创建新会话，也没有调用 Astra。7 个本会话 Sol high 只读子智能体完成调查，主会话汇总并核对关键本地事实，另经1个只读子智能体独立复核；本次没有生产代码、构建、部署、注入或游戏操作。

## 用户目标与约束

用户希望评估把 MI／XXMI 并入 F6，指定 Rocket 后端 `D:/APPS/Rocket 管理器最新版/backing/Config`，并要求参考 `https://github.com/StarBobis/ProjectBunny`。优先高可维护性，可精简重写；公共 SR／NR／FG、真实资源／queue／fence 不得削弱，保留 Vulkan native 及 Vulkan-w-DX12。游戏由用户手动操作；构建部署遵循当前 AGENTS，原位覆盖既有 DLL并保留硬链接，不改启动器选择、配置、profiles或数据库。

当前工作区 `D:/CODE/DLSS5_NEXT-workers/f6-rewrite`。接手刷新AGENTS、README、CURRENT、HANDOFF和盘面身份；并行工作树大量dirty，不reset／checkout。研究源码快照在 `build/mi-astra-research-20261117/source-snapshot/`，110文件；它固定研究行号，不是某个DLL构建来源证明。交付复查有2处并行源漂移（Config.h的const修订、menu_common.cpp的FG方向显示参数），冻结快照均完整；接手先比较当前源，详见report-validation.json。

## 最关键的现状

| 对象 | 实读事实 | 意味着什么 |
|---|---|---|
| Rocket YS／SR／ZZZ | 同 x64 3,436,032B DLL；SHA `1D5EBA260A0225EE962B8BC2ADB306405B4DD59C140D7773643CC4BD1A5852E8`；版本资源写Rocket custom/no Git metadata | 后端定制版来源未闭合，不得当官方XXMI／PB |
| 三游戏配置 | 独立GIMI8.94／SRMI2.43／ZZMI1.52；Mods根从include_recursive解析 | 不能只加载顶层DLL或搬一个d3dx.ini |
| Rocket私有接口 | 导出RoleAlias_*、GraphicsApi.v1映射线索；无通用init/shutdown导出 | 缺正式头／版本／引用与线程合同，禁止猜ABI调用 |
| 现有Launcher | 有Rocket files-only adapter、官方XXMI入口、特殊SRMI挂起早期路线和ModDirectoryPolicy | 可复用，但目前非通用Rocket Config加载计划；Prepared／Armed不等于MI运行 |
| F6内建GIMI | 真parser／Plan／VM／resources／executor／GPU退休，实际工程接入 | 应复用语义与所有权基础，不要从零重写这些正确部分 |
| 内建覆盖 | 仅原神EXE gate，DX11；固定keys／CustomShader／Regex模板，pure TextureOverride触发也有限制 | 放开两个EXE名不能变成SRMI／ZZMI整包兼容 |
| PB | `187dad57079b09ef73d7fce0726f7df035737fb9`／v1.3.19；DX11+DX12 MI运行库 | Run.exe归SSMT5；没有现成`Initialize(host)` SDK |
| PB退休 | 有真实fence路径，也有CPU snapshot+8 Present回收/fallback | 逐资源改真实queue/fence，不可整体照搬 |
| 当前安装F6 | 实读SHA `580DC4D98D0F424504618C6AB4DD46B3C5856FD88044964E7958A6C8F22B184B`／33,222,144B | TAA并行会话更新；已核其1904源／37库manifest和10路径增量；本次未部署，内存SHA未知 |

## 建议先选路线

1. **近期：Launcher统一外部MI加载，F6明确共存合同。** 同一后端由Rocket、官方XXMI或新独立模式中的唯一owner加载；共用immutable backend／launch plan、依赖和回执。不能悄悄改变现Rocket模式“Rocket创建进程并加载MI”的语义。
2. **若F6托管外部DLL：** 必须有明确首device前加载阶段、target/config/依赖根、native device/context ABI、已有MI检测和进程寿命合同。`LoadLibrary`仅是加载动作，不是图形接入证明。
3. **长期内建：** 重构宿主／trigger／能力编译，参考固定XXMI和PB语义；一个公共执行模型＋各游戏数据adapter。保留现F6的journal／lease／partial-submit／quarantine／真实retirement。

先决定用户所需是“替代loader”“MI共存”还是“完整内建解释器”，以及首批后端hash／API／游戏。三条路线不能靠一个隐式开关混跑。

## 优先审查的具体代码

F6相对根：

- `OptiScaler/mods/gimi/GimiRuntime.cpp:201,2609`：Genshin-only gate；`:2353,2417`：exact components和自动ShaderOverride／Regex触发限制；`:767,837,3802`：真实GPU退休与Present安全阶段。
- `GimiPlan.cpp:1023,1334,1378`：18项FormatText、固定CustomShader与四个原始Key；`GimiPlan.h:10-12`、`GimiIniParams.h:21-26`、`GimiResources.cpp:131,425,447,694`：t120每页4096个float4；每标量有限值域≤512，完整immutable参数页数≤4096，另受preload预算限制；连续TIME／动画参数尚需真实上传owner。
- `GimiDx11Executor.cpp:1847`：全tape预检、reserve后执行、partial-submit consumed规则；`GimiIdentity.h:7`和`GimiDx11Resources.h:18`：lease和alias职责。
- `GimiShaderTools.cpp:936`：当前已有exact Diffuse target6；旧README称没接入，不能据旧文档重做或删除。
- `hooks/MethodHooks.h:7`、`RoutedHook.h:49,79`、`HookOwnership.h:138,307`：真实method／trampoline、TLS重入与reader；其它legacy事务未全部统一。
- `integration/HoYoShadeOwnedRuntime.cpp:201`、`hooks/DxgiFactory_Hooks.cpp:47,1128`、`DxgiFactory_WrappedCalls.cpp:736`：私有交换链进入公共游戏owner的当前缺陷。

Launcher相对 `D:/CODE/HoyoDLSS5`：

- `src/HoYoShadeHub.Extensions/Games/ModDirectoryPolicy.cs:65`：可复用的target/config/Mods纯解析思路；现对象不含完整加载计划。
- `src/HoYoShadeHub/Features/GameLauncher/XxmiInjector.cs:843`：官方布局查3dmloader；`:502`：MANUAL仅1秒交接；`:571`：特殊SRMI；`:887`：Hook路线。
- `RocketLaunchPreparation.cs:19,154`：Rocket所有权／原神无桥插件列表；`RocketArtifacts.cs:44`：退出清理仍原神只撤bridge，存在不对称。
- `GameLauncherPage.StartGame.cs:2243-2244,2253-2257`：MANUAL普通分支启动后才restore旧SKIP的静态时序风险。
- `native/UniversalDxModLoader`：实验树头／实现不闭合，不能当可用MI宿主。

## 拆成可审查任务

1. 固定支持矩阵与上游来源；先取得Rocket私有ABI／源码，取不到则只承诺可证明的兼容范围。
2. 先统一辅助／私有图形对象边界：native／wrapper全部factory入口不得发布游戏主链／queue／interop／FG owner。用真实游戏源＋私有effects＋FG输出宿主覆盖。
3. 抽只读backend descriptor，生成immutable plan；UI／CLI共享，职责与loaded/init/device/frame状态分开。
4. 若内建，先补语义／事务executor回归，再做一般trigger、typed shader/dispatch、keys和动态参数；不能忽略required section骗取整包成功。
5. GIMI、SRMI BatchedPose、ZZMI SlotFix／TTLib／HP compute分别建立core corpus；后端适配单独做。DX12和Vulkan公共接口保留，但未有MI能力不可显示为支持。
6. 用户手动分游戏验收Mod几何／骨骼／LOD／shadow／透明材质、reload、SR前effects、NR／FG和延迟。身份绑定本局PID/starttime、模块／INI hash；离线通过不替代实机。

## 当前其它问题必须保留

PID68516旧局冻结盘面59B，loaded-image SHA未知：BeforeSR私有链导致全局interop被清，TAA帧观察重复闭合、后续SR停止。只是“skip FG创建”不够；本报告未修。

HDR Auto把TAA未知颜色经默认hdr=false当作SDR，NR读raw feature flags；不能只改IsHdr，也不能float=linear。应由统一显式颜色合同驱动SR flags／BeforeSR／NR；TAA会话正在改连续性，避免重叠写。

该局F6已managed加载HoYoShade／游戏EXE根ReShade.ini，无需额外注入第二份。preset指向旧1.4.5.1已缺失文件，0技法与此一致；它不能解释SR断链。用户设置未改。

## 来源与证据

- 完整比较、固定commit/permalink、源码位置、未知列表：[研究报告](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/docs/F6-MI-ASTRA-RESEARCH-20261117.md)。
- 当前身份、三游戏配置hash、110源快照、公开请求成功／失败记录：[证据索引](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/mi-astra-research-20261117/README.md)。
- PB／XXMI／F6均有GPLv3来源，Nektra／DXC等另列许可与对应源码条件；不能因拆DLL或项目名相似跳过依赖归属。此项是实际移植发布工作，不是本轮要求用户额外审批的流程。
