# F6 运行状态

2026-11-18 **A3FFC7D5** 已部署，尚无该产物的游戏画面验收。前一轮用户确认 NR 重构未达到最终细节稳定的效果，见[准入重写证据](F6-NR-LIGHTING-ADMISSION-20261118.md)。

## NR 光照与细节分离候选：已原位部署（2026-11-17，A9925EB8）

**A9925EB8／33,425,408 B**，在175C0E71完整保存点合入独立光照历史，保留MI按键／世界相机／HDR。光照与细节分开稳定，严格深度／运动／原画拒绝保持，启动去偏／软拒绝样本量及材质边缘修订；每源帧完整模型，无逐帧Reset。光照使用4倍细节窗口、最多1秒，菜单已说明。名义基础88B/工作像素，实际512MiB预算与真实queue/fence/Reset退休保持。

1951输入＋37静态库＋2生成头零漂移，Release exit0；30097生产HLSL、27生命周期、987物理DXIL及最终同DLL33宿主通过，保留246按键／8618语言检查。受控内部区域光照误差相对旧重构下降93.4%～98.8%，不是游戏百分比；窄图边界及旧mtime构建失败回执保留，10CF未部署。原FileId／4硬链接／5项即时配置状态保持，完整shared明确跳过。**游戏新局加载、闪烁／拖影／性能仍待用户手动验收**；模型权重与内部状态未修改。详见[光照修订](F6-NR-ILLUMINATION-HISTORY-20261117.md)，总回执build/nr-lighting-repair-20261117/delivery-receipt.json。


## MI 公共按键处理已原位部署（2026-11-17，78C70FC3）

**78C70FC3／33,393,152 B**：已原位部署，原 FileId／4 硬链接／5 项即时配置状态保持，基于 8CBC5316 完整保存点，1949 输入＋37 静态库＋2 生成头零漂移，Release exit0。

移除 GIMIv8 名字／文件／固定四键限制，由公共声明表处理键盘组合键、多值／多变量 cycle、smart／wrap、条件及 Core／MOD 输入范围；焦点／菜单屏蔽、配对准入、locked 和变量／边沿／游标整体回滚保留。246 输入、8618 语言、40 adapter、186 文本 GPU、68 状态检查和最终同 DLL **118／118 合成宿主**通过，独立复核两项 P2 已修，最终具体缺陷 0。

完整 Core／整包仍未支持；SRMI 已越过 Key 拒绝，当前缺宿主 `$costume_mods`，ZZMI 仍缺真实 compute／store／位运算链。物理游戏输入、加载、画面／性能未验收；完整 shared 明确跳过，无需重复空 MI 测试，独立 NR／FG 问题保留。详见[按键交付](F6-MI-INPUT-20261117.md)、[ZZMI compute 合同](F6-MI-ZZMI-COMPUTE-CONTRACT-20261117.md)，总回执 build/mi-input-20261117/delivery-receipt.json。

## MI 三游戏公共入口与基础契约已原位部署（2026-11-17，8CBC5316）

**8CBC5316…／33,387,520 B**：已原位部署，原FileId／4硬链接及5项即时配置保持。基于BED9894C并精选保留D1197720的TAA置灰修改；1948输入＋37静态库＋2生成头零漂移，Release exit0。

Runtime／菜单按真实exe共用三游戏入口，面板名MI、兼容schema不变；全局声明统一解析并保留locked写权限，持久化按游戏隔离且跳过locked；文本按声明执行SRC_ALPHA／ONE混合，真实context／fence及状态恢复保持。

最终同一DLL **112／112实际合成宿主**，8618语言／40adapter／185文本GPU／68状态／6361本地化检查通过。原神GIMI、崩铁SRMI、绝区零ZZMI完整Core仍未支持：当前首缺口分别宿主变量、Key契约和UAV store，均compiled=false／executed=false。完整shared明确跳过，真实游戏MOD／画面／性能未验收。此前PID15028“未发现异常”仅为空MI合版稳定性回归，FG Off+retain旧错误及NR画质反馈保留。[交付报告](F6-MI-MULTIGAME-20261117.md)，总回执build/mi-multigame-20261117/delivery-receipt.json。

## TAA 常驻控件已原位部署（2026-11-17 20:49 +08，D1197720）

用户退出后原位部署成功，安装D1197720已核对，FileId／4硬链接／5项即时配置SHA保持；相同.next清理，桥A845保持。构建／6361本地化检查已通过，新局TAA两项置灰及游戏效果待用户验收。最终回执build/taa-residency-ui-current-20261117/deployment-final.json。下方暂存状态均为历史阶段。

## FSR桥交接与TAA置灰重合版（2026-11-17）

只读确认桥A845117D／源码8984af89；当前安装F6已推进BED9894C。原TAA置灰需求基于BED完整保存点重新合入3项界面修改，D1197720通过Release／6361本地化检查。目标DLL被占用，候选已验证暂存.next，安装仍BED，4硬链接／5项即时配置SHA／桥身份保持。旧7844候选已被取代；手动退出后运行build/taa-residency-ui-current-20261117/Deploy-Current.ps1。游戏显示、HUDless和新组合FG仍待验收。详见[TAA交付](F6-TAA-RESIDENCY-UI-20261117.md)。

## MI 有序执行候选已原位部署（2026-11-17，12031ACF）

**12031ACF…／33,373,184 B**：已原位部署，原 FileId／4 条硬链接及5项即时配置SHA保持。保留期间并行6321ECD3的NR移动细节、皮肤／AutoMask、FG身份和Reflex修改；1943输入＋37静态库＋2生成头零漂移，干净生产编译及最终重链接exit0。

单一VM采用有界Frame／PC／调用栈，在真实效果／原始边界后继续求值；语义journal按成功前缀提交，同一retained packet追加owner，新参数reader只追加上传，真实所属context／fence退休和partial quarantine保持。后段拒绝不重放原draw。

最终同一DLL **48／48实际图形宿主**、8540语言＋40 adapter及85输出观测检查通过；正常有序query均after effect，后段失败保留前缀像素，TAA／NR／HDR／压缩回归通过。完整shared明确跳过。**本版游戏加载／画面／性能、完整三游戏Core及Rocket整包仍未验收／未完成**；此前PID73040空MI“未发现异常”仅为常规回归，不覆盖独立NR画质反馈。详情见[F6 MI有序执行报告](F6-MI-ORDERED-20261117.md)，总回执build/mi-ordered-20261117/delivery-receipt.json。

## 崩铁 TAA 常驻控件置灰：待替换7844ECB2（2026-11-17）

TAA自动替换下两项强制常驻已置灰；Release及6361本地化检查通过。DLL实际占用，候选7844ECB2已验证暂存.next，安装DLL仍6321ECD3；原FileId／4硬链接／5项即时配置身份保持。待用户手动退出后原位替换及游戏菜单验收。详见[F6 TAA常驻控件交付](F6-TAA-RESIDENCY-UI-20261117.md)。

