# BeforeSR 生产者绑定快照（2026-11-16）

本批补齐 Neo 桥的诊断能力：在 SDK 当前输入已指定颜色资源后，于同一 immediate context 的后续直接 Draw／Dispatch 前冻结实际 shader、typed RTV／UAV 和绑定 CB 的 GPU 字节。旧追踪只有 CB 更新 hash，无法还原颜色分支。**真实原神 producer transfer 仍为 unknown，游戏 BeforeSR 滤镜仍未打通或验收。**

本批没有部署桥或 F6 DLL，没有修改用户配置、启动器选择、profiles 或 ASI，没有查询、启动、退出或操作游戏；崩铁 TAA 由另一聊天处理，本批未研究或修改其实现。CURRENT-STATE／HANDOFF 中的并行 TAA 部署身份继续由该线维护。

## 实现与证据边界

- 捕获类独立位于 `Dx11FsrBridge/diagnostics/BeforeSrProducerCapture.{h,cpp}`。复用现有 `Fsr2TraceColorProducers`，没有新增配置键；接线要求 `DX11FSRBRIDGE_DIAGNOSTICS=ON` 且 `DX11FSRBRIDGE_RELEASE_RUNTIME=OFF`，正式构建裁掉采集源与调用。
- 精确 DXBC 随真实 shader 对象私有数据保存，避免按重用地址借用旧字节。记录 VS／PS 或 CS、实际输出 view／slot／mip、所有绑定 CB 以及 Context1 的 first/count。动态 class instance 存在或 DXBC 缺失时不标完整。
- writer 前 CopyResource 冻结完整 CB，自己的 EVENT 完成后才按实际绑定范围以 DO_NOT_WAIT Map 读回；SDK 消费先锁存 instance／frame／writer，异步完成时不拿后续帧重判。失败保留未知在途对象；CPU 返回与 SDK 消费均不作为 GPU 退休证明。
- 直接 writer 序号由同一捕获类读取真实 context 输出更新，不再借旧全局追踪表认证。否则 OMSetRenderTargetsAndUnorderedAccessViews 恢复输出后，旧表可能漏记覆盖写入，将旧常量误配到新颜色。实际 DLL 新增覆盖用例证明匹配被拒绝。
- 日志输出一次 `before_sr_producer_bindings ... capture={JSON}`，保持 `transfer=unknown`、`writer_execution=not-proven`、`scope=direct-writer-bindings-only`。`binding_bytes_complete` 仅指此次采集的 shader／CB 字节完整；未采集输入 SRV／sampler、完整复制链，也不认证 Clear／Copy／command list／其他 context 的写入或实际像素执行。`latest_writer_matches` 只比较所观察的同 context 直接写入。

## 源码身份与共享合并

桥的本批独立保存点为 `ff1b4436910deb16e617ec3d5fd782e8ad74d191`，分支 `codex/neo-before-sr-producer-capture-20261116`，父提交 `44c437b`。只保存本批七个文件的改动，未推送；没有将共享桥其他未提交工作记为本批。

实际构建目录为 `D:/CODE/DLSS5_NEXT-workers/neo-before-sr-capture-20261116`，它还叠加了共享桥已有的 context 路由等修正，**实际 DLL 不是仅由上述独立提交构建**。最终固定 129 项源码输入，构建后无漂移；同步七文件至 `D:/CODE/DLSS5_NEXT-workers/Neo-FSR-Bridge` 后，这 129 项与共享树逐项 SHA 相同。共享树原 402 项输入除四个本批合并文件外无变化，三个新增文件在写入前确认无冲突；保留全部既有 dirty 工作与暂存状态。

统一证据根：`build/before-sr-producer-capture-resumed-20261116/`。其中 `delivery/` 固定三个 DLL、129 文件源码快照、源码身份、仅本批 patch、测试日志、负控及构建检查；`shared-before-integration/` 保存合并前身份与 tracked patch，`merge/` 保存三方合并输入。旧独立树已从 C 盘迁至上述 D 盘目录，旧报告中的临时构建路径仅属历史。

## 最终验证

| 构型 | DLL 字节 | SHA256 |
|---|---:|---|
| 诊断／NGX ON | 1,174,016 | `17BB196A6D5CFD7BD57178DC9082130CC385160399053AC500DD5E4EF6D45823` |
| 正式／NGX ON | 756,224 | `2C8E41A5AD2D061E2BF6BD8D7E5470DBF8CEAEA856A1B8C7FAEE73B4EDF578D2` |
| 正式／NGX OFF | 663,552 | `61708F5A31FD88127CCA4D46B82DAAA8F40F0B64DC3CA413AAD00B531EC363AC` |

三个构型实际编译 CXX 对象分别为 33／22／17 个，构建 exit0，未发现 MSVC C／LNK 警告。正式两种 DLL 的 map 均将 DllMain 归于 `Dx11FsrBridge.cpp.obj`，大小合理；均不含 `before_sr_producer_bindings` 或采集类符号字符串。诊断构型未生成 map，不将正式 map 检查扩大为诊断 map 证据。本批没有发版或修改版本，不重编其他三个自有组件。

最终诊断 DLL 七项 CTest 全通过，日志 `tests-final-writer-fix.log`，3.45 秒：

1. `BeforeSrProducerCaptureTest`：218 检查，包括覆盖原 CB 后保留 writer 时刻字节、CB1 非零／越界／零范围、错设备／context／颜色、pending 消费锁存、缺 DXBC 与实际输出覆盖。
2. `BeforeSrInputTest`、`BeforeSrAoTest`。
3. `BeforeSrProducerCaptureIntegration`、`BeforeSrProducerOverwriteIntegration`：实际桥 DLL、WARP、真实 1024² 交换链与独立 provider，三次后续 SDK Draw 的精确 SRV／像素读回通过。普通例 snapshot seq8／latest8／match=true；覆盖例 seq8／latest9／match=false；两例均 `pixels=1 binding_snapshot=1`。
4. `BeforeSrIntegration`、`BeforeSrAoReceiptIntegration`。

旧诊断 DLL 在同一新覆盖宿主中 exit1，像素仍通过、`binding_snapshot=0`；旧日志误报 seq8／latest8／match=true。该负控证明新增覆盖用例能够识别本次修正，不把测试通过仅归因于夹具预置。

本批未重跑桥全部功能矩阵、F6 公共套件或游戏性能；正式 NGX ON／OFF 本批验证为编译与二进制裁剪，不能称两种构型均经过上述诊断宿主测试。

## 保留的失败与下一步

早期失败包括 C 盘临时空间不足、独立旧基线缺共享 context 路由修正、宿主未创建交换链、RTV 未解除便绑定 SRV，以及 MSVC showIncludes 中文前缀编码导致 Ninja 漏跟踪头文件。还保留最新修正中的夹具编译错误和重复 CTest 注册错误。原始日志均未删除；最终采用全量 `--clean-first`，明确核对 CXX 重编及实际 DLL 特征。仅设置 VSLANG 未消除本机中文前缀，后续不要把头文件改动后的 `no work to do` 当作有效验证。

下一步仍是取得用户手动游戏局中的实际 producer 编码与分支证据，再闭合颜色来源／复制链。当前产物只提供有界取证能力；不得由 UNORM、消费者 sRGB SRV、NgxHdr=0 或此处离线宿主推断游戏输入 transfer，也不得据此放宽 F6 对 unknown 的拒绝。
