# ReShade SR 前滤镜：真实 producer 编码认证（2026-11-16）

当前游戏内功能尚未验收。本轮在既有 Neo → F6 → 真 ReShade Core → NVIDIA SR 链路上补齐 producer transfer，继续保留 unknown 的拒绝规则。与 FSR 聊天 01a1e30e-afc4-7191-8a5d-1aa97b5fe5ae 联合；FSR 在隔离树实现桥端，F6 主会话负责消费者、联合验证与共享集成及原位部署。最新结果以文末交付回执为准。

## 已确认的缺口与算法

PID39776 与 PID44888 的真实 producer PS 相同：3600 B，SHA256 8FD4A4A2315A495B7855B3D81A113848BE19F1934D90547669ED770D70FCD15B；真实 VS 为488 B，SHA256 7B6EB16707FDC20ED35F95E0D3657FBA19B99BCCE50EB7D2F93C55F1D00A70A6。源 t0 是 R11G11B10_FLOAT，writer 写 UNORM RTV。实际 cb0[20] 的 mode=0、gamma=1，cb0[25].x=0，PQ/LUT 与 overlay 分支未启用。PS 的 max(1.055 * pow(max(c,0),1/2.4)-.055,0) 与 Unity PostProcessing 的 Colors.hlsl 中 LinearToSRGB / USE_FAST_SRGB 分支同式，随后保持 gamma=1 并有原有 dither。该判断来自实际程序和控制分支，不能由 NGX flags 0x4A、UNORM 或 IsHDR=0 推导。

原始 DXBC/反汇编与 manifest：build/before-sr-run-44888-20261116/shader-evidence/。同目录 consumer-stage1 是已否定的 lighting 候选，不用作 FSR accumulate 身份或 transfer 证据。曝光 [98] 位于 OETF 之前，只调整线性亮度，不独立改变最终 transfer。新认证必须绑定真实 shader 对象、CPU 数据更新、当次 writer 与资源内容寿命；不使用异步诊断 CB 作为准入输入。

## 消费者与固定基线

本轮初始安装 F6 3D728BC29ABF386803BF285F4C4DCA25B75D1D44FE53545082592769621B302A（33,060,864 B）来自 build/taa-sr-apply-20261116/isolated 的独立源闭包。消费者具备 sRGB typed-view、owned scratch、真 API20 effects 与 copyback，仍按真实 queue/fence 退休。该产品不需要因确认 sRGB 增加全局颜色转换；共享树的其他 NR WIP 不纳入本轮产品构建。

本轮证据根 build/before-sr-transfer-39776-20261116/ 固定 F6、旧桥9A129782601BE5B182BE45D03FD1FFC13F3B890DF6A1F45B1D33AA190A08C5C7及12项源码输入。baseline-joint/result.json 的 release、caller-srgb、neo-guide-reject、neo-unknown 四项实际 DLL 联合全部通过。固定 Core 为0CEE63F9C9F13F3AC909C5B4903F4DBB4B719A7AB3B4F13B0DEAF83C814B94F7，NVIDIA SR 为3975567B8943C53ACCE397F2B72380092F84F162D00B0D2C7D08A1025C563983。

## 新增实际 Neo 正例与旧桥负控

F6EvalReceiptHost 与 Test-F6EvalReceipt 增加 before-sr-neo-srgb、before-sr-neo-gamma-reject。桥侧纯 fixture 使用上述真实 PS/VS、真实 R11G11B10 线性输入、1680 B CB，经 UpdateSubresource 或 Map/Unmap 和真实 Draw 写到 SR 的同一 Color。它不导出或调用 transfer 声明、注册或测试认证接口。DrawCapture 的可选 color_producer callback 位于资源最终初始化之后、accumulate 绑定之前。

