# F6 / Neo：原神 DX11 输入前端（可选构建）

不恢复旧 F6 FSR 捕获链。使用 Neo 原有的 draw 识别、同帧输入转换、历史和回执写回；F6 直接提供 NGX Init/Create/Evaluate/Release。F6 的 Before-SR 开启时直接查询当前线程上的 Neo 输入，不按返回地址查 DLL。回执的 `current_output_ordered` 不代表 GPU 已退休。原有外置 V1 入口仍可用。

## 构建和选择

- `pwsh -File build.ps1 -NeoBridgeRoot ../Neo-FSR-Bridge`：构建到 `build/hosted-neo/out/OptiScaler.dll`，与普通 `build.ps1` 分开。需要 Git、MSVC、Windows SDK 的 fxc 和本地 Neo Git 对象 `ee3590a8b3b4f85b794f7d80c9e423090ba34340`。只取固定提交，不编译兄弟工作树的未提交改动。
- 前端来自 [Neo 源码](https://github.com/thx114/genshin_fsr_brigde/tree/ee3590a8b3b4f85b794f7d80c9e423090ba34340/Dx11FsrBridge)，版权及许可见该提交 `Dx11FsrBridge/NOTICE`、`LICENSE` 和 `third_party` 的许可证。合并构建不编译 Neo 原生 FFX/DX12 后端、provider 搜索器、独立 DLL 入口或诊断抓帧工具；不打包 NGX 模型。
- 只在 `YuanShen.exe` / `GenshinImpact.exe` 且 **实际加载的 F6 DLL 旁**有 `F6Neo/Dx11FsrBridge.ini` 时启用。沿用自己的桥配置，须显式设 `[Dx11FsrBridge] Enabled=1`、`Ffx12Backend=ngx`、`NgxProvider=external`。不要照搬别的机器的 `NgxFeatureDirs`；沿用当前有效的模型路径。原候选目录不动。
- **两种前端只选其一**。切到内置模式前，手动取消启动器独立桥，重新启动游戏；不要在运行中迟加载独立桥。内置启动会拒绝已经加载的外置前端，但无法让之后加载的旧版独立插件取消自己的初始化。使用外置模式时不要启用 F6Neo 的 INI。

## 验证与性能边界

`tools/tests/Test-F6EvalReceipt.ps1 -HostedNeo -NeoRoot <checkout> -Artifact <F6 DLL> -DlssRuntime <model> -Cases before-sr-neo-unknown` 在没有外置桥的硬件宿主中运行；`-NeoCpuBench` 增加 Draw/DrawIndexed 的分批 CPU 计时。基准的外置对照使用同一 F6 合并产物，用 `-NeoArtifact <external DLL>` 取代 `-HostedNeo`。测试专门在 F6 加载前预加载外置桥、提供同样的早期工厂配置，检查内置前端未启动、F6 上下文观察确实启用和 Draw/DrawIndexed 仍由被测模块持有；这不是用户的运行配置。每次使用新的输出目录和进程。传输拒绝、MXAO 和尺寸切换用例单独计分；缺失输出不能算作性能改善。

CPU 批次只测拒绝接管的 draw，不是 CPU 全帧或 GPU 时间。游戏 A/B 应固定 F6、模型、画质、NR/FG、滤镜、分辨率和路线；两边使用相同诊断等级。记录 PID/实际加载模块及 SHA256、当帧写回证据。热身后交替运行 A/B，分别看渲染和显示帧的中位数及尾延迟；帧生成的显示帧率不能替代基础渲染帧率。没有匹配实机数据时性能结论为未验证。

## 早期快照（2026-11-26，不用于部署）

- 合并版 `29E489A35C04057CB169EEC03299F6AC3C4CE0F39C5929D62F134B45381D2F94`，正式外置对照 `3D5C648DEAA52FB23AD44579B7BCE6759A004E10CE919AE95EC2A12211931DFD`。用户指定的 `6FAC1F11…` 是诊断构建，不拿它代表正式外置桥的开销。
- 定向 suites：`BeforeSrInput`、`InteropSwapchainPolicy`、`PipelineTiming` 通过。硬件宿主 `build/neo-host-early-082420/result.json`：5 项中 4 项首轮通过。签名 MXAO 首轮在 16 秒截止前没得到连续三个深度响应，未改二进制、断言或时限；独立重跑 `build/neo-host-mxao-repeat-082746/result.json` 通过。外置同项 `build/neo-ext-mxao-082609/result.json` 通过。
- 正式版外/内/内/外交错的四个独立进程，每种方法每进程 15 批、每批 50000 次，均先通过六个当前帧像素检查。合并每侧 30 批后，Draw 中位数 256.690 → 243.699 ns，DrawIndexed 267.438 → 250.238 ns；同覆盖基准未观察到回退。回执为 `build/neo-equal-release-083244/result.json`、`build/neo-equal-hosted-083256/result.json`、`build/neo-equal-hosted-083307/result.json` 和 `build/neo-equal-release-083319/result.json`。未对真实游戏帧率、GPU 时间或 NR/FG 画面作结论。
- 未把该候选部署到 `local/F6-ASI`。测试期间目标先后出现不同 SHA；最后核对为较新的 `76FEDF91…`。不要用此快照回盖其他会话的部署；从最新树重建并核对配套 Mod ASI、加载路径后，再做同场景 A/B。

## 当前交接：9FA22D99（2026-11-26，隔离验证通过，未部署）

冻结的候选在 `build/neo-9FA22D99-validation/correctness/inputs/`。`OptiScaler.dll` 为 Release x64 0.1.29.0，SHA256 `9FA22D99B8040A647FC15ED368F7F5FB1C83FCC2A59AC116827FAC3995FEDA2C`；同次构建的 `F6Mod.asi` 为 `AC8C71520F8C171592CD15727A81DA86745CEA64015F02183A833737E2B3814F`。ASI 仅核对配套产物身份，宿主未加载 ASI 或测试 Mod。模型为 `D00B5B0AB29C3CA101B70C3A5ECB3A01B7EF33766A3383A28A18623083E6123E`，外置对照仍是上述正式版 `3D5C648D…`，不是用户候选目录中的诊断版。

Neo 只在调用 F6 的 Evaluate 期间跳过自家 D3D11 命令观察，仍向下转发命令；不取消 F6 的观察、当前帧写回校验或队列同步。此前 `50404C64…` 在相同口径的接管 CPU 中位数/P95 回退 18.38%/31.15%，失败结果保留于 `build/neo-50404C64-host-v1/perf-gate.json`。不要用该产物覆盖现场。两个候选之间工作树还有并行改动，不能把全部差异只归因于这一行。

三项定向套件通过：`BeforeSrInput`、`InteropSwapchainPolicy`、`PipelineTiming`。最终候选五项硬件宿主用例首轮全过：未知传输、无效引导拒绝、DX11→DX12 MXAO 签名、原生 DX11 MXAO 翻转 Y、非匹配 gamma 拒绝。详见 `build/neo-9FA22D99-validation/correctness/result.json`。这不是四后端的全面游戏验收。

同一 F6 DLL、模型、ReShade 核心、宿主源码与观察配置，八个独立进程按外内内外、内外外内排列。在 `-NeoCpuBench` 下，两侧都显式启用同一深度观察钩子；每进程先核验六个跨尺寸输出，再计量未接管 Draw，每种方法 15 批 × 50000 次。固定 512→1024 的接管帧先热身 8 帧，再计 32 帧；交替输入色、逐帧像素读回，并核对同一特征的连续输出回执。读回不在计时区间。每侧各有 60 批未接管调用与 128 个计时接管帧。

| 指标（越低越好） | 正式外置中位数 → 内置 | 正式外置 P95 → 内置 |
|---|---:|---:|
| 未接管 Draw（ns/次） | 223.72 → 206.10 | 253.97 → 217.86 |
| 未接管 DrawIndexed（ns/次） | 231.86 → 207.29 | 282.79 → 229.84 |
| 接管 Draw 的 CPU 返回（µs） | 356.25 → 327.95 | 536.20 → 482.80 |
| 接管 Draw 的 DX11 队列区间（µs） | 1140.14 → 1110.29 | 1603.74 → 1596.80 |

`tools/tests/Compare-F6NeoBench.ps1 -Receipt <按执行顺序的回执路径数组> -OutputFile <结果路径>` 默认容差 0%。八项均未升高，见 `build/neo-9FA22D99-validation/perf-gate.json`。这是本组样本的描述性门槛，不是统计等效性证明；尤其队列 P95 仅低 0.43%，按基本持平看待。队列区间不是纯 DLSS GPU 核耗时。

未动共享实机、启动器或独立插件。由协调会话核对现场版本后再安排原神 A/B，手动二选一启用前端。固定模型、画质、SR/NR/FG、热身和路线；每局绑定 PID 与实际加载模块 SHA256，分别比较基础渲染/显示帧时间尾部、1% low 和画面。实机验收前保留外置路径。
