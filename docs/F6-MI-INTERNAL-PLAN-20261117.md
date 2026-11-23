# F6 内建 MI 实施计划

日期：2026-11-17（Asia/Shanghai）。状态：路线已确认，S0／S1 首批实现及定向验证已完成；完整阶段门槛仍未全部满足。进展见 [S0／S1 实施记录](F6-MI-S0-S1-20261117.md)。

目标是在 F6 内完成模型、贴图及其配套 Mod 命令的执行，由 F6 统一管理图形入口、资源、观察顺序和 GPU 生命周期。当前计划选择：**以固定 XXMI 公开实现作为行为基准，重构 F6 现有 GIMI 为单一内建 MI 引擎，按功能移植必要语义；ProjectBunny 用于选定算法和后续 DX12 设计参考。**

原设计轮只新增本计划文件，未修改生产代码，未构建、部署或操作游戏。该轮五个 Sol high 只读子智能体分别补查了现有引擎、XXMI、PB、公共观察与退休、三游戏依赖和加载时机；主会话核对了关键本地调用顺序。后续已实施范围以实施记录为准，其余接口和新模块仍是建议。

## 1. 路线与交付范围

### 1.1 最终形态

F6 接受明确的游戏、Core、Mod 目录和状态目录，解析原有 INI 与 shader 资源，将其编译为 F6 的程序，再通过已有真实设备和上下文执行。加载、重载和错误显示并入 F6；游戏 adapter 只表达包布局、版本、宿主配置映射与已核实的游戏差异。

同一进程内保持一个活动 MI 执行 owner。每个游戏不再复制解释器、资源管理器或 hook 链。迁移过程允许原 GIMI API 暂作转发入口，每完成一个切片就替换对应实现，最终删除被通用能力取代的模板和分支。

首批目标为三游戏的 **DX11 源设备**，同时覆盖 F6 原生 DX11 与 DX11-w-DX12 的后续图像处理。运行结果按具体 Core 版本和 Mod 能力闭包报告，不承诺任意现有 Mod 全兼容。原生 DX12、Vulkan、Vulkan-w-DX12 的既有 F6 功能必须保持；对应 MI 执行器属于后续独立交付。

### 1.2 加载链可以怎样收敛

| 环节 | 目标职责 |
|---|---|
| 游戏启动与 F6 早期进入进程 | 保留一个已验证能覆盖源设备和资源创建的入口；入口本身不执行 MI 语言 |
| 外部 GIMI／SRMI／ZZMI 图形 DLL | 已通过内建路线验收的组合由 F6 接管其 Mod 执行职责 |
| Core 与用户 Mod 文件 | 继续作为数据输入，保持来源、namespace 和资源路径语义 |
| 原神外部 FSR bridge | 继续负责 FSR 到 NGX／DLSS 输入接入；MI 不替代这个职责 |
| HoYoShade／ReShade | 继续使用既有受管理入口和执行阶段；MI 场景修改先于图像重建，滤镜仍遵守自身颜色与时机合同 |
| 启动器 | 负责启动及传递明确选择；不再需要协调第二套 MI 图形代理的执行所有权 |

这里的收敛依赖 F6 足够早进入进程。单独把外部 MI DLL 的 `LoadLibrary` 移到 F6 中，无法解决其第二套 wrapper、全局状态和资源退休问题，故不作为本路线的中间架构。

### 1.3 方案比较

| 路线 | 当前源码依据 | 判断 |
|---|---|---|
| F6 托管外部 MI DLL | 公开源码未提供已闭合的稳定宿主 ABI；首设备覆盖及双 hook owner 仍需解决 | 不能完成统一控制流的目标 |
| 整体合入 XXMI 或 PB wrapper | 命令对象、全局表、设备包装、Present、资源跟踪和退休互相依赖 | 会长期维护重叠的图形所有权 |
| 抽出上游 compiler，再接 F6 host | 前端构造运行命令并绑定全局／wrapper 对象；抽取实际需要拆解 compiler 和 runtime | 适合提取局部算法，不是可直接链接的前端 |
| F6 单一 IR／VM，按公开实现移植语义 | 现有有序配置、程序、journal、lease 和真实 fence 可用；限制集中在固定模板和执行模型 | **采用**；增加的兼容工作可逐项验证，所有权保持单一 |

以 XXMI `065dc746c21c71ef48bbc93cb6b90b3dcdf766e6` 为初始公开行为基准。`b0bff3fa56ab14487a35f2fc96e126e04aa89441` 的差异按具体功能单列；被选中 Core 确实需要的扩展纳入同一引擎。这里使用固定版本，不宣称它们是当前远端最新版本。

