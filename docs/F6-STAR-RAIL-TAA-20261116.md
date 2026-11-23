# 崩铁 TAA / TAAU 输入研究

## 崩铁 TAA 全尺寸回放与 NGX 连续性修订已部署（2026-11-17 05:51 +08）

当前 F6 **580DC4D9…／33,222,144 B** 已原位部署既有 local/F6-ASI；原FileId／四条硬链接／16项即时保护SHA保持，无.next。在已装59B3基线上只合入本轮10项TAA修改，保留BeforeSR/FSR并行成果；冻结1904项源与37静态库，编译输入零漂移。

崩铁PID75672仍没有fullsize交付。实际PS6CA/VSF1CE剥离RDEF导致旧回放漏存CB与LUT，现从DXBC声明冻结资源并保留精确程序、当前常量、几何及EVENT认证。候选暂缺不再销毁NGX实例；有效当前输入恢复时reset，已学真实consumer尺寸独立于全局screen，消费者失败不降回低尺寸重建。

最终同一DLL **12/12实际宿主**、矩阵/声明负控**154项**及**10771项定向公共检查**通过，Release exit0。low continuity为1 Create/58 Evaluate/0 Release；fullsize仅真实256→427尺寸变化重建一次，之后同handle；NR长间断前后各18帧当前fullsize输出与恢复recording通过。完整共享回归显式跳过，既有编译警告保留。

**崩铁0.6游戏清晰度、技能期间及恢复画面、NR颜色和绝区零TAA/挂起仍待实机验收。** 本版没有新的游戏加载/内存SHA或性能证据；缺当前合法输入时保留实例但不使用旧帧Evaluate。详见[连续性与全尺寸报告](F6-STAR-RAIL-CONTINUITY-20261117.md)。下方为历史阶段。

## 历史：当前接续（2026-11-16 21:37 +08）

3D728BC2…已原位部署。崩铁NR回源退休及SR Apply过渡参数所有权已修，独立产品实际DLL和定向测试通过；菜单Apply、真实新局画面尚未验收。**0.6目前仍是1536×960同尺寸DLAA后由游戏放大，全尺寸SR尚未实现。绝区零PID39836仍无可执行recipe，TAA替换未完成。**

真实B12的采样已改为完整输出签名、typed-view和同owner的producer/resolve关联；两DX11后端1 seed+7 joined通过仅证明诊断链。实际运动/jitter和深度复制契约仍待新局材料闭合。完整身份、源码保存点与验收边界见[本轮报告](F6-NR-SR-APPLY-ZZZ-JOINED-20261116.md)。以下为各历史阶段的记录。

## 当前：PID54276 实际光栅 jitter 已闭合并接入（2026-11-16）

用户新局固定于 `build/taa-starrail-run-54276-20261116/`，日志SHA256 `F25308F1BBFBD4CB42E255272D1D389BFCA0DDBDA048407AB61A78F411FC6728`。本局117 candidate／117 analysis／0 ready／0 selection／0 evaluate，加载内存SHA未知；该局不是修复后SR成功证据。

独立数学审阅已取得30份已知motion常量、21份同帧直接场景VP与3份model组合比较。实际场景VS把矩阵结果直接写入SV_Position；场景与居中的motion投影共享相机轴和尺度，逆投影偏移与实际光栅位移相差不超过0.000103像素。详细逐样本计算和反汇编位置在 `jitter-semantics/REPORT.md`、`report.json`、`analyze.py`。没有把矩阵相等、射线近似全屏角点或未知常量解释为零jitter。

已新增独立每帧来源：完整实际PS137B…／VSF9C…字节身份确定版本化布局，冻结当前CB镜像及写入代次，在原Draw／DrawIndexed返回后发布，按同owner／frame／epoch／context／thread／revision和motion／depth资源及typed view消费。AutoResolve／Probe／Begin使用同一typed来源；35秒诊断结束后继续工作。未知、过期、错资源、多生产者拒绝，不赋予GPU退休权限。

