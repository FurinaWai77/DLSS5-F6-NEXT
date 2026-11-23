# F6 项目交接

[三款 MI 的公共选包修订、后端归属与 11 月 22 日离屏验证](F6-MI-SELECTION-20261122.md)。

绝区零 MOD 加载器与 MI 性能：[Astra 接手文档（2026-11-21）](F6-MI-ASTRA-HANDOFF-20261121.md)。

## 部署固定收尾：归档上一批产物

每次 `DEPLOYED_IN_PLACE` 核验通过并写入部署回执后，由部署会话清点该目标的上一批部署产物。仅将确认可重建且不再使用的编译中间文件，以及 SHA256 与已核验、明确保留的原件相同的重复测试产物，移动到 `D:\cleanup` 下独立的批次目录。不删除归档；仅暂存 `.next`、部署失败或因基线冲突跳过时，不启动本轮清理。

保留当前 DLL、所有待替换 `.next`、回退材料、唯一产物、源码保存点、日志和回执，以及其他会话仍在使用的文件。被占用、仍在变化或归属不明的文件跳过并记录，不扩大到其他批次。归档后核对移入文件及保留原件，在本次部署回执中补记归档目录、文件数、逻辑字节数及跳过原因；没有可归档项也要记录。D 盘同盘移动不增加可用空间。

## 原神 NR 草丛重构（2026-11-18，9B5A087B）

`local/F6-ASI` 本次已从 `E369798C` 原位更新到 `9B5A087B`，保留 MI 创建覆盖修复、原 FileId、4 条硬链接和 6 份配置。草地 Look 1.40 不动；低频历史按前景支持加权，并拦截新露后层借用遮挡历史。两种真实模型离屏场景均降低草区波动和新露石面改动，运镜时同叶改善不稳定；1600p 离屏 dispatch 增加约 0.5–1.0 ms。见[草丛验证](F6-NR-GRASS-20261118.md)和 `build/nr-grass-reconstruct-20261118/delivery-receipt.json`。实机加载、画质和性能需在用户手动新启的原神会话确认。

## 原神 MI 的 DX11 状态重置修复（2026-11-18）

`local/F6-ASI` 曾部署 **DED91DDF**，SHA256 `DED91DDFA9D54CB69678FC79F01EA7F6BAAD84A3635A684E2C1573C5F83E6035`。通过 `Deploy-F6.ps1` 原位写入，已核对原 FileId、四条硬链接和六份配置文件的部署前后身份。回执位于 `build/mi-coverage-20261118/delivery-receipt.json`。

PID 47564 的 `20261118-054041_YuanShen_47564` 配置日志第 122–129 行包含已启用的 MI 和面部组件。截图停在会话准入，界面显示执行和匹配均为 0。该局日志没有记录触发拒绝的具体事件。以 49BBEC03 作离屏对照时，原生和 wrapped DX11 都在初次 Present 前调用 `ClearState` 后复现同一句提示，捕获标记为 `coverageLost=1`、`opaque=1`。两条路线的普通贴图用例均通过。

修复后，真实 `ClearState` 只清除所调用上下文的绑定，MI 更新对应即时上下文的流输出记录。命令列表提交造成的覆盖丢失与已提交资源退休规则仍生效。新的 `MI session refused` 日志包含 PID、捕获代次及各项覆盖标记。Release x64 编译通过，同一 DLL 通过三游戏 26 个离屏用例，包含两条路线的原版贴图、重置后连续四帧像素对照和命令列表触发的部分提交隔离。另通过 95 项捕获路由检查。实机加载和画面待新局确认。

上一部署 **49BBEC03** 保留 90C4450A 的 NR 草丛光照稳定。沃雅妮莎面部贴图入口由两条 DX11 离屏宿主验证，旧版回执中有 82 个用例。原神配置已由 PID 47564 成功读取。用户按既有方式启动、让角色上场并观察正脸与 MI 执行计数即可。组件与验收范围见 [Vodyanitsa 交付记录](F6-MI-VODYANITSA-20261118.md)。

## MI 公共计算与读回：已原位部署（2026-11-18）

852A7236 同一 DLL 通过 72 个三游戏绘制宿主、2 个原版 ZZMI 血条计算宿主和 4 个 MI/TAA 宿主；这是历史[计算交付](F6-MI-COMPUTE-20261118.md)。后续沿原始 Core 补两条契约：SRMI 需要实际 Dispatch 的 CS SRV/UAV 与原调用顺序；ZZMI 需要根据真实 RTV 和资源别名设定、恢复视口。用未改动的真实组件与独立 GPU 输出验证，整包的游戏表现另验收。

## NVFP4 精选合版：已原位部署（2026-11-17，73A73B55）

**73A73B55／33,653,248 B**：以A992完整光照保存点精选NVFP4与已完成TAA输入时间修改，保留MI按键、世界相机和HDR／AutoHdr；1976输入＋37静态库＋2生成头零漂移、Release exit0。接收审查发现的未就绪层早退状态遗漏已修：准入前移至颜色／导引／timer处理之前，12场景30检查和旧位置负控通过。

最终同DLL20／20宿主、16套定向公共检查及82真实DXBC检查通过；完整shared明确跳过。92权重／内核306.6MB已接到既有4个DLL加载位置，368路径SHA一致，原FileId／4条DLL硬链接／5项即时配置状态保持。本机4060仅证明新模型4/16/15拒绝且written=false；RTX50正向、游戏加载／画面／性能未验收，未改模型选择。详见[最终集成](F6-NVFP4-INTEGRATION-20261117.md)，总回执build/nvfp4-integration-20261117/delivery-receipt.json。

## NR 光照与细节分离候选：已原位部署（2026-11-17，A9925EB8）

**A9925EB8／33,425,408 B**，在175C0E71完整保存点合入独立光照历史，保留MI按键／世界相机／HDR。光照与细节分开稳定，严格深度／运动／原画拒绝保持，启动去偏／软拒绝样本量及材质边缘修订；每源帧完整模型，无逐帧Reset。光照使用4倍细节窗口、最多1秒，菜单已说明。名义基础88B/工作像素，实际512MiB预算与真实queue/fence/Reset退休保持。

1951输入＋37静态库＋2生成头零漂移，Release exit0；30097生产HLSL、27生命周期、987物理DXIL及最终同DLL33宿主通过，保留246按键／8618语言检查。受控内部区域光照误差相对旧重构下降93.4%～98.8%，不是游戏百分比；窄图边界及旧mtime构建失败回执保留，10CF未部署。原FileId／4硬链接／5项即时配置状态保持，完整shared明确跳过。**游戏新局加载、闪烁／拖影／性能仍待用户手动验收**；模型权重与内部状态未修改。详见[光照修订](F6-NR-ILLUMINATION-HISTORY-20261117.md)，总回执build/nr-lighting-repair-20261117/delivery-receipt.json。


## UnityUpscalerBridge REA 吸收交接（2026-11-17，未部署）

已反编译 0.4.4 的输入、HUDless 和 PlayerLoop 关键路径；原始 MCP 回执、伪代码和汇编保存在 `build/unity-bridge-assessment-20261117/`，REA 会话均已关闭，不必重做冷分析。已新增 TAA Session 时间历史：按成功当前输出测量输入间隔，源帧断续或超过 500 ms 时 Reset。五组相关测试和隔离 Release x64 通过，相关六文件构建后哈希一致；精确补丁只含本轮改动，未部署。原神／崩铁兼容尚未解决，继续保留现有输入；不要将 HUDless 前槽连续性检查解释为复用上一帧内容，也不要将 NGX Evaluate 当作真实 simulation 边界。详见 [REA 吸收记录](F6-UNITY-BRIDGE-REA-20261117.md)。

## TAA 大世界／HDR 自动修订：已原位部署（2026-11-17，175C0E71）

175C0E71／33,396,224 B，基于期间已交付78C70FC3完整MI按键保存点，保留9项并行输入，仅叠加本轮11项修改。1949输入＋37静态库＋2生成头零漂移，Release exit0；FileId／4硬链接／5项即时配置状态保持。

绝区零相机校验改为元素级float32后向残差，保留资源与投影拒绝；崩铁仅对完整0835字节、角色及实际R11视图声明scene-radiance HDR intent，generic仍unknown、效果域仍SourceValues。最终同DLL13／13宿主、12564公共检查及82真实DXBC检查通过；完整shared明确跳过。未捕获绝区零后期失败CB；NR Auto宿主采用显式源契约，不能替代游戏UI关开验收。两游戏画面／性能及加载仍待手动新局验收。[修订报告](F6-TAA-WORLD-HDR-20261117.md)，总回执build/zzz-world-nr-20261117/rebase-mi-input/delivery-receipt.json。F5上游NVFP4仍由另线同步，本版未包含。

## MI 公共按键处理已原位部署（2026-11-17，78C70FC3）

**78C70FC3／33,393,152 B**：已原位部署，原 FileId／4 硬链接／5 项即时配置状态保持，基于 8CBC5316 完整保存点，1949 输入＋37 静态库＋2 生成头零漂移，Release exit0。

移除 GIMIv8 名字／文件／固定四键限制，由公共声明表处理键盘组合键、多值／多变量 cycle、smart／wrap、条件及 Core／MOD 输入范围；焦点／菜单屏蔽、配对准入、locked 和变量／边沿／游标整体回滚保留。246 输入、8618 语言、40 adapter、186 文本 GPU、68 状态检查和最终同 DLL **118／118 合成宿主**通过，独立复核两项 P2 已修，最终具体缺陷 0。

完整 Core／整包仍未支持；SRMI 已越过 Key 拒绝，当前缺宿主 `$costume_mods`，ZZMI 仍缺真实 compute／store／位运算链。物理游戏输入、加载、画面／性能未验收；完整 shared 明确跳过，无需重复空 MI 测试，独立 NR／FG 问题保留。详见[按键交付](F6-MI-INPUT-20261117.md)、[ZZMI compute 合同](F6-MI-ZZMI-COMPUTE-CONTRACT-20261117.md)，总回执 build/mi-input-20261117/delivery-receipt.json。

## NR 大尺度光照调查交接（2026-11-17，未部署）

用户确认BED重构仍明显闪烁，主要为大尺度光照。已用当局同SHA模型与D119隔离宿主证明：真实模型输入冻结后，正常连续状态仍产生不同原始输出；逐次Reset可使冻结输入输出一致，但实际微小输入变化下反而更抖，不能直接合入逐帧Reset。九个诊断宿主通过；未修改生产或部署，不覆盖并行8CBC5316。后续转模型条件输入/内部状态和低频照明，不继续只放宽旧像素保留；真实移动/遮挡与游戏验收未完成。报告[F6-NR-MODEL-LIGHTING-20261117.md](F6-NR-MODEL-LIGHTING-20261117.md)，证据build/nr-model-lighting-20261117/，包含实际输入/模型原始输出hash与均值。

## MI 三游戏公共入口与基础契约已原位部署（2026-11-17，8CBC5316）

**8CBC5316…／33,387,520 B**：已原位部署，原FileId／4硬链接及5项即时配置保持。基于BED9894C并精选保留D1197720的TAA置灰修改；1948输入＋37静态库＋2生成头零漂移，Release exit0。

Runtime／菜单按真实exe共用三游戏入口，面板名MI、兼容schema不变；全局声明统一解析并保留locked写权限，持久化按游戏隔离且跳过locked；文本按声明执行SRC_ALPHA／ONE混合，真实context／fence及状态恢复保持。

最终同一DLL **112／112实际合成宿主**，8618语言／40adapter／185文本GPU／68状态／6361本地化检查通过。原神GIMI、崩铁SRMI、绝区零ZZMI完整Core仍未支持：当前首缺口分别宿主变量、Key契约和UAV store，均compiled=false／executed=false。完整shared明确跳过，真实游戏MOD／画面／性能未验收。此前PID15028“未发现异常”仅为空MI合版稳定性回归，FG Off+retain旧错误及NR画质反馈保留。[交付报告](F6-MI-MULTIGAME-20261117.md)，总回执build/mi-multigame-20261117/delivery-receipt.json。

## 当前交接：D1197720已部署，桥A845保持（2026-11-17 20:49 +08）

用户已手动退出，重跑既有部署入口成功：D1197720原位覆盖，FileId／4硬链接／5项即时配置SHA保持；相同.next已清理，桥仍A845117D。本版保留BED完整MI／NR基线并加入TAA两项强制常驻置灰。后续由用户手动重开验收；不要再按下方历史暂存记录重复部署。最终回执build/taa-residency-ui-current-20261117/deployment-final.json，delivery.json同步为DEPLOYED_IN_PLACE。

## 待精选集成：第八批精简0bd40fa（2026-11-17）

收到并核对提交0bd40fadc992237575277a55700944dfef449310／父1cbd3be、推送回执和候选完整SHA；38项源码净减241行，含报告共39提交路径。该线报告Release、9套公共回归、77生产检查、947导出一致及1943输入零漂移；接收会话未重跑这些检查。5DF1039C隔离DLL排除了共享MI／NR／TAA等WIP，仅为审查证据。后续须以当前完整保存点精选集成，并核对前序后端／第七批依赖；本通知未构建或部署，安装仍D1197720，无.next。详见[第八批报告](F6-DEAD-CODE-CLEANUP-8-20261117.md)，接收回执build/dead-code-8-handoff-20261117/receipt.json。

## 历史交接：桥A845／安装F6 BED9894／待替换D1197720（2026-11-17）

Neo桥通知已核对：A845117D，源码8984af89；其中12031ACF仅为通知时F6快照，后续NR修订已部署BED9894C。本会话仅为尚未交付的原TAA置灰需求重合版，保留BED完整保存点，仅加3项界面修改；D1197720 Release／6361本地化检查通过。DLL被占用，当前D119为.next，安装仍BED，桥A845不变。原FileId／4硬链接／5项即时配置SHA保持。手动退出后重跑build/taa-residency-ui-current-20261117/Deploy-Current.ps1；不要使用旧7844候选或旧基线部署入口。未操作游戏或改配置；HUDless真实来源和游戏FG组合仍未验收。完整证据见[TAA交付](F6-TAA-RESIDENCY-UI-20261117.md)。

## NR 重构移动噪声修订已原位部署（2026-11-17，BED9894C）

用户补充原神 PID69628／20-21-27 录像，确认此前仍有闪烁，旧版画质验收未通过。本轮修复移动结构上的亚像素历史限制导致降噪失效：从已验证原画／NR邻域估计各通道信号，补偿可信插值损失，再进行时域降噪。沿用细节保留深度／运动及用户翻转选项；严格拒绝与真实queue／fence退休保持，无新纹理、dispatch或等待。

最终 **BED9894C…／33,376,256 B** 已原位覆盖既有 local/F6-ASI；原FileId、4硬链接及5项即时配置SHA保持，无.next。基于期间已部署12031ACF完整MI保存点合版，1943输入＋37静态库＋2生成头零漂移，Release exit0，保留并行MI／Reflex／FG／模型修改。

同一最终DLL **20／20宿主**通过，生产HLSL13581、26生命周期及物理生产DXIL329检查通过；17Hz结构叠加噪声测试中，移动交替噪声误差比约0.01522、随机噪声约0.3357，均为合成结果。先前TAA首帧失败负控及回执保留；最终继承MI保存点宿主自身GPU预热完成同步，未放宽产品Busy或逐帧断言。完整shared明确跳过。**新候选的游戏加载、闪烁改善、残影和性能仍待用户手动验收。** 详见[F6 NR稳定性修订](F6-NR-RECONSTRUCTION-STABILITY-20261117.md)，总回执build/nr-reconstruction-severe-20261117/delivery-receipt.json。下方为历史阶段。

## MI 有序执行候选已原位部署（2026-11-17，12031ACF）

**12031ACF…／33,373,184 B**：已原位部署，原 FileId／4 条硬链接及5项即时配置SHA保持。保留期间并行6321ECD3的NR移动细节、皮肤／AutoMask、FG身份和Reflex修改；1943输入＋37静态库＋2生成头零漂移，干净生产编译及最终重链接exit0。

单一VM采用有界Frame／PC／调用栈，在真实效果／原始边界后继续求值；语义journal按成功前缀提交，同一retained packet追加owner，新参数reader只追加上传，真实所属context／fence退休和partial quarantine保持。后段拒绝不重放原draw。

最终同一DLL **48／48实际图形宿主**、8540语言＋40 adapter及85输出观测检查通过；正常有序query均after effect，后段失败保留前缀像素，TAA／NR／HDR／压缩回归通过。完整shared明确跳过。**本版游戏加载／画面／性能、完整三游戏Core及Rocket整包仍未验收／未完成**；此前PID73040空MI“未发现异常”仅为常规回归，不覆盖独立NR画质反馈。详情见[F6 MI有序执行报告](F6-MI-ORDERED-20261117.md)，总回执build/mi-ordered-20261117/delivery-receipt.json。

## 崩铁 TAA 常驻控件置灰：待替换7844ECB2（2026-11-17）

用户最新要求是TAA下置灰两项强制常驻，已实现并通过Release／本地化6361检查。基于6321完整保存点只改3项界面输入，保留皮肤、NR、MI、HDR及Reflex。部署结果STAGED_NEXT_FILE_IN_USE；安装DLL仍6321，候选7844位于同目录.next，4硬链接和5项即时配置身份保持。用户手动退出后运行build/taa-residency-ui-20261117/Deploy-Current.ps1完成同一原位替换；不要将暂存当成加载或画面验收。详见[F6 TAA常驻控件交付](F6-TAA-RESIDENCY-UI-20261117.md)。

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

## NR重构(实验性)已原位部署（2026-11-17，4B6D0AC3）

当前 **4B6D0AC3…／33,337,856 B** 已原位覆盖既有 local/F6-ASI；FileId／4条硬链接／5项即时配置身份保持，无.next。保留并行已部署8AA915E5的MI动态参数19项差异，精选合入ResolvedScene网格与完整unpack条件；1935输入＋37静态库＋2生成头保存点零漂移，Release exit0。

神经渲染 → 多帧NR复用 新增 **NR重构(实验性)**，默认关闭。对有符号NR修改量做保边空间滤波、严格深度/运动/原画拒绝、短历史重构与Antilag；每源帧完整模型，关闭恢复旧复用设置。支持DX12及DX11→DX12、HDR和已完成unpack的压缩输出；Vulkan保留既有功能，本实验不支持。基础历史56B/工作像素，继续执行512MiB预算与真实queue/fence/Reset退休。

同一最终DLL **20/20宿主**通过；WARP生产函数13484检查＋2项mutation、26个历史生命周期case、物理NVIDIA生产DXIL329检查通过。随机噪声MSE降低89.69%，稳定单像素线对比保留99.69%，突变第二源帧误差0.0008008；均为合成测试。HDR相同90帧输入开/关87帧有实际RGB差异，alpha/source保持。完整shared回归显式跳过。

**游戏画质、残影、耗时和新局加载身份仍待用户手动验收。** 建议首次使用默认0.85/0.45/100ms/0.75；拖尾缩短历史或提高响应，偏软降低空间降噪。未修改启动器/profile或操作游戏。详见[实现与验收边界](F6-NR-RECONSTRUCTION-20261117.md)，总回执 `build/nr-reconstruction-20261117/delivery-receipt.json`。以下部署为各历史时点。

## MI 动态参数首批候选已原位部署（2026-11-17，8AA915E5）

当前 **8AA915E5…／33,241,600 B** 已原位部署既有 local/F6-ASI；FileId／4 硬链接／5 项即时配置身份保持，.next=false。以 C90E8B52 完整保存点隔离覆盖 14 项 MI 生产及 5 项测试输入，保留并行 HDR／NR／Look 与创建修复，1932 输入＋37 静态库＋2 生成头零漂移，Release exit 0。

参数由有限值域枚举改成统一 CPU 已提交图像＋packet reader 快照，动态 TIME／PRE／POST 保持顺序、revision 与真实 fence 退休；64 是同时 reader 容量。纯 CPU native POST 不消耗 GPU reader，不受 active predicate 影响；公共写入拒绝 NaN／Inf。最终同一 DLL **38／38 宿主**、8330＋40 公共检查、WARP／硬件各 4100 参数图像／25133 检查通过，完整 shared 明确跳过。

用户已完成本版原神测试：PID98928／8e5d37c，反馈“未发现异常”；创建拒绝未重现，SR／NR／FG 有成功记录。FG Off+retain 再次 eErrorInvalidState 后真实 queue/fence drain 与 FreeResources=eOk 恢复，独立问题未修复。MI 输入为空，不是 MOD 效果验收；加载内存 SHA／退出码未知。证据 `build/mi-parameters-20261117/game-98928/post-deployment-game.json`。

