# FSR 多机位归属修复（2026-11-17）

已完成隔离源码修复与真实桥 DLL 回归，交 F6 统一集成、联合验证和原位部署。本报告的私有测试候选不等于安装或游戏已加载版本；最终部署身份另按 F6 回执记录。

## 修复行为

旧桥会在同尺寸多机位缺少归属时，按 Render generation 或旧来源排除结果认领实例。D970 已复现 A→B 误归属；F6 独立复核还指出：A 已成功但本帧换源、B 尚无记忆时，A 的旧颜色不同不能证明本次 Draw 属于 B。

现在 `runtime/FrameAttribution` 统一执行：

1. 新帧只在具有当前匹配尺寸 token 的实例间裁决，采用实际输出/新鲜输入资源的正面归属；双方同时存在时须有唯一交集。
2. 没有正面归属时，只接受唯一 pending token。完全冷启动、半暖换源、共享资源无法区分或证据冲突时，返回显式 `Ambiguous`，不按新旧 generation 或“旧颜色不同”猜机位。
3. 主 Draw 链在分配实例状态、交棒、推进历史或消费 token 前处理歧义，保留原 Draw 和各路 Render。没有任何新 token 时仍保留唯一输出归属者的既有 repair；有新 token 时，无 token 的旧资源归属不能抢占新 Render。
4. `Ffx12 && il2cpp_callsite::active()` 的 token 归属路径始终保留原生 prepass，在 shader 查询之前返回“不跳过”。A Render→prepass→B Render→A accumulate 的交错足以让 accumulate 归属变为歧义，上一帧成功或 prepass 时只有一个 token 都不能授权删除本帧原生输入。因此撤销瞬时并发查询及其 helper，不再尝试预测未来 Render；配置原值与其他路径原有门保留。

保持既有250ms CPU Render token窗口，仅将常量移到接口供测试使用；未扩大实例/资源池，未增加 GPU 等待或改变 queue/fence 退休条件，未修改用户配置、profiles、启动器选择、数据库或游戏状态。性能审查单独交付，未混入性能代码修改。

## 实际 DLL 与单元验证

| 隔离构型 | 完整 CTest | 当前私有 DLL SHA256 / 字节 |
|---|---:|---|
| 正式 runtime，NGX ON | **99/99** | `4D6FCD94A05DCC91F524D61F7B8EC773DDCF93096DA4695EFA07D1FE3597A6FE` / 846,848 |
| 诊断，RELEASE_RUNTIME OFF，NGX ON | **111/111** | `E33CCBC7820E1E9F723FB73111B5BD31753D00E4A573308F73CDF7A4F58F39B8` / 1,280,512 |
| 正式 runtime，NGX OFF，保留FSR翻译 | **70/70** | `3D1875DCF69524D61BF65928F815B359BA671062B49673AEE34A5E4E2E8BB31C` / 751,616 |

撤销瞬时并发门后，三个最终构型各实际重编4个CXX，当前构建日志均0编译器/LNK警告错误。正式ON map第233行核实 `DllMain` 归主CPP；诊断私有runner未额外生成map，最终统一构建由F6按既有MAP入口核对。D8的同计数矩阵只作为中间证据，已保存于 `review-v2-prepass/`；本表与 `final-validation.json` 绑定最终DLL。

正式ON与诊断每个构型均包括：

- 冷启动正序、反序：A/B两个同尺寸机位同时 pending，两个 Draw 都保留当前原生像素，`Evaluate attempts=0`；窗口真实过期后，唯一机位建立关联，各自完成后续 **24/24** 帧四路输入、feature、Reset与像素检查。
- 半暖换源正序、反序：A先成功一次，再用全新输入/输出纹理与未知B同时pending；原 Draw 保留，`attempts=before=1`，没有新增求值；之后各自恢复 **24/24** 帧检查。
- 原有四路并存、C尺寸重建、D无关可读DSV，以及当前/延迟运动、抖动、深度、失败恢复等原回归保持。
- 单元检查提交/枚举顺序无关、共享资源唯一交集、冲突拒绝、过期记忆、唯一token换源恢复、无token repair；保留既有capture消费/过期测试，临时并发helper测试已撤销。

