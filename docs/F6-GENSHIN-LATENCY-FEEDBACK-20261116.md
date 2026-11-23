# 原神 PID728：高延迟与细节持续反馈中断（2026-11-16）

19:55:28 +08:00，本轮最终 F6 与 FSR 桥均已原位部署。F6 为 `A6950905242A4C9785F91ABB343E2F0D87507300AA9C7C8DCC2B0818E5BF28F4`（33,043,968 B）；桥为 `9A129782601BE5B182BE45D03FD1FFC13F3B890DF6A1F45B1D33AA190A08C5C7`（1,195,520 B）。部署、实际 DLL 宿主测试、真实游戏加载与视觉/性能验收分别记录：**本版游戏加载、延迟改善与细节反馈画面仍待用户手动新局**。

## 当局证据

用户报告原神延迟超过 100ms，细节持续反馈无效。冻结 session 为 `20261116-185652_YuanShen_728`，t0 为 2026-11-16 18:56:50.484 +08:00。原始日志、session、复制稳定性和 SHA、intake 磁盘身份全部在 `build/genshin-latency-feedback-728-20261116/`。原始日志分别固定为 `f6.log` 和 `bridge.log`，本报告中的数值仅属于该局。

`PresentedTemporalDetail` 实际开启：duration 262ms、maxAge 561ms、strength 0.95、stability 223ms。开始的三个限频采样有反馈，第三个 historyUsable=true；随后切换 SR feature，从 handle 1000000 到 1000001，旧 feature 未 Release，且停止 Evaluate。旧 source 266/267/268 所属 fence 已达到真实 target，tokenGpuComplete=true，但对应 recording 没有实际 Reset，tokenClosed=false。后续 dispatch600 至 4200 一直 pending=3、historySource=268，原因为 `recording-awaits-completion-and-reset`。这证明持续反馈链被旧 owner 钉住，不能解释为用户没有开启开关，也不能据此指认某个外部 ASI。

373 行 Reflex 报告去重后 364 帧：report range 中位 73.995ms、P95 123.360ms，其中 73 份超过 100ms。它不是完整点击到显示延迟。69 份 NR GPU 分段的 total 中位约 31.4ms，模型分段中位 29.866ms；反馈中断期间模型仍每帧全量执行。

55 个限频记录的长 CPU copy wait 样本中位 34.419ms、P95 72.712ms、最大 169.987ms。最大等待被 170.044ms 的父 copy 调用包含，不能相加；NR、Reflex、CPU 等待的不同分段也不能直接求和。游戏 bufferCount=1，原 raw copy allocator 跟同一个共享纹理槽绑定，写前等待旧 DX12 reader。

桥的 4230 份 Evaluate receipts 全部 current/success，没有重复的 (handle, context, provider_frame)。不能据此推断 m_FrameIndex 不重复，或以此添加盲目去重。另一个确证的额外等待是首帧及每 600 次 Evaluate 的同步像素诊断，原来即使 loglevel1 也会在全局锁中 CopySubresource 后阻塞 Map；它不能独自解释全部超过 100ms 的报告。

## 修复与职责边界

F6 新增 `runtime/OwnedRecordingRetirement.h`，由真正持有 list/allocator/fence/target 的 owner 管理退休。弱注册表只负责发现闲置 owner；poll 在取强快照后释放注册表锁，跳过当前 owner、正在使用/重入的 owner 和提交状态不确定的 owner。真实 fence 完成且所有实际 NR execution 均完成后，才调用现有退休入口进行真正的 Reset、通知和 Close。保留 feature、provider 及原 list/allocator，不 Release 外部缓存对象，不把 GPU 完成等同于 recording 已关闭。

`IFeature_Dx11wDx12` 将 Evaluate、释放与析构纳入相同 owner 使用范围；所有未受 fence 保护的提交失败都同步 uncertain 状态。成功 Signal 才登记对应 owner 的真实提交。旧 generation 真实闭合后清登记；成功普通 Reset 也清对应槽。没有放宽原拒绝条件，没有扩大池，也没有借用其他对象的 fence 退休。

DX11-w-DX12 copy 调度明确区分 recording slot 与共享 texture slot。从既有 raw allocator/list 中选择真正完成的空闲槽，在 DX11 Resolve/Copy 之前通过共享 fence 排入对该 texture 上一位 DX12 reader 的 GPU Wait；只有所有既有 raw 槽都忙时才沿用 bounded CPU wait。每次成功 Signal 同时维护实际 allocator target 与 texture reader target；native output 不污染 raw reader 状态，失败 quarantine 和最终 drain 保留。共享纹理数量未增加。

FSR 会话提供并由主会话精确集成桥的 7 文件补丁。新 `NgxDiagnosticPixelReadback` 在缺键或显式 0 时不进行同步像素读回；诊断构建显式 1 保留首帧 6 次及第 600 次 2 次诊断，正式构建三种设置均不包含该同步诊断。配置定义四处同步，安装 INI 未修改，原 `Fsr2TraceColorProducers=1` 保留。producer 非阻塞采集、候选准入及 frame/token 规则保持。

## 验证

