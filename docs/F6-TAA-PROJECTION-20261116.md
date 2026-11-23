# 星铁 TAA 投影 jitter 适配交付（2026-11-16）

实际每帧投影来源已接入并原位部署。固定DLL的两种DX11后端通过48项真实调用测试；**本版星铁实际新局加载、SR回写、动态相机画面和性能尚未验收**。PID54276是本次修复的输入证据，仍为0 SR局。

## 现场与数学证据

用户手动运行PID54276，启动于2026-11-16 13:23:53.253 +08:00，日志2,814,101 B、SHA256 `F25308F1BBFBD4CB42E255272D1D389BFCA0DDBDA048407AB61A78F411FC6728`。117 candidate／117 analysis／0 ready／0 selection／0 evaluate；130份DXBC、60条temporal和229条raster记录。固定时安装磁盘DLL为3BE7F606…，加载内存SHA未知，不把磁盘身份当作加载内存验证。

真实运动PS `137B32A04AB724F0`（1060 B）与VS `F9C1F953EE80980A`（580 B）提供已核对的布局。场景VS `8F730AF48A16EAEC` 用cb1[0..3]变换到world，再以cb0[31..34]直接写入SV_Position；另3份MVP样本先乘实际model再比较。运动PS的cb0[10..13]为逆光栅投影I，cb0[5].xyz为相机eye。它输出 `(projection18.xy/w - projection14.xy/w) * (0.5,-0.5)`，resolve采样 `historyUV = currentUV - motion`，据此采用cb0[18..21]作为当前无jitter VP。

31份motion常量中30份完整已知、1份未知并排除；21份同帧场景VP直接比较与3份model组合比较满足场景投影相对居中motion投影的XY平移，Z/W不变，相机轴和尺度一致。I与场景VP组合为仿射刚性view，实际eye映到相机原点；采样中det约−1的左右手约定被保留。

按row-vector矩阵约定，使用：

```text
jitterNdc.x = -I[3,0] / I[0,0]
jitterNdc.y = -I[3,1] / I[1,1]
jitterPixels = (jitterNdc.x * renderWidth/2,
                -jitterNdc.y * renderHeight/2)
```

与24份实际场景位移的最大差不超过0.000103像素。frame4在2560×1600的结果为(+0.1875000043,−0.2916666823)像素。本项目FSR2头文件中的(+2*x/W,−2*y/H)投影约定及现有FSR2→NGX转发支持该render-pixel符号。静态采样中14与18两矩阵相等，不能据此证明动态相机行为或jitter为零；射线近似全屏角点也未被用作独立证明。

完整逐样本证据位于 `build/taa-starrail-run-54276-20261116/jitter-semantics/REPORT.md`、`report.json` 和可重现脚本 `analyze.py`。早期 `analysis-matrix-comparison.json` 未完整统计直接与model组合样本，以独立审阅的21＋3为准。本轮未使用新的外部网络资料。

## 实现

- `TaaProjectionJitterDx11.h`识别完整实际DXBC的FNV64＋字节长度并保存版本化布局。读取当前592 B已知CPU常量，验证extent、有限值、已支持逆投影结构、非退化尺度、居中当前VP、刚性view和eye；限制偏移在±2 render pixels。
- 公共DrawObservation新增独立TaaJitter consumer。Tracker仅在当前immediate owner线程持有来源，支持实际DrawIndexed(3,0,0)及普通Draw。要求匹配全范围单采样mip0的R16G16_FLOAT motion输出、原生depth和viewport；在原命令返回后发布，Consumed／Abandoned不发布。
- Sample冻结offset、强motion/depth引用及context／thread／frame／epoch／revision／CB epoch／write serial。AutoResolve、Pass Probe和Begin重新确认实际输入纹理、尺寸与typed view；未知常量、过期帧、错资源、配置变化、opaque写入或同帧多个支持生产者均拒绝。
- 帧值不存入Profile静态身份。默认的resolve内jitter和手动profile schema保持；没有猜零、上一帧浮点回放、新GPU读回或等待。来源独立于有界诊断窗口；现有SR／NR／FG与资源所属queue/fence退休条件保持。

独立代码审阅发现初版仅接受Draw，而现场29／29运动raster为DrawIndexed。已在正式构建前同时修正consumer早筛和Tracker，单元与实际DLL正例均改用真实indexed入口。原始审阅报告留于 `fix/analysis-projection-review.md`，其中要求修复该入口的结论已完成，不改写原审阅留痕。

