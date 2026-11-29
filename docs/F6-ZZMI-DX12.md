# 绝区零：原生 DX12 网格 MOD

2026-11-23 稳定性跟踪：北京时间 16:05:19，PID `140616` 的 Streamline Present 等待 GPU fence `5663` 超时 500 ms，随后 Present 返回 0。同秒 Windows 记录 `nvlddmkm` 事件 153，16:05:47 记录 Application Hang 1002。本局收尾的 Unity `Player-prev.log:247` 在映射时间戳查询缓冲时报告设备移除 `0x887A0005`，设备原因为 `0x887A0006`，随后引擎终止。15:27 的 PID `94560` 也有相同设备原因。这两局均早于 `3DE3F515` 部署。尚缺挂起队列最后完成和未完成的 GPU 命令，现有记录无法把故障归到具体 MOD 绘制或 FG 派发。[前一局证据](../build/zzmi-crashes-20261123/runtime-94560.txt)

在游戏的原生 D3D12 命令列表上替换索引绘制，不通过 D3D11，也不安装第二份图形代理。F6 的 DX11→DX12、Vulkan→DX12 或 FG 生成帧输出不是这条加载路径。

## 选择与启用

1. 在绝区零的 MI 面板中选一个为 **DX12** 制作的 MOD 文件夹或 INI。组件、旧持久化导入路径留空；独立包无需宿主或外部库。可显式指定声明所依赖的 INI，但每个库也必须能在本后端执行。
2. 点「应用 MOD」，再勾选「启用所选入口」。同一包修改后可再点「应用 MOD」重新加载。新包在下一次游戏源 Present 准备；失败则显示原因并保留游戏原画。已录制的命令不会因关闭或重载而改写。
3. 「Native DX12 mesh ready」表示包和设备已准备好；“替换绘制”增加才表示匹配发生。F6 在绝区零创建设备时开始登记缓冲，因此可以在进场后启用 MI。只有观测到创建、且能唯一对应到索引视图的独立缓冲才可替换。

也可以选择原生宿主的 `d3dx.ini` 和其 `Mods` 下的包。宿主使用 `[Loader] module=d3d12.dll`，`target` 若填写须与实际游戏相符；`[Include] include_recursive=Mods` 仍仅授权你选中的包。F6 不执行宿主的启动器或提权选项。Rocket 的 `module=d3d11.dll` 不属于这个后端。

### 找到原生索引缓冲身份

在绝区零打开 **GIMI → MI 多入口 MOD**。「启用所选入口」下方会显示「绝区零绘制来源」和「查找原生部件身份」，不用先选 MOD。显示「原生 DX12」时，启用 MI、展开入口，可选填原始 `match_index_count`（0 表示不限），再点「记录一个源帧」。使用 DLSS 帧生成也无需关掉它；采样跟随游戏提交的原帧，不包含生成帧。若来源待识别、是 DX11 或 Vulkan，展开后会说明为什么不能采样。

两次相邻源 Present 之间，新建或重置的 DIRECT 命令列表上录制的单实例索引绘制会显示 DXIA、first、count、base、索引格式和调用次数；悬停查看已观测 VB 步长。采样不改绘制、不做 GPU 读回、不等待 fence，也不写游戏文件。

结果最多列 64 组已识别视图，另列 8 组未知视图的原因和实际 `first/count/base`。数量过滤在两种计数之前；例如 `count=16194` 得到「0 组，未知 7 次」表示看见了 7 次该数量的绘制。`no-live-buffer` 表示找不到所属缓冲；`overlapping-buffers` 表示该地址同时可能属于多个缓冲。同规格歧义与堆内放置的缓冲都不会触发替换。完成一次采样后，如果启用了运行日志（Info 或更详细），可在本局 `OptiScaler.log` 查找 `ZZMI capture:` 和同一 `pid/sample` 的 `ZZMI draw:`，无需逐行截图。间接绘制、bundle 和早已录好的列表不在此次采样范围；不能单凭数量认定角色。