## 皮肤结构与运行反馈合版已部署（2026-11-17，6321ECD3）

**6321ECD3…／33,367,040 B** 已原位覆盖既有 local/F6-ASI；原 FileId、4 条硬链接、5 项即时配置身份保持，无 .next。基于期间并行已部署 C485253F 完整保存点，保留 NR 移动细节、MI／HDR／Look 后精选合入本轮修复；1943 输入＋37 静态库＋2 生成头零漂移，Release exit0。

模型皮肤结构依赖同层 AutoMask；编辑时同步启用，保存／切页／关闭统一提交 pending。只查看页面不改写已有数值。最终同一 DLL 实际物理 GPU 测试：mask-on 1～20 全整数、mask-off 1／2／5／10／20、重复及崩铁预设，共31；另 HDR／压缩三种状态3、原生DX11 SR Hook4，共38支持路线通过。崩铁预设20相对2的平均RGB差0.042473／最大0.316650，完整像素及对比图已保存；这是离线人像模型响应，不是游戏人物验收。

修复FG输出观测的虚基类身份不一致；原神auto压缩所读局实际关闭，新增实际pack／model／unpack记录。Reflex设备／重入／并发修复已合入，**没有证明GPU前等待或游戏延迟降低**。实际ImGui25、输出观测85、shader13556、生命周期26等通过；原生DX11 HDR NR未执行，失败回执保留，不计入通过。完整shared及游戏加载／像素／性能待验收。详见[交付报告](F6-SKIN-REFLEX-FEEDBACK-20261117.md)、build/reflex-scene-feedback-20261117/delivery-current.json。

已收到并行SR后端线9f0962c／1cbd3be交接；其8CCD18AF独立候选未部署，未纳入本轮6321合版。后续须以当前完整保存点精选集成，不直接覆盖该候选DLL。下方各部署为历史时点。

## NR重构移动细节修订（2026-11-17，C485253F）

**C485253F…／33,336,832 B**：已原位覆盖既有 local/F6-ASI；原 FileId、4 条硬链接和 5 项即时配置 SHA 保持，无 .next。保留并行DADD1CF7的MI精确比较修改，1937输入＋37静态库＋2生成头保存点零漂移，Release exit0。

用户首版崩铁PID65164转视角闪烁、原神PID73040三模式对比效果不佳，已记为未通过。修订重复双线性反馈对移动细节的累积平滑，按已验证原画／NR结构限制亚像素历史贡献；历史拒绝播种fresh，保留深度／运动拒绝及原有配置。未增加纹理／dispatch／等待。

24移动合成场景保留93.43%—97.06%对比，最坏波动2.01个百分点；默认正向3组从首版49.6%—59.6%提升到96.89%—97.06%。生产HLSL13556检查、26生命周期case、2旧缺陷mutation、物理生产DXIL329检查及最终DLL20宿主通过；完整shared显式跳过。**新候选游戏画质／加载／性能待用户下一次手动复验。** [详细反馈与交付](F6-NR-RECONSTRUCTION-MOTION-20261117.md)，总回执build/nr-reconstruction-pan-20261117/delivery-receipt.json。下方按各历史时点理解。

## MI 精确比较候选合版已原位部署（2026-11-17，DADD1CF7）

当前 **DADD1CF7…／33,337,856 B** 已原位覆盖既有 local/F6-ASI；FileId／4 条硬链接／5 项即时配置身份保持，无.next。检测并行 NR 重构 4B6D0AC3 后，以其完整保存点隔离合入本轮 6 项生产及 4 项测试输入；1937 输入＋37 静态库＋2 生成头零漂移，Release exit 0。保留 NR／HDR／Look、TAA 和已部署 MI 参数。

表达式解析独立成纯语言模块，共享诊断；`===/!==` 按 float32 位模式比较，`null` 为负零，保持资源 filter、Unknown 回滚、eager 逻辑和 native PRE／POST 准入。仅两个解释器 TU 使用 Precise，语言 suite 用优化精确浮点验证。最终同一 DLL **44／44 实际宿主**、8500＋40 公共检查通过；HDR 90 帧开／关 87 帧有实际贡献，压缩重构执行确认。完整 shared 明确跳过。

用户上一版 PID98928 反馈“未发现异常”，已存档；FG Off+retain 状态错误恢复但未修复，空 MI 输入不证明 MOD 效果。**本版游戏加载／画面／性能尚未验收，完整三游戏 Core 仍未支持。** 固定 Core 复查原神已越过资源比较拒绝，仍缺宿主依赖；星铁 RenderText、绝区零 locked 等缺口保留。无需反复测试相同空输入基线。[交付报告](F6-MI-EXPRESSIONS-20261117.md)，总回执 `build/mi-expression-20261117/delivery-receipt.json`。下方部署按各历史时点理解。

## MI 动态参数首批候选已原位部署（2026-11-17，8AA915E5）

当前 **8AA915E5…／33,241,600 B** 已原位部署既有 local/F6-ASI；FileId／4 硬链接／5 项即时配置身份保持，.next=false。以 C90E8B52 完整保存点隔离覆盖 14 项 MI 生产及 5 项测试输入，保留并行 HDR／NR／Look 与创建修复，1932 输入＋37 静态库＋2 生成头零漂移，Release exit 0。

参数由有限值域枚举改成统一 CPU 已提交图像＋packet reader 快照，动态 TIME／PRE／POST 保持顺序、revision 与真实 fence 退休；64 是同时 reader 容量。纯 CPU native POST 不消耗 GPU reader，不受 active predicate 影响；公共写入拒绝 NaN／Inf。最终同一 DLL **38／38 宿主**、8330＋40 公共检查、WARP／硬件各 4100 参数图像／25133 检查通过，完整 shared 明确跳过。

用户已完成本版原神测试：PID98928／8e5d37c，反馈“未发现异常”；创建拒绝未重现，SR／NR／FG 有成功记录。FG Off+retain 再次 eErrorInvalidState 后真实 queue/fence drain 与 FreeResources=eOk 恢复，独立问题未修复。MI 输入为空，不是 MOD 效果验收；加载内存 SHA／退出码未知。证据 `build/mi-parameters-20261117/game-98928/post-deployment-game.json`。

**本轮仍是动态参数首批候选，完整三游戏 Core／Rocket SetTextures 整包、有序效果 VM、通用 compute／keys 尚未完成。** 本版用户回归已完成，继续开发；不要求反复测试相同空输入基线或配置已知不支持整包。详见[实现、测试与交付报告](F6-MI-PARAMETERS-20261117.md)，总回执 `build/mi-parameters-20261117/delivery-receipt.json`。下方部署均为各历史时点。

## 崩铁 HDR 细节反馈与 Look 输入合版已部署（2026-11-17 15:07:39 +08）

当前 **91E0D994…／33,230,336 B** 已原位覆盖既有 local/F6-ASI；原FileId、4条硬链接及5项即时配置／状态SHA保持，无.next。保留已部署MI S2并合入da9b028／744a191精简，未带入共享WIP或第五批精简。