**本轮仍是动态参数首批候选，完整三游戏 Core／Rocket SetTextures 整包、有序效果 VM、通用 compute／keys 尚未完成。** 本版用户回归已完成，继续开发；不要求反复测试相同空输入基线或配置已知不支持整包。详见[实现、测试与交付报告](F6-MI-PARAMETERS-20261117.md)，总回执 `build/mi-parameters-20261117/delivery-receipt.json`。下方部署均为各历史时点。

## D3D11 创建入口路由修复已部署（2026-11-17，C90E8B52）

最新 **C90E8B52…／33,260,544 B** 已原位覆盖既有 local/F6-ASI；FileId／4 硬链接／5 项即时配置身份保持，无 `.next`。部署前检测并行 91E0D994，最终基于其完整保存点重新隔离构建，只覆盖 D3D11_Hooks.cpp／HookOwnership.h 及 4 项测试文件，保留并行 HDR／NR／Look 和两批精简。1929 输入＋37 静态库＋2 生成头零漂移，Release exit 0。

七类创建方法按实际实现路由，覆盖／卸载同步，Buffer 不用外层调用者数据覆盖内层实际或未知初始化；事务拒绝新增 phase／method／Win32／abort。真实 Detours＋WARP 生产提取 fixture 复现旧版第二实现 `0x10DD`、新版通过；4 公共 suite、最终 DLL 36 宿主全过，完整 shared 明确跳过。HDR 历史开／关相同 90 帧输入有 83 帧实际 RGB 贡献。

**下一步由用户手动重开原神，测进入场景／转视角／菜单与既有 SR／NR／FG，再绑定新局日志分析。** 旧 PID78824 的三次拒绝缺少 phase，不将代码复现直接断言为游戏唯一根因；加载内存 SHA、实际画面与性能未验收。完整三游戏 Core／Rocket SetTextures 整包仍不支持，不要求用户填写已知无效的 MOD 配置。证据与接续见[本轮报告](F6-D3D11-CREATION-ROUTING-20261117.md)、`build/mi-creation-routing-20261117/delivery-receipt.json`。下方均为历史阶段。

## 崩铁 HDR 细节反馈与 Look 输入合版已部署（2026-11-17 15:07:39 +08）

当前 **91E0D994…／33,230,336 B** 已原位覆盖既有 local/F6-ASI；原FileId、4条硬链接及5项即时配置／状态SHA保持，无.next。保留已部署MI S2并合入da9b028／744a191精简，未带入共享WIP或第五批精简。

全局／逐层16项Look允许数值输入超拖动范围，INI精确往返、继承及GPU上传均保留；全部模型层皮肤结构和最终皮肤细节／颜色范围-1～20。崩铁HDR自动曝光细节历史改在最终Resolve后使用固定场景域，独立compute避免新增主shader候选的宿主挂起；真实queue／fence／Reset、fresh回退与guide门保持。显式HUDless消费及相机／TAA guide整理已合入，真实游戏HUDless来源仍未知。

Release exit0；同一最终DLL **33／33实际受控宿主**通过，Look输入／保存178项及生产HLSL738项、TAA／历史／HUDless／MI定向检查通过。HDR工作224×224→输出256×256历史开／关90帧对照，83帧出现实际RGB贡献；完整shared明确跳过。1927输入＋37静态库保存点零漂移。

**游戏新局加载、崩铁细节效果／残影及性能仍待用户手动验收。** 未修改启动器设置、profiles或操作游戏；桥由Neo另行管理，未随本版部署。详见[交付报告](F6-TAA-DETAIL-LOOK-20261117.md)，总回执build/taa-detail-feedback-20261117/delivery-receipt.json。下方为各历史阶段。

## MI S2 基础绘制与 TAA 共存候选已部署（2026-11-17 06:15:35 UTC）

当前 **ED86AD4D…／33,257,984 B** 已原位覆盖既有 `local/F6-ASI`；FileId／四条硬链接／五项即时配置身份保持，无 `.next`。以 S0／S1 的已验证隔离树精选加入 S2，1927 源／构建输入＋37 静态库冻结，Release exit 0。

统一 typed raster 接入既有 TAA、consumer、最终绑定观察与 depth；MI 接管请求不产生虚假额外 observation。实际 provider state-switch 曾在 MI ownerMutex 内重入绑定并 terminate，现于绑定入口、取得锁前排除内部执行，保留方法覆盖与事务所有权。没有递归锁、扩大资源池或删拒绝条件。

最终同一 DLL **32／32 实际宿主**及 **10354 项定向检查＋Detours 回归**通过；完整 shared 显式跳过。全部为受控 fixture，非游戏验收。源码、失败定位与最终证据见 [MI S2 报告](F6-MI-S2-20261117.md) 和 `build/mi-raster-20261117/delivery-receipt.json`。

**接下来由用户手动新局测试。** 当前安装 MI INI／组件仍为空，不得替用户改启动器／profiles。完整 Core、通用效果 VM、动态参数、compute、Pool／Region 与三游戏整包尚未完成；仍按 S0 缺口及 S3—S6 推进，不把本候选当完整 MI。下方“未部署／未实现”为各历史时点。

## MI S0／S1 首批候选已验证，未部署（2026-11-17）

接续内建 MI 实施：语言／VM 与 DX11 类型边界、宿主设置映射已拆出；92 项生产语义、40 项 adapter／生产匹配及路由回归通过。最终候选 **8E976BCF…／33,255,424 B** 用 `build/mi-internal-start-20261117/isolated/build.ps1` 清理后完整构建，1926 源＋37 静态库零漂移；四组同 DLL 创建时序宿主通过，晚接入不补造旧对象。宿主使用显式 readiness barrier，尚非真实游戏加载链证明。

公开三游戏 Core archive、shader 和数据已固定；Core INI 21／4／16 均加载，分别在资源 `!==`、RenderText 状态、`global locked` 首拒绝，均未执行。**本轮未部署，S0 完整门槛与 S2—S6 未完成；下方部署身份仍按原报告读取。** 下一步补代表 Mod 和上游效果可见时序，再闭合 MI／TAA／depth 的实际 raster 事务；见 [MI 实施记录](F6-MI-S0-S1-20261117.md) 与 `build/mi-internal-start-20261117/verification.json`。

## FG 输出 FPS、状态、Reflex 与英文合版已部署（2026-11-17 12:06:52 +08）

当前 F6 **4E8D796F…／33,251,328 B** 已原位覆盖既有 local/F6-ASI；FileId／四条硬链接／五项即时配置与状态SHA保持，无.next。以EE231043保存点完整隔离合入本轮FPS/状态/Reflex/英文、TAA E2A6的28项精选差异及精简8cd99b9/237f2ce两批，保留D78D私有DXGI与原生RenderOwnerScope。MI模型替换及后续未冻结精简不属于本版。

监控新增源API Hz及真实SDK总输出FPS（含FG），未知不按请求倍率推算；统一生产快照解决TAA/未知倍率误报关闭，过期样本不续命。source Reflex等待移至本调用释放Present/provider guard之后，Native ZZZ以真实sdkFrame绑定可选lease；generic UI allocator补真实Busy计时，GPU/fence/FG准入/用户cap保持。英文2104词条／2233项UI字面量／7负控通过。

最终隔离Release exit0，1921源＋37静态库1958项零漂移，2生成元数据单列；11公共定向suite、SDK采样/observer/source scheduling与**10/10同一DLL实际宿主**通过，覆盖packed全尺寸/恢复/NR、崩铁continuity/source返回及两DX11后端SR前滤镜。完整shared回归显式跳过，基线静态问题保留，非全套通过。

**游戏新局加载、实际FG显示、Reflex降幅、NR/FG残影、崩铁Auto色块及ZZZ低精度/深度运动仍待用户手动验收。** 本版没有新游戏性能结论。最终总回执 build/f6-monitor-reflex-en-20261117/delivery-receipt.json；[实现、来源及验证报告](F6-MONITOR-REFLEX-EN-20261117.md)。下方为各历史阶段。

## TAA HDR 数值域、后处理回放与 FG 方向合版已部署（2026-11-17 08:02 +08）

当前 F6 **EE231043…／33,230,848 B** 已原位部署既有 `local/F6-ASI`；原 FileId、四条硬链接、五项即时配置与状态 SHA 保持，无 `.next`。以已装 D78D 的完整源码保存点合版，保留私有 DXGI 隔离与原生 RenderOwnerScope；冻结 1912 项源文件和 37 静态库，最终 1949 项零漂移。共享 root 的其他 WIP 未带入。

修复 Auto／直通颜色在降分辨率残差合成中裁到单位范围、导致模型零编辑仍改色的问题；R11 内部 NR 工作面改用 FP16，原格式回写保持。TAA 的 HDR 声明与未知 transfer 分开记录；FG 已准备 guides 仍应用三项独立方向设置，producer 事实在执行 guard 内、推进帧前发布。五种实际后处理程序新增独立高分辨率 GPU oracle。

最终同一 DLL **13/13 实际宿主**通过；HDR GPU **648 项零失败**，五种 consumer **40 组／3346 项、最大像素差 0**，公共定向 **12600 项＋17 组**通过。共享回归的两个旧问题均在 D78D 保存点复现：旧 HEAD 函数比较失效、source pacing CPU fixture 缺少声明；其余共享尾部通过，不能报完整公共全套通过。

**实际游戏加载身份未知；Auto 色块、崩铁 0.6 最终清晰度、FG 方向和绝区零 TAA／大世界挂起仍待用户手动验收。** 未新增游戏性能结论。完整身份、保存点与证据见 [本轮报告](F6-TAA-FG-HDR-20261117.md)。下方为历史阶段。

## 历史：SR 前滤镜私有交换链隔离与原生设置边界已部署（2026-11-17 07:26 +08）

当前 F6 **D78DB7E3…／33,225,216 B** 已原位部署既有 local/F6-ASI；FileId／四条硬链接／五项即时配置与状态SHA保持，非.next。以580D冻结基线集成7项生产cpp与私有调用header，源码保存点1909项／37静态库；并行HDR、NR、FG与FactoryHookTarget未封版修改未混入。

修复滤镜owned factory／隐藏交换链进入公共DXGI路由、覆盖游戏互操作归属的问题；私有同步调用直通原始入口并排除后置observer，真实提交与完成退休保持。另补齐原生DX11 SR的既有RenderOwnerScope，解除滤镜设置依赖先发生普通Wrapped Present的隐式条件。

最终同一DLL **10/10实际DLL宿主**及六个公共定向suite通过，Release exit0。四种SR／public factory组合均唯一公共interop owner、零额外plain／wrapped接管，三阶段12连续当前像素正确。580D两条旧版负控虽像素通过，均检测到额外plain=1、wrapped=1；不能只靠像素证明公共归属。完整共享回归显式跳过，游戏新局加载、滤镜画面、SR+NR+FG、HDR与性能仍待手动验收。MI交给Astra；TAA并行HDR成果待另行合入。详见[私有边界与验证报告](F6-BEFORESR-PRIVATE-BOUNDARY-20261117.md)。下方为历史阶段。

## 历史：崩铁 TAA 全尺寸回放与 NGX 连续性修订已部署（2026-11-17 05:51 +08）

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

## SR 前 ReShade 颜色认证已部署（2026-11-16 23:27 +08）

桥 **D970EADB…／1,261,568 B** 已原位覆盖既有候选DLL；FileID／一条硬链接／九项即时保护SHA保持，无.next，Fsr2TraceColorProducers仍1。F6保持并行NR线当前 **F036E363…／33,085,440 B**，本轮未写F6 DLL或改配置、选择、profiles、数据库及游戏状态。

已按真实producer程序、当前CPU常量及整图写入自动认证一次sRGB，独立于诊断采集；未知仍拒绝滤镜。精确15文件合并，其他132项保持，147项源冻结。三个全新构型完整编译0警告错误，完整CTest **104/94/69**，最终诊断／正式ON各四项实际F6+Core+NVIDIA SR联合 **8/8**；512→384→512六帧逐像素证明滤镜在SR前被消费。

**本轮已部署，尚待用户手动新局核对加载、滤镜画面及NR/FG组合／开销；不宣称延迟、残影或闪烁改善。** 详见[本轮交付](F6-BEFORESR-TRANSFER-20261116.md)。桥部署回执位于 Neo-FSR-Bridge/build-neo-release/producer-transfer-srgb-20261116/deployment.json；下方安装身份均为历史时点。

## 原神 NR 时域降噪与预览交付（2026-11-16 22:17 +08）

最新磁盘 **F036E363553817CD10640D3B0A3E51D34C7C8180EDCB51AB6FBEF9251C1BECD8**／33,085,440 B，已原位覆盖既有local/F6-ASI，FileID／4硬链接／16项即时保护SHA与桥9A129782保持，无.next。并行3D72八项修复已核保留；未修改设置、选择、profiles或操作游戏。

用户最新严重噪点、闪烁与转视角发白反馈尚未实机验收。已将逐通道峰值保留改为signed residual双时间尺度统计／历史整形／启动预热，避免首帧偏色和长短串联滤波；native模型guides当前相位准备与原始history guides分离。无效motion／越界／跨深度仍拒绝，floor不越权，不靠降低用户最终稳定参数。预览恢复SourceOutput实际私有DIRECT list，纯模型／最终答案直接采样；常显producer/output原因与Present限频serial／source／recording／queue／fence进度，不把Reset丢弃或输出提交称为GPU完成／scanout。

最终Release exit0、生产HLSL8383检查、原birth／adjacent-raw负控、16套定向＋shared、19历史运行时、实卡嵌入DXIL2×329、最终DLL3＋3宿主均通过。原神游戏加载／像素与性能仍未知；旧39776的model28.77ms、history4.41ms为inclusive elapsed，不相加推端到端改善，不删pacing或GPU wait。用户手动新局后核新加载身份，先比较NR输入／当前NR／融合结果／稳定权重及 `F6 preview`，再验旋转相机、遮挡、人物细节和长尾。

完整[报告与研究来源](F6-NR-TEMPORAL-PREVIEW-20261116.md)，证据 `build/nr-temporal-preview-20261116/`，只认 `artifact-final/`、`delivery-*`及最终部署回执；初始dirty与最终源码副本可回退，未提交。构建时1890输入0漂移；后续一项并行test工具改动单列，未回退。下方3D72／A695及其他身份均为历史；崩铁全尺寸SR、ZZZ TAA等未完成项保留，不复用旧会话或过期子智能体。

## 崩铁 NR 回源修复已部署／绝区零仍无替换（2026-11-16 21:37 +08）

当前磁盘 F6 **3D728BC2…／33,060,864 B** 已原位部署既有 local/F6-ASI；FileId、4硬链接与16项即时保护SHA保持，无.next。修复Present→源NR的退休入口和SR Apply过渡context误判；最终独立产品Release exit0、7套定向回归、两DX11后端实际DLL 6+3例、真实shader68检查通过。菜单Apply的实际游戏重建、加载、画面与性能尚未验收。

**崩铁0.6仍为1536×960 DLAA再放大，未实现全尺寸SR；绝区零PID39836仍121候选／0 ready，TAA替换未完成。** 最新采样改为真实输出签名、typed view及同owner的raster→temporal联合记录，真实B12两后端均1 seed+7 joined；这是诊断验证，不是游戏支持成功。PID39684第一次NR停写比首次SR Apply早11.39秒，不能混为同一触发。

本次由已部署A695源码保存点合入8个本轮产品文件形成独立构建，源码观察0漂移；共享树另一轮NR时域／预览WIP未混入交付且保留。不要以共享build/out或当前dirty树代替本版来源。报告：[本轮修复与未完成项](F6-NR-SR-APPLY-ZZZ-JOINED-20261116.md)，总回执：build/taa-sr-apply-20261116/delivery/receipt.json。下方安装身份和验收状态均按历史时点理解。

## 原神 PID728：反馈退休与复制等待修复已部署（2026-11-16 19:55 +08）

最终 F6 **A6950905…／33,043,968 B** 与共享桥 **9A129782…／1,195,520 B** 已原位部署既有目标，FileID、4/1 硬链接保持，无 .next；15 项即时保护 SHA 不变，Fsr2TraceColorProducers 仍为 1。保留并行 4512 的 NR/ZZZ 产品改动，未改用户配置或操作游戏。

本局确认旧 SR feature 停止 Evaluate 而未 Release，使已 GPU 完成的三代 recording 未 Reset，反馈长期 pending=3；现由真实 owner/fence 闭合闲置记录。复制路径分离 allocator/texture 槽，写前保留共享 reader GPU Wait，减少不必要的 CPU 槽等待；桥默认停用首帧/600 周期同步像素诊断。实际双代像素及去 Wait 负控、19 history 场景、七组选定公共回归及共享 tail、最终 F6 实际 DLL 3+3 例、最终桥三配置 104/93/69 与四联合全部通过。

**本版游戏加载、延迟和反馈画面尚待用户手动新局；NR 模型约 30ms 成本仍在。SR 前滤镜仍受真实 producer transfer unknown 阻塞，本轮未放宽准入。** 详见[本轮报告](F6-GENSHIN-LATENCY-FEEDBACK-20261116.md)及 `build/genshin-latency-feedback-728-20261116/deployment-verified.json`。下方 4512、CF0 等部署均为历史时点，不能作为当前磁盘身份。

## 崩铁 NR 关闭状态已核实／绝区零采集修复已部署（2026-11-16 19:29 +08）

最新F6 **4512362E…／33,043,968 B** 已原位部署既有local/F6-ASI；FileId／4硬链接／12项即时保护SHA保持，无.next。崩铁PID1704明确记录NR enabled=false，3300次TAA当前输出回写不能作为NR执行证明；截图源0表示尚无观测，旧界面误显示“缺失”。现在区分关闭、尚未观测、实际资源状态，保留上次完成及独立反馈开关。没有修改用户配置或操作游戏。

绝区零PID31108仍84候选／0 ready／0 SR，唯一CB全unknown。已修复无关draw耗掉producer帧窗口及unknown首样本后不能及时采实际写入的问题，两个DX11后端延后producer实测通过；**绝区零TAA替换仍未完成**。Release exit0，最终实际DLL 5+3例、定向测试与真实shader62项通过；完整公共套件未全跑，本版游戏加载、NR画面与性能未验收。

完整证据和接续见[本轮报告](F6-NR-DIAGNOSTICS-ZZZ-CAPTURE-20261116.md)、`build/taa-new-runs-20261116/delivery/receipt.json`。最终产物固定于 `delivery/product-final/`；共享build/out已由并行构建更新，不能替代4512交付。源码保存点1236项；构建前后存在4项已记录漂移，不能声称隔离构建或零漂移。下方CF0及其他部署均为历史时点。

## 星铁0.6源尺寸NR／绝区零诊断：已原位部署（2026-11-16 18:52 +08）

最新F6 **CF0D8860…／33,035,264 B** 已原位覆盖既有local/F6-ASI；FileId／4硬链接／即时12保护SHA保持，无.next。星铁PID43228已证实14100次当前DLAA输出，1536×960与Present2560×1600的NR guide错配改为同次SR源尺寸NR，持续细节历史与写回mutation收据已修。绝区零精确B12建立完整same-draw/producer诊断，尚缺新局raster jitter与运动契约，**仍不授权替换**。

最终Release、实际DLL两后端7例、真实shader62、source NR/feedback与晚切换补采通过；星铁抗锯齿观感根因、两游戏本版加载/画面/性能仍待用户手动新局。完整身份、修复与接续见[本轮交付](F6-TAA-ZZZ-SOURCE-NR-20261116.md)，证据在 `build/taa-zzz-adapt-20261116/delivery/`。下文安装与待测结论均为各历史阶段；保留并行原神桥交付，不恢复配置。


## 原神 PID44888 闪烁接续（2026-11-16）

桥 **CF7DF084…** 已于18:48:15 +08原位部署，既有文件身份/链接保持，无.next；并行TAA安装F6仍 **2C6A1530…**。真实照明误识别已用原局shader/绑定证实，动态角色匹配、完整缓存验证、render/display环内令牌选择已统一修复。最终100/90/69三完整矩阵与当前2C四例joint全部通过；相同最终夹具旧727两入口失败、新版12轮保持假Draw原生像素并交付同token真SR当前像素。

下一局核对新桥启动身份与真正累积的producer；真实transfer仍unknown，不按错误照明shader猜motion或解锁滤镜。用户“帧数改善”记录为体感，新桥闪烁、性能及滤镜尚未游戏验收。9项部署前保护保持；intake后外部改动的两份崩铁INI原样保留，不恢复旧值。详见[本轮报告](F6-GENSHIN-FLICKER-20261116.md)与桥 `build-neo-release/flicker-candidate-admission-44888-20261116/`；无需重复已过矩阵/部署。仅用户操作游戏。

## 星铁成功局与绝区零接续（2026-11-16）

用户已确认PID31040崩铁TAA成功；末次采样9900／9900／9900当前输出，安装仍2C6A1530…。只读[性能审计](F6-TAA-PERFORMANCE-20261116.md)已固定完整日志和68个NR已完成GPU样本，当前未实施优化。优先保留成功公共事务，再收敛复制/重复getter/全draw分配与锁，GPU区间不能直接作独占成本。