本轮没有扩写通用CB创建／初次写入／已知source拷贝传播机制。初次未知样本继续拒绝，之后实际Map写入可用；没有把resolve未知CB归因于未经证实的游戏创建路径。

## 验证

| 范围 | 最终结果 |
|---|---|
| 自动WARP | 217项通过 |
| 投影／来源／实际Pass事务 | 合成45项；加入精确DXBC身份与实际矩阵回放后141项通过，30 known／1 unknown |
| shader解析 | 合成46项；真实PS0835回归50项通过 |
| Pass WARP | 314项通过，实际GPU event退休 |
| 公共hook及共享尾部 | HookOwnership／MethodHooks和runner共享检查通过，未运行全部公共套件 |
| 实际DLL DX11-w-DX12 | 25／25：普通19项＋投影正例、4类负例、长时正例 |
| 实际DLL原生DX11 | 23／23：普通18项＋投影正例和4类负例 |
| 投影持续输出 | 两后端普通正例各18／18检查帧真实SR回写；35秒长时正例91／91，采集结束后仍有当前输出 |
| 拒绝输入 | stale／mismatch／unknown／multi各两后端均18帧原TAA、原辅助history保持、0 SR |
| 旧DLL对照 | 固定3BE7F606…＋相同新宿主，18原帧／0 SR，按预期exit1；未超时且非无关崩溃 |

宿主使用真实捕获PS／VS与合成相机常量，resolve故意没有jitter读取；没有测试专用产品指纹、API或伪造回写。真实DLSS库SHA256 `3975567B8943C53ACCE397F2B72380092F84F162D00B0D2C7D08A1025C563983`。NR／FG在宿主关闭；原生vendor Shutdown1既有失败未重测，不属于23项通过。构建仍有既有警告，不称零警告。

## 构建、源码与部署身份

Release入口 `build.ps1`，exit0、83秒。正式DLL：

- 固定产物：`build/taa-starrail-run-54276-20261116/fix/artifact/OptiScaler.dll`。
- SHA256：`4E48CC0DF41D8D6E65C7FD5FA9E120E13BE4B27DCC6E9152B179912A564A0B76`。
- 大小：33,009,152 B；mtime UTC：`2026-11-16T06:09:40.0375403Z`。
- 2026-11-16 14:16 +08:00，`Deploy-F6.ps1 -BuildId local/F6-ASI`返回 **DEPLOYED_IN_PLACE**。
- 原FileId `0x000000000000000000020000001b42ff`与4条硬链接保持；所有链接SHA一致，无`.next`。部署前新采集的12项保护文件SHA全部保持。未改安装配置、profiles、启动器选项或控制游戏。

部署前安装是并行原神释放修复BCF063C6…；本版源码已包含并保留该修复，不回退到旧3BE7产品。产品来自共享dirty树，不冒称某独立提交产物。1719项所列构建输入在构建前后无漂移；清单初版未覆盖2份被ignore的生成身份头，已在构建后单独复制与固定SHA，再加入1721项部署前清单，不能声称这两份头有构建前SHA。

`fix/build-after-source/`和`build-after.patch`保存dirty及untracked源码／差异；`source-before/`保存本轮开始改动前的相关文件。首次保存pre-build patch的命令报错，修正后采用构建后的完整patch与源码快照，不声称存在成功的build-before.patch。构建日志、后续漂移、部署前后和保护基线、全部测试回执位于同目录。最终1721项清单相对部署前仅并行BeforeSR测试夹具 `OptiScaler/inputs/tests/F6NeoBeforeSrHost.inl` 变化；它未加入产品vcxproj、不参与DLL编译，原始及当前版本均保留，不据此重复构建。总回执为 `build/taa-starrail-run-54276-20261116/receipt.json`。

## 后续验收

游戏仍由用户手动启动、进入场景、操作和退出。读取用户下一局日志时绑定当局PID、时间及加载身份，检查 `TAA projection jitter`、ready、selection、evaluate与current_outputs是否增长。缺失时按实际拒绝reason定位，不能复用PID54276或磁盘DLL身份证明新局加载。

数学来源已建立，当前没有再做一轮纯采集的必要。动态相机／多场景适配、真实最后像素写者、游戏SR回写、画面残影、NR／FG、性能与延迟分别验收；绑定相同和CPU original_returned均不提供GPU完成证明。现有已知问题与长期性能暂停状态保持。
