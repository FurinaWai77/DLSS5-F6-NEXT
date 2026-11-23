# TAA：星铁源尺寸 NR 与绝区零取证接续（2026-11-16）

## 当前交付

2026-11-16 **18:52:39 +08:00** 已通过既有 `Deploy-F6.ps1 -BuildId local/F6-ASI` 原位覆盖；没有创建新包或切换运行库。最终 DLL **CF0D886034CEDD46D326820C0253967FEF44DCCF9209211A07C1CF3856259197**，**33,035,264 B**，mtime UTC `2026-11-16T10:49:25.9545171Z`。

部署路径：`D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/OptiScaler/local/F6-ASI/OptiScaler.dll`。FileId `0x000000000000000000020000001b42ff`、4个硬链接保持，无 `.next`；部署前即时重新固定的12项配置/核心文件SHA保持。未改启动器选择、profiles、数据库或桥；未操作游戏。安装字节已核对，**游戏实际加载内容、画面与性能尚未验收**。

证据根：`build/taa-zzz-adapt-20261116/`；`delivery/deployment-before.json`、`deployment.json`、`deployment-verified.json`保存完整部署回执。当前OptiScaler C/C++/shader/project文件1231项清单在 `delivery/source-manifest.json`，部署前核对0漂移。共享dirty树patch与本轮关键源码在 `delivery/shared-tree.patch`、`delivery/source-final/`；此前分阶段baseline保留，不重置并行修改。

## 星铁 0.6：已证实的断链与修复

固定PID43228完整日志位于 `starrail-43228/OptiScaler.log`，SHA256 `2ABF6B18304058FB4A60099FA7497FB5572E6EB08B1B6A9446DD1014952A0A1C`。本局末次为 **14100 matches / attempts / current_outputs，copied_back=true**。0.6对应 **1536×960→1536×960** 的同尺寸DLAA，随后游戏放大到2560×1600；不是1536→2560的SR契约，未擅自更改游戏尺寸。调用/回写存在不能证明用户所述边缘抗锯齿观感正确。

NR旧路线用Present的2560×1600要求1536×960 guides，导致 `hasDepth=false`、direct scene拒绝，fresh fallback不断reset。现在TAA成功SR输出通过typed同步 `TaaSourceOutput::Scope` 选择实际DX11-w-DX12 source-output路线：同context/params/handle/四输入输出/request，匹配实际backend和bridge generation，再在同一recording执行源尺寸NR/细节历史。现有queue/fence同步后才CopyBack/发布，Present与FG不重复运行NR模型。保留普通NGX生命周期；没有新增崩铁对象池。

没有放松Late的尺寸检查或GPU退休条件。native DX11保持既有行为，本轮源尺寸NR修复针对实际DX11-w-DX12路线；DX12/Vulkan未宣称游戏验收。

颜色回执从全局成功计数改为实际写入追踪：LUT、Hold、crop、resolve/copy写源目标均记录mutation。后续encode/model失败只能发布 `Modified`，不再伪装 `Original`；保留depth/MV资格，FG拒绝误用pre-NR HUDless。只有完成NR合成才签 `NrWritten`。

独立只读复核未发现可证实的motion符号/单位、jitter或scale错误。camera cut仍缺显式游戏信号；不猜阈值reset。**抗锯齿视觉问题的根因仍未知**，恒灰/零运动宿主不能证明移动斜边、细线或时序稳定性。

## 绝区零：已完成的适配基础与缺证

PID33600真实主resolve `PS-B12FF59247A26796`，4668 B，SHA256 `E801EE77421186D363AF5AB55E3F108E3A8247D484FA13AB61AD4CCFF280F8AC`。完整字节身份只授诊断observation，不生成可执行recipe。真实角色为t0深度、t1 packed motion/mask、t2当前颜色、t3历史、t4 classification；t4不是previous depth。

真实程序按中心/对角max-depth选motion tap，packed运动非线性解码，并以 `cb0[167].x` 条件归零；依据motion alpha/derivatives逐像素应用 `cb0[140].zw` current偏移。该偏移不能当统一raster jitter。结构化early return的所有输出分量已按出口求交，ret后伪写不参与证明；保留原draw的MRT/history/DS副作用。

新版对该精确程序采same-draw SRV/sampler/MRT/DS/viewport/scissor、CB已知mask/write serial/constant epoch及关联场景producer PS/VS。**尚缺新局CB0[138–140]/[167]与同owner场景投影证据，运动是否含jitter、实际raster jitter及cut/reset尚未闭合，所以绝区零仍不授权TAA→DLSS替换。** 不套用星铁矩阵，不单纯删除拒绝条件。

## 晚切换尺寸采集

保留首次0/5/15/30秒每段8个源帧、35秒截止。前300秒内允许检测typed颜色尺寸变化并触发最多两次补采，每次2秒、8个源帧；300秒是触发期限，已触发窗口可再完成2秒。尺寸需相邻Present确认；缺失/歧义会打断连续性。仅成功入队更新已采尺寸基线；GPU数据不是由这些CPU状态授权退休。

epoch切换清理watch/window，不重置temporal/raster各8MiB累计预算，异步队列仍有16MiB上限。checkpoint按epoch区分；普通资源ping-pong不触发。修复曾取first recipe误选深度槽的问题，过滤实际typed color。

晚切换夹具同时重建depth/motion/color，保留生产中严格尺寸一致检查。旧失败记录保留：final3错取深度，final4首次夹具只改颜色导致guide不一致；纠正夹具后及最终产品均通过。

## 验证

- Release最终构建exit0，31秒：`product-build-delivery.log`。
- 最终源码定向：TaaSourceOutput48、TaaAutomaticWarp235、TaaShaderAnalysis52、NrColourTransaction26、FgColourJoin通过；`targeted-delivery.log`。共享回归在本轮此前独立通过，见 `shared-regression.log`；未宣称最终重新跑全套公共套件。
- 最终实际StarRail/ZZZ DXBC重放 **62 checks**：`delivery/real-shader-replay.log`。ZZZ仍无recipe，错误hash/改字节被拒绝。
- 最终实际DLL DX11-w-DX12 **4/4**：source NR、upscale、unsupported、晚尺寸切换；native DX11 **3/3**：pixel、upscale、unsupported。见 `host-delivery-dlss12/receipt.json`、`host-delivery-native/receipt.json`。未重测native vendor Shutdown1历史问题。
- source NR宿主源256×256、Present427×427；实际depth/MV非零、同recording/有序queue。18帧SR回写，第二次model起feedbackActive/HistoryUsable/Recorded/Published=true、reset=false，无fresh fallback。NR已签写回不等于每帧都跑模型，不推断显示FPS。
- 晚切换PID32328：初始四段scene记录6/8/8/8，35秒后256→154→256两次各7条关联scene证据，epoch1/2，累计48份temporal，无epoch3；原颜色139/139及auxiliary139/139保持。
- 两个本主会话新建Sol high只读审计，复核game语义/输入和capture/source receipt，最终无具体P1/P2阻断；不把审计当游戏通过。

## 用户手动新局后的接续

星铁保持用户0.6配置，读取新PID的实际加载/日志身份，检查 `stage=sr-output same_recording=true`、实际modelDepth/modelMV、连续feedback历史与reset；分别验收边缘抗锯齿和NR细节。绝区零新局核对B12 same-draw常量与producer投影闭包后继续实现motion/jitter，当前仍为诊断。仅用户启动/操作/退出游戏；无新局时不拿旧PID、安装hash或宿主代替加载/画面证明。性能优化仍是此前只读候选，未测出本版帧率或延迟改善。
