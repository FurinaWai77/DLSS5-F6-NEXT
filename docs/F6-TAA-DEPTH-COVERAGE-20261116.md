# 星铁 TAA 实际深度覆盖判定（2026-11-16）

> PID31040 后续验收：用户已确认本版星铁TAA成功，最后采样9900次当前输出回写；性能证据及优化建议见[只读审计](F6-TAA-PERFORMANCE-20261116.md)。下述“尚无验收”为原交付时点记录。

针对用户手动测试 PID38396 仍无可用候选，已修正无 DSV / 无条件比较被误拒绝的路径，并补齐实际深度/模板状态取证。最终 DLL **2C6A1530FC494A680EA58909DC4E0E08844125D5735AB57BD2E6B9CE6C7986A7** 已于 **15:28:37 +08:00** 原位覆盖既有 local/F6-ASI。**尚无该最终 DLL 的游戏新局、真实 SR 回写、画面或性能验收。**

## 本局证据

- 用户手动启动/测试/退出；会话为 `log/sessions/20261116-144231_StarRail_38396`，日志始于 2026-11-16 14:42:29.997 +08:00。本报告中的当地时间均为日志 UTC+08，未二次加时区。
- 原日志 **3,695,698 B**，SHA256 **F63262B0B7A360B3C3ECA3872488CBE270BE6E29610D55090E793204D8FA416E**。复制前/复制件/复制后哈希相同；993 份 shader/metadata/binary 文件及清单固定在 `build/taa-starrail-run-38396-20261116/`。
- **116 candidate / 116 analysis / 0 TAA ready / 0 selection / 0 evaluate**。其他日志中的 ready=true 不属于 TAA readiness。
- 实际 `TAA projection jitter` 记录 **16** 条，持续到 owner_frame=4500，超过诊断 35 秒窗口。上一轮每帧来源在本局持续输出；本次已确认的主拒绝为 **PS0835130E06208EA4: depth/stencil-tested TAA draw**。
- 主 resolve 的 29 份 temporal 记录有 RTV、无 ds0。旧采集函数除 null 外，对无法转换的资源也可能不写行，故这只是无 DSV 的强线索，未取得本局完整 DS descriptor。motion PS137B 的 ALWAYS/write-mask0 也不冒作 resolve 的状态。
- 本局取证时安装磁盘仍为上一轮 **4E48CC0D…**；loaded-memory SHA **UNKNOWN**。配置保持 Replace / dlss_12，用户 NR/FG 已开启，未替用户修改。

## 实现与边界

1. 新 `TaaDepthStencilDx11.h` 将实际 attachment 与当前完整 state 组成快照；默认 state 按 D3D11 默认 descriptor 展开。Probe/Begin 每次从实际 OM 读取，不解析日志授权，也不按 shader 或上一帧缓存覆盖结论。
2. 无 DSV 时，启用/default 的深度/模板状态不能筛选像素；有 DSV 时只接受 depth disabled/ALWAYS 且 stencil disabled/双面 ALWAYS。LESS/EQUAL/NEVER 等比较仍拒绝；read-only 和零写掩码不能授权。
3. 原 draw 保持执行一次，拥有深度/模板写入和辅助 MRT/history；SR 成功只回写本调用的当前颜色。未增加 masked redraw、旧帧回用、额外对象池或生产 GPU 同步读回，实际 event/owner queue/fence 退休不变。
4. temporal/raster 诊断共用同一状态快照，记录显式 dsv_bound/valid/texture2d、资源/view/subresource/flags、default state、完整深度/模板 descriptor/ref 与覆盖分类；沿用既有有界 burst，无每帧全量新增输出。
5. 修正候选原因限频：旧代码比较上一个 draw 的 reason，早期变化稳定后会永久漏报。现改为比较最后实际发布的 reason/ready，保留 300 帧限频并最终发布待报变化；选择/生命周期不依赖这些日志字段。
6. 公共 SR/NR/FG 与 Vulkan/DX12 等路径没有改动接口；本轮不以完整 Release 编译代替全部后端运行验收。现有 fullscreen/shader coverage 的通用证明限制仍独立存在。

## 验证