用户随后要求支持绝区零TAA。已固定PID33600会话与381份shader/metadata，`build/taa-zzz-run-33600-20261116/`；同一安装DLL、加载内存SHA UNKNOWN。当前0ready/0selection/0evaluate；真实主resolve **PS-B12FF59247A26796**、非线性motion、cb0[140].zw与MRT输出正在闭合。不要套用星铁投影来源或旧ZZZ槽位。本轮未为绝区零构建/部署，亦未控制游戏。

## 星铁 TAA 深度覆盖接续（2026-11-16）

先读[本轮交付](F6-TAA-DEPTH-COVERAGE-20261116.md)。最新安装 **2C6A1530…／33,011,200 B**，15:28:37 +08:00原位部署既有local/F6-ASI，FileId／4硬链接／新基线12项保护SHA保持，无.next。完整SHA、生成头与1722项输入、共享dirty源码/patch、最终实际DLL及负控回执在本局fix；只认artifact-final/与tests-final/，E13中间失败保留，未reset并行线或修改用户配置。

PID38396仍0ready/0selection/0evaluate；上一版projection jitter在本局持续到frame4500。本次主PS0835被旧DS状态guard拒绝，29份无ds0只是无DSV强线索，实际desc未知。现直接读取OM实际DSV/完整state，在无附件或无条件比较时允许，有depth/stencil筛选仍拒绝；原draw与真实GPU退休不变。诊断补显式DS字段；限频按上次发布reason/ready比较，避免早期稳定变化永久漏报。

最终实际DLL **29／29＋27／27**；正例18帧和长时91帧SR，bound read-only LESS负例320原帧／0SR，旧4E48两例负控；自动224／真实矩阵141／真实shader50／Pass9725及共享tail通过。NR/FG宿主关闭、native Shutdown1旧失败未重测。**尚无本版游戏新局或画面/性能验收**。用户手动重开后核当局PID与加载身份，先检查PS0835的dsv_bound/default/descriptor/coverage，再看最终reason、ready/selection/evaluate/current outputs；不把绑定、CPU返回或宿主像素当游戏最后写者/完成证明。

## 原神 PID50264：卡顿链修复与滤镜采集最终部署（2026-11-16）

UTC08:02:30 将最终桥 `727BDF6D…`／1,190,400 B **DEPLOYED_IN_PLACE** 至既有 `candidate-before-sr-ao/FSR-neo-AO.dll`，原 FileId/链接保持、无 `.next`，九项配置/核心SHA及 `Fsr2TraceColorProducers=1` 保持。F6 保留并行星铁线当前 `2C6A1530…`／33,011,200 B，四硬链接保持；已用该实际安装字节重新跑最终联合，本线没有覆盖旧F6。

继承固定500ms释放修复、同Draw实际depth/motion SRV及provider变更前输入拒绝，移除按尺寸/可读布局猜选DSV。新增一次性实际VS/PS/CS输入view/资源/sampler/OM状态，实际原Draw/Dispatch返回及Copy/Clear/Update覆盖失配采集；不持有输入纹理引用、不读纹理内容、不增加场景绑定表。EVENT仅退休常量副本，CPU返回不是GPU完成，Map/Resolve/间接/Context1等未观察范围明确列出。

最终三构型实编exit0、77/72/56次CXX、编译器/LNK警告错误0，product map独立DllMain均归主CPP；诊断 **98/98**、正式ON **88/88**、OFF **69/69** 通过。最终727桥＋当前2C F6的release/caller-sRGB/neo-guide-reject/neo-unknown **4/4**通过；有效实例当前像素/三尺寸代次和仅初始provider switch保持。独立A469项/B520项、旧A类和实际DLL四入口各3轮绿色像素正确但旧writer仍真、新B正确拒绝的负控已固定。详见[本局报告](F6-GENSHIN-STUTTER-20261116.md)。

**真实producer transfer与第二实例motion编码仍unknown；SR前滤镜、大世界卡顿/NR闪烁改善和本版实际加载仍待用户手动新局。** 不把宿主/部署当游戏验收。新局采集由最终727桥自动取得，用户无需手动绑定场景资源。FSR保持本轮产品冻结，待新局证据后再推进编码契约。


## 星铁 TAA 投影接续（2026-11-16）

先读 [投影适配交付](F6-TAA-PROJECTION-20261116.md)。PID54276 的30份已知motion常量与24份同帧场景比较已确认实际光栅jitter；新增每帧typed来源已接通AutoResolve／Probe／Begin，不再等待resolve内未使用的jitter常量。精确实际PS137B…／VSF9C…字节身份、当前相机、motion／depth、CB写入和owner代次共同约束；已修审阅发现的真实DrawIndexed入口遗漏，未知／过期／多相机拒绝，35秒取证结束后来源继续工作。

当前安装 **4E48CC0D…／33,009,152 B**，14:16 +08:00原位覆盖既有local/F6-ASI，FileId／4硬链接／新基线12保护SHA保持，无.next。包含并行BCF释放修复；共享dirty快照及完整输入清单保留，未改配置、启动器选择或控制游戏。Release83秒、实际DLL **25／25＋23／23**、91帧长时正例和旧3BE7负控通过；自动217／投影141真实样本／shader50真实resolve／事务314及定向hook＋共享尾部通过，未跑全部公共套件，原生vendor Shutdown1旧失败未重测。

**游戏验收仍未完成**：PID54276是修复前0 SR局，本版尚无新局加载和真实动态相机／画面／性能证据。下一次用户手动测试后读取当局日志，绑定加载身份，检查 `TAA projection jitter`、ready／selection／evaluate和current_outputs。若仍拒绝，按实际reason定位；不猜零、不放宽资源或退休条件，不重复无变化的构建测试、不催测。固定总回执 `build/taa-starrail-run-54276-20261116/receipt.json`，下方安装身份为历史。

## PID50264 周期停顿接续（2026-11-16）

先读[卡顿报告](F6-GENSHIN-STUTTER-20261116.md)。当前安装 F6 已更新为 `BCF063C6…`／32,997,888 B：Release 统一实际退休准入，删除无条件 500 ms；四链接保留，无 `.next`，九项保护 SHA 不变。生产函数体 70 检查及退休绕过负控、真实退休 WARP 15／492、实际 DLL release/native/sRGB/unknown 四例通过；旧 DLL 同宿主 531 ms 负控保留。源码/构建/测试/部署在 `build/before-sr-run-50264-20261116/f6-fix/`，产品输入 1,711 项无漂移。

FSR 正在修桥第二实例 format48 motion 被强建 10 位 view 的通用缺口；不要手动加场景槽位，不凭格式猜解码。桥产物和联合测试/部署待补，尚未通知用户新局就绪。PID50264 的 trace1 已授权设置并成功采到 producer；真实 transfer 仍 unknown，游戏滤镜和修复后卡顿仍待验收。保留并行 TAA 和全部后端语义。

## BeforeSR 联合接续：隔离链路通过，待真实producer编码（2026-11-16）

先读[联合报告](F6-BEFORESR-JOINT-20261116.md)。新增生产BeforeSr.cpp caller及真实Neo组合，最终控制9/9；FSR新诊断B330及正式ON6553各一项实际DLL联合通过（PID40092／52300）。明确sRGB真核滤镜像素由vendorSR消费；unknown/失配拒绝且当前SR继续。内部区域RGB±5、512→384→512、替身query0、一份INI/选择保持；最终三套F6均固定并行线已安装3BE7F606…／32,997,888B副本（早期62CB控制独立保留），本线无F6产品构建部署。源码快照与回执在build/before-sr-joint-20261116，保留早期失败和旧桥控制。

FSR已原位部署B330诊断桥至当前实际候选，FileId/链接/INI保持，部署回执见联合报告。下一步须用户手动启用原神实际F6及Fsr2TraceColorProducers=1后新局取证；当前DB False不回填12:19历史。先闭合同PIDprovider发现/求值，再分析真实writer shader/CB，未知继续拒绝。原生DX11暂不支持BeforeSR，不能擅自切用户后端；不改TAA并行线，不把上述宿主当游戏画面/性能验收。

## 2026-11-16 接手：PID42720 后续

本次用户已完成手动星铁测试，证据目录为 `build/taa-starrail-run-42720-20261116/`。PID42720 日志固定为 SHA256 `4B807DEB086BEB6EF4B3891C85D709FDB0D2CEA6EE8D14A36D64D066E43CD9E6`；117 个候选全部未 ready，selection/evaluate 均为 0。TAA 主 shader 的颜色、history、motion、depth 关系和 motion→TAA 对象/view 关联已保存，但 jitter 仍无授权证据，不能自动替换。

采集器当前实现使用独立 Present 帧号、四段定时窗口（0/5/15/30 秒，每段 8 个连续源帧）、CPU write serial、淘汰 pair 的同帧 ledger，以及可在下一 checkpoint 重试的异步 shader 导出。最终 DLL `3BE7F60616B45D588C08E63DC7900C17874B7395478F1DDDEF7A9A1F1ABDAD5C`／32,997,888 B 已部署到 `local/F6-ASI`，4 条硬链接与 FileId 保持，无 `.next`。宿主和定时采集验证通过，但这不是游戏成功验收。

接手时先核对新的游戏 PID、加载模块身份和新 `taa-shaders/<PID>/` 目录；只读分析 temporal/raster 的同帧、同相机和实际 write serial。不要把矩阵相等、资源对象关联、CPU 返回或宿主通过当作 jitter、最后写者、GPU 完成或 SR 成功。不要修改用户设置、profiles、启动器选择，也不要控制游戏。

## BeforeSR 本线交接：取证能力完成，游戏编码仍缺证（2026-11-16）

先读 [生产者快照交付](F6-BEFORESR-PRODUCER-CAPTURE-20261116.md)。Neo 本批独立保存点 `ff1b443`／`codex/neo-before-sr-producer-capture-20261116`，七文件已合入共享桥并保留原 dirty；实际 DLL 同时包含共享 context 修正，按129项固定输入及 `build/before-sr-producer-capture-resumed-20261116/delivery/` 认身份，不冒称仅来自该提交。诊断七项通过，218定向检查，真实DLL验证正常匹配及覆盖拒绝；旧DLL负控失败符合预期。正式 NGX ON／OFF 实编、无采集标记，map DllMain正确。

本批桥与F6均未部署，未改用户配置或操作游戏，未触碰TAA实现；下节继续维护并行TAA安装身份。capture JSON仅证明同context直接writer的绑定快照及消费关联，transfer保持unknown；缺输入SRV／sampler、复制链与实际像素执行认证。下一步取得用户手动游戏局的producer编码证据，不能据宿主通过放开BeforeSR准入。中文showIncludes依赖前缀仍有编码问题，修改头文件须强制实编，不能接受Ninja no work为验证。

## 当前：TAA 场景光栅采集交付，星铁仍待真实 jitter（2026-11-16）

当前安装为 `62CB0C23FB594CCF3405BE6F7E877E2313E4EA722E8D4848536C8B5B3F7BC9B2`／32,993,792 B，已原位覆盖既有 local/F6-ASI；原 FileId／4 硬链接／12 保护 SHA 保持，无.next。Release exit0／34秒；1703输入仅生成日期变化，dirty源码保存点、最终artifact和回执统一在 `build/taa-raster-evidence-20261116/`。

主会话新增独立 DrawObservation TaaEvidence consumer，捕获与实际 temporal 输入资源关联的场景 PS／VS、CPU已知CB、typed views、draw／owner身份。原 draw 返回后才提交；Consumed／Abandoned／revision变化丢弃。沿用现有owner和异步CPU导出，不进入持有跨draw锁的TAA Registry，不授予替换或GPU退休资格。真实temporal至少保留4槽；成功入队才扣32样本配额，并有尝试／字节／256源帧窗口限制。每个场景shader对最多32样本，最多8对／8MiB；资源对象匹配不证明当前像素或最后写者。

最终字节实际DLL DX11-w-DX12 19／19、原生DX11普通18／18；新增indexed instanced例校验精确场景VS、连续owner frame和当帧CB stamp，缺jitter时18帧原结果、0 SR。旧DLL负控按预期缺场景样本。WARP89＋46＋314、HookOwnership／MethodHooks与runner共享尾部通过；未跑全部公共套件、未重测原生vendor Shutdown1旧失败，NR／FG宿主关闭。只读Sol high复核无确定blocker。

星铁仍只有旧PID311924日志，SHA与此前固定失败局相同；没有新版游戏加载身份或jitter证据。下一步读取用户手动新局 `taa-shaders/<PID>/temporal/` 与 `raster/`，先对应运动输出和TAA t3，再分析场景VS及连续已知CB。不得填零、猜Unity布局／Halton相位或把绑定关系当最后写入／GPU完成。详细说明见 [TAA输入](F6-TAA-INPUT.md)。下方为各阶段历史。

## 当前：星铁实际TAA已解析，尚缺光栅jitter（2026-11-16）

先读CURRENT-STATE顶部与[TAA新局证据](F6-STAR-RAIL-TAA-20261116.md)。用户新局PID311924为107候选／107分析／107转储，ready、selection、evaluate均0；本次真实DXBC已取得。主目标PS0835130E06208EA4已证明color1/history2/motion3、UV比例(-1,-1)，但resolve没有jitter。已修分支合流清掉history依赖，允许识别未完成的temporal契约；没有因此放宽替换。伴随自动采集VS、实际CPU写入常量与known掩码、资源编号，最多8候选×32帧／总8MiB，无GPU读回。

固定DLL `799D9A155B12DC35B6301057B6D094917942CBDB5A6E0AA93181913B5DD45138`／32,964,608B，Release87秒，**DEPLOYED_IN_PLACE** 至既有local/F6-ASI；原FileId、当前4硬链接、12保护SHA保持，无.next。部署前并行C20AD1FC已被本批覆盖，本产物保留d563259的NR修正，是dirty树快照而非独立提交。真实DLL18／18＋原生选测5／5，目标DXBC50、自动WARP43、事务WARP314、词条runtime6181通过；全UI词条检查仍有其他并行缺译失败，未跑完整公共回归，原生Shutdown1既有失败未重测。

证据 `build/taa-starrail-failure-20261116/run-311924/delivery/`，源码快照与1706输入清单、固定artifact、tests、部署前后身份及receipt均在此。本局替换仍失败，不能将宿主通过当成星铁通过。下一步只读用户手动新局的temporal/：先对应PS137运动输出RTV和TAA t3编号，再解析连续CB／VS得到实际jitter；未取得时不能猜零、Unity布局或Halton相位。两位本会话Sol high已关闭。用户设置、游戏操作、NR／FG与GPU退休边界保持；下方为历史记录。

## 当前交付：源输出 NR 与 BeforeSR producer view（2026-11-16）

先读[交付及未解决阻点](F6-SOURCE-NR-BEFORESR-20261116.md)。独立 F6 `d563259`／SHA `C20AD1FC10D496800866B5618A9A1A5924F20BAA44B9D45B15F0B60121F1DDA8` 已原位部署 `local/F6-ASI`，32,947,200 B，原 FileId／6 硬链接／12 保护 SHA 保持，无 `.next`。已保留下方最新 TAA 采集修正的固定源快照，未研究 TAA或覆盖其并行工作。NR 采用当前成功 SR 输出单写者并删除 Present NR，严格 Resize／开关／重复 Present／HUD 像素两组通过，真实 DLL 15／15、Release及定向＋共享回归通过；原生 TAA compute 兼容首次一帧失败、单项重跑通过，原证据保留且原因未确定。没有游戏验收，不得完成闪烁 goal。

Neo `44c437b` producer texture／view／transfer 契约已同步共享树，独立 ON 81／81、OFF 66／66，旧 DLL AO 负控失败符合预期。**桥未部署**，不以较早独立基线覆盖其他会话的桥修复。HoYoShade 真核单 runtime／唯一 INI、sRGB 往返与当前深度 MXAO 通过，但游戏真实颜色 producer 编码仍 unknown；继续明确拒绝，下一步需桥侧同帧最后写入事件证据，不能用 SRV／UNORM／NgxHdr=0 认证。

下方 TAA 用户失败及其分析边界保持有效；其中 `551CCFF9…` 是本批集成前的磁盘身份。保留全部 dirty、已部署 TAA功能、实际 queue／fence／成功 Reset，长期性能继续暂停，游戏仍由用户手动操作。

## 当前：崩铁反馈未成功，修正采集并补齐诊断（2026-11-16）

当前任务是修复用户“自动替换，F6还是显示没有DLSS”。PID314288真实日志已固定：103个不同候选，0 analysis／selection／evaluate／input；停在候选解析和激活之前，不能仅改UI提示或认定Native抢占。安装SHA仍4571F10E…，加载内存SHA未知。

主会话修正非空 `ClassLinkage` 时遗漏DXBC采集，旧实际DLL linked PS／CS负控均为0／18，新版为18／18并保留history。但尚无崩铁创建方式或目标DXBC证据，不能称游戏根因已解决。新增每个候选的解析失败日志、具体opcode、自动异步DXBC／assembly／bindings证据、候选就绪计数和目录显示。自动与手动固定逻辑和替换守卫保持。

最终SHA `551CCFF9F80605E0AB9D20899B402B9BA00E6F9B7B4962DCE5F48388B054D477`，32,947,200B，Release81秒。固定DLL DX11-w-DX12 18／18、原生DX11普通17／17；shader39／自动WARP39／本地化runtime6175通过，完整UI源码词条检查因其他并行内容缺译仍失败，原生vendor Shutdown1旧失败未重测。**DEPLOYED_IN_PLACE** 至既有local/F6-ASI，无.next，FileId／6硬链接／12保护SHA保持，未改配置及启动器选项。

身份、失败留痕和部署回执统一见 `build/taa-starrail-failure-20261116/delivery/receipt.json`，源码为dirty快照，不能冒称独立提交。不要使用下面旧29项或新版35项宿主通过声称星铁通过。本机离线搜索未取得PS0835130E06208EA4，ASB正文编码未解开。后续只需读取新版自然新局诊断继续解析，不控制游戏。详情 [TAA说明](F6-TAA-INPUT.md)。

## 历史：自动替换＋候选固定（2026-11-16）

用户最新目标已完成并原位部署到既有 `local/F6-ASI`。D3D11 TAA／TAAU 自动推导颜色／history／原生 motion／jitter，结合真实深度与 CB 写入检查选择候选；支持下拉框固定完整 PS／CS 指纹、恢复自动选择，profile 为高级可选项。默认 Off，用户开启“自动替换”后仍使用下方所选实际超分后端；不修改安装配置和启动器选择。原 TAA 及辅助 history 继续执行，回写须有本次输出回执，旧 provider 退休仍以其实际 GPU 工作完成为准。

最终固定 DLL：SHA256 `4571F10E3B6B6F831C1B7964D82E0295D6540D55D396BC0B805C3481B4DEB2B6`，32,939,520 B，mtime UTC `2026-11-16T00:14:23.2284390Z`；Release exit0／150秒，实际 DLL DX11-w-DX12 **15／15**、原生 DX11 **14／14**。shader38／自动 WARP39／transaction WARP314／公共 hook／本地化6163通过；未重跑所有公共套件，NR／FG 在宿主中关闭。原生显式 vendor Shutdown1 既有 AV 未修复且本次未重跑，保持失败边界。

部署状态 **DEPLOYED_IN_PLACE**，原 FileId、6 硬链接及核对的12项文件哈希保持，无 `.next`；未查询或操控游戏。源码是 dirty 工作树快照，见 `build/taa-auto-delivery-20261116/source-identity.json`、`source/`、`worktree.patch`、`artifact/`、`tests/` 和 `deployment/`；总回执为 `receipt.json`。不把该 artifact 宣称为某个并行保存点的独立提交。

下一步仅待用户手动新局实测并读取新日志，确认加载身份、候选分析与当前输出增长。旧崩铁 `PS 0835130E06208EA4` 尚无新版 DXBC 成功解析及回写证据；星铁、NR／FG 画面、性能仍未验收。先读 [TAA 操作说明](F6-TAA-INPUT.md)，不要重复 REA 冷分析或要求用户手填猜测的 profile。下方均为历史阶段记录，其中“当前”“最新”不能覆盖本节。

## 历史：TAA 显式 profile 首版

