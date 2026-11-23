# 独立 SR 前滤镜与 FSR 最终集成交付（2026-11-17）

## 当前交付

2026-11-17 04:33 +08，最终 F6 已通过既有 Deploy-F6.ps1 原位部署到 local/F6-ASI/OptiScaler.dll。SHA256 **59B3AF6F583DAE1E9811A8559A6ECE7D8933A31F5AD0F64C735ECDA0BD62B8E5**，33,208,320 B。FileId 0x000000000000000000020000001b42ff 与四条硬链接保持，原神／崩铁／绝区零缓存路径共享同一文件；没有 .next。16 项即时保护文件的内容、FileId 和链接保持，包含当前 FSR 桥、用户配置、profiles、ASI 与 ReShade core；Fsr2TraceColorProducers=1 保持。没有改变启动器选择、数据库或游戏状态。

FSR 诊断桥继续使用 **6E608FA6169A00FDF3BC07EE140E387FB3D180C22EE486656FE5F4ECEDDD38EF**，1,280,512 B。三构型全量重编、CTest 与多机位归属修改见 [桥集成报告](F6-FSR-INTEGRATION-20261117.md)。本报告的最终桥联合使用新 F6 59B3；较早 5CEA 与探索 7D8A 证据分别保留，不代替最终结果。

## 实现范围

- F6 自有 BeforeSrInput 描述实际当前资源、typed view、尺寸、source provenance 与帧身份；NeoBeforeSrInput 只负责外部桥 ABI 适配。公共 TAA／普通 NGX 路线不依赖 FSR。
- TAA 在已冻结的当前输入上生成描述，经统一 EvaluateWithOutput 传递。普通 NGX 不再仅因缺少可选 receipt 而丢弃滤镜输入。
- DX11-w-DX12 与原生 DX11 使用同一颜色准入和 runtime 管理。浮点 SourceValues 保持原数值，不擅自推导 transfer，也不加入曝光、gamma、clamp 或色调映射；typed scratch 保持对应格式，私有 runtime 必要时以 FP16 bootstrap。
- 原生 DX11 用实际 device/context 执行，完整保护 context state；临时 Color 仅供当前 SR，参数之后恢复。SR 真正读取后在同一 context 插入 EVENT，完成后才退休。DX11 query polling 和释放限制在原执行线程，WrongThread 保持 pending。
- 资源／深度视图创建失败可清理后重试。Color 仅在实际替换时恢复，typed Get 失败时支持 void Get；没有降低 NR 频率／分辨率或关闭 SR／NR／FG。
- UI 以显式 BeforeSrPath 表达后端；原生 DX11 入口已接通。**当前原生 DX11 只支持 F6 加载并管理的 soleRuntime；已有 external／natural runtime 的该路线尚未实现。** Vulkan 原生及 Vulkan-w-DX12 保留编译与接口语义，本轮没有新增 Vulkan BeforeSR 执行能力。

## 最终 DLL 验证

| 验证 | 最终结果 | 证据 |
| --- | --- | --- |
| 实际 TAA→ReShade core→vendor DLSS，原生 DX11 | R11G11B10、FP16、FP32 3/3 | final-float-native/receipt.json |
| 相同链路，DX11-w-DX12 | 同三格式 3/3 | final-float-on12/receipt.json |
| 实际 NGX／Neo／core／DLSS 联合 | 9/9 | final-joint-compiled/result.json |
| 公共定向回归 | 六 suite 通过 | final-common-directed.log |
| Release | exit 0 | release-final-v3.log、release-final-v2.log |

浮点各例使用三种当前颜色，每种连续四帧，共 72 帧评分；源值包含大于 1 的分量，滤镜为 rgb * .25 + (.125,0,0)。核对完整内部区域像素、原始输入全部字节及辅助 history；不得预先 clamp 或凭旧帧通过。R11 不要求输入 UAV。用真实像素和真实效果编译证据等待异步 core，超时即失败。

九项联合覆盖 native、release、managed、caller sRGB／unknown，以及真实 Neo sRGB、gamma reject、unknown、guide reject。真实 Neo 正例跨 512→384→512 三个 render 尺寸，六个评分当前输出；15 帧异步编译 warmup 单列。producer 字节码执行、认证、Neo query、F6 真实滤镜和 vendor SR 构成全链，EXE substitute_queries=0；unknown 和不合格 guide 继续普通 SR／原 draw，未伪造认证。

最终宿主检查并恢复 Color／Depth／MV／Output／Exposure、8 个浮点参数、Reset 与 render subrect；jitter 使用 .25／-.125。公共定向包括 BeforeSrInput 109、TaaPassWarp 9725、TaaSourceOutput 66、BridgeRetirement 17 场景／571、Dx11SharedRead 121，以及 HoYoShadeEffectRequirements。共享回归在此定向运行明确跳过；不声称全公共套件通过。Release 既有转换、弃用、C4744 与 LNK4098 警告保留。

首次 final-joint 为 8/9：冻结的旧测试 inl 在首帧要求效果已编译，而 core 当时刚异步完成 Probe.fx。使用独立 test-support 冻结已有宿主等待逻辑后同一 DLL 9/9；每个新尺寸最多等待 15 秒，仍要求 producer 准入及六个实际当前输出。首次失败与复测都保留；没有修改产品 DLL 来放宽准入。

## 可复现来源

证据根 build/before-sr-independent-20261117/：

- source-final/files/ 以已装 5CEA 的 1897 项源为基线，只合入本轮 31 个 owned 路径；最终 1901 项源、37 个静态库。最终 source manifest SHA256 622AAE0C209EAED0404A0F12B1AE649011A2719FF6A6BA76AF289D20F084E94A，构建及测试后逐字零漂移。
- source-final/merge-report.json 与 deltas-final/ 是最终精确差分。TaaInput 只加本轮描述接线，保留 5CEA 的 source.frame=id／reset=frame.reset；根目录后续连续性／状态隔离 WIP 原样保留。没有部署共享 build/out 的混合内容。
- build-inputs/ 保存 12 项 CL／link／RC tlog、37 库身份与零漂移回执；artifact-final/ 保存最终 DLL 与 identity。
- test-support/manifest.json 单列联合宿主与 SDK header 冻结；异步编译等待属于测试源码，不计入产品 DLL 的编译来源。
- release-final.log 保存首次自动三方合并误带后续连续性依赖的失败；release-final-v2.log 保存补齐静态库前的链接失败。最终修正均只发生在隔离源码，未回退共享源。
- validation.json 为最终验证总回执；deployment-verified.json、target-before/after.json、protected-before/after.json 为实际磁盘身份、硬链接与保护文件证据。

## 实际验收与后续

本轮完成源码、构建、真实宿主像素及磁盘部署。**没有本轮新游戏 PID／进程内加载 SHA，原神、崩铁、绝区零的滤镜画面、持续 SR、NR／FG 组合、延迟与残影仍待用户手动新局。** 不把 CPU 宿主、WARP、编译或磁盘硬链接视为游戏验收。

Rocket 三游戏调查由当前会话的只读子智能体完成，见 [调查报告](F6-ROCKET-THREE-GAME-20261117.md)。已证菜单所有权在外层 interop 最终交付失败后仍残留，导致 native fallback 的 owner-excluded；shader hook 0x10DD 是独立缺口。两项生产修复均未纳入本 DLL，菜单与游戏卡顿不能宣布关闭。绝区零 PID30952 的明确加载与 PID71468 的无同局加载证据必须分别记录。