| 范围 | 最终结果 |
|---|---|
| 自动解析、选择、证据与诊断状态 WARP | **224** 项通过，含新增 7 项限频状态回归 |
| 投影 math/current-frame/source/transaction | **45** 项；回放本 PID38396 精确 shader/矩阵后 **141** 项，30 known / 1 unknown |
| Shader 分析 | **46** 项；真实 PS0835 DXBC 回归 **50** 项 |
| Pass 实际 WARP | **9,725** 项：每像素颜色/辅助覆盖，原深度/模板副作用，当前输入冻结、状态恢复和实际 event 退休；D3D11 ERROR/CORRUPTION 为 0 |
| 最终实际 DLL DX11-w-DX12 | **29/29**；新无 DSV default/enabled、bound ALWAYS 三正例各 18 帧 SR，bound read-only LESS 320 帧原画 / 0 SR；原 timed 正例 91 帧 SR |
| 最终实际 DLL native DX11 | **27/27**；同上 DS 四例、原 projection 四负例及基础回归；未重测已知 native vendor Shutdown1 历史失败 |
| 实际 DLL 诊断内容 | 两后端四新例各 **8** 份同候选 temporal 元数据，显式绑定/默认状态/覆盖分类/完整双面模板一致；LESS 日志明确 depth-tested 拒绝 |
| 旧 DLL 负控 | 旧安装 4E48… 对 no-DSV default/enabled 两正例各 **18 原画 / 0 SR**，像素断言按预期失败，无异常超时；区别于供应商崩溃 |
| 公共 runner 共享尾部 | 本轮一次通过，包括 hook writeback、FG/interop 退休、CPU ownership 等；其中故意旧 Map 顺序的 FAIL 为预期负控，不计产品失败。没有运行全部公共 SuiteName |

实际 DLL 宿主使用真实 vendor SR，fixture NR/FG 关闭；不能外推用户已开启 NR/FG 的游戏组合。早期中间 DLL E13A… 与失败记录保留：只读 DSV 夹具误用 Clear，已改创建时初始化；之后像素通过但揭示旧限频原因漏报，最终 2C6A… 修正后完整重跑通过。副作用审阅发现 REPLACE 幂等盲点，已改 INCR_SAT，验证 0→1/1→2，能检测重复执行。投影回放日志的历史固定 PID54276 标签已改打印输入路径，未改变数学。

## 构建、源码和部署

- 最终 `build.ps1` / Release x64，MSBuild **exit 0 / 39 秒**。DLL **33,011,200 B**，mtime UTC **2026-11-16T07:23:11.2363497Z**，固定产物 `build/taa-starrail-run-38396-20261116/fix/artifact-final/OptiScaler.dll`；SHA 如上。编译与已有链接告警完整保留于 msbuild-final.log。
- 共享 dirty 树保存源码/patch/status，不作隔离提交声明、不 reset 其他并行工作；保留上一轮投影输入、并行原神真实释放修复和 BeforeSR 代码。1,722 项构建输入前后只有生成 resource_build_date.h 改变；最终生成头已固定，构建后到部署前 **0 漂移**。
- `Deploy-F6.ps1 -BuildId local/F6-ASI` 返回 **DEPLOYED_IN_PLACE**，目标仍为既有 `D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/OptiScaler/local/F6-ASI/OptiScaler.dll`。FileId **0x000000000000000000020000001b42ff** 与 **4** 硬链接不变，各别名同 SHA，无 .next。
- 部署前重新采集的 **12** 项保护文件 SHA 全保持，包括 Rocket、profiles、Opti INI、ReShade core、ASI 和桥 INI；未创建新 Opti 包/runtime、未操作游戏或修改用户选择。
- 部署脚本 stdout 是 JSON 文本，首次包装层误按对象读取而报空 Status；实际部署已成功。随后解析原输出为对象并独立核对磁盘、链接和保护 SHA，deployment-verified.json 的 Errors=[]，未重复部署。

## 回执与下一局

汇总 `build/taa-starrail-run-38396-20261116/receipt.json`；完整构建、输入快照、前后部署状态、实际 DLL 各例和旧控、coverage-evidence.json 均在本局 fix/。正式最终测试只认 `tests-final/` 和 `artifact-final/`；旧中间失败未覆盖。只读审阅结果见 fix/analysis-review.md。

下一次由用户手动按原选择重开。读取当局 PID/加载身份，先核对 PS0835 实际 dsv_bound/default/descriptor 与 ds_coverage，再看 ready/selection/evaluate/current output；若还有拒绝，按最终发布 reason 与同帧证据继续。无候选/无 SR 本局仍记失败，新 DLL 的游戏画面、性能及 NR/FG 组合均未验收。

参考 API：[OMSetRenderTargets](https://learn.microsoft.com/windows/win32/api/d3d11/nf-d3d11-id3d11devicecontext-omsetrendertargets)、[官方无 depth stencil 绑定示例](https://learn.microsoft.com/windows/uwp/gaming/setting-up-directx-resources#instructions)。API 说明结合实际 WARP/硬件回归使用，不以文档推断本游戏绑定。
