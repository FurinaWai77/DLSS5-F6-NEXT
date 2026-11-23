# TAA 输入源（实验）

## HDR 数值域、后处理回放与 FG 方向合版已部署（2026-11-17 08:02 +08）

当前 F6 **EE231043…／33,230,848 B** 已原位部署既有 `local/F6-ASI`，保留 D78D 的私有图形边界修复。修复直通颜色高于 1 时零残差仍改色的数值域问题，R11 的 NR 工作面使用 FP16；Auto 不从格式臆断 transfer。TAA 已准备 depth/MV 仍保留独立的深度行翻转、运动行翻转与 MV Y 符号设置。

五种实际后处理程序的独立 GPU oracle 共 40 组、3346 项通过；HDR 像素 648 项和同一 DLL 13 项宿主通过。两条 DX11 路线覆盖全尺寸回放、矩阵和多纹理后处理、输入间断后同实例恢复；source NR 长间断前后各 18 帧当前输出通过。共享回归仍有两个已在旧部署保存点复现的测试基线问题，未报完整全套通过。

**游戏内 Auto 色块、0.6 最终清晰度、FG 方向和绝区零 TAA／大世界挂起尚未验收。** 详见 [本轮合版报告](F6-TAA-FG-HDR-20261117.md)。下方为历史阶段。

## 历史：崩铁 TAA 全尺寸回放与 NGX 连续性修订已部署（2026-11-17 05:51 +08）

当前 F6 **580DC4D9…／33,222,144 B** 已原位部署既有 local/F6-ASI；原FileId／四条硬链接／16项即时保护SHA保持，无.next。在已装59B3基线上只合入本轮10项TAA修改，保留BeforeSR/FSR并行成果；冻结1904项源与37静态库，编译输入零漂移。

崩铁PID75672仍没有fullsize交付。实际PS6CA/VSF1CE剥离RDEF导致旧回放漏存CB与LUT，现从DXBC声明冻结资源并保留精确程序、当前常量、几何及EVENT认证。候选暂缺不再销毁NGX实例；有效当前输入恢复时reset，已学真实consumer尺寸独立于全局screen，消费者失败不降回低尺寸重建。

最终同一DLL **12/12实际宿主**、矩阵/声明负控**154项**及**10771项定向公共检查**通过，Release exit0。low continuity为1 Create/58 Evaluate/0 Release；fullsize仅真实256→427尺寸变化重建一次，之后同handle；NR长间断前后各18帧当前fullsize输出与恢复recording通过。完整共享回归显式跳过，既有编译警告保留。

**崩铁0.6游戏清晰度、技能期间及恢复画面、NR颜色和绝区零TAA/挂起仍待实机验收。** 本版没有新的游戏加载/内存SHA或性能证据；缺当前合法输入时保留实例但不使用旧帧Evaluate。详见[连续性与全尺寸报告](F6-STAR-RAIL-CONTINUITY-20261117.md)。下方为历史阶段。

## 历史：崩铁 NR 坐标与最终尺寸链路／绝区零挂起跟进已部署（2026-11-17 03:19 +08）

当前 F6 **5CEA5C6A…／33,176,064 B** 已原位部署既有 `local/F6-ASI`，FileId／四条硬链接／16项即时保护SHA保持，无 `.next`。基于ABDA隔离加入本轮33项修改，冻结1897项源；共享root的并行工作保留，用户配置、profiles、ASI、选择和游戏状态未改。

崩铁PID63092低分辨率SR正常但fullsize为0：旧consumer VS白名单现改为保序、无损字面量与实际几何认证，保留原后处理UV／shader及真实EVENT退休。TAA已准备的depth/MV不再重复native翻转，picture-aligned与optical-flow权限分开。绝区零PID55284的auto实际落FSR2且无current receipt，现按TAA创建身份和明确DX12 DLSS偏好解析后端；实际source-device后端绑定适配先建交换链时序。Shared DX11 guides交还改为运输契约，冻结方向贯穿预检/SetResource；null Map后继AV加入口保护。

最终DLL **20/20实际宿主**通过：DLSS 256→427，正常/反UV/真实后处理回放，source NR深度及反馈，StarRail.exe身份与当前显式dlss_12，原生DLSS、source/Present切换及绝区零packed恢复/负控。定向 **12547检查＋7组**通过，Release exit0；既有警告及完整公共runner旧基线异常单列。

**实机仍待验收：颜色首次翻转层尚未定位，崩铁0.6最终清晰度、绝区零TAA与大世界挂起尚未关闭。** DEVICE_HUNG发生在null Map AV之前，不能以入口修复证明挂起已治好。后续自然新局按本局PID/加载身份读取实际fullsize与ConsumerScope证据；FG已接纳运输与性能仍须实机。详见[本轮报告](F6-TAA-NR-ZZZ-20261117.md)。下方为历史状态。