Rocket 定制 DLL 的源码与正式 ABI 仍不完整。内建路线可独立推进公开语义；发现 Core 依赖未公开扩展时，要定位到命令和来源，明确该组合尚不支持。无需为了猜测 RoleAlias／GraphicsApi ABI 阻塞整个公开能力实现，也不能据公开语义声称已等价复刻 Rocket。

## 2. 当前基础与需要替换的部分

现有 GIMI 是有生产调用链的原神 DX11 受限实现，不能整体视为死代码。它也没有形成完整的通用 MI 引擎：当前游戏准入、触发、CustomShader、keys、参数上传和资源形态都有明确限制。

| 现有模块 | 处理方式 | 设计边界 |
|---|---|---|
| `GimiConfig` | 保留有序来源模型并拆出宿主映射 | include、namespace、重复命令、逐行诊断保留；原 `d3dx.ini` 设置映射归 package／host 层 |
| `GimiPlan.cpp` | 重构编译器 | 分离解析、符号、类型／效果检查和 IR 生成，逐步删除精确名称／源码模板准入 |
| `GimiPlan.h` | 重构公共表示 | 保留 immutable program、numeric ID、source map；用通用 stage、binding、query、copy、raster、dispatch 表达操作 |
| `GimiExpression` 与表达式解析 | 保留正确算术并补行为 | 解析器独立；数值、优先级、求值顺序按固定上游核对，不能按 C++ 习惯擅改 |
| `GimiCommands` | 保留 journal，重构执行模型 | VM 当前位于 `CommandState::Storage::Execute`；支持按效果边界继续求值，保留已执行前缀 |
| `GimiIniParams` | 替换通用参数上传策略 | 保留被选 Core 的参数 ABI；连续参数通过有真实 reader 寿命的版本上传，不再穷举全部可能页 |
| `GimiResources`／DX11 resource | 分开文件、逻辑资源与 GPU owner | 保留 DDS／格式与预算工具，补 typed usage、可写资源、pool 和 region |
| `GimiIdentity`／DrawCache | 保留身份核心并扩展 | Unknown／Null／Known、对象与内容代次分离、view／范围权限继续保留 |
| ShaderSource／ShaderTools／DXBC | 保留工具链，扩展通用 shader 能力 | PCRE2、字节码来源、assemble／reflection 继续使用；已有 Outline／Diffuse 成为回归样例 |
| `GimiDx11Executor`／FormatText | 统一有序执行 | 保留管线恢复、hazard、reserve、consumed；TextPrinter 等通过通用操作执行 |
| `GimiRuntime` | 按真实 owner 拆分 | Session、加载、触发、资源、输入、持久化与退休不再集中于一个巨型实现 |
| keys／UserState | 通用输入策略，保留状态事务 | 支持实际声明的 hold／toggle／cycle／preset；状态按游戏和包隔离，I/O 不进入 VM 热路径 |

现有头文件仍会从 `GimiCommands` 经 `GimiPlan` 引入 DX11 类型，不能通过移动目录就称为跨后端。先剥离纯语言和逻辑资源类型；COM、D3D descriptor 与真实执行权限留在 DX11 后端。

## 3. 统一架构与执行语义

### 3.1 模块职责

建议最终收敛到以下职责，具体文件数量随实施确定，不为每个概念创建独立框架或服务：

| 职责 | 拥有的数据与工作 | 依赖边界 |
|---|---|---|
| Package／game adapter | Core 和 Mod 根、文件身份、include 策略、宿主设置映射、状态隔离 | 不拥有图形 hook 或独立 executor |
| Language／compiler | 有序配置、符号、表达式、类型与效果检查、不可变程序 | 不依赖 COM、设备或 queue |
| VM／trigger | 程序计数器、调用栈、变量、动态引用、匹配与 PRE／POST、逻辑资源操作 | 通过明确查询／效果接口访问 host |
| Resource service | 逻辑 handle、描述、内容代次、alias、pool 语义、上传／读回需求 | DX11 实现提供真实资源和范围 lease |
| DX11 host／executor | 真实参数、管线捕获恢复、实际 GPU 操作、逐操作前后边界 | 复用 F6 既有 hook、源 owner 和 authentic trampoline |
| Session／retirement | 当前 program generation、准入、已提交 packet、输入与状态发布协调 | 已提交对象按原 context／fence 或相应真实完成证明退休 |

