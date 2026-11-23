# 崩铁 TAA 全尺寸输出与 NGX 实例连续性（2026-11-17）

## 交付

2026-11-16 21:51:35 UTC（本机 2026-11-17 05:51 +08）已通过既有 Deploy-F6.ps1 原位部署 local/F6-ASI，状态 DEPLOYED_IN_PLACE。

- DLL：D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/OptiScaler/local/F6-ASI/OptiScaler.dll
- SHA256：580DC4D98D0F424504618C6AB4DD46B3C5856FD88044964E7958A6C8F22B184B；33,222,144 B；DLL mtime UTC 2026-11-16T21:32:24.1474993Z。
- 原 FileId 与四条硬链接保持；即时记录的16项保护内容SHA均保持，无 .next。用户配置、profiles、ASI、数据库和启动器选择未改；未查询游戏进程，未控制或启停游戏。
- 在已部署59B3AF6F基线上只加入本轮10个TAA路径（新增3个），保留独立 BeforeSR 与 FSR 集成。1904项源码、37静态库及构建command/read/write tlog已冻结并核对零漂移；共享root的其他WIP未打入DLL。

**代码、构建、宿主验证与磁盘部署已完成。崩铁游戏内0.6清晰度、技能恢复、NR颜色及绝区零TAA/挂起仍待用户自然新局验收；没有本版游戏加载内存SHA或性能结果。**

## 本轮实际失败证据

证据根为 build/starrail-continuity-20261117/。intake/OptiScaler-current.log 属于崩铁PID75672，SHA256为54A755D8BBDED8B1E0631FBFF12124BBE09333AAE0CCCD6C9ED03BDD1BF738BC。fullsize observed与consumer delivered均为0；没有1536×960输入重建至2560×1600的证据。同尺寸DLAA及后来原生较大输入不能计作0.6超分成功。本局53次Create、52次provider Release、全局NGX Shutdown为0，问题包含feature反复重建，不能说SDK全局在反复Shutdown。

精确捕获的后续PS6CA04A04AFEE2570/2972与VSF1CE86BC0BE8E994剥离了RDEF；D3DReflect的BoundResources为0。真实PS仍声明CB0[435]、t0–t4、s0/s1，VS声明CB0[16]。旧Describe只读资源反射，回放清空状态后漏存CB、Bloom/噪声/LUT；矩阵VS可得到零clip位置，缺失LUT采样无法还原原RGB。定位到该确定缺口，但没有获得真实游戏完整后续链的成功证明。

## 实现

1. 新TaaShaderBindings.h以实际DXBC disassembly资源声明建立常量、Texture2D和sampler清单；存在反射时追加一致性校验。未知、越界、重复、raw/structured/UAV及动态链接被拒绝。PS仍仅三个精确hash和字节数；没有扩大成任意后处理。当前VS常量范围、known字节、VB/IB、保序float运算和完整覆盖认证保留。firstInstance非零因无法由非实例回放保真而拒绝。
2. Session生命周期与当前candidate/交付事务分离。候选暂空或兼容shader adapter变化保留NGX实例；真正owner、配置revision、create flags、layout/format不兼容时按原GPU尾正常退休。lastEvaluatedSource与lastDeliveredSource分开；缺当前有效颜色/深度/运动/jitter时不伪造Evaluate，恢复以当前源帧间断reset历史。
3. 学到真实consumer输出尺寸后，在合法当前TAA输入处先Evaluate到该fullsize，再独立认证本帧完整consumer链并交付。Pending.evaluated避免重复推理。消费者失败只撤销当前交付，不丢掉已认证尺寸或降回低尺寸实例；resize先保存新真实extent再退休旧layout。首次观察与持续调度均不再要求全局screen尺寸相等，因为NR/interop swapchain也会写该全局值。
4. 三个槽、真实provider尾、pass EVENT及geometry EVENT保留。pass recording直到原consumer Draw返回后才封尾；CPU返回不能替代GPU退休。没有新增对象缓存或改动用户ASI。

