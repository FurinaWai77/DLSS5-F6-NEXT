# 原神 NR 时域降噪与可观测预览（2026-11-16）

## 任务与当前边界

执行 [Astra 交接](F6-ASTRA-HANDOFF-20261116.md)，并纳入用户最新反馈：原神 NR 模型严重闪烁、噪点，转视角发白，必须使用很大的最终历史稳定才能压制。代码由主会话修改；Sol high 子智能体只读调查源码、冻结日志、论文与独立复核。未修改用户参数、启动器选择、数据库、profiles 或桥，未查询、启动、操作或退出游戏。

本轮针对可确定的算法偏差、模型指南采样契约与预览断点实施修正，不把源码机制候选当作已证实的游戏根因。游戏内闪烁、转视角发白、细节跟随、遮挡残影和性能均须用户手动新局验收。保留 SR／NR／FG 与 Vulkan 原生、Vulkan-w-DX12 链路，不以关闭功能或降低稳定参数作为修复。

证据目录：`build/nr-temporal-preview-20261116/`。初始 dirty 内容、patch、2134 项输入清单与安装身份位于 `baseline/`，最终输入、patch、dirty／untracked 源码副本位于 `source-final/`。本轮不创建提交，不覆盖或回退并行代码。

## 降噪实现

### 有符号残差估计替换逐通道峰值保留

原长保留按 RGB 通道挑选同号更强残差，会把偶发模型亮峰保留下来，并让不同通道来自不同时间。现在使用 `当帧完整模型 − 当帧 raw` 的有符号向量均值，同一标量限制历史向量，避免峰值选择偏差和逐通道换色。raw 始终取当前帧，不平均游戏整帧。

持续保留的原出生颜色与最老年龄继续随其 ancestry 搬运；不把相邻 raw 替代出生指纹，不靠滚动参考续命。深度、实际运动、逐正权重 footprint、局部运动连续性、结构与源时间均保留拒绝门槛。显示权重受强度、时间与寿命限制；保存的均值不每帧重复乘强度，避免持续衰减后周期性重生。

### 双时间尺度、观察能量与历史整形

最终稳定不再对已长保留的答案串联平滑。它读取新鲜模型残差，维护快速响应均值及独立慢均值；RGB 二阶矩由未过滤的新鲜观察更新，等亮度色噪声也可被测到。慢历史围绕快速均值按统计方差整形，最后将两个先验一次性融合到显示答案。独立慢状态不保存最终融合答案，防止快速先验反复反馈而偷改慢时间常数。

启动阶段用既有源时间／保守平均滞后限制旧权重，恒定源间隔时先按有效样本累积，避免首帧噪声因较大时间常数长期染色。没有新增帧数时钟，FG 帧不计作 NR 新源。`最终历史稳定时间` 仍为 0～2000 ms 的时间常数与独立慢状态保守平均滞后上限。`稳定变化容差` 是稳态历史整形范围下限，可由真实噪声统计放宽，不再被误述为最终像素修正的硬上限。

低可信 floor 只作用于有效运动与同表面深度对应后的软可信度；无效 guide、越界、跨表面、源断链、未完成资源仍拒绝。真实相邻 raw 外观阶跃可立即回到当帧模型答案，同时重置长／短估计，不能用 floor 恢复旧长答案。

### 模型指南当前相位

冻结 PID39776 显示模型／颜色为 2560×1600，depth／motion 为 1536×960，`sceneModelGuides=false`、`sceneGuideGate=native-existing-guide-path`。源码只在 retained 路径准备当前相位，native 路径向模型提供的指南没有这一颜色网格对齐过程；历史 `NativeGuidePhase` 的地址修正不能替代模型输入修正。

满足原始来源、实际 queue、低分辨率非 jittered motion、当前 jitter、rect／format／scale 及已认证坐标约定的 native 路径，现在与 retained 路径共用已有 `PrepareSceneGuides`。仅模型 depth／motion 准备到当前颜色工作网格，motion 转为 work pixels、base=0、scale=1。历史继续保留自己的原始指南、单位与相位，不二次消 jitter。稳定契约变化才重置模型；正常逐帧 jitter 和 source ordinal 不进入重置 key。

phase 越界不给模型输出夹取边缘的假运动，深度与运动独立判有效，天空深度不应连带否定有效 motion。已准入但准备资源或调度失败时，恢复资源状态并保留当帧原画，下一次真实模型调用仍须 reset，不静默降回未对齐输入。Vulkan 与空间压缩路线不进入此新增能力。

这一修正消除了可确定的输入契约差异，但没有新局像素证据证明它是用户发白／闪烁的全部原因。

## 预览修复

