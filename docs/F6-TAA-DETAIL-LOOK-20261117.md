# F6 崩铁 TAA 历史与 Look 输入交付（2026-11-17）

已于 2026-11-17 15:07:39 +08 原位部署既有 local/F6-ASI。DLL SHA256：`91E0D994209038D8AA7FB5E0B39F8295C887F0433EF744A343E266227CA6F5A7`，33,230,336 B。

## 用户需求与最终行为

- 全部 16 项全局／逐层 Look 参数：拖动范围保持常用范围，点击数值可输入低于下限或高于上限的有限数；提交、继承、INI 保存／重载及 GPU 上传不再按拖动范围截断。NaN／Inf 仍恢复中性值。序列化采用 float 可往返精度，较小小数不会被固定六位小数写成零。
- 模型各处理层“皮肤结构”范围统一为 -1～20，独立于预设 B 的旧上限；最终修改中的皮肤细节／光照与皮肤颜色同步支持 -1～20。其他模型参数保留原预设限制；用户实际配置未自动改写。
- 崩铁 TAA＋HDR 自动曝光的独立 NR 细节反馈改为最终 Resolve 后的固定 signed-log 场景域。保留普通模型 fresh 输出、深度／运动准入、相邻原始样本、同队列顺序、实际 fence／Reset 退休及预算。无有效历史继续 fresh NR；零差值精确保留当前像素及 alpha。
- TAA guide 规范化直接读取本帧原始 depth／MV，减少两次资源拷贝；投影认证的 near／far／FOV／aspect 复用公共相机参数接口，未知值不推测。所有后端编译闭合。
- 显式 Opti.Hudless 消费端支持 DX11／DX12，typed 参数及 void 回退、可选 Flip；DX12 必须明确 State，COMMON=0 有效。DX11／DX12 均保留到实际读取 recording 完成，Original mutation 与最终 colour receipt 仍为必要条件；NRWritten／Uncertain 拒绝。

## 故障与修复证据

用户原局 PID47964 固定日志位于 build/taa-detail-feedback-20261117/intake/StarRail-47964.log。23 次采样均 detailFeedbackRequested=true、active=false、historyUsable=false、reason=unknown-current-exposure-domain；nativePhaseVerified／orderedNativeQueue 均 true。真实colour 2560×1600，motion有效区域1536×960。没有更改用户的Linear HDR／GPU自动曝光配置。

初始候选把scene-history 15／16模式加入主曝光shader，在实际DLL宿主首次NR创建后的下一帧触发DEVICE_HUNG。保留新C++而仅换回已部署DXIL后96帧通过，因此定位范围为新主DXIL，尚不能认定具体驱动／编译根因。最终将scene-history提取到独立无group barrier的compute程序，复用现有completion-aware描述符／常量环和真实COM退休；最终DLL 96帧HDR宿主不再挂起。初始AEFF3554及F29E旧DXIL诊断产物均未部署。

主shader与新scene shader共用Params／颜色转换include，生成入口tools/shaders/regenerate-look-shaders.py同时输出DXIL／SPIR-V与独立scene DXIL；312 B参数及offset308检验保持。生成证据在 integrated/build/shaders/evidence/scene-independent-v1/。Vulkan现有模式与接口保留，scene-history新增路径仅用于现有DX12 source-output NR。

## 验证

最终同一DLL 33／33受控宿主：MI两factory路线20例（含绘制、partial禁止重放、TAA共存），early／late创建4例，两DX11后端普通TAA各3例，HDR＋越界Look及历史开／关3例。所有均为合成宿主，不是游戏会话。

最终HDR宿主output256×256、work224×224（WorkingScale0.86），GPU自动曝光source3；Look日志实际上传strength=-0.5、colour=3.5、skinDetail=-1、skinColour=20。历史开／关对照固定即时adaptation仅消除fixture计时变量，完整90帧相同当前输入序列，83帧RGB差异>1e-4，最大0.036865234，全部finite且alpha精确；另外默认自动适应HDR组合96帧通过。对照证明实际GPU输出有历史贡献，不证明游戏残影或性能已改善。

定向回归：Look UI／精确INI往返178项，真实生产HLSL738项零失败（包含负值、超范围、皮肤-1／10／20），TAA投影67／consumer296／pass9783项，22个独立历史运行时case，Deferred生命周期88项及GPU ownership回归，HUDless生产copy133项，colour join、GIMI语言92／adapter40项通过。更早的history policy138／history HLSL8433、FG handoff1314等记录保留在combined-tests.log；完整shared回归本轮明确跳过，不声称全套通过。Release exit0，既有C4744／LNK4098等警告保留。

## 来源、合并与部署

从已部署4E8D源码保存点构建，精确合入da9b028与744a191两批精简，再吸收已经部署ED86AD4D的25项MI增量；未整树采用共享WIP，未合入进行中的第五批精简。MI三方合并零冲突。仅本轮50路径合回共享根，38直接替换、9自动合并、1管线释放相邻删除冲突人工闭合、2已一致；原始源码保存在source-merge/before。后续只有宿主CSV逐行flush的测试修订，未改变产品DLL。

source-final/manifest.json冻结1927项源／构建／验证输入、37静态库及2生成元数据，最终核对零漂移。build/taa-detail-feedback-20261117/artifact-final/OptiScaler.dll为唯一最终产物；共享build/out和早期diagnostic均不是本次交付。

安装前ED86AD4D，安装后91E0D994，DEPLOYED_IN_PLACE；原FileId及4条硬链接保持，5项即时配置／状态SHA保持，无.next。未改启动器选择、数据库、profiles、ASI或游戏状态。实际游戏加载内存SHA未知，所有画质及性能验收均待用户手动新局。

## Neo HUDless协作边界

Neo联合夹具76项通过，直接编冻结的F6参数解析／复制／colour policy，真实硬件D3D11→同adapter D3D12共享纹理及双向fence；仍不是完整F6／SDK／Present联合。Neo显式HudlessV1 API已完成，桥候选另由Neo所有者管理，本会话没有部署桥。对方actual桥＋controlled provider测试各31项及三构型回归仅按其RESULT报告引用。

没有经过证明的真实游戏最终HUDless提供者。普通SR输出与旧final_scene_snapshot不能自动充当来源；最终颜色、曝光、尺寸及行向仍需同帧GPU捕获及独立画面确认。HUDless未作游戏验收，NR门保持。

Neo证据：D:/CODE/DLSS5_NEXT-workers/Neo-FSR-Bridge/build-neo-release/hudless-contract-20261117/RESULT.md；新API证据：build-neo-release/hudless-api-20261117-143119/RESULT.md。

## 手动复测

用户手动重开崩铁后，先比较细节保留开／关及移动、遮挡、背景变化；记录本局PID／实际加载身份，再读取本局scene history与拒绝原因。Look点击数值输入负数和超范围值，保存后重新载入核对；皮肤结构、细节及颜色应可调到-1～20。不要以宿主／构建／部署代替实机接受。