固定DLL `4E48CC0D…`／33,009,152 B已原位部署local/F6-ASI，FileId／4硬链接／12项新基线保护SHA保持、无.next。实际DLL25／25＋23／23及91帧长时正例通过，旧3BE7负控18原帧／0 SR；修复保留并行原神释放改动。**本版星铁新局、动态相机画面、NR／FG和性能仍未验收。** 交付见[投影适配报告](F6-TAA-PROJECTION-20261116.md)，下方“当前”仅指各历史阶段。

## 历史：PID42720 新局与定时采集修复（2026-11-16）

新局固定于 `build/taa-starrail-run-42720-20261116/`，日志 SHA256 `4B807DEB086BEB6EF4B3891C85D709FDB0D2CEA6EE8D14A36D64D066E43CD9E6`，117 candidate／117 analysis／0 ready／0 selection／0 evaluate。motion producer 的 rt0 与真实 TAA t3 已关联到相同 resource2／typed view34／mip0／slice0；这是绑定证据，仍不证明像素内容、最后写者或GPU完成。

唯一完整场景 `VS87DF25575D4B9EB5` 的clip矩阵与model×motion(frame4..33)数值残差最大约8.90e-7，但全部8份raster仍为owner_frame0/epoch3，watch source_frame2不能代替真实draw帧。31份motion已知样本的两矩阵相等也不能推出jitter=0，仍缺同帧同相机和独立无jitter基准。

已修公共帧号依赖SR及启动期耗尽配额：独立Present时钟、0/5/15/30秒四段×8连续源帧、35秒截止、CPU write_serial、unknown掩码、完整session reset、淘汰pair去重ledger及下一checkpoint的shader队列拒绝重试。最终DLL `3BE7F606…`／32,997,888B已原位部署local/F6-ASI，FileId／4硬链接保持、无.next；12保护SHA与上一固定回执相同。真实DLL 19/19+18/18及四段宿主6/8/8/8通过，不能当作星铁替换验收。详细数学、失败留痕、部署边界见 [本轮固定报告](../build/taa-starrail-run-42720-20261116/REPORT.zh-CN.md)。

## 历史：场景光栅采集首次部署（2026-11-16）

本次再次核对的日志仍是PID311924：mtime UTC `2026-11-16T01:47:09.6939607Z`，SHA256仍为 `0EB10A8EAEEBE59B90DA81717CD03C26AE50D1486AC6C385C334AD1226ADC60E`。没有部署后的新局或temporal／raster材料，所以下方真实shader结论保持，光栅jitter仍UNKNOWN。

已发现并修正采集覆盖缺口：前版只导出resolve绑定的fullscreen VS，普通场景draw被TAA候选的顶点数／单实例过滤排除。新版独立DrawObservation consumer跟踪实际temporal绑定关联的color／motion／唯一原生depth资源，保存命中输出的场景PS／VS、已观察CPU写入的常量及known掩码、typed view／mip／array、draw参数和owner frame／epoch。原draw返回后才提交，GIMI消费／放弃／revision变化丢弃；没有新建draw detour或进入TAA Registry锁。

记录目录为 `taa-shaders/<PID>/raster/`，resolve伴随采集仍在 `temporal/`。每条target保留其TAA观察source_frame／资源角色／view；只证明资源对象关系，不证明相同子资源、像素真正写入、最后写者或GPU完成。连续CPU常量还须结合实际场景VS数学使用证明jitter，不能仅凭逐帧变化认定。成功样本、尝试、字节和源帧窗口有界；RG提示不再挤满全部伴随槽位，失败入队不扣成功配额。

最终DLL `62CB0C23…` 已原位部署local/F6-ASI，4硬链接／FileId／12保护SHA保持。固定最终字节实际DLL19／19＋18／18；新增indexed instanced场景例校验精确VS及连续owner frame／当前CB stamp，缺jitter保持18帧原TAA／history且0 SR。旧DLL负控按预期没有场景证据；WARP89／shader46／transaction314与定向hook＋共享尾部通过。这些是采集与回归证据，**不是星铁自动替换、NR／FG或性能验收**。交付在 `build/taa-raster-evidence-20261116/receipt.json`；后续读取用户手动新局，不猜零或矩阵布局。

