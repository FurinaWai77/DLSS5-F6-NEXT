# F6 MI／XXMI 集成研究报告：交给 6.2 Astra

调查日期：2026-11-17。当前工作区：`D:/CODE/DLSS5_NEXT-workers/f6-rewrite`。本报告由当前主会话创建并管理的 **7 个只读 Sol high 子智能体**分别调查 Rocket、启动器、官方 XXMI、ProjectBunny、F6 内建引擎、公共 Hook 所有权及 GIMI／ReShade／DLSS 参考实现，再由主会话核对关键本地源码、文件身份和配置并汇总，另经1个只读子智能体独立复核。

**当前建议：先把“由谁加载 MI”和“MI 如何参与 F6 图形执行”分成两个决定。近期优先复用启动器的早期加载能力，明确唯一 MI owner；长期若要内建 MI，则保留 F6 已有的语义与 GPU 所有权基础，参考 XXMI／ProjectBunny 重构完整能力边界。当前资料不能支持用一处 `LoadLibrary` 直接完成可靠集成。**

本次产出是研究报告、源码快照和证据索引，没有修改生产代码、构建、部署、加载第三方 DLL、改用户配置或操作游戏。文中“已实现”表示当前源中存在并接线；“可复用”是设计判断；实际兼容和收益仍须独立验证。

快速交接：[Astra 执行简报](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/docs/F6-MI-ASTRA-BRIEF-20261117.md)。研究证据：[证据目录](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/mi-astra-research-20261117/README.md)。

## 1. 需要 Astra 先决定的事项

| 决定 | 已知事实 | 建议落点 |
|---|---|---|
| “并入 F6”的产品含义 | 外部 MI 共存、F6 托管 MI DLL、F6 内建解释器是三种不同实现 | 先选执行所有者，再选加载所有者；不要让一项开关隐式切换三条链 |
| 首批后端身份 | Rocket 当前是定制 DLL；官方 XXMI 和 ProjectBunny 有不同源码与加载合同 | 按内容 SHA／固定 commit 定义支持集合，不能仅按 `d3d11.dll` 或版本号匹配 |
| 首批游戏 | 内建引擎目前仅原神；Rocket 有独立 GIMI／SRMI／ZZMI 核心 | 原神、星铁、绝区零分别建立适配与验收，公共宿主保持一套 |
| 是否替代 Rocket／官方 XXMI | 启动器当前 Rocket 模式明确由 Rocket 拥有进程创建和 MI 注入 | 若新增独立加载模式，单独定义；保持现模式所有权，避免双 loader |
| 对完整 INI 兼容的目标 | 内建 F6 是经过精确能力认证的子集，有多处固定模板 | 完整兼容需通用 trigger、shader／dispatch、动态参数和 input action，不能只放开 EXE gate |
| 是否直接采用 PB DX12 | PB 有真实 DX12 实现，也有 Present 延迟退休 fallback | 以源码参考和分层移植为主；退休必须适配实际 queue／fence |
| 模块生命周期 | F6 pin 自身；XXMI／PB 均无已证成的完整热卸载合同 | 配置／计划 reload 与 DLL unload 分开；首版按明确进程寿命管理 |
| 公共图形边界 | 当前私有 HoYoShade 链已能污染游戏全局状态 | 先明确私有用途不发布游戏 owner；native-hook 与 wrapped-factory 必须同时闭合 |

## 2. 身份、范围与证据等级

### 2.1 当前盘面

主会话在 `2026-11-16T22:01:06Z` 实读以下文件。本轮开始时 CURRENT 顶部仍写 59B；调查期间 TAA 会话已经更新安装 DLL及交接文档，因此**盘面、文档旧身份和旧游戏日志分别保留**。后续已实读 `build/starrail-continuity-20261117/source-final/manifest.json` 与部署回执：580D以59B为底，只加入10项TAA路径，1904源／37静态库；manifest SHA `4589910CCA4139B5C286E7392F8A32837624E1BE0F9CF91EA75E743D99E77D62`。完整位置和回执SHA见 [580D来源核对](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/mi-astra-research-20261117/intake/580d-source-provenance.json)。

| 对象 | 大小 | SHA256 | 证明范围 |
|---|---:|---|---|
| 当前安装 F6 `OptiScaler/local/F6-ASI/OptiScaler.dll` | 33,222,144 B | `580DC4D98D0F424504618C6AB4DD46B3C5856FD88044964E7958A6C8F22B184B` | 调查时磁盘身份；本次未构建部署 |
| HoYoShade 核心 `HoYoShade/ReShade64.dll` | 5,592,064 B | `0CEE63F9C9F13F3AC909C5B4903F4DBB4B719A7AB3B4F13B0DEAF83C814B94F7` | 调查时磁盘身份 |
| Rocket YS／SR／ZZZ MI | 各 3,436,032 B | `1D5EBA260A0225EE962B8BC2ADB306405B4DD59C140D7773643CC4BD1A5852E8` | 三份内容相同；不能推出源码 commit 或成功运行 |
| F6 Git HEAD | — | `e9c1d0efb29e541c12ff3aa3e9ac4907bddf55c5` | 工作树大量 dirty，HEAD 不能代表当前全部代码 |

本轮保存 **110 个本地 F6／启动器源文件，3,766,420 B**，对应 SHA 和原路径见 [source-snapshot-manifest.json](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/mi-astra-research-20261117/intake/source-snapshot-manifest.json)。快照用于固定研究行号，不是安装 DLL 的构建来源证明。

交付复查时，110份冻结快照SHA全部一致；共享工作树中`OptiScaler/Config.h`与`OptiScaler/menu/menu_common.cpp`另有并行变化（分别为`value_for_config`的const修订、FG方向显示增加prepared-raster参数）。本报告按冻结快照定位；接手实现前比较当前源，不覆盖并行改动。详见证据目录`report-validation.json`。

本文 `F6:`、`Launcher:` 后的路径和行号指本轮读取的源；需要防并行漂移时，在证据目录 `source-snapshot/f6/`、`source-snapshot/launcher/` 找相同相对路径。少数未纳入快照的外部或附属文件仍用原路径／固定 commit。

### 2.2 等级

- **本地实读**：文件、配置、PE 元数据、当前源、已有测试回执。
- **固定外源**：子智能体成功读取的固定 commit；主会话另独立取得 PB README。网络访问间歇超时，失败请求也保存，不把请求失败写成源码不存在。
- **设计建议**：本报告提出的职责、接口字段和实施顺序，尚未实现。
- **待验证**：当前游戏加载内存 SHA、真实 Hook 次序、Mod 像素、SR／NR／FG 正确性和性能；本次无游戏运行验证。

## 3. Rocket Config 的真实内容

根：`D:/APPS/Rocket 管理器最新版/backing/Config`。

### 3.1 不是只有一个主 DLL

