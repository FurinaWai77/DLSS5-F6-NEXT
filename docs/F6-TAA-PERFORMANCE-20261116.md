# 星铁成功局性能审计（2026-11-16，PID31040）

用户确认“完美，最新一局崩铁已成功”。本局日志已出现主颜色 TAA 自动选择和持续当前输出回写；本次只读审计，没有改产品代码、配置、启动器选择或部署。

## 身份与验收

- 会话：`log/sessions/20261116-170156_StarRail_31040`，17:01:56–17:07:21 +08。实际完整日志35,103,134 B，SHA256 **8E571FBA7171AE7606686A033692721FB5F86EAFAF446CCE026EAC943A4CEF4A**，复制前后匹配。会话归档只有尾部，统计使用固定完整日志。
- 安装与上一轮固定产物SHA256 **2C6A1530FC494A680EA58909DC4E0E08844125D5735AB57BD2E6B9CE6C7986A7**；会话记录实际OptiRuntime模块路径。加载内存SHA仍UNKNOWN。
- 主PS **0835130e06208ea4**；最后300帧摘要17:07:15为 **matches=9900 / attempts=9900 / current_outputs=9900 / copied_back=true**（冻结日志345991行）。这是至少9900次成功，不是最终帧数或显示FPS。用户实际画面成功与日志回写成功分别记录。
- DX11-w-DX12（dlss_12）、FG开启。NR首次运行17:03:57后，模型输出2560×1600、work2208×1376、main network1104×688。不能把全局前后混合窗口当固定场景比较。
- 审计涉及20份当前源码哈希全部匹配上一轮predeploy清单；`build/taa-performance-31040-20261116/source-check.json`保存比较结果。保留共享dirty树，无回退或覆盖并行修改。

## 已测GPU区间

实际D3D12 queue/fence完成后读取，first3_then64采样。68条NR partition来自17:04:02–17:07:18，分位使用nearest rank。

| NR区间 | 中位数ms | p95 ms |
|---|---:|---:|
| 总区间 | 35.5031 | 41.3757 |
| Encode | 0.1751 | 0.2120 |
| Model preparation | 0.6984 | 5.2050 |
| Model | 27.8354 | 33.5329 |
| 后置history | 3.1621 | 6.9284 |
| Resolve | 1.1274 | 2.7812 |

最后一次guide契约切换17:05:25之后，另取17:05:35起35个样本：总区间中位36.3520/p95 41.8386ms，model27.7924，后置history3.4499ms。它只减少已记录切换的干扰，不证明场景恒定。不能相加各列独立中位数。

这里disjoint=true表示同一recording内相邻互不重叠的分区，不是时钟无效。这些是timestamp间inclusive elapsed，可能含争用/抢占/stall，**exclusive GPU active UNKNOWN**。Model包含模型pass loop、可能的替换kernel及诊断，不等于纯厂商kernel；model_prepare含部分history前处理，history列仅后置融合/写入。

## 优先优化方向

1. **GPU已测大项：先定位NR模型与history具体pass。** Model区间占主要部分，后置history另有数毫秒。启动配置Precision=4，但本局207130行明确报告 **Original FP8 fallback: M=864 dims=24x36 unsupported original module hash**，不能称本局已启用NVFP4，也不能仅放宽hash验证强启用。设备为RTX4060 Laptop。先取得实际kernel/profile与精度active状态；保留用户质量设定。encode→工作尺寸重采样有连续全帧读写，可研究保留curve/HDR副产物的融合；本局未证明两个history同时完整重复运行，不删除正确的融合步骤。定位：DlssNr_Dx12.cpp:4797/4893/5775/6114/6138；DlssNrNative.cpp:139/163；DlssNr_DetailHistory.inl:504。
2. **TAA与普通桥公共共享端点：收敛确定存在的搬运。** 每成功帧TAA本层3次输入CopyResource、1次guide dispatch、1次最终回写；当前DX11-w-DX12桥另有3次共享输入copy和1次输出copy，总计 **8次全纹理CopyResource+1次guide dispatch**，不含厂商内部/原TAA/NR/FG。先将原draw前的depth/motion冻结与规范化合为一次前置guide dispatch，结构上去掉2次raw guide copy；再让owned冻结色/规范化guide及output直接作为公共共享端点，研究省掉3次输入copy和1次中间输出copy。两阶段依赖不同，不能把两者收益直接相加。保留原draw/history/MRT/DS副作用、同帧身份及真实owner queue/fence退休。当前无逐copy计时，不能给毫秒/FPS收益。定位：TaaPassDx11.h:253/271/275/293；dx11_with_dx12.cpp:469/526/654/1068。
3. **CPU公共事务：普通draw轻量退出，候选调用只采一份绑定快照。** 当前已知shader的普通draw也先make_unique<Transaction>并锁Registry，再判是否候选；锁可跨原draw与SR Evaluate。命中后Resolve扫128SRV槽，临时Probe与Begin中的Probe再次读取输入/coverage。建议render-owned controller＋轻量control snapshot，命中才内嵌事务；同调用DrawInputs/ValidatedInvocation统一承载真实view/resource/coverage/CB1/jitter。长期只缓存shader解析计划，动态绑定与准入不能跨draw缓存。定位：TaaInputDx11.cpp:435/450/457/488；TaaAutoDx11.h:100；TaaPassDx11.h:234/245。没有TAA入口细分CPU计时，不换算收益。
4. **诊断常态成本收敛。** 本局335,377条DEBUG、10,444条INFO、209条WARN，完整日志约35.1MB/5分25秒；LogAsync=auto文件模式已是后台drop-oldest，不能误称同步磁盘阻塞。减少热路径格式化/排队，保留有界采样和关键当前帧回执；projection固定span和CB字段批读可去小分配。35秒raster诊断本来有界，不当永久GPU负担。定位：Logger.cpp:97；LogAsyncRule.h:41；TaaProjectionJitterDx11.h:123；TaaConstantBuffer.h:65。

## 同步与帧率边界

末次累计CPU统计：fgReflexSleep 9817次，3367次≥20ms、42次≥50ms；fgSdkPresent10210次，908次≥20ms。它们是调用线程wall等待/节流，可能嵌套且慢span下采样，不能称可直接删除的CPU工作。srEvaluate9941次中11次≥20ms；这也不是SR GPU耗时。copyAllocatorCpuWait1093次中6次≥20ms，不能删除真实退休等待。

Reflex queue_ms等于report range且physical_queue/display_owner UNKNOWN；不能拿它报真实排队延迟。无本局SR、FG、copy的独立GPU计时，无确认的显示/生成FPS，未做优化前后对比。保留这些未知项，不影响用户对本局功能成功的确认。

复算入口：`build/taa-performance-31040-20261116/analyze.mjs`（Node），先校验日志SHA再生成statistics.json。原日志、manifest、配置快照、源码哈希均在同目录。本次未构建、部署或调整配置；绝区零后续适配另行记录。
