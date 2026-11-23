# F6 交给 Astra：原神延迟、NR 残影与调试预览（2026-11-16）

## 可直接转交的任务

请在 `D:/CODE/DLSS5_NEXT-workers/f6-rewrite` 接手，先读本仓库 AGENTS.md、README.md、docs/CURRENT-STATE.md、docs/F6-HANDOFF.md。用户最新反馈：“嗯没啥问题了，看看目前的延迟情况，还有nr的残影，nr调试看不到东西好像”。本轮整体可用性由用户认可；优先修通 NR 预览与采样可观测性，分离 NR 残影来源，再调查延迟长尾。旧持续反馈切换后永久卡死已修，本局没有再现，勿把仍在推进的 pending3 当同一个故障。

当前代码已包含上一轮 owner 真实退休、raw copy allocator/texture 分离与 reader GPU Wait、桥默认关闭同步像素读回。不要恢复这些旧实现或盲目去掉同步。用户自行转交本报告；本轮未向 Astra 发送资料，没有修改产品源码、配置、profiles、数据库或构建选择，没有构建/部署，也没有查询或控制游戏进程。

## 最新证据与身份

- Session：`20261116-200613_YuanShen_39776`，PID39776，t0=2026-11-16 20:06:12.845+08:00；日志范围约20:06:13–20:08:18。本报告中的“本局”均指它。
- 冻结证据：`build/genshin-astra-handoff-39776-20261116/`。session11项复制前后 size/mtime 均稳定。日志为 `session/opti-configured-784CEF0274B47D8E-OptiScaler.log`，11,331,536B／110,306行，SHA256 `CAE57DD58DB6275B5D2A02ECEB1FB48479A4D84DCBE00A8E0A5F5A73AC9CFF2D`。
- F6 startup报告commit `e9c1d0e`；当前磁盘F6为 `A6950905242A4C9785F91ABB343E2F0D87507300AA9C7C8DCC2B0818E5BF28F4`／33,043,968B，桥为 `9A129782601BE5B182BE45D03FD1FFC13F3B890DF6A1F45B1D33AA190A08C5C7`／1,195,520B，mtime均早于session。没有测量loaded-memory SHA，磁盘与commit不能独自证明加载字节。
- 启动器session仍指向旧桥路径且bridge条目miss。已另从实际candidate路径冻结 `bridge.log`，其startup明确active pid39776，不能把旧session路径当当前桥事实。桥日志在20:06:44.365结束且末行截断，不能用其末尾缺少记录证明后续Evaluate未执行。
- 当前配置：SR为DX11-w-DX12（dlss_12）；NR开启、FinishedPicture、VitEvery=1；FG开启。只有请求/调用证据，没有显示输出帧数或输入到显示测量。没有更改这些设置。
- 自动解析结果 `run-evidence.json`，汇总 `analysis-summary.json`，原session与bridge SHA清单及当前磁盘身份均在同一目录。

## 1. 延迟仍有长尾，NR GPU成本仍高

Reflex152行按frame去重后147份，重复5份。下表仅为日志采样，P95沿用既有解析器的排序索引floor(n×0.95)。

| 指标 | 本局PID39776 | 上局PID728 |
|---|---:|---:|
| Reflex report range中位 |70.705ms|73.995ms|
| P95 |128.846ms|123.360ms|
| 最大 |183.935ms|247.718ms|
| range超过100ms |32/147，21.77%|73/364，20.05%|
| NR GPU total中位 |33.9866ms，27样本|31.3989ms，69样本|
| NR模型中位 |28.7713ms|29.8660ms|
| NR history中位 |4.4134ms|后期反馈大多已停，不能直接比较|

本局Reflex queue→GPU start中位15.896ms、P95 57.025ms、max86.529ms；GPU span中位53.238ms，active中位49.522ms。Reflex range不是点击到显示延迟，simulation/submit/present端点归属及physical queue/display owner仍未知。最大报告在57474行：frame281，183.935ms=report→queue45.400+queue→GPU73.535+GPU span65.000+post0；不能归因为183.9ms NR，也不能忽略最前45.4ms。frame281重复回报约2秒，不能算四个长尾事件。

NR27份partition由dispatch1持续到1536，单recording内分段互斥；最后109186行仍为total35.4970/model29.9305/history4.4820ms。模型是主要已观察成本，history恢复后又增加约4.4ms。elapsed仍可能包含竞争，不等同独占算力。

旧类长复制等待本局未再记录：`copyAllocatorCpuWait`和`dx11CopyOrResolve`阈值span均0条。58367行唯一interopCopyInclusive=25.133ms；110266行累计6950calls/ge20=1/ge50=0/sampleDrops=0。观察器本身coverageComplete=false、阈值/预算限频，因此不能声称“所有复制零等待”。

Reflex Sleep17个样本中位38.7813ms、max44.3006ms；source pacing SDK22样本中位0.70175ms、max47.2604ms。72481行Sleep44.3006包含在Present tail44.3110中；53051行SDK47.2604而Sleep仅.0026，等待位置会变化。FG Present嵌在interop Present内。不得将这些CPU中位、NR GPU与Reflex range相加，也不要仅凭等待长就删除Reflex pacing。

两局场景、时长、样本数与历史工作不同，本局还有feature代次切换。因此只能确认旧复制长等待在日志中不再出现、反馈恢复；不能按两局中位差宣称端到端延迟改善或回归。下一步需要同场景、相同设置的用户手动对照，并把同报告的队列端点、同recording的GPU分段与CPU等待分别归属。真正SR GPU成本、显示FG帧数与输入到显示仍未测得。

## 2. NR残影仍待分层定位，持续反馈已在推进

