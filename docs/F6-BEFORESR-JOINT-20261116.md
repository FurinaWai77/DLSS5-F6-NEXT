# SR 前滤镜联合验证（2026-11-16）

本线与 FSR 聊天共同推进 Neo → F6 → HoYoShade → SR。F6 沿用已有 DX11-w-DX12 消费实现，本批新增联合测试与使用边界；桥端由 FSR 聊天独占修改、构建和原位部署。没有为测试放宽 unknown transfer，也没有向正式 DLL 增加颜色认证开关。

**隔离的明确 sRGB 输入已能由真核滤镜处理后交给实际 SR。真实原神输入的 transfer 仍 unknown，游戏 SR 前滤镜尚未打通或验收。** 原生 DX11 SR 目前不消费 BeforeSR 声明；本批没有擅自切换用户超分后端。

## 消费端实现与测试

新增 `OptiScaler/inputs/tests/NeoBeforeSrCallerFixture.{h,cpp}`，直接编入冻结的 Neo 生产 `ngx/BeforeSr.cpp`，以 `BeforeSrQueryScope` 包围实际 F6 V1 Evaluate。查询导出属于真正调用 F6 的 DLL，EXE 自带的模拟查询计数必须为零；作用域退出后直接查询必须为 S_FALSE。明确 sRGB 只由隔离夹具构造，不传播为真实游戏结论。

扩展 `F6EvalReceiptHost.cpp` 与 `tools/tests/Test-F6EvalReceipt.ps1`：

- 一项 sRGB 正例：固定 HoYoShade 核心由 F6 自管加载；真实 Probe 滤镜将红通道增加 `32/255`；实际 NVIDIA SR 输出内部区域逐 RGB 检查误差不超过5，要求对应的 effects 执行记录。
- 七项负例：unknown、linear、PQ、来源 view 失配、颜色身份失配、尺寸失配、作用域已结束。分别要求实际准入拒绝原因、无 effects 执行、SR 继续交付当前未滤镜颜色。
- 三次尺寸 `512 → 384 → 512`，每次使用两种当前颜色，检查输出回执身份、输出参数恢复、当前 SR 像素和每个 feature 的正常 Release。显式 vendor Shutdown1 仍是既有独立问题，本批不测试或宣称修复。
- 每个场景只有一份主 `ReShade.ini`，检查用户在该隔离夹具中写入的 technique／preset／搜索路径等选择保持。测试不读写安装目录的用户 INI。
- 宿主6项输入、Neo生产 query 与本地头文件闭包先冻结并记录 SHA，再编译；产品 DLL、vendor runtime 和核心也固定，日志与 PID 属于各自独立宿主。

新增 `F6NeoBeforeSrHost.inl`：实际 Neo DLL 识别受控 Render／FSR Draw，发现已加载的实际 F6，F6 自管加载固定真核。六帧跨 Draw／DrawIndexed、真实 ForHwnd／Present 与上述尺寸往返；输入使用实际 UNORM 来源 view，但 Neo 仍诚实发布 unknown。要求六条 `current-input / producer-transfer-unknown / sdr=false`、无 effects 记录；保留真实输出纹理，对每帧输出排除32像素边缘的完整内部区域逐 RGB 读回，误差不超过5。不能用纯 SR 像素通过冒充滤镜执行。

统一证据根：`build/before-sr-joint-20261116/`。早期编译和旧桥控制日志保留；最终身份、回执、源码保存点见该目录交付清单，不将共享 dirty 树或并行 TAA 提交当作本批独立产品源码。

最终 runner 的 `matrix-control-final/result.json` 为 **9/9**：1项生产查询 sRGB 正例、7项生产查询负例、1项旧固定 Neo 控制。该次生产 `BeforeSr.cpp` SHA256 为 `141DEB082B64386021448F548C4D602C8900CF50C7F328307D94A81FAC0322BA`，与桥最终共享树相同；八项 caller 无需因未变化的 query 重复运行。

随后针对桥实际变更分别以新诊断 DLL、正式 NGX ON DLL重新运行真实 Neo 组合，**两项均 exit0／Pass=true**，回执 `final-diagnostics/result.json`（PID40092）、`final-release-ngx-on/result.json`（PID52300）。每项6帧均有实际 query unknown拒绝、完整内部区域当前色像素通过、EXE替身0与一份主INI及原夹具选择保持。未跑全部公共套件，也未以本批夹具验收 NR／FG、游戏性能或显式 Shutdown1。