负控没有放宽 oracle：固定D970与DD82的冷启动正反序共四例均按预期exit1，实际发生不应有的Evaluate。首次审阅版 `E6AB3770…` 虽修了全unknown冷启动，却保留旧来源排除；使用最终半暖宿主重测，正反序均exit1，明确 `attempts=2 before=1`。最终版相同场景保持 `attempts=1 before=1`。

另有独立生产门提取WARP交错回归，未计入上表CTest总数。按原文本提取最终/D8的 `fsr2_family_should_skip_draw` 和真实family状态函数，直接编译各自真实 `Il2CppCallSiteHook.cpp`、同字节 `FrameAttribution.cpp`，仅控制无关NGX/P1环境与夹具shader表。真实编译prepass的FNV为 `259564FA17877B16`、452B，本地家族表登记该真实值；没有修改产品四个prehash，也未伪装成游戏shader。

顺序为：先武装上一帧成功→A Render→生产skip门→真实prepass Draw写marker→B Render→归属歧义→原生consumer Draw读取marker。Draw与DrawIndexed最终两例均 `pending_before=1 skipped=0 ambiguous=1 pending_after=2 native_pixel=FFCB4711`、exit0；精确D8生产门/旧helper两负控均 `skipped=1 native_pixel=00000000`、exit1。对照还确认非token路径原有 `other_path_skip=1`。有界查找没有定位游戏四个prehash的字节码，本测试不认证真实游戏shader语义，也不是实际DLL Draw钩子测试；实际DLL归属/像素覆盖由前述矩阵提供。原始产物、提取体、source SHA与失败编译记录保留在 `prepass-regression/`。

首次回归失败、跨机位资源复用修正、诊断runner配置错误及测试时钟边界修正均保留在 `CHANGE-PLAN.md` 与各 `attempt-*` / `pre-review-*` 日志中。测试等待改为观察实际 GetTickCount64 窗口严格过期，没有改变产品期限或准入条件。

## 源码与交付边界

基线为 F6 提供的 `producer-evidence-40244-20261117/source-final`，主CPP SHA256 `B02FDBDCCB0AFBFADBE898F2EFF7A7B1F7FCB90FFBB11B7FAE189BFD5D626318`。交付为精确10文件补丁：5个生产文件，另5个测试/构建文件，不用旧主CPP整文件覆盖新工作。最终补丁SHA256为 `0A0F59423979D24DE1B1B838FD0B4256C4CCB282C39934159B7884E55556F1F8`；主CPP最终SHA256为 `3120FB681E80371B4C3E4134CB2CB20BC75BC49B77E75991D3D7F701DB212A54`。

生产范围：`Dx11FsrBridge.cpp`、`runtime/FrameAttribution.{h,cpp}`、`Il2CppCallSiteHook.{h,cpp}`。共享交付目录：`build/fsr-multicamera-fix-20261117/`，包括 `multicamera.patch`、`delta.json`、逐文件基线/新源、`final-validation.json`、完整构建/CTest日志、当前实际DLL正例回执及负控。完整私有源码/原始进程目录仍保留在当前隔离工作树同名build目录。

该修复消除已证误归属并安全保留无法认证的 Draw，**不等于所有机位都已获得SR**。若同尺寸视角持续同时冷启动且没有可认证的资源归属，会继续原生；不同camera复用同一FSR对象仍没有独立历史证明。保留原生prepass恢复其实际GPU工作量，尚未测量这部分成本，不能称为性能优化。实际游戏多机位、滤镜、NR/FG组合、闪烁/卡顿与延迟仍需用户手动新局验收。

独立性能报告见 [FSR/F6延迟审查](F6-FSR-LATENCY-AUDIT-20261117.md)。该报告区分40244已观测Signal阻塞/NR和队列区间，与当前源码上的潜在等待及计时盲区。