**在画面里辨认一组绘制：**勾选采样行旁的「临时隐藏此组」，观察哪部分消失，再取消勾选观察它是否回来。不需要选包，不会写入 INI。一次只隐藏一组；必须仍是采样时的同一缓冲、同一视图地址、相同的绘制参数与已观察到的 VB 槽位和步长。缓冲重建后即使复用了地址也不会命中；同规格歧义、重叠别名或一行曾对应多个对象时不隐藏。重新采样、切换源设备或重新配置 MI 会取消选择。开关只作用于后续录制，不会改写已经录好的命令列表。

面板上的跳过次数是**录制次数**，不是帧数或 MOD 替换数。取消勾选时，本局 Info 日志 `ZZMI preview:` 的 `priorSkipped=` 可用来区分“确实跳过但画面未变”和“没有命中”。这项预览不绑定替换模型或材质。

**查绘制实际接收哪些输入：**`ZZMI vertex`、`ia`、`vb`、`vs binding` 按当局 PID、采样号、行号和 `variant` 对齐。同一隐藏行最多保存 8 种管线／顶点视图组合，分别计数；`unlistedCalls` 是未收录的调用。旧日志的 `mixed=true` 只保留首笔。`declaredMask` 表示该输入是否出现在 VS 签名内，`readMask` 是签名报告的分量掩码，`-1` 为未知。即使资源反射被剥离，仍可单独读取 `ISGN/ISG1`；DXIL 的 `PSV0` 能提供寄存器范围，不能提供常量缓冲的名字或大小。`priorFullCopy` 和 `transition` 只报告同一 DIRECT 列表内此前观察到的完整视图复制和传统转换，不证明哪个着色器写过数据。

**查动画数据从哪来：**F6 的「记录一个源帧」不是可回放文件。需要追踪其他命令列表或队列时，使用支持该游戏环境的图形调试器捕获一个动作帧，例如 Nsight Graphics 的 **Graphics Capture**（默认 `F11`，保存 `.ngfx-capture`，不是 GPU Trace）。用同一捕获内的索引绘制、顶点视图资源及字节范围向前追；不能跨局套用行号或资源序号。

**借用游戏顶点流：**包只替换一部分 VB 时，加载器会对每个子绘制检查替换索引能否从当前绑定的视图取得 VS 的每个输入。缺少签名时检查整个已声明的布局。任一个子绘制的必需视图未观测到、太短，或布局无法确认，整组保持原画。索引覆盖足够不等于骨骼或顶点编号相容。

### 菲欧妮 Body D 回归夹具

v5.3 已移除内置饰件卡片。下方保留此前版本的回归操作记录。当前开发验证可手动选择仓库内的 `BodyD.ini`，通过索引数量 `16194` 记录和绑定绘制，再按 Ctrl+1、Ctrl+2 或 Ctrl+3 验证。覆盖包排除这些夹具。

[BodyD.ini](../configs/zenless-zone-zero/PhoenixBodyD/BodyD.ini) 是内置卡片使用的 DX12 规则，不是 Rocket 整包入口。不用拷贝游戏数据或安装到 Mods；它只在原模型上切换 `BodysuitCrossDecor`、`SkirtDecor` 和 `SleevesBodysuit.001`，不换材质，也不替换身体、头发等其他部件。

1. 让菲欧妮出现在大世界。在「MI 多入口 MOD → 绝区零快速选择」点 **菲欧妮 · 饰件开关**。这一次点击会启用内置规则，并在下一个源帧匹配当前角色，不弹文件框、不用点「应用 MOD」或手动录帧。卡片仅在绝区零原生 DX12 来源出现。
2. 卡片下显示「已匹配」后关菜单。主键盘 **Ctrl+1 / Ctrl+2 / Ctrl+3** 分别切换交叉饰件／裙部装饰／袖饰；同一组合再按一次恢复。初始三件全显示，单击卡片本身不会让饰件消失。
3. 若显示「未能唯一匹配」，保持菲欧妮在画面中，再点一次卡片。重建缓冲后也可这样重新绑定。开关只影响同一活缓冲上已确认的三角形绘制；不将地址或行号保存到配置。