2026-11-16 TAA 任务：实验 D3D11 TAA／TAAU 输入源已实现并构建，按用户“请部署”授权，**已原位部署至既有 `local/F6-ASI`**。最终 DLL SHA256 `FA906DC0C8AC8468BB0975C5304A9D63ECAADB48A0365A39918487091EC1FF17`，32,888,320 B；FileId 与 6 条硬链接保持，12 项受保护文件哈希未变，无 `.next`。实际 DLL 的 DX11-w-DX12 9／9和原生普通 8／8通过，连续回写及辅助 history 已验；原生显式 vendor Shutdown1 复现既有 `_nvngx+0x44e54` AV，失败保留。默认 Off、显式 profile，未确认星铁适配；NR／FG与性能未做游戏验收。本任务未改安装配置、启动器选择或查询／启停游戏；当前安装身份以本段为准，下方保留此前部署记录，本候选不据此宣称合入并行 `f88e219` 保存点。接手读 [TAA 说明](F6-TAA-INPUT.md)、`build/taa-delivery-20261116/receipt.json` 及其 `deployment/` 子目录；不要重做已有 REA 冷分析。

2026-11-16 最新接手入口：[单 runtime 交付报告](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/docs/F6-SINGLE-RUNTIME-DELIVERY-20261116.md)。独立产品 `f88e219`／SHA `F37A8ECB…` 已原位部署 `local/F6-ASI`，无 `.next`，FileId 与 6 条硬链接保持；Release、真核颜色／深度／MXAO／生命周期、真实 DLL 9+1 项通过，未做游戏验收。完整公共回归 exit 0，工作树有并行修改，不能冒称精确独立源码回归。

下一步先取得最终呈现颜色版本与 Neo 实际生产者编码证据：NR 闪烁严格红测尚失败，不能凭 SR token 缓存重放；Neo color_transfer 仍 unknown，单核宿主通过不证明游戏 MXAO 可用。保留并行 TAA 和全部未提交内容，不部署混合 `175c049` 或 probe DLL。崩铁 [TAA 只读研究](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/docs/F6-STAR-RAIL-TAA-20261116.md) 尚不能确认 TAAU；本批不含该并行实现。长期性能任务保持暂停，下方为此前记录。

2026-11-16 续接：[Neo AO／非 AO 接入调查](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/docs/F6-NEO-INGRESS-20261116.md)。Neo 已复现并修复 Present 恢复 Draw 槽导致入口丢失，旧版两项负控失败、新版两项 provider 连续输出及真实F6 Present／Present1矩阵8/8通过；此前本会话8+4项控制未覆盖Present。原AO候选目录已由Neo更新为 `682FB302…`／755200B，provider现为 `external`；安装F6仍 `3de4270`，本会话只核对与记录，无产品／配置／部署改动。游戏仍待新局PID与加载身份验收；两项ReShade独立审查、深度／MXAO及NR残影不据此宣布解决，长期性能继续暂停。

最新续接见 [typeless BeforeSR 候选报告](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/docs/F6-TYPELESS-BEFORESR-20261115.md)：产品 `7f15810` 已完成 Release 和真核验证，**未部署**；安装仍为 F6 `3de4270`／桥 `13617E0F…`。公共与实际 DLL 回归以本批报告和固定回执为准。用户已撤回错误插件导致的崩溃报告，不继续调查；游戏尚未验收，长期性能任务保持暂停。

此前独立交接见 [2026-11-15 交接快照](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/docs/F6-HANDOFF-20261115.md)。下方历史章节的“当前”只代表各自阶段，不能覆盖上述源码、部署和任务边界。

## 0. 当前续接：桥缓存工厂与预览候选已部署（2026-11-15）

先读 CURRENT-STATE 顶端。本轮兼容修复已构建并原位部署，**游戏尚未验收；严重拖影、MXAO 和性能仍未解决**。长期性能 goal 保持 paused；不恢复已搁置的生命周期重写、不改旧 NR 细节算法或用户设置，游戏仍由用户手动启停和操作，不催测。

- **F6 `e4d535c326c805562d9d4ea8889b7dcab91fc5a2`／`e4d535c`** 修包装设备身份及实际输出域的预览绑定，worker 准备 immutable Display，实际 reader 持有至 GPU 完成＋成功 Reset；historyView 切换撤销旧缓存。不放宽生产队列、fence、Reset或异设备判据。真实 WARP：preview1,318,422、producer replay58、menu993、GuideCapture24,055通过，shared未全跑，包装 facade 不是实际 ReShade DLL 验证。
- **桥 `f30747cdfba45b53c592b596a28e9e65ccbe68e4`** 补缓存系统工厂入口，沿用 provider／IAT 路由和最外层观察，无 Draw 全局 detour。双入口准备→登记现存调用线程→提交，失败回滚；生产模块固定到进程退出，不在 DllMain 等待／摘钩。最终 NGX ON／OFF 各34/34，含并发、借来事务冲突、第二Attach失败回滚重试和FreeLibrary后真实绘制。最终混合宿主两加载顺序通过真实F6 ForHwnd／像素／候选捕获，不等同游戏 NGX、FG或性能。最新fetch上游 `2db9787` 是祖先，已同步并确认origin/main为f30747c；普通push传输失败后，Git data API上传相同对象并非强制更新ref，commit／tree身份均与本地一致，证据见`bridge-push-result.json`。
- **部署确认：** F6 32,595,456B／`B5734531228320FA2610CE14E9E48B0401AA7F7E85DA4CF440F6E2F1FAE9F515`，UTC `2026-11-14T23:25:57.3801115Z`；桥806,912B／`3380716A4BCD3870562CB21C6F2476726D1163703468D31C3592671F47C1BA2F`，UTC `2026-11-14T23:58:20.5617564Z`。两者DEPLOYED_IN_PLACE、无.next，FileId和6／2硬链接保持、9份保护哈希不变。没有配置或启动器选择调用、没有查询或启停游戏。F6已有构建警告不称零警告。
- **新反馈原局不是新候选：** PID213756实际150f590，NGX Init/Create/Evaluate及DISPATCH_OK正常，feedback源3／600／1200／1800推进，completed/reset1798、awaitingReset0；旧token blocker未复现，不能说严重拖影已经修复。完整直接日志为`opti-live-pid213756.log`，Hub快照较早。无ReShade的224756只有启动区间快照、匹配桥日志丢失，不能当整局证据或配另一PID日志。
- **后续优先定位实际输入对应关系：** 短稳定器previous RGB用长历史出生色、与稳定残差不同代；late Present颜色借earlier SR guides，metadata known不证明逐像素对应。这些是已读代码的线索，没有当前游戏GPU因果复现，未改算法。BeforeSR仍拒绝unknown/HDR颜色，MXAO无深度未修，不能删颜色门或借swapchain语义。显示FPS及完整Reflex≤60ms仍未验收。

证据 `build/code-followup-20261115/latest-compatibility/`，部署总回执`delivery-result.json`，分析`latest-run-findings.md`。保留既有dirty `Invoke-ExactGameEntry.ps1`、`pelican_bicycle.html`。本轮只读子智能体已关闭。后续自然新局先确认新F6／桥加载身份，不重复无变化的构建／回归，不以离线通过代替用户画面验收。

## 历史续接：设备身份适配已部署（2026-11-15）

先读 CURRENT-STATE 顶端。长期性能 goal 保持 **paused**；仅继续用户所报兼容问题，不重写 NR 细节算法或恢复已搁置生命周期项目。用户手动启动、操作和退出游戏，不改选择／配置／profiles／ASI，不催测。

- 产品 `150f59008a837634d912b606a3888ba40d143750`／标记 `150f590`：公共录制和历史设备匹配统一为现有 native 身份适配，严格 `GetDevice == S_OK`；实际 queue/fence、Reset、代次、隔离守卫保持。841/47 COM CPU、18个独立WARP生命周期、30/191重配置和负控通过；shared未全跑。Release exit0／201秒，既有两项链接警告保持。
- 已原位部署既有 `local/F6-ASI`，32,592,384 B／SHA256 `9B7D2154F0DF63DF524EF59BF4CAC414586141833624B07A9D85387D4CAABDD1`，mtime UTC `2026-11-14T21:28:05.8983606Z`；原FileId、6硬链接、9份受保护内容哈希不变，无.next。证据 `build/code-followup-20261115/device-identity-repair/delivery-result.json`。实际新局／画面尚未验证。
- PID257628／`899d7ca` 已证明实际execution及私有槽GPU完成、源深度读者已完成，但阻塞token未关闭。04:55:46.187657参数变化要求模型重建，旧代次未退休后NR连续无写。用户确认调整位置“好像是结构强度”。身份修复消除已复现的源码误拒绝，但现场唯一根因及恢复仍待实机，不能把Completed替代Closed。
- MXAO本局先被BeforeSR颜色门拒绝，尚未到深度绑定；实际低分辨率Color为TYPELESS，桥没传播原SRV视图／transfer语义。非HDR不证明G22，最终swapchain也不能授权此输入。后续先建立实际源视图→复制→本次共享输入的契约，再查深度通路；不改ReShade core，不把生成帧与源帧深度混用。
- 无ReShade DLSS仍未解决。246464的F6日志无NGX，桥日志丢失；其目录的bridge-live-snapshot实际属于257628。257436桥创建成功而无Draw，但该局F6加载未知，不能据目录名下结论。桥产品仍19bc2c6、已含并推送当时核实的上游2db9787，本轮未改产品。缓存真实Draw入口的独立硬件探针像素正常却漏捕获，普通调用对照通过；不能据此断言游戏走缓存路径或盲加detour。探针在桥 `build-package-bridge/cached-context-probe/`。
- 旧混合启动宿主未Draw／建交换链，不能证明绘制兼容。新 `compatibility-restoration/forhwnd-capture-20261115/` 使用同局配置副本（私有日志、ASI关闭），已证实两加载顺序及device-only后getter均实际创建F6 ForHwnd interop、保留RGBA像素并进入桥捕获；A/E/B接口本机同址。没有Present／FG／用户ASI或游戏验收。初始0xE06D7363异常仍未归因，失败留痕不删除；后续通过仅覆盖最终夹具相应路径。继续核对实际游戏创建与绘制入口，不扩大为整体无ReShade兼容结论。
- 卡顿仍有长尾，连续NR段Reflex报告P50/P95=72.57/119.37ms；它不是完整含FG显示延迟。NR停写后变快不算优化；显示FPS、≤60ms均未验收。原始日志与统计在 `pid257628-reshade-final/`。

下一自然新局读取150f590：确认实际Reset后token关闭、反馈发布推进、结构参数重建出现新ready。保留既有dirty `tools/runtime/Invoke-ExactGameEntry.ps1`、`pelican_bicycle.html`。当前构建和回归已完成，不因没有新局重复构建、重跑或切换用户配置。

## 历史续接：DLSS接入与持续反馈（2026-11-15）

先读 CURRENT-STATE 顶端。长期性能goal为 **paused**，仅处理用户最新两项兼容问题；不要恢复已归档生命周期重写，不改NR细节算法，不改用户选项／profile，不操控或启停游戏，不催测。

- **持续反馈未修复**：PID251972／`17c8aa2` 模型与FG持续运行，历史发布源固定12，1个pending记录长期拒绝；旧日志没有实际阻塞token／list／fence身份，12不是已证实的阻塞者。PID255468无ReShade局只有启动36秒快照，不能宣布整局零调用。
- F6产品 **`899d7cae378a73e7bcefcd816455a77b26d83bd5`**／`899d7ca` 只增加受既有cadence限制的精确blocker、execution和Late私有slot诊断，不改变准入／退休；11个恢复文件哈希与 `5d0f0ae`相同，DetailHistory／DetailReuse与 `088aced`相同。Release exit0／86秒，18个独立生产生命周期用例通过，shared未重跑。
- 桥 **`19bc2c68341cad8b33231b59477b3fda760e80bd`** 修复创建只返回device时漏捕获immediate context，并补全context-only配对。旧DLL在真实像素正常时被捕获负控检出；新NGX ON／OFF各25项通过，最终桥＋F6硬件宿主两种加载顺序通过。候选捕获不是游戏DLSS派发证明。生产logger未改，失败的文件flush测试记录保留。
- 已成功fetch并包含最新upstream `2db978753eb82ae8e4f90b8a0a13023db832b721`，桥已非强推origin/main并经ls-remote确认。桥游戏DLSS识别仍待新局日志，不能把离线缺口认定为游戏根因。
- 两DLL已原位部署，无`.next`。F6 32,592,896B／SHA256 `B6E031EC6CF61F119329F688D8DEE0AA2EA5157821EB4461E2E56E6E8C12FB42`／原FileId与6链接保持；桥 800,768B／SHA256 `14FCC37DA53916A82E2F53F4BD9EA2CE06D84A37C4C7421C38C9849789C78039`／temp3原FileId与2链接保持。9份受保护文件哈希不变。只读复核子智能体均已关闭。

下一自然新局读取嵌入 `899d7ca` 的 `DLSS-NR feedback blocker record/execution/private owner`，从真正阻塞记录确定缺少哪一个完成或Reset条件；不要通过删拒绝条件、借其他fence或扩大历史池掩盖。当前反馈、预览、FPS和Reflex≤60ms均未获得本候选游戏验收。证据：`build/code-followup-20261115/compatibility-restoration/sr-feedback-investigation/delivery-result.json`，旧原始日志及核验记录同目录。保留 `Invoke-ExactGameEntry.ps1`、`pelican_bicycle.html`既有dirty。

## 历史：轮廓稳定与线程归属修复（2026-11-15）

当前部署 **`1f07b0b464be381951cd9fe220507ccbe525f44e`** / `1f07b0b`，DLL **32,599,552 B / SHA256 `D6976017E368FEC38F6021C4EC2CED619202CFF741262E70398BE5AB05C908DD`**，mtime UTC `2026-11-14T17:13:38.9097987Z`。Release exit0 /98秒，UTC17:17已原位覆盖既有local/F6-ASI，原FileId、6硬链接和核对的6份配置/内容哈希保持，无.next；2084项构建输入及946导出名称核对通过。优先读CURRENT-STATE顶部，以下旧身份不能覆盖本条。

本版修短稳定器双线性均值掩盖消失轮廓，同时以当前3×3范围/实际footprint最强tap保留正确重投影的corner和point；不改ABI、绑定或退休。Reflex marker共享skip改TLS+RAII，限帧timer归调用线程并退出关闭；ViT原样launch不复制/分配输出数组。生产HLSL正向4197、28生命周期及3实卡DXIL场景通过；cross-only负控准确检出96项有效细节误拒绝。定向Reflex/FG pacing/源调度、31转发、6712 ViT、48并发timer通过，shared未全量重跑。实卡平坦阶段当前/旧/当前GPU P50 2.475008/2.432512/2.478080ms，增加约0.044ms；不是游戏FPS或完整Reflex。

**用户已答“稍后再测，先继续代码工作”。** 不重复隐藏FG宿主、不再催测；当前新局加载、细节画面、ReShade执行与完整Reflex≤60ms未验收，旧约101–113ms保持未达标。游戏启动/操作/退出仍仅用户完成，不改选项、profile、ASI或构建选择。当前goal继续active，不能因这次拒绝立即手测而设blocked或完成。

下一代码项详见[F6-SUBMISSION-LIFETIME.md](F6-SUBMISSION-LIFETIME.md)：公共NR提交post错认Reset后的代次，以及CurrentOutput、Late capture、OrderedHistory、coverage、SceneCut等独立消费者的同一窗口，必须整体闭合。KernelProfile的90次evaluation完成假设仍未修，尚未添加局部fence胶水。不要只换factory queue，也不要先跨队列移动SR而漏掉BeforeSR、guides、source资源及共享cache所有权。审计发现不代表已确定旧局110ms根因。

本轮证据`build/code-followup-20261115/`，身份与测试清单见CURRENT-STATE。保留`tools/runtime/Invoke-ExactGameEntry.ps1`及`pelican_bicycle.html`既有dirty；本轮所有只读Sol high均已关闭。本版产品代码已保存，不重复无改动的构建、已通过测试或部署。

## 历史：BeforeNR授权部署

## 0. 当前续接（2026-11-14T12:53Z）

当前部署产品 **`f4e65ad58ec3d09becbc8b0935fe4d1747ab7d67`** / `f4e65ad`，DLL **32,584,704 B / SHA256 `B0B5C60B44DF9BCC8DA74A32A9EFE8371B132DCF7D7EC5CFBC1C0701BD50AE15`**，mtime UTC `2026-11-14T12:50:26.7831915Z`；Release exit0 /67秒。12:52Z原位覆盖既有`local/F6-ASI`，原FileId和6硬链接、核对的6配置/内容哈希保持，无`.next`。保留此前细节稳定/深度复用/SDR单写与54b422f的owning SDK输入观察；详情优先读CURRENT-STATE顶部。

BeforeNR颜色纹理已经接通；本次修复同源transfer授权。`runtime/SwapchainColorSpace.h`只认实际本链成功/精确长度的G22/P709声明，wrapper成功forward后写到实际DX11源。BridgeScope在本次原buffer/child/epoch/thread/copy receipt匹配后读源声明，移除格式推断sdr入参。Native DX11/DX12用filterSdrAllowed独立于NR算法colorSpace；Vulkan映射和默认拒绝不变。未知/HDR跳过滤镜仍继续NR，不改用户选项，不新增外桥ABI。

**没有拆分生产/呈现queue，没有生产Wait或退休权限。** 下一步需先从用户新局查看 `F6 SDK input Present observation` 是否实际返回可用fence和目标，再完成实际buffer颜色writer、SDK reader、星铁UntilPresent纹理及多queue退休。SDK数字地址不能变回引用；copy槽不是SDK index；原神ValidNow早期shared Signal→DX11 Wait已经闭合，不要追加整帧SDK等待。完成样本只短暂持有本调用，不存在新的跨帧资源释放路线。

固定真实核心/WARP颜色467264（桥与原生DX12像素）、深度98517、不确定提交24688及颜色事务/效果需求回归通过；测试局部全局TutorialProgress=0曾污染自然Present像素，现初始化测试配置为4，保留失败日志和严格断言。两位新建只读Sol high已关闭，最终复核无具体阻断。证据在总目录`before-nr-transfer/`，上一轮SDK1471/90调用和5负控仍在`owning-input-fence/`；不重复已通过构建部署。shared未全量跑，未执行native Acquire/真实SDK DLL/游戏/Vulkan GPU。

当前原神日志仍停在UTC08:06:43/60,804,125 B，**本候选实际加载、细节稳定及完整Reflex≤60ms仍待用户新局；约110ms保持未达标。** 下一局核`f4e65ad`而非先前异步问题中的旧标记。当前用户仍选BeforeSR，其低分辨率桥输入的未知transfer不能借最终画面声明授权；本版BeforeNR游戏执行也未验证。AI不操作游戏或改选项，不把授权修复当性能改善。桥推送已完成，无需重复。保留Invoke-ExactGameEntry.ps1及pelican_bicycle.html既有dirty。

### 后续诊断：真实 SDK 宿主（2026-11-14T13:25Z）

工具保存点 `d043e65`；产品仍是f4e65ad，未重建部署。`OptiScaler/framegen/dlssg/tests/input-completion-sdk/run.ps1` 已跑真实硬件/真实SDK自动代理链、自有全套输入与Reflex/PCL，24次S_OK Present后取得同设备QI fence但target均0；SDK明确停用FG因窗口未聚焦，exit4/NO_CONSUMED_INPUT_PROOF。实际GetState加载NVIDIA缓存override，SHA与本机bundled sl.dlss_g.dll一致。六安装SDK哈希不变，三项实际清理返回0；错误drain/SDK清理不能吞成成功，exit5终止独立宿主。完整证据在总目录`real-sdk-input/`，勿重复隐藏模式或当成生产队列拆分证明。

可选`-Visible`需用户手动启动并聚焦，宿主不抢焦点、不合成输入；本轮未运行。用户异步选择手动原神新局或独立窗口尚待回应；活动游戏日志仍旧UTC08:06:43。两只读Sol high已关闭。当前阻点是缺活跃FG消费回执与用户新局画面/Reflex采样；60ms保持未达标，不能用这套独立宿主替代。产品排队双向依赖与多queue退休尚未完成。

### 历史：共享SDR部署（2026-11-14T11:00Z）

当前产品保存点 **`0e599810c053801451d323b047ed91a2d1b57b2e`**，嵌入标记 `0e59981`，包含原有细节稳定、深度复用和 SDK 观察修复。Release x64 exit0，72秒；DLL **32,572,416 B / SHA256 `9504586CDD1657DE018678AE00F437DAA2BF35F2CD4F7E210074CCAD649337EA`**，mtime UTC `2026-11-14T10:59:01.6915523Z`。10:59Z 原位部署 `local/F6-ASI`，原 FileId、6 条硬链接及核对的 6 配置哈希保持，无 `.next`；别名含三游戏 cache。

SDR passthrough 仅在 UAV 目标与实际存储格式匹配时共用只读编码原图，删除第二份相同全图写入；HDR / 格式不同 / 非 UAV 仍双输出。上传副本用 mode15，调用方历史编码 contract 仍 mode0，未使用 keep 绑定 typed null UAV。793 个 HLSL/WARP 检查、8 路由/16 分支/4 同资源恢复、28 生命周期、Look80和输出1596检查通过；DXIL/SPIR-V/嵌入头已同步，完整shared与Vulkan实卡未测。只读Sol high复核无具体阻断并已关闭。