| 组 | 已核事实 |
|---|---|
| 顶层及 YS／SR／ZZZ `d3d11.dll` | 同 SHA `1D5EBA26…`，PE File／ProductVersion `1.2.2.0`，x64，48 导出 |
| PE 自述 | CompanyName=`Rocket custom source archive`；Comments=`XXMI-Libs with Rocket extensions; no Git metadata` |
| WW／AE `d3d11.dll` | 2,939,904 B，SHA `BA4BA7205F0198838DF373B5E4332931714A38D3965500B43F6F55CFF6B1EAD7`，与前三游戏不同 |
| NE | `dsound.dll`、`cutils.dll`、ASI 等另一条后端，不能强制归入 DX11 MI adapter |
| DX12 | 本次 Config 树没有找到 `d3d12.dll`；不证明这套目录已有原生 DX12 MI |
| 来源 | 安装根未找到与 MI 后端匹配的 C／C++ 工程或 PDB；仅 TexFx 有自己的 Git 元数据 |

当前后端的版本存在多条轴：PE `1.2.2.0`、update.json 包版本、各 Core INI 的 `$version`。不能合成“XXMI 11.3”这类单一版本。

### 3.2 三游戏声明

| 字段 | YS | SR | ZZZ |
|---|---|---|---|
| target | `YuanShen.exe` | `StarRail.exe` | `ZenlessZoneZero.exe` |
| loader／module | `XXMI Launcher.exe`／`d3d11.dll` | 相同 | 相同 |
| require_admin | true | true | true |
| Core include | `GIMI/main.ini` | `SRMI/main.ini` | `ZZMI/main.ini` |
| Core namespace／version | GIMIv8／8.94 | SRMIv1／2.43 | ZZMIv1／1.52 |
| include_recursive | `../../Mods/YS/` | `../../Mods/SR/` | `../../Mods/ZZZ/` |
| 实际 Mods 根 | `backing/Mods/YS` | `backing/Mods/SR` | `backing/Mods/ZZZ` |

证据：YS `d3dx.ini:4,9,14,24,28,49,50`；SR `:4,9,15,25,29,53,54`；ZZZ `:8,13,19,29,33,54,55`。主会话复核配置 hash、行号及 Core 版本，见 [rocket-config-fingerprints.json](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/mi-astra-research-20261117/intake/rocket-config-fingerprints.json)。

当前 INI SHA：

- YS：`72729FF9D8503AE74DE5588EF981A8E6685CD7AECBF323E4273BF3C344029E6C`
- SR：`4FEBB7F4D69F83EA5FD7F511FF90184FE84AFC0F7CC81EEB85BEDDC62696BCFA`
- ZZZ：`60D69136FD4914726B5F86CA630156E903752EB0B5FEB3A3C7DFF4C30D8E3C2F`

`loader=XXMI Launcher.exe` 是配置声明，不能据此断言 Rocket 实际用这个 EXE。顶层 `Config/d3d11.dll` 旁没有 `d3dx.ini` 或 `d3dcompiler_47.dll`，单独加载顶层文件的配置来源仍未证实。模板 `launch` 也不能当实际游戏安装路径。

### 3.3 初始化、依赖、重载

三游戏均有：`load_library_redirect=2`、`skip_early_includes_load=1`、`config_initialization_delay=0`、`settings_auto_save_interval=60`。注释将 include 加载延至首帧，0 表示首帧配置初始化而非所有工作已完成。当前无启用的 `proxy_d3d11` 或 `hook=`，不能据此认为 DLL 不安装其他 Hook。

`d3dx_user.ini` 属于现有持久状态。F10 的 fixes／config reload 与 DLL 更新是不同操作；ZZZ 还启用 `clear_unknown_settings=1`，重载会有持久状态副作用。不得在调查或初始化时隐式触发用户状态清理。

普通 PE 导入：`D3DCOMPILER_47.dll`、`dxgi.dll`、XINPUT9_1_0、SHLWAPI、dbghelp 及 Windows 基础库。无 delay-import 表，但有动态 LoadLibrary／GetProcAddress。三份同目录编译器均为 4,927,168 B，SHA `86110AC1986FF0E4F35E1A797A3EDE99233C4A5BD12EDACC6DD45750E22B4171`。搜索策略必须显式定义，不能把相邻文件视为已证明命中的依赖。

额外文件：YS `Rocket.Features.dll`、`ys.dll`，ZZZ `zz.dll`，顶层 `Fps.dll` 等。相邻文件不是自动必需依赖；`ys.dll` 的 RocketAuthorize、Features 的 IPC 初始化也不等于 MI 公共接口。

### 3.4 私有 ABI 线索与反证

PE 定位绑定 `1D5EBA26…`：

| 事实 | 定位／含义 |
|---|---|
| CBTProc | RVA `0x995F0`，约 17B，只向 `CallNextHookEx` 整理参数并尾跳；不是初始化 API |
| RoleAlias_Configure | RVA `0x14D7E0` |
| RoleAlias_GetFlowStatus | RVA `0x14D970` |
| RoleAlias_GetStatus | RVA `0x14D600` |
| RoleAlias_UsePublishedTable | RVA `0x14D490` |
| Graphics API 字串 | UTF16 `Rocket.XXMI.GraphicsApi.v1`，文件偏移 `0x29ED10`；仅证明存在该名称 |
| 映射调用 | MapViewOfFile 直接调用 RVA `0x97513`；尚无结构、版本、权限和寿命合同 |
| mutex 反证 | 两处 CreateMutexA 前 `r8d=0`，即匿名；不能从导入推断 `Local/Global` 命名排他 |
| InitializeDLL | 内部字串／一次初始化门存在，未导出 |
| 卸载 | 未见通用 Initialize／Shutdown／Unload 导出；FreeLibraryAndExitThread 的存在不证明任意卸载安全 |

**RoleAlias 和 GraphicsApi.v1 目前只能列作候选私有 ABI。缺头文件、调用约定、结构版本、引用与线程合同，不能猜参数调用。** 本地 DLL 不得由 PB commit 或官方 XXMI tag 背书。

### 3.5 Core 配置闭包

只读路径检查：YS 可达 22 个 INI、SR 5 个、ZZZ 17 个，Core include 均存在。不是解释器执行成功证明。

- YS：main → patch／API／KeyBindings／Libraries → HealthBar、Offset、ORFix／API、Region、Tracking、Help、Mouse、TexFx。`TexFx/DISABLED_Includes.ini` 被显式 include；递归排除的 DISABLED 前缀不能删除显式依赖。
- SR：main → patch／help／BatchedPose。BatchedPose 包含 12 组实际 single／multi skinning shader，是通用 compute／resource／dispatch 能力的重要 corpus。
- ZZZ：main → Libraries／patch／help；Libraries 包括 SlotFix、TTLib、HP bar。TTLib 有 late-world／portrait composite，HP bar 有 compute shader，不能把 ZZMI 简化为换 VB／IB。
- 三 Core 的 MyText 示例及 SR／ZZZ 的旧版本通知各有缺失路径，部分是条件资源。不能按路径缺失直接断言启动失败，也不能在迁移时偷偷删 section。
- 子智能体还看到现有 YS Mod 有若干缺失 `.ib` 路径；未执行解释器，不判断画面影响。集成测试须区分后端缺陷与既有素材缺失，不搬动真实 Mods。