## 历史：TAA 等待链回归修复已部署（2026-11-17 01:45 +08）

用户最新实测确认上一版仍失败：绝区零 PID57012 与崩铁 PID57688 均曾选中 ready 候选，但没有 TAA evaluate／consumer delivered。绝区零实际为 2544×1584 TAA 目标与 2560×1600 screen；旧版仅凭尺寸差无条件等待全尺寸 consumer，阻断了原本可用的同尺寸 SR。崩铁也卡在等待链，且任何 compute 调度都会取消整条 pending。

现已按 profile 明确输出路线：先保持当前目标的 SR 回写，观察到真实、完整的放大链后才在后续帧延后；每一帧仍独立认证资源、程序、覆盖与几何。无关 compute 只检查实际 UAV 写入，不再整链取消；不透明命令仍撤销。失败 Present 撤销观察权限但保留旧 context 身份，换设备恢复须正常退休旧 Session；provider 尺寸变化在改写输出纹理前判断。

当前 **ABDA7D82…／33,155,072 B** 已原位部署既有 local/F6-ASI，FileId／四条硬链接／16 项即时保护 SHA 保持，无 .next。最终实际 DLL 两 DX11 后端 **9＋8 例通过**；定向 **10672 检查＋7 组**通过，Release exit0。原生、DX11-w-DX12 两路线均覆盖 16 像素尺寸差、全尺寸回放、无关 compute、opaque 取消、packed 恢复与源 NR；SR→Present NR→SR 的切换前后各 18 帧连续正确。

**新的游戏加载、崩铁 0.6 清晰度／NR guides、绝区零 TAA 与稳定性／性能仍待用户手动新局验收。** PID57012 的 device hung／d3d11.dll AV 原因尚未证实；最终宿主通过不等于该崩溃已修。完整公共 runner 的旧基线脚本异常仍保留。详见[本轮报告](F6-TAA-REGRESSION-20261117.md)。下方为历史状态。

## 历史：崩铁全尺寸SR／绝区零TAA部署（2026-11-17 00:37 +08）

当前F6 **D7E49266…／33,145,344 B** 已原位部署至既有local/F6-ASI；FileId／四条硬链接／16项即时保护SHA保持，无.next。独立构建已合入前一F036的NR／预览修复；外部桥D970EADB…保持，未改配置、profiles、选择、数据库或游戏状态。

崩铁0.6旧路线的1536×960同尺寸DLAA已扩展为真实较大consumer驱动的全尺寸SR，保留原低TAA/history/MRT副作用及实际EVENT退休；静态VB失效后可非阻塞恢复。绝区零已接入实际AE相机与B12 resolve、packed motion、同owner jitter门。最终DLL两DX11后端 **4＋5例宿主通过**，含全尺寸像素、AE/B12恢复、source NR及SR/NR往返；定向10649检查和7组通过，Release exit0。完整公共runner受旧HEAD基线脚本异常阻断，不能报全套通过。

**本版游戏实际加载、0.6清晰度、NR深度/运动、绝区零TAA及性能仍待用户手动新局验收。** 完整身份、保存点、回执及边界见[本轮报告](F6-TAA-FULLSIZE-ZZZ-20261117.md)。下方部署与“未实现”等文字为各历史时点。

## 当前接续（2026-11-16 21:37 +08）

3D728BC2…已原位部署。崩铁NR回源退休及SR Apply过渡参数所有权已修，独立产品实际DLL和定向测试通过；菜单Apply、真实新局画面尚未验收。**0.6目前仍是1536×960同尺寸DLAA后由游戏放大，全尺寸SR尚未实现。绝区零PID39836仍无可执行recipe，TAA替换未完成。**

真实B12的采样已改为完整输出签名、typed-view和同owner的producer/resolve关联；两DX11后端1 seed+7 joined通过仅证明诊断链。实际运动/jitter和深度复制契约仍待新局材料闭合。完整身份、源码保存点与验收边界见[本轮报告](F6-NR-SR-APPLY-ZZZ-JOINED-20261116.md)。以下为各历史阶段的记录。

## 崩铁 NR 关闭状态已核实／绝区零采集修复已部署（2026-11-16 19:29 +08）

最新F6 **4512362E…／33,043,968 B** 已原位部署既有local/F6-ASI；FileId／4硬链接／12项即时保护SHA保持，无.next。崩铁PID1704明确记录NR enabled=false，3300次TAA当前输出回写不能作为NR执行证明；截图源0表示尚无观测，旧界面误显示“缺失”。现在区分关闭、尚未观测、实际资源状态，保留上次完成及独立反馈开关。没有修改用户配置或操作游戏。

