# 崩铁全尺寸 SR 与绝区零 TAA（2026-11-17）

> 后续状态：用户在 PID57012／PID57688 的实测仍未得到 TAA 输出。本报告的 D7E 部署与宿主结果属于历史时点；最新修订及其验收边界见 [TAA 等待链回归修复](F6-TAA-REGRESSION-20261117.md)。

## 当前交付

2026-11-17 00:37 +08 已通过既有 `tools/runtime/Deploy-F6.ps1` 原位部署到 `local/F6-ASI`，状态 **DEPLOYED_IN_PLACE**。本轮安装身份如下：

- 目标：`D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/OptiScaler/local/F6-ASI/OptiScaler.dll`。
- SHA256：`D7E492665ACD7A005DF7B4C4B76B66AD57E61904D3AE62847AD5B80BFD882580`；33,145,344 B；构建产物 mtime UTC 为 `2026-11-16T16:30:02.2650151Z`。
- FileId：`0x000000000000000000020000001b42ff`；四条硬链接保持；没有 `.next`。
- 16 项即时保护 SHA 保持，包括用户配置、profiles、ASI、外部桥及既有工具。桥当前 D970EADB…；未切换构建、改数据库、配置或操作游戏。
- 上一安装 F036E363…的 NR／预览源码已合入本轮独立构建，未用早期 TAA 产物覆盖并行修复。

## 崩铁 0.6 模糊的已知链路与本次实现

此前真实采样的渲染尺寸为1536×960、屏幕输出2560×1600。旧路线在1536×960执行同尺寸 DLAA，再由游戏放大；该路径即使有SR成功回写，也不能证明已按屏幕尺寸重建。本次新增最终consumer交付：保留原低尺寸TAA及history/MRT/深度模板副作用，冻结当前颜色、深度、原生运动、jitter、真实shader、常量范围及必要的几何/辅助输入，沿已认证后处理资源关系追踪到真实较大RTV与完整viewport，再运行全尺寸SR并逐节点重放后处理，供原最终draw读取，draw结束恢复状态及封存EVENT。

完整屏幕覆盖以真实VB/IB字节证明，未知写入撤销资源关系；不使用上一帧颜色。typed-view／UNORM／sRGB编码按节点保持，必要时使用同格式族sidecar，不修改NGX输出typed身份。全尺寸重放仍使用SR/NR/FG原有后端和实际退休条件。

首Present中的context实现切换曾使已知静态VB镜像失效。现在初始化阶段提前安装写入覆盖，并在失效时对小型、已观测初始内容且从未发生目标写入的静态VB/IB做异步恢复：GPU复制、独立EVENT完成、非等待Map、复核device/source/epoch/revision后才发布。常态镜像命中不做回读；动态、共享、UAV/SO及明确写入过的buffer不借此重新获得资格。opaque command-list提交期间拒绝恢复，嵌套提交和protected-context异线程写入均有负测。不用CPU等待或扩池掩盖断链。

## 绝区零的真实输入契约

基于PID46068的实际AE/B12着色器和常量建立专用recipe：AE producer为 `AE2AA729C623837A`／`98109168E808BC85`，B12 resolve为 `B12FF59247A26796`。验证当前相机及双向逆矩阵、reverse-Z与near/far、投影差推导的render-pixel jitter，并与同owner B12常量交叉检查；解码format24的signed-square packed motion，按五tap最大深度选择运动。CB范围、reset、alias或当前帧条件不成立时保留游戏原TAA，拒绝原因限频记录。

离线原始材料中的24份AE相机数值和23份同owner B12 jitter门已验证。这是已捕获shader身份的实现，未知程序不会自动套用。

## 最终候选验证

最终固定DLL为 `build/taa-fullsize-zzz-20261116/delivery/product-final/OptiScaler.dll`，与安装SHA一致。

- Release构建exit 0，34秒；有LNK4098默认CRT库冲突警告，未宣称零警告。
- 最终定向回归：TaaSourceOutput 48、TaaAutomaticWarp 584、TaaProjectionJitter 49、TaaShaderAnalysis 54、TaaConsumerWarp 189、TaaPassWarp 9725检查通过，FeatureTransition 7组通过。含GPU静态几何恢复、过期拒绝、异线程写入窗口、嵌套提交、typed/sRGB与退休负测。
- 最终DLL真实宿主：DX11 native 4/4、DX11-w-DX12 5/5。两后端全尺寸case均验证256→427、18帧实际consumer交付及原低尺寸TAA副作用；AE/B12正常范围与错误后恢复、source NR像素均通过。
- DX11-w-DX12的SR/NR往返case PID53460：源尺寸→fresh Present model→回源，前后各18帧像素通过，保留66帧原TAA，两个源generation的实际NR写入及模型退休由日志/runner核验。
- native后端本次未跑source-return；该路线已有vendor Shutdown AV边界，9例结果不表示所有切换/关闭组合已通过。
- Map/Unmap实际hook检查与旧顺序负控各exit 0；负控内的 `FAIL jitter mirror...` 为预期检测旧缺陷，不是正例失败。
- 完整公共runner曾执行到shared静态段，`check-dlssg-options-wiring.py` 从父仓库HEAD提取旧baseline，缺少对应函数签名，报 `ValueError: substring not found`。因此**没有完整公共回归全通过结论**。最终定向runner显式跳过shared，其范围按上述结果记录；未修改无关FG代码来绕过该限制。

## 来源、保存点与证据

- 当前F036基线：`build/nr-temporal-preview-20261116/source-final/delivery-inputs-before.json` 及其 `files/`，不是较早的build-inputs-final。
- 本轮最终源码保存点：`build/taa-fullsize-zzz-20261116/source-final/files/`，1894项；`source-final/manifest.json`逐项SHA关联最终DLL。基线差异仅本轮owned产品/测试/runner，缺失的旧 `Test-F6EvalReceipt.ps1` 仅测试工具，未覆盖并行新版。31项owned文件与当前工作树一致。
- 构建：`build-static-recovery-final-v2.log`；定向：`targeted-static-recovery-final-v2.log`。
- 最终宿主：`host-delivery-final-native/`、`host-delivery-final-dlss12/` 的各case receipt.json；合并：`delivery/host-tests-final.json`。
- 部署：`delivery/deployment-verified.json`，含前后FileId／硬链接／16项即时保护SHA；冻结artifact及部署输入位于 `delivery/`。
- 几何恢复与consumer等已由本会话只读子智能体独立复核，核心修改由主会话集成。

## 游戏验收仍待完成

本次宿主与部署不证明真实游戏新局已加载该DLL，也不证明画面、NR深度/运动、残影或性能改善。由用户手动退出再重开崩铁，在当前0.6精度和大世界确认：当局输入与输出尺寸、最终consumer交付、NR当前帧深度/运动以及SR Apply后回源。绝区零同样需新局确认AE/B12条件、TAA候选与实际重建画面。记录当局PID、加载身份、日志和用户观察后才能分别验收。FG/HUDless/计时及其他已知问题保留。