全局／逐层16项Look允许数值输入超拖动范围，INI精确往返、继承及GPU上传均保留；全部模型层皮肤结构和最终皮肤细节／颜色范围-1～20。崩铁HDR自动曝光细节历史改在最终Resolve后使用固定场景域，独立compute避免新增主shader候选的宿主挂起；真实queue／fence／Reset、fresh回退与guide门保持。显式HUDless消费及相机／TAA guide整理已合入，真实游戏HUDless来源仍未知。

Release exit0；同一最终DLL **33／33实际受控宿主**通过，Look输入／保存178项及生产HLSL738项、TAA／历史／HUDless／MI定向检查通过。HDR工作224×224→输出256×256历史开／关90帧对照，83帧出现实际RGB贡献；完整shared明确跳过。1927输入＋37静态库保存点零漂移。

**游戏新局加载、崩铁细节效果／残影及性能仍待用户手动验收。** 未修改启动器设置、profiles或操作游戏；桥由Neo另行管理，未随本版部署。详见[交付报告](F6-TAA-DETAIL-LOOK-20261117.md)，总回执build/taa-detail-feedback-20261117/delivery-receipt.json。下方为各历史阶段。

## MI S0／S1 实施进度（2026-11-17，候选未部署）

生产语言／VM 无图形 SDK 依赖、宿主映射拆分及 DX11 精确 descriptor 适配完成首批实现；92＋40 项定向检查、创建／Present 回归和四组 early／late 实际 DLL 宿主通过。固定公开 Core 数据已保存，三游戏 21／4／16 份 INI 加载成功、编译仍失败、未执行。候选 **8E976BCF…** 未部署，无游戏画面或性能结论。S0 代表 Mod／语义差分／真实早期入口及 S2—S6 仍待完成，详见 [实施记录](F6-MI-S0-S1-20261117.md)。已部署版本以 CURRENT-STATE 的部署条目为准；下文保留历史证据。

## 崩铁 TAA 全尺寸回放与 NGX 连续性修订已部署（2026-11-17 05:51 +08）

当前 F6 **580DC4D9…／33,222,144 B** 已原位部署既有 local/F6-ASI；原FileId／四条硬链接／16项即时保护SHA保持，无.next。在已装59B3基线上只合入本轮10项TAA修改，保留BeforeSR/FSR并行成果；冻结1904项源与37静态库，编译输入零漂移。

崩铁PID75672仍没有fullsize交付。实际PS6CA/VSF1CE剥离RDEF导致旧回放漏存CB与LUT，现从DXBC声明冻结资源并保留精确程序、当前常量、几何及EVENT认证。候选暂缺不再销毁NGX实例；有效当前输入恢复时reset，已学真实consumer尺寸独立于全局screen，消费者失败不降回低尺寸重建。

最终同一DLL **12/12实际宿主**、矩阵/声明负控**154项**及**10771项定向公共检查**通过，Release exit0。low continuity为1 Create/58 Evaluate/0 Release；fullsize仅真实256→427尺寸变化重建一次，之后同handle；NR长间断前后各18帧当前fullsize输出与恢复recording通过。完整共享回归显式跳过，既有编译警告保留。

**崩铁0.6游戏清晰度、技能期间及恢复画面、NR颜色和绝区零TAA/挂起仍待实机验收。** 本版没有新的游戏加载/内存SHA或性能证据；缺当前合法输入时保留实例但不使用旧帧Evaluate。详见[连续性与全尺寸报告](F6-STAR-RAIL-CONTINUITY-20261117.md)。下方为历史阶段。

## 历史：独立 SR 前滤镜与 FSR 最终集成已部署（2026-11-17 04:33 +08）

当前 F6 **59B3AF6F…／33,208,320 B** 已原位部署既有 local/F6-ASI，保留原 FileId／四条硬链接，16 项即时保护身份保持，无 .next；FSR 诊断桥保持 **6E608FA6…**。以已装 5CEA 保存点隔离合入本轮 31 路径，最终 1901 项源／37 静态库零漂移，未部署共享 root 的后续 WIP。

F6 自有 TAA／普通 NGX BeforeSR 描述已接通公共路线；崩铁和绝区零的实现不依赖 FSR。原生 DX11 与 DX11-w-DX12 的 R11G11B10／FP16／FP32 六项实际 TAA→ReShade→vendor DLSS 像素验证通过，最终九项 NGX／Neo 联合回归及六项公共定向 suite 通过，Release exit0。浮点保留源数值；原生 DX11 当前只支持 F6 管理的 soleRuntime，external／natural 路线尚未接通。Vulkan 原生和 Vulkan-w-DX12 保留编译及接口闭合，本轮没有新增其 BeforeSR 执行。

**三游戏新局加载、滤镜画面、NR／FG、延迟与残影仍待实机验收。** Rocket 三游戏子智能体调查已归档：菜单 owner 在 interop 交付失败后残留，shader hook 0x10DD 单独记录；两项生产修复均未实施。绝区零30952明确加载，71468缺同局加载证据，不能混用旧日志。

详见 [独立滤镜交付](F6-BEFORESR-INDEPENDENT-20261117.md)、[FSR 集成](F6-FSR-INTEGRATION-20261117.md) 与 [Rocket 三游戏调查](F6-ROCKET-THREE-GAME-20261117.md)。下方为历史阶段。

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

## 原神 NR 降噪／guide phase／预览已部署（2026-11-16 22:17 +08）

当前安装 **F036E363…／33,085,440 B**，**DEPLOYED_IN_PLACE** 至既有local/F6-ASI，FileID、4硬链接、16项即时保护SHA保持，无.next；桥9A129782不变，保留并行3D72八项修复。未改配置、选择、profiles或操作游戏。

signed residual快／慢均值、RGB观察能量、历史整形及启动预热替换亮峰保留和串联滤波；native模型guide对齐当前颜色phase，history原始guides与生命周期不变。SourceOutput预览权限与纯模型／最终答案采样、逐阶段进度已接通。最终Release、8383生产像素检查、19历史场景、实卡DXIL2×329、16套公共定向及shared tail、最终实际DLL两后端3＋3例通过，原缺陷负控有效。

**严重闪烁、转视角发白、残影与本版性能仍待用户手动新局验收。** 用户大最终稳定设置保留；不将合成噪声能量比当游戏改善，不宣称28.77ms模型成本已降低。详见[交付报告](F6-NR-TEMPORAL-PREVIEW-20261116.md)与 `build/nr-temporal-preview-20261116/deployment-verified.json`。崩铁全尺寸SR、绝区零TAA、FG／HUDless／计时待办均保留；下方部署身份按历史时点理解。

## 崩铁 NR 回源修复已部署／绝区零仍无替换（2026-11-16 21:37 +08）

