# 源输出 NR 与 SR 前 HoYoShade（2026-11-16）

本轮处理原神 NR 前后画面交替，并推进 HoYoShade 的 BeforeSR 输入。游戏由用户手动操作；本轮没有启停、聚焦或操控游戏。离线像素、编译、部署和游戏验收分别记录。

## 源码与行为

F6 独立保存点 `d563259`，基于 `f88e219` 的独立工作树，合入 TAA 自动替换及最新采集修正的固定源码快照。最新快照来自 `build/taa-starrail-failure-20261116/delivery/source-final.json`／`source-final/`，逐文件核对哈希后仅集成到独立树。主工作树中的并行 TAA 及其他未提交内容保持原样；本轮没有研究或修改 TAA 算法。源码回退分支为 `codex/f6-source-nr-before-sr-20261116`；Neo 为 `codex/neo-before-sr-views-20261116`，未推送。

原神 NR 改为单一写者：成功的当前 SR 输出 → NR／细节历史 → 原 DX11 CopyBack → 游戏后期与 HUD → Present／FG。删除独立 Present NR 写者及其旧缓存分支，Present 不再重放旧 NR 图像。普通 SR 的成功回写不依赖可选 NR 回执；显式要求当帧输出证明的调用仍保留原门禁。当前源回执描述实际 feature、attempt、output、list、queue 和 fence/value，不能代替 GPU 完成。

Resize 负控发现本次录制 token 过早登记，导致旧模型退休快照错误包含尚未使用旧模型的新录制。修正为实际创建／求值前登记；旧代次停车先完成，不改变 queue、fence 或成功 Reset 条件，不增加槽位。

Neo 独立保存点 `44c437b`，基于 `532fd58`。统一内部颜色来源描述为 texture／typed view／transfer；原值 Copy 继承实际来源，AO 发布写回池颜色的现有 UNORM SRV。没有新增纹理、SRV 或 GPU pass；实际性能未测量。导出 ABI 保持 104 字节及原签名。修改已同步 Neo 共享工作树，未覆盖其并行多场景／失败恢复修改。

## HoYoShade 仍停在哪一层

**真实原神输入的 producer transfer 仍未认证，F6 继续拒绝 unknown。** 已修 AO 视图缺失，但没有用 UNORM、消费者 sRGB SRV、NgxHdr=0 或最终交换链推断上游像素编码。已存 FSR accumulate shader 和历史画面描述不足以认证最后写入者。需要一次当前输入在消费前的最后写入事件、typed RTV/UAV、shader、实际 CB 分支及复制链证据；无需用户手工寻找技术文件。

F6 自管路径使用一个 DX12 effect runtime，读取同一份主 ReShade.ini；旧实例实际退休前不创建第二实例。外部核心已先加载时属于兼容路径，本报告不将自管独占结论扩大到所有外部注入器。没有修改 ReShade core、启动器、用户配置、profiles 或 ASI。

## 已完成验证

证据根 `build/f6-source-output-20261116/`；像素原始记录在 `build/f6-source-pixels-20261116/`。独立构建根是 `C:/Users/thx11/AppData/Local/Temp/f6-owned-707e6bb`，Neo 构建根是 `C:/Users/thx11/AppData/Local/Temp/neo-before-sr-20261116`。

- Release x64 `integrated-final3-release-console.log` exit0：32,947,200 B，SHA256 `C20AD1FC10D496800866B5618A9A1A5924F20BAA44B9D45B15F0B60121F1DDA8`，构建标记 `d563259`。正式 DLL 没有 presentation probe 导出。DX11／DX12／DX11-w-DX12／Vulkan／Vulkan-w-DX12 代码参与 Release 编译；不等同各后端游戏验证。既有 C4744／LNK4098 等警告保留，不称零警告。
- 生命周期定向组：NR reconfiguration 30 场景／191 检查，真实所有权转交、释放顺序与 Reflex 同 report 端点检查通过；三项不安全变异负控按预期失败。
- NR WARP shader 历史 3816 项、runtime 18 项、历史策略 138 项，以及连续性和接线定向回归通过，详见本轮原日志；这不是游戏残影验收。
- BeforeSR 当前输入／传输准入 109 项通过。单 runtime 真核颜色 147544 项、局部写回 49259 项、MXAO 正向 74001 项／反向 76309 项通过；更换深度后实际法线 hash 改变，缺深度／错帧／错格式拒绝，只有一个 runtime 和一份主 INI。新增中灰显式 sRGB 读写往返像素检查。
- 最终正式 DLL 的 15／15 加载／回写例全部通过，原 60 秒 watchdog 未放宽：含 managed 实际滤镜由同次 SR 消费、外部先加载、缺省／关闭／缺失核心／错误核心，以及普通 DX11／DX11-w-DX12。managed 各例只有一份主 INI，用户编写的选择保持。回执 `C:/Users/thx11/AppData/Local/Temp/f6-final3-dll-20261116/result.json`；旧版 managed 超时未被删去。测试自有二进制在同一 fixture 根内冻结一次，逐例硬链接，避免重复复制不可变 DLL。
- 7 个定向 C++ 套件与公共共享回归通过，含实际 WARP 队列交接 32 场景／1314 项及所有共享脚本；没有重跑所有公共 C++ 套件。最后集成的 TAA 固定快照独立核心回归为 shader analysis 39／automatic WARP 39，不把集成回归称为游戏适配研究或验收。
- 严格 NR 像素 `resize-fixed` 与 `detail-fg-fixed2` 各 3520 项、19 次源输出、16 次实际 NR 写入、3 次 Resize 后写入；覆盖重复 Present、HUD-only、整幅场景变化、失败恢复、关闭与重开。后一组请求 FG 且开启细节保留。观察的是源输出／CopyBack／FG 输入，生成帧与屏幕显示像素仍未知。
- Neo NGX ON 完整 81／81、OFF 66／66 通过。旧 DLL `1E156690…` 对新版 AO 契约负控 exit1，明确报告 `view=0 expected=28 transfer=0`；新版定向 10／10 通过。两套 map 的 DllMain 均属于 Dx11FsrBridge.cpp.obj。
- 三个当前会话创建的 `gpt-6.1-sol/high` 只读子智能体完成 runtime／测试缺口、游戏编码现有证据和补丁独立复核，均已关闭。没有调用 DS。