绝区零PID31108仍84候选／0 ready／0 SR，唯一CB全unknown。已修复无关draw耗掉producer帧窗口及unknown首样本后不能及时采实际写入的问题，两个DX11后端延后producer实测通过；**绝区零TAA替换仍未完成**。Release exit0，最终实际DLL 5+3例、定向测试与真实shader62项通过；完整公共套件未全跑，本版游戏加载、NR画面与性能未验收。

完整证据和接续见[本轮报告](F6-NR-DIAGNOSTICS-ZZZ-CAPTURE-20261116.md)、`build/taa-new-runs-20261116/delivery/receipt.json`。最终产物固定于 `delivery/product-final/`；共享build/out已由并行构建更新，不能替代4512交付。源码保存点1236项；构建前后存在4项已记录漂移，不能声称隔离构建或零漂移。下方CF0及其他部署均为历史时点。

## 当前交付：星铁源尺寸NR与绝区零诊断（2026-11-16）

星铁PID31040已由用户确认TAA成功，后续PID43228的0.6也有14100次当前DLAA输出回写。0.6在1536×960同尺寸处理，之后由游戏放大；边缘抗锯齿观感问题仍未定因。当前CF0D8860…版本已修复DX11-w-DX12路线NR以Present尺寸错拒源尺寸深度/运动的问题，源尺寸NR及持续细节反馈已通过实际DLL宿主，仍待新局游戏验收。

绝区零B12主resolve已增加精确字节诊断与same-draw/场景producer证据，包含CB已知mask/write serial；因条件packed motion与逐像素偏移尚未闭合实际光栅jitter，**仍不授权自动替换**。35秒初始窗口后，前300秒内尺寸切换最多触发两段各2秒/8帧补采，已启动窗口可继续至302秒内完成。完整回执与当前边界见[本轮交付](F6-TAA-ZZZ-SOURCE-NR-20261116.md)。下方“未验收”按历史时点保留。


## 当前：真实投影 jitter 已接入（2026-11-16，PID54276）

PID54276 的四段采样已确认星铁实际光栅 jitter：30份完整已知的运动常量，21份同帧场景VP直接比较和3份model组合比较，逆投影还原的偏移与实际场景位置相差不超过0.000103像素。新版本根据实际运动PS／VS的完整字节身份识别已验证布局，每帧读取当前常量，检查相机、原生motion／depth、typed view、owner与配置代次，再把render-pixel偏移交给现有SR输入。未知常量、过期帧、错纹理或多个生产者仍保留原TAA。

该来源独立于35秒诊断采集窗口，不缓存上一帧偏移，也不改变GPU退休条件。已修复独立审阅发现的DrawIndexed入口遗漏；实际DLL两个DX11后端的48项回归通过，长时正例91帧持续回写，旧DLL负控为18原帧／0 SR。新版已原位部署；详细身份、数学和回执见[投影适配交付](F6-TAA-PROJECTION-20261116.md)。**本版星铁实际新局加载、动态画面及性能尚未验收。**

## 历史：2026-11-16 采集窗口修复续接

PID42720 新局暴露了采集窗口的两个实际问题：游戏没有执行 SR 时旧公共帧号一直为 0，导致场景 pair 被错误地按同一 owner 去重；运动常量又在加载后约 0.7 秒耗尽，后续操作没有证据。当前版本使用独立 Present 序号，并在首个目标后的 0／5／15／30 秒各采 8 个连续源帧，总窗口 35 秒。每条常量快照带 CPU write serial 和 known mask，未知样本保留为诊断记录。

光栅 active 槽位淘汰时保留 pair/frame ledger，防止同一 owner frame 重新绑定后重复采样；shader 分析与异步字节导出分离，队列失败可在下一 capture checkpoint 重试。上述机制只改善取证覆盖，未改变自动替换准入，也不把 CPU 返回、资源对象关系或矩阵相等解释为 jitter。

新的真实 DLL 宿主验证在四段定时窗口得到 6／8／8／8 条场景记录；PID42720 游戏局仍为 0 ready／0 selection／0 evaluate，真实 jitter 尚未闭合。下一局需继续保存当局 PID、加载身份、temporal 与 raster 的 owner frame/epoch、write serial 和同相机证据。

TAA Hook 把游戏 TAA pass 使用的当前颜色、深度、原生运动矢量和 jitter 送入 F6 的普通 NGX 输入链。实际图像处理仍由原有的 SR 后端完成；NR 和 FG 继续使用该后端原有的公共接口及资源同步。