实卡完整生产DXIL / 2144×1344 FP16 / 合成平坦输入，单写→旧双写→单写各80样本，GPU P50 **0.098816 / 0.111104 / 0.099328 ms**，本夹具减少约0.012ms；逐位像素、debug errors=0，未启用GBV。证据为总目录下 `shared-encode/`，详见 CURRENT-STATE 顶部。**它不代表游戏整体延迟改善，60ms目标没有缩小。** 活动日志仍是UTC08:06:43旧局，当前加载、细节稳定与整体Reflex≤60ms未验收；约110ms仍超标。下一局核对 `0e59981`。仅用户操作游戏，AI构建/原位部署/读日志。不要重复已经通过的本轮微基准与部署；继续处理实际queue和SDK输入完成依赖。

### 历史：SDK 观察部署（2026-11-14T10:13Z）

队列拆分的下一步实现计划另见总目录 `completion-observation/queue-separation-plan.md`；包含已核对的 source/Present/teardown 接线点与失败语义，尚无行为改动。owning SDK fence capture 必须在 FG hook 原始 Present 返回后、后续 teardown 之前；外层 swapchain Present 返回已太晚。当前主会话新建的只读 Sol high 设计审计 Euclid 已完成并关闭。

当前产品保存点 **`8390a8735ca6880c3626fdc5c77f897ec600167d`**，嵌入标记`8390a87`，保留下面的细节稳定与深度复用修复。Release x64 exit0，62秒，DLL **32,570,368 B / SHA256 `07B80733D1741A5F35400CB641479AE942397810918697A2819CAED7CABCE900`**，mtime UTC `2026-11-14T10:11:57.8610540Z`。10:12Z已原位部署既有`local/F6-ASI`，FileId与6条硬链接保持，核对的6份配置哈希未变，无`.next`，别名包括原神和崩铁cache。

新增`F6 SDK input completion observation`：只记录现有GetState的原始数值，保留请求/返回ABI、实际查询线程/序号/时段和当时provider身份；不添加SDK查询、COM/fence调用或等待，不改变退休条件。已知v3/v4双边ABI门和异常LastError修复经生产函数抽取夹具1243检查/40次SDK脚本调用、旧ABI guard-page与异常两项负控验证；源调度1065、真实延迟适配780检查及guide wiring通过。完整shared未重跑，没有SDK DLL/游戏验收。

**查询位于Dispatch而非本次SDK Present之后。** Present/buffer映射、SDK是否写入字段和GPU完成保持未知；数字地址不是可消费回执。完整队列拆分尚未实施，必须按实际fake buffer identity及swapchain代次闭合producer/最终颜色writer/SDK reader双向依赖。不能借copy槽、自有copy fence或物理输出tail替代SDK要求的present线程input completion。

日志仍停在UTC08:06:43、60,804,125 B；**实际加载、细节稳定和整体Reflex≤60ms均待用户新局**，约110ms仍超标。不要重复已完成的微基准、构建和部署。用户手动启动/进入/操作/退出，AI只构建、原位部署、读日志。ABI审计子智能体Rawls已完成并关闭。

证据目录为总目录下`completion-observation/`，详见`CURRENT-STATE.md`顶部；上一版逐位等价和GPU阶段结果仍有效，但不能算本版游戏验收。

### 17:21（UTC+08）的细节深度复用记录

当前产品源码保存点 **`c5901203eff7f466964029c607536f0f1f5118b5`**，嵌入标记 `c590120`。下述稳定修复已包含，并复用 `DhEvaluateDetail()` 的当前规范深度，删除短稳定器第二次 t5 读取。候选对前版 927 dispatch、u0…u4 共 8,464,384 原始 GPU 存储字节逐位一致，3861 检查零失败；u4-only 负控准确拒绝。28 生命周期与 3 实卡生产 DXIL / FP16 用例重跑通过，Vulkan 字节码重生成不变，独立 Sol high 复核无阻断。共享回归未全量重跑。

Release x64 exit 0，50 秒，DLL **32,566,784 B / SHA256 `B780EB543B4EE2B43A1497B76D3B215A62025DEF8808D3509CCC5146609A36EC`**，mtime UTC `2026-11-14T09:19:29.6803385Z`。17:21 原位覆盖既有 `local/F6-ASI`；原 FileId 和 6 条硬链接保持，包含原神及崩铁 cache 别名，核对配置哈希不变，无 `.next`。此部署身份覆盖后面的 16:58 记录；没有创建包或修改启动器选择。

同条件合成阶段候选 / 旧 / 候选的 GPU P50 **2.741760 / 2.777600 / 2.741248 ms**，各80样本，收益约0.036 ms；不代表游戏 FPS 或总 Reflex。模型链只读审计未发现重复调用，旧日志单有效层 10,800 dispatch / 10,800 modelCalls；尚未实施的 SDR encode 重复全图保存优化仅涉及 P50 0.209 ms 的整个 encode 区间。旧局约 101–113 ms 的整体差距仍需真实 GPU 工作及排队定位。

证据在原总目录的 `depth-reuse/`：`validation.json`、`bitwise-warp.log`、`comparator-negative/result.log`、`runtime.log`、`benchmark/identity.json`、`build.json`、`deployment.json`、`installed-identity.json`、`protected-{before,after}.json`。最新活动日志仍为 UTC08:06:43、60,804,125 B，**没有本候选新局加载、画面或整体 ≤60 ms 验收**。下一局确认加载 `c590120`；仅用户操作游戏，AI 构建 / 原位部署 / 读日志。两位本轮审计智能体均已完成并关闭，不复用。

后续工具更新：`Get-F6RunEvidence.ps1 -Latency` 新增总 Reflex 默认60 ms阈值、有效 GPU active、按线程 / swapchain 的 source pacing QPC统计。22项合成检查通过，独立复核无阻断；旧全日志1299份唯一报告中83份≤60 ms、1216份超标，仍不是固定场景候选验收。旧32条pacing缺字段，不推测各等待耗时。报告为 `depth-reuse/old-pid225400-evidence.json`，解析回归为 `latency-parser.log`。诊断文档同步纠正旧“坏运动可退回屏幕位置”的错误描述，并补齐独立相邻颜色纹理；没有改变用户选项或已部署DLL。

后续队列审计：当前 `DxgiFactory_Hooks.cpp:947/977`、`IFeature_Dx11wDx12.cpp:1200` 和 `DLSSG_Dx12.cpp:1289` 确认共用 WithDx12 queue 与 `eBlockPresentingClientQueue`。下一候选是完整分离 SR / interop 生产与 presenting 所有权，尚未实施，收益未证。SDK 的 no-client-blocking 仅支持 Vulkan，不能在 D3D 直接切枚举。已有 shared writer 返回 Signal / DX11 Wait 早于本帧 NR / FG，不能删；仍须闭合双向依赖、UntilPresent / SDK backbuffer 和各真实 queue/fence 退休。四位本轮只读智能体均已完成并关闭，统一复核记录 `depth-reuse/read-only-reviews.md`。

### 16:58 的稳定修复与旧局定位记录

先读 [CURRENT-STATE](CURRENT-STATE.md) 顶部。本节覆盖后续所有历史操作条件和旧部署身份。

- 产品源码保存点 **`7c2f11ed7503b8aaf117729541c32fc3a36e45a8`**，产品树 `D:/CODE/DLSS5_NEXT-workers/f6-rewrite`，分支 `codex/f6-rewrite`。Release x64 exit 0，50 秒；DLL **32,567,808 B / SHA256 `3B9EDFBE5D222BB4FC18BD79C85EF8308E573C9C542EAA11D3676FF772EC8F20`**，嵌入构建标记 `7c2f11e`，mtime UTC `2026-11-14T08:56:45.0743464Z`。16:56 原位部署至既有 `local/F6-ASI`，原 FileId `0x000000000000000000020000001b42ff`、6 硬链接和核对的配置哈希保持；没有切包或切启动器选项。文档提交不改变该 DLL 身份。
- **最新优先级：先修细节稳定，再核对整体 Reflex ≤60 ms 和性能。目标尚未完成。** 用户本次重新提供的 AGENTS.md 要求游戏启动、进入场景、操作、调整和退出由用户手动完成；AI 构建、原位覆盖、读日志和分析。本次续接未操作游戏，不沿用后文历史 CLI 授权覆盖最新指示。
- 稳定修复将短窗口的相邻原始 RGB 与长历史出生 RGB 分离为 `stabilityContext[2]`；仍用现有当前高精度深度，保留真实 queue/fence、成功 Reset、source 邻接和预算。DX12 8 SRV / 5 UAV，生产 CSO / 嵌入头已逐字节核对；重新生成 Vulkan 字节码不变，保留后端编译，未做 Vulkan GPU 验收。
- HLSL/WARP 3861 检查及滚动出生 / 错用长出生外观两项负控通过。28 个生命周期 + 3 个真实 NVIDIA / 生产 DXIL / FP16 用例共 2678 检查通过；新光照序列 48 源帧稳定，旧外观负控在源 8 失败。原测试若不断刷新出生信息，会漏检，不能再拿它作为稳定证明。公共颜色 / 输出 / Look、Reflex、pacing 定向回归通过；shared 未全量重跑。离线检查不执行完整游戏模型，**本候选实际加载和游戏画面仍待验收**。
- 同宿主、同资源、2144×1344 / guides1536×960、平坦合成输入的当前 / 旧 / 当前 GPU 阶段 P50 **2.780160 / 2.698240 / 2.779648 ms**，增加约 0.082 ms。三组各 80 样本，包含正常到期分支，debug errors=0，GPU-based validation 关闭，exe / CSO SHA 前后绑定。旧的 `stability-benchmark-*.log` clear 描述符 API 误用，已作废；有效数据在 `stability-final-benchmark/`。不能据阶段对照宣称游戏没有降帧或整体 ≤60 ms。
- 已有有效新局是上一版 PID225400 / creation FILETIME134391152493078336，启动 UTC07:34:09，实际加载 `b0eb017` / 磁盘 A9DDE228；已进入大世界，不能继续说启动器无法启动。两段前台显示变化率 88.66 / 86.47 Hz，源 Evaluate 约 14 Hz；总 Reflex P50 **101.489 / 113.347 ms**，GPU 活跃 P50 **65.043 / 66.662 ms**，60 ms 未过。总值按同报告端点跨度，不重复叠加队列、GPU或模拟，也不等于完整输入到显示。`before-ab.log` 是 `final.log` 前缀，不能重复统计。旧版 PID220956 首次对照失焦，11.09 Hz 无效；没有有效游戏新旧 A/B。当前安装已是本节新候选，不能拿旧 PID 当本候选加载证据。
- 本局没有重复 Sleep 的确定证据。现已用每线程 5 秒的持续 `F6 source pacing` 记录原 token、实际 SDK Present / 收尾 / 解锁 / leased Sleep / limiter 的成对 QPC 和返回值，保留所有等待行为。`present_tail_ms` 是 SDK 返回后的包含性尾段，不能与子项再次相加；没有同份 Reflex report 的自动 join。native phase 现在分开输出 legacy decision 和 feedback plan，避免把旧字段 false 当成独立反馈断链。
- 下一局由用户在原场景手测稳定跳变 / 残影，AI 读取新局日志绑定 PID、creation time、加载 `7c2f11e` 和当前磁盘身份，再核对总 Reflex、GPU 工作与排队、显示采样。潜在等价优化是复用 `result.context.a` 的已验证当前深度，尚未实施；若实施，需对 u0…u4 跨帧逐位验证，不能仅凭静态审计宣称收益。保留 SR / NR / FG 及用户参数，不扩录制池、不复用旧帧、不删除拒绝条件。
- ReShade 当前设置仍是 BeforeSR，缓存自然 runtime 已命中，但前置滤镜仍被未知颜色域拒绝、没有实际执行。BeforeNR 私有颜色读取缺口仍待修，不能靠格式或 IsHDR=0 自动授权 SDR。桥历史推送回执：14:57 `thx114/genshin_fsr_brigde:main`=`a03e99dc182430a605791f76487bc94acb5e21a8`，当次上游=`2db978753eb82ae8e4f90b8a0a13023db832b721`，ON/OFF 各18/18；未部署新桥，未再次认证远端最新。本轮 F6 未推送。

证据总目录 `build/genshin-reshade-20261114/detail-feedback-20261114-140355/`。当前身份见 `stability-source-bound-build.json`、`stability-deployment.json`、`stability-installed-identity.json`；验证见 `stability-validation.json` 及对应固定日志；有效成本 / 延迟见 `stability-final-benchmark/identity.json`、`stability-latency-observations.json` 和 `analyze_stability_round.py`。保留 `Invoke-ExactGameEntry.ps1` 既有未提交改动与无关 `pelican_bicycle.html`，不 reset / clean。所有本次只读 Sol high 子智能体已关闭；新任务由当前主会话另建，不复用过期实例。

## 0.1 历史：不开预览的早归还／原子查询版（2026-11-13）

### 切换会话停止点

用户最新要求：“请编写交接，我更改会话和模型了。”性能开发在此停止；本次仅更新交接和状态入口，没有继续改产品代码、构建、部署或提交／推送。

唯一产品写树 `D:/CODE/DLSS5_NEXT-workers/f6-rewrite`，分支 `codex/f6-rewrite`，HEAD `6cf94c0979a2697775992f4ffa8005f57c8817eb`，保留累计未提交改动。已配置 `origin` 为 `https://github.com/thx114/DLSS5-F6-NEXT.git`；下文历史“没有 remote”不再适用。导航根 `D:/CODE/DLSS5_NEXT` 只同步入口，不在其中构建 F6 产品。

**新会话先读产品树 `AGENTS.md`、`README.md`、`docs/CURRENT-STATE.md` 和本第0节。第0.05节及后续涉及旧部署、进展和授权的内容仅作历史；其中自主操作游戏的授权已撤销，不得继承。当前游戏测试完全由用户手动完成。** 不调用旧会话子智能体；需要分工时由新主会话新建，检索／复核按当前规则使用 `gpt-6.1-sol`／`high`，不使用 DS。

恢复顺序：

1. 以 `build/fg-runtime-followup-20261113/early-guides-result.json` 为最新构建／部署回执；最终版 `AB0B37E0…` 已部署，但加载身份、显示帧间隔和游戏性能均未验收。无需仅为续接重复构建或部署。
2. 先接收用户手动重开崩铁、关闭所有输入预览后的战斗反馈，再读取同局新日志，核对 PID、时间与加载证据。旧26B／A6局只作定位背景，不能当作AB0新版验收；现有手测日志时间按UTC+8记录，不再加八小时，构建mtime明确标为UTC。
3. 若仍卡，沿正常渲染路径继续区分 SR 新输入空档、复制槽真实退休等待、SDK Present／Reflex等待，以及GPU工作区间内的CPU阻断；CPU阻断仍需同帧证据，不能由Reflex区间减活跃时间直接推定。优先减少无用CPU调用并利用已有GPU异步提交，保留真实queue／fence依赖。绝区零预览改造、HDR与内置SR缓存均不恢复。

本轮关键代码入口（均相对产品树）：

| 文件 | 接续关注点 |
|---|---|
| `OptiScaler/inputs/FG/Upscaler_Inputs_Dx11wDx12.cpp` | `SetUpscalerGuidePair` 后的StarRail早Seal，以及诊断需求保留原recording的分支 |
| `OptiScaler/framegen/dlssg/DLSSG_Dx12.cpp` | guide提交／归还、Present颜色就绪与FG采样门 |
| `OptiScaler/runtime/GuideCapture.cpp` | `OfflineWanted` 无请求快路径及Capture模式查询 |
| `OptiScaler/runtime/GuideCapture.h` | 原子 `GetPreviewMode` 与recording需求接口 |
| `OptiScaler/runtime/GuidePreview.inl` | 原子模式读取、`NeedsOpenFgGuideRecording` |

所有本轮证据、暂缓补丁和两份源码保存点继续放在既有 `build/fg-runtime-followup-20261113/`，不要另起一套轮次目录或删除 `build/`。源码回退边界见下文；NR已在更早的SR接缝复制guides到自有slot，后续NR不重读已归还的raw guides，这是最终复核确认的安全前提。

### 已部署改动、验证与旧局证据

用户最新纠正：**不是仅在开启预览时卡顿，主线必须是不开预览的正常渲染**。绝区零native guide预览改造暂停，已另存 `build/fg-runtime-followup-20261113/native-preview-deferred.patch` 并恢复到改造前原字节。撤出时五个生产文件与 `source-before-native-preview.zip` 完全一致，后续仅追加下述原子查询修复；不能把新预览方案说成已实现或已部署。

本轮新增：StarRail正常路径在SetUpscalerGuidePair后早Seal，把共享guides归还从Present颜色复制／NR之后提前到真实SDK快照提交之后；仍以同一实际queue的Signal和DX11 GPU Wait保护下一次写入。FG guide／offline需求保留原recording；颜色预览先colourReady再预约。OfflineWanted无请求直接false，NeedsOpenFgGuideRecording使用原子mode，不以preview try_lock失败当没有需求。没有新CPU完成等待，没有扩池、队列拆分或Reflex策略更改。

最终版已部署：SHA256 `AB0B37E017C59F54608A67A8C5AA6BB2E360FAF55088A7727FFDF20A31457F2F`，33,899,520 B，mtime UTC `2026-11-13T11:26:47.5877949Z`；Release x64 exit0，90秒，`early-guides-atomic-build.log`。中间候选B84被独立复核发现正常Present会求值带mutex的GetPreviewDemand，未部署；最终新增原子GetPreviewMode，替换Present/Capture两处查询，精确revision校验保留。持锁跨线程用例和独立增量复核通过，无剩余源码阻断结论。WARP／源码复核不证明实际GPU排队改善。

最终DLL已分别原位覆盖既有 `local/F6-StarRail-GapPacing`（原FileId `0x000000000000000000070000001df2d3`，2硬链接）及 `local/F6-ASI`（原FileId `0x000000000000000000020000001b42ff`，6硬链接）。崩铁当前GapPacing runtime、原神与ZZZ当前F6-ASI runtime均为同一最终字节，FileId和全部硬链接集合未变。部署回执 `early-guides-deployment.json`，核验 `early-guides-installed-before.json`／`early-guides-installed-after.json`，综合 `early-guides-result.json`。安装根仍为 `D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full`。没有新建包／runtime，没有改启动器选择、INI、profiles或ASI，无需切换选择。尚无本候选新局加载、显示间隔或手动性能验收；需用户重开游戏，先关闭预览复测。

验证：`early-guides-final-tests.log`中FgHandoff WARP 30场景／1186检查，包含下一DX11 writer越过被阻塞的后续Present工作、仍等待真实guide reader的像素证据；三个负控均被检测。GuideCaptureWarp、GuidePreviewWarp、producer replay检查通过；43项真实StarRail准入和10项采样门静态检查及GuideFgWiring连接通过。不是SDK／游戏／FPS验收，尚无本候选手动测试或显示间隔证据。

手动旧局证据：崩铁PID188816，26B磁盘身份，`manual-test-188816.log/json`；用户反馈有所改善但仍卡。18:25:03.400988～18:26:41.688237持续周期前台观测段，2063源间隔P50 44.730ms、P95 57.869ms、max595.247ms，174份唯一有效Reflex GPU启动前等待P50 48.460ms、P95 56.179ms。前台复制槽CPU等待样本max40.555ms；不能删其真实reader退休条件。

原神PID209436，A6磁盘身份，用户基本流畅但有GPU排队／延迟。快照 `manual-genshin-209436.log`，SHA256 `D7C036C74755BEB480C7D87610B97A2510168437C271B12F2A40C0B84DF67777`，43,504,357B；周期前台观测873份有效唯一Reflex GPU启动前等待P50 17.663ms、P95 51.019ms、max78.118ms；复制槽CPU等待样本max50.029ms。三条error为首帧Exposure缺失及18:34:00.065274、18:34:54.611557两次Off+retain result38，不说零错误。完整统计 `comparison-genshin.json`、`comparison-starrail.json`、`manual-genshin-evidence.json`；两游戏统计窗口／构建不同，不作相同条件对比。

ASI日志已快照为 `manual-cache.log`。例如18:25:27.067～27.613、18:25:33.530～34.047、18:26:12.213～12.705的parked/reused覆盖新Evaluate入口空档，Present继续；只证明逻辑feature生命周期间隔，不能证明ASI吞Evaluate。入口后的缓存／早退不能解释无新入口；srOutsideUnknown包含Present，不能叫项目外耗时。Reflex区间减活跃时间也未跨时钟关联，不证明CPU阻断GPU。所有这些旧局均无新显示间隔或加载内存SHA。