## 真实新局证据（2026-11-16，PID311924）

本局已取得107份真实DXBC及反汇编。固定证据在 `build/taa-starrail-failure-20261116/run-311924/`；日志SHA256 `0EB10A8EAEEBE59B90DA81717CD03C26AE50D1486AC6C385C334AD1226ADC60E`。本局开启Replace，但107项analysis全为ready=false，selection/evaluate均0；用户“没有DLSS”的反馈成立。

`PS-0835130E06208EA4`／4384B已证明时序颜色混合：t1当前色，t2历史色，t3的RG作为UV运动且historyUV=currentUV-motion，t0邻域选最大深度后决定motion采样点；t4/t5参与历史拒绝。原始转储SHA256见本轮证据清单。当前t1和t2均2560×1600，不能从本局把它宣称为TAAU。

确定的分析器缺口有两处：原分支合流将不同表达式直接清零，丢失history参与输出的依赖；所有时序契约又强制要求resolve内显式出现jitter常量。现已保留Select分支依赖，并区分“识别重投影”与“获得可替换的完整输入”；缺少jitter仍拒绝替换。真实目标DXBC回归确认color=1/history=2/motion=3、UV比例(-1,-1)、`jitterInResolve=false`。

另一份 `PS-137B32A04AB724F0` 使用cb0[14..17]和[18..21]投影同一重建位置，写出两结果之差×(0.5,-0.5)到o0.xy。但当前只证明它的数学用途，未证明该RTV与目标t3同一资源，也未证明矩阵current/previous次序或jitter约定。不要把cb0[36]的UV仿射量猜成jitter或直接填零。

新版自动诊断会对时序契约及RG输出提示保存最多8个候选、每候选32个源帧的伴随证据：精确绑定VS字节码、声明范围内的PS/CS/VS常量、CB1字节偏移、已知字节掩码，以及SRV/RTV/UAV资源编号。只复制已观察的CPU写入；未知字节必须结合掩码读取。常量镜像与帧导出均不提供替换授权、GPU完成证明或额外GPU读回。伴随证据总量8MiB，后台待写16MiB；资源编号仅在本进程内用于关联，不缓存资源引用。下一步用同一新局的resource编号和连续常量闭合motion生产者与光栅jitter。

独立只读审阅实例 `01a1e210-19fd-71c0-8f18-bc7b0f19d1b9` 已关闭。额外发现PS2674788F6E12408A的二维时序混合、CSD668AF85AA264580的alpha时序累积、PS751AFB643DB98A8A的反射重投影，以及两个三维体积运动／历史链；这些不能合并当作主颜色TAA或给主入口授权。没有取得可确证的屏幕jitter常量。

以下保留取得真实DXBC之前的只读研究，不覆盖本节。

## 历史研究

2026-11-16。用户要求新增只读 `gpt-6.1-sol high` 子任务；已完成并关闭。研究实例 `01a1e0df-8ef2-7921-b2b3-b76dd9754dbb`。本项不修改游戏、配置、注入器或 F6 捕获路由，不把其他游戏的绑定当作崩铁事实。

## 当前判断

值得继续研究 TAA pass 作为公共输入来源；**尚不能确认崩铁的 TAA 是 TAAU，也没有证明目前可直接支持 FG / SR / NR 历史**。当前没有崩铁专属 shader dump、常量布局、同帧有效输入/输出区域或实际 depth / motion 绑定证据。暂不实现按猜测识别 pass 的产品 Hook。

“作为放大器”须区分两件事：如果游戏 temporal resolve 本身从较小有效采样网格重建到较大输出，才可研究原生 TAAU 输出后端；普通同分辨率 TAA 可以提供抗锯齿后的颜色或原生 guides，但不会因外部捕获自动获得放大能力。先 TAA、后空间缩放，以及较大分配中的较小有效 rect，都不能独自证明 TAAU。

## 已找到的逆向材料