## 4. 公开来源和版本界限

| 来源 | 固定身份 | 用途／边界 |
|---|---|---|
| ProjectBunny | `187dad57079b09ef73d7fce0726f7df035737fb9`，main；release v1.3.19 同目标 | DX11／DX12 MI 图形后端；Run.exe 不在此库 |
| XXMI Launcher | `4f5ef31cc237394568119f9feac2d99f44665466` | 包管理、Hook／Direct 加载与 importer 生命周期 |
| XXMI-Libs master／v1.3.1 | `b0bff3fa56ab14487a35f2fc96e126e04aa89441` | 本报告深入引用的引擎代码 |
| XXMI `/releases/latest` | 本次重定向 v1.2.3，`065dc746c21c71ef48bbc93cb6b90b3dcdf766e6` | 与 master/tag 区分；F6 既有静态工具也固定此 commit |
| CXP GIMI/ReShade/DLSS | `cc4697187cb57bacc7c932b7f53f16be24af152a` | 本地干净参考；未确认远端最新 |
| F6 旧 GIMI package 参考 | `83e75c02d809e3fa0482558af6da8f9cf34cc2b5` | 现有 RESOURCE-INTEGRATION 的原语义参考，不等于本机 Rocket Core |

`SpectrumQT/3Dmigoto` 重定向到 XXMI-Libs-Package；本次 `SpectrumQT/XXMI-Package` 返回 404。不要按相似仓库名构造依赖。

### 4.1 官方 XXMI Loader 实际合同

HookLibrary 的路线：`Local\3DMigotoLoader` session-local 命名 mutex → 宿主加载目标 DLL → 查 CBTProc → WH_CBT → 等待目标模块完整路径。mutex 是 Hook loader 的排他，不是所有 MI DLL 路线的统一资格。

Direct Inject 从 v0.7.5 提供，不依赖 HookLibrary 的 mutex／CBTProc 路径；成功主要代表加载线程返回非零。官方 Launcher `verify_direct_injector` 当前为空实现，不能把 Direct 成功提升为图形就绪。

DLL early target 校验读 DLL 旁 d3dx.ini。相同目录或特定路径子串条件可以直接允许；其它情形按 loader basename／target 尾路径匹配。路径实现中的 `wcswcs` 不是规范化组件级目录验证。late check 可另受配置控制。