```mermaid
flowchart TD
    Package[Core 与 Mod 配置] --> Compiler[有序解析与语义编译]
    Compiler --> Program[不可变程序与依赖信息]
    Source[现有真实源设备 hooks] --> Trigger[MI 触发与调用现场]
    Program --> Trigger
    Trigger --> VM[按指令位置求值的 VM]
    VM --> Effects[有序 raster / compute / copy / query]
    Resources[逻辑资源与实际 lease] --> Effects
    Effects --> Host[DX11 统一执行边界]
    Host --> Observe[TAA / depth / 实际写入观察]
    Host --> GPU[authentic 图形调用]
    GPU --> Retirement[原 owner 的真实 GPU 退休]
    Observe --> Input[当前 TAA 或 NGX 输入]
    Input --> F6[BeforeSR / SR / NR / FG]
```

图示的观察发生在实际操作前后；TAA 可能改绑或执行替换，所以它必须具有独立、唯一的执行事务归属，不能作为普通只读通知插进任意回调。

### 3.2 加载与早期跟踪

完整 MI 能力要求 F6 在首个相关源设备及其 shader／资源创建前完成必要入口和跟踪准备。首设备前是最容易证明的合同；可采纳已有 device，但不能补造它过去的创建历史。

S0 首先验证现有 F6 早期加载入口。若现路线只在 NGX／FSR 后进入进程，必须解决 F6 自身的早期进入和 hook 准备，再开放完整 MI。具体实现优先复用已有代理／模块入口；若确实需要新的早期入口，则单独形成最小接入变更，仍加载同一 F6，不引入第二套 MI 图形后端。

加载器上下文内不做解析、shader 编译或等待 worker。必要创建 hook 的安装和发布须遵守现有安全初始化合同；真实创建已先发生而跟踪未覆盖时报告 coverage 不完整。晚接入只允许此后证据完整的受限能力，缺失对象保持 Unknown。

运行状态分别记录 `模块进入 → 必要 hooks 就绪 → 源创建被观察 → 配置编译 → program 发布 → 实际命中`。早期接入失败不能伪装为“Mod 没有匹配到”。

### 3.3 语言兼容与有序执行

初始必需集合来自三游戏 Core 和代表性 Mod，覆盖 include／namespace、Constants、变量、表达式、ShaderOverride／TextureOverride、Regex、run／check、PRE／POST、keys、Present、资源引用／复制、CustomShader 和 compute。

保留稳定命令 ID 和运行时引用表。上游可变 command-list 引用不能一律编译期展开。普通 `run` 按当前阶段选择目标 PRE／POST，显式 `pre/post run` 的组合执行顺序按固定上游校准；`from_caller` 使用当次真实参数。

完整结构、必要语法和能力在加载时检查。运行时条件与资源内容按指令位置取得，不要求加载时知道全部动态值。对缺失的条件资源，按被选上游的加载／触发时机处理；不可静默删掉声明，也不可把未触发的条件资源一律判为整包损坏。

现有“一次提前执行 PRE 和 POST，生成完整 tape，再发出 GPU 调用”只适用于其输入可提前确定的子集。通用 VM 改为：

1. 在当前调用中准备到下一个必须观察实际效果的边界；段内保留模拟绑定、预检、journal 和首次副作用前的资源保留。
2. 执行真实效果并推进相应内容代次，再继续求值。POST 依赖原操作结果时，在原操作后执行该依赖。
3. 无 CPU 结果依赖的 GPU copy→shader／dispatch 链保持有序提交，不增加 CPU 等待。
4. 如果目标语义确实要求 GPU 内容读回，按该命令的同步或延迟可见合同执行；禁止拿旧 shadow、上一帧或 creation hash 代替。
5. 不把原 draw 的未完成解释任意转移到以后帧。默认在当前合法的 context／线程调用范围内推进；跨调用延续只有在被选语言本来就允许时才增加。

实现所需的是保留 PC、调用栈和已提交前缀的有序解释器，不以本计划为由先建通用异步任务系统。S0 先查明首批语料的 query／store 时序，再实现实际需要的读回边界。

### 3.4 原请求、实际调用与失败

原请求的处理结果和实际发出的图形操作分别记录。`skip` 可以让原调用为零次；额外 draw／dispatch 属于 Mod 指令，按程序顺序执行。

| 情形 | 执行与状态责任 |
|---|---|
| MI 首次副作用之前拒绝 | 撤销未提交语义变化，游戏原请求按普通路线执行一次 |
| MI 成功接管 | 自动原边界按 skip 为零或一次，显式追加操作按实际指令执行；所有实际调用独立观察 |
| 部分提交或提交未知 | 禁止外层 fallback／重放；恢复可恢复的管线，保留已提交前缀和 owner，对不确定资源撤权或隔离 |
| 后续段失败 | 只撤销该未提交段，不把已经发生的 GPU 操作或已提交语义状态回滚成“没有执行” |