当前磁盘 F6 **3D728BC2…／33,060,864 B** 已原位部署既有 local/F6-ASI；FileId、4硬链接与16项即时保护SHA保持，无.next。修复Present→源NR的退休入口和SR Apply过渡context误判；最终独立产品Release exit0、7套定向回归、两DX11后端实际DLL 6+3例、真实shader68检查通过。菜单Apply的实际游戏重建、加载、画面与性能尚未验收。

**崩铁0.6仍为1536×960 DLAA再放大，未实现全尺寸SR；绝区零PID39836仍121候选／0 ready，TAA替换未完成。** 最新采样改为真实输出签名、typed view及同owner的raster→temporal联合记录，真实B12两后端均1 seed+7 joined；这是诊断验证，不是游戏支持成功。PID39684第一次NR停写比首次SR Apply早11.39秒，不能混为同一触发。

本次由已部署A695源码保存点合入8个本轮产品文件形成独立构建，源码观察0漂移；共享树另一轮NR时域／预览WIP未混入交付且保留。不要以共享build/out或当前dirty树代替本版来源。报告：[本轮修复与未完成项](F6-NR-SR-APPLY-ZZZ-JOINED-20261116.md)，总回执：build/taa-sr-apply-20261116/delivery/receipt.json。下方安装身份和验收状态均按历史时点理解。

## 崩铁 NR 关闭状态已核实／绝区零采集修复已部署（2026-11-16 19:29 +08）

最新F6 **4512362E…／33,043,968 B** 已原位部署既有local/F6-ASI；FileId／4硬链接／12项即时保护SHA保持，无.next。崩铁PID1704明确记录NR enabled=false，3300次TAA当前输出回写不能作为NR执行证明；截图源0表示尚无观测，旧界面误显示“缺失”。现在区分关闭、尚未观测、实际资源状态，保留上次完成及独立反馈开关。没有修改用户配置或操作游戏。

绝区零PID31108仍84候选／0 ready／0 SR，唯一CB全unknown。已修复无关draw耗掉producer帧窗口及unknown首样本后不能及时采实际写入的问题，两个DX11后端延后producer实测通过；**绝区零TAA替换仍未完成**。Release exit0，最终实际DLL 5+3例、定向测试与真实shader62项通过；完整公共套件未全跑，本版游戏加载、NR画面与性能未验收。

完整证据和接续见[本轮报告](F6-NR-DIAGNOSTICS-ZZZ-CAPTURE-20261116.md)、`build/taa-new-runs-20261116/delivery/receipt.json`。最终产物固定于 `delivery/product-final/`；共享build/out已由并行构建更新，不能替代4512交付。源码保存点1236项；构建前后存在4项已记录漂移，不能声称隔离构建或零漂移。下方CF0及其他部署均为历史时点。

## 星铁0.6源尺寸NR／绝区零诊断：已原位部署（2026-11-16 18:52 +08）

最新F6 **CF0D8860…／33,035,264 B** 已原位覆盖既有local/F6-ASI；FileId／4硬链接／即时12保护SHA保持，无.next。星铁PID43228已证实14100次当前DLAA输出，1536×960与Present2560×1600的NR guide错配改为同次SR源尺寸NR，持续细节历史与写回mutation收据已修。绝区零精确B12建立完整same-draw/producer诊断，尚缺新局raster jitter与运动契约，**仍不授权替换**。

最终Release、实际DLL两后端7例、真实shader62、source NR/feedback与晚切换补采通过；星铁抗锯齿观感根因、两游戏本版加载/画面/性能仍待用户手动新局。完整身份、修复与接续见[本轮交付](F6-TAA-ZZZ-SOURCE-NR-20261116.md)，证据在 `build/taa-zzz-adapt-20261116/delivery/`。下文安装与待测结论均为各历史阶段；保留并行原神桥交付，不恢复配置。


2026-11-16 原神PID44888：仍闪、帧数改善为用户实测反馈。普通照明Draw误识别已修；桥CF7DF084…／1,195,008B于18:48:15+08原位部署，FileId/links保持，无.next；并行2C F6保持。三完整矩阵100/100、90/90、69/69＋当前F6四例4/4通过，旧727同夹具负控/新12轮像素与未消费token正控闭合。部署前外部改动的两份崩铁INI原样保留，重采9项基线保持；trace1不变。新局加载、闪烁、性能与滤镜未验收，transfer仍unknown。见[本轮报告](F6-GENSHIN-FLICKER-20261116.md)。

2026-11-16 星铁PID31040：用户确认TAA成功，主PS083513自动选择，最后采样9900／9900／9900当前输出；安装2C6A1530…、加载内存SHA UNKNOWN。性能审计记录68个NR GPU样本，中位total35.50ms/model27.84ms（inclusive），并列出公共复制/CPU优化入口，尚未实施；见[报告](F6-TAA-PERFORMANCE-20261116.md)。绝区零PID33600适配接续，当前主PS B12F已定位，尚0ready/0SR。

2026-11-16 原神最终交付：727BDF6D…桥已原位部署，当前并行2C6A1530… F6保持；诊断98/98、正式ON88/88、OFF69/69与当前DLL四例联合通过。A/B真实输入/返回/覆盖采集已纳入，9保护SHA/trace1/链接保持，无.next。游戏卡顿/NR闪烁及滤镜未验收，transfer/第二路motion仍unknown，待用户手动新局；见[本局报告](F6-GENSHIN-STUTTER-20261116.md)。

2026-11-16 星铁PID38396：新局仍116候选／0ready／0SR，projection jitter已持续至frame4500；主PS0835被DS guard拒绝。现按实际DSV＋完整state判定，无附件/default开启状态不再误拒绝，有筛选仍拒绝；补齐显式DS证据与原因限频漏报修复。最终 **2C6A1530…／33,011,200 B** 于15:28:37 +08原位覆盖local/F6-ASI，FileId／4硬链接／12项新保护SHA保持，无.next。实际DLL **29／29＋27／27**，Pass9725／自动224／真实矩阵141／shader50及shared通过；旧4E48两无DSV正例负控均0SR。**本版游戏候选、画面与性能未验收**，NR/FG宿主关闭。见[本轮报告](F6-TAA-DEPTH-COVERAGE-20261116.md)；下方身份为历史阶段。

2026-11-16 原神本轮：最终08E47ACF…桥已原位部署，当前F6保留4E48CC0D…；实际SRV/无效实例预检和取消DSV猜选已通过94/88/69矩阵及最终两例联合，硬链接/9项保护SHA保持、无.next。游戏卡顿/NR闪烁待新局，producer transfer/第二路motion仍unknown；SR前滤镜采集由恢复FSR会话继续，未宣称完成。见[本局报告](F6-GENSHIN-STUTTER-20261116.md)。