失败Present的RevokeOwner仍会清已学尺寸，因此本次并不保证任何Present失败或真正布局变化都不重建。此次触及DX11输入路径；Vulkan原生/Vulkan-w-DX12及公共接口保持原构建范围，未声称新增其TAA支持。

## 最终验证

候选均为同一冻结580DC4D9 DLL，实际vendor SR库SHA256为3975567B8943C53ACCE397F2B72380092F84F162D00B0D2C7D08A1025C563983。

| 验证 | 最终结果 |
|---|---|
| Release x64 | exit0，34秒；既有conversion、C4744与LNK4098警告保留 |
| 真实F1CE矩阵/声明、CB范围、known-byte、索引、float负控 | /O2 /GL /fp:fast /W4 /WX，154检查通过 |
| 6项定向公共suite | TaaSourceOutput 66、TaaAutomaticWarp 584、TaaProjectionJitter 49、TaaShaderAnalysis 54、TaaConsumerWarp 293、TaaPassWarp 9725，共10771检查通过；SkipSharedRegression，未宣称全仓回归 |
| DX11-w-DX12实际DLL | low continuity、fullsize continuity、真实PS6CA/VSF1CE五纹理和变化CB的18帧像素oracle，3/3 |
| 原生DX11实际DLL | 相同真实矩阵oracle、low continuity、skip无输出/原画保留负控，3/3 |
| source NR实际DLL | 长间断回源、正常与反UV方向，各含当前fullsize像素检查，3/3；长间断前后各18帧，frame49同一SR handle恢复并reset，随后新NR model recording result=1 |
| 已部署BeforeSR保留验证 | R11G11B10/FP16/FP32，TAA→ReShade→vendor DLSS source-values各3阶段12次逐像素验证，3/3 |

low continuity为1次Create、58次Evaluate、0次provider Release，reset源帧3/33/46；fullsize为2次Create、57次Evaluate、1次Release，仅256→427真实布局变化重建，reset3/5/33/46，最终handle稳定。consumer拒绝与TAA/jitter间断不会额外重建实例；只有当前有效源输入才Evaluate。

测试过程保留：v8/v9早期receipt中Pass=false不能当全绿。本次查明内部EvaluateDx11Input绕过导出wrapper唯一的数字status日志，生产仍核对request/handle/context/output及current_output_ordered。最终脚本改用对应copied_back/physical_returned、实际Evaluate记录和原像素断言，保留Create/Release/reset精确计数及NR written/same_recording/feedback条件；skip用真实copied_back=false及无交付负控。正式重跑host-integrated-v9b（3）、host-integrated-v9b-native（3）、host-integrated-v9b-nr（3）及host-integrated-v9-filter（3），全部exit0、Pass=true。

## 交接证据与后续

- source-final/manifest.json：SHA256 4589910CCA4139B5C286E7392F8A32837624E1BE0F9CF91EA75E743D99E77D62；files/含1904项与37静态库保存点。
- rebase-before/receipt.json与closure.json：从已装59B3精确三方合入，冲突由主会话解决；source-before/、source-declaration-before/、source-harness-before/保留实施前内容。
- build-receipt.json、build-integrated-v9.log、build-inputs/verification.json绑定编译与源身份；verification.json绑定最终12项实际DLL结果及定向检查。host-integrated-v9b*/receipt.json含各宿主PID及DLL/runtime身份。
- delivery/deployment-verified.json含即时前后FileId、四链接和16保护SHA；GameLoadVerified/GameVisualVerified/GamePerformanceVerified均为false。
- 本会话新建只读Sol high复核确认资源声明、几何、continuity与退休闭环，未发现确定新增blocker。没有调用历史子智能体。

用户下一次手动新局以当局PID/session/加载身份核实际1536×960→2560×1600、consumer observed/delivered及技能返回后的稳定handle/reset；若仍拒绝，继续读取本帧完整consumer程序与资源证据，不能以宿主成功宣布游戏已修复。绝区零未新增本局游戏证据，原TAA和大世界未响应事项保持未关闭。