- SourceOutput 的 DX11-w-DX12 caller 显式传递当次私有 DIRECT list。入口核对相同指针、非空和真实 DIRECT 类型后，仅授予预览录制能力，不伪造 `IndependentCommands`／`FinishedPicture`，不改变模型或历史权限。
- “当前 NR”在完整模型成功后、任何历史修改之前直接采样；“融合结果”在历史后直接采样。两图不再依赖历史可用，也不为显示额外运行历史 shader；分辨率使用真实模型尺寸。
- 采样与输出原因分开保留，窗口始终显示，不藏在折叠项。UI 明确图像为全屏背景；`GuidePreview=2` 是 NR 输入，不是模型输出。
- `F6 preview`／`F6 preview slot` 从公共 Present 侧限频记录，覆盖 NR 关闭、FG 单独预览及模型早退；同 serial/revision/source/epoch 关联 recording/list/queue/fence target/completed 与 slot 状态。
- 计数为进程累计：尝试、预约、录制、提交、真实 GPU 完成、成功 Reset、发布、获取、绘制、输出提交与限频／锁忙／槽忙。未提交而 Reset 丢弃不算 GPU 完成；输出已提交不冒充 scanout 或实际显示 FPS。
- 原 owner queue／fence 与成功 Reset、设备身份、快照 revision、SDK 输入 seal 后的物理输出限制均保留。无新增热路径 CPU 读回或同步等待。

使用方法见 [输入预览与诊断](F6-GUIDE-DIAGNOSTICS.md)。对比 raw、当前 NR、融合结果与稳定权重，先区分模型本身闪烁、历史偏差与 FG 残影；不要仅凭旧日志中没有 Preview 字符串认定未采样。

## 显存与开销

最终稳定复用既有 9 张历史纹理中的槽位，raw RGB 与观察二阶矩改用 RGBA32F，不新增历史纹理；关闭稳定时不分配其 4 张额外状态纹理。512 MiB 历史准入预算和真实退休条件不变。

本机同描述符 `GetResourceAllocationInfo` 查询：2560×1600 的 5 张 RGBA16F＋4 张 RGBA32F 共 **443,023,360 B＝422.5 MiB**，其中含布局／64 KiB 对齐开销。相对旧原神 RGBA8 raw 路径增加 97.5 MiB，预算余 89.5 MiB，旧资源尚未退休也要计入。pending=3 是录制记录，不是三套纹理。

native 模型准备的 R32 depth＋RG32 motion 另占 **51,118,080 B＝48.75 MiB**，不属于该局部历史预算；两类合计 471.25 MiB，不是整个 NR 或游戏显存。模型准备多一个 GPU pass，统计读写也有成本，不能声称本版降延迟或更快；直接颜色预览省去原本仅为显示重算的历史调度。

## 延迟调查结论

继续使用已固定 PID39776，不读取旧 PID 为当前加载背书：147 份去重 Reflex report range 中位 70.705 ms、P95 128.846 ms、最大 183.935 ms，32 份超过 100 ms。最大 frame281 为 report→queue 45.400＋queue→GPU 73.535＋GPU span 65.000 ms，不是 183.9 ms NR。

27 份 NR 同 recording 分段中位 total **33.9866 ms**、model **28.7713 ms**、history **4.4134 ms**。这些是包含竞争的 elapsed，不是独占成本；history 分段也不能直接当净历史开销。源 pacing、Reflex Sleep 和 Present tail 有嵌套，不能相加。真实 SR GPU 独占成本、物理 FG 帧数、点击到显示与 post-GPU 尾部归属仍未知。

本轮不删除 Reflex pacing、writer／reader wait 或退休同步，不用两局不同场景的中位数差证明改进。新降噪的游戏开销和新局长尾须另测；仍以模型为主要已观察成本。

## 研究来源与采用边界

Sol 只读实际查阅以下原始来源：