现 executor 对单一自动原边界、reserve-before-effect 和 partial-submit consumed 的正确机制必须保留。后续扩展 dispatch 和显式额外调用时，也不允许外层因局部失败补执行一次原请求。

### 3.5 TAA、depth 和内部工作

当前 `GenericDepth_Dx11.cpp` 先创建 TAA／DrawObservation scope，再让 GIMI 尝试消费；MI 逐 raster 回调尚未完整连上 TAA／通用观察。应把请求决策和实际 raster 事务分开，在现有 HookServices 内收敛 typed 操作边界。

实际 raster 顺序为：MI 决策／绑定准备 → 唯一 TAA 执行事务所需前处理 → 捕获最终绑定 → authentic 操作 → 关闭真实观察与 TAA 后处理 → MI 恢复。实现必须核对现有 mutex 和 nesting guard，不能在持锁的外层 TAA scope 中再嵌套一个同类事务。

场景 replacement geometry，包括真实阴影、深度和运动贡献，继续进入对应观察。MI 私有 overlay、调试输出和 housekeeping 不作为游戏源。copy／clear／compute 依据实际写入集撤销或推进资源证据；写到游戏资源时不得因“内部执行”被全部静默。

`originalBoundary`、操作用途和实际程序身份是不同事实。不能只凭自定义资源或 MI 调用来源排除场景；也不能把修改后的 shader 直接继承原 TAA 程序的认证。暂时不能闭合的 MI／TAA 组合应在首次 MI 副作用前明确拒绝接管，继续合法普通路线。

已有 `PrivateGraphicsScope` 和私有 DXGI 隔离按当前源码保留。它仅描述同步私有调用范围，不能充当跨线程对象身份、资源 lease 或退休证明。旧研究中“私有交换链尚未隔离”的表述属于早期时点。

### 3.6 参数、资源与退休

动态参数采用 CPU 镜像、指令位置的内容版本和预建上传资源。每个实际 GPU reader 获得对应版本的 lease；只在该版本的所有实际使用完成后复用。现有有限 immutable 页可以保留为经证明的优化，不再以每标量 ≤512 或完整页数 ≤4096 限制一般 TIME／动画变量。

资源 registry 继续分开对象身份、view／subresource、descriptor 与内容代次。语言可见的 `@` 等 metadata 按兼容语义提供，但不能作为内部生命周期授权。CPU 内容已知、GPU 同流有序和 GPU 已完成也分别记录。

Pool 的逻辑索引／FIFO／ring 等语义由程序执行；物理 GPU 存储的复用必须同时满足 alias、reader／writer 和真实完成条件。Region copy／hash 记录实际范围、覆盖、来源和版本；GPU-only 内容在没有读回或可证明数据来源时不能生成 CPU 内容 hash。

提交前保留真实资源和恢复状态。现 DX11 MI 的原 context／fence 继续负责其 packet 退休；EVENT 如被采用，必须在最后使用之后 End，并以真实完成结果退休。Present 只是封口／轮询机会，disable／reload 不取消旧 owner 的退休责任。Signal 失败、device removed、未知提交保留隔离。

跨 API 消费者各自的最后使用都须被覆盖；MI fence 不替代 SR／NR／FG 的 queue 完成。容量满时停止新的不安全准入，不能丢弃 owner 或无限扩池。

## 4. 实施阶段与验收门槛

阶段依赖为 `S0 → S1 → S2 → S3 → S4 → S5 → S6`。纯语言、keys 与 shader 工具可在接口冻结后并行准备，但核心设计和生产修改统一集成，阶段完成以对应门槛为准。

### S0：固定语料、兼容行为与早期接入

- 刷新当前 dirty 工作树和有效源码保存点，限定本轮文件；研究快照只用于查证，不能覆盖共享树。
- 固定三游戏 Core 和代表性 Mod 的版本、公开来源、include 闭包及文件身份。Core 静态基数为 21／4／16；加宿主为 22／5／17，计数本身不是执行证明。
- 建立功能对照：命令／触发／资源／shader／query 时序 → 来源 → 所需 F6 能力 → 对应测试。先核 store、Pool、Region、动态引用和 include 排序的确切行为。
- 用受控真实宿主证明 F6 进入、hook 发布、首源设备、shader／resource 创建的先后，覆盖 native、wrapper 和晚接入负控。
- 把现有 routing／Present 测试保留为入口回归，并增加直接链接生产 compiler／VM 的首批语义 fixture。