当前支持 D3D11 immediate context。普通 TAA 的输入、输出可以同尺寸，此时运行相当于 DLAA／同尺寸重建；TAAU 可以使用不同的输入、输出尺寸。此功能不主动修改游戏渲染分辨率。D3D12 和 Vulkan 保留原有输入路线。

**星铁自动替换尚未通过实机验收。** 已取得真实星铁 TAA 着色器，识别颜色、history、运动重投影并根据PID54276同帧场景矩阵建立投影jitter来源；本版仍待真实新局确认SR回写与画面。RenoDX或其他游戏的shader不作为星铁证据。

## 历史：场景光栅关联采集首次部署（2026-11-16）

前版 `temporal/` 中的伴随 VS 来自 TAA resolve 自身，不能覆盖一般场景绘制。现在复用公共 DrawObservation 捕获与实际 TAA 颜色／motion／唯一原生 depth 资源关联的场景 draw，支持 indexed／instanced 等既有 draw 类型；不受 TAA 全屏候选的顶点数过滤限制。场景记录位于同一诊断根的 `raster/`，实际 PS／VS DXBC 仍在根目录。无需手填 profile 或矩阵地址。

每条记录保存原 draw 前冻结的 PS／VS 声明 CB 范围、CB1偏移、逐字节known掩码、typed SRV／RTV／DSV信息、mip／array／samples、draw参数、owner frame／epoch及draw ordinal；只有原draw返回后才提交。Consumed／Abandoned或配置代次变化的记录丢弃。`target` 保留 TAA 观察时的资源角色和view，`match=resource_object_only` 仅表示资源对象相同；不能由此认定相同子资源、像素写入、最后写者、GPU完成或真实jitter。

伴随采集仍最多8候选×32成功入队样本／8MiB，其中RG输出提示最多4槽，可被真实temporal候选取代。场景采集独立限8个PS／VS对×32成功入队样本／8MiB；两者均有尝试上限，场景窗口自首个实际target起限256源帧，资源目标最多48项，配置／owner变化撤销。未知CB最多先保存一条，后续等待实际CPU写入；失败入队不消耗成功样本。异步待写CPU总量限16MiB，不进行GPU读回。

最终DLL `62CB0C23FB594CCF3405BE6F7E877E2313E4EA722E8D4848536C8B5B3F7BC9B2`／32,993,792B已原位部署既有local/F6-ASI，4硬链接、FileId及核对的12项保护SHA保持，无.next。固定最终字节实际DLL两后端19／19＋18／18，新增例验证场景VS精确字节、连续owner frame与当前CB stamp；缺jitter仍保留18帧原TAA和history，0 SR。WARP89／shader46／transaction314及定向hook＋共享尾部通过；旧DLL负控缺少场景样本，按预期失败。未跑全部公共套件，原生vendor Shutdown1旧失败未重测，宿主NR／FG关闭。交付见 `build/taa-raster-evidence-20261116/receipt.json`。

当前游戏日志仍为下方PID311924旧局。场景采集修复不等于星铁替换已成功；下一次读取用户手动新局的temporal／raster，确认真实jitter及运动资源关联，再闭合替换契约。

## 历史：已识别 TAA，尚缺光栅 jitter（2026-11-16，PID311924）

用户重开后的 PID311924 日志已固定：Replace 已开启，107个候选均被分析，107份完整DXBC成功导出；0项ready、0次selection、0次evaluate。因此本局确实还没有进入DLSS，不是仅凭面板文字判断。

真实 `PS-0835130E06208EA4` 使用t1当前色、t2历史色、t3原生RG运动，以及t0深度邻域。已修正分析器在条件分支合流时丢失history依赖的问题，并将“识别时序重投影”和“已取得完整可替换输入”分开。该shader没有显式jitter关系；修正版可识别其输入角色与运动UV比例(-1,-1)，但仍显示缺少光栅jitter，保留游戏TAA。

新版还会自动保存相关VS及CPU常量，目录为面板所示诊断目录下的 `temporal/`。每个常量记录声明范围、CB1偏移、resource编号及逐字节known掩码；常量文件中未知位置不能解释为真实零值。编号可将运动生产者RTV和TAA的t3对应起来，连续矩阵值用于确认jitter来源。无需用户填写profile或手动寻找矩阵。

伴随采集最多8个候选、每候选32帧、总量8MiB；后台待写CPU数据仍限16MiB。首个样本可能还未观察到写入，后续样本会记录实际写入；不能因为有 `.meta.txt` 就认定所有常量已知。没有GPU读回、游戏控制或配置写入。独立研究及完整证据边界见[星铁TAA研究](F6-STAR-RAIL-TAA-20261116.md)，交付证据位于 `build/taa-starrail-failure-20261116/run-311924/delivery/`。

