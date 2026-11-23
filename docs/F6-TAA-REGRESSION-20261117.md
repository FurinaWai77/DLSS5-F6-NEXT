# TAA 等待链回归修复（2026-11-17）

## 交付状态

2026-11-17 01:45 +08 已通过既有 Deploy-F6.ps1 原位部署，状态 **DEPLOYED_IN_PLACE**。本轮按用户“绝仍然没有 TAA／崩铁也识别不到了”的反馈继续处理，没有修改配置、profiles、数据库、构建选择或 ASI，没有操作游戏进程或桌面。

| 项目 | 最终身份 |
|---|---|
| 安装位置 | D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/OptiScaler/local/F6-ASI/OptiScaler.dll |
| SHA256 | ABDA7D82D39004D072E3A747CFCAAC33513EF46FEB8E3EDDE852AFA50E9C56F1 |
| 大小 | 33,155,072 B |
| DLL 构建 mtime UTC | 2026-11-16T17:34:49.2718035Z |
| 上一安装 SHA256 | D7E492665ACD7A005DF7B4C4B76B66AD57E61904D3AE62847AD5B80BFD882580 |
| FileId | 0x000000000000000000020000001b42ff，部署前后保持 |
| 硬链接 | 4 条，涵盖原神／崩铁／绝区零各自缓存路径及 local/F6-ASI |
| 保护项 | 部署前即时采集 16 项 SHA，部署后全部保持 |
| .next | 无 |
| 游戏加载／画面／性能 | 新 DLL 尚待用户手动新局验收 |

部署回执位于 build/taa-regression-20261117/delivery/deployment-verified.json；外部桥保持当前 D970EADB…，已有 F036 NR／预览修复随 D7E 基线保留。

## 两局真实证据

固定材料位于 build/taa-regression-20261117/intake-20261116T165357968Z/，汇总及日志 SHA 位于 runtime-evidence-summary.json。日志绑定各自 PID、局开始时间及配置路径；磁盘安装 SHA 与进程内已加载字节仍是不同证据，不将旧日志当作本次新 DLL 的加载证明。

| 游戏 | 真实局 | ready 候选 | selection | TAA evaluate | consumer delivered |
|---|---|---|---:|---:|---:|
| 绝区零 | PID57012，00:50:05 起 | PS:B12FF59247A26796 | 3 | 0 | 0 |
| 崩铁 | PID57688，00:52:08 起 | PS:0835130E06208EA4 | 4 | 0 | 0 |

两局确实出现过可执行输入分析结果，但旧路线停在“Current TAA inputs frozen; waiting for this frame's upscale consumer”。候选 ready 不能代替实际 SR 输出。

绝区零 B12 的目标与输入为 **2544×1584**，screen 为 **2560×1600**。D7E 仅凭 screen 更大便跳过同尺寸 Finish，强制进入等待；其 fullscreen VS 不是已支持的 post consumer 契约，因此永远没有交付。把相机 producer 的认证复用为 consumer 认证也不成立。

崩铁的目标与输入为 **1536×960**。本局能看到已支持 post shader 的存在，但没有记录足够的同帧资源／几何链，因此不能仅从 shader 名单断言游戏实际放大路径已认证。另有确定代码缺陷：任何 Dispatch／DispatchIndirect 都用空 resource 取消全部 pending，之前没有取消原因日志。

00:51:29 绝区零记录 copy-reader-fence-invalid、completed=UINT64_MAX、DX11 removed=887A0006，随后 00:51:32 出现 C0000005。只读解析 dump 得到异常位于 d3d11.dll + 0x171FEB；没有足够证据确定挂起或 AV 根因。TAA 未执行早于这次挂起。失败 Present 后旧 owner 没有推进，后续多个 producer 累加不能当作正常同帧多相机证据。

## 实现

- Profile 明确 TaaTarget 与 ObserveUpscale 输出路线。绝区零专用 B12 保持当前目标；通用自动 recipe 可以观察更大 consumer。屏幕尺寸本身不授权延后 SR。
- 未学到完整链时，先完成当前目标 SR 回写，再观察程序、资源 lineage、typed view、整图覆盖和几何。观察路径不复制 post 常量、VB 或辅助纹理；几何读回保留自身真实 EVENT。
- 只有物理较大 consumer draw 返回后才记住下一帧调度提示。提示不复用上一帧资源或输出；每一延后帧仍重新认证完整链。下一 Present 还未交付则撤销提示，恢复当前目标 SR。
- compute 仅按实际 CS UAV 写入资源失效相关 lineage，无关写入不会取消整链。不透明 command list、GIMI consumed 或无法确定的写入继续撤销，并记录有界原因／程序／资源和几何拒绝信息。
- 失败 source Present 撤销 CPU 观察权限及待处理链，但保留旧 context 身份用于下一次 owner 比较；不同设备恢复时正常送旧 Session 进入 retiring。GenericDepth 内部的 SourceEpoch guard 覆盖源准备失败及设备描述失败等提前返回；外层 guard 覆盖在公共回调之前的互操作失败。两者都不把撤销权限当作 GPU 已完成。
- provider 输出尺寸变化在 Pass::Resolve 改写输出纹理及准备 guide 之前识别，保留旧输出 identity，先经原 pass／chain EVENT 与 provider 的真实退休条件，再创建新会话。Evaluate 保留布局兜底检查。