ZZZ最新日志实际在 `OptiScaler/local/F6-ASI/logs/nap_cn/OptiScaler.log`，PID201984，18:45:54～18:54:35，SHA256 `943C22E4343851937BF446BD929847A9E220B178F31632BE6031CFB535CAD8EE`，28,878,638B。F6-ZZZ-ASI根日志是11月12日旧局。A6局有真实producer queue/fence、sr_succeeded和depth/MV tags accepted，尚不证明最终FG。CaptureAcceptedGuides要求原独立UI列表，native游戏SR列表不满足，属于确定源码阻断；本局仅记录Preview off，没有直接拒绝状态证据。未来再改需在仍有效的原producer录GPU copy，不能Present重读已归还的ValidNow资源；此线目前暂停。

代码回退：`source-before-early-guides.zip`（本轮最初六文件，SHA256 `6515848A3C3FA340190308E3883DCCD239337E1DE33C7BF03F45C064FFAA0580`）；`source-before-native-preview.zip`（后续runtime/helper已改状态，SHA256 `7925B88142D810B39B65DA887667240F87B4849793F906B319B1D8B92C22B314`）。后者是原子查询修复前的中间候选字节，不是本轮全量修改之前的回退；不能git checkout覆盖累计改动。未提交、未推送。

后续先手动重开游戏复测关闭预览时的战斗卡顿和GPU排队，再按实际日志决定是否继续拆解copy／SDK等待；不把WARP、构建、部署等于实机修复。用户全手动启动、进入场景、操作、设置和退出；AI仅构建、原位覆盖和读证据，不操作桌面或CLI启停游戏。HDR暂缓，SR缓存由用户NgxFeatureCache.asi提供，不恢复内置池。无depth/motion的菜单FG未实现；9项已知问题、7项TODO保留。

## 0.05 上一阶段停止交接：FG-only 配置失效与自主测试（历史）

**以下记录上一阶段停止时状态，已由第0节的续接要求与新部署覆盖。** 当时用户要求：“请填写交接，停止目前的工作。”该阶段未提交、未推送；保留全部既有及本轮未提交修改，不得 reset/clean。

当前唯一产品树 `D:/CODE/DLSS5_NEXT-workers/f6-rewrite`，分支 `codex/f6-rewrite`，HEAD `6cf94c0979a2697775992f4ffa8005f57c8817eb`。以下为停止时状态，下方历史候选和“当前”描述不覆盖本节。

### 授权与保留边界

**历史授权，现已撤销，不得作为新会话操作许可。** 当时用户曾允许 CLI 启动、操作游戏窗口、进入测试场景、采样与正常退出自己启动的会话；随后用户要求“改成我手动测试”，当前 AGENTS.md 和第0节已取代该授权。以下构建／测试记录仍保留为历史。构建选择、功能开关、INI、profiles、ASI 由用户设置；部署仅原位覆盖既有 DLL、保留硬链接，占用则 `.next`，不强杀游戏。

不恢复内置 `PersistentSrDx11` / `PersistentSrPool`，SR 对象缓存继续交给用户自备 `NgxFeatureCache.asi`。原神/绝区零部署未改；9 项已知问题和 7 项 TODO 保留。

### 必须区分的 DLL 身份

| 状态 | SHA256 | 证据与边界 |
|---|---|---|
| 当前实际部署的中间版 | `FECDB5AD0954028F3791DFEFD79633E4DD73C26380ACFC7B13CF72FB3953F5F5` | `deployment.json`；已运行 PID210324；不含最终 RAII 异常修复 |
| 最新已构建的最终版 | `26B48417F6C2C2EDD8FE6537FC7FCFD84B65F421F02F681FF6E077C76C57A962` | `build/out/OptiScaler.dll`；包含 RAII 修复和计数字段更名；未部署、未实机测试 |
| 本轮之前部署的版本 | `2E3CAF8DA5E76179D91B9281B5ECED582D5EA5DCF81C53FAD8D2AD2C9B6A9AEF` | 用户 PID44888、自主基线 PID189788 的当局磁盘身份 |

停止交接时重新读取构建产物、包目录及 runtime 三处的 SHA256，与上表的当前部署和最新构建一致。安装根为 `D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full`，当前包 `OptiScaler/local/F6-StarRail-GapPacing/OptiScaler.dll` 与 runtime `cache/games/hkrpg_bilibili/OptiRuntime/0BEE3ECB82F4166C/OptiScaler.dll` 均为 FECDB5AD；FileId `0x000000000000000000070000001df2d3`、原两个硬链接保持。部署回执的 Artifact 指向可被后续构建覆盖的路径，必须使用回执内的 SHA 区分部署版与最新产物。

最新构建 Release x64 exit 0，33,898,496 B，mtime UTC `2026-11-13T09:53:58.5238524Z`；回执 `build/fg-runtime-followup-20261113/build-final-console.log`，既有编译/链接警告仍在。不能把该构建当作已部署或已游戏验证。

### 本轮源码与独立复核

1. `DlssgOptionsPolicy.h` 新增 `ConfigurationState::InvalidateDlssg()`：独立 FG epoch，保留 Reflex epoch；共享 serial 仍取消重入/被取代事务。完整 Scope、600 源帧 keepalive，以及 SDK 失败、异常、未知 payload、真正 Off/生命周期变化时的全失效均保留。新增提交 reason 与 `ReasonName()`。
2. `DLSSG_Dx12.cpp/.h` 新增 FG-only 失效入口；成功 StarRail gap 只失效 FG ACK，恢复时 Reflex force 改为 `resumingInputGap && !starRailFrame`。独立复核发现 P2：gap 直接 SDK 回调抛异常会绕过普通失败清理；最终 `FinishSuppression` RAII 已修复未完整成功时全失效，覆盖 Off/token/tag、普通 false 及 cached-Off 清标签异常。正常成功仍可保留 Reflex ACK。
3. 新增低频配置计数与 `CallerCpuTrace.h` 的 options / FG UI allocator CPU 采样。最终计数字段为 `completed_attempts`、`submit_attempts`、`ack_hits`，注明 `excludes_throwing_calls=true`、`dispatch_only`；不是完整 SDK 真调用总数，也不覆盖 gap Off/teardown 或抛异常调用。真实 queue/fence 等待、资源退休和当前源帧准入未改。

独立报告 `retained-reflex-review.md` 最终确认 P2 已关闭，本轮范围无剩余已知源码阻断；报告中 R2 仍标为计划，主会话随后已在源码更正计数字段。新增“抽取实际 suppression 生产函数”的异常回归在用户要求停止时被中止，当前无完成或通过证据；不能用 9204 项策略测试替代该生产异常路径验证。本轮子智能体均已关闭，不再调用。

本轮修改前源码 `build/fg-runtime-followup-20261113/source-before-runtime-followup.zip`，SHA256 `6C71648C0F729CE01667B72DD2722C406F8FD8FE056394A56E0563814B66E76D`；单独差分 `runtime-followup.diff`（已纠正 CRLF 比较问题，约 299 行）。这是代码保存点，不要求切换包或恢复启动器设置。

### 用户新局与两次自主运行

全部固定证据在 `build/fg-runtime-followup-20261113/`。时间为 2026-11-13 本地时间；加载模块路径与当局磁盘身份有记录，三局 loaded-memory SHA 均未测。

- 用户 PID44888，17:08～17:12，正常退出。完整日志 13,214,936 B，SHA256 `8282F01E325191BF61392C3708AF65B106E9426F11AC96EA5D7AD0CEFA78C539`，session 保存逐字节一致；磁盘为 2E3CAF8D。来源 `provenance.json`、`independent-log-findings.md`、`independent-analysis.json`。sampled 前台 2567 个完整源间隔 P50/P95/最大 42.425/57.987/777.318 ms，21 次 >=100 ms；69.954 秒跨失焦，不当技能卡顿。37 次 gap/fresh 配对（36 次完整前台），fresh→恢复中位 4.956 ms、最大 32.596 ms；短至 43.595 ms 源周期也会触发 Off/On。前台 210 份 Reflex 同报告 GPU 启动前排队 P50/P95/最大 43.190/56.383/94.373 ms。20 条同步 present mutex 警告与切换相邻，仅证明相关，未证明根因。
- 自主基线 PID189788，2E3CAF8D，17:42:47 启动，17:47:59 请求 `CloseMainWindow` 并确认退出；`baseline-exit.json` 的 ExitCode 为 null，不能补称 0。日志 `OptiScaler-189788.log`，19,497,105 B；`baseline-runtime.json` 和 `baseline-launch.json` 绑定创建时间、模块路径和启动。前台 30 秒显示采样 3540 个有效间隔，P50/P95 7.6095/12.8631 ms，约 118.47 Hz，详见 `baseline-focused-display.json/.csv`。首份 `baseline-display` 为失焦采样，整体状态 unknown，不能作为前台性能指标。
- 自主候选 PID210324，FECDB5AD，17:50:06 启动，17:53:36 请求 `CloseMainWindow` 并确认退出；未记录退出码 0。日志 `OptiScaler-210324.log`，13,674,444 B；`candidate-runtime.json`、`candidate-launch.json` 与 `candidate-exit.json` 保存当局身份及退出。49 次 gap 对应 49 次 fresh 恢复；source3610 的 3600 次配置处理中，FG 提交尝试 49、ACK 复用 3551，Reflex 提交尝试 6、ACK 复用 3594（5 次 keepalive），证明正常路径可跨 gap 保留 Reflex ACK。该中间版日志字段 `dispatch_real_calls` 应理解为提交尝试。`candidate-focused-display.json/.csv` 已保存，停止时尚未整理其显示统计。

汇总为 `autonomous-runs.json`。两局自主运行各有一条 error 尚未核对，不能称零错误；窗口工具初始化一直报“系统找不到指定的路径”，重置后仍失败，没有成功截图或视觉观察。CLI 激活步骤报告失败，后续日志有 focused:yes，只能作为焦点日志证据。两局未确认相同场景，不能宣称战斗卡顿或延迟改善；显示频率也不能当有效插值或视觉通过。停止前已确认自己启动的两局退出，未操作其他旧原神进程。

### 已有验证与未闭环项

已有 options CPU 9204、pacing 323、residency 1035、StarRail 真实准入 43、gap pacing 610、options 静态连接 98、preview 静态 8 项通过；本轮相关产品文件 `git -c core.whitespace=cr-at-eol diff --check` 通过。本轮没有重跑全量 shared/WARP。最新 RAII 版已构建，但没有部署或实机测试，也没有新增生产 suppression 异常回归完成/通过证据。

队列拆分仅只读调查，见 `queue-separation-review.md`，没有实施。不能仅更换 present queue 或删除 same-queue 门；必须同时处理 producer queue→FG reader 的真实凭据/Wait、reader→下一 DX11 writer 的独立共享返回 fence、SDK fake backbuffer 与 UntilPresent 输入复用、各真实 queue/fence 的退休及多 signaler 共享 fence 乱序风险。没有证据证明拆分一定解决卡顿。

**继续工作须等待用户重新要求。** 届时优先承接：未部署的最终 RAII 版与部署中间版身份差异、未完成的生产异常回归、两局 error 原文核对、候选显示统计以及有场景证据的卡顿/排队/视觉验收。当前用户反馈仍是“平均帧数提高，卡顿点还在”；不得因构建、ACK 命中或独立复核通过而宣告性能问题解决。`build/` 中的日志、差分和源码保存点为 ignored 资料，跨机器交接须另行保留。

## 0.1 上轮部署：崩铁 FG 配置去重复与队列切换（2026-11-13）

**用户已实测上一轮 D1004802：平均帧数提高，卡顿点仍在。新候选 2E3CAF8D 已原位部署，实际加载、画面及性能尚未验收；FG 排队与卡顿恢复目标仍未闭环。** 不把平均帧数提高等同于卡顿解决。

当前唯一产品树 `D:/CODE/DLSS5_NEXT-workers/f6-rewrite`，分支 `codex/f6-rewrite`，HEAD `6cf94c0` + 未提交改动；不要 reset/clean。部署仅覆盖既有崩铁 DLL，保留包与 runtime 硬链接；占用时同目录 `.next`，不得声称已替换。当时未修改启动器选择/开关、INI、profiles、ASI，也未操作游戏进程/窗口；后续测试权限以第0节为准。

新局证据与本轮回执集中于 `build/fg-stutter-recovery-20261113/`：

- `OptiScaler-185544.log`：本地 07:20～07:26，完整 24,671,677 B，SHA256 `4B262C6BFB9421499A8C1ACA6EA25EEC7E8524F666AB950176E488AE0416F16F`；与 session 保存的 16 MiB 尾段逐字节匹配。磁盘 DLL 当时为 D1004802，loaded-memory SHA 未测，正常退出。本局没有同步显示采样或技能时间标记。
- 一次源 Evaluate 间隔 1738.783 ms 后反复出现长间隔；按连续 8 次间隔不超过 64.086 ms 的离线定义，约 4.409 秒恢复源节奏。59 次断档均找到后续 fresh 恢复，典型 fresh Evaluate→FG 恢复 7.117 ms，最大 54.250 ms。优先调查反复缺源与提交背压，未证明 fresh 已到后 FG 仍卡死数秒。
- 517 份唯一 Reflex 报告的 GPU 启动前排队 P50/P95/最大为 28.586/50.603/82.093 ms；copy allocator CPU 等待最大 66.471 ms，copy Execute 提交最大 155.921 ms。CPU 跨度可能嵌套，提交耗时不等同 GPU 执行耗时；没有已记录 allocator 等待 5 秒的证据。FramerateLimit=auto，不归咎于限帧。
- 分析与来源见 `findings.md`、`analysis.json`、`samples.txt`、`provenance.json`、`run-evidence.json`；`analyze_recovery.py` 已执行，Reflex 数据与现有运行证据解析器交叉核对。

本轮去除 StarRail 专用的 `SubmissionPolicy::EveryDispatch`，使用已有公共 ACK 复用完整 scope/payload 相同且由产品独占的 FG/Reflex 配置；保留未知/共享 SDK 的真实调用、600 源帧 keepalive、失败失效、Off→fresh On/Reflex，以及每帧 tags/constants/Dispatch 和当前 source 的 Accepted 检查。另修复 `_WaitForInteropCopyOnPresentQueue()` 成功退休旧 queue 后未采纳 null owner、导致后续反复 CPU drain 的问题；失败仍保留旧 owner，实际 queue/fence 退休条件不变。未证明 PID185544 曾触发此 null 转换，不能称为该局卡顿根因。

options CPU 8742、pacing lease 323、residency 1035、gap pacing 610、StarRail 真实准入 43、options 静态 94 项通过；interop 33 项连接与 195 项抽取生产代码 CPU 检查通过，旧 null-owner 负控按预期失败。重跑 FG handoff WARP 29 场景/1102 检查及负控、bridge retirement WARP 15/494、NR output WARP 1596、DX11 shared read 121、swapchain policy 207 和 Reflex timing 12 场景；未全量重跑 shared。当前主会话新建的 gpt-6.1-sol/high 复核 options 变更无已知源码阻断，主会话复核 queue 修复。离线验证不能替代游戏性能验收。

Release x64 构建 exit 0，既有警告保留。新 DLL 33,894,400 B，SHA256 `2E3CAF8DA5E76179D91B9281B5ECED582D5EA5DCF81C53FAD8D2AD2C9B6A9AEF`，已在本地 07:55 原位覆盖 `D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/OptiScaler/local/F6-StarRail-GapPacing/OptiScaler.dll`。其与 `cache/games/hkrpg_bilibili/OptiRuntime/0BEE3ECB82F4166C/OptiScaler.dll` 保持同一原 FileId 1970324838937299、2 个硬链接，两处哈希一致。两份 INI 与两份用户 ASI 哈希未变；核验并移除仅含旧 D100 字节的过期 `.next`，当前无待替换。源码、构建和部署回执见 `round-result.json`、`deployment.json`、`build-console.log`、`options-tests.log`、`queue-contract-tests.log`。本轮修改前源码保存点 `source-before-options-queue-recovery.zip`，SHA256 `F4D4AF37B83C060CE1B048BCB616ED5EEDC72F222993B090A0F36F559FEEFF96`，只用于代码回退。

此处为07:55部署时的历史边界；17:08的新局PID44888和后续修复以第0节为准。尚未实施队列拆分：SDK 的 `eBlockNoClientQueues` 目前仅支持 Vulkan，D3D 会退回阻塞 presenting queue；现有 shared-guide 依赖同一 source/presenting queue，拆分必须同时证明 producer→reader、reader→下一 DX11 writer 与真实队列退休，不能只切枚举或移除等待。

## 0.2 更早：FG 共享读取与预览退休（2026-11-13）

以下为 D1004802 的实现与当时回执；用户随后确认平均帧数上升但仍卡，当前部署以第 0 节为准。该轮补齐 PID171748 的实际显示采样，证据目录 `build/starrail-skill-stutter-20261113/`：

- `display-battle-20261113.csv`：PID171748，主物理链 `0x000002DFB91E4100` 共 3822 次事件、5 次 dropped。显示间隔 P50 7.187 ms、P95 10.534 ms、P99 28.224 ms、最大 241.687 ms；87 个间隔超过 16.7 ms。CSV 保留原始的 14:17:32.775～14:18:02.682 时间值，其绝对时间存在偏移，不作为本地实际时间。用户确认采样全程明显卡顿，显示事件多不等于有效插值。
- `OptiScaler-171748-display-battle.log`：FILETIME 证明日志前缀已经是本地约 06:17；旧文档按 UTC 再加 8 小时为 14:17 的解释错误，不能把该局排在 07:20 新局之后。相对间隔结论保留：源 Present 中位 43.954 ms；最大显示空档对应约 241 ms 源空档，约 240 ms 在产品 hook 外。两次约 536/467 ms 暂缺 Evaluate 后第一张 fresh 源帧就恢复，无本局乱序或持续不恢复证据。不能凭 CPU burst 判断显示挤帧，不能直接删 Sleep。
- `display-battle-findings.json` 汇总本次事实、边界和原始文件哈希；既有 summary/window 文件保留。
- `guide-pair-171748-622126334.trace.json` 只有事件，没有 `f6.guide-pair.v1` 像素对。trace 比战斗采样晚十多分钟；phaseVerified=false，不当成同步像素证据。源/提交/最终颜色 join 正常不代表 guide 像素没有被覆盖。

该轮代码：

1. 预览三槽原需等待四槽 UI producer 下一轮 Reset 才可发布。新增 `GuideCapture::NeedsReset` advisory，由 DLSSG 在真实 UI owner fence 完成、列表未打开时实际 Reset allocator/list、通知既有 reset 路径并 Close；不等 GPU、不扩池、不预留未提交 fence 目标。正常预览仍最多 30 Hz。
2. 将已有 DX11 shared-guide pin/handback 覆盖崩铁。FG RF 读取晚于 SR 输出交接，Present 在原提交位置 Seal 实际读，并在其 Execute/Signal 后建立 DX12→DX11 反向依赖；下一次 `PrepareUpscalerResources` 写共享 cache 前也 Seal。Lifecycle guard 只串行，不触发 Inputs 的下一帧准入。frame/generation/owner/queue 与核心提交回执必须一致，禁止借诊断 observation 证明交接。
3. 双帧导出失败保留最后捕获原因并写 trace；超时边界已就绪的真实双帧走正常校验/导出。没有像素时仍不伪造像素文件。

最终验证已通过共享交接 WARP 29 场景/1102 检查，旧 queue、延迟 guide 读取与缺少 writer Wait 三项负控均按预期检出；GuideCapture 24019、GuidePreview 1317671、重复 producer Execute 58、MenuPreviewOutput 992 检查通过，包含实际忙队列不能提前 Reset 的条件。610 项源 gap pacing、43 项 StarRail 真实准入及定向静态检查通过；未全量重跑 shared 回归。gpt-6.1-sol/high 最终重新读取磁盘复核，无剩余已知源码阻断；运行性能和像素双帧仍未验收。

该轮 Release x64 构建 exit 0，DLL SHA256 `D1004802E3C91B405E9DD903211FB91D651C7F8792D99AB6BDB4E012A92D95A1`，33,894,912 B，既有编译/链接警告保留。首次覆盖遇到错误 32，用户手动退出崩铁后原位覆盖成功：`D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/OptiScaler/local/F6-StarRail-GapPacing/OptiScaler.dll` 与 `cache/games/hkrpg_bilibili/OptiRuntime/0BEE3ECB82F4166C/OptiScaler.dll` 为同一原 FileId 1970324838937299，nlink=2；当时两处 SHA 与候选相同。两份 INI 和两份 ASI 哈希未变。原暂存 `.next` 当时与安装字节相同；当前安装及待替换状态见第 0 节。

