# 原神 PID50264 周期卡顿与 SR 输入失败

后续 PID44888 用户反馈仍闪、帧数改善，18:48+08 已部署候选误识别修复桥 CF7DF084…；最新结果见[闪烁报告](F6-GENSHIN-FLICKER-20261116.md)。下方727及相关“当前”文字保留为本轮历史阶段。

用户在 2026-11-16 手动测试后报告大世界周期停顿、NR 与非 NR 交替。该报告仍待修复后新局验收；下面区分日志事实、宿主结果与部署状态。

## 当前交付：最终727桥与当前2C F6

UTC2026-11-16 08:02:30，最终诊断桥 `727BDF6D7F56AE11C126C518047D340049B94584A479E199ED36ADF0787CF1AE`／1,190,400 B 已原位部署；当前安装F6为并行TAA新版 `2C6A1530FC494A680EA58909DC4E0E08844125D5735AB57BD2E6B9CE6C7986A7`／33,011,200 B。本线保留该F6，重新冻结并实际联合验证；下方BCF、4E、08均为早期阶段身份。

桥原FileId1cf2d0、F6原FileId1b42ff及各自链接（F6四条）保持，无.next；九项配置/核心SHA与trace1 INI保持。三构型完整实编（77/72/56 CXX、零编译器/LNK警告错误、三product map主CPP DllMain）及诊断98/98、正式ON88/88、OFF69/69通过，正式版本裁掉全部新增采集payload与UTF16trace键。正式ON C6AA5065…／757248B、OFF E847037F…／662528B已固定验证，未部署。

最终当前2C F6四例通过：release PID19444、生产caller-sRGB PID41212、Neo guide-reject PID38152、Neo unknown PID38964。Neo两例继续验证6有效帧、512→384→512、两当前颜色内部RGB±5、交替未知实例原生像素、三尺寸代次及仅初始一次provider switch。未知滤镜输入仍拒绝，SR继续当前输出。回执 `build/before-sr-run-50264-20261116/f6-fix/producer-final-joint/diagnostics-final/result.json`，最终宿主/runner另冻于 `delivery-producer-final/`。

FSR与本线按单变量完成A/B：A先独立469项和旧类像素负控，再在共享树单独77CXX/2针对项固定485基线；B独立520项、13针对项和旧A类/旧A实际DLL四入口负控。CopyResource、CopySubresourceRegion、ClearRTV、UpdateSubresource均实际把下游输出改为绿色（三轮回读），旧A仍误认旧writer为真，新B均失配并记录本次返回、一次覆盖。正常采集/后续Draw/另一实例先SDK/OM-UAV回归保持。旧类控制的历史main重命名C4715仅出现在负控宿主，产品最终零警告。

最终B统一集成的8项before/after SHA精确校验。git apply成功后7文件因CRLF/LF与固定字节不同；保存applied副本并验证归一换行后所有字节相同才统一为固定源，不覆盖其他语义。129项列举桥源及Version.cmake构建/测试后0漂移，不冒称完整依赖闭包。最终桥证据目录 `D:/CODE/DLSS5_NEXT-workers/Neo-FSR-Bridge/build-neo-release/producer-return-overwrite-integration-20261116/` 含source/patch/identity、三矩阵、deployment、保护SHA与FSR正负控摘要；早期失败留档。当前新局加载、卡顿/NR闪烁和滤镜画面均未验收。

最终独立只读审计已完成，未发现本次B的新确定阻断：实际原调用包装、专有sequence、覆盖观察先于过滤、consumer-only与EVENT边界均保持。审计未重跑测试；FSR另行读回最终727部署、九项保护SHA与当前2C联合回执，并保持产品冻结。审计记录见上述桥证据目录 `final-readonly-review.json`。共享快照摘要仅移除正则提取错误的冗余 `GreenPixels` 字段，八份 `PixelsPass` 及四种实际覆盖结果保持；未改变测试结论。

## 固定现场

- 启动时间：2026-11-16 13:29:44 +08:00，PID50264。
- `build/before-sr-run-50264-20261116/f6.log`：11,639,881 B，SHA256 `6DE4C770B9F5BB2FCEF6FF257AE8688F3715C2635DFE17620E4A541EB1D4D1EF`。
- 同目录 `neo.log`：103,110 B，SHA256 `E70F3B3C132BA23383DE352364767AA41EB7BEA45432F0C8D1716010DB7B78A4`。
- 本局确实进入 F6 的 DX11-w-DX12 路线；711 条 V1 Evaluate 回执全部为 `status=2 result=1`。桥失败的调用不能直接算成 F6 Evaluate 失败。
- 13:31:02.117 出现第二个实例 `0x278C8360`；13:31:02.119 起桥报 `stage=bind_guides`，depth 1536×960／format19／bind0x48，motion 1536×960／format48／bind0xA8。这发生在进入 F6 求值之前。桥仍有另一条成功输入，相同分辨率下反复创建功能。
- 45 次 F6 DX11 Release 合计 CPU 22,618.407 ms，单次 501.875–503.540 ms。源码存在无条件 500 ms 休眠；这是确定的释放停顿贡献，不能单独解释用户报告的所有停顿时间。
- 13:30:19.325 已获得一份 producer 绑定取证，绑定字节完整，transfer 仍为 unknown。用户授权设置的 `Fsr2TraceColorProducers=1` 已在本局生效；未将滤镜准入放宽为猜测 sRGB。

