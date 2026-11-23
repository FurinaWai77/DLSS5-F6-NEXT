# TAA：绝区零全尺寸交付、NR guides 与反馈颜色契约（2026-11-17）

状态：F6 主会话已完成统一合版与**原位部署**（2026-11-17 12:04 +08）。最终 DLL 为 4E8D796F…／33,251,328 B，10/10 实际宿主通过，FileId／四条硬链接／五项保护配置身份保持，无 .next。本线独立读回安装文件 SHA256 一致；新局加载及画面验收仍待用户手动完成。

## 用户反馈和当局证据

- 崩铁：用户确认此前 0.6 精度 TAA→DLSS 成功、FG 正常；Auto HDR 色块和细节持续反馈仍有问题，NR 深度／运动正确性未确认。
- 绝区零：低精度 DLSS 与 FG 是否运行未确认；FG 深度预览无显示、NR 无法运行。
- 固定崩铁日志：`build/hdr-feedback-starrail-20261117/intake/OptiScaler-48772.log`；session `20261117-094655_StarRail_48772`。有 1536×960→2560×1600 当前 consumer 交付。后段出现 key48 误拒和 MVScale=0.6。26 个限频反馈样本中 4 个有效、22 个 aggregate missing；不能把全部 missing 归为曝光。用户后段切过 Linear/PQ，不能全部算 Auto。
- 固定绝区零日志：`build/hdr-feedback-starrail-20261117/intake/OptiScaler-38560.log`；session `20261117-100154_ZenlessZoneZero_38560`，SHA256 `50DC1F6E4BFD0A1B44CA294810E7FA1DD3BEEAABB73E821E4BC373235C745B1A`。前半段有 TAA 当前输出、NR 写回和 FG tag/dispatch；render=output2544×1584、swap2560×1600，不能证明低精度重建。
- 绝区零原 packed recipe 没有开启 consumer 观察，因此不能解释为已经观察到 consumer 后被拒绝。owner_frame5400 起投影校验失败，NR/FG 随后失去当前输入，后续深度预览 attempts=0。此段没有 CB 快照；新代码补分项诊断，不放宽矩阵阈值。
- 绝区零早期 16 份 AE producer CB 快照的原数值门 16/16 通过，不能代表 5400 后的数据。SDK 接受 FG 请求也不等于生成帧已显示。

## 修改

1. **packed TAA 按真实最终尺寸交付。** 自动 packed recipe 使用 ObserveUpscale。真实当前 consumer 通过完整资格检查后才改变重建尺寸。新支持完整 FNV `98109168E808BC85`、496 B 的 SV_VertexID 全屏 VS；SHA256 `6D442FE2CDF61244565B74849DD66F6B7CDDE84F4CB90929E665060D95769FED`。按实际 first+i 计算顶点，并继续使用原 topology/culling/clip/面积覆盖检查。未知 VS、indexed、越界、部分覆盖、viewport/scissor/DS/blend/predicate 等拒绝条件保持。
2. **NR 坐标契约和 0.6 MV。** 统一 GuideCoordinates::MakeKey；深度／运动已对齐的 bit16/32 不再被低三位重建误拒。native 当前声明与 retained 自有 mapping 仍区分，未知位及矛盾的翻转／反号声明继续拒绝。工作像素单位 MV 不再重复乘渲染比例。实际 1536×960 guides、2560×1600 picture 的非均匀有符号 MV、DeviceZ、jitter 已覆盖。
3. **Auto 明确未知 transfer。** 新 Unspecified=0 保留源 signal；flagKnown=false 时不依据合成 HDR bit 猜测线性 HDR。真实声明及用户 override 保留。此修复不能单独证明崩铁色块根因。
4. **Deferred Before/After 固定颜色契约。** Pending 保存 finishedPicture/sceneLinear，After 使用前半段值。需要 scene decode 的 FinishedPicture residual 在 transfer 未知时恢复并不 arm。Before 后 UI/flags/epoch 改变、身份错误、单次消费及失败恢复均有执行 seam。
5. **普通 passthrough 反馈历史忽略未参与像素变换的 meter 参数。** 独立 SourceOutput、非 before/native-pre-SR/finished/spatial、compare/debug=0、非 linearHdr 且编码域匹配时，只规范化历史 key 的 encode 常量副本；不修改 GPU 常量、dispatch 或用户配置。保留 producer PreExposure、ReversibleMode、InputEncoding，以及 unknown/declared/forced 域身份。真实 HDR/GPU 曝光继续原 exact gate，legacy 跳模路径没有放宽。
6. **诊断和可重复回归。** packed projection 记录具体数值拒因与 frame/epoch/CB serial；反馈 missing 分为 11 项。NrDeferredContract 接入公共入口，NrLayerLookWarp 默认执行曝光历史子集。

## 构建、保存点和合版

- 隔离候选：`build/taa-zzz-feedback-20261117/integrated/`。以已部署 EE231043 冻结源为基线，保留 D78D 私有 DXGI 边界和 native RenderOwnerScope。没有直接构建 root 的其他 WIP。
- DLL：`integrated/build/out/OptiScaler.dll`，33,237,504 B，mtime UTC `2026-11-17T03:02:05.389Z`；SHA256 `4A0BCA76782FACB71F0EE7BA32E53999FB7DF9637581D2C76952D9781CEAFD4D`。`build-v2.log` 记录 MSBuild exit0；保留 C4744 和 LNK4098 警告。
- 最终源码：`source-final/manifest.json` SHA256 `E2A6F119FA4A724764EB6395E133456649BA00EF0F4EF5682D4675EB827D2851`。1916 项源、37 静态库、2 生成 header，共 1955 项逐项比较零漂移。生产修改早于候选构建；之后只修改测试 seam 和回归注册，没有修改生产二进制。
- 合版差异：`delta/manifest.json`、`delta/base/`、`delta/files/`，共 28 项；`delta/changes.patch` SHA256 `596FE4F5080C30B4C0AACA262A8F91165E1BEDBD4A10F6C8541F12BF0CE5881E`。交付时这些 root 文件仍均为 EE 基线；应用前须再核对并行修改。生成 resource_build_* 不作为合版差异。
- 验证总表：`verification.json`。F6 主会话 `01a1e26e-6213-7b03-8727-89c6f9588e8a` 已完成统一构建与原位部署；本线独立读回复核。
- 本线未修改启动器选择、profiles、配置或数据库，也未启动、停止或操作游戏。