证据：[InjectorLib](https://github.com/SpectrumQT/XXMI-Libs-Package/blob/b0bff3fa56ab14487a35f2fc96e126e04aa89441/InjectorLib/Injector.cpp#L129)、[Direct](https://github.com/SpectrumQT/XXMI-Libs-Package/blob/b0bff3fa56ab14487a35f2fc96e126e04aa89441/InjectorLib/Injector.cpp#L227)、[early gate](https://github.com/SpectrumQT/XXMI-Libs-Package/blob/b0bff3fa56ab14487a35f2fc96e126e04aa89441/DirectX11/DLLMainHook.cpp#L196)、[Launcher verification](https://github.com/SpectrumQT/XXMI-Launcher/blob/4f5ef31cc237394568119f9feac2d99f44665466/src/xxmi_launcher/core/packages/migoto_package.py#L395)。

公开扩展主要是 INI commandlists、Shader／TextureOverride、namespace ref、资源 metadata 和 `store`。`@` 资源 identity 是指针推导的约 30 位 float，不是内容 hash、跨生命周期 lease 或跨进程句柄。`store` 对 GPU 内容可能阻塞 readback。稳定 v1.2.3 也已有相当部分扩展；不能笼统说这些只在 master。

未找到公开稳定的 native render plugin ABI。系统导出以外主要为 CBTProc；内部 HackerDevice／CommandList 函数不等于可供 F6 链接的稳定 SDK。配置 reload 已实现，DLL 安全热卸载没有证成；DestroyDLL 为空，动态 detach 的其他线程 TLS 清理留有 FIXME。

证据：[resource metadata](https://github.com/SpectrumQT/XXMI-Libs-Package/blob/b0bff3fa56ab14487a35f2fc96e126e04aa89441/docs/ini-language-extensions/resources/resource-metadata.md#L3)、[INI callbacks](https://github.com/SpectrumQT/XXMI-Libs-Package/blob/b0bff3fa56ab14487a35f2fc96e126e04aa89441/docs/ini-language-extensions/command-lists/README.md#L11)、[exports](https://github.com/SpectrumQT/XXMI-Libs-Package/blob/b0bff3fa56ab14487a35f2fc96e126e04aa89441/DirectX11/d3d11Wrapper.def#L109)、[detach](https://github.com/SpectrumQT/XXMI-Libs-Package/blob/b0bff3fa56ab14487a35f2fc96e126e04aa89441/DirectX11/DLLMainHook.cpp#L365)。

## 5. ProjectBunny：可借鉴与必须改造的部分

### 5.1 项目范围与发布

PB 是基于 3Dmigoto／XXMI 的 DX11、DX12 MI 运行库。README 明确 `Run.exe` 由 SSMT5 维护；Release-Package 明确本库不保留其源码、目标或发布副本。它不是完整 loader 产品。

v1.3.19 发布平台记录 ZIP 10,323,561 B，digest `dd726472e32079acbc7f1a8e7fb5cc433aaf1a3a1636d90ece8dc3b6608cd287`；这是 API 记录，本次没有下载 ZIP 重算。Manifest 正文未取得。发布脚本允许 dirty tree，因此 source_commit 仅 HEAD 也不自动证明二进制完全来自干净源码。

发布项包括 d3d11、d3d12、d3dcompiler_47、dxcompiler、dxil、配置和许可证；当前包默认 d3dx.ini 来自 DX12 config，DX11完整示例在 Dependencies。不能对两后端盲用同一配置。此固定提交没有 Git submodule，但包含预编译依赖，并非所有依赖实现源码齐全。

证据：[README](https://github.com/StarBobis/ProjectBunny/blob/187dad57079b09ef73d7fce0726f7df035737fb9/README.zh-CN.md#L7)、[loader boundary](https://github.com/StarBobis/ProjectBunny/blob/187dad57079b09ef73d7fce0726f7df035737fb9/docs/Release-Package.md#L18)、[package manifest](https://github.com/StarBobis/ProjectBunny/blob/187dad57079b09ef73d7fce0726f7df035737fb9/scripts/publish_release.ps1#L201)。

### 5.2 初始化、覆盖范围、配置路径

| 层 | 已核行为 | 对 F6 的含义 |
|---|---|---|
| DX11 early | DllMain 目标校验、D3D11／LoadLibrary／DXGI hooks、TLS | 直接合壳会重复拥有 F6 bootstrap 和 hooks |
| DX11 full init | 首次导出 → init gate → LoadConfig／late gate → 原生或 proxy_d3d11 chain → 包装／资源 | gate 可参考；加载后是否覆盖全部 device 创建仍需验证 |
| DX11 native DLL 未在场 | HookD3D11 有 TODO，不能在 DllMain 内任意 LoadLibrary | 绝对路径载入不自动证明能截获未来全部入口 |
| DX11 chain | proxy_d3d11 启用时强制 load_library_redirect=0 防递归 | 必须保持真实代理 original 链，不能只排 DLL 先后 |
| DX12 role | reject／bootstrap／target；非 target 可返回 TRUE 保留 CBT | DllMapped 不代表 RuntimeInitialized |
| DX12 coverage | System32 原导出＋主 EXE D3D12 创建 IAT redirect；foreign IAT slot 保留 | 未覆盖所有 DLL、动态 GetProcAddress、存量 device 的证明 |
| DX12 worker | DllMain 内初始化 tracker，再建 bootstrap worker，句柄立即关闭 | 需显式取消／退出合同；当前不能据 shutdown 名称承诺热卸载 |
| 配置冲突 | ProcessGate 用 DLL 目录 d3dx.ini；runtime 优先 CWD d3dx.ini | 嵌入时统一绝对 config root／身份，不能更改全进程 CWD 解决 |

关键源码：[DX11 entry](https://github.com/StarBobis/ProjectBunny/blob/187dad57079b09ef73d7fce0726f7df035737fb9/src/DirectX11/DLLMainHook.cpp#L330)、[initialization gate](https://github.com/StarBobis/ProjectBunny/blob/187dad57079b09ef73d7fce0726f7df035737fb9/src/DirectX11/D3D11Wrapper.cpp#L378)、[DX12 proxy](https://github.com/StarBobis/ProjectBunny/blob/187dad57079b09ef73d7fce0726f7df035737fb9/src/DirectX12/Proxy/D3D12Proxy.cpp#L385)、[ProcessGate config](https://github.com/StarBobis/ProjectBunny/blob/187dad57079b09ef73d7fce0726f7df035737fb9/src/DirectX12/Proxy/D3D12ProcessGate.h#L111)、[runtime config](https://github.com/StarBobis/ProjectBunny/blob/187dad57079b09ef73d7fce0726f7df035737fb9/src/DirectX12/Config/DX12ConfigLoader.h#L511)、[worker](https://github.com/StarBobis/ProjectBunny/blob/187dad57079b09ef73d7fce0726f7df035737fb9/src/DirectX12/Resources/DX12RuntimeControl.h#L144)。

### 5.3 语言／执行分层

可参考：有序 Include／namespace、变量与 keys、compiled draw plan、PSO creation input 深拷贝、shader／texture／IA replacement、实际上传与 descriptor ownership、generation reload。

`common` helpers 仍有全局 VariableStore，KeyBinding 直接依赖 DX12Runtime；不能把名字为 common 的文件当成已独立 SDK。DX12 与 DX11 明确不等价：DX12 未覆盖完整 PCRE2 Regex、部分 Pool／Region／动态槽、`@/#/->`、dHash、完整 dump／store／Preset／SO 等能力；原 DX11 Mod 不自动迁移。PB 没有 Vulkan MI 后端。

证据：[common VM](https://github.com/StarBobis/ProjectBunny/blob/187dad57079b09ef73d7fce0726f7df035737fb9/src/common/MigotoCommandVmUtils.hpp#L19)、[common keys](https://github.com/StarBobis/ProjectBunny/blob/187dad57079b09ef73d7fce0726f7df035737fb9/src/common/MigotoKeyBindingUtils.hpp#L1)、[DX12 compatibility](https://github.com/StarBobis/ProjectBunny/blob/187dad57079b09ef73d7fce0726f7df035737fb9/usage/dx12/compatibility.md#L5)。

### 5.4 GPU 退休：不能直接移植的确切位置

PB 一部分 preskin 路径在真实 ExecuteCommandLists 后 Signal 实际 queue fence；上传通道也可让游戏 queue Wait uploadFence。这部分值得参考。

但 generic loaded resources reload 后记录 `retirePresent`，清理条件为 `gActiveLoadedResourceSnapshots==0` 且 Present 差至少 8。另有 `Present-cadence fallback, no fence`，Signal 失败后的空 fence fallback。部分对象随后交 preskin retirement，不能覆盖其余直接 Release 的 buffer／SRV backing。

**必须逐对象改为真实 reader／writer queue 和 fence／EVENT 闭包；不能以 CPU shared snapshot 为零、固定 8 帧或池容量替代 GPU completion。** 这是源码风险，本次未声称在目标游戏复现 UAF。

证据：[loaded-resource retirement](https://github.com/StarBobis/ProjectBunny/blob/187dad57079b09ef73d7fce0726f7df035737fb9/src/DirectX12/ModRuntime/DX12LoadedResources.cpp#L984)、[8-Present constant](https://github.com/StarBobis/ProjectBunny/blob/187dad57079b09ef73d7fce0726f7df035737fb9/src/DirectX12/ModRuntime/DX12ModRuntimeInternal.h#L1135)、[submission/fallback](https://github.com/StarBobis/ProjectBunny/blob/187dad57079b09ef73d7fce0726f7df035737fb9/src/DirectX12/ModRuntime/DX12PreSkinRuntime.cpp#L1712)。

### 5.5 模块卸载与多实例

DX11 detach 仍有其它线程 TLS 清理 FIXME，DestroyDLL 空；DX12 Wrapper::Shutdown 仅日志，bootstrap worker 的 shutdown/join 未闭合。模块内 static singleton 也不能排除不同路径 DLL 副本分别挂 Hook。应明确进程寿命或实现完整注销、线程停止、回调 drain、GPU retirement 后再谈卸载。

证据：[DX11 detach](https://github.com/StarBobis/ProjectBunny/blob/187dad57079b09ef73d7fce0726f7df035737fb9/src/DirectX11/DLLMainHook.cpp#L365)、[DX12 shutdown](https://github.com/StarBobis/ProjectBunny/blob/187dad57079b09ef73d7fce0726f7df035737fb9/src/DirectX12/Presentation/DX12WrapperApi.cpp#L292)。

## 6. 现有启动器：可复用能力和实际缺口

仓库 `D:/CODE/HoyoDLSS5`，产品 README 当前称 F6 Launcher，类／目录仍为 HoYoShadeHub。下列源码快照位于证据目录 `source-snapshot/launcher/`。

| 区域 | 当前实际行为 | 证据 |
|---|---|---|
| Rocket 模式 | files-only；Rocket 独占进程创建和 MI loader；UI／pipeline 提前返回 | RocketLaunchPreparation.cs:19；StartGame.cs:2087；GameLaunchPipeline.cs:84 |
| Rocket prepare | 会改 Opti INI、profile、ReShade、Rocket INI | 同文件:90,154,208；这是既有实现，本调查没有调用 |
| Rocket Mod resolver | 按 selected EXE、唯一 target、include_recursive 找 backend／Mods，携带配置 hash／revision | Extensions/Games/ModDirectoryPolicy.cs:6,65,103,125 |
| resolver 边界 | 目录管理能力，不返回完整 DLL／injector／依赖／readiness plan | 同文件:65-155 |
| XXMI locator | importer 目录、d3d11.dll；多个实例取先枚举；可写 AppConfig 缓存 | XxmiLocator.cs:123,243,276 |
| FindInjector | 固定向上找 Resources/Packages/XXMI/3dmloader.dll | XxmiInjector.cs:843 |
| 普通产品入口 | 主要为官方 Launcher DIRECT／MANUAL；Hook方法存在不等于当前主路线有调用 | XxmiInjector.cs:502,772,887；StartGame.cs:2180 |
| MANUAL Armed | 启动官方 Launcher，等 1 秒即 Armed，无 typed MI ready | XxmiInjector.cs:502 |
| 特殊 SRMI | 匹配条件、AMD64及两个私有导出后，挂起有序加载 system dxgi→SRMI→Opt→Shade | StarRailXxmiLaunchRouting.cs:13；XxmiInjector.cs:571 |
| SSMT | 仅复制 DLL 路径的人工兼容；没找到专用配置／启动／回执 adapter | RocketLaunchPreparation.cs:253 |

相对路径在上述两 Features 目录中；完整路径映射见机器清单。后续实现不应把会写配置的 Prepare 或有副作用的自动 Locator 直接搬入 F6 runtime。

已确认的整合债务：

1. 原神无桥 Rocket fallback 已写插件列表，但 `RocketArtifacts.Release` 对原神仍只撤桥链；存在清理不对称。位置 RocketLaunchPreparation.cs:154、RocketArtifacts.cs:44。
2. 普通 MANUAL 非链分支先启动 XXMI，再恢复以前 SKIP；官方实例可能启动时只读一次配置。位置 StartGame.cs:2243-2244（先Arm）,2253-2257（后RestoreInjectMode）；XxmiInjector.cs:411。静态顺序风险，未复现运行故障。
3. 路径清单去重不识别同内容改名／硬链接／另一个 loader 已加载同功能；单次 PID 集合不绑定全局 owner。
4. WaitForModule／Bridge readiness 部分超时仍继续注入，不能当严格依赖就绪。位置 StartGame.cs:1226,1273；pipeline:864。
5. `Local\3DMigotoLoader` presence 不能区分游戏、后端或 owner；XxmiInjector.cs:609 的普遍 mutex 假设与官方 DLL gate 不一致。
6. 特殊 SRMI 页面路径与 CLI pipeline 的覆盖不完全一致；新增模式须共用同一计划。
7. 当前 prepare success／Armed／LoadLibrary 非零缺少 MI init、device hook、first frame 的独立回执。

### 6.1 UniversalDxModLoader 不能当现成插件系统

`native/UniversalDxModLoader` 当前未接产品，README 仍是星铁空宿主；API 头已改纯 C `UDX_Initialize/GetStatus/Shutdown`，实现却仍用不存在的 `udx::graphics_api`，sample 仍用旧 host_context／api_version。实现只检查 d3d11／d3d12 模块 presence；没有 MI 加载、渲染 Hook 或 API 实现。`__ImageBase` 声明也晚于使用。

本次没有构建，结论是静态接口不闭合，不伪造 compiler 错误。可参考显式 initialize／status 的方向，不能复用为当前可运行宿主。证据：loader.cpp:41,52,73；udx_mod_api.h:37,66；sample_plugin.cpp:5；CMakeLists.txt:8。

## 7. F6 内建 MI：真实能力矩阵

入口：`OptiScaler/mods/gimi/`。工程自 vcxproj:1185 起实际接入，不是只有菜单。

| 能力 | 已有实现 | 当前限制／缺口 | 主要源位置 |
|---|---|---|---|
| 源配置 | 有序 entry、重复命令保留、namespace／源行、sorted include waves／cycle检测 | UTF8 子集，非完整3Dmigoto前处理；独立完整AST尚未形成 | GimiConfig.h:29；cpp:216,240,465,539 |
| Plan／VM | immutable Plan、numeric IDs、postfix float32表达式、journal事务 | eager &&/||；通用函数／内建运算不全 | GimiPlan.h:118,287；cpp:60；GimiCommands.h:188 |
| 触发 | VS PRE→PS PRE→original/skip→VS POST→PS POST | TextureOverride靠真实check触发；纯常见TextureOverride包不能自然独立触发；Load要求有效ShaderOverride／Regex命令入口 | GimiRuntime.cpp:2140,2353,2417 |
| Override | hash／部分descriptor match／filter／priority／resize | 同hash多ShaderOverride actual link拒绝，不能把overrule元数据当已合并 | GimiPlan.cpp:473；GimiDrawCache.cpp:122 |
| Regex | PCRE2、真实字节码、assemble／reflection、实际CreateShader | typed VS、输出调制、exact Outline／Diffuse等窄合同；不是任意patch | GimiShaderTools.cpp:705,925,936 |
| Resources | Buffer／DDS Texture2D、alias、部分inline／structured、typed leases | 非通用PNG/WIC、数组／cube／volume／typeless等；某些可写buffer仅formatter窄形状 | GimiPlan.cpp:320；GimiResources.cpp:590 |
| CustomShader | 原始Mouse／Text／Debug、有限raster、FormatText真实compute | 名称／精确源码与18键序列特化；没有一般shader pipeline／dispatch语言 | GimiPlan.cpp:1023,1334 |
| Keys | 原始GIMIv8四项固定KeyCycle | 非一般Mod key／hold／toggle／preset | GimiPlan.cpp:1378 |
| Draw | Draw／Indexed／IndexedInstanced、auto／from_caller、skip | 无通用deferred／indirect／dispatch replay；必要opaque写入会撤资格 | GimiPlan.cpp:906；GimiDx11Executor.cpp:1847 |
| 动态参数 | t120，真实绑定；每页4096个float4 | 每标量证明值域≤512，完整immutable参数页数≤4096，另受preload预算限制；一般连续TIME／动画参数／动态持久值仍无通用上传owner | GimiPlan.h:10-12；GimiIniParams.h:21-26；GimiResources.cpp:131,425,447,694；GimiRuntime.cpp:3176 |
| UserState | sidecar、transaction append、检测外改／保留namespace | 固定Genshin身份，原user_config仅首次只读导入 | GimiUserState.cpp:144,217,280 |
| Reload | 显式Configure revision、安全Present加载、旧GPU保留 | 无通用watcher／hunting／dump／export服务 | GimiRuntime.cpp:2606,3802 |
| 游戏／后端 | 默认关闭；仅YuanShen／GenshinImpact，DX11资源执行器 | 无SRMI／ZZMI admission和独立state；无原生DX12／Vulkan MI实现 | GimiRuntime.cpp:201,2609；Config.h:1181；menu_common.cpp:3252 |

### 7.1 应保留的核心

- ordered config/source provenance、namespace canonicalization、不可变 Plan、numeric command IDs。
- expression／journal VM、prepare／rollback／accept、完整 required closure 校验。
- Unknown／Null／Known、创建hash与内容generation分离、资源／view／subresource lease。
- reserve 后才 GPU side effects；部分提交后 `consumed=true`，不再执行 original fallback。
- typed owner packet、真实 source context fence、失效／失败 quarantine、重载仍退休旧资源。

GimiRuntime 有16 flight slots、8 retired sessions；容量满拒绝新替换，不丢 owner。只有原 serial Present thread 可向保留的原 context 发 Signal；各真实 Present 可轮询该 Session 自有 fence，completed value 达标才释放 packet。设备移除／Signal失败不能因开关关闭而释放。MI fence 不得代替 DX12 SR／NR／FG queue 的退休证明。主要源：GimiRuntime.cpp:521,761,767,837,3802；GimiDx11Resources.h:18；GimiDx11Executor.cpp:1847。

### 7.2 应优先重构的职责

约4200行 GimiRuntime 同时管理 Capture、宿主、加载、计划、执行、参数、状态和退休；约1700行 GimiPlan 包含多组固定模板。建议按现有 ownership 拆职责，而非每游戏复制：配置／语言、HostAdapter、TriggerScheduler、PlanSession、ResourceProvider、DX11Executor、SubmissionRetirement、UserState。

先重写一般触发与typed能力模型，再用真实core corpus补CustomShader／dispatch／keys／动态参数。保留精确模板作为adapter／回归例；通用能力替代后再删对应glue。不能按旧README删除已被调用的target6 helper。

### 7.3 文档漂移与既有测试

README:249仍笼统说instanced／auto／CustomShader／copy不支持，当前有bounded实现。README:269,316称target6／Diffuse缺失，而 ShaderTools:936-987 已实际assemble target6、CreatePixelShader并设置diffuseResources。RESOURCE-INTEGRATION 还留阶段性“not integrated or built”。**这些旧段落不能成为重做或删除已有代码的依据。**

当前可确认现行模块专用驱动仅 routing／present 两组；历史回执：

- `build/genshin-reshade-20261114/gimi-routing-final2.log`：93 production routing/content checks＋100000 concurrent publications。
- 同目录 `gimi-present-final2.log`：真实 WARP owner／selected source／nested shader ingress PASS。
- `build/taa-gimi-present-tests.log`：同类 source／shader ingress PASS。

本次未重跑。未找到覆盖parser／VM／动态参数／资源alias／partial-submit／retirement的完整现行语义runner，Run-CommonCoreTests没有独立Gimi语义suite。外部GIMI“似乎正常”的旧反馈也不能证明F6内建解释器完整运行Mod。

## 8. 公共 Hook、对象与呈现所有权

### 8.1 当前链路

```mermaid
flowchart TD
  Launcher[Launcher或外部Loader] --> Boot[F6 bootstrap / ModuleLease]
  Boot --> Hooks[公共D3D11 / DXGI / D3D12 / Vulkan hooks]
  Hooks --> Dispatch[实际对象method router]
  Dispatch --> MI[MI修改与真实写入观测]
  MI --> Input[当前TAA或NGX输入]
  Input --> Effects[公共BeforeSR滤镜]
  Effects --> SR[SR及源输出NR]
  SR --> Transport[跨API运输与真实queue/fence]
  Transport --> FG[FG源输入]
  FG --> Output[物理输出与overlay]
  Private[私有effects或probe对象] -. 不可发布游戏owner .-> Hooks
```

图中 MI 修改与观测的统一边界是候选设计；当前外部 MI 不会自动提供完整 ActualWriteSet。

### 8.2 现有可复用基础

| 层 | 当前实现 | 接入要求 |
|---|---|---|
| 模块寿命 | ModuleLifetime pin；未实现完整hot unload | 保留callback／thread／module lease直到真实退出 |
| LoadLibrary观察 | TLS请求去重、初始化完成后扫描、target pin、pending重试 | 不用整线程大skip吞掉第三方真实依赖 |
| MethodHooks | 每真实实现独立trampoline，默认8槽；reader阻detach | native与proxy vtable分别记录；容量不足显式失败 |
| RoutedHook | 每domain TLS仅外层policy，内层走各自original | 不用首设备original覆盖所有对象；保留代理链 |
| Detours | Own::Batch publication mutex；其它legacy installer仍有独立事务 | 新MI接入前明确共同transaction仲裁，0x10DD不单独归因外部MI |
| DXGI | native detour与wrapped-factory两路 | 共同用途分类和状态发布策略；不能单边修复 |
| Render观察 | TAA／DrawObservation／GIMI共用Draw及创建／Map／Copy／Execute hooks | MI consumed／replayed／实际写集／opaque阶段显式传递 |
| Source与Physical输出 | feature clocks由源负责；FG输出只物理Present／overlay | MI Present PRE/POST仅每真实源帧一次 |

源：ModuleLifetime.h:25；dllmain.cpp:1678,1728,2136；AsiPluginStartup.cpp:134；LibraryLoadRequest.h:15；LibraryObservation.h:74；hooks/MethodHooks.h:7；RoutedHook.h:49,79；HookOwnership.h:138,307；Dxgi_Hooks.cpp:139；wrapped_swapchain.cpp:527,648；GenericDepth_Dx11.cpp:463,551,741。

### 8.3 当前必须保留的 BeforeSR 故障

星铁旧局 PID68516，05:26:29开启BeforeSR后，私有FP16／hidden HWND交换链进入公共DXGI，触发WithDx12::SetD3D12Objects、普通wrapper和全局主链状态发布；随后interop分支改变、TAA契约反复失效、无后续Evaluate。

源闭包：OwnedRuntime.cpp:201直接CreateSwapChainForHwnd；DxgiFactory_Hooks.cpp:47,1128和WrappedCalls.cpp:736普通链路径置全局None、改current*。menu_overlay_dx.cpp:1538依据None再触发GenericDepth OnPresent，源interop自身已有OnPresent。这里指**同一源帧观察窗口被重复关闭**，不是已证实D3D12 command list被重复Close的异常。

修复候选是可嵌套TLS的私有／辅助创建域，并让两套factory所有入口真实透传、不做游戏owner／FG／全局queue发布。仅ScopedSkipFGSCCreation不足，因为skip之后仍有状态更新。typed owned runtime保留自己的资源、提交与退休职责。此项本轮未实施。

冻结证据：[当局 intake](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/before-sr-hdr-feedback-20261117/intake/manifest.json)。原session目录后来消失，冻结完整F6日志仍在，SHA `B56264DE6E326E74137CE9D009374865E73F270F2E95B162EAF4E0A4713CC64A`。旧局盘面59B、loaded-image SHA未知，不能套用当前580D。

### 8.4 后端能力与公共边界

- DX11：实际 immediate context、真实pipeline保存恢复；MI的几何／shader修改必须进入相同观测链。
- DX11-w-DX12：MI作用在游戏DX11源；F6运输／SR／NR／FG各有真实queue/fence，私有DX12链不能接管游戏源。
- DX12：录制与提交权限分开；外借list不得由MI擅自Reset／Close／Execute／Signal。
- Vulkan native及Vulkan-w-DX12：保持F6完整功能、编译和语义闭合；现有DX11 MI／PB不能冒充Vulkan MI支持。
- 一般COM identity只代表对象关系，不代表当前内容、最后写者或GPU完成；INI hash／指针float更不能授予resource lease。

候选公共职责名：GraphicsObjectOwner、HookCoordinator、RenderOperation、RecordingAuthority、SourceFrame／PresentationOutput、GpuRetirement、ModuleLease。这些是设计建议，不是当前已有完整API名称；实现时优先扩展现有owner／router，避免无消费方的抽象层。

## 9. CXP 参考：可复用的经验与不可复制的局部方案

固定 `cc469718…` 的方案保留完整GIMI解释器，顺序 GIMI preload→passive ReShade→FSRBridge→OptiScaler；并非单纯DLL换顺序就兼容任意MI。

它修改GIMI，提供私有原生context IID `91ACFD68-5A6F-45EA-B8D0-71ACC32151B7`和device IID `DB17DC9A-5A5A-4AC7-A4CE-EF41F7C51D5C`，返回AddRef的原生trampoline／device，避开NGX内调用再入MI。F6当前源没有这两个ABI；本地Rocket DLL是否支持也未知。

它让GIMI拥有最终Present并host ReShade，还修改ReShade事件转发。这解决的是其定制最终呈现链，不是公共SR前effects入口。Mode2 NR→SR也不等于所有ReShade滤镜在SR前。当前用户要求下不得据此修改ReShade core。

它的深度／MV／jitter来自外部原神FSR桥，不是MI自动提供。typed/untyped NGX参数恢复和同list排序可参考；FP16 carrier不是颜色空间认证。

其原始pre-NR patch用`framesLeft=32`退休，注释承认无真实queue fence；不能搬进F6。必须保留真实提交后Signal／reader retirement。

证据：[原生context](https://github.com/CXP-2024/GIMI_reshade_dlss_integration/blob/cc4697187cb57bacc7c932b7f53f16be24af152a/src/patches/3Dmigoto-GIMI-hosted-reshade.patch#L22)、[native device](https://github.com/CXP-2024/GIMI_reshade_dlss_integration/blob/cc4697187cb57bacc7c932b7f53f16be24af152a/src/patches/3Dmigoto-GIMI-native-device-interop.delta.patch#L25)、[不采用的退休](https://github.com/CXP-2024/GIMI_reshade_dlss_integration/blob/cc4697187cb57bacc7c932b7f53f16be24af152a/src/patches/OptiScaler-DLSSOn12-GIMI-pre-NR.patch#L487)。

## 10. 三条实施路线的比较

| 路线 | 可复用部分 | 核心成本 | 建议 |
|---|---|---|---|
| A 启动器统一加载外部MI，F6共存 | 已有外部loader、完整MI解释器、ModDirectoryPolicy、早期加载 | 版本/路径/依赖/唯一owner/加载回执；native interop ABI和共同hook边界 | 近期优先做一条确定配置闭环；把“能启动”和“F6图形共存正确”分验收 |
| B F6托管外部MI DLL | F6现有加载观察与模块lease，MI仍执行全语义 | F6必须足够早；target/config gate、device历史、全局hook、依赖、不可卸载 | 只有获得受支持后端明确合同后实现为独立模式；不做运行中任意插件loader |
| C F6内建MI／移植PB语义 | F6现有IR／VM／resource／retirement；XXMI成熟语言；PB分层和DX12参考 | 通用trigger、shader/dispatch、keys、动态参数、三游戏core、多后端、许可与长期上游同步 | 长期可维护目标；应明确重写范围和首批corpus，不以固定模板逐包堆叠 |

A 与 C 可以共享描述／owner／回执，但同一游戏当局必须只有一方执行同一MI替换职责；F6内置MI启用与外部MI存在应有明确冲突状态，不能静默双跑。

### 10.1 建议的 immutable backend／launch plan

字段只是设计草案，尚未实现：

- plan版本／ID／配置快照SHA；后端种类与内容身份；支持API和capabilities。
- 目标EXE绝对路径／basename，进程绑定PID＋starttime；进程创建owner、MI owner、graphics owner。
- main DLL、injector（如需）、INI、依赖根、资源根、Mods根、持久状态根；禁止依赖全局CWD。
- 加载phase、先决条件、选定顺序、超时语义；不以固定sleep替代ready。
- 模块文件身份／SHA／实际载入路径；natural proxy、Rocket列表、XXMI Extra Libraries、Bridge链、ASI各角色去重。
- 配置准备、loader armed、module mapped、initialized、device intercepted、config published、frame observed、mod hit的独立结果。
- reload generation、出错阶段、停止新准入、已提交GPU退休状态；只撤回自己实际拥有的工件。

### 10.2 若选择内建MI，建议实例化边界

ModSession持有host/config/backend identity与generation；语言与compiled plan独立于图形壳；backend executor只执行获准typed操作。使用现有公共创建／draw／bind／Present router，外部替换或内部执行的实际EffectiveBindings／Consumed／WriteSet进入同一观察链。内部SR／NR／FG／effects draw通过明确operation domain排除，不能被MI递归替换或用于游戏输入认证。

动态参数上传必须设计真实reader lifetime；不得用无限扩大immutable页数或资源池解决一般TIME／动画变量。重载只发布新generation，旧GPU引用继续由原queue/fence退休。

## 11. 验证顺序与可交付条件

### 11.1 调查之后先做什么

1. 选择首批路线／后端hash／API／游戏；为该组合写完整支持矩阵。
2. 收敛对象用途与内部创建边界，先覆盖当前HoYoShade私有链污染；native／wrapper两路同测。
3. 提取只读backend descriptor，统一UI／CLI计划；保留现Rocket模式所有权。
4. 若内建，先建立语义／事务executor回归，再替换固定trigger／CustomShader／keys；完整required声明不得静默忽略。
5. 使用受控宿主证明真实DLL初始化、first device覆盖、Mod替换和F6一起执行；最后由用户手动游戏验收。

### 11.2 最小有效回归矩阵

| 维度 | 必须区分的场景 | 通过条件 |
|---|---|---|
| 加载时机 | 首device前／后、natural proxy、绝对路径、已有foreign hook | 明确支持／拒绝和阶段回执；不补造漏掉的创建历史 |
| 身份 | 同内容改名／硬链接、两loader、多个MI副本 | 唯一角色owner，冲突可诊断；不静默双执行 |
| 配置 | DLL根与CWD各有INI、相对资源、显式DISABLED include、失配target | 同一显式config身份；source/line可追溯；不更改全局CWD |
| 语言 | namespace／include顺序、重复override、分支、keys、动态参数、CustomShader | 与固定上游／选定corpus语义一致；不靠删section通过 |
| 绘制 | 普通／indexed／instanced、skip／多draw、partial-submit、opaque/deferred | 实际original／replacement exactly once；失败不重放已消费draw |
| 资源 | buffer／DDS／SRV/RTV alias、CPU/GPU copy、skin/UAV／SO | identity／view／content generation和读写权限一致 |
| 呈现 | 多device、多swapchain、私有effects／probe、FG物理输出、Present1 | 游戏主owner不漂移；每源帧MI／TAA时钟仅一次 |
| 生命周期 | disable／reload／resize／device removed、Signal失败、queue间reader | 真实queue/fence／EVENT退休；无法证明则quarantine |
| F6图形 | 原神Neo、星铁/绝TAA；SR前滤镜、NR、FG各组合 | 当前帧资源与颜色合同正确；未选滤镜时SR继续；不靠FSR替代TAA |
| 后端 | DX11／DX11-w-DX12；公共DX12／Vulkan／Vulkan-w-DX12 | 已实现能力单独报告；其它后端保留编译与语义，不假报MI支持 |
| 实机 | 每游戏固定场景、骨骼／LOD／阴影／透明材质／keys／reload | 手动启动；当局PID／身份／实际Mod像素及性能分别验收 |

性能采样应分首次init／首次shader compile／steady state／reload，记录MI CPU、实际GPU、SR／NR／FG、Present与排队。不能用UI数值或API返回时间代替实际GPU分区。

## 12. 与当前HDR／SR前滤镜问题的交接

MI整合不会自动修好以下问题：

- 星铁TAA通用识别只认证运动／坐标，颜色仍未知，却由profile默认hdr=false变为合成NGX的SDR声明；NR Auto消费raw feature flags，不能只改IFeature::IsHdr。应明确Unknown颜色合同，由同一来源派生SR flags／BeforeSR／NR。格式26、FP16和SourceValues都不证明linear。
- 用户切线性HDR可恢复列车色块，是当局反馈和日志对应；尚未证明完整输入transfer或GPU色块因果。保留TAA会话后续修改，避免两边重复写TaaInput。
- BeforeSR当前私有链污染见8.3；原生DX11管理核心已有受控宿主验证，但external／natural路线并未因此接通。
- PID68516 F6已managed加载HoYoShade核心和游戏EXE根ReShade.ini，无需额外注入第二份ReShade。该局preset指向旧1.4.5.1目录的文件已缺失，与0 techniques一致；坏preset本身不能解释SR停止。调查未改用户INI。Home是配置快捷键，没有实机overlay验收。
- FSR性能按独立审计核对；其新68516 NR GPU统计来自BeforeSR启用前，不能归因MI或effects。不要复用旧原神PID统计证明新版性能。

## 13. 许可与上游维护记录

F6根LICENSE为GPLv3文本。XXMI Launcher、XXMI库和PB根也为GPLv3；实际复制／修改时仍须保留各文件notice、来源commit、修改记录和对应源码／构建条件。不能仅以“均GPL”跳过实际依赖和发行资产核对。

PB的Nektra头明确商业授权／GPL3双路线，CMake引入预编译lib；本次未在该库取得其完整实现来源。DXC有独立notice。游戏shader／Mod素材权属与引擎代码分开。Rocket当前定制二进制无可核源码commit，不能由PB或官方库许可证替其源码来源作证明。

来源：[PB LICENSE](https://github.com/StarBobis/ProjectBunny/blob/187dad57079b09ef73d7fce0726f7df035737fb9/LICENSE.txt#L197)、[Nektra](https://github.com/StarBobis/ProjectBunny/blob/187dad57079b09ef73d7fce0726f7df035737fb9/3rdparty/Nektra/NktHookLib.h#L9)、[FindNektra](https://github.com/StarBobis/ProjectBunny/blob/187dad57079b09ef73d7fce0726f7df035737fb9/cmake/FindNektra.cmake#L8)、[DXC](https://github.com/StarBobis/ProjectBunny/blob/187dad57079b09ef73d7fce0726f7df035737fb9/third_party/dxc/LICENSE.TXT#L1)、[XXMI copying](https://github.com/SpectrumQT/XXMI-Libs-Package/blob/b0bff3fa56ab14487a35f2fc96e126e04aa89441/COPYING.txt#L1)。

上游同步ledger至少包含：原仓库／固定commit／文件、采用的语义、F6适配改动、排除部分和理由、许可、测试corpus、已构建／已部署／游戏验收四项状态。不得直接整枝导入新的DllMain／全局hooks／Present fallback。

## 14. 尚缺的信息

1. `1D5EBA26…`对应的完整Rocket定制源码和构建入口；RoleAlias／GraphicsApi.v1的正式头与协议。
2. Rocket真实进程内MI与插件列表加载时序、失败／reload状态机；本次只有本地静态文件与启动器适配源码。
3. SSMT5 Run.exe当前实现与其准确加载协议；PB仅明确其归属，不代表本次已审计该loader。
4. 当前580D已核TAA冻结source manifest与部署回执；当局loaded-image身份、新TAA改动的游戏效果和性能仍缺。完整重建／全1904源复算没有在本次MI研究中重复执行。
5. 完整三游戏corpus的语言／core／skin／effects需求和现有用户Mod素材完整性。
6. F6与选定MI版本真实device/context代理链、首创建覆盖和Hook事务共存。
7. 新公共native ABI的必要范围、capability／thread／lease／reload规则；当前无现成稳定SDK可直接套用。
8. 本机重新构建PB／官方XXMI的结果、其测试与F6组合离线宿主、全部实机兼容／成本。

本报告足够用于选择架构并拆分可审查任务；以上未知不能用文件存在、菜单选项、上游README或某个旧PASS补齐。