## F6 释放修复与验证

`NVSDK_NGX_D3D11_ReleaseFeature` 复用既有 `PrepareForShutdown()`，确认所属队列 fence 与 NR 录制退休后才销毁功能；失败保留 owner/context 并返回失败。删除无条件休眠，清除该 handle 的 backend 变更记录。用户显式 `Dx11DelayedInit` 的兼容行为保留。

正式构建 exit0，固定产物 `build/before-sr-run-50264-20261116/f6-fix/artifact/OptiScaler.dll`，32,997,888 B，SHA256 `BCF063C6D999858EA771BEB41E9F534785A5971EA459E17DC1F945340F6DDE58`。共享 dirty 树的 1,711 项产品构建输入前后无漂移；本线产品增量的基线相对 patch 与五项测试/源码快照在同目录 `delivery/`。不冒称独立提交产物，不改并行 TAA 实现或 Vulkan 接口。

验证结果：

- 生产 Release 函数体 70 项 CPU 检查，包括退休拒绝保留、完成后重试、45 次释放、native vendor 返回值及显式延迟；绕过退休的变异负控在预期检查失败。这不证明 GPU 已完成。
- 真实 queue/fence 与 NR 录制退休 WARP：15 场景、492 检查，共享公共回归尾部通过，最终入口 exit0。故障和无完成证明仍拒绝销毁。
- 实际新 DLL 的 release、native DX11、生产 caller sRGB、生产 caller unknown 四例通过。sRGB 滤镜及未知拒绝路径保持，SR 当前像素回读通过。
- 同一 release 宿主用旧 `3BE7F606…` DLL 负控，512 输入释放 531 ms，按预期失败；新 DLL 的 512→384→512 三次释放均为 GetTickCount64 的 0 ms，即低于该时钟分辨率。宿主已先完成回读，不能据此推断真实游戏在未完成 GPU 工作时无需等待。

F6 已原位部署至既有 `local/F6-ASI`；FileId `0x000000000000000000020000001b42ff` 与四条硬链接保持，无 `.next`。九项实际配置/核心/桥 INI 保护哈希不变。完整构建、测试、部署回执见 `f6-fix/receipt.json`、`deployment*.json` 和 `protected*.json`。安装字节不等于 PID50264 的加载内存哈希，修复后的真实画面和性能等待用户手动新局。

## 桥侧实际视图与输入语义修复已部署

FSR 完成同次 Draw 的实际 depth/motion SRV 保留与资源/device/范围验证。旧准备层强制 `R10G10B10A2_UNORM`，对 format48 的 motion 失败 `0x80070057`；format48 实际为 `R8G8_TYPELESS`，受控 view49 为 `R8G8_UNORM`。该格式兼容结果不能认证第二实例实际运动编码。输入准备及 `known_motion_encoding` 在 device/provider/实例状态变化之前完成；不支持的候选保留原生输出，不切换或释放有效 provider。

本线随后移除当前 DSV 对实际 FSR depth 的替代。旧代码仅按尺寸、采样和可读布局选择 DSV，缺少相机/同帧语义证据；现始终使用当前识别 Draw 的真实 depth 资源及 SRV，删除废弃 `FrameBindings::scene_depth`。显式 SDK DSV 输入的 OM 解除/恢复保护仍保留，没有扩大公共 ABI 或增加场景槽位表。

有效负控与验证：