## 验证结果

以下路径均相对 `build/taa-zzz-feedback-20261117/`。

| 验证 | 结果与证据 |
|---|---|
| 同一候选实际 DLL 宿主 | 8/8 通过；`host-v2-interop`、`host-v2-native`、`host-v2-packed-nr`、`host-v2-continuity`、`host-v2-source-return` 的 receipt.json 绑定 SHA/PID |
| ZZZ packed 放大 | native/interop 均完成256→427、18暖帧当前最终像素和 physical_returned=true；恢复场景 changed41/rejected40/recovered31，MRT1分类副作用保持 |
| packed + Source NR | PID84788，hasDepth=true、modelMvScale=1,1、canonical-recorded、模型调用成功、反馈记录／发布及放大交付均命中；不等于模型深度和运动的视觉正确性 |
| 崩铁连续性 | current-target 和 fullsize 两种空窗／恢复均通过，66检查帧，稳定最终 feature handle；Source→Present当前颜色→Source 也通过 |
| 捕获程序 GPU oracle | 真9810 VS +五种PS，40组／3383检查、最大像素误差0；`procedural-gpu-v1.log` |
| NR历史与0.6 guides GPU | 8433检查零失败，含 rolling-reference／adjacent-raw mutation负控；`gpu-contracts-v1.log` |
| 色彩时序 seam | 87检查，提取生产 Pending、Before颜色到arm尾段及完整After，外部GPU/SDK operand为fake；`deferred-v4.log` |
| 注册后的公共入口 | NrDeferredContract 87 + NrLayerLookWarp 688检查零失败；`registered-regressions.log` |
| 曝光历史 GPU 子集 | Mode0/1/2/14，264检查；encoding0/3、reversible0/1/2、曝光纹理0/NaN/Inf等变化不改变该受限域像素及key；域、producer preExposure及ReversibleMode变化仍使key改变 |
| 公共定向 | selection584、shader58／真实shader70、consumer296、pass9727、scene guide366、depth79、DetailHistoryRuntime20场景等通过；完整 shared regression 明确跳过 |

负控不能省略结论边界：旧首版 DLL（24D32245…）的 packed 宿主像素自身 exit0，但没有全尺寸 consumer delivery，runner 正确拒绝；这正好区分低尺寸 SR 再放大与最终尺寸 SR。旧 EE DeferredSr 在同一 seam 中可编译，运行到第16检查失败，命中 Before/After 颜色选择漂移。

## 仍待验收

- 合版4E8D已原位部署并独立读回确认；新局加载身份仍待绑定。当前报告中的4A0B是本线集成前候选身份。
- 绝区零低精度最终清晰度、FG实际显示、NR和深度／运动预览；新局若仍断链，读取新增 projection reason 和 consumer_link 后定位。未知 PS 或其他 VertexID VS 不自动取得9810契约。
- 崩铁 Auto HDR 色块和细节持续反馈画质；22项 aggregate missing 不能全部按曝光归因。新曝光契约没有扩展到真线性HDR/GPU自动曝光。
- 深度数值、运动方向、遮挡处反馈、FG残影以及性能仍需用户手动游戏验收。没有新GPU性能结论，没有Vulkan游戏验收。

本轮只读 Sol high 子智能体完成真实 procedural VS 证明设计、反馈 seam 方案和最终生产变化独立复核；核心修改由本主会话核实并集成。

独立追加复核：新建只读 Sol high 审计六个 manifest 匹配的关键文件，未发现 packed／ObserveUpscale／fullsize 必然切断当前 depth/MV→FG 的确定 P1/P2。fullsize 解码和 Evaluate 使用同一 Pass 冻结输入；FG 验证当前 prepared ordinal、两项 guide identity，预览启用时 DX11 保留 owned recording。SourceNR 仍需当前输出 receipt。旧 frame5400 后缺 producer 不能用于证明下游 join 缺陷；实际 FG 生成／显示和预览视觉仍待游戏验证。

## 最终合版部署回执（2026-11-17 12:04 +08）

- F6 主会话完成统一 Release、定向回归和10/10实际DLL宿主。最终SHA256 `4E8D796F3C503A80578ECAB01BC447C5A535AB8D1E48CCD013CA96BB8380C408`，33,251,328 B；本线12项生产源码与封版逐项一致。
- 已原位部署 `D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/OptiScaler/local/F6-ASI/OptiScaler.dll`；保留原FileId和原神／崩铁／绝区零runtime四条硬链接，5项用户状态／配置SHA一致，无.next。
- 统一构建证据位于 `build/f6-monitor-reflex-en-20261117/`：`build-final-result.json`、`source-final/`、`host-final-results.json`、`deployment.json`、`deployment-verification.json`；本线读回确认 `build/taa-zzz-feedback-20261117/main-final-delivery.json`。
- 新局的加载内存SHA、实际FG生成／显示、Auto HDR画面、NR深度／运动和反馈视觉仍待用户手动验收。上文4A0B仅为本线集成前候选，不是当前已部署最终身份。
