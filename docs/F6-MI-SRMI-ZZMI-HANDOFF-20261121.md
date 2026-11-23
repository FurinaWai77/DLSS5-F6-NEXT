# SRMI / ZZMI 原包接入交接（2026-11-21）

## 崩铁 SRMI 后续

[知更鸟原包、实际 DLL 对照和复跑入口](F6-SRMI-ROCKET.md)。候选已能执行原包三处网格及材质子绘制和界面着色器；未改整包的首个拒绝已移到 `Robin_MaskTransparency.ini:29` 的角色透明遮罩，原生 Dispatch 到游戏顶点绘制也尚未打通。该候选未部署。

## 绝区零原生 DX12 后续

**菲欧妮 Body A 新几何（2026-11-22，离屏）**。原包 BaseBody 的 `drawindexed=12615,42,0` 包含 2,826 个不同顶点、4,205 个三角形。新增 DX12 `f6_skinning=linear_blend` 包声明。后台读包时校验通过可达命令列表绑定的权重及骨号，准备阶段使用 40 B 静止顶点、32 B 权重和 64 B 矩阵。GPU 从绑定堆中的骨骼 SRV 读取本次姿态，写入包自己的顶点缓冲。离屏用作者三个未改动的资源文件和上述单个子绘制组成适配包。两份记录中的 172 个矩阵按 A/B/A 顺序提交，蒙皮和 IA 绘制分开录制在同一 DIRECT 队列上。WARP 与物理设备三次诊断投影均和独立 CPU 参考零像素差，物理设备全部 43,792 个顶点的十个分量最大绝对误差 2.99e-7。过短矩阵视图在录制前拒绝。[双设备回执](../build/zzmi-dx12/basebody-20261122/result.json) · [复跑工具](../tools/tests/verify_zzmi_basebody.py)

运行时仍需关联游戏蒙皮 Dispatch 的输出 UAV 与后续原始 VB0，并为读取 VB3 的 pass 追踪其实际历史版本以及对应的替换缓冲。在已有两个独立单帧中，VB3 各只有 24 次顶点输入读取，未见该视图被写入；不同捕获不能拼接成连续动画。普通游戏绘制当前继续保留原画。原包材质和完整换装仍待实现。PID 114200 的原位版本由 08:47 的 [90216BDB 部署回执](../build/srmi-cs-20261122/deployment-receipt.json) 关联；08:52:49 选择旧 Body D 卡片并采到唯一 IB 的 6 次绘制，没有新几何的实机记录。

**11-22 08:21（北京时间）** 已把菲欧妮 Body D 一键卡片 `665D865B` 原位部署到 F6-ASI。安装位和三个游戏缓存已读回同一 SHA256，无 `.next`。卡片单击、真实捕获着色器与缓冲输入、独立加载 DLL 的原生 DX12 宿主 9 项、旧 ZZMI 8 项及 SRMI 8 项有对应回执。实机单击、三键显隐和当局稳定性待验。[部署回执](../build/zzmi-dx12/phoenix-card-20261122/deployment-receipt.json) · [捕获输入的 GPU 计数](../build/zzmi-dx12/phoenix-card-20261122/card-capture.log)

旧版 PID 125408 的 Unity 日志在崩溃前报告 `D3D12Fence::Wait(5992) error: got 5991`、`DeviceRemovedReason=0`。07:26:43 的异常为 `80000003`，异常线程顶层是 `UnityPlayer+54d664`，随后六帧也在 UnityPlayer。Windows 记录该程序停止响应。该局日志未观测 ZZMI 绑定，无法从异常线程确定阻塞 fence 的提交者。[转储调用栈](../build/zzmi-dx12/phoenix-card-20261122/prior-session/frames.log) · [会话快照](../build/zzmi-dx12/phoenix-card-20261122/prior-session/summary.json)

新增 [Body B 领口独立规则](../configs/zenless-zone-zero/PhoenixBodyB/BodyB.ini)。两帧分别在事件 30416/30428 和 29478/29490 复核原 IB、VB0/1/3，以及独立的两对 VS/PS。234 个有向三角形一一覆盖，702 个角骨号相同，两帧位置最大绝对误差分别为 1.79e-7、2.38e-7。作者条件与适配条件核对 28 种取值；加载器按 Ctrl+4 选择 234 → 0 → 234 个三角形。[加载回归](../build/zzmi-dx12/phoenix-card-20261122/body-b-warp.log)