| 固定组件 | 字节 | SHA256 |
|---|---:|---|
| F6 最终固定测试副本 | 32,997,888 | `3BE7F60616B45D588C08E63DC7900C17874B7395478F1DDDEF7A9A1F1ABDAD5C` |
| Neo 新诊断 DLL | 1,175,040 | `B330DF14381E6C1CC0C2F3BC62AC7A36AC6442AEA1DDC307E2C5831A54052111` |
| Neo 正式 NGX ON | 756,224 | `655346A33C0C61C724A8204EFD794CD59D1DD66B4214C11520D79CB2A807A736` |
| 真核 ReShade64.dll | 以固定副本为准 | `0CEE63F9C9F13F3AC909C5B4903F4DBB4B719A7AB3B4F13B0DEAF83C814B94F7` |
| NVIDIA SR runtime | 以固定副本为准 | `3975567B8943C53ACCE397F2B72380092F84F162D00B0D2C7D08A1025C563983` |

FSR 的固定根为 `D:/CODE/DLSS5_NEXT-workers/Neo-FSR-Bridge/build-neo-release/before-sr-joint-20261116/`。已读取原始 `deployment-receipt.json`：13:19:05 +08:00 独占打开原目标成功、原位写入 B330诊断 DLL；旧F7FA副本保存为 `.bak-20261116-131905`，FileId及原链接集合保持，INI前后均 `2C74D4D2B2A92911BDD28B2FC11DACB88B9E19E4DB3C9A7E58307889919C1BC4`。本线也核对目标当前磁盘SHA为B330；这是磁盘身份，不是游戏加载内存证明。

桥端回归由FSR执行并提供原始日志：诊断93/93、正式ON87/87、OFF69/69；producer专项422检查及旧DLL负控。F6本线独立执行的是上述联合宿主，不将阅读桥回执写成独立复跑。

## 真实游戏接入阻点

最新核对的原神局为 **2026-11-16 12:19，PID33628**，Hub session `20261116-121912_YuanShen_33628`。实际注入路径仍是：

`D:/CODE/DLSS5_NEXT-workers/Neo-FSR-Bridge/build-neo-release/candidate-before-sr-ao/FSR-neo-AO.dll`

同期 Neo 已有 Draw／FSR 候选，输入1536×960、输出2560×1600；external provider 发现五次失败，没有本局 F6 注入／求值证据。不能再用历史 Present 丢入口或 DLSS 画质解释这次失败，也不能把旧 F6 日志配到这个 PID。

只读数据库核对的**当前**原神 `use_optiscaler=False`，选择为 `local/F6-ASI`，自定义模块含实际 Neo、未含 F6。数据库 mtime 12:34 晚于12:19，故此开关只描述当前状态，不回填为旧局历史事实。Neo external 只加载 `_nvngx.dll` 或发现已加载的 NGX provider；`NgxFeatureDirs` 是模型搜索目录，不能代替 F6 provider。全局 OptiScaler 开启也不能代替该游戏专用开关。

这些设置由用户决定；本批没有改启动器、数据库、profiles、用户INI或控制游戏。早期production-query-2／actual-neo-control-1、2使用62CB0C23…／32,993,792B；并行TAA线随后更新安装。最终matrix-control-final、final-diagnostics和final-release-ngx-on均先复制并固定 `3BE7F60616B45D588C08E63DC7900C17874B7395478F1DDDEF7A9A1F1ABDAD5C`／32,997,888B，再执行各自测试。最终三套固定DLL实际SHA／长度与回执一致。本线没有重编或重部署F6；该源码及部署由并行TAA报告维护，不回填早期测试身份。

## 下一局条件与验收

1. 用户手动为原神启用实际 F6，保持已选择的构建／自备插件；需要 BeforeSR 时选择支持的 DX11-w-DX12 路线与 HoYoShade“超分之前”。不自动更改这些选项。
2. 桥使用 FSR 本轮诊断候选。用户需要手动设置 `Fsr2TraceColorProducers=1` 才启用 producer 采集；正式构建裁掉该采集代码，不能用正式版缺日志判断无 writer。
3. 用户手动重开及操作游戏；先检查同 PID Neo 的 provider 发现与 F6 的初始化／当前 SR 求值，再解析本次 producer shader、分支 CB 和消费关联。
4. 当前捕获只证明同 context 直接 writer 的绑定／字节／消费关联。若 shader 继续采上游或使用 blend／discard，须沿实际指令补输入及覆盖证据；不能先认定 linear 或 sRGB，不能凭 UNORM／sRGB view／非HDR或最终交换链推导。
5. 编码确认并与本帧实际输入闭合后，才允许相应滤镜；若为 linear／PQ，先设计并验证显式颜色处理，再开放。实际游戏滤镜位置、深度／MXAO、画面、NR／FG兼容及性能仍须各自验收。

桥的源码修正、固定 DLL、三构型回归和部署回执由 FSR 报告负责；本批不改其文件。F6 的 TAA 并行线保持原状，不将本报告当作新的 TAA 构建或安装身份。