1. [SVGF，Schied 等，2017，NVIDIA 官方论文页](https://research.nvidia.com/labs/rtr/publication/schied2017spatiotemporal/)：时间累积与时空方差指导分层滤波。F6 借鉴统计可信度原则，不复制小波管线；生成式 NR 的有偏残差不是无偏路径追踪样本。
2. [NVIDIA NRD RELAX HistoryClamping shader](https://github.com/NVIDIA-RTX/NRD/blob/master/Shaders/RELAX_HistoryClamping.cs.hlsl)：快速历史邻域一／二阶矩整形慢历史。F6 使用独立实现的 signed RGB 残差统计，不宣称等价于 RELAX 的 5×5 YCoCg 光照统计，也不导入 SDK。
3. [AMD FSR2 官方文档](https://github.com/GPUOpen-Effects/FidelityFX-FSR2/blob/master/README.md#reproject--accumulate)：重投影、当前包围盒、遮挡与 jittered sample position 的一致性。它支持检查采样坐标契约，不能证明本游戏模型缺少显式 phase 就一定故障。
4. [NRD 许可证](https://github.com/NVIDIA-RTX/NRD/blob/master/LICENSE.txt)：当前文件为 NVIDIA RTX SDKs LICENSE，非 MIT；本轮无第三方 SDK 源码复制或新依赖。

## 最终验证与部署

固定最终 DLL：SHA256 **F036E363553817CD10640D3B0A3E51D34C7C8180EDCB51AB6FBEF9251C1BECD8**，**33,085,440 B**，mtime UTC **2026-11-16T14:10:56.6083087Z**，位于 `artifact-final/OptiScaler.dll`。Release exit 0、约40秒；最终增量构建30 warnings／0 errors，包含既有继承 dominance、代码页、窄化、跨单元 atomic 对齐及 LIBCMT 警告，不宣称无警告。`delivery-inputs-before.json` 覆盖1890项，构建前后哈希观察0漂移；这不是独立干净 checkout。此前04F5／AE99中间构建与失败测试单独保留，不替代最终证据。

构建结束后的再次观察，编译产品输入仍0漂移；并行会话修改了未用于本次最终验证的 `tools/tests/Test-F6EvalReceipt.ps1`，单独记在 `post-build-drift.json`。未回退其改动，不将构建时与之后的整棵共享树笼统描述为零漂移。

并行21:37的3D728BC2交付八项修复完整保留：七个产品文件与其独立源码／本次构建输入SHA相同，`DlssNr_Dx12.cpp` 内 `Late::PrepareDirectEvaluation(sourceOutput)` 与首次成功 resolve 回执原逻辑保留。A695的owner退休、reader wait、allocator／texture分离也没有恢复旧实现。详见 `concurrent-fixes-preserved.json`，不将八文件全部描述为字节相同。

已完成的定向回归与共享尾部：

| 验证 | 实际证据与范围 |
| --- | --- |
| 16套定向公共回归＋shared regression | `regression-final.log` exit0；含FG handoff 32场景／1314检查、Bridge retirement 17场景／571检查、各错误队列／缺失wait／过早Reset mutation负控 |
| 最终历史运行时 | `delivery-lifecycle-preview.log`，19个独立进程场景，真实WARP queue/fence/Reset，shader seam不作模型画面证明 |
| 最终预览／菜单输出 | 同日志，1,318,475／998检查，另producer replay58；忙时重试导致检查数略浮动，包含同list authority、已提交与GPU完成区分、discarded recording、物理缓存提交与实际输出像素 |
| 模型guide CPU契约 | 201检查；source、phase、rect、format、motion单位、native认证与逐帧jitter不重置边界 |
| 生产HLSL像素与原缺陷负控 | 最终 `delivery-pixels/result.log` 为8383检查0失败，含零残差暗通道不能抹掉其它通道细节；`pixels-final.log` 保留此前8382检查及rolling-birth／adjacent-raw两类缺陷负控明确命中 |
| 最终嵌入DXIL实体GPU | `delivery-hardware-dxil.log`，NVIDIA vendor10DE/device28E0，finished-native与stability-native各329检查，真实生产DXIL＋FP16像素 |
| 最终实际DLL宿主 | `delivery-host-dlss12/receipt.json`、`delivery-host-native/receipt.json`，3＋3例均以F036E363运行，正常例18帧当前输出／辅助history，unsupported18帧原画；其中一个256×256源SR→真实NR，并非游戏动态画面 |
| Shader与Vulkan | 生产DXIL、SPIR-V与生成头成功；native Vulkan／Vulkan-w-DX12保持既有分支，未做新游戏验收 |

强噪声合成像素测试以FP16输出、±0.12交替亮度／等亮度色噪声、1.5秒最终稳定、floor1、clamp0.041，在第30～109帧计量。观察到噪声能量比 **0.000166～0.000371**，平均偏移约 **−0.00108～−0.00090**；真实raw阶跃仍立即采用当前模型。它证明fixture内不靠逐通道亮峰维持历史，不能把此数字当原神画面改善百分比。

2026-11-16 **22:17:23 +08** 已沿既有 `tools/runtime/Deploy-F6.ps1` **DEPLOYED_IN_PLACE**：从并行已部署3D728BC2原位更新到F036E363。目标为 `D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/OptiScaler/local/F6-ASI/OptiScaler.dll`，FileID **0x000000000000000000020000001b42ff**、4个硬链接保持，无.next，最终SHA／bytes核对通过。即时重新采集16项保护文件，部署前后SHA全部相同；桥仍 **9A129782601BE5B182BE45D03FD1FFC13F3B890DF6A1F45B1D33AA190A08C5C7**／1,195,520 B，身份不变。没有查游戏进程或修改其配置，回执 `deployment-verified.json`。

构建、离线像素／生命周期、部署、真实加载、游戏画面与性能分别验收：本轮前三项已完成，后三项待用户手动新局。现有 README／AGENTS 已知问题保留，崩铁全尺寸 SR、绝区零 TAA、HUDless、FG 残影及其帧计时不在本轮冒充完成。