2026-11-16 星铁PID54276：真实投影jitter已由30份已知motion常量和24份同帧场景比较闭合，并接入独立每帧来源。固定DLL **4E48CC0D…／33,009,152 B** 已原位部署local/F6-ASI，FileId／4硬链接／12项新基线保护SHA保持，无.next；包含并行原神释放修复，未改配置或控制游戏。实际DLL DX11-w-DX12 **25／25**、原生DX11 **23／23**，新投影长时91帧持续回写，未知／错资源／过期／多相机拒绝，旧3BE7负控为18原帧／0 SR；定向WARP／真实矩阵／shared通过。**尚无本版星铁新局、动态画面或性能验收**，PID54276本身仍是0 SR局。详见[投影适配报告](F6-TAA-PROJECTION-20261116.md)；下方身份只代表各历史阶段。

2026-11-16 PID50264 卡顿：桥第二实例在 `bind_guides` 因 motion view 兼容缺口失败，FSR 正在通用修复。F6 实际求值 711 条均 current-output，但后续 45 次释放各固定约 502 ms；已移除无条件休眠、统一真实 GPU owner 退休，`BCF063C6…` 已原位部署且四链接保持。实际 DLL 四例、旧 DLL 531 ms 负控、退休 WARP 15／492及共享尾部通过；桥修复与用户新局验收仍待完成。trace1 已在本局生效，producer transfer 仍 unknown。详见[本局报告](F6-GENSHIN-STUTTER-20261116.md)。

2026-11-16 BeforeSR联合：生产查询fixture1正7负＋真实Neo旧桥控制共9/9；新桥诊断B330与正式ON6553各一项真实Neo/F6/managed真核/SR组合通过，六帧当前两色内部区域±5、尺寸往返及unknown明确拒绝。FSR已将诊断桥原位覆盖当前候选并保留FileId/links/INI；本线未变F6产品，最终三套均使用并行线安装3BE7F606固定副本／32,997,888B，早期62CB控制保留。**真实原神编码仍unknown，游戏滤镜未完成验收**；当前游戏F6开关False由用户手动决定，取证还需用户开启Fsr2TraceColorProducers=1。详见[联合报告](F6-BEFORESR-JOINT-20261116.md)；不覆盖并行TAA身份。

## 2026-11-16 当前：PID42720 采集修复已部署，星铁仍未进入 SR

用户完成手动新局后，PID42720 固定日志 SHA256 `4B807DEB086BEB6EF4B3891C85D709FDB0D2CEA6EE8D14A36D64D066E43CD9E6`。本局 117 candidate／117 analysis／0 ready／0 selection／0 evaluate；主 TAA 的输入关系已识别，motion 与 TAA 的资源/view 关系已关联，真实光栅 jitter 仍 UNKNOWN。

本轮已修复独立 Present 时钟、四段定时采集、CPU write serial、光栅淘汰去重 ledger 和异步证据失败重试。最终 DLL SHA256 `3BE7F60616B45D588C08E63DC7900C17874B7395478F1DDDEF7A9A1F1ABDAD5C`／32,997,888 B，已原位部署 `local/F6-ASI`；4 硬链接、FileId 和受保护文件保持，无 `.next`。DX11-w-DX12 19／19、原生 DX11 18／18、四段宿主采集 6／8／8／8、定向公共检查通过。

当前结论仍是：采集链路得到的资源绑定和矩阵数学不能证明 jitter、最后像素写者、GPU 完成或真实 SR。下一步读取用户下一局的当局 PID 与加载身份，再按同帧证据继续分析。

2026-11-16 当前：TAA场景光栅关联采集已 **DEPLOYED_IN_PLACE**，最终 `62CB0C23…`／32,993,792B，原FileId／4硬链接／12保护SHA保持，无.next。独立DrawObservation consumer捕获关联颜色／motion／depth的场景draw、实际VS与当前已知CB，原draw返回后提交；不以资源匹配授权替换或GPU退休。最终DLL两后端19／19＋18／18，WARP89／shader46／transaction314及定向hook＋共享尾部通过，旧DLL取证负控失败符合预期；未跑全部公共套件。星铁仍仅旧PID311924证据，真实光栅jitter及自动替换成功仍未取得。当前交付见 `build/taa-raster-evidence-20261116/receipt.json` 与 [CURRENT-STATE](CURRENT-STATE.md) 顶部；下方为历史。

2026-11-16 当前：真实星铁PID311924已采集107份DXBC，0替换；PS0835130E06208EA4的颜色／history／motion关系已识别，光栅jitter仍未知。已修分支依赖并加入伴随VS／CPU常量掩码／资源编号采集，缺jitter仍保留原TAA。新DLL `799D9A15…`／32,964,608B已原位部署local/F6-ASI，FileId、当前4硬链接及12保护SHA保持，无.next；保留前一并行NR修正。固定DLL DX11-w-DX12全18／18、原生选5／5及目标DXBC50通过；不代表星铁／NR／FG／性能验收。交付 `build/taa-starrail-failure-20261116/run-311924/delivery/receipt.json`，当前身份和未完成项以[CURRENT-STATE](CURRENT-STATE.md)顶部为准；下方6硬链接等数量为历史。

2026-11-16 当前交付：F6 `d563259`／`C20AD1FC…`／32,947,200 B 已原位部署既有 `local/F6-ASI`，无 `.next`，原 FileId／6硬链接／12保护文件保持；包含下方 TAA采集修正固定快照。源输出 NR 单写者及 Resize恢复严格像素通过，正式 DLL15／15，Release与定向＋共享回归通过；游戏 NR闪烁／残影、生成／显示帧仍待验收。HoYoShade单runtime真核颜色、当前深度与正反Z MXAO通过；Neo AO view修复 ON81／81、OFF66／66但桥未部署。**真实原神 producer transfer仍unknown，游戏BeforeSR未打通。** 原生TAA compute兼容首次一帧失败、重跑通过，原因未确定；下方TAA用户失败仍有效。见[本轮交付](F6-SOURCE-NR-BEFORESR-20261116.md)，不把旧阶段磁盘身份当作当前。

2026-11-16 当前：**用户崩铁自动替换实测未成功**。PID314288为103个候选、0解析日志／选择／调用；没有激活SR，旧日志缺失具体拒绝原因。已修正非空ClassLinkage造成DXBC采集遗漏并新增自动shader证据与完整失败日志。最终551CCFF9…／32,947,200B，Release81秒，实际DLL两后端18／18＋17／17，已DEPLOYED_IN_PLACE至既有local/F6-ASI，无.next，FileId／6硬链接／12保护SHA保持；回执 `build/taa-starrail-failure-20261116/delivery/receipt.json`。尚未取得真实目标DXBC，新版星铁、NR／FG及性能仍未通过。详见 [当前状态](CURRENT-STATE.md) 和 [TAA说明](F6-TAA-INPUT.md)。下方为历史，不以宿主通过覆盖本次用户失败。