- Release 产品构建 exit0；最终产物固定于 `artifact-final/OptiScaler.dll`。构建包含公共各后端，存在既有 C4744/LNK4098 等警告，不声称无警告或各游戏/各后端画面验收。
- 最终七组选定公共测试及共享 tail 通过，完整日志 `selected-shared-tests.log`。BridgeRetirement 为 17 scenarios/571 checks，覆盖旧缓存 owner、多实际 queue、当前/活跃/uncertain owner；FG 真 WARP handoff 为 32 scenarios/1314 checks。
- DetailHistory 19 个隔离 runtime 场景通过，包括 source266..268 固定后切换 feature 的中断重现、真实 Reset 后 fresh seed，再恢复相邻 source 的 historyUsable。
- copy 调度执行真实提取产品代码，184 CPU checks；真实 DX11/DX12 共享 reader WARP 6 checks 得到旧代 `FF0000FF`、新代 `FFFF0000`。移除实际 GPU Wait 的负控按预期失败；另一实际 queue 未完成时不能 Reset。
- 最终实际 DLL 宿主 DX11-w-DX12 3/3、原生 DX11 3/3（连续 18 帧与 MRT 辅助像素）。证据 `host-dlss12/receipt.json`、`host-native/receipt.json`。未重测历史 native vendor Shutdown1 失败。
- 共享桥 diagnostics、formal NGX-on、formal NGX-off 三配置构建及完整 CTest 分别 104/104、93/93、69/69，全 exit0；该轮实际增量编译 product CXX 为 9/8/6，编译与链接日志零 warnings/errors，三份 MAP 的 DllMain 均属于主 CPP 对象。正式产物另有 SHA，未拿隔离树或正式产物替代实际部署的诊断产物。
- diagnostics 最初没有输出 MAP，随后仅追加 linker /MAP 重链，不改对象或实现；最终字节另跑默认/0/1 三个读回测试，全过。
- 最终 A695 F6 + 最终共享 9A 桥四联合通过：release、before-sr-caller-srgb、before-sr-neo-guide-reject、before-sr-neo-unknown；最后两例验证保留当前 SR 像素且正确拒绝不合格滤镜输入。完整结果 `final-joint/result.json`。

共享桥回执位于 `D:/CODE/DLSS5_NEXT-workers/Neo-FSR-Bridge/build-neo-release/genshin-latency-feedback-728-20261116/`。补丁 SHA 为 `F8F786B2DF5C0CB4358654CC2FD50E4D73A37FEADEB976F0351C48B91B5130A2`。7 项集成的 splitlines 内容 7/7 一致，raw 4/7：其余三项保留共享树 CRLF，未强制转换行尾。CF7 的六个 protected 生产文件 raw SHA 6/6 保持。

## 部署与源码保存点

部署前即时安装 F6 是并行 NR/ZZZ 线的 4512362E…；没有按 intake 的 CF0 回滚。对其 1236 项 source manifest 逐项比较，当前差异仅 build-date 与本轮退休测试 fixture，产品修改均保留。当前具名源及测试快照为 `source-final/`、`source-final.json`，本轮前像为 `source-before/`；`dirty-before.patch` 与 `dirty-final.patch` 包含共享树保存点，不能当作本任务独占 diff，也不冒充完整依赖闭包或隔离构建。

F6 使用既有 `tools/runtime/Deploy-F6.ps1 -BuildId local/F6-ASI`，桥向既有 `candidate-before-sr-ao/FSR-neo-AO.dll` 的文件对象原位写入。两者均 DEPLOYED_IN_PLACE、无 .next；F6 FileID 为 `0x000000000000000000020000001b42ff`、4 个硬链接，桥为 `0x000000000000000000020000001cf2d0`、1 个链接，前后均保持。15 项即时保护文件 SHA 不变。没有改配置、profiles、数据库、构建选择，没有查游戏进程或控制游戏。

部署工具、即时前后身份和原始回执见 `Deploy-Joint-Final.ps1`、`deployment-before.json`、`f6-deployment-raw.json`、`bridge-deployment-raw.json`、`deployment-verified.json`。原始安装字节保存在既有 F6 build/rollback 及本轮 `bridge-installed-before.dll`；没有创建新的安装包或 runtime。磁盘 SHA 不能证明已加载内存的 SHA；旧 PID728 及其日志不证明本轮实际加载。

## 保留的失败与下一局边界

首次 WARP reader 夹具用 UpdateSubresource，观察到两代均蓝；修正为产品实际使用的 CopyResource 后得到双代正确像素。失败日志全部留档，产品未为夹具变更。第一次身份收口因 diagnostics 缺 MAP 退出，补 linker 输出后重新冻结，并用最终字节重跑上述定向和联合宿主。

本局 SR 前滤镜的 8 次决定仍因 `color-transfer-unknown-or-hdr` 拒绝、techniques=0、output original，writer_execution 仍 not-proven。候选结构符合不等于颜色传递或 shader 执行已认证；未猜资源绑定、transfer 或 motion 编码。本轮不宣称原神 SR 前滤镜已经生效。

下一局由用户手动启动、进入大世界并测试：先核对新局 PID/t0/加载身份和两份部署字节，再检查切换 feature 后反馈 historySource 持续推进、historyUsable 与 active 恢复，并区分模型 GPU 成本、CPU copy wait、Reflex report range 和用户体感。模型约 30ms 的真实成本、全部 raw 槽繁忙时及 native 可选旧路径的 CPU 等待仍在；不预告已降到 100ms 以下，不以离线测试替代闪烁/残影/性能验收。