测试按512→384→512往返、每尺寸两种颜色交替，读取真实源像素计算 Probe 红通道+32/255预期，再逐 RGB 检查实际 SR 输出的完整内部区域（排除32像素边缘，容差5）。源读回仅属于测试宿主，不进入产品认证。sRGB 正例同时要求真实 sdr 准入、至少一条受采样限制的 effects 执行日志和六帧滤镜像素；gamma1.25负例要求 unknown 拒绝、无 effects、当前未滤镜 SR 像素。EXE 替身 query 必须为0，临时目录仅一份 ReShade.ini，用户 authored technique/preset/search path 保持。

old-bridge-control-v2/result.json：旧桥对 gamma1.25 负例通过（PID47636，六帧），同实际 writer 的 sRGB 正例按预期失败（PID49280，unknown/未滤镜），证明正例不会把正常纯 SR 当成滤镜生效。old-bridge-control/ 的首次编译因 Windows min 宏冲突失败，已在宿主修正并保留日志。

## 实施与验收边界

桥端正式与诊断构型均需启用认证。部分写入、未观察 writer、GPU copy/resolve/command list 或无法确认的 CPU 数据必须失效；同 PS 不等于整图覆盖，需要验证当前几何、viewport/scissor 与无部分遮挡/混色等条件。改变场景、相机或资源地址时由当前 producer 重新匹配，不能手工给新资源加槽位或沿用旧帧证书。未知保持正常当前 SR，不宣称滤镜执行。

本轮不修改安装配置、profiles、数据库或启动器构建选择，不操作游戏。DLL 仅在既有目标原位写入并保留 FileId/硬链接，被占用才生成同目录 .next。宿主证明与构建/部署不替代用户手动游戏加载和画面验收。

## 新桥预检失败记录

首个独立诊断构建111DB81C01D8AD8FF565B334E1582A22CB3B8DB19FE806595D45DC15E02ECE56实编通过，但实际联合两个case均失败（PID45764/49880），基础context patch_ok=0、输出仍原生红/绿，无F6 BeforeSR输入。FSR确认新增ClearUAV槽误写50/51，与既有ClearRTV的50重复，发布前整批patch被拒绝；已按Windows SDK修为51/52。失败固定DLL和日志分别保留precheck-artifacts与precheck-joint，不作为功能成功或transfer拒绝结论。修正后858EF2F8诊断DLL进入第二次隔离预检。

## 尺寸重建与当前 F6 联合预检

858EF2F8 桥的首尺寸两帧已经通过实际滤镜和 NVIDIA SR 像素检查；384 尺寸首次重建因 techniques=0 被旧宿主误判。宿主现按每个尺寸 generation 有界等待 effects 异步编译，每代首次像素通过后不再放宽失败；六个计分输出、完整内部 RGB 容差5和未知拒绝均保留。precheck-v2-warmup/result.json 的 PID14052 已通过512→384→512六帧。

安装身份刷新发现并行 NR 工作已将 F6 更新为 F036E363553817CD10640D3B0A3E51D34C7C8180EDCB51AB6FBEF9251C1BECD8（33,085,440 B）；本轮不覆盖或回退 F6。当前磁盘已固定到 current-f6/，current-f6-precheck/result.json 的 PID17504 再次通过六帧真实滤镜与 SR 像素；3D728仅为本轮初始基线。桥仍9A129782，尚未交付新认证。

## 交付回执

已于 **2026-11-16 23:27:26 +08** 原位部署既有桥目标，状态 DEPLOYED_IN_PLACE，无 .next。桥 SHA256 **D970EADB2A1AB731C3EC8DE04BE1EB81274354F40E1CFF3F27A77561CD19B45F**，1,261,568 B；FileID ...1cf2d0 与一条既有硬链接保持。F6 保持并行 NR 线当前 **F036E363553817CD10640D3B0A3E51D34C7C8180EDCB51AB6FBEF9251C1BECD8**，33,085,440 B、FileID ...1b42ff、四条硬链接，本轮未写其 DLL。九项即时保护 SHA 全部保持，桥 Fsr2TraceColorProducers=1 保持，无配置、profiles、数据库、构建选择或游戏操作。