2026-11-16 当前：TAA 自动替换与用户固定候选已完成并 **DEPLOYED_IN_PLACE** 至既有 `local/F6-ASI`。最终 SHA256 `4571F10E3B6B6F831C1B7964D82E0295D6540D55D396BC0B805C3481B4DEB2B6`／32,939,520 B；原 FileId、6 硬链接和核对的12项文件哈希保持，无 `.next`。实际 DLL DX11-w-DX12 15／15、原生 DX11 普通14／14，定向 CPU／WARP／本地化回归通过；原生 vendor Shutdown1 的既有失败仍单列。用户新局加载、星铁 shader 适配、NR／FG 画面及性能待验收。当前安装身份、源码边界和操作以 [当前状态](CURRENT-STATE.md)、[TAA 说明](F6-TAA-INPUT.md) 和 `build/taa-auto-delivery-20261116/receipt.json` 为准。下方保留各阶段历史，不覆盖本条，也不据此解除既有问题或长期性能暂停状态。

2026-11-16 最新：F6 自管单 DX12 效果 runtime／核心加载已完成隔离验证；独立 `f88e219`／SHA `F37A8ECB…` 已原位部署 `local/F6-ASI`，无 `.next`，6 硬链接及 12 项保护内容保持。真实 DLL 九例＋外部先加载组通过，Release 与完整公共回归 exit 0；公共回归的并行工作树边界、精确身份及证据见 [交付报告](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/docs/F6-SINGLE-RUNTIME-DELIVERY-20261116.md)。游戏加载／深度／MXAO 未验收；NR 闪烁严格像素红测仍失败，Neo 编码 unknown 仍阻断游戏准入。崩铁 TAAU 未证实，并行 TAA 未纳入本批，长期性能保持暂停。下方为历史状态。

2026-11-16：Neo 的 Present 后 Draw 入口丢失已用旧版两项负控复现并修复；新候选 `682FB302…` 已通过两项provider连续输出、真实F6 Present／Present1矩阵8/8和AO硬件4/4，本会话只读复核。原AO候选目录现为755200B新桥及 `NgxProvider=external`，安装F6仍 `3de4270`，`7f15810`仍未部署；游戏接入及MXAO／残影／性能仍待验收。此前8+4项控制未覆盖Present。见 [本次报告](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/docs/F6-NEO-INGRESS-20261116.md)。本会话未改产品、用户配置或再次部署。

接手请先读 [typeless BeforeSR 候选报告](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/docs/F6-TYPELESS-BEFORESR-20261115.md)。产品 `7f15810` 已完成 Release 和真核验证，**BUILT_NOT_DEPLOYED**；安装仍为 F6 `3de4270`／桥 `13617E0F…`。用户已撤回错误插件导致的崩溃报告。游戏尚未验收，长期性能任务保持 paused。下方均为历史记录，其中“当前”“下一步”等词仅描述当时阶段，不覆盖本条。

2026-11-15 当前：`local/F6-ASI` 已原位部署 **`1f07b0b` / SHA256 `D6976017E368FEC38F6021C4EC2CED619202CFF741262E70398BE5AB05C908DD`**（32,599,552 B；构建mtime UTC2026-11-14T17:13:38Z）。修消失轮廓短稳定污染，保留正确双线性corner/point；Reflex与限帧保护归线程，ViT原样提交免数组复制。4197生产像素、28生命周期、3实卡DXIL及相关CPU定向回归通过，实卡阶段增加约0.044ms；原FileId/6硬链接与核对配置保持。**用户选择稍后手测，本版加载、画面、游戏FPS和完整Reflex≤60ms均未验收，旧约101–113ms仍超标。** 下一步继续[提交/Reset代次闭包](F6-SUBMISSION-LIFETIME.md)，产品尚未拆queue或修KernelProfile的90帧假设。当前详情以[当前状态](CURRENT-STATE.md)和[交接](F6-HANDOFF.md)顶部为准。

2026-11-14T12:53Z 当前：`local/F6-ASI` 已原位部署产品 `f4e65ad` / SHA256 `B0B5C60B44DF9BCC8DA74A32A9EFE8371B132DCF7D7EC5CFBC1C0701BD50AE15`，原FileId、6硬链接及核对配置哈希保持，无`.next`。补齐BeforeNR同源显式SDR授权，桥与原生DX12真实核心像素检查通过；保留细节稳定和SDK Present后owning采样，生产queue未拆分。旧局约110ms保持不及格，**本版细节画面、BeforeNR游戏执行及完整Reflex≤60ms均待用户新局验收**；用户仍选BeforeSR，AI未改选项。完整部署、回归和边界优先见[当前状态](CURRENT-STATE.md)及[交接第0节](F6-HANDOFF.md)。下方均为历史，不能覆盖本条。

2026-11-13 当前：三游戏的 `local/F6-ASI` 包及三个隔离 runtime 已部署 `A6D12031`，构建时源码为基于 `75d7a27` 的未提交快照，冻结身份见[当前状态](CURRENT-STATE.md)和[交接第 0 节](F6-HANDOFF.md)。用户配置、ASI、NR 与 6×请求保留；新版加载、画面和周期卡顿未验收，HDR 暂缓。下方“本轮／当前”按各自历史阶段解释。

2026-11-12 上午实测已锁定：崩铁大世界 PID129300 用户反馈 FG 卡顿／延迟高，源入口约 24.67 Hz，Reflex 报告中位／P95 46.978／72.421 ms；副本 PID181400 为 45.597／85.916 ms，未单独获用户流畅通过确认。绝区零 PID197852 已确认 DX12 DLSS 调用被 F6 归为 backend，未接 selected 输入。三局都记录私有模块初始化，不是普通候选 7D042E99 的验收；精确加载字节未知。原文与边界见[三局固定测试记录](../build/runtime-tests-20261112.md)。本轮只锁日志／分析／更新记录，未改产品或部署。

2026-11-12 菜单输入阶段（历史）：当时三游戏已选择 `local/F6-ASI`，部署 `6D377DD4`／源码 `3665de5`。用户反馈菜单“大概是没问题了”，暂记该版初步通过。`6D377DD4` 现为部署回退；7D042E99 为更早已构建但未部署、未实机验证的候选，均不能覆盖上方当前状态。

2026-11-12 06:13:11（UTC+08）：**8FCB8632 本机私有 6× FG 测试候选已原位部署**，06:14:02 部署侧核验，主会话随后独立复核通过。四处 DLL／ASI、原 File ID／硬链接与重试前七配置均匹配，实际回退为 **65DE30C4**。普通构建 **604B2482** 专用接入关闭且无 ASI。模块 31 场景、真实 Windows 启动上下文 5 检查和 8 套核心回归通过；真实模块初始化、6× 输出及游戏画面／性能未验收。NR 整体消失仍未确诊，草地残影待 FG 开／关对照。身份见[当前状态](CURRENT-STATE.md)，旧局延迟证据见[性能审查](F6-PERFORMANCE-REVIEW.md)。

下方为历史实测，原文“本次／最新”均指当时会话；当前结果以上方身份和当前回执为准。

## 当前会话证据修正
用户确认本次原神会话只加载 OptiScaler。此前分析中出现的其它模块和对应日志属于旧会话，已从当前性能归因中撤回。最新实测已绑定 PID107608 的会话日志，精确 loaded-memory SHA 未核；下方较早候选仍按各自历史会话解释。完整接手入口、问题清单与日志读取方法见 [F6 转交](F6-HANDOFF.md)。