手工制包仍可单独选择上述 INI，在「查找原生部件身份」筛选 `16194`、记录一个源帧并勾选「对这个缓冲应用包内饰件开关」。手工选择外部包不会触发内置卡片的自动绑定。

对制包者：`f6_original_passes` 是原生 DX12 的选择模式，值为已核实的 `VS:PS` CRC32C 对（完整字节码，每个 8 位十六进制），必须同时指定 DXIA 和精确的原 `match_first_index`、`match_index_count`。此模式内的 `drawindexed = count, relativeFirst, 0` 是**原索引视图内相对原绘制**的子范围，按原顺序列出，不可重叠或切开三角形。条件可选取子范围；必须 `handling = skip`，禁止设置资源、材质、`auto` 或 `run`。相邻可见段在同一次绘制内合并，不跨 pass 合并。没有用户绑定时，包括「全隐藏」在内的命令均不生效。只有同一活缓冲、完整视图、无歧义、三角形列表、匹配的 VS/PS 且无额外几何阶段／流输出、无 PS primitive ID 输入时才执行；其余保留原画。该模式不更改 GPU 资源状态、描述符或顶点流，也不放开 placed 缓冲的普通网格／材质替换。

### 菲欧妮 Body B 领口连接件

[BodyB.ini](../configs/zenless-zone-zero/PhoenixBodyB/BodyB.ini) 是独立手选包。选择它并应用、启用后，让菲欧妮出现在画面中，在「查找原生部件身份」用数量 `702` 记录一个源帧，对 `70FE5AF1 / first 41253 / count 702` 的已识别行勾选包内饰件开关。关菜单后按主键盘 **Ctrl+4** 隐藏领口连接件，再按恢复。切回内置卡片即可继续测试 Body D。

作者的 `CollarToBodysuitCleavage` 在两份动作帧中均对应全部 234 个原三角形。Body B 使用独立的两组 VS/PS；规则沿用当帧游戏动画和原材质。原生包加载回归覆盖按下、持续按住、释放和再次按下，绘制范围为 702 → 0 → 702 个索引。实机画面待验。

### 菲欧妮 Body A 网格和材质

[BodyA.ini](../configs/zenless-zone-zero/PhoenixBodyA/BodyA.ini) 是独立 DX12 手选包，使用作者默认设置的 11 个子绘制、IB、位置、UV、权重和四张 DDS。选中本地测试目录里的 `BodyA.ini` 后，在绝区零的 MI 面板点「应用 MOD」，再启用所选入口。用菲欧妮走动和转身检查身体网格、贴图、描边及运动中的稳定性。

这个包用 `f6_mesh_passes` 在同一 `70FE5AF1 / first 0 / count 41253` 范围内分别匹配深度、色彩和描边。`f6_skinning = linear_blend` 用游戏蒙皮着色器供给的骨骼矩阵生成替换网格的当前 VB0 和历史 VB3。若任一帧姿态、资源范围或提交顺序无法确认，该绘制沿用原模型。色彩替换 `t3–t6`，描边替换 `t2/t3`，其余已绑定描述符沿用游戏值。

两份游戏捕获已核对 Body A 的 VS/PS 和顶点流，三条规则均通过离屏包加载检查。当前和历史姿态的像素对照用诊断着色器完成，覆盖超出原模型 VB 容量的替换索引。

2026-11-22，用户确认 `944A6645` 的 `Ctrl+5` 能切换袖子。实机 PID 160112 的第 5961、6034、6056 帧，色彩和描边均记录了 `3 → 4 → 3` 批替换。当天另记录两项待查反馈：整个世界短暂闪了几次，性能面板的「模拟」约占一半且用户观察到 CPU 占用偏高。两项均未归因，后续单独调查。

### 菲欧妮 Phoenix Bunny Plush 换装包

[Phoenix.ini](../configs/zenless-zone-zero/PhoenixBunnyPlush/Phoenix.ini) 将作者的 A、B、C、D 四个身体网格和衣柜合在一个原生 DX12 包中。仓库模板提供适配后的 INI 和衣柜着色器，运行包还需要 INI 引用的原版 IB、BUF、DDS 和 `Resources` 下的 PNG。

