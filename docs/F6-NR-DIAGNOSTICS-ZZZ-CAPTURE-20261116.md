# 崩铁 NR 诊断与绝区零采集修复（2026-11-16）

## 交付身份

2026-11-16 **19:29:40 +08:00**，通过既有 `Deploy-F6.ps1 -BuildId local/F6-ASI` 原位部署。最终 DLL SHA256 **4512362E538EFB152A1AF0F55C540369C8B4847E3DEE4E4F6FCA83C978488D1A**，33,043,968 B，mtime UTC `2026-11-16T11:27:39.2018350Z`。

目标为 `D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/OptiScaler/local/F6-ASI/OptiScaler.dll`。FileId `0x000000000000000000020000001b42ff` 和4条硬链接保持；12项即时保护文件SHA保持，无 `.next`。没有更改用户NR开关、启动器选择、profiles、数据库、ASI或桥，也没有操作游戏。安装字节核对不代表游戏已加载本版。

固定证据根为 `build/taa-new-runs-20261116/`，本轮交付以 `delivery/product-final/OptiScaler.dll` 和 `delivery/receipt.json` 为准。`delivery/OptiScaler.dll` 是未部署的中间产物，不能用作最终身份。共享 `build/out/OptiScaler.dll` 后续已被其他构建更新，也不能替代本轮固定产物。

## 崩铁 PID1704：本局模型没有开启

会话 `20261116-190511_StarRail_1704`，完整日志固定于 `starrail-1704/OptiScaler.log`，SHA256 `5038424C5E36212EFAA0095E06259825F8B1C90DD9C699C1C0A354891C0D5D00`。

第2401–2403行分别明确记录 `enabled: false`、`DLSS-NR did not run: it is switched off` 和 `NR is switched off.`。冻结配置为 `[DlssNr] Enabled=auto`，其默认值为false；实际执行在guides观测和模型Dispatch前退出。这局TAA末次3300次匹配、尝试和当前输出均成功回写，但这不能证明NR执行。

14条source NR收据为 `written=false mutation=1`；此处1表示 `Original`，不能解读为颜色已修改。截图中NR与持续反馈的source0/Unknown来自尚无观测，旧界面却把资源present的初始false写成“缺失”。FG的source1118和运动/深度是独立消费者数据，不能作为NR运行证据。

因此，本局能确认的是NR关闭及显示误导，不能据此确认开启NR后存在新的guides断链。此前源尺寸NR修复仍保留，未以显示修正代替实际模型输入验证。

## 诊断显示修正

`GuideDiagnostics::Display` 只负责将已有观测投影为关闭、尚未观测、已有观测三种展示状态；不改变资源准入、快照发布或GPU执行。

- NR关闭时显示“已关闭／未运行”，隐藏保留快照的当前准入结论。
- 尚无观测时不显示深度/运动“缺失”；已有观测才报告实际资源状态。
- 持续细节反馈同时检查 `DlssNrDetailReuse || DlssNrPresentedTemporalDetail`，两个独立开关均关闭时显示关闭。
- 完成记录明确标为“上次完成”；不清除历史，FG显示不受NR开关影响。

主要源码为 `OptiScaler/runtime/GuideDiagnostics.h`、`OptiScaler/menu/GuideDiagnosticsMenu.cpp` 及对应CPU测试。中文菜单源码保持UTF-8 BOM和CRLF。

## 绝区零 PID31108：采集漏洞与支持边界

完整日志固定于 `zzz-31108/OptiScaler.log`，SHA256 `F538AA9B8318B4F19A7E19D60CA1C82BBC544860CEB98B6937E01B4F9D77F25D`。本局84个candidate/analysis，0 ready、0 selection、0 evaluate。B12首次出现后日志仅持续约1.695秒、91次interop Present，没有达到5秒checkpoint。

唯一temporal样本位于owner frame493：CB0 captured2688、known0、observedfalse、write serial0、epoch0。5376字节binary包含payload及mask，其全零不能当成真实常量为零。本局没有raster目录。常量在首次Snapshot才开始Observe，无法恢复此前CPU写入。

旧公共8个owner帧窗口可被无关draw提前消耗，匹配场景producer出现时已失去采样机会。这是确定的采集漏洞；现有证据不能证明它是本局没有raster文件的唯一原因。

修复把wall-clock窗口与候选/实际shader pair采样预算分离：