用户最新反馈为**大世界**两层、50% NR 先约7 FPS，用户“切了下画面”后约27 FPS，当前目标35 FPS；NR＋FG×6仍慢放，**关闭FG后新增画面冻结**。候选 **10503898／PID107608实测失败**；launcher记录退出码-805306369，未确认正常退出。FG关闭请求之后日志记录Off+retain与native fallback，随后截断，不能据此判定死锁根因。详细日志、回归和部署状态以 [当前状态](CURRENT-STATE.md) 为准。下方更早记录均为历史，不扩大为本版通过。

候选 **10503898** 已构建、通过完整公共回归并原位部署；绘制快照／ticket返回、同事务queue Wait去重和实际调用配对已重构，部署时四条硬链接与七份配置保留。离线通过不覆盖此次实机失败。上一候选 **8240EE70／PID116868** 为大世界纯NR约25 FPS、NR＋FG×6慢且卡，正常退出，同样未通过；源间隔约39～42 ms不等于GPU排他成本。

历史候选 **141EFDFE**：PID110552、100240；用户登录仅 NR 18.7 FPS、NR＋FG×6 约 100 FPS，重启先关闭 FG 结果不变，进入世界仍掉 DLSS。两局日志的详细 Hook CPU 采样为 enabled=true，这不能解释较早明确关闭采样后仍慢的结果。

更新：2026-11-08（北京时间）。工作树与本批实现、复核、构建的单一记录见 [当前状态](CURRENT-STATE.md)。**原神开启 NR／FG 时性能仍未验收通过**。较早 PID106132（D0419DF9）两层 50% NR 约 30 FPS，FG 卡顿，未通过；PID89728 已确认：NR、FG 关闭后均恢复帧率；FG×6 开启反而不如关闭流畅。较早 PID45564（40C1306E）进入世界／切场景后 SR 停止提交，NR／FG 无当前输入，失败。

较早实测 916B5977（PID105592）仍失败：进入世界后掉 DLSS，登录界面也卡。最后 SR Evaluate 06:48:56.315820，全局 468 次；随后固定布局观察抓到新 shader `FEAC669E48FD931E`，实际生产仍限定旧版本。新 shader 额外使用 t7/s1，后续集中处理 schema／数值适配，不能仅放开哈希或沿用旧输入。

性能候选 **FF5D4157** 于 PID102340 实测失败：登录仍卡，新增旧帧闪回，NR／FG 未单独区分。优化扫描、降低详细日志频率、默认关闭签名观察没有形成游戏性能通过结果。

候选 **F93472F8** 已于 PID107244 实测：关闭 Hook CPU 后无顿卡，登录 NR＋FG 暂未见旧帧闪回；用户仍报告 ×6 不足 100 FPS、延迟 60ms+，性能未通过。联合开启约 13.81 个 SR 输入／秒，关闭 FG 后仅 NR 仍约 14.60，NR 也关闭后约 60.29。SDK 输出序号约 82.60 次／秒，与低源帧节拍的数量级一致，不能当作扫描 FPS；NR 已完成 GPU total 平均 16.88 ms，尚不能解释全部约 68–72 ms 源间隔。本局实际有模型深度。新 shader 生产适配仍待实施。

候选 **5F0F5727** 已于 PID28048 实测失败：仅 NR 二十多 FPS，目标至少 40；NR＋FG×6 约 100 FPS，仅登录界面。采样关闭后日志源输入仍只有约 15.19／15.56 Hz，不能归因于采样或将 SDK raw 序号当显示 FPS。141EFDFE 曾部署消除映射深度第二次复制、复用唯一共享句柄与批量 CPU 索引读取，后续 PID110552、100240 已实测失败。新批次覆盖已采 FEAC 变种的认证、RGB 合成和实际输入计时，尚待用户游戏验收。完整证据见当前状态。

## 最近固定会话