下面一节保留前一局采集修正版的历史；其中“尚未取得DXBC”不代表本次状态。

## 历史：首局反馈与采集修正（2026-11-16）

用户反馈“F6 还是显示没有 DLSS”。已固定崩铁 PID314288 的当局日志：103 个不同候选，包括 `PS 0835130E06208EA4`，但 `TAA analysis`、`selection`、`evaluate` 均为 0。当前停点是“已观察候选，尚未激活超分实例”；不是单凭界面文字推定。安装 DLL 仍为 `4571F10E…`，未取得加载模块内存 SHA。旧日志漏记字节码缺失及空解析结果，无法据此判断该局具体属于哪一种解析失败。

本轮修正创建 shader 时传入非空 `ClassLinkage` 就跳过 DXBC 采集的问题。旧固定 DLL 的 linked PS／CS 负控均为 18 帧原画面、0 帧 SR；修正后两者均能产生 18 帧 SR 且保留辅助 history。这只证明采集缺陷已修正，**尚未证明崩铁使用该创建方式，也不支持真正的 shader interface 动态分派**；未支持指令仍拒绝自动替换。

新版为每个候选记录 `TAA analysis`（含具体未支持指令），显示观察／通过检查数量，并在后台保存完整 `.dxbc`、`.asm.txt`、`.meta.txt`。目录显示在 TAA 面板内，为读取 TAA 选项的 INI 所在目录下 `taa-shaders/<PID>/`；metadata 包含完整指纹、当时绑定和静态解析理由。后续资源／jitter／Probe 拒绝以主日志及面板为准。`.meta.txt` 在所有文件关闭后原子发布；单局最多256项，待写CPU内容限16 MiB。导出失败只记日志，同一 shader 不重试；不包含 GPU 读回、截图、账号数据或网络上传。

磁盘已有缓存及只读资产检查没有取得目标 DXBC；ASB 正文专用编码未解开。下一步须读取新版自动采集的真实候选及失败理由，继续适配；不要求用户猜槽位或填 profile。星铁自动替换、NR／FG 和性能目前均不能宣称通过。

本轮构建、测试、部署回执见 `build/taa-starrail-failure-20261116/delivery/`。此前自动版增加“自动替换＋用户固定候选”，其历史交付 SHA256 为 `4571F10E3B6B6F831C1B7964D82E0295D6540D55D396BC0B805C3481B4DEB2B6`，回执 `build/taa-auto-delivery-20261116/receipt.json`；该历史宿主通过不代表本次星铁成功。配置和启动器选择由用户保持，TAA 默认关闭。

本轮最终DLL SHA256 `551CCFF9F80605E0AB9D20899B402B9BA00E6F9B7B4962DCE5F48388B054D477`／32,947,200B，Release81秒，已原位部署既有 `local/F6-ASI`。原FileId、6硬链接和核对的12项保护SHA保持，无.next。固定实际DLL两后端18／18＋17／17，shader39／自动WARP39和本地化runtime6175通过；整体UI源码词条检查有其他并行内容缺译失败，未据此宣布完整公共回归通过。原生vendor Shutdown1既有失败未重测；游戏加载、星铁回写、NR／FG和性能仍未确认。

## 操作

超分辨率页面新增独立的“TAA 输入源（实验）”，三种模式分别为：

| 模式 | 行为 |
|---|---|
| 关闭 | 不捕获、不创建 TAA provider；默认状态 |
| 发现 | 记录候选 PS／CS 的完整 DXBC FNV-1a 64 指纹、绑定资源及自动分析状态；不创建 SR feature，不替换画面 |
| 自动替换 | 自动选择已解析并通过当前输入检查的候选；拿到本次输出回执后回写。也可固定用户选择的候选 |

1. 保持游戏自身 TAA 开启，在超分页面选择实际 SR 后端。
2. 将“TAA 模式”设为“自动替换”，“TAA 候选”保持“自动选择”。无需填写配置路径。
3. 等待输入分析完成。候选旁的 `*` 表示已推导输入契约并通过当前输入检查；“当前输出”持续增加，才表示本次 provider 结果已经回写。
4. 需要比较其他候选时，从下拉框固定对应 PS／CS；“恢复自动选择”可取消固定。未解析的候选也可选中查看原因，但不会使用猜测参数强行替换。

候选列表是观察记录，**不是每一项都已确认属于 TAA**，日志首次出现仍标注 `TAA candidate (not verified TAA)`。自动模式只在上一完整源帧中选择已通过检查、每帧出现一次的候选，优先较大输入尺寸；同面积时优先保持原选择。手动固定保存的是 stage＋完整指纹，候选排序不改变选择；固定候选消失时保留原结果，不偷偷改选其他 shader。