13 项源码／fixture／runner 相对 D7E 保存点发生变化；14 项 owned 清单中 TaaAutomaticWarpTests.cpp 保持基线字节。没有放宽 unknown、当前 owner、motion、投影、覆盖或 queue／fence 准入；没有增加内置 SR 对象池。

## 验证及失败记录

Release 最终构建 exit0，build-regression-v2.log 记录编译器结果、产物大小和 mtime；存在原有 C4744／LNK4098 等警告。最终产物 SHA 与全部通过宿主回执一致。

| 验证 | 结果 |
|---|---|
| 定向公共回归 | TaaSourceOutput 48、TaaAutomaticWarp 584、TaaProjectionJitter 49、TaaShaderAnalysis 54、TaaConsumerWarp 212、TaaPassWarp 9725，共 10672 检查；FeatureTransition 7 组通过 |
| 最终实际 DLL，DX11-w-DX12 | 9／9 |
| 最终实际 DLL，原生 DX11 | 8／8 |
| 旧 D7E 负控 | auto-packed-gap 按预期失败：有效 B12 下实际像素等于原生像素，未替换 |
| 完整公共 runner | 未宣称全套通过；历史 HEAD 基线 shared FG 脚本 ValueError: substring not found 尚未解决 |

最终宿主统一使用普通硬件设备，没有启用 D3D11 debug flag，也没有通过重复失败测试取代原失败记录。17 项覆盖：packed 的 16 像素 screen gap、普通自动 TAA 的较大 screen、同尺寸 post 回放后全尺寸消费者、无关 compute、opaque command list、packed CB1 范围及恢复、源 NR。DX11-w-DX12 额外覆盖 SR→Present NR→SR。

SR／NR 往返的旧断言要求低目标从头到尾均保留原色。新设计在重新学习链的阶段会先完成同尺寸 SR，本轮实测为 66 检查帧中 **1 帧当前 SR＋65 帧原低 TAA、66 帧辅助 history 保持**。fixture 已按明确阶段校验：只有切回后的六帧学习窗口允许当前目标 SR，切换前和恢复稳定后分别要求 **18／18 帧**连续全尺寸输出。修订断言后的独立回执为 host-final-source-return/；初次断言失败保留在 host-final-dlss12/，没有覆盖它。

v1 的两个后端在首次布局重建后的 readback Map 复现 887A0005，device reason=887A0006；单独 debug-layer 宿主通过。它发生在下一次 Present／provider Release 之前，因此没有把 provider 释放称为根因。提前布局检查后的 v2 在普通设备串行及最终完整宿主均通过；这证明当前验证结果，不证明绝区零真实局挂起已解决。

只读子智能体独立复核了真实局、consumer 命令边界及布局退休，并指出本轮新引入的 owner identity 丢失和公共 OnPresent 提前返回问题，已由主会话修正。换设备恢复的权限与退休语义已做静态调用链复核；本轮未构造游戏设备丢失来宣称实机恢复通过。

## 保存点与继续验收

- 修改前：build/taa-regression-20261117/source-before/。
- 最终源码：build/taa-regression-20261117/source-final/files/，1895 项输入；manifest.json 记录相对 D7E 的 SHA 差异，owned 文件与工作树逐项一致。
- 最终 DLL：build/taa-regression-20261117/delivery/product-final/OptiScaler.dll。
- 最终实际宿主汇总：build/taa-regression-20261117/validation-final.json。
- 两个后端：host-final-dlss12/（除 source-return 的首次旧断言失败）、host-final-source-return/（替代该断言结果）、host-final-native/。

下一步由用户手动重开游戏，沿原配置进入大世界。先核当局 PID／加载路径，再看 TAA evaluate 的当前输出或 consumer delivered；崩铁 0.6 要单独核实际 render→output 尺寸与清晰度，NR 深度／运动应绑定当局已接受源。绝区零先核 B12 当前目标回写与画面，再观察投影拒绝、是否还有 copy fence fault。构建、部署与宿主已完成；真实游戏 TAA、NR guides、画面及性能验收仍开放。
