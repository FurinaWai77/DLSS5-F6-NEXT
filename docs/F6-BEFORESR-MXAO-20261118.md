# 原神超分前 MXAO

## 大世界深度绑定修复（2026-11-20）

原神 `63140` 使用 `3C6E30A2` 读取已保存的 Launchpad／MXAO。两次 ReShade 实例初始化均成功编译这两项；超分前阶段反复报告 `selected-effects-require-current-depth`，无滤镜提交，4,345 次 SR 请求全部交付当帧输出。`82488` 同样在实例重建前后拒绝深度。启动时恢复预设沿用原有行为，滤镜查找路径的修复只解决了效果找不到。[63140 证据](../build/hoyoshade-depth-20261120/game-63140-evidence.json)

旧 DLL 用无搜索路径、无深度宏的启动器式配置复现了相同拒绝：37 次当帧 SR 输出，零次滤镜提交。游戏提供了深度；着色器虽有隐式方向默认值，F6 的托管核心却无法通过编译后的定义读回确认它。`1901D01E` 仅在临时 INI 补齐缺省的方向定义，使用 ReShade 的反向 Z 和左上角坐标约定。保留显式配置、效果覆盖和用户预设；每帧仍验证深度所有权及方向，必要时走已有的转换路径。

同一 Release DLL 通过六项离屏回归。实际 Neo、ReShade 和 DLSS 在两个源尺寸及两代托管实例下，各产生三帧连续跟随本帧深度的 MXAO 输出，114 次 SR 请求连续成功。原生 DX11、显式翻转、重载和关闭滤镜对照均通过。大世界画面仍待手动验收。[验证回执](../build/hoyoshade-depth-20261120/verification.json)

`1901D01E` 已原位部署到 `local/F6-ASI`，原神运行缓存读回哈希一致，四条硬链接及用户配置保留，无 `.next`。[部署回执](../build/hoyoshade-depth-20261120/deployment-receipt.json)

## 启动器滤镜库加载修复（2026-11-20）

原神 `49684`（`A664C607`）的 3,315 条 SR 回执全部成功且请求号连续，但没有 BeforeSR 滤镜提交。两次运行时初始化都报 Launchpad 和 MXAO 为未知效果：游戏的 `ReShade.ini` 缺少搜索路径，临时配置回退到 `./`，而着色器和纹理实际在启动器的 `HoYoShade/reshade-shaders/` 下。该局只验证了原色 SR，不能用于验收开启滤镜时的 MI 表现。

`3C6E30A2` 在 `8B7A1C1B` 基线上只合入滤镜加载层，保留 MI 新增诊断。F6 优先读取 DLL 旁的独立滤镜目录；没有独立目录时，缺省搜索路径从已定位的 HoYoShade 核心旁取得。显式搜索路径保留，补齐的路径只写入 F6 临时配置。见[放置说明](../packaging/hoyoshade/INSTALL.md)。

旧 DLL 在同结构的离屏夹具中继续交付原色 SR，但未提交滤镜。新 DLL 通过 7 项离屏用例：启动器库的着色器和纹理、两条 DX11 路线的 Launchpad／MXAO、DLL 相对路径、显式配置下重载和关闭滤镜。DX11 转 DX12 的源帧 `53` 以滤镜 fence `53` 交付同帧 DLSS 输出，绑定了当前深度；重载对照连续交付 18 个当帧 SR 输出。[验证与来源](../build/hoyoshade-launcher-library-20261120/verification.json)

`local/F6-ASI` 已原位部署，原神运行缓存哈希一致，四条硬链接和配置保留，无 `.next`。待用户手动新开原神验证加载与画面；按实际加载身份和同帧滤镜／SR 回执取证。[部署回执](../build/hoyoshade-launcher-library-20261120/deployment-receipt.json)

## 加载滤镜后 DLSS SR 断流（2026-11-19）