配置来源与 SR 后端独立：`[TAA] Mode=Off|Discover|Replace`、`Candidate=auto|PS:0123456789abcdef|CS:0123456789abcdef`、`Profile=auto|<path>`；省略 Candidate 和 Profile 时同样自动分析。后端仍使用 `[Upscalers] Dx11Upscaler`。需要 NR 时选择已有的 DX11-w-DX12 后端，并单独配置 NR；FG 也单独配置。不自动改写用户的 SR／NR／FG／Native 开关或启动器选项。

## 自动分析的范围

shader 创建时保留 DXBC，首次观察候选时解析并在 shader 对象内缓存结果。分析跟踪真实采样坐标，推导当前颜色、history、原生 motion、jitter CB 的槽位、分量、单位与比例；纹理名称、尺寸或格式本身不用于猜测运动方向和 jitter。支持可证明的线性解码及 signed-square 模式，保留条件分支汇合语义，拒绝会破坏整图替换的提前返回、discard 和未支持控制流。

运行时再次确认实际 typed SRV、尺寸、输出范围、唯一匹配的原生 device-depth，以及所选 CB 当前可观察的写入。深度方向来自同一原生资源的深度 clear 证据，或反射可见的 `_ZBufferParams` 实际值；单凭 min／max 不授权深度方向。缺证据、输入变化或多个契约仍有歧义时保留游戏原 TAA，并显示原因。用户固定候选只改变选择，不跳过输入检查。

自动分析还不覆盖所有引擎实现。当前pass没有可推导的jitter关系时，只有额外识别并通过当前输入检查的投影来源可补足；缺原生深度、运动编码未知或多相机歧义仍拒绝。星铁 `PS 0835130E06208EA4`、4384 B、2560×1600 的真实DXBC已识别输入角色，运动生产者的投影来源现已接通；尚无本版星铁成功回写的游戏证据。

## 高级可选 Profile schema 1

已确认某游戏契约时，可展开“高级 TAA 配置（可选）”指定 profile，并点击“载入 TAA 配置”；该操作会取消旧的手动固定。路径为 UTF-8，相对路径相对于读取该选项的 INI 所在目录。清空配置路径或点击“恢复自动选择”即可返回自动分析。

下面只是字段模板，槽位和数值用于说明格式，**不是任一游戏的适配预设**。`ShaderHash` 必须替换为确认过的完整 DXBC FNV-1a 64；3DMigoto、RenoDX 的其他 hash 不能直接填入。

```ini
[TAA.Profile]
Schema=1
Stage=pixel
ShaderHash=REPLACE_WITH_16_HEX_DIGITS
ColorSlot=2
DepthSlot=0
MotionSlot=1
OutputSlot=0
MotionEncoding=linear
MotionUnits=uv
MotionScaleX=1
MotionScaleY=1
MotionJittered=false
JitterSlot=0
JitterOffsetX=8
JitterOffsetY=12
JitterUnits=pixels
JitterScaleX=1
JitterScaleY=1
DepthInverted=false
HDR=false
History=preserve-original
```

`Stage=compute` 时另需 `ThreadsX`、`ThreadsY`，应与被确认的 shader 线程组一致。当前只接受覆盖完整输出的直接 Dispatch，Z 为 1。

运动契约为 **previousUV − currentUV**，最终转换到渲染分辨率的像素单位，传给普通 NGX 的 MV scale 为 1。`MotionScaleX/Y` 必须按实际方向、轴向和幅度明确填写；不隐式翻转 Y。`pixels` 不做尺寸乘法，`uv` 乘对应渲染尺寸，`ndc` 乘对应尺寸的一半。

`linear` 直接读取 RG；`signed-square` 先计算 `d = RG − 127/255`，再计算 `sign(d) × (2d)²`，最后乘单位和 scale。该枚举只说明数学解码，不自动证明其适用于当前游戏，也不会把相机运动补造成人物运动。

`JitterOffsetX/Y` 是相对于 shader 所绑定 CB 范围起点的字节偏移，可正确处理 CB1 的 `firstConstant × 16`。单位转换同上。jitter 来自选定缓冲的实际 CPU 写入观察：Map／Unmap、UpdateSubresource／UpdateSubresource1。首次命中会登记该缓冲，等待随后可观察的写入；不进行同步 GPU 读回，也不用上一帧值猜测当帧值。无法覆盖的 GPU／deferred 写入会使记录失效，保留原 TAA 结果。

## 执行与验收边界