- 本工作区 `build/taa-hook-research-20261114/REPORT.zh-CN.md`，SHA256 `0113867CBD36A8BEABD67C92DBE18F4CBCDFFD0B5A2DA049AB684C0BD36D2EDE`；本轮重新核过哈希。样本 Lecram SHA256 为 `F0A2610C5A1A10D0AB15BABE8C91274A7E600611CDC279A41E26E355ED609B7A`，样本身份来自该报告，本轮不重新执行样本。
- 报告的 DX11 通用逆向证明存在颜色、深度、运动、jitter、DLSS 执行及条件写回链。`pseudocode/003-dx11-capture.c:1518` 先重放原 pass，`:1608` 才运行 DLSS，`:1822` 决定回写。因此不能据此承诺省掉游戏 TAA 成本。
- 报告约第 128 行起是**绝区零历史版本**的具体槽位、非线性运动编码及两个输出；不移植这些槽位、hash 或编码到崩铁。
- 报告固定的 Luma 参考提交 `80936e7822f70625d86dcb762be537b2420ad209` 可借鉴识别、绑定验证及替换方法；它不是当前崩铁的运行证据。原有参考的来源及字节身份保留在该报告的 `references/sources.json`。

## 需要取得的崩铁证据

| 问题 | 必须验证的内容 | 目前状态 |
|---|---|---|
| 是 TAA 还是 TAAU | 同一 resolve 的当前输入、history、输出 view、viewport、有效 rect；重建算法或多帧采样关系 | 未知 |
| depth | 原始资源与 typed view、尺寸/rect、正反 Z、投影参数、天空/无效值 | 未知 |
| motion | 编码解码、单位、正负方向、Y 方向、jitter 是否已计入；静止相机、相机移动、角色独立运动分别核对 | 未知 |
| 帧与历史 | 当前色、上一色、jitter、reset、切镜头、菜单、分辨率变化；所有 history 输出与消费者 | 未知 |
| FG 输入 | 实际基帧颜色与 guides 同代，render/display 区域及 HUD/后处理关系；保留至真实消费完成 | 未知 |
| GPU 所有权 | 实际 device / context / command list / queue，读写顺序及所属 fence；成功 Reset 与资源退休 | 未知 |

仅深度加相机矩阵可重建相机运动，不能代替角色、衣物、形变物体的原生运动。TAA 前没有 HUD 的颜色，也不自动符合最终基帧的 HUDless 契约。

NR 模型单帧颜色处理与 NR 细节历史分别验收；前者能运行，不证明后者有可用的时序 guides。SR 成功也不能替代 FG 在稍后消费时对同帧资源内容和寿命的要求。

## 建议实现顺序

1. 获取用户手动游戏测试产生的当前版本 shader / pass / 绑定材料。先只读确认候选和上述契约，不全局拦截所有 Draw，不用轮转/指针等式认定内容同帧。
2. 将游戏语义放入小型来源适配器，统一发布颜色、guides、有效区域、帧身份与 GPU 寿命。接口接现有 `OptiScaler/inputs/FG/UpscalerFrameParameters.h`、`Upscaler_Inputs_Dx11wDx12.cpp`、`framegen/dlssg/DLSSG_Dx12_Inputs.cpp` 及 `shaders/dlssnr/SceneGuideContract.h`，来源与放大算法分开。
3. 先保留原 pass，只验证采集是否正确、是否重复复制，以及各消费者是否实际收到同帧输入。报告这时仍有原 TAA 成本。
4. 如证实 TAAU，可研究其原生重建结果作为一个输出来源；如仅普通 TAA，研究把其输入交给既有 DLSS / FSR / XeSS 等后端。替换原 pass 之前须闭合全部 history 写入、下游后处理与 reset。
5. 最后才按同场景、同分辨率、同功能状态及实际 GPU 队列时间判断性能价值。无收益或需要堆叠重复处理时停止该路线。

当前交付是研究结论和证据清单，不是崩铁新后端、TAAU 支持或实机可用声明。原神继续沿外部 FSR 桥进入 NGX，不恢复已移除的内部原神 FSR 捕获。