本局46225/73323/96345行分别对应dispatch3/600/1200：active、historyUsable、recorded、published、queueOrdered均true，feedbackSource从3→317→917，pending保持3。未检出旧原因`recording-awaits-completion-and-reset`。59441–59442行feature1000000→1000001并重新从source1开始；dispatch是全局模型序号，feedbackSource是当前来源序号，不能拿1200−917推算283帧延迟。

本局证明管线在采样点推进，不证明像素非零历史贡献、运动重投影或残影正确性。没有检查本局截图/视频，因此NR模型原始输出、长细节携带、最终短期稳定与FG残影的具体责任层仍未知。

本局调查参数：duration262ms、maxAge561ms、strength0.95、depthTolerance.058、colourTolerance.055、motionTolerance1.9、stability223ms、floor1、clamp.041。它们是调查输入，不是已证明根因；本轮未代用户调参。

代码入口：

- `OptiScaler/shaders/dlssnr/DlssNr_Dx12.cpp:6128`：完整模型答案、旧细节链与独立持续反馈的分层。
- `OptiScaler/shaders/dlssnr/DlssNr_DetailHistory.inl:503`：mode24融合输出。
- `OptiScaler/shaders/dlssnr/precompile/dlssnr_detail_history.hlsli:299`：长细节的残差/出生指纹、深度/运动/结构/年龄/强度门槛。
- 同文件`:402`的独立最终稳定。floor1只在实际运动/深度对应通过后影响软权重；无效运动、越界或跨表面仍硬拒绝。不能因floor1断言无效guide也融合。菜单`GuideDiagnosticsMenu.cpp:248`的“不可信时仍…”文案比当前硬拒绝语义宽，可随调试可用性一起校准。

Astra应先让“当前NR（模型域）／融合结果（模型域）／最终稳定权重”能实际显示或导出，比较同源帧raw、模型结果、长细节、稳定结果及真实FG输出；这样再判断轮廓、遮挡、背景深度变化和运动残影，避免以关闭功能作为最终修复。保留真实queue/fence/Reset所有权和各backend语义。

## 3. NR调试看不到内容：配置生效，但具体断点未知

保存配置GuidePreview=2，是**NR输入颜色**，显示编码后的actual passInput，不是NR输出残影图。当前调试窗口自身没有ImGui::Image，预览走实际全屏输出；失败状态在“预览详情／离线双帧”折叠项。用户期待窗口内图片可能造成认知差异，但这不能替代现场根因。冻结日志中Preview/preview=/F6 NR depth orientation均0条，没有采样→发布→显示收据，不能断言用户未开启或NR未执行。

最短调用链与应补的观测点：

1. `OptiScaler/menu/GuideDiagnosticsMenu.cpp:41`、`:396`、`:426`：配置→PreviewDemand、模式映射、可见状态。每帧细节检查器在`:273`。
2. `OptiScaler/shaders/dlssnr/DlssNr_Dx12.cpp:5837`：仅pass0且IndependentCommands时捕获actual passInput。
3. `OptiScaler/runtime/GuidePreview.inl:254`、`:315`：三槽/约30Hz、冻结、锁/槽忙、DIRECT recording、source非零、有效资源/rect、设备和格式；多条返回false没有完整原因记录。
4. 同文件`:147`–`:175`：实际producer fence完成且该recording成功Reset后才能publish。
5. `OptiScaler/menu/menu_overlay_dx.cpp:1504`、`:1275`：物理输出调用者提供waitForOutputMenu或NoFG才允许sealedPreviewOutput；未seal拒显。
6. `OptiScaler/menu/PreviewOutputCache.h:89`、`:111`：DrawPreview，实际提交后NoteDisplayed，输出仅RGBA/BGRA8 SDR，其他格式明确拒绝。

优先给同一source/epoch/serial补充TryBeginSample/TryRecord成功数、fence/Reset闭合、publish、sealedPreviewOutput、DrawPreview/NoteSubmitted/Displayed及稳定失败原因，让用户直接看到当前停在哪一步。不得删除fence/Reset/设备/物理输出门槛来“修亮”，也不要在热路径加同步回读。

## 4. 其他未闭环事项

本局SR前滤镜4个限频决定仍为`color-transfer-unknown-or-hdr`，output original、techniques0（45963行至103388行）。真实transfer未认证，SR前滤镜仍未生效；结构角色匹配不等于颜色编码已证明，不手工猜绑定、motion编码或强行解锁。外部桥在`D:/CODE/DLSS5_NEXT-workers/Neo-FSR-Bridge`，已有FSR联合交付资料。

README/AGENTS还记录以下未验收问题，本局未逐项复测，勿标成“本局全部复现”：FG残影、HUDless无效、FG略排队、NR细节跨深度污染/背景差、SR与NR细节成本高、帧计时不含FG且无帧数、Reflex把模拟/排队错计首项。绝区零TAA替换也仍未闭环，详见并行维护文档。本次Astra首要范围是原神延迟/NR残影/调试预览。

## 交接操作约束与已完成项

游戏启动、场景操作、开关/参数、退出均由用户；不查游戏进程、不启停游戏或操作桌面。不改启动器选择、数据库或profiles。必要部署只原位覆盖既有DLL保硬链接，实际占用才写.next，不创建新安装包/runtime。公共接口兼顾DX11/DX12/DX11-w-DX12/Vulkan/Vulkan-w-DX12。不得以CPU返回、ACK或其他对象fence代替实际GPU退休，不重新引入已废弃的内部原神捕获链或崩铁SR池。

上一轮A695+9A已有最终实际DLL6例、联合4例、桥104/93/69及owner/reader WARP/负控通过，部署回执在`build/genshin-latency-feedback-728-20261116/`；没有新的实现变动或具体缺口时无需重复全矩阵。本次只冻结并分析日志、复核源码和生成交接，不继续写修复或部署，便于Astra接管。