**门槛：** 知道首批完整 Core 所需能力及加载入口缺口；可区分“晚接入缺创建证据”和“规则没有命中”。若现入口过晚，先解决早期覆盖，不以菜单能打开跳过此项。

### S1：抽出语言和逻辑资源边界

- 从当前 GIMI 抽取有序配置、来源、符号、表达式、不可变 IR；把 D3D11 类型、COM 和固定游戏名移出公共语言类型。
- 拆出宿主设置映射，保留原 INI 的原生映射／工具设置／未执行设置诊断。
- 保留当前正确特性的生产语义回归：重复命令、namespace、PRE／POST／run、alias、skip、shadow store 和错误来源。
- 设计类型化效果与查询；固定 Text／Mouse／Overlay 特例逐步成为普通程序，尚未迁移的旧调用只经转发壳进入单一 owner。

**门槛：** 语言与 VM 能在无 DX11 头依赖的 CPU fixture 中运行；既有已覆盖行为不因拆模块变化；不新增第二套活动解释器。

### S2：统一实际绘制边界，完成基础替换闭环

- 改造现有请求入口和实际操作 scope，闭合普通游戏 draw 与 MI replacement 的 TAA／depth／实际写入观察。
- 优先支持 immediate Draw、DrawIndexed 和当前已有 typed DrawIndexedInstanced；保留真实调用参数及场景用途。
- 用简单 mesh／texture／材质替换证明 PRE、skip／原边界、追加 draw、POST、状态恢复与 partial-submit 不重放。
- 实测改绑 TAA、MI 场景几何和 MI overlay 的相互可见性，避免统计私有工作或漏掉实际场景。

**门槛：** 同一最终 DLL 的受控宿主能核对像素、实际调用次数和观察次数；MI 开关／拒绝不破坏普通 TAA／SR 输入。该阶段只称“基础替换闭环”。

### S3：通用触发、运行时求值、参数与按键

- 通用 ShaderOverride／TextureOverride 调度及 check、priority／filter／重复声明规则按基准实现，删除对固定 ShaderOverride 入口的依赖。
- VM 采用按效果边界推进的模型；覆盖 alias 连续赋值、动态 command-list 引用、运行分支和真实 POST 查询。
- 实现动态参数版本上传、time／帧变量和任意声明的 key／hold／toggle／cycle／preset；输入归现有输入 owner，源帧更新不受 FG 生成 Present 重复推进。
- 重载在候选配置完整准备后发布新 generation；失败显示原因并保留当前有效 program，旧 GPU packet 继续退休。
- F6 状态 sidecar 按游戏和包隔离，原 user_config 仅按明确导入规则读取，保存不改用户包配置。

**门槛：** 非枚举的连续参数实际进入 shader；改名、等价代码重排和新的按键声明不需要增加编译器模板；后段失败不撤销已执行前缀。

### S4：通用 shader、compute 与有序资源操作

- 建立 typed CustomShader，覆盖首批 Core 实际需要的 stage、entry／profile、输入输出、SRV／UAV／CB、raster 与 compute 状态。
- 一般 Dispatch 使用真实维度；从调用现场取参数时保留其语义，不按 BatchedPose 或 HP 文件名提供特权执行路径。
- 实现资源 ref／copy／copy_desc、typed view、可写 structured／raw 资源及 UAV hazard／计数器等已在语料确认的需求。
- 复用 PCRE2 与 shader 工具，补实际需要的通用 Regex 语义；编译与资源文件读取离开 draw 热路径，动态资源准备遵守当前合法设备／线程边界。
- 合并 TextPrinter 等执行路径；将现有正确特化转为普通兼容测试，删去被替代准入与重复执行代码。

**门槛：** 真实 dispatch→copy→raster 输出与参考相符；SR skinning 和 ZZZ HP 的代表计算链不依赖固定模板；状态恢复、资源版本和退休负控通过。

### S5：Pool／Region 与三游戏完整 Core

- 按 S0 核实的行为补齐实际需要的 Pool、Region、资源属性、动态 slot 和跨 namespace 资源／命令引用。
- 原神验证 TexFx／Regex、动态参数和 Present 链；星铁验证 BatchedPose 的实际计算蒙皮；绝区零验证 SlotFix、TTLib 的多阶段合成及 HP compute。
- 未触发的条件分支仍完整编译；资源缺失按原有条件／加载语义报告，不靠删 section 或缩小 include 伪装兼容。
- 对实际 corpus 依赖的 DrawInstanced、其他 stage、SO、indirect 或 deferred 能力补完整合同；尚未支持时明确限制对应组合，不从原游戏正常调用推导 MI 支持。