在 MI 面板选择带资源的 `Phoenix.ini`，点「应用 MOD」并启用所选入口。关闭 F6 菜单，让菲欧妮出现在画面里，再按 **Alt+Shift** 打开作者的衣柜。拖动面板可以移动位置。八个部件图标分别切换连体衣、裙子、长袜、领饰、袖子、鞋、腿环和创可贴，另外有随机搭配、穿上和脱下按钮。

点击空槽存下当前搭配，点击有内容的槽读取，按住 **Alt+X** 点击有内容的槽删除。三个槽和当前搭配都保存在 F6 独立的 `GIMI/ZZZ/persist-dx12-v1.ini`。切换外观和读取槽位即时生效，运行时按宿主间隔保存，单独选择这个 INI 时默认 60 秒，换包时会保存待写入的状态。

快捷键与衣柜共用同一组换装变量。

| 主键盘组合键 | 切换内容 |
| --- | --- |
| Ctrl+1／2／3 | 连体衣、裙子、长袜 |
| Ctrl+4／5 | 领口显示或隐藏、默认袖子与无袖 |
| Ctrl+6／7／8 | 鞋、腿环、创可贴 |
| Ctrl+9／0 | 四种袖型、三种领口样式 |

两份游戏捕获给出同一个原始索引视图 `70FE5AF1` 和 11 组部件／通道配对。四个部件共用作者的 40 字节位置、24 字节 UV 和 32 字节权重流，按同一份当前和上一帧骨骼数据更新。A 和 C 的色彩用 `t3–t6`，描边用 `t2/t3`。B 的第二个通道另在 `t4` 使用材质图。D 沿用游戏材质。原 DX11 包的五条推进器隐藏规则和 Body C 的 WEngineFX 贴图仍待确认各自的 DX12 绑定。

当作者的换装条件让整个部件消失时，原索引和姿态通过校验后，提交仍执行该隐藏选择。原绘制保留在同一条命令列表中，当前姿态失效时恢复。实际蒙皮替换数和全隐藏数在提交日志中分别记为 `replacements` 和 `hidden`。

衣柜使用作者的图标和布局脚本，在原生 DX12 源 Present 绘制。实体显卡离屏宿主加载 Release DLL，按 Alt+Shift 打开衣柜并用鼠标切换领饰，读回确认衣柜及角色像素变化、相邻原绘制、失焦、调整窗口大小和角色离场。矩阵覆盖普通 Present 和两条 DLSSG 代理创建路径。实体显卡与 WARP 上的两份捕获均通过 11 组配对、材质槽位和条件绘制批次检查。衣柜的实际游戏画面和特效仍待验收。