| PID | 结果与证据 |
|---|---|
| 107608 | 10503898；2026-11-08 UTC+08 13:43:10.919启动，13:46:23进程退出，退出码-805306369，退出方式未知。用户大世界NR 7→“切了下画面”→27 FPS、FG×6慢放、关闭FG冻结。固定原文`build/genshin-107608-OptiScaler.log`，6,749,117 B／42,099行，SHA256 `0A9AD2E956CB1FD06DEC8A2C663164917544E174EA9D16A69E7C6BC51FFEA242`；解析`build/genshin-107608-evidence.json`。末行13:45:34.693762截断；重型R448零记录，loaded-memory SHA未核。 |
| 116868 | 8240EE70；13:00:50—13:03:37，正常退出。用户大世界两层50% NR约25 FPS，目标35；联合FG×6慢且卡。原文`build/genshin-116868-OptiScaler.log`，SHA256 `07B4B80CC99627EA6D6007D3DB6208740F009743D31AF883BA00340A2702A8ED`；解析`build/genshin-116868-evidence.json`。不是当前候选通过证据。 |
| 28048 | 5F0F5727；08:53:06—08:54:58，正常退出。用户仅 NR 二十多／联合约 100 FPS，登录性能失败；08:54:14.803073 后采样关闭。完整日志 SHA256 `FFD8B5813D6619AB5BB5F1B229F62E2483FFA8C45E25466EDF0FCB06A01CBAE1`；分析 `build/genshin-28048-analysis.json`，loaded-memory SHA 未核。 |
| 107244 | F93472F8；08:07:44—08:09:50，正常退出。无顿卡／NR＋FG 暂未见闪回，FPS 与延迟失败；08:08:34.744825 已关闭采样。完整日志 8,044,719 B，SHA256 `20A1707AD6ABA086329E68DE6A6A2B98AD82AFEE1D1090C2684B31EAF188E9A5`；固定分析见 `build/genshin-107244-analysis.json`，loaded-memory SHA 未核。 |
| 102340 | FF5D4157；07:32:51—07:34:42，正常退出。用户登录仍卡、旧帧闪回；SR 1,734 次持续执行、重型采样仍 enabled。完整日志 10,141,161 B，SHA256 `3C8A7D0FAF4AEC7AA1EA31BB575D94068E5BBD43F18B5650141F67DB29AD5C6D`。未确认闪回像素来源。 |
| 105592 | 916B5977；06:47:50—06:49:03，正常退出。掉 DLSS、登录也卡；旧／新 FSR 创建字节均已采到。完整日志 11,091,327 B，SHA256 `954397108E7922BD33B3E846FFC632D1422CAFC4DBD5FBD1426AA6867720CE68`。重型采样 enabled，本局不作为关闭诊断后的性能基准。 |
| 52568 | 16B8126A；06:21:04—06:22:22，正常退出。进入大世界后掉 DLSS；595 次 SR Evaluate，末次 06:22:15.406720；目标 596／Render 826，真实目标 count=3。固定日志 10,918,077 B，SHA256 `0CCB94AF5C2A50FA98C3656F3122FD0226FECBF715BD513683670E91F983F14A`。未确诊缺失 pass。 |
| 99756 | 419CAD28；05:39:45—05:41:10，正常退出。进入大世界后掉 DLSS；495 次 SR Evaluate，末次 05:40:56.772647；目标 498／Render 989。固定日志 11,540,890 B，SHA256 `F19A07CB6286C6F61ED273A2CE68680B97ABE9DDE45CDEDD54632E88A05A4A6C`。NR／FG 无当前输入，根因未确诊。 |
| 106132 | D0419DF9；02:04—02:07，正常退出。用户两层 50% NR 约 30 FPS（目标 37+，SF 参考 41），FG 卡顿。完整日志、配置变化与指标见下文。 |
| 48136（崩铁） | 02:25—02:32，正常退出。SR＋NR＋FG 联合开启时用户见旧帧闪回和卡顿；日志仅保留尾段，不证明反复资源释放。 |
| 89728 | 用户自行启动 F6 A6CEC，创建 01:36:12.69758+08，已正常退出；launcher 会话绑定 cache `2E415BFEBE7E11B2` 与正式 F6 日志，退出码 0。NR 01:37:28.084042 开／01:37:31.325550 关；FG 01:37:50.581906–54.674351 与 01:37:56.980221–01:38:04.969746 两段开启。门控随消费者切换。用户确认两者关闭后恢复、FG×6 开启仍卡。完整日志 `build/genshin-89728-OptiScaler.log`，69,383,350 B，SHA256 `2777529869ECA8CA0D0DDB41B0A39AD57149C43B24E87043287BEE2F6E0A372D`；尾 01:44:13.053524。未核 loaded-memory SHA。 |
| 105584 | Lead 曾误沿当前选择启动 F8，cache `7ECD0A865D7585F9`；该局不能用于 F6 验收。用户已正常退出，随后自行启动 89728。陈旧 `launcher-rewrite-result.json` 不作为当前启动收据。 |
| 89968 | 用户自行新开、已退出；NR 于 00:31:32.191764 开启、00:31:32.932125 关闭，FG 为 false；随后 SR input_hz 仍约 23–27（不是显示 FPS）。日志 `build/genshin-89968-OptiScaler.log`，38,722,863 B，SHA256 `EAC6998B1B5DB00B89500AE9223E4A6F6D968973983ABBDA46F2DE365E252FE2`；尾 00:33:52.673060 正常 flush。PS cache 真实命中正常，未见证据支持 cache 失效归因。 |
| 93592 | 创建 00:12:26.5978523+08；正式 CLI 注入 0D90 候选，用户明确“仍然很卡”，已正常退出；本批性能验收失败。日志 7,493,061 B / 29,088 行，SHA256 `EB5DF811EC0D27DCA81AD590C2504628CB0071811CFE216E37C29D388F655771`；尾 00:13:49.678115。CLI 最终 exit 0；没有本局 119 FPS armed 收据，未核 loaded-memory SHA。 |
| 13052（11-07） | 用户手动开启 UI 采样并正常退出，仍未通过。日志 21,057,343 B / 67,324 行，SHA256 `70DF0C1884EF4A4B09BFD85A13A4D6C6DFE09463BAADFFFAC523155ABD85A0BF`；尾 23:39:03.937403。305 行 SDK >100 ms 警告，不是完整帧序列或根因证明。 |

日志与 CPU 摘要保留在现有 `build/`，SHA 始终针对原始 bytes；部分旧日志非 UTF-8 字节只在解析时 replacement。89968 由用户启动，不能归为 Lead 新候选启动收据。

PID93592 的 SDK Present 累计 3 samples 平均 31.52 ms **包含首次初始化 94.4132 ms**，随后两个样本仅 58.7 µs、89.1 µs。不能把累计均值描述为持续 SDK Present 阻塞。53 行 SDK >100 ms 警告及 5 行 postvalidation 拒绝也不确证卡顿根因；未见 owner-hide 类拒绝。所有 stride64 wall 为包含区间，不相加、不外推总成本；不同局测试窗口不直接比较均值。

## 先前恢复点与失败边界

ZZZ 插帧与星铁 SR/NR/FG 在 `5a61e97` 经用户确认恢复/基本正常，仅覆盖当时版本和场景。原神 34924、84484、13052、93592 均被用户反馈严重卡顿；显示 owner、CPU 映射和回调整理未形成性能通过结论。

原神 SDK `rawmax=5 / acceptedgenerated=5 / fixedtotal=6` 只代表能力与请求接受；NR modelFailures=0、构建成功、CLI exit0 都不等于画面正确、实际倍率或流畅。source/SDK/frame/display owner 必须分别绑定，资源退休仍须所属 queue/query/fence。

## 当前判断与后续验收

较早原神 PID106132（D0419DF9，2026-11-08 02:04—02:07）实测失败：两层 50% NR 约 30 FPS，用户目标 37+，SF 参考 41；FG 有卡顿。日志已固定为 `build/genshin-106132-OptiScaler.log`，完整 24,917,499 B，SHA256 `9AA3B1F6B4F1318A9418B86C599015E7CAFCCC05A8F01704A8D6984C6AA211BA`；会话正常退出，载入内存 SHA 未核。

NR 本局中途从一层 2096×1312 改为两层 1280×800，不能把早期配置当作后半测试。后半导出 600／1200 时，累计已完成 NR total／model 均值分别为 17.9399／15.9493 ms（221 样本）、18.2865／16.3015 ms（467 样本）；它们不是单次 dispatch 或排他成本。均无模型 depth；本局开启重型 Hook CPU Debug，不是纯游玩基准。SDK Present 初次 124.798 ms，后五次 0.091—0.109 ms，不能归因于持续 SDK 阻塞。

缓存确实命中：末个完整窗口 metadata 为 28101／795（97.2%），Current binding 为 28840／0（100%），均只代表该窗口。显示交接日志有 335 次 SdkOutputRevealDrain，原逻辑跳过当前 SDK 输入；新候选已将输出 reveal 调度与新输入消费拆开，仍需真实显示验证。

崩铁 PID48136 用户确认 SR＋NR＋FG 同时开启时出现旧帧闪回与卡顿。保留的日志仅为 16,777,212 B 尾段，不证明全会话反复资源释放。独立 FG／NR 常驻已接实际运行链路：NR 成品画面模式处理当前颜色，光流不可用时零运动并 reset，有效光流也强制实际模型计算；FG 缺合法深度／运动时 Off＋retain 并直通当前画面，恢复新 source 与合法 guides 后 reset，未开放无深度持续插帧。禁止沿用旧深度／输出。

用户自行启动、进入、切换、正常退出；Lead 不操控游戏、不自动更换 F6/F8 选择。零线程／零句柄旧 PID51144、60652 不视为活跃游戏；每次部署前实时核验。CPU／WARP、构建、部署与游戏验收分别记录，源代码与离线检查不证明性能修复。