**门槛：** 每游戏选定 Core 的必需闭包均有解析、运行与效果验证；不能只凭原神基础模型替换结束整个任务。Rocket 私有扩展的未闭合部分单列到受影响能力。

### S6：组合验证、用户手动验收与清理

- 先完成真实 DLL 宿主组合：MI＋TAA／NGX、BeforeSR、SR、NR、FG，覆盖多设备／交换链、私有 effects、Present1、resize、disable／reload 和提交失败。
- 编译和公共定向回归兼顾 DX11、DX12、DX11-w-DX12、Vulkan 与 Vulkan-w-DX12。原生 DX12／Vulkan 的 MI 能力仍单列，既有后端不可因接口重构失效。
- 用户按原神 → 星铁 → 绝区零手动验收代表性场景；先单 MI，再按 SR、NR、FG 和滤镜组合观察。没有现场验收的游戏继续标为待验收。
- 记录本局 PID／starttime、加载身份、Core／Mod 输入身份及独立像素／性能结果。首次编译、稳定运行和 reload 成本分别采样。
- 移除已替代模板、重复菜单入口和临时转发代码；维护一份真实支持矩阵及面向用户的 Mod 使用说明。

**门槛：** 对外支持范围与已完成证据一致；无对应游戏验收时只交付实现与离线结果，不宣称完整游戏成功。

## 5. 测试与性能策略

下面是实施阶段应增加的测试，不是本轮已执行的检查。

| 层次 | 关键内容 | 建议落点 |
|---|---|---|
| 生产语言／VM fixture | include／namespace、重复声明、表达式顺序、动态引用、run／PRE／POST、条件资源诊断 | 现 `mods/gimi/tests` 下先新增，随实际模块迁移 |
| 效果边界 fixture | 生产结果改变分支、copy 描述与内容查询区分、前缀保留、未提交段回滚、原请求不重放 | 直接驱动生产 VM 和可控效果后端 |
| DX11 GPU fixture | 动态参数、UAV／SRV hazard、compute→copy→draw、真实读回、完整状态恢复 | WARP／硬件宿主按所需能力分别执行 |
| 生命周期负控 | GPU 未完成、Signal 失败、旧 session reload、disable、device removed、多个实际 reader、容量耗尽 | 生产 packet／owner 与可控提交测试 |
| 公共观察宿主 | MI 场景／私有工作、TAA 改绑、多次 replacement、overlay、首设备覆盖、FG 物理输出 | 现 HookServices／DrawObservation／TAA 的实际调用链 |
| 三游戏语料 | 固定 Core 及可公开代表 Mod；语义迁移采用与固定上游的差分轨迹 | 保存来源与修改归属，避免复制个人 Mod 内容 |

CPU 语义 suite 注册到现有 `tools/tests/Run-CommonCoreTests.ps1`；GPU 宿主结果单独报告。既有完整公共 runner 的已知脚本／fixture 问题按当前基线复现记录，不能拿定向 suite 通过声称全套通过，也不把无关修复混入 MI。

性能实现先满足这些直接责任：

- 匹配索引和 source／shader 处理在创建／加载时准备，热路径不读文件、不格式化大量日志、不编译 shader。
- 参数按实际改变和 reader 版本上传；无 CPU 结果依赖的 GPU 链保持同执行流有序，不增加每 draw fence、Flush 或空转等待。
- 保留必要的实际资源查询与恢复，按真实使用集合缩小捕获；不能只为减少查询跳过状态所有权。
- query／store 需要同步读回时，单独标出并测量这条能力的成本，不能偷换延迟语义。
- 测 MI CPU 分配／匹配／VM 成本与实际 GPU compute／copy／draw；与 SR／NR／FG、Present／排队分别记录。当前没有可承诺的毫秒目标或游戏性能提升结论。

## 6. 配置、产品交互与部署

Mod 界面保留直接操作：启用、Core／Mod 根、重载、当前结果与来源错误定位。游戏和包 adapter 自动确定内部能力需求；用户不需要逐项配置 IR、资源代次或执行阶段。菜单状态和日志分别表达配置成功、运行命中和实际效果证据。

旧 GIMI 配置有明确迁移映射，并维持用户的启用意图。迁移不把默认关闭改成自动开启，不修改原包 INI、启动器数据库、profiles 或用户选择。涉及未来启动器源代码接入时，应采用一个明确的内建 MI 选择合同，不能在现有 Rocket 模式下悄悄改变执行 owner。