精确测试、源码与部署回执为上述证据目录的 `guide-handoff-result.json`、`guide-handoff-deployment.json`，构建输出另存 `guide-handoff-build-console.log`，捕获/预览输出为 `guide-preview-tests.log`。本次 13 项修改源码/测试指纹构建前后及部署后匹配，不是全部依赖指纹。

该轮源码保存点 `source-before-guide-preview-retirement.zip` 在同一证据目录，包含修改前字节，SHA256 `D3BC243E1836F56818D087991C80C3D5A3AEF07AAE219FAEBDA45D64C9212FCA`；只用于代码回退。更早 `source-before-marker-gap-fix.zip` 及 AFA9 回执保留原身份。旧切包/启动器恢复脚本不是当前部署入口。

插件仍在用户自备目录 `D:/DL/F6-StarRail-plugins-20261113`，MFG 与 NgxFeatureCache 均已有本局工作证据；后者与用户 ZIP 一致，不再归因于没放插件。不恢复内置 SR 对象池。原神/绝区零部署未改，HDR 暂缓，无 depth/motion 菜单 FG 未实现；9 项已知问题与 7 项 TODO 保留。

以下为历史，不覆盖第 0 节。

## 1. 7D 候选阶段：2026-11-12 历史状态

以下为 7D 候选阶段记录；其后源码状态和当前验收边界以第 0 节为准。**普通 FG Release x64 候选 7D042E99 已构建并通过当时的定向回归；未部署、未实机验证。** 下方历史私有候选和部署记录保留原身份。

### 目标与身份

该阶段目标为修复排队、绝区零已开 DLSS 却提示未接入、星铁只有 NR 没有 FG；当前范围以第 0 节和根 AGENTS.md 为准。

| 对象 | 本次事实 |
|---|---|
| 唯一产品写树 | D:/CODE/DLSS5_NEXT-workers/f6-rewrite，codex/f6-rewrite，HEAD 9ab9686；既有大量未提交改动原位保留，禁止 reset/clean |
| 该阶段普通候选 | build/out/OptiScaler.dll；SHA256 7D042E990FF913242D0ED67B0F003E6A9E1794315E29DA805C335AE302C8B6F3；33,942,016 B；Release x64 exit 0，BUILT_NOT_DEPLOYED |
| 链接与导出 | 该历史候选已重新链接；53 个必要 NGX 导出齐全，全部导出名称与序号和旧普通候选一致，PE 版本已核验 |
| 源码身份 | build/input-integration-source.json，845 项声明输入构建前后相同；包含工厂 provenance 头，不包含全部外部传递依赖或生成版本头 |
| 旧候选保留 | 8C9418B6／92D1BACE 字节与回执在 build/rollback/queue-latency-* 保留并重新核 SHA；私有 ASI 仅作历史，不生成新私有候选 |
| 该阶段指针 | current-artifact.json／current-build.json 当时指普通候选，current-tests.json 对应该候选；详情 input-integration-{standard-artifact,source,tests,review}.json |
| 安装回执 | 仍为 8FCB8632011D46FC4FC87075516E7441F966F676A6A7CEFFD8A741AB5F6ACFA6，回退 65DE30C4；本次不改安装、不重新认证安装字节 |
| 本次边界 | 未部署、未改用户配置／profiles、未启动或操控游戏、未提交／推送；构建既有警告保留于日志，不称零警告 |

### 续接完成的源码与修复

- 保留既有排队、ZZZ caller、FG hook HRESULT／quarantine 和 CanSubmitInputs 准入改动；不删除真实 queue/fence/Reset 退休门，不扩大资源池或借用旧帧。
- 补菜单缺失的 hooks/FG_Hooks.h 包含；首次编译失败日志保留，最终普通产品编译成功。
- 独立复核确认公共 GenshinNativeQuery::Begin 的原始 Detours Begin 取得所有权后失败会遗留事务。新增 BeginDetourTransaction()，对非 ERROR_INVALID_OPERATION 的已取得所有权失败立即 Abort、保留原始错误；Abort 失败撤销 provenance，不 Abort 已存在的事务。三个原始 Begin 分支统一使用该入口，Own::Batch／Detach 不会再漏掉这类清理。
- build/record-input-integration.py 改为普通 FG 单构建记录；核验旧备份、链接对象、导出、PE 版本及冻结指纹后才更新候选指针，安装回执不随构建更新。

### 本次验证及边界

| 验证 | 结果 |
|---|---|
| FG Hook／Set／Create／Retire | 54 场景／1867 CPU 检查通过；绕过错误传播负控在第 3 项检出 |
| NGX caller | 42 项真实 adapter 检查通过；真实 WARP COM identity，无 GPU 命令；旧拒绝逻辑负控在第 16 项检出；proxy GUID 解包仍无动态覆盖 |
| FG input admission | 38 项通过；绕过 hook 失败门的负控在第 3 项检出 |
| 工厂 Begin 清理 | 26 项实际抽取 helper CPU 检查通过，三个 wrapper 分支静态核验；覆盖已取得所有权失败／后续可 Begin、已有事务不 Abort、Abort 失败撤销；旧缺陷负控在第 2 项检出 |
| ZZZ／NGX | ZZZ scope 16 套、wiring 107 项；Router 9 套／Release 7 套通过 |
| 调度／latency | 1380 实际 wrapper CPU 检查、1065 调度检查及 options wiring 95 项通过 |
| 最终核心定向回归 | FG handoff WARP、bridge retirement WARP、ReflexQueueTiming、DlssPresetMenu、NrPresentationSource、NrPresentationOutput WARP、DlssgPacingLifetime、FgColourJoin、InteropSwapchainPolicy、NrReconfiguration、DlssgOptionsPolicy 共 11 套通过；内建负控按预期失败 |
| shared 回归 | 最终工厂 Begin 修复前执行过 shared 段并 exit 0；修复后重跑 11 套及独立 adapter，不冒称最终全量公共套件重跑 |
| 独立复核 | 当前主会话新建 gpt-6.1-sol / high；首次发现工厂事务问题，主会话核实并修复；最终窄范围复核与主会话结论见 build/input-integration-review.json |

最终逐项退出码在 build/input-integration-adapter-tests.json、build/input-integration-final-core-tests.json；完整范围在 build/input-integration-tests.json。构建日志 build/input-integration-standard-build.log／build/msbuild.log。以上不能证明 SDK 推理、实际插帧输出、游戏画面、真实显示率或性能通过。

### 最新固定实测：2026-11-12 上午

[三局固定测试记录](../build/runtime-tests-20261112.md)已保存崩铁大世界 PID129300、绝区零 DX12 PID197852、崩铁副本 PID181400 的原文／配置／SHA／解析与报告。副本完整原文 21,726,659 B，包含启动头，和启动器 16 MiB 尾段后缀匹配；末条日志自身截断。

- 大世界反馈 FG 卡顿／延迟高，记性能未通过。失焦前连续帧 107–1748 源入口约 24.67 Hz，间隔中位 40.492 ms、最高 81.398 ms；独立分析经主会话复算一致。121 份 Reflex 报告中位／P95 为 46.978／72.421 ms，最高 106.432 ms 中 GPU 前排队 69.117 ms、GPU 区间 37.315 ms；不是完整点击到显示延迟。
- 副本 447 份唯一报告中位／P95 为 45.597／85.916 ms，排队峰值 86.177 ms；单列 3.287 秒异常主要在 queue 开始前。焦点、窗口和场景不同，不能宣称改善／恶化百分比；用户未单独确认副本流畅通过。
- 两局崩铁都有 FG Dispatch 成功，不能再沿用 PID173944 的无提交状态解释它们；SDK 接受 5 张生成帧不等于实际 6× 均匀显示。
- 绝区零已按 DX12 确认成功创建／调用 DLSS，但两句柄 Create／Evaluate／Release 归为 backend，未接入 selected 输入，不是游戏没开 DLSS；具体拒绝分支仍未知。
- 三局均有 外部插件 初始化日志，不能记作普通候选 7D042E99 的实测；精确 loaded-memory SHA 未认证。本轮不改产品／用户配置、不构建、不部署、不操控游戏、不提交。

### 仍未闭环与下一验收边界

**星铁** build/starrail-fg-173944.log 的两个 hook 错误 8 底层原因仍未知。修复了确定的错误传播与事务清理问题，但不能宣称 FG 已恢复。

**ZZZ** 旧固定证据 C:/Users/thx11/AppData/Local/Temp/F6-zzz-dlss-20261112/ 证明游戏确实 Create／Evaluate DLSS；新 caller fallback 尚未实机确认。排队改善、NR 持续细节、残影、GPU 卡死、HUD 与显示／延迟仍逐项待验。

本次不部署。后续部署按目标 DLL 实际文件占用处理：可写原位保留硬链接；被占用写同目录 OptiScaler.dll.next，只记待替换；不查询或终止游戏进程。游戏由用户手动启动／进入场景；实际加载、星铁 NR＋FG、ZZZ 接入及性能分别绑定新 PID、加载身份和当局固定日志。保留独立 SR／NR／FG、用户参数／profiles、内部 FSR 禁用及外部桥 2.4 ABI。

以下保留架构与历史证据；涉及旧候选、暂停或私有 ASI 的描述均服从以上最新状态。

## 2. 工作区、Git 与资料边界

| 位置 | 用途与分支 |
|---|---|
| `D:/CODE/DLSS5_NEXT-workers/f6-rewrite` | **唯一 F6 产品写树**；`codex/f6-rewrite`；在这里构建、测试和生成候选 |
| `D:/CODE/DLSS5_NEXT` | `master`；迁移基线、导航和共享逆向研究。本树的产品源码未合并 F6 工作树最新改写；在这里构建得到的是另一份基线 |
| `D:/CODE/DLSS5_NEXT/tools/research/encore-f7` | 已保存的 Encore／历史 NR 逆向、离线参考、测试和固定输入；不是 F6 运行时 |
| `D:/DATA/Documents/ChatGPT/DLSS F5 NEXT` | 旧根、旧 Git、历史日志、回退及冻结 F5 来源；保留原位 |
| `D:/CODE/DLSS5_NEXT-workers/f7-clean-rewrite` | 独立 F7 工作树和 Encore 二进制研究资料；不是 F6B2，不作为本轮写入目标 |
| `D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full` | 实际安装根；目录名不证明启动器当前版本 |

本仓库当前没有配置远端；本次保存点都只在本机。跨机器交接时应复制完整 Git 仓库（含分支）或另行制作 bundle，并另存所需 ignored 证据；只拉取一个远端仓库不会自动得到这些本地提交。恢复相同布局时，可在导航根执行 `git worktree add D:/CODE/DLSS5_NEXT-workers/f6-rewrite codex/f6-rewrite`（仅目标目录尚不存在且分支未被其它树占用时）。

本次整理前：F6 树有 **141 个修改文件、201 个未跟踪文件**，主树有 **3 个修改文件、257 个未跟踪文件**，两树暂存区均空。有效源码、生产嵌入 shader、测试夹具、研究输入和许可均保留；没有使用 reset/clean 删除工作，也没有合并两条分支或推送。

F6 提交 `ea8c304` 完整保存此前 342 个路径。主树的共享研究和桥审阅保存于 `df97f06f5c2f7bdb3657633200d3c70f874c2697`，本次616项CPU测试通过；随后文档提交可通过下列命令定位，无须依赖 DLL 中的版本字符串：

```powershell
git -C D:/CODE/DLSS5_NEXT-workers/f6-rewrite log -3 --oneline
git -C D:/CODE/DLSS5_NEXT log -3 --oneline
git -C D:/CODE/DLSS5_NEXT worktree list --porcelain
```

其它登记工作树包括 `f6-integration`、`finaloutput-runtime`、`genshin-baseline-recovery`、`genshin-compile`（detached）、`genshin-guides`、`genshin-output`、`mod-filter`、`nr-continuity`、`nr-depth-orientation`、`nr-detail`、`zzz-input-route`、`zzz-source-clock`。本次不修改、提交、合并或清理这些树；当前分支和状态以 `git worktree list` 及各树状态为准，不能把它们当作可删除缓存。

`build/` 被 Git 忽略，但其中不仅有可重建中间件，还包含候选 DLL、部署回退、日志、源码哈希及验收回执。**Git 干净不表示磁盘没有这些资料，也不允许删除它们。** 换机器时须额外备份需要的候选、回退和原始证据；只克隆 Git 不能恢复全部运行资料。生成版本头由构建写入并忽略，主许可证和第三方署名留在 `LICENSE`、`Licenses/`、`external/`。

## 3. 用户要求与当前产品路线

原神默认是 **真实源帧呈现输入 → NR → 细节持续保留 → FG**。它指对真实源帧做一次处理，再把同一最终颜色交给正常显示和 FG，不是对每张物理输出／生成帧反复运行 NR。保留 SR 前、SR 后 NR 入口作为对照；不能把旧文档的“硬性禁止切入口”当成当前行为。

```mermaid
flowchart LR
    E[真实 DLSS Evaluate] --> S[SR 成功与源身份]
    E --> G[提前封存本帧深度和运动]
    S --> P[源帧呈现输入]
    P --> N[NR 模型与逐层 Look]
    N --> H[当前残差与可用历史]
    H --> C[最终 Look 与本源帧唯一颜色]
    G --> N
    G --> H
    G --> F[FG 标签与 SDK 提交]
    C --> F
    C --> D[原始源画面显示]
    F --> O[物理输出与菜单预览]
```

必须持续满足：

1. F6 **内部 FSR 桥及相关探测保持禁用**，实际深度／运动来自 DLSS/NGX Evaluate；外部 NGX FSR 桥仍需兼容，当前保留其 2.4 ABI。旧 FSR 捕获代码留存不等于运行时启用。
2. NR、FG 的方向、缩放和配置独立。不自动翻转纹理、修改运动 Y 符号或猜移帧号。行翻转、分量取反、深度近远约定是三种不同问题。
3. 保持用户层数、NR 绝对工作尺寸／百分比、Look、效果、历史时长及 FG 倍率。比较 SR 前／后／呈现入口时，必须记录实际工作像素数；相同百分比未必同绝对分辨率。
4. 源帧、SDK token、生成输出、物理显示 owner 分开。源事务只执行一次；生成回调不推进源时钟，不重复 pacing，也不再次加工已处理颜色。
5. 正常源画面和 FG 使用同源、同代次的最终颜色；失败／跳过选择本帧结果，不能拿旧 NR 成品冒充当前结果。
6. 资源的提交、读写交接和退休只能由实际所属 queue/fence/value 及 recording Reset 证明。CPU 返回、Ready、观察快照和窗口 ACK 不能替代；不能删等待或盲目扩池掩盖断链。
7. 没有 HUD 输入时继续 FG，明确“UI 未保护”。SDK 自行生成插帧，不要求应用给每张生成帧补交一套假深度／运动。
8. 复用原有预览条，一次选一路；不恢复转头校准向导、常驻评分 worker 或低清 CPU 格子画布。菜单关闭后预览仍可显示，选“关闭”停止新增采样。

## 4. 代码与接口导航

下表路径统一相对产品工作树的 `OptiScaler/` 目录。优先沿实际调用链读，历史行号可能已变化。

| 模块 | 关键位置 | 责任 |
|---|---|---|
| NGX 入口 | `inputs/NVNGX_DLSS_Dx11.cpp`、`inputs/NVNGX_DLSS_Dx12.cpp`、`inputs/NgxFeatureRegistry.h` | 真实 Evaluate、feature 与本次参数身份 |
| 源描述与观察 | `runtime/GuideSourceMetadata*.h`、`runtime/InputObservation.h`、`framegen/GuideOrientation.h` | 不可变源元数据、字段来源、方向；观察结果不授权退休 |
| NR 源准入 | `runtime/NrPresentationSource.h`、`shaders/dlssnr/DlssNr_GenshinPresentation.inl` | 源连续性、单次 claim、呈现入口 |
| NR 执行 | `shaders/dlssnr/DlssNr_Dx12.cpp`、`shaders/dlssnr/DlssNr_Late.inl`、`dlssnr/DlssNrFeature_Dx12.h` | 模型、多层、Look、最终结果和热重建 |
| 当前颜色事务 | `runtime/NrPresentationOutput.h`、`framegen/dlssg/FgColourJoin.h` | 私有处理与一次发布；避免不同源颜色汇合 |
| 持续细节 | `shaders/dlssnr/DlssNr_DetailHistory.inl`、`shaders/dlssnr/DlssNr_DetailHistoryPolicy.h`、`shaders/dlssnr/precompile/dlssnr_detail_history.hlsli` | 逐源帧残差历史、像素拒绝与最终稳定 |
| 旧间隔复用 | `dlssnr/DlssNrDetailReuse*.h`、`shaders/dlssnr/DlssNr_DetailReuse.inl` | 旧的少跑模型路径，和持续保留分开 |
| recording 生命周期 | `shaders/dlssnr/DlssNr_RecordingLifetime.h`、`shaders/dlssnr/DlssNr_WatchedLists.h`、`runtime/FenceCompletion.h`、`runtime/GpuWorkDomain.h` | 真实 queue、Use、完成和 Reset 边界 |
| GPU 计时 | `shaders/dlssnr/DlssNr_GpuTime.h` | 复用真实 recording fence；不另建 Signal |
| FG 与 SDK 状态 | `framegen/dlssg/DLSSG_Dx12.*`、`framegen/DlssgStateSample.h`、`framegen/dlssg/DlssgOptionsPolicy.h` | 实际 tag、GetState 区间、选项及 SDK 提交 |
| Pacing 与 latency | `hooks/FG_Hooks.cpp`、`framegen/DlssgPacingLifetime.h`、`framegen/FgPacingLease.h`、`framegen/FgSourcePacing.h`、`framegen/FrameLatencyOwnership.h` | 锁外等待、每源一次、waitable 对象所有权 |
| DX11／DX12 交接 | `with_dx12/dx11_with_dx12_sc.cpp`、`upscalers/IFeature_Dx11wDx12.*`、`native/Dx11FrameSource.cpp` | source queue、共享颜色 reader/writer、输出 owner |
| SDK／物理输出 | `hooks/Streamline_Hooks.*`、`wrapped/wrapped_swapchain.*`、`wrapped/SwapchainHookBoundary.h` | SDK 与物理输出分离；外部桥包装器 ABI |
| 单选 GPU 预览 | `runtime/GuideCapture.*`、`runtime/GuidePreview.inl`、`shaders/preview/GuidePreviewShader.h`、`menu/GuideDiagnosticsMenu.*`、`menu/menu_overlay_dx.cpp` | 按需快照、生产与 renderer 读取租约 |
| 配置与 UI | `Config.*`、`dlssnr/DlssNr_Menu.cpp`、`menu/NextgenLookControls.h`、`nvapi/NvApiHooks.cpp` | 独立设置、Look 最终画面、SR/FG 模型选项 |
| 其它游戏 | `upscalers/GameRoutePolicy.h`、`runtime/StarRailResidencyPolicy.h`、`inputs/FG/` | 星铁／ZZZ 的输入、source/SDK/owner 分流；逐游戏验收 |

表中所有路径（包括 `runtime/`）均在 `OptiScaler/` 下；`*`仅用于表示同模块头／实现等多个文件。

## 5. NR 细节持续保留：当前设计与未闭环问题

**逐源帧完整模型计算**和旧的“间隔运行模型再复用成品”是独立路径。持续保留启用时独占其残差历史，不因历史拒绝而回落旧间隔历史。历史保存 NR 相对当前原画的残差／原始结构／年龄；显示融合结果不能再次存回长时原始历史，否则会放大拖尾和跨表面污染。

历史须满足同源域、连续性、区域／缩放、有效变换、真实完成及像素表面约束。已有跨表面修复限制 donor 和非零中央 tap 与当前表面相容；缺 guides、无连续性或未完成时继续当前 NR。模型、尺寸、层数、方向及历史参数变化须清除不兼容历史，并从当前入口推进安全重建，无需切出窗口。

当前 UI 提供独立的每帧历史调试窗和共用参数；必须分别观察“收到／准入／已录制／已提交／完成／非零贡献”，不能用模型成功、历史发布或窗口全绿证明像素有效。图像预览与贡献图是证据，观察状态不是资源凭据。

| 设置／配置字段 | 当前语义与默认值 |
|---|---|
| `DlssNrPresentedTemporalDetail` | 持续保留总开关，默认 false；不等同 `DlssNrDetailReuse` |
| `DlssNrPresentedTemporalDurationMs` | 长时残差衰减时间，0～2000 ms，默认 0；0 关闭长时携带 |
| `DlssNrPresentedTemporalMaxAgeMs` | 历史年龄上限，16～5000 ms，默认 500；与衰减时间不同 |
| `DlssNrPresentedTemporalStrength` | 默认 0.85 |
| `...DepthTolerance`／`...ColourTolerance` | 每帧路径独立容差，默认均 0.08 |
| `...MotionTolerance`／`...NoiseFloor` | 默认 2 工作像素／0.01 |
| `DlssNrPresentedTemporalStabilityMs` | 最终稳定的时间常数，0～2000 ms，默认 0 关闭；不是冻结整帧或精确时间窗 |
| `...StabilityFloor`／`...StabilityClamp` | 低可信稳定比例默认 0.65、外观变化容差默认 0.08 |