- 保留35秒初始总窗口和0/5/15/30秒checkpoint；每个候选或pair在每个checkpoint最多尝试16个不同owner帧，最多导出8份。
- 首份全unknown样本保留；后续全unknown仅在预算内重试，不重复导出零mask。观测到实际CPU写入后立即采样，无需等待下个checkpoint。
- 无关draw不再耗尽另一个producer的帧机会；已耗尽pair重绑在任何priority/active/eviction变更前拒绝，避免误淘汰其他pair。
- 保留两次各2秒的extent补采、累计字节及异步队列上限；增加owner、目标、shader、预算、unknown、队列和完成等限频诊断。

主要源码为 `OptiScaler/inputs/taa/TaaTemporalEvidenceDx11.h`、`TaaInputDx11.cpp` 及实际DLL宿主/测试入口。没有更改TAA替换准入、原Draw/MRT/history/DS副作用或queue/fence退休条件。

真实B12字节SHA256仍为 `E801EE77421186D363AF5AB55E3F108E3A8247D484FA13AB61AD4CCFF280F8AC`。t0为depth、t1为packed motion、t2为current、t3为history、t4为classification；`cb0[140].zw` 是逐像素门控offset，不能当作统一raster jitter。仍缺CB138–140/167的有效常量、同owner场景投影、depth convention、运动是否包含jitter及cut/reset契约。**绝区零TAA替换尚未完成，没有新增可执行recipe。** 采集延长的游戏CPU开销未测，不能据此宣称性能改善。

## 验证

最终Release exit0，用时27秒；最终4512实物的实际DLL宿主DX11-w-DX12 5/5、native DX11 3/3通过。

| 检查 | 结果及边界 |
| --- | --- |
| TaaSourceOutput | 48项通过 |
| TaaAutomaticWarp | 327项通过，含每pair预算、unknown重试及淘汰前预检 |
| TaaShaderAnalysis | 52项；真实星铁083513与绝区零B12重放62项通过 |
| NrColourTransaction | 26个实际生产分支通过，合成失败输入 |
| GuideDiagnostics | 1281项通过 |
| FgColourJoin | CPU身份策略通过 |
| 并发interop变更相关复核 | 28项wiring、184项生产CPU检查及旧queue-to-null、缺writer Wait/reader退休负控通过 |
| 实际DLL source-NR | 256源尺寸至427 Present尺寸；modelDepth/MV非零，same recording；第二次模型起反馈有效、resetfalse |
| 实际DLL延后producer | 先12个无关owner帧，首CB未知、随后真实写入均可采到；两个DX11后端通过 |
| 实际DLL extent补采 | 初始场景7/8/8/8；晚epoch1/2各8；原画139/139、辅助输出139/139 |

证据为 `build-delivery.log`、`targeted-delivery.log`、`shared-interop-tests.log`、`host-final-dlss12/receipt.json`、`host-final-native/receipt.json` 和 `delivery/real-shader-replay-final.log`。`delivery/real-shader-replay.log` 保留了一次错误路径导致的输入读取失败；修正为实际捕获文件后的final重放通过。

未跑完整公共套件，未重测native vendor Shutdown1的历史失败。宿主验证不代表崩铁本版实际加载、开启NR后的画面、运动边缘质量、绝区零支持或游戏性能验收。原神并行任务、NR残影、HUDless、FG及长期性能问题的验收状态不变。

## 源码保存点及共享构建边界

`delivery/source-final/` 固定1236项OptiScaler源码，`source-manifest.json`逐项记录该保存点的实际SHA。另存 `validation-sources/`、`validation-source-manifest.json`、`shared-tree.patch`，保留既有并行修改；没有重置工作树或提交整份并行内容。

不能声称构建前后零漂移：`source-before-build.json`（11:27:11.351Z）到保存点有4项差异，见 `source-drift.json` 及 `source-provenance.json`。构建日期头为正常生成；并发修改的 `dx11_with_dx12_sc.cpp` 时间为11:27:13.167Z，构建日志明确编译该文件，对应obj时间11:27:23.495Z，均早于最终DLL的11:27:39.201Z；另外两项是测试fixture，未进入产品编译。最终所有实际DLL宿主均绑定4512实物，但该证据不等于以构建前冻结源码做的隔离构建。

保存点后已观察到并行构建重写日期头，以及bridge-retirement测试fixture更新；共享build/out也已换成另一构建。保留这些变化，不重复覆盖或将它们冒充本轮产物。之后的接手应优先使用本轮固定实物、源码清单和回执；新实局仍需绑定各自PID、加载身份与日志。