原神 PID `78004` 在 13:37:22.495（北京时间）的第 665 次请求遇到 BeforeSR `observer-internal-failure`。同一实例的 `provider_frame` 停在 325，之后 2,282 次请求均无新 SR 输出，但 Present 继续；FG 随后停用。前一局 PID `65092` 也出现这一断点。`2C316422` 含「git 审查」的 DX11 回交优化；故障先进入滤镜录制的隔离分支，尚未执行该帧的 SR 或回交。两版源码对照及实机日志不能排除优化改变触发时机。[原神日志](../../../../APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/log/sessions/20261119-133558_YuanShen_78004/opti-configured-784CEF0274B47D8E-OptiScaler.log#L60395)

离屏用完整的 571 项目录和深度复现了 `render_effects` 返回后选择失效。单独用一个会在渲染中自动关闭的滤镜重载，再用真实 Neo 和 DLSS 复现同样的无输出。修订后，托管实例、源世代和实际命令列表仍有效时，只废弃私有目标上的本帧滤镜结果，恢复源颜色的资源状态，并在真实滤镜 fence 上结束颜色、深度的读入后交给 SR。对象身份、命令状态或 fence 结果不明时仍保留原隔离逻辑。

Release `ECD01848` 基于 `2C316422`，已原位部署到 `local/F6-ASI`，原 File ID 和四条硬链接保留，无 `.next`。真实 Neo、ReShade、DLSS 联合回归中旧版第 13 次请求无输出；新版同一实例 17 次请求均交付当帧输出，滤镜被废弃的帧仍交付原色，随后三帧 MXAO 像素再次随当帧深度改变。DX11 原生、DX11 转 DX12 和关闭滤镜三项对照通过。游戏内的重载画面及耗时仍需手动确认。[验证回执](../build/filter-reload-sr-20261119/validation.json) · [部署回执](../build/filter-reload-sr-20261119/deployment-receipt.json)

## 五个调色和照明滤镜（2026-11-19）

现有 HoYoShade 本机目录已补齐 NiceGuy Lamps、iMMERSE ReLight 及依赖，共六个文件；qUINT SSR、MMJCelShader 和 DH_Anime 1.3 沿用现有同哈希资源。ReLight 在原版效果上适配现用 Launchpad：下一源帧使用本帧的法线请求，反照率和光流按参数请求。Launchpad、MXAO、共享头和 ReShade 核心均未替换。新增项默认关闭，保留用户预设。[资源部署回执](../build/filter-shortlist-20261119/asset-deployment.json)

游戏里在 `Insert → Pro → HoYoShade 滤镜 → 超分之前` 点击「加载全部滤镜」，可搜 `NiceGuy Lamps`、`qUINT_ssr`、`MMJCelShader`、`DH_Anime` 或 `ReLight`。点击名称打开参数，调完点「保存滤镜预设」。ReLight 需要先勾选 Launchpad，并把它排在 Launchpad 后，无需开启 MXAO。若已有当前游戏的 F6 预设，已启用项下次启动直接加载；查找未启用项时仍可点「加载全部滤镜」。

首次启用新效果可能暂时无法枚举技术。面板等待重载后同名技术反射出新状态，再记录到预设；在等待期间点击保存会延后写盘。真核离屏验证了只点一次的启用、立即保存和新进程重开，五项逐一执行和参数读回，以及 ReLight 独立请求随当前深度变化的法线。完整本机目录另外通过五项可选及参数反射检查；游戏画面及性能待实机确认。合版基于 `DE798BCA` 保留 NR 重构，实际 DLL 的双 DX11 路线和滤镜关闭对照三项通过。[验证回执](../build/filter-shortlist-20261119/nr-merged-verified/validation.json)

`2C316422` 已从 `DE798BCA` 原位部署到 `local/F6-ASI`，保留原 File ID、四条硬链接、配置和滤镜资源，没有待替换的 `.next`。[DLL 部署回执](../build/filter-shortlist-20261119/nr-merged-verified/deployment-receipt.json)

## 滤镜滑条、预设与编译定义（2026-11-19）

`FFC05F5E` 基于已部署的 MI 日记 46 `EA2A3039`。有明确范围的滤镜参数显示滑轨，按住鼠标越过滑条两端时停在端点，移回可继续拖动。面板的「保存滤镜预设」与底部「保存设置」共用保存入口：已生效的值直接写入；尚在应用的值或正在重编译的定义在成功后写入。预设保存到 `%LOCALAPPDATA%\OptiScaler\HoYoShade\<程序名>\BeforeSR.ini`，不改启动器原预设。编译定义以名称逐项编辑，提交后重编译，清空只移除当前滤镜的覆盖；列表来自效果主文件中常规 `#ifndef` 默认定义和已有的效果覆盖，不承诺枚举所有间接 include 或条件宏。

[构建与验证回执](../build/filter-slider-20261119/verification.json)记录真实 ReShade 核心保存与独立进程重开、ImGui 拖动越界后返回、同一发布 DLL 的 10 项滤镜回归与 8 项 MI 四路线回归。[部署回执](../build/filter-slider-20261119/deployment-receipt.json)确认 `local/F6-ASI` 原位读回，四条硬链接与文件 ID 保留，无 `.next`。实机需手动保存、退出并重开确认。MXAO 着色器没有随本版修改。该版新悬浮提示的数值 2 文案不准确，以滤镜内「编译定义说明」为准：2 为可见性位掩码，3 为可见性位掩码加立体角；共享源码已修正文案。

REST 附件用于隔离游戏 UI。崩铁配置含一组、绝区零配置含三组像素着色器匹配，均指向绘制前、交换链尺寸的目标，未请求输出 UI 纹理。[REST 的绘制时机选项](https://github.com/4lex4nder/ReshadeEffectShaderToggler/blob/6d63c9d1dfd3ab47d7ab1512ecb8111d2aa461a6/src/AddonUIDisplay.h)可作参考。两份 INI 能帮助定位当前版本的 UI 合成边界；F6 的现有遮罩规则还校验 VS、字节长度、绘制形状与目标，不能直接填入这些哈希。优先确认同帧场景色与 UI 的合成顺序，场景色已干净的超分前路径无需额外遮罩。此次只读评估，未加载或安装附带的 addon。

原神手测 `20261119-114334_YuanShen_68920` 已加载后续 MI 合版 `6C76BA7C`。启动器注入路径和 [合版回执](../build/mi-filter-combined-20261119/deployment-receipt.json) 指向同一缓存 DLL；按该局归档的 `LogFileName` 核对，19 条抽样 DLSS 输出均能按源流、代次、帧号及 fence 配对到绑定深度的滤镜提交（其中 18 条执行两项效果）。4 条记录的上一批等待均完成，最长 23.752 ms。北京时间 11:49:30 保存后 `YuanShen/BeforeSR.ini` 落盘，启用的 `MartysMods_MXAO.fx` 节含强度 `2`、半径 `2.5` 和滤波 `1`。下一进程的读回及眼白、闪烁的画面结果待手测。

## 滤镜包候选（2026-11-19）

首次只读检查 `D:/DL/67777/reshade-shaders.7z`：1,622 个文件，含 790 个 `.fx`、415 个 `.fxh`。计数包含副本，同名文件不一定相同。下表保留最初的源码筛选记录，路径相对包内 `reshade-shaders/`；后续安装和离屏结果见上文。

| 目标 | 包内路径和技术名 | BeforeSR 首测建议 |
| --- | --- | --- |
| 角色油光 | `Shaders/NiceGuy_Lamps.fx` → `NGLamps` | 深度重建位置和法线，点灯以 GGX 加镜面高光；先用单灯、关阴影，调 `specular`、`roughness` 和灯位。依赖 `ReShade.fxh`、`NGLamps-GGX.fxh` 及灯标、蓝噪声纹理。 |
| 地面或衣物反光 | `Shaders/qUINT/qUINT_ssr.fx` → `SSR` | 从同帧深度追踪可见反射，单独调强度和 Fresnel，首测 `SSR_RELIEF_AMOUNT=0`。依赖同目录 `qUINT_common.fxh`，无需 Launchpad。屏外与遮挡后没有可用反射颜色。 |
| 仿油亮 | `Shaders/ReflectiveBumpMapping.fx` → `ReflectiveBumpmapping` | 依深度法线和颜色梯度偏移取色，可调色相与亮度门槛；没有追踪反射命中。 |
| 3 渲 2 | `Shaders/RSRetroArch/MMJCelShader.fx` → `MMJCelShader` | 九点颜色采样，单 pass 做明暗分档和边线；先调 `ShdLevels`、`OtlModify`，核对其 sRGB 采写与 F6 源色编码。无需深度。 |
| 3 渲 2 的几何轮廓 | `Shaders/DH/dh_anime.fx` → `DH_Anime_13` | 深度轮廓、色差线和 HSV 明度分档可分开调；依赖当前对齐深度及 `dh_rt_noise.png`，首测关表面模糊。 |
| 2 渲 3 的接触遮蔽 | `Shaders/iMMERSE/MartysMods_MXAO.fx` → `MartysMods_MXAO` | 以 F6 已用的 Launchpad → MXAO 作基线。包内 `MXAO_USE_LAUNCHPAD_NORMALS` 默认 `0`，F6 现有组合设为 `1`。 |
| 2 渲 3 的定向补光 | `Shaders/iMMERSE/MartysMods_RELIGHT.fx` → `MartysMods_RELIGHT` | Launchpad 提供法线，使用光源方向和入射角做漫反射；先用单灯及 `SHADOW_MODE=0`，再核对运动和历史。 |

需要间接光与镜面反射时可再评估 `Shaders/iMMERSE/MartysMods_RTGI.fx`。它有多轮 compute 和时域降噪；先确认同帧色彩、深度及运动对齐，验证切场景历史重置后再启用。上述效果处理可见像素，角色眼白或皮肤如需单独保护，要另行验证区域或材质遮罩。

## iMMERSE 汉化与植被合版（2026-11-19）

`7A197FC5` 将 `96C46CE4` 的植被改动合入 `8BB82A53`，保留 MXAO 等待和 MI 布局修复。它通过双 DX11 路线的 MXAO 像素用例和四条 MI 布局用例，已原位部署。[植被部署回执](../build/foliage-filter-cn-20261119/foliage-deployment.json)

`B12379DB` 为随包的六项 iMMERSE 滤镜提供中文名称、分组、参数、选项和说明。搜索匹配显示名和原名，保存仍使用原始标识和选项整数。真核离屏验证了 MXAO 七项采样质量、编译定义说明，以及调节强度和采样档位后保存并重开。此版本同时吸收 MI 多 mip 纹理修复和诊断。初次增量构建沿用旧 MI 目标文件，未部署；全新中间目录构建的最终 DLL 通过全部 28 项 MI 回归和 10 项 Neo/ReShade/DLSS GPU 回归。

首次部署时文件被占用，`B12379DB` 暂存为 `OptiScaler.dll.next`。北京时间 09:51 重试成功，`local/F6-ASI` 已从 `7A197FC5` 原位更新。原文件 ID、四条硬链接和 14 项受保护文件均保持；确认待替换文件与已安装 DLL 字节一致后，清理了 `.next`。游戏内中文菜单、MXAO 画面、植被效果及 4 号位面部均待新局手测。[最终验证](../build/foliage-filter-cn-20261119/clean-final/verification.json) · [原位部署回执](../build/foliage-filter-cn-20261119/clean-final/deployment-final-20261119T015156358Z.json)

北京时间 09:16 启动的原神 PID `68784` 使用 `7A197FC5`。按会话 INI 的 `[Log] LogFileName` 读取完整日志，26 条有效滤镜提交抽样全部按源流、代次、源帧及滤镜 fence 匹配到 DLSS 输出，另有一条预热未执行效果。源帧 `30974`、`31179`、`34309` 等上一批滤镜 fence 超时，CPU 分别等待了 49.896、49.963、49.895 ms。启动器归档保留会话末段，包含最后七组配对。

北京时间 09:57 启动的 PID `49356` 已加载 `B12379DB`：启动器记录注入路径，缓存 DLL 与原位安装共用同一文件 ID，且当局出现新版本的 `rejectedCreationHits` 日志字段。至 10:01:27，源帧 `981–4012` 有 8 组有效滤镜提交抽样与同帧 DLSS 输出配对，均执行两项效果且绑定深度；同期日志仍有三次等待超时。抽样交付无法判断实际显示是否闪烁，中文显示、植被和 MI 画面也仍需用户反馈。

## 原神滤镜等待与 MI 布局合版（2026-11-19）

上一版 `F7A05327` 的原神 PID `64220` 日志中，所有 40 条抽样滤镜提交都匹配到同帧 DLSS 输出，其中 35 条为两项效果并绑定深度；第 `3143–7342` 帧连续 4200 次交付。后段至少出现 8 次明确滤镜等待超时，SR 仍有输出。还出现选择或顺序相关的缺口，未归因于 GPU 等待。[旧局统计](../build/before-sr-cadence-20261119/live-64220/mxao.json)

`8BB82A53` 将托管 DX12 BeforeSR 的上一批 fence 等待移出共享执行锁，允许生产和 ReShade 回调继续。每个积压批次最多请求一次 50 ms 等待，超时后只轮询并保留当帧原色。等待后重新核对实际滤镜实例、选中效果、桥接代次和设置；失败的 resize 不推进代次。GPU 录制前生效的设置用于本帧，后续设置不影响已录制工作的提交。GPU 资源仍按实际所属队列的 fence 退休。

[真核积压对照](../build/before-sr-mi-20261119/before-sr-backlog.log)验证竞争请求被拒后两帧都能滤镜改色；成功换代保留第二帧原色，失败 resize 则继续改色。超时例中第二次调用约 0.055 ms 返回，完成后可恢复。颜色模式在提交时修改不会让已录制帧进入隔离；关闭许可后，下一笔依赖该许可的 Neo 输入保留原色。本次离屏调用耗时不能视为游戏帧时间。

[最终 DLL](../build/before-sr-mi-20261119/artifact.json)相对 `F7A05327` 仅合入滤镜与 MI 布局修复，保留已安装的 Astra NR。通过[同一 DLL 的 10 项 Neo/ReShade/DLSS 像素回归](../build/before-sr-mi-20261119/gpu/result.json)和 [40 项 MI 离屏回归](../build/before-sr-mi-20261119/mi/results.json)。[原位部署回执](../build/before-sr-mi-20261119/deployment.json)确认 `local/F6-ASI`、四条硬链接、预设和 Neo `6FAC1F11`，无 `.next`。需要手动开启原神新局，检查 NR 开关时 MXAO 是否连续、是否卡顿，并切 4 号位验收 MI。

合版后原神 PID `74472` 于 08:31:21 启动，启动器记录注入原神缓存 DLL，缓存、安装与冻结产物的磁盘 SHA 均为 `8BB82A53…`。按会话 INI 的 `LogFileName` 读取当局日志。截至北京时间 08:42:10，33 条抽样滤镜提交全部按源流、代次、帧和 fence 与 DLSS 输出配对，均绑定深度，其中 27 条执行两项效果。同一源流在 `3700–10900` 的 7,201 帧连续交付滤镜颜色；其中后半段 `6700–10900` 的抽样均执行两项效果。该段没有逐帧的效果数或实际显示像素证据。

08:39:44 的源帧 `15620` 等待 50.103 ms 后透传原色，F6 Evaluate 仍交付超分输出，之后滤镜恢复。超时时前一帧的生产 fence 和滤镜 fence 都未达到目标，不能将这 50 ms 归给 Launchpad。08:42:44 的 MI 样本累计 18,549,580 次绘制，无停采或隔离，目标 `60512E64` 仍无候选；待核对切 4 的时间和面部画面。未由工具操作游戏或修改配置。

## 原神滤镜与原色交替（2026-11-19）

用户手测 PID `59144` 对应 `530EE69B`。同一源流和代次内，源帧 `2648–5686` 有 `3039` 次连续、成功的当帧 SR 输出，只有 `1800` 次滤镜输出交付。第 `2650` 帧完成 SR 却未提交滤镜，夹在三次滤镜成功交付之间。`runtime-not-observed` 出现在 NR 开、关两个区间。日志限频且将多种获取失败归为同一项，不能把 `1239` 个缺口全部归给同一个状态。[测试局日志](../build/before-sr-continuity-20261119/live-59144.log)

托管 DX12 BeforeSR 原先轮询滤镜 fence 决定能否重用 ReShade 实例，上一批没完成则让本帧原色进入 SR。ReShade 会在 CPU 端覆盖同一段滤镜常量，单靠 GPU 侧排队不足以保护它。新版只在获取实例繁忙时，等待同代次、同私有队列的上一批真实 fence；完成后为本帧录制，超时（上限 `250 ms`）保留本帧原色。资源继续按所属 fence 退休。日志抽样记录 `BeforeSR prior batch wait`、耗时和结果，超时会以 `previous-effect-batch-still-pending` 区分。

真实核心离屏对照延后第一帧滤镜的完成信号。旧版读回两帧红通道 `73 / 83`，其中 `83` 为原色；修订版读回 `73 / 115`，均比本帧原色增加 `32`。超时对照读回 `73 / 83`，下一帧恢复。真实 Launchpad/MXAO 在积压的两帧都绑定本帧深度，分别画出 `14,445`、`12,241` 个变暗像素。定向夹具无 D3D12 验证错误。[旧版复现](../build/before-sr-continuity-20261119/baseline/result.log) · [修订探针](../build/before-sr-continuity-20261119/final-probe/result.log) · [真实 MXAO](../build/before-sr-continuity-20261119/final-mxao/result.log)

先从 `530EE69B` 合入 [Astra NR 重构](F6-NR-SURFACE-HISTORY-20261119.md)并部署 `C1DF7B87`。最终 `F7A05327` 保留该 NR 增量，合入 MI 六文件修复及本次滤镜修订。同一 Release DLL 通过 [Neo/F6/DLSS 10 项](../build/before-sr-continuity-20261119/gpu-final/result.json)、[MI 四路线 36 项](../build/before-sr-continuity-20261119/mi-final/results.json)和[真实 NR 模型 60 帧回放](../build/before-sr-continuity-20261119/host-wind-and-camera/stdout.log)。[部署回执](../build/before-sr-continuity-20261119/deployment.json)记录已原位覆盖，四条硬链接和 12 项保护文件均保持，无 `.next`。手动新局先保持 FG 设置和场景不变，MXAO 开启时分别切 NR 开／关，检查滤镜是否连续；根据等待耗时与到达 DLSS 的源帧计数判断帧节奏。此版尚无实机结论。

## 普通启动的 MXAO 加载修复（2026-11-19）

原神 PID `51728` 加载 `471E30DE`，五次启用写出的 `Live-1.ini` 至 `Live-5.ini` 字节一致。ReShade 编译了 Launchpad 和 MXAO，但外部渲染目标又触发一轮编译。滤镜曾在预热中绑定当帧深度，归档日志没有实际的滤镜颜色交付；DLSS 和 Present 仍在运行。以该局配置、`Mod OFF.ini` 和完整滤镜目录隔离复现：旧版外部目标额外编译两项，编译期间曾在深度始终有效的夹具里报告缺深度。

托管 DX12 BeforeSR 在格式匹配时使用私有交换链缓冲，复用已编译的效果；通过 ReShade 的 DXGI 色彩空间标记保留原先未标注的着色器色彩模式。颜色仍从当前超分输入复制到私有目标，只在所选滤镜完整录制并按 fence 排序后回写。重复启用已选中的 Launchpad 和 MXAO 只打开参数，不重新加载。缺当帧深度时该帧仍用原色。

[完整预设热启用与开关读回](../build/before-sr-profile-replay-20261119/final-profile/result.log)覆盖重复启用、缺帧恢复、队列重载、参数调整和保存；[新进程恢复](../build/before-sr-profile-replay-20261119/final-profile/reopen.log)复核所存参数与实际像素。在较亮的夹具颜色上，原预设强度约 `0.49` 时有 1213 个像素变暗；全幅与局部 [颜色宏探针](../build/before-sr-profile-replay-20261119/final-unknown-color/result.log)也通过。亮度和强度影响肉眼可见程度，普通实机仍要在固定视角比较 MXAO 开关。

Release x64 `530EE69B` 基于已装 `471E30DE`，构建标识 `0bd40fa / 20261119_052036`。同一 DLL 通过 [Neo/F6/DLSS 10 项](../build/before-sr-profile-replay-20261119/gpu-final/result.json) 和 [MI 四路线 32 项](../build/before-sr-profile-replay-20261119/mi-final/results.json)。代表性测试中 DX11 转 DX12 的源帧 5 在 `private-backbuffer` 绑定当帧深度执行两项效果，DLSS 同源流、代次和帧的输出回执引用滤镜 fence 5。实测阴影随深度台阶移动。[部署回执](../build/before-sr-profile-replay-20261119/deployment-final.json)核对 FileId、四条硬链接和 12 项保护文件，Neo `6FAC1F11` 未改。新版尚未通过普通实机验收。

## 471E30DE 热启用修订

旧版 `337F6E4C` 的 PID `24272` 点击「启用 iMMERSE MXAO」后出现 Windows 应用挂起。按钮已写私有预设，首次超分仍走原色，最后一条渲染进度在 DLSSG Present；日志未能定位挂起现场的阻塞调用。

托管 DX12 滤镜改用同设备的独立 DIRECT 队列和无窗口交换链。预设重载和深度描述符绑定先在独立队列上完成，只有录制本帧读写时才加入源帧等待。滤镜结束后，超分队列等待实际滤镜 fence，再读取回写后的颜色。重载帧保留源色，菜单根据本次预设和实际效果目录更新进度，并在排序后核对实际顺序。强制阻塞生产队列的真核用例验证了重载和重新绑定可以返回，之后的读回验证了 GPU 顺序及阴影。

`471E30DE` 已验证原位部署，包含 MI 资源生命周期改动。标准与反向深度均通过热启用、强制重绑、参数保存重开；最终同 DLL 的真实 Neo/F6/DLSS 用例 10/10、MI 四路线 32/32。真实游戏仍待用户操作验收，沿用下文普通启动步骤；保持当前帧生成设置，比较同一场景的 MXAO 开关。日志按新局身份匹配源流、代次、源帧和滤镜 fence，同时检查 Present 继续前进。[部署回执](../build/before-sr-hot-enable-20261119/deployment-final.json) · [GPU 回执](../build/before-sr-hot-enable-20261119/gpu-final/result.json) · [MI 回执](../build/before-sr-hot-enable-20261119/mi-final/results.json)

## BE563344 合版复测

管理员 CLI 启动的原神 PID `28356`（FILETIME `134394812328519737`）实际加载 F6 `BE563344`、Neo `6FAC1F11`，并由 F6 托管核心读取本轮独立的 Launchpad／MXAO 预设。冻结日志中 12 对滤镜提交和 DLSS 输出交付全部按源流、代次、帧和滤镜 fence 匹配，其中 4 对在队伍 HUD 确认进入大世界后，2 对在发送 `4` 后。源帧 `5720` 执行两项效果并绑定当帧深度，DLSS 交付引用同一个滤镜 fence `2782`。[复测回执](../build/before-sr-mxao-direction-20261118/live-cli/be563344-regression/receipt.json) · [第 5720 帧交付](../build/before-sr-mxao-direction-20261118/live-cli/be563344-regression/F6-28356.log#L232502)

精确退出 CLI 和游戏会话退出码均为 `0`，12 项保护文件与交接时一致。本局复核了超分前滤镜交付，没有重做开关像素对照，也未验收 MI 角色 MOD；开关画面对照见下方 `DCC10210` 的首轮实机记录。

## CLI 大世界复测与颜色模式

协作局 PID `4812` 恢复了 Neo→DLSS，但隔离启动器缺 HoYoShade 核心目录。补齐后保持 F6 `6A3941E3` 和 Neo `6FAC1F11`，对照局 PID `48044` 确认核心 `ownership=f6`、读隔离 INI、进入大世界后仍收到 `1536×960` 的 DLSS 输入。BeforeSR 记录 11 次 `color-transfer-unknown-or-hdr`、零次效果提交，随后通过精确 CLI 正常退出。[对照局](../build/before-sr-mxao-direction-20261118/live-cli/round4)

PID `4812` 的 F6 热键快照中，Neo 消费前颜色最后一写是从 t0 按屏幕坐标复制 RGB，且启用了模板测试。t0 来自中间混合，另一部分仍是目标原值。这个观察不构成整个输入的 sRGB 声明。F6 托管 INI 现在可以显式选择源数值模式：只接受与当前 Neo 调用、资源和矩形匹配的 RGBA8 UNORM 数值，保持 transfer=unknown，不做额外颜色转换。默认仍拒绝未知编码，已知不支持的编码也仍拒绝。深度、队列和退休约束照旧。

F6 `DCC10210` 从已装 `6A3941E3` 的源码保存点构建，只合入本轮滤镜改动；原位覆盖后保留硬链接，Neo 仍为 `6FAC1F11`。定向颜色准入通过 124 项，Launchpad/MXAO 依赖顺序检查通过；同一发布 DLL 实跑 7 项联合 GPU 回归。固定原色并移动同帧深度台阶后，两个 DX11 路径都在 DLSS 输出测到移动的阴影；不开源数值模式、缺 guide 或关闭效果时保留原图。[部署回执](../build/before-sr-mxao-direction-20261118/delivery-20261118T110440380Z.json) · [GPU 回执](../build/before-sr-mxao-direction-20261118/sourcevalues-gpu/result.json)

实机 PID `51252`、FILETIME `134394735394737843` 核验加载上述两份 DLL；同局队伍栏文字确认已入大世界。典型源帧 `6379` 执行两项效果，`depth_bound=true depth_transform=2`；同帧 DLSS 回执使用同一滤镜 fence 并交付输出。关闭后再次开启，源帧 `17022` 再次完成同样的交付。最后读到的计数为 20,400 次成功交付，随后精确停止 CLI 和游戏均正常退出。固定场景开／关／开采样的稳定分区中，3,896 像素两次开启均下降超过 5/255 亮度、12 像素两次均上升超过 5/255。屏幕采样包含动态场景与后续渲染，作为旁证；同帧队列回执和离屏深度移动回归分别验证接线及实际改色。[大世界回执](../build/before-sr-mxao-direction-20261118/live-cli/round5/world-acceptance.json) · [开关像素统计](../build/before-sr-mxao-direction-20261118/live-cli/round5/world-pixel-delta.json)

MI 随后以 `DCC10210` 为基线合入源 Present 修复并部署 F6 `86F37D9D`，Neo 保持 `6FAC1F11`。已核对安装 DLL 与发布产物 SHA 一致、没有 `.next`，合版的原生 DX11 和 DX11 转 DX12 都通过真实 Launchpad/MXAO → DLSS 像素验证。[合版部署](../build/mi-native-pre-20261118/deployment.json) · [合版滤镜回归](../build/mi-native-pre-20261118/filter-preservation/result.json)

合版实机 PID `7256`、FILETIME `134394762985087714` 也读取了独立的 `BeforeSr-SourceValues.ini`。冻结日志的 16 条滤镜提交与 16 条 DLSS 输出交付在源流、代次、帧和滤镜 fence 上全部匹配。大世界队伍栏已确认后，源帧 `8201` 仍运行两项效果、绑定当前深度并交付 DLSS 输出。本局未重做开关画面对照，退出码为 `0`。MI 的 TIME 拒绝未再出现，匹配和执行仍为 `0/0`。[实机回执](../build/mi-native-pre-20261118/live/receipt.json) · [第 8201 帧交付](../build/mi-native-pre-20261118/live/genshin-7256-OptiScaler.log#L331530)

## 普通启动如何启用

保持启动器的「启动 HoYoShade」「启动 OpenHoYoShade」关闭。进游戏按 `Insert`，在 `Pro → HoYoShade 滤镜` 选择「超分之前」，点「启用 iMMERSE MXAO」。它会将 Launchpad 排在 MXAO 前，并开启 Neo RGBA8 源数值模式。点击效果名称可调参数；「保存滤镜预设」保存到 F6 的独立预设。启动器的 `PresetPath` 和原预设不随面板编辑变化。

## 旧版与隔离夹具复现方式

1. 保持启动器的「启动 HoYoShade」和「启动 OpenHoYoShade」关闭。F6 托管核心使用私有窗口和交换链，`Home` 不会打开 ReShade 面板。F6 的 `Insert → Pro → HoYoShade 滤镜` 可以选择「超分之前」和切换效果总开关。
2. 退出游戏后，在 `YuanShen.exe` 同目录的 `ReShade.ini` 中，将 `[GENERAL]` 的 `PresetPath` 指向[已实测的 MXAO 预设](../build/before-sr-mxao-direction-20261118/live-cli/config/preset.ini)的绝对路径。预设中 Launchpad 排在 MXAO 前。效果和纹理路径需能够找到 iMMERSE 资源（参考[实测 INI](../build/before-sr-mxao-direction-20261118/live-cli/config/BeforeSr-SourceValues.ini)）；保留正在使用的游戏深度设置。
3. 在同一份 `ReShade.ini` 加 `[F6_BEFORE_SR]` 段，并在其中设 `UnknownTransfer=SourceValues`，然后启动原神，保持游戏的 FSR AA 和 F6 的「超分之前」。源数值模式在 F6 加载核心时读取，修改后需重启。测试只启用隔离 INI，普通启动预设仍为 `Mod OFF.ini`；未用游戏菜单保存设置。

某些启动器路线会重配游戏目录的 `PresetPath`。需要完整复现 CLI 实测时，在启动器进程的环境中让 `F6_BEFORE_SR_CONFIG` 指向上面那份实测 INI 的绝对路径；F6 本次启动直接读取它，不依赖游戏目录的预设选择。以当局日志的 `main_ini` 和 `unknown_transfer=source-values` 确认生效。

## 初版交付

2026-11-18 15:24 +08，F6 `736ECA21` 和 Neo `4EBF4788` 均原位部署。F6 从已装 `92873F1E` 的源码保存点构建，只合入本项 HoYoShade 集成。验证了两份 DLL 的文件身份、4／1 条硬链接、原神游戏根 ReShade.ini 及用户预设。两处均无 `.next`。原神实机加载和画面待验收。[部署回执](../build/before-sr-mxao-direction-20261118/delivery-20261118T072437717Z.json)

BeforeSR 依据当前 Neo 颜色认证、同帧深度和已编译效果的深度方向，在 F6 私有 R32_FLOAT 副本上补齐 Y 翻转或 Z 反转。DLSS 继续读取原来的深度与运动矢量。Launchpad 首批先接收 MXAO 的法线请求，处理后的颜色在对应 GPU 批次完成后才允许供后续帧的 SR 使用。原生 DX11 使用对应上下文的 EVENT，DX12 使用所属队列的 fence。

最终两份 DLL 在 NVIDIA 硬件上通过 13 项 Neo/F6/DLSS 组合回归。原生 DX11 与 DX11 转 DX12 都固定原色并将深度台阶从上移到下，每侧连续三帧的阴影随台阶移动。原生单帧上／下阴影像素由 31,856／125 变为 0／29,648，远离台阶的背景保持。正例覆盖反转方向和只含签名的输入布局。MXAO 关闭、gamma 不匹配及 guide 拒绝对照通过。重跑将 ReShade 写入的默认空宏值与未写键视为等价，继续核对实际宏值。BeforeNR 的 Launchpad 回归另通过 128,593 项检查。[联合验证](../build/before-sr-mxao-direction-20261118/delivery-verification.json) · [BeforeNR](../build/before-sr-mxao-direction-20261118/delivery-nr-launchpad/result.log)

首次原生 DX11 旧夹具将中心 AO 像素误判为失败。换成完整输出评分后还观察到首批的全幅变暗，已将 IPC 预热纳入现有提交与完成判定。先前的候选曾遗留临时诊断对象，最终版基于新目录干净构建并确认产物没有该探针。[旧夹具回执](../build/before-sr-mxao-direction-20261118/final-verified/result.json) · [干净构建日志](../build/before-sr-mxao-direction-20261118/clean-92873f1e.console.log)

测试便携版 PID 54996 使用空的 `Mod OFF.ini`。同局 Neo SDK 第 1 帧观察到的最后写入候选是 9288，已读回的着色器和常量属于较早的 9284。F6 收到的输入编码是 unknown，走原图超分。随后从另一套 `1.4.9.1` 启动的 PID 24800 使用旧的 F6 `92873F1E` 和 Neo `A845117D`，主 `ReShade.ini` 也被写成 `HoYoShade DX11 Disabled.ini`。两套启动器共用游戏目录，切换后应重新核对预设路径。