最终稳定只平滑当前残差，状态独立于长时原始历史；总开关打开时可在长时保留时长／强度为 0 的情况下独立工作。坏深度／运动不等于无条件接受整帧旧画面；仍保留真实相邻源、外观变化、逐通道上限和重置门。较大稳定参数可能拖尾，尚未完成游戏验收。开启时使用两张模型尺寸 FP16 状态纹理，关闭不分配该组状态。

用户仍报告全屏拒绝、转镜头丢细节而发白、光源与噪声频繁变化，之前还有 1 秒栅栏分身和人物细节投到地面。应先在每帧调试中确认实际参数、拒绝图、最终稳定权重及源帧年龄，再用同对真实输入定位；不要再靠只放宽准入、给旧帧续命或把非零贡献当画质通过解决。

## 6. 已完成、待验证与暂未实现

| 项目 | 当前事实／验收边界 |
|---|---|
| 呈现 NR＋FG 主链 | 7C281A54 的明显卡顿／旧帧闪回获用户确认解决；关键队列与颜色交接须保留 |
| 持续历史与最终稳定 | 已有独立实现、滑条、每帧调试和生产 shader 测试；81DBE9A5 已部署，但用户效果与卡死问题未通过 |
| Look | PID164004 的 24 次 resolve 均为 `debugView=2`，原始模型预览遮住最终 Look。DD53514B 在实际改 Look 或点击“查看最终效果”时返回最终画面；仅浏览不改设置、不强启 NR。修复随EA3059BA部署，实机未验收 |
| GPU 计时开销 | DD53514B 去掉 timer 自建 fence／重复 Signal，query/readback 绑定真实 recording Use；GPU 完成才读，Reset＋完成才复用。没有新增 CPU wait |
| GPU 分段 | 前 3 次及每 64 次 dispatch 增加 6 个 timestamp，形成 7 个不重叠区间。它是同 queue 时间跨度，不是独占 GPU 活跃时间 |
| SR J/K/L/M | 已接配置和现有 SR 重建流程；菜单选择不证明 SDK 实际加载该模型 |
| FG A/B/C | 已接进程内 NVAPI 查询覆盖，保存后重启；PID175744 的 SDK 明确接受 C，其它选择及可靠热切换未验；不写驱动 profile |
| HUD 保护 | 已有 HUD-less/UI 色＋Alpha 标签及同源双标签条件；外部桥生产回调和 alpha-only ABI **尚未接入**。见 [HUD 合同](FG-BRIDGE-HUD-CONTRACT.md) |
| 轻微 FG 残影 | 世界／人物与 UI 问题分别观察；没有证据证明固定一帧错配、双重取反或某一 Y 设置是统一根因 |
| 预览与 FPS | 已有单选全分辨率 GPU 路线、按需采集和分类帧率统计；关闭退休后的静默及三游戏可用性仍需实机检查 |
| F6B2 | 用户允许必要时从 F5 重写；当前仍为 F6，**没有建立并交付从 F5 整体回退的 F6B2** |

已撤回两类归因：旧局其它模块不能用来解释“仅加载 OptiScaler”的本局；此前夹具误将输入描述符当输出描述符，制造了 36 项“旧色”失败，已修正并撤回冗余产品改动。**不能再宣称修复旧色读取、因此省去一次生产全屏复制，或已据此证明游戏残影根因。**

## 7. 性能调查：已知成本与仍未知的根因

权威明细见 [F6-PERFORMANCE-REVIEW.md](F6-PERFORMANCE-REVIEW.md)。以下是固定旧局的数据，不能当最新候选性能。

| 证据 | 结果与限制 |
|---|---|
| PID153992，报告帧33333 | Reflex 报告 166.103 ms；同报告端点拆为 GPU 开始前 62.987、GPU 跨度 58.481、GPU 结束到报告尾端 44.635 ms。不是完整点击到显示延迟，也不是纯 NR 成本 |
| PID164004，317 对同 dispatch/epoch/queue/list | NR total 中位 39.630 ms、model 中位 31.759 ms、逐对模型外差值中位 5.288 ms。稀疏采样且设置变化，不能把三项中位数相加或当整局平均 |
| PID164004 尾段共享 reader 等待 | 83.962／98.681／22.469 ms，目标23032／23033／23034，完成值均差1；是实际 copy reader CPU 等待，父复制跨度已包含它 |
| 同局另一个等待边界 | 隐藏 DX11 Present 为 101.810／92.761／173.323 ms；不能与包含区间或不同帧峰值累加 |
| 单共享颜色槽 | 普通 interop 虽有至少3个 allocator，但本局 `bufferCount=1`，34条输出 copy-wait 都在 slot0。只轮转 allocator 不能解决共享纹理 reader 未退休 |
| 资源与日志 | 已抽样 registry 未见持续堆积，不是全局无泄漏证明；日志74,581,959 B／717,054行，量大但未测得日志阻塞时长 |
| SDK 及显示计数 | 实际 GetState 是查询间累计值，不能用请求倍率＋1代替；LocalPresent 突发、菜单回调和120 FPS录像编码均不证明真实显示率 |

首个长等待发生在失焦记录之前，不能把全部问题归给之后 FG 关闭。SDK flush、队列入口前成本、共享 reader、隐藏 Present 和报告尾段仍须在**同一 source／queue 时间线**关联。DD53514B 修计时浪费和 Look 冲突，但 **160 ms 的唯一根因与实际改善尚未闭环**；不能删除真实完成等待、猜测重排 SDK 输出或降低用户画质宣称提速。

## 8. 历史候选、部署、加载和回退身份（当前以第 0 节为准）

| 对象 | 精确信息 |
|---|---|
| 历史私有候选 DLL | `D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/private-fg-test/out/OptiScaler.dll`；`PrivateTestOnly=true`、`Publishable=false` |
| 候选 SHA256 | `92D1BACEE1A07CE0C3064C27F16AEE648A5334A8C1189F789AB92E688E38DD9C`，已构建、未部署 |
| 候选构建 | Release x64 exit 0，33,902,592 B；53 个既有 NGX 导出、版本资源及实际链接已核验 |
| 候选文件时间 | UTC `2026-11-11T23:36:58.989565Z`，北京时间 2026-11-12 07:36:58 |
| 普通构建 | `build/out/OptiScaler.dll`；SHA256 `8C9418B66DBBB1C61358A09AE3CA1107479FAD2FEEC3D93992718AAB40DFEC1F`，33,896,960 B；无 ASI／专用摘要／旧实现对象；未部署 |
| 已安装 DLL | `D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/OptiScaler/official/F6/OptiScaler.dll` |
| 已安装 SHA256 | `8FCB8632011D46FC4FC87075516E7441F966F676A6A7CEFFD8A741AB5F6ACFA6` |
| 安装回执 | 2026-11-12 06:13:11 部署、06:14:02 部署侧核验（UTC+08）；4 路径同一原 File ID，7 份配置与重试前快照一致，主会话独立核验通过 |
| 已有旧局 | AE53A7CC 部署后的 PID175744 已分析；384 份唯一报告、65 份 NR 分段，不证明 8FCB8632 已加载 |
| loaded-memory SHA | **未知**；日志版本＋磁盘部署只提供关联证据 |
| 上一安装回退 | `current-deployment.json` 的 `Rollback`；SHA256 `65DE30C47EFC9781D3A5F393E5979155249B1E08710F273F98C01F0F94A774F2`，33,969,152 B |

当前两种构建基于 `9ab9686` 加工作树改动；`build/queue-latency-source.json` 的826项指纹在构建前后匹配，范围为既有显式输入及本轮共享策略头，不包含全部外部传递依赖或生成版本头。8FCB8632、604B2482和65DE30C4均另存 `build/rollback/`；旧external-fg回执保留部署阶段身份。

首次占用仅暂存，用户确认退出后重试成功。七配置以 `build/external-fg-retry-configs-20261111T221309759.json` 为基线；此前原神 profile／cache 配置变化已保留，没有恢复旧快照。正式目录 `.next` 与已安装字节相同，作为先前暂存保留，已不属待部署。

`current-deployment.json` 的 `Artifact` 是部署发生时的源路径；同一路径可被后续候选覆盖，不能仅跟随该路径认定当时部署字节，必须核对回执 SHA 与安装文件。

## 9. 构建、shader、测试和已验证范围

在产品写树执行，需要 PowerShell 7、MSVC v143；本机 MSBuild 为 `D:/VS2022BuildTools/MSBuild/Current/Bin/amd64/MSBuild.exe`。

```powershell
Set-Location D:/CODE/DLSS5_NEXT-workers/f6-rewrite
pwsh -NoProfile -File ./build.ps1
# 明确需要清缓存时才加 -Clean；需要时用 -Jobs N
```

输出 `build/out/OptiScaler.dll`；UTF-8 日志 `build/msbuild.log`。普通构建使用现有嵌入头，**不需要重生成 shader**。只有修改 HLSL 时才按既有 `tools/shaders/README.md` 和 `OptiScaler/shaders/dlssnr/precompile/build_detail_reuse.ps1` 等配套 recipe 同步 DXIL、SPIR-V、嵌入头与测试；不要只改 HLSL 却部署旧字节码。

该阶段单构建已完成；私有参数与构建分支已移除。当前候选和验证见第 0 节，以下双候选检查保留历史。

历史私有模块校验、worker 初始化和有界等待已退出当前产品接入，仅保留旧证据，不再执行该方案。

本轮92D1BACE／8C9418B6通过1380项抽取真实wrapper的CPU检查、1065项源调度检查及6套定向回归；两种旧setter负控分别检出SDK限深越权和native/provider错路由，options静态连接95项。具体计数与范围见 `build/queue-latency-tests.json`，gpt-6.1-sol/high独立复核无确定代码blocker。未全量重跑shared、未运行游戏，不能证明排队改善。

8FCB8632阶段通过 31 个独立进程模块场景（含 26 种无效 proof）、真实 Windows TLS／main／worker 共 5 检查，以及 DlssgOptionsPolicy、FgHandoffWarp、DlssgPacingLifetime、ReflexQueueTiming、NrPresentationSource、NrPresentationOutputWarp、InteropSwapchainPolicy、NrReconfiguration 共 8 套核心回归。模块正向场景使用受控摘要，真实 IO／CNG 保留，loader／export／memory proof 被 mock；代理未执行用户 ASI、未进游戏、未全量重跑 shared 回归。独立复核无剩余确定 blocker，不能据此宣称实际 6× 输出或画面／性能通过。

65DE30C4 阶段：15 套核心定向回归，3763 项像素、526 项表面、796 项 timer WARP 检查，18 个历史 runtime 场景，两个物理 GPU 生产 DXIL 场景各 329 项，解析器 13 项通过。运动负控同 3763 检查出现 48 项预期失败，原 birth-reference 缺陷负控亦检出；整套 shared 回归未全量重跑。下方表格和命令保留为 DD53514B 等历史验证范围：

```powershell
pwsh -NoProfile -File ./tools/tests/Run-CommonCoreTests.ps1 `
  -SuiteName NrGpuTimeWarp,LookControls,NrColourTransaction,NrLayerLookWarp,NrPresentationSource,NrPresentationOutputWarp,NrDetailHistoryRuntime,FgHandoffWarp,FgColourJoin,DlssgPacingLifetime,ReflexQueueTiming,DlssgOptionsPolicy,NrWatchedLists,NrReconfiguration
```

| 历史保存结果 | 范围 |
|---|---|
| Look 控件80检查 | 实际修改／查看最终效果的预览状态 |
| 生产 Look HLSL/WARP392检查 | 正确输入／输出描述符、最终合成；不执行 NGX |
| GPU timer WARP668检查 | 真实 registry/fence、延迟完成、Reset、重放、Signal失败、在途析构 |
| 持续历史 runtime 18场景 | 真实宿主生命周期、拒绝与重建 |
| FG handoff 15场景／564检查 | 旧 queue、延迟 guides、缺 writer wait 负控均可检出 |
| 呈现输出 WARP1596检查 | 当前颜色输入、发布与状态恢复 |
| shared、pacing、Reflex、options、热重建 | 统一 runner 对应套件通过，整体 exit 0 |
| 错误颜色域负控 | 预期 exit 1、148检查中24项像素失败；这是成功检出错误，不是正向回归失败 |

81DBE9A5 的上一批历史 shader另有3281检查、两组 NVIDIA `10DE:28E0` 各40帧／329检查等回执，详见原记录；不要合并成 DD53514B 本次新跑计数。所有这些均不能证明 NVIDIA NGX 推理、游戏画面、真实显示率或延迟已通过。

专用部署聊天已部署 8FCB8632；主会话核对四路径 DLL／ASI、原 File ID／硬链接、重试前七配置、825 项源码指纹及 65DE30C4 实际回退字节。NR 持续效果、草地 FG 对照、SR 应用与提速仍待游戏验证。

## 10. 证据怎么找、怎么读

产品树 `build/` 中的当前指针：

| 文件 | 用途 |
|---|---|
| current-build.json／current-artifact.json | 当前通用 ASI 候选，身份与部署状态见第 0 节；5265915D 属历史构建 |
| queue-latency-{source,tests,review,builds}.json | 旧排队阶段 826 项及双候选证据，不覆盖后续 ZZZ／星铁／FG 全部改动 |
| `current-tests.json` | 与候选关联的验证范围及撤回项 |
| `current-deployment.json`／`external-fg-deployment.json` | 8FCB8632 正式部署、四处 DLL／ASI、七配置与实际 65DE30C4 回退字节 |
| `external-fg-source.json`／`external-fg-{tests,review}.json` | 8FCB8632阶段825项输入指纹、定向验证与独立复核；不代表本轮源码 |
| `external-fg-{private,standard}-artifact.json`／`external-fg-*-build.log` | 两种构建、实际重链、全部 NGX 导出及发布隔离检查 |
| `external-fg-main-verification.json` | 主会话部署后独立复核：四路径、硬链接、重试配置基线、回退和源码指纹 |
| `external-fg-deployment-retry-preflight.json`／`external-fg-retry-configs-20261111T221309759.json` | 本次成功重试前的 DLL 身份及七配置快照；不以旧快照覆盖用户新设置 |
| `nr-followup-source.json`／`nr-followup-review.json` | 65DE30C4 阶段 34 项源码指纹及独立复核，NR 整体消失仍未确诊 |
| `nr-followup-*.log`／`shaders/detail-surface/result.json` | 65DE30C4 阶段构建、导出、定向回归、分阶段负控及生产 shader 身份 |
| `latency-followup-source.json` | 构建前后核对的21项关键源码哈希，声明不是完整干净提交证明 |
| `latency-followup-{build,regression,exports}.log` | 构建、回归与真实导出 |
| `latency-followup-previous-*.json` | 上一63DD候选等旧回执，保留原身份 |
| `history-tuning-source.json` 等 | 81DB及此前历史参数修订的来源范围 |
| `handoff-git-inventory.json` | 本次整理前逐路径哈希及凭据模式扫描；不是构建证明 |
| `rollback/` | 原位部署前的原字节备份，不保证每件都是良好候选 |

PID164004 完整原日志当时位于安装根 `OptiScaler/official/F6/OptiScaler.log`，**74,581,959 B／717,054逻辑行**；活动别名会被新局覆盖。先核对 PID、起止时间和内容，优先用启动器 `log/sessions/<session>/session.txt` 绑定的固定快照；16 MiB旋转尾段不能当完整会话。若原件已替换，明确证据缺失，不拿新局或摘要填补。

核对旧完整日志的定位行：714831／714873／714913 为 copy reader wait，714838／714878／714917 为 `fakeIndex=0/bufferCount=1`，714980／715068／715276 为隐藏 Present。行号只适用于该原文。帧18665的297.169 ms被重复上报，不是两个新帧；另一个帧18687为192.338 ms，不能混记。

```powershell
# 用固定日志、真实PID和日志内构建版本运行；以下占位符必须替换
pwsh -NoProfile -File ./tools/runtime/Get-F6RunEvidence.ps1 `
  -Log '<固定日志绝对路径>' -ExpectedPid <PID> -ExpectedCommit '<日志内commit>' `
  -Output ./build/run-evidence.json

# 用户进入游戏后，固定参数预热5秒、采集30秒
pwsh -NoProfile -File ./tools/runtime/Collect-F6DisplayTiming.ps1 `
  -TargetPid <PID> -PresentMonPath '<PresentMon.exe绝对路径>' `
  -CandidateDllPath '<对应磁盘DLL绝对路径>' -WarmupSeconds 5 -DurationSeconds 30
```

日志解析器拒绝PID／版本不符和读取中变化；日志计数可能限频，不是完整调用数。显示采集若没有真实 display change事件，应报告“实际显示率未知”，不能用Present入口或SDK累计替代。一次性同源双帧导出与八方向离线比较见 [诊断操作](F6-GUIDE-DIAGNOSTICS.md)，不自动写方向配置。

用户提供的录像原件在 `D:/DATA/video/`，包含 `2026-11-10 13-41-34.mp4`、11月11日的 `04-05-26`、`04-21-14`、`04-58-00.mp4`。编码100/120 FPS不能代替扫描更新率；帧内容重复率只能作为像素线索。

## 11. 部署与验收顺序

当前已部署身份、隔离包、回执与回退路径以第 0 节为准；历史部署聊天 01a1cbf3-6888-7611-a4e9-fbece85fcf60 的 8FCB8632 记录只说明当时部署。后续源码修改须另行构建、核验和部署，不能据此更新已部署身份。

部署只按目标 DLL 的实际文件占用处理，不查询或终止游戏。原位流写保留文件对象和硬链接，备份旧字节；核验对应 alias、配置与回执。隔离包沿第 0 节的 BuildId 和独立回执操作，不套用旧共享正式部署命令。回退使用已核字节，不能通过 rename/replace 打断硬链接；备份不自动代表已知良好。

若独占打开目标DLL遇到实际共享／锁定／映射占用，脚本把已核验候选写在正式DLL旁边的 `OptiScaler.dll.next`，返回 `STAGED_NEXT_FILE_IN_USE` 和 `PendingArtifact`；正式DLL及其硬链接不动。已有 `.next` 仅在新文件完整写入并核验后更新；权限或磁盘等其它错误仍报错。此结果只记待替换，不能更新 `current-deployment.json` 为新候选已部署。占用解除后，再以候选或 `.next` 作 `-Artifact` 执行同一原位流程并核验；不通过重命名覆盖正式DLL。脚本不自动替换、不启动后台轮询。

后续建议按证据推进：

1. 用户手动启动后，将加载版本与第 0 节部署身份对应；按新反馈核对 source hook、SDK 调用和显示输出。菜单暂记初步通过，周期卡顿未知；不重复要求关闭 FG 对照。
2. 原神依次 **SR → SR＋NR → SR＋FG → SR＋NR＋FG**，每组预热5秒采集30秒；区分细节保留关闭、持续保留、最终稳定，记录实际模型尺寸、层数、入口及源/SDK/显示率。
3. 重点验旋转镜头发白、1秒栅栏／人物跟随、非零历史贡献、遮挡／显露、切场景、热调节不用切窗和卡死恢复；无HUD时单列UI未保护。
4. 在同一源/queue时间线上拆分共享reader、hidden Present、pacing、模型外7段和报告尾部；先测SDK flush原因，再决定是否改共享颜色生命周期。不能只轮转allocator或删真实wait。
5. 若FG独立仍有世界／人物残影，导出同一对源帧及实际FG tag纹理，验证rect、scale、jitter、方向和颜色代次；证据不足保留未知。
6. 原神、星铁、ZZZ 分别记录验收，当前星铁／ZZZ 接入按第 0 节继续；跨游戏、跨候选和旧验收不能互相代替。

通过门槛包括：当前guides确实使用、有效历史有非零且正确跟随的贡献、无旧帧闪回／跨表面分身、调参后可恢复、关闭预览退休后静默、固定画质下真实显示节奏与延迟改善。120Hz目标只有真实显示事件达到才记通过，缺测量记未知，未达记性能未通过。

## 12. 新会话续接提示

> 先读第 0 节和 CURRENT-STATE 顶部，按当前 `selection-cache-source-bound-deployment.json` 核对产品，不沿用下文历史 DLL 身份。`b0eb017` / `A9DDE228` 已原位部署，NR 反馈与 ReShade 缓存专项通过，游戏加载、画面和性能仍未验收。本会话 CLI / Rocket 界面测试已获新授权，但控制工具连接失败且无 Rocket CLI；保留用户配置，继续补颜色事实与运行证据。桥 `a03e99d` 已推送、未部署，不复用旧会话或过期子智能体。