整包仍缺 Body A/C 新几何的当帧与历史动画顶点、以及共享描述符表内的局部材质替换。两帧均可从 Body D 所用的原始索引视图定位 A/C。Body A 的 BaseBody 4205 个包三角形中没有一个与原区间按有向顶点位置重合，Body C 的 Thighhhighs 只有 1221/3182 个重合。沿用原索引的显隐无法表达这些新增几何。

**11-22 07:02（北京时间）：菲欧妮 Body D 原网格饰件开关 `20C64F41` 已原位部署，下一步是动作画面手测，不是再录 Nsight。** [候选与基线](../build/zzmi-dx12/phoenix-ngfx-20261122/candidate.json)、[部署回执](../build/zzmi-dx12/phoenix-ngfx-20261122/deployment-receipt.json)；开发会话复核安装位和三个游戏缓存哈希一致，无 `.next`，原 File ID 保留，未修改配置或安装 MOD。[独立示例包和手测步骤](F6-ZZMI-DX12.md#菲欧妮-body-d只切换原模型的饰件)。两行身份不代表两件饰件；这次按索引缓冲所有者绑定整个 Body D，按已核实的 VS/PS 对分别处理五笔绘制。

- [两份原始捕获清单](../build/zzmi-dx12/phoenix-ngfx-20261122/captures.json)与[复算回执](../build/zzmi-dx12/phoenix-ngfx-20261122/verified-body-d.json)：05:51:28 的 Dispatch 676 → 22041 / 22285 / 22768 / 24492 / 25013；05:52:43 的 771 → 21980 / 22114 / 22605 / 24192 / 24693。同一 DIRECT 队列内生产列表先于消费列表提交。两帧生产者均为 CS `ED1F63C4`，303×1×1 组、每组 64 线程；`t0` 静止顶点 40 B、`t1` 权重及骨号 32 B、`t2` 172 个 4×4 矩阵、`b0[0]=19333`。`u0` 与当帧 VB0 是同一完整视图；两帧分别有 19,333 个顶点从 dispatch 前到后改变，输出和绘制阶段 VB0 逐字节相等，CPU 独立复算全部 10 个浮点分量最大绝对误差为 2.98e-7 / 2.38e-7。VB3 在后两个 VS 有读；两份录制不相邻，不用另一帧合成历史。
- 把原包 Body D 三段的 460 / 4,682 / 256 个**有向三角形**逐一映到原游戏索引区间，不重叠、无遗漏；4,897 个包顶点对应 4,896 个游戏顶点（接缝不强行一对一）。两个真实 palette 下包位置与游戏当帧最大误差分别为 2.38e-7 / 1.79e-7；法线、切线、UV 和材质并未因此等同。56 种原包变量取值组合、8 种可见集合均与适配包的区间完全一致。当前只切原网格，不宣称完整换装或可加载新几何。
- [冻结源与 WARP 像素对照](../build/zzmi-dx12/phoenix-ngfx-20261122/delivery-warp.log)：8 个可区分的遮罩、第二姿态、未授权/取消、晚到的重叠别名、同地址重建、错误 pass 与三角形条带保留原画。成品 [物理 DX12 7/7](../build/zzmi-dx12/phoenix-ngfx-20261122/physical/result.json)、[旧 ZZMI 四路 8/8](../build/zzmi-dx12/phoenix-ngfx-20261122/legacy/results.json)、[SRMI 两种蒙皮派发四路 8/8](../build/zzmi-dx12/phoenix-ngfx-20261122/srmi-final/results.json)。未运行完整公共套件；未在游戏里验证本次 DLL 的显示或性能。
- 复跑：`python tools/tests/inspect_zzmi_ngfx.py <capture1> <capture2> --ngfx-mcp <ngfx-mcp.exe> --first 56844 --count 16194 --read-skin --output <新目录>`；再用 `python tools/tests/verify_zzmi_body_d.py <该目录> <Phoenix.ini> --receipt <result.json>`（Python 3.11+、NumPy；本机 Nsight Graphics 2026.4）。第一步只启动捕获文件的隐藏回放；可直接对已有读回执行第二步。捕获、原始缓冲和 shader 字节码只放在本地 build 内，不随源码或独立包分发。

### 此前的采样与构建

**11-22 05:18:02（北京时间）：`A818FF9E` 已原位部署。** [部署回执](../build/zzmi-dx12/vertex-variants-52DC/deployment-receipt.json)和独立读回核对了安装位、三个游戏缓存、原 File ID，无 `.next`。本次没有启动或操作游戏。**下一项是一个可回放的菲欧妮动作帧，不是再点一次 F6 采样**。用户只需交 `.ngfx-capture`（Nsight Graphics → Graphics Capture，默认 F11；保持原设置），或已有的同场景 `.rdc`。不需要重新辨认翅膀和蝴蝶结。

- [04:05:21 实机完整 42 行](../build/zzmi-dx12/live-145088-body-d/capture.log)与 PID 145088 的[会话来源](../build/zzmi-dx12/live-145088-body-d/session-source.log)相符。`sample=1`：两组 3+2 笔，未知／溢出均 0；同一 `70FE5AF1 / 56844 / 16194`。首笔 VS 分别 `429641FA`、`1AAA42B2`，两行均混合且无反射。两份首笔 IA 各有 14 项：`POSITION/NORMAL/TANGENT` 在 VB0，`COLOR/TEXCOORD0–3` 在 VB1，`TEXCOORD4=float3@0` 在 VB3；权重和骨骼编号都**声明在 VB0 的 `RGBA8_UNORM@0`**，没有 IA 项使用 VB2。两组首笔的 VB0–3 所有者分别为 6042、5102、5103、5208；第二组 VB4 是序号 4 的 20 字节零步长视图，不是每顶点一路。均无同列表完整复制和转换证据。以上不是全部五笔的输入，也不是计算蒙皮证明。
- 游戏 VB0–3 的视图各容纳 **19,333** 条；Phoenix 原包三条流各有 **43,792** 条。Body D 三个条件子绘制各自的索引范围是 `37651–38092`、`38201–42387`、`42388–42655`（base=0）。如果游戏 VS 需要 VB3，它容不下**任何一个**子绘制。新版先验证整个替换事务：同一实际 DLL 宿主，[上版在短流上误替换](../build/zzmi-dx12/vertex-variants-52DC/negative-delivery/borrowed-vb-stdout.log)，[本版保留原画](../build/zzmi-dx12/vertex-variants-52DC/verified-physical/borrowed-vb-stdout.log)；恰好够长与零步长常量视图替换成功，少 1 字节整组拒绝。未放开 placed 网格替换，也未猜测骨骼矩阵。
- [构建与来源](../build/zzmi-dx12/vertex-variants-52DC/candidate.json)。同一 DLL 通过[物理 DX12 7/7](../build/zzmi-dx12/vertex-variants-52DC/verified-physical/result.json)、[旧 ZZMI 8/8](../build/zzmi-dx12/vertex-variants-52DC/delivery-legacy/results.json)、[崩铁原包 4/4](../build/zzmi-dx12/vertex-variants-52DC/delivery-srmi/results.json)。[定向 WARP](../build/zzmi-dx12/vertex-variants-52DC/delivery-warp.log)确认剥离的 DXBC/ISGN 与 DXIL/ISG1、PSV0 寄存器范围，以及同一隐藏行中的多种管线／视图、计数上限；[Phoenix 宿主姿态](../build/zzmi-dx12/vertex-variants-52DC/source/build/zzmi-dx12/phoenix-body-d/371cb1550d834553ba5d719df1160ee1/result.json)三次 CPU 对照仍为零像素差。未运行完整公共套件。
- 已用 Nsight Graphics 2026.4 在物理宿主生成[可回放的测试帧](../build/zzmi-dx12/vertex-variants-52DC/replay-fixture/borrowed-vb.ngfx-capture)，[重放完成](../build/zzmi-dx12/vertex-variants-52DC/replay-fixture/replay-run.log)。离线[实参](../build/zzmi-dx12/vertex-variants-52DC/replay-fixture/event-details.json)显示事件 38 的根 UAV 和事件 42 的 VB3 是同一资源、同一地址与偏移，中间事件 39 是 Dispatch，随后 44 是 Draw。该工具的[访问历史](../build/zzmi-dx12/vertex-variants-52DC/replay-fixture/offline-history.json)把 shader_write 标在 barrier 上，不能据此把 barrier 当作写入者。实机须对齐真实事件和视图；如有多个写者或跨队列，再核对写入字节、覆盖和同步。宿主结果不是游戏动画来源。

### 上版与实测过程

**11-22 03:53:19（北京时间）原位部署 `52DC94B6`，等一次实机采样。** [部署回执](../build/zzmi-dx12/vertex-contract-1CA6/deployment-receipt.json)与开发会话独立读回均确认安装位及三游戏缓存为同一 SHA256，原 File ID 保留，无 `.next`。从已部署的 `1CA6898F` 构建，保留 Rocket 卡片和 Prism 肤色；[来源与产物](../build/zzmi-dx12/vertex-contract-1CA6/delivery-candidate.json)。同一 DLL 通过[物理 DX12 6/6](../build/zzmi-dx12/vertex-contract-1CA6/physical-final/result.json)（含真实管线库、管线流及两条 FG 代理）、[旧 ZZMI 8/8](../build/zzmi-dx12/vertex-contract-1CA6/legacy-final/results.json)和[崩铁知更鸟原包 4/4](../build/zzmi-dx12/vertex-contract-1CA6/srmi-final/results.json)。[定向 WARP](../build/zzmi-dx12/vertex-contract-1CA6/delivery-warp.log)通过，未运行完整公共套件。此时最近的实机会话仍是部署前的 PID 99916。

**Body D 动画的下一处实机断点（11-22）。** Phoenix 的 `TextureOverridePhoenixBodyBlend` 将顶点权重接入 `vb2`；此前的原生采样只记录步长，不能判定游戏 VS 是否读权重，或它接收的是别处已经蒙皮的位置。这版让一次原生采样记录该绘制的 PSO、IA 布局及 VS 反射、各 VB 的来源和同列表复制／转换，保持原先的隐藏分组与 placed 替换拒绝。下一次只需菲欧妮在动作中按 `16194` 录一帧，不用认行、隐藏或加载原包。

[原包姿态对照](../build/zzmi-dx12/vertex-contract-1CA6/phoenix-poses.json)：未改的 `PhoenixBodyD.ib` 三个子绘制涉及 4,897 个顶点、37 个非零权重引用的骨骼编号。WARP 上绑定包的 40 字节位置和 32 字节权重／编号流，借用测试宿主**当前**的 VS 常量缓冲。A→B→A 的着色像素数为 5,544／5,063／5,544，每次都与 CPU 独立蒙皮后绘制的覆盖图零像素差；同时区分了完整 VB 复制、局部复制和新列表没有观察到复制三种情况。`vs-b2` 是夹具，不是已证实的游戏调色板。不要按旧行号绑网格、把 `ALLOW_UNORDERED_ACCESS` 当作 Dispatch 写入，或将本次离屏结果当作菲欧妮整包换装验收。

**11-22 02:35:23（北京时间），「临时隐藏此组」已原位部署。** [部署回执：`DEPLOYED_IN_PLACE`](../build/zzmi-dx12/placed-preview-AD47/combined-B223/deployment-receipt.json)。`local/F6-ASI` 从 `B223F403` 更新至 `76D1D09F60261227244C17B6BC7B9891D8AC8950C89916F0A86641D43B32142E`。开发会话独立读回安装位及三个游戏缓存：四条硬链接哈希一致，File ID 仍为 `0x000000000000000000020000001b42ff`，均无 `.next`。回执中的 `PreviousAttempt` 是 02:31 跳过的首次尝试，不是当前状态。

**11-22 02:43 实机：两组隐藏分别影响蝴蝶结和翅膀，具体对应顺序未确认。** [PID 99916 的会话与原生 DX12 来源](../build/zzmi-dx12/live-99916-body-d/session-source.log)指向绝区零缓存；当局使用了新预览开关，核对时缓存 DLL 为 `76D1D09F`。[采样与开关原始日志](../build/zzmi-dx12/live-99916-body-d/capture-preview.log)和[按行统计](../build/zzmi-dx12/live-99916-body-d/observation.json)均为 `sample=1`：数量过滤 `16194`，两组，未知与溢出均为零。两行都是 `70FE5AF1 / first=56844 / count=16194 / base=0`，R16、视图 146076 字节、堆内缓冲，无同规格歧义。

| 本次采样行（从 0 起） | 已观察的 VB 槽位掩码 | 采样期绘制次数 | 开启后又取消的次数 | 各次取消时累计跳过的录制数之和 |
| --- | --- | ---: | ---: | ---: |
| 0 | `0x0F` | 1 | 7 | 97 |
| 1 | `0x1F` | 2 | 10 | 356 |

两行的步长序列相同，均为 `40,24,32,40,0,0,0,0`。`0x1F` 只表示该命令列表还观察过对 VB4 的设置，记录的步长为零；不能据此判定有第五条有效顶点流。用户确认两种可见效果，但更正了对顺序的把握；日志没有逐行画面，原包 Body D 的 `BodysuitCrossDecor`、`SkirtDecor`、`SleevesBodysuit.001` 也是**替换网格**的三个子绘制，并没有给游戏两行命名。不把行号、调用次数或掩码写成蝴蝶结／翅膀的跨局匹配规则，也不能把同一整块替换网格向两行各提交一次。

**较早的大世界采样（PID 73792）：只解析到一组。** [原始采样行](../build/zzmi-dx12/buffer-identity-2FC9/live-73792/body-d-capture.log)与[会话标识](../build/zzmi-dx12/buffer-identity-2FC9/live-73792/session-extract.txt)对应：01:22:56 的源帧在 `16194` 筛选下为 1 组、7 次、未知 0、溢出 0。DXIA `70FE5AF1`，`first=56844`、`base=0`、R16、`viewBytes=146076`，VB 0–3 步长 `40/24/32/40`；`placed=true`、`ambiguous=false`。`(56844+16194)×2=146076` 恰到视图末尾。不能把上一局的行号或次数沿用到 PID 99916。

[双组离屏像素对照](../build/zzmi-dx12/live-99916-body-d/warp.log)使用同一个堆内 IB、同一绘制范围及相同步长，只改变是否显式设置空 VB4。两种相反的采样顺序均逐组隐藏，另一组和相邻绘制保持原画，取消后两组均恢复。该反例说明行号不稳定，且两种掩码不必来自两个模型；不证明实机 VB4 一定为空或两组确实共用一个对象。[原合版反例](../build/zzmi-dx12/placed-preview-AD47/combined-B223/warp.log)还覆盖重叠、同地址重建及旧列表重放。后续正式替换须独立验证绘制所用的顶点流与游戏蒙皮来源，隐藏成功不是换装验收。

**临时隐藏合版：** [76D1D09F 构建记录](../build/zzmi-dx12/placed-preview-AD47/combined-B223/candidate.json)。先前基于 AD47 的候选从未交付；最终从已部署的 B223F403 合入 5 个原生 ZZMI 与面板文件，保留 SRMI。已核对 [1,585 个生产文件](../build/zzmi-dx12/placed-preview-AD47/combined-B223/source.sha256)和[全部 304 个基线编译输入](../build/zzmi-dx12/placed-preview-AD47/combined-B223/postlink-check.json)。同一 DLL 通过[物理 DX12 5/5](../build/zzmi-dx12/placed-preview-AD47/combined-B223/physical/result.json)、[旧 ZZMI 四路 8/8](../build/zzmi-dx12/placed-preview-AD47/combined-B223/legacy/results.json)、[知更鸟完整原包 2/2](../build/zzmi-dx12/placed-preview-AD47/combined-B223/srmi-package/results.json)和[崩铁 Dispatch、透明遮罩、换装界面 6/6](../build/zzmi-dx12/placed-preview-AD47/combined-B223/srmi-ops/results.json)。未跑完整公共套件；隐藏功能的像素对照来自 WARP，不是游戏或上述 DLL 宿主的视觉结果。

**此前 01:15:48（北京时间）原位部署** `6872FFCA43987A2A7CE72BEC077EBA394DDA49E8F2FA5B2A09A91136A072A17F`。当时安装位及三个游戏缓存四份哈希一致、无 `.next`；[部署回执](../build/zzmi-dx12/buffer-identity-2FC9/deployment-receipt.json)确认 File ID 不变、保护项未变。后续在位合版为 [AD47A38F](../build/starrail-menu-cap-20261122/combined-6872/deployment-receipt.json)，不是 PID 73792 当时采样的依据。

**11-22 菲欧妮 Body D 数量筛选。** 用户在角色选择界面和大世界分别取一帧，均筛 `16194`，截图依次为 **0 组 / 未知 2 次 / 溢出 0** 和 **0 组 / 未知 7 次 / 溢出 0**。同一时段真实绝区零会话为 00:40 的 PID 82856，日志确认原生 DX12 源代理。两帧都录到了该数量的索引绘制，首个断点是索引视图未能解析；旧版没有保留这些行的 `first`、拒绝原因或来源，不能将它们认作角色，也无法由图判定游戏调用了哪个资源创建接口。

`6872FFCA` 从 `2FC9E6D3` 的封存源码构建。对同一 `CreateCommittedResource2` 实际 DLL 绘制，[旧版红/红](../build/zzmi-dx12/buffer-identity-2FC9/old-modern-control/modern-ib-stdout.log)，[新版绿/红](../build/zzmi-dx12/buffer-identity-2FC9/physical/modern-ib-stdout.log)。[WARP 数量过滤对照](../build/zzmi-dx12/buffer-identity-2FC9/warp.log)在启用前创建缓冲，验证未知绘制参数、独立缓冲识别、重叠放置缓冲拒绝和释放别名后恢复采样。夹具的 `first=56844` 来自原包，不是实机观测。见[物理 DX12 5/5](../build/zzmi-dx12/buffer-identity-2FC9/physical/result.json)、[旧 ZZMI 四路 8/8](../build/zzmi-dx12/buffer-identity-2FC9/legacy/results.json)及[源码差异](../build/zzmi-dx12/buffer-identity-2FC9/source-verification.json)。新局任一场景再取一次 `16194` 即可按本局日志核对，不依赖表格截图。

**上一版源识别：`2FC9E6D32CD011EBDF64976CEFB379A2513BDD98A48525FE46025B4F228AB476`，34,380,288 字节。** 2026-11-21 北京时间 20:15:39 原位部署；当时安装位与三个游戏缓存已独立读回，四条硬链接一致，无 `.next`，保护项未变。见[部署回执](../build/zzmi-dx12/fg-source-E773/deployment-receipt.json)。用户实机截图已确认面板显示「原生 DX12」且源帧采样能返回结果；尚未确认 Phoenix 部件身份或换装效果。

首次不限定索引数的实机记录：结果表已满（64 组），另有 1,132 次索引缓冲视图未识别、67 次绘制超出表容量。`D330E46F`、`216140B6`、`F50DD35B` 上重复出现相同的 `first/count/base` 序列，后两者还标有同规格歧义。截图不足以把任何一个认作角色。下一次只取原包 `TextureOverridePhoenixBodyD` 的 `count=16194`；`first=56844` 是原包对照值，不是已经观测到的 DX12 偏移。若结果为 0 组，仍须区分有无未知视图，不能直接判定角色未绘制。

19:28:39 的真实绝区零会话（PID 84256、`nap_cn`）从游戏缓存加载 F6。游戏以原生 D3D12 队列创建交换链，直接拿到 DLSSG 代理；另一个被包装的交换链仅用于物理输出（`sourceBookkeeping=false`）。旧版在代理创建成功后直接返回，漏记源 API，导致菜单显示通用 MI 状态，源帧采样也被同一个判断拦住。不是用户漏点开关或使用了 DX11。

修复版在普通和包装工厂成功交还游戏源代理时登记 DX12，保留物理输出和互操作排除。打开 **GIMI → MI 多入口 MOD**，「启用所选入口」正下方即可看到绘制来源和「查找原生部件身份」；无需选包或关闭 FG。旧 DLL 在物理代理宿主[复现真实源帧后红/红](../build/zzmi-dx12/fg-source-E773/baseline-negative/fg-proxy-stdout.log)；[新版 4/4](../build/zzmi-dx12/fg-source-E773/physical/result.json)，两条代理路径均在测试 Present 后红/红、真实源 Present 后绿/红。[采样 WARP](../build/zzmi-dx12/fg-source-E773/capture-warp.log)、[旧 ZZMI 6/6](../build/zzmi-dx12/fg-source-E773/legacy/results.json)、[MI 深度和运动回归 8/8](../build/zzmi-dx12/fg-source-E773/mi-final/results.json)。

### 上一版材质支持

`E773B50B3A749093178C60E70DE73F55B390E1655A62531DECA5251C122C4AFD`，34,377,216 字节。2026-11-21 北京时间 19:19:36，由部署会话在 `local/F6-ASI` 原位更新。开发会话独立读回安装位与 `hk4e_cn`、`hkrpg_bilibili`、`nap_cn` 四条硬链接，哈希一致，File ID 保持 `0x000000000000000000020000001b42ff`，无 `.next`；保护项未变。见[部署回执](../build/zzmi-dx12/material-B261/deployment-receipt.json)。这是当时的磁盘部署，未认证游戏外观或性能。

从上一在位 `B2612275` 的封存源码构建；[来源校验](../build/zzmi-dx12/material-B261/source-verification.json)列出 1,551 个不变文件、21 个修改、10 个新增以及单独的构建时间戳。支持命中原生 IB 后仅换 DDS 材质，也可在网格子绘制之间改变材质；保留旧 DX11 加载器。同一 DLL 的[物理 DX12 网格及材质](../build/zzmi-dx12/dll-host/E773B50B3A74/result.json) 2/2，[旧绝区零 DX11](../build/zzmi-dx12/material-B261/final-zzz-legacy/results.json) 6/6，[原神 MI 深度复制与运动姿态](../build/zzmi-dx12/material-B261/final-mi-depth-motion/results.json)四路 8/8。

- [Phoenix Body A 原文件材料验证](../build/zzmi-dx12/phoenix-material/a4d6e2c030c6439e8d309d011ae992dd/result.json)：使用未改 Diffuse / LightMap / MaterialMap / NormalMap，保留各自的 BC7 sRGB 或 UNORM。在测试槽位采样 `(512,1234)`，RGBA8 输出中对应的四个通道读数 `177 / 190 / 255 / 104` 与独立解码完全一致。证明上传、着色器采样和色彩空间，不证明游戏选槽或着装。
- [Body D 仍为三种变量组合](../build/zzmi-dx12/phoenix-body-d/950fcf21e8e7445db13d2b27d422d2ef/result.json)；[WARP 回归](../build/zzmi-dx12/material-B261/final-zzmi-warp.log)另验缺少材质槽时整笔保留原画，以及卸载后旧列表在另一条队列重放时仍保留材质堆。绘制后用原来的图形表与计算表分别读取。未测游戏帧开销，未认证实机 Phoenix 的 IB、槽位与计算蒙皮生产者。

### 上一版条件网格候选（未部署）

`E52F4DF61E96CC8C7A2D89E3369F4E1A98DCAD715D08017BAFB6E885B54BFB0C`。[使用说明](F6-ZZMI-DX12.md)包含按键包示例、独立持久化以及面板的原生 IB 身份采样。DX11 原加载器保留，两条 Vulkan 路径未改。只在已知源 API 后恢复适用于该 API 的 Rocket 宿主。

**在位基线不是上述候选。** 2026-11-21 17:21（北京时间）MI 已原位部署 `B2612275AB482A8D06489791BA91739EB296546083AC2914024E343BEB4D7C00`。开发会话独立读回安装位及三游戏缓存共四条硬链接，哈希一致、File ID 未变、无 `.next`。其[封存工程](../build/mi-ordered-depth-20261121/source-verification.json)没有 `mods/zzmi` 或其编译项；不能用这个安装版验收原生 DX12 ZZMI。见[部署回执](../build/mi-ordered-depth-20261121/deployment-receipt.json)。针对该基线的两条新修复，已用 **E52F4DF6 候选**独立重跑四路 DX11 的有序深度复制和上一姿态运动测试，[8/8 通过](../build/zzmi-dx12/mi-B261-regression/E52F4DF61E96/results.json)；这不是原在位版全部回归的复测，也不改变安装位。

| 验证对象 | 本轮结果 | 未证明的部分 |
| --- | --- | --- |
| 原生 DX12 DLL，物理显卡 | [PID 123980 实际 DLL](../build/zzmi-dx12/dll-host/E52F4DF61E96/result.json)：带变量及嵌套命令列表的包，在测试 Present 后为红/红，真实源 Present 后为绿/红 | 不是游戏，未测耗时 |
| Phoenix Body D 几何 | [未改 IB、位置流和逐像素回执](../build/zzmi-dx12/phoenix-body-d/1bd05df06e9645da9b822bd1fb5f54f1/result.json)：用原节的条件和子绘制顺序，三种变量组合分别与直接绘制相同 | WARP 提供原生身份、按键、原始绑定和投影；未执行原包 UI、游戏蒙皮或材质 |
| 旧 ZZMI | [同 DLL 的 DX11 回归](../build/zzmi-dx12/dx11-regression/E52F4DF61E96/results.json)：native/wrapped 两条源路径的按键、索引绘制、原版血条计算和读回，6/6 | 不是整包实机验收 |
| Rocket 原宿主与整包 | [18 个 INI 的当前结果](../build/zzmi-dx12/corpus-E52F4DF61E96/Phoenix.json)：`compiled=false`、`executed=false`，首个拒绝仍为 `Phoenix.ini:1551` 的 `CustomShaderElement`；[单跑 Core](../build/zzmi-dx12/corpus-E52F4DF61E96/ZZZ-Core.json) 首个拒绝为 `TTLib.ini:1277` 的动态视口 | 不能通过改成 DX12 宿主或忽略该节来认定原包可运行 |

**部件接续。** Body A/B/C 按 `$swapvar_*` 选择材质引用后仍须执行 `CommandList\ZZMI\SetTextures`（保存默认槽、SlotFix、清空引用）；DX12 的实际描述符绑定、恢复和游戏蒙皮来源未确认。Body D 不调用这个命令，替换几何已有单独离屏对照；原始范围在 PID 99916 隐藏时影响的两种饰件见上方实测，不是逐件替换规则。Body A/B/C 的 `41253`、`702`、`14889` 均只是原包索引数。`9040e2c4` 是原 DX11 身份，`36152bac` 只是离屏宿主身份，都不能直接填成游戏的原生哈希。

### 上一版静态网格基线

[F6 原生静态网格加载器](F6-ZZMI-DX12.md)已接到 DX12 源设备和 MI 面板。原生宿主使用 `module=d3d12.dll`；Rocket Phoenix 的 `d3dx.ini:29` 指定 `d3d11.dll`，不能当作 DX12 宿主加载。单独用共享编译器按其原 DX11 宿主复跑，18 个 INI 已导入，`cs = null` 不再按计算文件处理；首个编译拒绝是 `Phoenix.ini:1551` 的 `CustomShaderElement` 栅格 VS（结果：`build/zzmi-dx12/corpus/Phoenix.json`）。要运行原包还缺该着色器的完整有序状态及原生资源匹配。以下表格保留原交接时的断点。

Release x64 候选 SHA256：`F411E240CEB65EA2D9F70F672A7954C444C6B69753B59FFC80F5BE1113776D7F`。实际 DLL 副本与回执在 `build/zzmi-dx12/dll-host/F411E240CEB6/`。物理 GPU 隔离宿主 PID 129244：测试 Present 后两个区域均为红色；真实源 Present 后匹配区域绿色、原绑定区域仍为红色。WARP 另验双队列延迟重放、关闭、重载、同规格缓冲拒绝和宿主 API 隔离。未部署、未启动游戏；没有角色整包或游戏帧耗时结论。

## 当前断点

用当前 `GimiConfig` / `GimiHostConfig` / `GimiPlan` 构建 `MiCoreCorpus`，以本机 Rocket 原始 `d3dx.ini` 和实际选中的未改 MOD 目录走 `packages`、`hostRoot`、`modsRoot`、`package=true`（请求与结果在 `build/mi-core-handoff-20261121/corpus/`）。`hostImported=true` 只表示依赖闭包已载入，不代表命令编译、GPU 提交或游戏加载成功。

| 游戏 | Rocket Core / 原包样本 | 已导入 | 第一个编译拒绝 |
| --- | --- | ---: | --- |
| 崩铁 | SRMI 2.43 / 知更鸟·晴歌 | 7 个 INI，含 `BatchedPose.ini` | `Robin•Summeretto_SFW.ini:1314` 的 `cs = null` 被当成 HLSL 路径 |
| 绝区零 | ZZMI 1.52 / 菲欧妮（Phoenix） | 18 个 INI，含 TTLib、SlotFix、血条及 UIPlacement | `Phoenix.ini:1549` 的 `cs = null` 被当成 HLSL 路径 |

两个 `cs = null` 都在声明了 VS／PS、`triangle_strip` 和后续绘制的栅格 `CustomShader` 里。公共分派见 `GimiPlan.cpp` 的 `ProgramOf`：现有少数固定栅格形态之外，非空 `CustomShader` 通常走 `Compute`。先把原声明分成实际启用的阶段、明确置空的阶段及有序命令；不要删掉 `cs = null`、把它当计算文件、跳过状态恢复或对两个包名特判。用同一未改包跑过这一步，再记录下一拒绝。

## 分游戏验证

- **绝区零**：单跑 Core 的当前探针仍停在 `TTLib.ini:1277`：`o0 = set_viewport no_view_cache bb`。分别核对 TTLib 的真 backbuffer、动态 world target 及其 viewport 边界，保留绑定、绘制和恢复次序；不能把固定 `RenderText` 里认可这一字面量当成通用命令已实现。原版 HP bar compute／标量读回已有[离屏正对照](F6-MI-COMPUTE-20261118.md)，同步读回的调用／等待须和普通只绘制路径分开计时。先让原包实际出替换像素，再测热路径 CPU、同步 GPU 读回和真实完成延迟；本轮没有性能数据。
- **崩铁**：单跑 Core 不导入宿主时提早停在 `$costume_mods`，这个变量由原 `d3dx.ini:328` 提供，不能当成产品缺口。`BatchedPose.ini:35` 仍有 `checktextureoverride = cs-t0`，后续还用 `cs-t1`、`cs-u0` 和矩阵引用。现有离屏 compute 是私有调度切片，不代表能按原生 CS 绑定与 Dispatch 次序执行这些替换；下一步以真实宿主导入后的首个失败和同次 bind/dispatch 像素验证为准。

产品不为某个 MOD 补例外；每个真实包只作为公共兼容行为的样本。保持 Rocket 包、选项和游戏设置不变。本轮未修改 SRMI/ZZMI 生产代码，未实机加载任何一包；绝区零加载和性能留给 6.2 Astra。