共享桥集成精确15文件（8修改、7新增），其他132文件原样；147项源码冻结与构建后共享检查无漂移。git apply按仓库规则转CRLF导致若干raw SHA与隔离源不同，逐行内容全部相同；证据 integration-raw-check.json。第一次冻结因raw比较失败而停止，随后明确按行尾差异记录后继续；未重复应用补丁。冻结辅助脚本第一次字节比较转义编译错误已修正，未改产品。

最终产物由三个全新构建目录完整编译，无 MSVC C/LNK 警告或错误，三个 map 的 DllMain 均归 Dx11FsrBridge.cpp.obj。完整 CTest：

| 构型 | 最终 SHA256 | 字节 | 完整 CTest | CXX 编译对象（含测试） |
|---|---|---:|---:|---:|
| 诊断／NGX ON（部署） | D970EADB2A1AB731C3EC8DE04BE1EB81274354F40E1CFF3F27A77561CD19B45F | 1,261,568 | 104/104 | 79 |
| 正式／NGX ON | 455B4269B82678596C4F05DD421CFBC8834ACB43D1EF0EDB8A60A58DAE64B494 | 844,800 | 94/94 | 74 |
| 正式／NGX OFF | 5CFB99CBD9E9DC3CA289F5E8CE4076B451A4C86ED8E61596E866C9057EB889B3 | 749,568 | 69/69 | 57 |

诊断／正式 ON 分别与当前 F036、固定 Core 0CEE63F9、NVIDIA SR 3975567B 跑四项实际 DLL 联合，**8/8 全通过**。正例 PID52680／53276 均按512→384→512、六计分帧确认 Probe 红+32/255 后被真 NVIDIA SR 消费，内部 RGB 容差5；EXE 替身 query0、单 ReShade.ini、author selections 保留。gamma1.25／unknown／guide 三种负例两构型均通过。完整回执为本证据根 final-diagnostics-joint/result.json 与 final-release-joint/result.json。

桥交付根：D:/CODE/DLSS5_NEXT-workers/Neo-FSR-Bridge/build-neo-release/producer-transfer-srgb-20261116/。包含 source-before、source-final、source-inputs.json、三构型构建及完整测试日志、artifact-final/identity.json、delivery-ready.json、deployment.json。旧已装9A字节另存本轮 before-installed-20261116T152725792.dll；这是回退证据，不是新 runtime／包或选择。

## 已解决的审计及构建失败

UAV／STREAM_OUTPUT 可写 VB/IB 现在按创建契约排除 CPU 镜像认证。测试实际 GPU 清零48B几何，staging确认清零、原生退化Draw确实没有覆盖后再检查transfer；旧实现实际失败，修正后UAV VB/IB、SO VB/IB四项及普通immutable全屏几何通过。ProducerTransferTest 共315检查；LogicOp、partial CB能力与16B对齐、同epoch和版本、完整视口／scissor／几何、单次消费等已审计。

扩展 DrawWrite 后的隔离诊断增量漏编主CPP，跨TU对象布局不一致导致三项guide／candidate测试RIP0；旧9A和858EF同宿主通过。相同源码clean-first使主CPP和producer一起重编后18/18通过，未再改产品逻辑。只确认陈旧对象与布局失配，不将中文showIncludes作为已证根因。最终本轮三个全新目录均包含所有产品TU重编，未使用该失败增量DLL。

## 当前实机边界

**实现、实际 DLL 联合和原位部署已完成；新游戏局加载、SR前滤镜画面、NR/FG组合和新增观察开销尚待用户手动验收。** 实际游戏是否符合当前IA／CPU控制更新覆盖条件仍需自然新局；未知继续正常当前SR并拒绝滤镜，不按场景或旧资源自动放宽。不宣称本轮降低延迟、修复NR残影或改善闪烁。