11 月 23 日捕获的选角页 7 组绘制和养成页 11 组绘制沿用索引视图 `70FE5AF1` 和蒙皮 `ED1F63C4`。同一份 Phoenix.ini 已纳入两页的绘制通道，在实体显卡和 WARP 上通过规则、材质槽位和换装键检查。编队抓帧中的叶瞬光、琉音和照需要各自的部件身份和包资源。[ProjectBunny 的 DX11 迁移说明](https://github.com/StarBobis/ProjectBunny/blob/683d922e5500a3a203d9d454940b47b00e59f0fb/usage/dx12/compatibility.md)也要求重新核对哈希、槽位和绘制参数。

### Remielle Crimson Frostfeather 测试包

在 MI 面板选择随资源安装的 `RemielleDX12.ini`，点击「应用 MOD」并启用，关闭 F6 菜单后在大世界测试。该包使用作者的两组头发、角和翅膀网格以及材质。[仓库模板](../configs/zenless-zone-zero/RemielleCrimsonFrostfeather/RemielleDX12.ini)引用作者压缩包的资源，两张内容相同的头发法线图使用同一张线性 RGBA DDS。

| 快捷键 | 当前支持 |
| --- | --- |
| Ctrl+→ | 第一组翅膀、两组、隐藏 |
| Shift+→ | 翅膀与角同步循环三种颜色 |
| Ctrl+/ | 显示或关闭作者的键位图 |

键位图也列出了待接入的衣服、袖子和鞋子。原 DX11 压缩包的独立 INI 加载停在 `Resource\ZZMI\Diffuse`，整目录加载停在武器隐藏组件的 `CommandListSkinTexture`。身体和腿需要验证顶点布局转换与骨骼映射，身体的部分子绘制还引用腿部蒙皮流。作者的腿部网格用到索引 138，抓帧中的腿部蒙皮只有 85 根骨骼。整套资源约 504 MiB，超过当前 DX12 包的 256 MiB 加载预算。

实体显卡离屏宿主使用 12:28:10 大世界捕获的蒙皮输入和独立 CPU 蒙皮参考验证翅膀、Hair A（含角）、Hair B。相邻绘制保持逐字节一致，缺失本帧姿态时恢复原画。三色选择已逐项核对抓帧着色器的材质槽。游戏中的最终外观和运动仍待验收。

### 11 月 23 日实机稳定性

- **皮肤选择，PID `191300`。** 14:23:37，Unity 调用游戏自带 Streamline 2.12 的 `slPCLSetMarker`，将空帧令牌传到 `sl.reflex.dll+0x3D951` 后触发 `0xC0000005`。离屏宿主用同一套 SDK 和旧版 `DE39482A` 复现同一地址。`F2206B25` 在游戏 PCL 入口拒绝空令牌，实卡宿主确认有效标记仍可成对提交。11 项 DX12 宿主测试及 Remielle 三组抓帧回放通过。15:12 原位部署，四条硬链接读回一致，实机待复验。[验证回执](../build/zzmi-crashes-20261123/verification-F2206B25.json) · [部署回执](../build/zzmi-crashes-20261123/deployment-receipt.json)
- **角色选择，PID `161836`。** 最后一次正常 Present 为 14:27:14.871。14:27:17，Windows 记录 NVIDIA 驱动错误 153。14:27:21，F6 返回 `0x887A0001` 且未调用 SDK Present，随后游戏 `Player.log` 确认设备原因为 `0x887A0006`（`DXGI_ERROR_DEVICE_HUNG`）。本局缺少 GPU 面包屑和故障命令列表，提交源和根因待定位。
- **失焦回退与地图闪烁。** 失焦时日志记录 DLSS-G 停插帧，ZZMI 的失焦处理清空按键边沿。Remielle 已在本局提交替换，采到的规则命中对应头发与翅膀。日志还记录过缺当前或历史姿态时走原模型，但该采样早于后续失焦，无法把人物回退或地图闪烁绑定到具体绘制。
- **CPU 与显存。** 第二局自 Remielle 首次提交起到切换前的 89 个 ZZMI CPU 源帧样本，中位数 9.21 ms，P95 22.94 ms。这是多线程钩子耗时累计。单次蒙皮提交准备最高记录 48.30 ms。现有日志缺少进程显存用量曲线，无法判定显存泄漏。
- **截图失焦，PID `94560`。** 15:26:23，已部署的 `F2206B25` 在实机拦截空 PCL 令牌后继续运行。15:27:40.741 最后一次失焦，Streamline 关闭插帧并把最大帧延迟从 6 降到 1，之后仍有成功的 Present。15:27:42.645 最后一次成功 Present，15:27:43.904 记录驱动错误 153。游戏在映射 D3D12 时间戳查询缓冲区时收到 `0x887A0005`，设备原因仍为 `0x887A0006`。本局之前两次失焦均恢复。缺少 DRED 和故障队列证据，暂无法归因到截图、FG 或 Remielle。Remielle 首次替换后 55 个 ZZMI CPU 样本中位数 7.49 ms，P95 23.14 ms，另有一笔蒙皮准备 64.01 ms。[当局证据](../build/zzmi-crashes-20261123/runtime-94560.txt)

## 可执行的包

```ini
[ResourceIndices]
type = Buffer
format = R32_UINT
filename = body.ib

[ResourceVertices]
type = Buffer
stride = 40
filename = body.buf

[TextureOverrideBody]
hash = 12345678
match_first_index = 0
match_index_count = 300
handling = skip
ib = ResourceIndices
vb0 = ResourceVertices
drawindexed = 300, 0, 0
```

示例中的哈希、原始绘制范围、文件、步长及替换绘制范围必须换成目标部件的真实值。`hash` 是原生 **IB 视图**的 ProjectBunny DXIA CRC32C，不是 `.ib` 的文件校验和。IB 支持 `R16_UINT` / `R32_UINT`；VB 支持 `vb0` 到 `vb7`。一个覆盖可按原顺序换绑缓冲、多次 `drawindexed`，或 `drawindexed = auto` 绘制整个已绑定替换 IB。未改动的游戏管线、材质和其它顶点槽继续使用原绑定。绘制完成后恢复被改动的 IA 槽。

当前覆盖在 **DIRECT 列表、单实例、首实例为 0** 的 `DrawIndexedInstanced` 上生效。独立缓冲支持 `CreateCommittedResource` 以及设备支持的 `1/2/3` 版本。`CreatePlacedResource` 及 `1/2` 版本创建的缓冲可采样和临时隐藏，不接受 MOD 网格或材质替换；地址重叠则连身份也不推断。reserved 缓冲、未知视图、重叠规则及不能区分的同规格缓冲不替换。通用自定义着色器、计算蒙皮、间接绘制和 bundle 内绘制尚未实现。原始索引范围用于匹配，替换索引范围按替换 IB、VB 的实际文件字节校验。

### 在原模型或替换网格上换材质

按真实原生 IB 和绘制范围命中后，`ps-tN` 可以指向包内 DDS 或用 `ref` 赋值的贴图别名。只换材质时**不要写 `handling=skip` 或显式 draw**：F6 用原参数绘制一次，再恢复游戏绑定。换网格时，可在有序的 `drawindexed` 之前给它指定材质。

```ini
[ResourceColor]
filename = color.dds
[ResourceMask]
filename = mask.dds
[TextureOverrideBodyMaterial]
hash = 12345678
match_first_index = 0
match_index_count = 300
ps-t4 = ResourceColor
ps-t5 = ResourceMask
```

这里 `t4/t5` 只是示例，并非 Phoenix 的游戏槽位。支持单层 2D、有完整声明 mip 的 typed DDS，包括 BC1–7 及 sRGB；文件在包准备时上传一次，真实复制 fence 完成后才启用。可用槽为寄存器空间 0 的 `ps-t0..15`。目前要求已观测的图形根签名中，非采样器的描述符表都是像素阶段专用、寄存器及表偏移连续的 SRV 表，且**所有这些槽**都由包提供，并由实际 PS 反射确认为浮点 `Texture2D`。采样器、根常量和根描述符保留。绑定使用包专有的描述符堆，不覆写游戏描述符。绘制后恢复图形、计算的原堆和已绑定的根表。

直接索引堆、缺槽/混合表、无法反射的着色器以及没有观察到创建的 PSO 不替换，会累计“材质绑定无法确认”。F6 可从传统图形管线、可解析的管线流，以及从已观察到的管线库加载图形或流式管线时取得描述；不支持的流子对象、缺失的反射或创建历史均不猜测。SM6 反射可使用进程已加载的 `dxcompiler.dll`，不会为加载 MOD 搜索或加载外部 DLL。这项支持不是自动执行 Rocket 的 SlotFix。

### 用按键切换部件

沿用上例的资源声明，把覆盖替换成如下片段。初始为替换网格；F6 依次切到隐藏、游戏原模型、替换网格。热键由包声明，不是加载器硬编码。

```ini
[Constants]
global persist $outfit = 0

[KeyOutfit]
key = no_modifiers F6
type = cycle
$outfit = 0, 1, 2

[TextureOverrideBody]
hash = 12345678
match_first_index = 0
match_index_count = 300
if $outfit != 2
    handling = skip
    if $outfit == 0
        run = CommandListBody
    endif
endif

[CommandListBody]
ib = ResourceIndices
vb0 = ResourceVertices
drawindexed = auto
```

条件、算术、组合键和 `run` 复用公共 MI 解释器。只接受包变量、常量以及已由原生入口限定的 `DRAW_TYPE`、`INSTANCE_COUNT`、`FIRST_INSTANCE`；不猜逐绘制数据。支持一次覆盖内的材质别名，不执行 draw 内变量写入、跨绘制别名写回或 POST 效果。输入只接受源窗口的键盘快照；菜单打开、失焦和按住不重复切换。声明 `persist` 的变量保存在 F6 的独立 `GIMI/ZZZ/persist-dx12-v1.ini`，不覆盖 DX11 或作者的 INI。

源 Present 只在变量变化时重新计算整张绘制表；每次列表开始录制时固定该版本。若新分支越界，今后开始录制的列表保留游戏原画，状态栏给出文件与行号；按键切回合法组合即可恢复。已录好的列表不因切换而改写。GPU 缓冲只上传一次，仍由实际执行队列及分配器的 fence 退休。

## 验证与来源

- `tools/tests/Test-ZzmiPhoenixMaterials.ps1 -PhoenixIni <Phoenix.ini>`：从作者目录复制 Body A 四张 8192×4096 BC7 DDS 并核对 SHA256。WARP 实际采样与独立 Pillow 解码、sRGB 转线性结果对照（容许一个 8-bit 色阶），不会改原包。测试槽位、渲染器和坐标由宿主提供。
- 绑定及恢复遵循 [D3D12 描述符堆切换与表失效规则](https://learn.microsoft.com/windows/win32/direct3d12/setting-descriptor-heaps)；物理 DLL 宿主在材质替换后验证相邻游戏绘制和计算 Dispatch 的读回，WARP 另验缺槽回退和旧列表在第二条队列重放。

- `tools/tests/Run-CommonCoreTests.ps1 -SuiteName ZzmiDx12MeshWarp -SkipSharedRegression`：WARP 验证命中、相邻原画、双队列延迟重放、菜单/窗口/焦点屏蔽、按住不重复、隐藏、越界组合回退与恢复、持久化重开及身份采样。
- `tools/tests/Test-ZzmiDx12Phoenix.ps1 -PhoenixIni <Phoenix.ini>`：只读取原包。提取 Body D 的有序条件命令，逐文件核对未改的 R32 索引和步长 40 的位置流；宿主提供身份、测试按键、诊断投影。三种组合与独立直接绘制的 192×160 RGBA 参考逐字节相同，着色像素依次为 5,544、5,530、14。没有把替换网格的 CRC 当作角色原始身份。
- 同一脚本还读取未改的 `PhoenixBodyBlend.buf`，用离屏宿主的顶点着色器和两套骨骼平移做 A→B→A 姿态对照。实际替换经过位置和混合流，CPU 独立按每个顶点的权重求参考结果。这个测试验证原包数据和当前姿态的传递，不说明游戏也从相同的 `vs-b2` 提供矩阵。
- `tools/tests/Test-ZzmiDx12.ps1`：在隔离目录用物理设备加载编译出的 F6 DLL，经原生设备、交换链、配置和 Present 入口绘制。不改变启动器、Rocket 或用户游戏配置；测试宿主不是游戏。
- [ProjectBunny 静态模型包示例](https://github.com/StarBobis/ProjectBunny/blob/635704fc2f4cbdb2c34753a0f5198594eefe8985/usage/dx12/recipes.md)及[解析后的 IA 身份算法](https://github.com/StarBobis/ProjectBunny/blob/635704fc2f4cbdb2c34753a0f5198594eefe8985/src/DirectX12/Tracking/DX12ResourceContentHashing.cpp)是格式参考，不使用其 DLL 或启动器。
- Rocket 的 Phoenix 属于 DX11 ZZMI 1.52，原包需要角色纹理、蒙皮和 TTLib 等宿主行为。菲欧妮实机用「临时隐藏此组」分别隐藏了蝴蝶结和翅膀。两组具有相同的原生 IB 哈希和 Body D 绘制范围；不要用结果表顺序或 VB4 掩码给它们固定命名。这验证的是隐藏，不是替换网格、游戏材质槽或蒙皮。[当局采样与原包对照](F6-MI-SRMI-ZZMI-HANDOFF-20261121.md)