外部 MI 已运行时，先诊断角色冲突和已知来源，不同时执行同一替换职责；未知模块不能仅凭文件名当作已通过的唯一 owner。完整冲突检测的覆盖范围在 S0／宿主测试中说明。

后续部署沿用 `tools/runtime/Deploy-F6.ps1`，只对既有 DLL 原位覆盖并保留硬链接；实际占用时写同目录 `.next` 并记录待替换。游戏由用户手动启动／退出，AI 不为部署查询或终止游戏，也不改启动器选择。源码回退使用代码保存点；不创建新的 Opti 包或运行时版本。

## 7. 下一实施会话的首批工作

开始实施时，先完成 S0 和 S1 的可复核切片，再进入新的 GPU 能力。建议第一批产出为：

1. 固定三游戏公开 Core／样例的需求表，补齐 query／store、Pool／Region 和动态引用时序；公开能力与 Rocket 未知扩展分开记录。
2. 把当前生产 `GimiConfig`／compiler／VM 接入首批语义 fixture，锁住已存在的行为和真实差距。
3. 证明 F6 早期加载及创建跟踪；记录晚接入负控，落实必需的早期接入变更范围。
4. 抽出无 D3D11 依赖的语言／IR 与逻辑 handle，同时移出宿主设置映射；现有调用经单一入口继续工作。
5. 接着完成 S2 的物理操作边界与 TAA 事务调整，再扩展动态参数及通用 compute。

这批工作不应以“多加两个 EXE 名”“允许更多模板”“增大参数页数”“在 F6 里加载 Rocket DLL”代替。核心应消除限制的来源，并让后续三游戏能力落在同一执行模型上。

## 8. 证据位置与仍须核实的范围

### 8.1 当前本地锚点

以下行号按本轮读取的工作树定位，实施时需刷新。工作树基于 `e9c1d0efb29e541c12ff3aa3e9ac4907bddf55c5` 且有大量并行修改，HEAD 本身不能描述当前文件内容或已安装 DLL。

| 位置 | 与本计划的关系 |
|---|---|
| [GimiConfig.h:29](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/mods/gimi/GimiConfig.h:29) | 有序 entry、来源与重复命令 |
| [GimiPlan.h:132](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/mods/gimi/GimiPlan.h:132) | 当前带特例的 IR 操作集合 |
| [GimiCommands.cpp:1011](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/mods/gimi/GimiCommands.cpp:1011) | PRE／原边界／POST 的提前全量准备 |
| [GimiRuntime.cpp:553](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/mods/gimi/GimiRuntime.cpp:553) | Session 的 provider／draw owner 多职责 |
| [GimiRuntime.cpp:767](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/mods/gimi/GimiRuntime.cpp:767) | 原 context／fence 真实退休 |
| [GimiRuntime.cpp:964](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/mods/gimi/GimiRuntime.cpp:964) | 当前 store 的 CPU 内容影子范围 |
| [GimiRuntime.cpp:2761](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/mods/gimi/GimiRuntime.cpp:2761) | 后装创建 hooks 只覆盖未来对象 |
| [GimiResources.cpp:131](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/mods/gimi/GimiResources.cpp:131) | 有限参数值域闭包 |
| [GimiFormatText.cpp:596](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/mods/gimi/GimiFormatText.cpp:596) | 已有局部真实参数上传与 compute |
| [GimiDx11Executor.cpp:1908](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/mods/gimi/GimiDx11Executor.cpp:1908) | 首提交前 Reserve 与执行所有权 |
| [GenericDepth_Dx11.cpp:463](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/resource_tracking/GenericDepth_Dx11.cpp:463) | 原请求的 TAA／MI 调用顺序 |
| [GenericDepth_Dx11.cpp:792](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/resource_tracking/GenericDepth_Dx11.cpp:792) | 现有 MI 逐 raster 回调 |
| [TaaInputDx11.cpp:606](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/inputs/taa/TaaInputDx11.cpp:606) | TAA 执行事务与嵌套边界 |
| [PrivateGraphicsScope.h:6](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/runtime/PrivateGraphicsScope.h:6) | 私有调用范围已有实现及用途限制 |

### 8.2 固定公开来源

以下外部源由本轮 Sol 只读子智能体查阅；主会话未逐行重新下载，也未构建其代码。