执行顺序是：捕获绑定及当帧 jitter → 冻结三种输入 → 原 TAA 命令执行一次 → 解码原生 guides → 普通 NGX SR／NR／FG → 验证 `F6EvalReceiptV1` → 有当前输出才回写 → 恢复游戏 context state。

原 TAA 的其他 MRT／UAV 和附加 history 写入得到保留。**这版仍执行原 TAA，因此没有消除其 GPU 耗时**；原 pass 被 GIMI 消费时不再注入一次 SR。支持完整单采样、mip-0、单层 2D 视图及完整 viewport／scissor；depth 和 motion 尺寸须等于渲染尺寸。indirect、deferred、部分区域、深度／模板测试等未纳入替换范围，继续原行为。

连续性在首次调用、输入／输出尺寸变化、配置重载或帧间缺口时 reset。切换候选会在旧 provider 的实际 GPU 工作退休后建立新会话。当前没有映射游戏自身的场景切换 reset 标记或曝光纹理，使用普通 SR 自动曝光；这些仍属于逐游戏适配边界。单一 shader 每次 Present 最多尝试一次，不支持同一 shader 的多相机／双眼选择。

输入、输出和游戏资源引用由有界的三个 transaction slot 保持。slot 只在其实际 D3D11 context 的 EVENT query 完成后复用；普通 NGX 的 DX12 工作和 FG guide 副本继续由已有桥接及消费者的真实 queue／fence 管理。回执仅证明本次输出已排序，不能代替 GPU 完成。没有额外的 SR 对象池。

`TaaPassWarp` 测试实际的捕获、解码、状态恢复及条件回写；`tools/tests/Test-TaaHook.ps1` 在独立隐藏图形宿主中加载真正的 DLL、触发真正的 shader／draw／dispatch hooks 和所选 provider。两者都不是游戏画面、性能或星铁兼容性验收。测试 INI 只写在独立夹具目录，默认在 `build/`，可用 `-OutputRoot` 指定其他临时位置。

### 自动版验证（2026-11-16）

Release x64 构建 exit 0／150 秒，32,939,520 B，SHA256 `4571F10E3B6B6F831C1B7964D82E0295D6540D55D396BC0B805C3481B4DEB2B6`，mtime UTC `2026-11-16T00:14:23.2284390Z`。实际 DLL 测试和部署使用 `build/taa-auto-delivery-20261116/artifact/OptiScaler.dll` 固定副本，防止共享工作树后续构建替换测试对象。源码快照、完整工作树 patch 和逐文件身份在同一证据目录。

| 验证 | 结果与边界 |
|---|---|
| Shader 分析 | 38 项，包含真实 DXBC、去反射、线性／signed-square、非法非线性、提前返回、共享 DAG、输出语义和 swizzle |
| 自动输入／候选 | WARP 39 项，包含真实资源、CB1 范围、实际 jitter 写入、原生深度、固定身份、排序、缺席和多次调用拒绝 |
| 捕获与回写 | WARP 314 项；真实 EVENT 退休、原辅助 history、状态恢复与当次输出回执 |
| 公共 hook | HookOwnership／MethodHooks 定向回归通过；本轮未重跑全部公共套件 |
| 本地化 | 字典／负控及运行期 6163 检查通过；全仓原有计时文案缺翻译不在本任务修复范围 |
| 实际 DLL＋DLSS DX11-w-DX12 | 15／15，包括无 profile 的 Pixel／Compute、同尺寸／TAAU、缺 jitter 保留原结果、自动候选变化及 Shutdown 重建 |
| 实际 DLL＋原生 DX11 DLSS | 普通 14／14；既有显式 vendor Shutdown1 失败保留，不计为本轮通过项 |
| 连续帧像素 | 各普通替换例连续 18 帧为当前 provider 输出；状态／候选切换例保留一帧原结果后恢复，其余 17 帧回写，原辅助 history 始终保留。NR／FG 在夹具中关闭 |

源码分析和合成宿主不代替当前游戏加载、星铁 shader 适配、画面、NR／FG 或性能验收。原生 vendor Shutdown1 的既有失败仍单列保留，见下文。

### 首版历史验证（2026-11-16，显式 profile）

首版已原位部署，Release x64 为 32,888,320 B，SHA256 `FA906DC0C8AC8468BB0975C5304A9D63ECAADB48A0365A39918487091EC1FF17`，mtime UTC `2026-11-15T22:07:48.4011916Z`；MSBuild exit 0／85 秒。原 FileId 与 6 条硬链接保持，12 项受保护文件哈希未变，无 `.next`。这是显式 profile 首版的历史身份，自动版身份以本次回执为准。构建保留 DX11、DX12、DX11-w-DX12、Vulkan／Vulkan-w-DX12 编译闭包，未验证 Vulkan GPU。