## 保留的失败及证据界限

早期 probe 构建 C1076／内存不足，以及 C1382／旧对象使用不同 PCH 的失败日志保留；限制两个 compiler workers、独立 Rebuild 后通过。旧 probe 的严格 Resize 测试确实失败，新 probe 转绿，未放松像素断言或退休门。

`detail-fg-fixed` 首次因 D 盘无空间而宿主编译 C1085 失败，未运行；只归档本轮已结束夹具的 DLL 副本至 C 盘并核 SHA，保留原日志、result.json 与 artifact-archive.json，没有移动或删除 vendor 模型。随后新目录 `detail-fg-fixed2` 通过。实际 DLL 的旧 managed 超时记录保留，未扩大期限。

固定 TAA 快照的实际 DLL 集成回归：DX11-w-DX12 3／3；原生 DX11 首次 2／3，compute 的 18 帧有一帧保持原图。相同候选不改代码重跑该项 18／18，通过同项的已部署 `551CCFF9…` 对照也为 18／18。首次失败不删除、不改断言、不归因于负载；原因未确定。它不能被汇总为首轮全部通过，也不能据一次重跑宣称稳定性问题消失。原生 vendor Shutdown1 的既有失败本轮未重测。没有修改 TAA 代码。

## 原位部署

**DEPLOYED_IN_PLACE**：`local/F6-ASI/OptiScaler.dll` 已于 UTC `2026-11-16T01:57:58` 后写入本节所列 `C20AD1FC…` 正式 DLL，32,947,200 B；FileId `0x000000000000000000020000001b42ff`、6 条硬链接保持，核对的 12 项保护文件无变化，无 `.next`。入口为 `tools/runtime/Deploy-F6.ps1 -BuildId local/F6-ASI`。覆盖前确认 `551CCFF9…` 已部署，并已把其固定 TAA 源码并入独立候选，保留其功能与诊断。

部署前后证据为 `build/f6-source-output-20261116/deployment/{predeploy,deploy,after,comparison}.json`，最终身份为同级 `final-identity.json`。部署只依据文件占用，没有查询或操控游戏，没有改启动器、配置、profiles 或 ASI。本节只证明磁盘安装，不证明当前游戏已加载此 DLL。

Neo 本轮独立候选没有部署，不能用较早基线覆盖并行会话已经完成的桥功能；共享树保留了本轮 producer view 修复，独立提交可供后续统一桥交付。游戏 NR 闪烁／残影、SR 前滤镜／MXAO 和生成／显示帧仍待当前局证据，长期性能任务继续暂停。

## 追加：取证链只读复核与交付收尾

新增当前会话 Sol/high 只读复核，主会话核对相关实现后关闭该实例。现有 `Fsr2TraceColorProducers` 只属于诊断构建；`ColorSourceWrite` 的 CB 字段是更新 hash，并非 writer 当次常量原始字节。依赖历史直接使用 `back()`，可能晚于父写入；不能将该 JSON 当成精确的生产者证据。只有 jitter 目标 b0 的 shadow 也不足以解释其他 CB 的颜色分支。

若后续补取证，应在选定 writer 执行时冻结实际 shader、typed view/subresource 与相关 CB 字节，以事件先后选择依赖。限制为选定 context 的一次捕获，不扩大常驻 Map/Unmap 跟踪；未覆盖的写入口或不完整证据须明确保留 unknown。本次没有增加该捕获代码、启用用户诊断配置或将 transfer 改为 srgb，用户无需寻找诊断文件。

`final-identity.json` 已补入实际部署状态、安装 SHA、硬链接和保护文件核对结果；磁盘再次核对仍为 `C20AD1FC…`，无 `.next`。文档初次默认 `git diff --check` 把 CRLF 行尾报为 trailing whitespace；使用 `core.whitespace=trailing-space,space-before-tab,cr-at-eol` 后同四份文档检查 exit0，未为此改写并行文档的行尾或内容。