| 固定来源 | 决策依据 |
|---|---|
| [XXMI IniHandler](https://github.com/SpectrumQT/XXMI-Libs-Package/blob/065dc746c21c71ef48bbc93cb6b90b3dcdf766e6/DirectX11/IniHandler.cpp#L1509) | include／namespace／Constants 编译与全局运行表耦合 |
| [XXMI CommandList](https://github.com/SpectrumQT/XXMI-Libs-Package/blob/065dc746c21c71ef48bbc93cb6b90b3dcdf766e6/DirectX11/CommandList.cpp#L920) | 动态表达式和命令引用，需要运行时解释 |
| [XXMI HackerContext](https://github.com/SpectrumQT/XXMI-Libs-Package/blob/065dc746c21c71ef48bbc93cb6b90b3dcdf766e6/DirectX11/HackerContext.cpp#L1780) | 真实 draw／dispatch、PRE／POST 与调用现场 |
| [XXMI Override](https://github.com/SpectrumQT/XXMI-Libs-Package/blob/065dc746c21c71ef48bbc93cb6b90b3dcdf766e6/DirectX11/Override.cpp#L455) | keys／preset 的运行状态转换 |
| [XXMI ShaderRegex](https://github.com/SpectrumQT/XXMI-Libs-Package/blob/065dc746c21c71ef48bbc93cb6b90b3dcdf766e6/DirectX11/ShaderRegex.cpp#L366) | PCRE2 算法与 shader／override 运行表之间的边界 |
| [XXMI ResourceHash](https://github.com/SpectrumQT/XXMI-Libs-Package/blob/065dc746c21c71ef48bbc93cb6b90b3dcdf766e6/DirectX11/ResourceHash.cpp#L2304) | 创建／更新／Region 内容身份与可能的 staging 读回 |
| [PB DX11 CommandList](https://github.com/StarBobis/ProjectBunny/blob/187dad57079b09ef73d7fce0726f7df035737fb9/src/DirectX11/CommandList.h#L27) | 命令现场直接依赖 HackerDevice／Context 与 Globals |
| [PB DX12Config](https://github.com/StarBobis/ProjectBunny/blob/187dad57079b09ef73d7fce0726f7df035737fb9/src/DirectX12/Config/DX12Config.h#L427) | DX12 自有 Action 表示，与 DX11 多态命令并非同一 IR |
| [PB common VM](https://github.com/StarBobis/ProjectBunny/blob/187dad57079b09ef73d7fce0726f7df035737fb9/src/common/MigotoCommandVmUtils.hpp#L22) | 静态变量存储与语义差异，不能原样用作每会话 owner |
| [PB LoadedResources](https://github.com/StarBobis/ProjectBunny/blob/187dad57079b09ef73d7fce0726f7df035737fb9/src/DirectX12/ModRuntime/DX12LoadedResources.cpp#L194) | 资源加载同时持有全局发布、generation 和同步职责 |
| [PB runtime internal](https://github.com/StarBobis/ProjectBunny/blob/187dad57079b09ef73d7fce0726f7df035737fb9/src/DirectX12/ModRuntime/DX12ModRuntimeInternal.h#L7) | 多个物理文件仍共享全局注册表和运行时闭包 |
| [PB DX12 compatibility](https://github.com/StarBobis/ProjectBunny/blob/187dad57079b09ef73d7fce0726f7df035737fb9/usage/dx12/compatibility.md#L7) | 已有 DX12 实现不能证明 DX11 Mod 语义等价 |

实际采用的源文件和算法按固定 commit 记录来源、修改与许可，并更新相应第三方归属。这是实现工作的一部分，不另设审批流程。

### 8.3 历史材料与未知

- [原研究报告](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/docs/F6-MI-ASTRA-RESEARCH-20261117.md)与[研究证据索引](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/mi-astra-research-20261117/README.md)保存初次调查。旧简报“近期优先外置 Launcher”的建议由本计划的内建路线替代；原文件保留历史内容。
- `CURRENT-STATE.md`／`F6-HANDOFF.md` 的 08:02 条目记录 EE231043… 的后续部署；`F6-STATUS.md` 顶部和旧 MI 材料还停在 580D。它们是不同时间的记录，本轮未重新核安装 DLL 或游戏 loaded-image 身份，不选任一旧 hash 冒充本次运行事实。
- Rocket 私有源码／ABI、完整个人 Mod 覆盖、每种 store／Region 变体的确切同步成本、真实游戏早期加载顺序及画面／性能仍须按阶段验证。
- PB 更深层 executor／queue 的部分批量源码请求超时；本轮依赖判断不等于已核全部闭包，更没有可直接链接的 PB 最小文件清单。
- 当前用户确认的 NR 残影／噪点、HUDless、FG 排队、TAA 游戏验收和计时问题仍按原维护文档保留；本计划没有修复结论。