| 验证 | 结果与边界 |
|---|---|
| 实际 DLL＋DLSS DX11-w-DX12 | 9／9：关闭、发现、无输出、Pixel TAA、Pixel TAAU、Compute TAA、Compute TAAU、NGX Shutdown 重建、帧内状态切换 |
| 实际 DLL＋原生 DX11 DLSS | 普通 8／8 通过；单列的 vendor Shutdown1 失败，详见下段 |
| 连续帧像素 | 各普通替换例连续 18 帧均为本次 provider 输出，原辅助 history 始终保留；两后端状态切换例均准确拒绝一帧 NaN jitter，其余 17 帧回写并恢复 |
| API WARP | 314 检查，覆盖 PS／CS、同尺寸／TAAU、冻结输入、实际 guide 解码、CB1 范围、状态恢复、条件回写和实际 EVENT 退休 |
| GIMI staging 相容性 | 执行生产 Map／Unmap 函数体，真实 WARP buffer 与镜像值一致；MOD 关闭后仍完成 pending 写回；旧采样顺序负控被正确检出 |
| Hook 公共回归 | 按实现路由、精确原函数、void／HRESULT、帧内切换和 Forward、嵌套／回滚／重装通过；工厂边界 3026、输出创建 114、GIMI source/嵌套 shader 入口通过 |
| 既有公共回归 | 选定输入／guide／FG／重配置测试及 runner 的 shared 尾部通过；不等于全仓测试。UI 字典／运行期 6052 检查通过，完整 source 扫描仍有 16 项原有计时文案缺翻译 |

原生 DX11 的显式 vendor `Shutdown1` 在 `_nvngx.dll+0x44e54` AV。与 [既有直接 NGX 宿主及旧版对照](F6-V1-DELIVERY-20261115.md) 同位置；本轮只复现，未定位驱动根因，也未修复该退出问题。失败 exit `0xC0000005` 和 dump 保留，不能计作成功。测试入口在原生后端默认跑上述八项，显式 `-Cases shutdown` 仍执行该失败用例；DX11-w-DX12 默认包含其已通过的 shutdown 重建。没有通过捕获异常、跳过失败结果或修改驱动页面权限来放行。

最初实际 DLL 捕获曾只有 18 帧中 9 帧回写；诊断确认 context state 切换改变了方法实现。现复用公共 `RoutedHook`，每种实现独立拥有 trampoline／原函数，覆盖仍须逐方法确认。帧内 `SwapDeviceContextState` 后立即认证新入口，首次覆盖未知实现时撤销旧 jitter 镜像。GIMI 的 staging→driver 写回先完成，之后才冻结 jitter，最后执行真实 Unmap。

测试回执与源码身份见 `build/taa-delivery-20261116/receipt.json`。最终宿主在 C 盘的临时夹具目录运行，配置、日志和逐例回执已归档到该证据目录；未修改安装 profiles、启动器选择或运行包。NR／FG 的接线沿普通后端保留，实际矩阵主动关闭 NR／FG，不能据此宣称 TAA 下的 NR／FG、星铁画面或性能已验收。

```powershell
# 独立测试目录；DlssRuntime 必须是实际可用的 nvngx_dlss.dll
./tools/tests/Test-TaaHook.ps1 -DlssRuntime <path> -Backend dlss_12
./tools/tests/Test-TaaHook.ps1 -DlssRuntime <path> -Backend dlss
# 单独复现原生 vendor Shutdown1 边界，失败结果不会放行
./tools/tests/Test-TaaHook.ps1 -DlssRuntime <path> -Backend dlss -Cases shutdown
```

## 代码入口

- `OptiScaler/inputs/taa/TaaProfile.h`：模式和唯一 profile 解析 schema。
- `TaaConstantBuffer.h`：由选定 jitter CB 自身持有的写入镜像。
- `TaaShaderAnalysis.h`、`TaaAutoDx11.h`：shader 坐标推导、实际资源与 jitter／深度证据解析。
- `TaaSelection.h`：候选身份、持久化固定和已完成源帧的选择规则。
- `TaaPassDx11.h`：独立可测的图形 transaction、解码和状态隔离。
- `TaaInputDx11.cpp`：来源选择、候选观察、普通 NGX provider 生命周期和回执校验。
- `GenericDepth_Dx11.cpp`、`D3D11_Hooks.cpp`：复用已有 hook 所有者；未建立第二套 Draw detour 链。

参考研究在 `build/taa-hook-research-20261114/REPORT.zh-CN.md`。本实现没有复制样本伪代码，也没有把该样本的静态证据作为 F6 的运行证据。