- 旧 B330 桥在双实例联合宿主出现两次 provider switch（应为仅初始化一次），按预期失败。只数 F6 Create 的早期用例曾漏检，已补实际 Neo switch 断言并保留原记录。
- 旧 738 桥在深度内容负控的前四帧交付真实 FSR 0.5，第五帧改取同尺寸无关 DSV 0.25 后失败；新版六帧全部 0.5。初次 Configure 导出放错分支的负控没有进入 Draw，单独留档，不当机制证据。
- 最终桥诊断 94/94、正式 NGX ON 88/88、OFF 69/69 通过。首轮诊断/ON 因旧多场景测试仍期望 DSV 0.25 而失败，更新为实际 FSR 0.5 后完整通过；四实例/24帧历史和尺寸重建断言保持。
- 最终诊断 08E47ACF… 与当前安装 4E48CC0D… F6 的两例真实 Neo→F6→vendor SR 联合通过：PID42488 `before-sr-neo-guide-reject`、PID40576 `before-sr-neo-unknown`。每例六有效帧，512→384→512、两种当前颜色回读；交替第二实例保留原生红绿像素，F6 Create 为三尺寸代次，Neo provider switch 仅一次。unknown 拒绝滤镜而 SR 继续当前输出，唯一主 INI/选择保持。
- 当前 4E F6 与早期 4C73 深度桥另有四例回执；最终补/MAP重链的 08 字节单独两例复核，二者身份不混淆。OFF 后续重链为 2B09 字节，已再跑完整69项；未将早期117A字节的矩阵直接赋给它。

三构型均有实际 CXX 编译且编译器/LNK 警告错误为0。最终 product map 严格匹配独立 `DllMain`，归主 CPP；首次宽泛正则把析构/展开符号计入而误报，产品入口未错。129项列举桥源及 Version.cmake 的快照、三项测试期望调整和验证脚本在桥 `build-neo-release/actual-fsr-depth-20261116/`；该清单不冒称完整依赖闭包。生产路径与显式 DSV 保护经独立只读复核。

## 07:12深度阶段磁盘交付（历史）

UTC 2026-11-16 07:12:12，桥已 **DEPLOYED_IN_PLACE** 至既有 `candidate-before-sr-ao/FSR-neo-AO.dll`：

| 组件 | SHA256 | 字节 |
|---|---|---:|
| 已部署诊断桥 | `08E47ACF3A2822AE3BD4A8FCA33112EBFAB68790B6489DB6AFFD16BCE4F25CDC` | 1,178,624 |
| 该阶段 F6（并行 TAA 产物，保留释放修复） | `4E48CC0DF41D8D6E65C7FD5FA9E120E13BE4B27DCC6E9152B179912A564A0B76` | 33,009,152 |
| 已验证正式 NGX ON（未部署） | `1B41F7F95E74F6583EB0844DEFD6D1CDB56027358F16D5E08D5863C26F571BA5` | 757,248 |
| 已验证正式 NGX OFF（未部署） | `2B09A2C2E8521911CC090B8D02585567D59768AD1C259A3B7571FAD6AE000DA2` | 662,528 |

桥原 FileId `0x000000000000000000020000001cf2d0` 及链接保持，无 `.next`；F6 原 FileId `0x000000000000000000020000001b42ff`、四硬链接保持。九项桥 INI/核心/三游戏 INI/profiles 保护 SHA 全部不变，trace1 INI仍 `ACC3F7A8…`。只覆盖上述既有桥文件，未查询或操作游戏，未改启动器、选项、配置或并行 TAA 产物。旧 B330 字节保存在该阶段证据目录，不创建新部署包/runtime。最终桥部署回执为桥阶段 `deployment.json`，F6 汇总为 `f6-fix/receipt.json`；最终联合回执在 `f6-fix/final-joint/diagnostics-final/result.json`。

## SR 前滤镜与游戏验收边界

真实 producer transfer 仍 unknown。固定日志的近似 sRGB shader 运算与当时 CB 分支可由离线反汇编确认，但缺实际输入 SRV/sampler、执行后的写入关系和复制/覆盖链，不能按 UNORM、NgxHdr 或最终交换链推定 transfer。第二实例真实 motion 编码也未知；格式绑定成功不等于运动解码正确。

A/B采集均已集成并部署到最终727桥：一次性冻结实际VS/PS/CS view/资源描述、sampler及OM/raster状态；实际OriginalDraw调用的统一包装与原Dispatch返回记录只认本次成功捕获的sequence；Copy/区域Copy/Clear/Update按真实目标身份、在历史尺寸/on12/CB过滤前使旧快照失配，同资源跨context写入也保守拒绝。输入纹理不长期持有、不读内容，consumer候选不伪造returned，缺观察sticky拒绝。EVENT仍只退休命令前常量copy，`original_call_returned`只表示CPU调用已返回，`writer_execution`保持not-proven。Map/Resolve/UAV-clear/Context1/instanced/indirect/deferred及其他写者仍未观察，不能据此认证全局最后写者或transfer。

新 DLL 的实际加载、原神大世界卡顿/NR闪烁改善及 SR 前滤镜画面仍等待用户手动重开新局；不把宿主回读、编译、部署或旧 PID 日志当作游戏验收。用户无需手工配置场景资源绑定。
