# F6 MI 动态参数与原神基线测试记录（2026-11-17）

## 交付状态

本轮 **8AA915E5…／33,241,600 B**，完整 SHA256 `8AA915E507D0969F0BA8DC923A197317BDEFE1017C89AC20373D660091503622`，已原位部署，回执时间 `2026-11-17T08:40:00.8791644Z`。目标仍为既有 `local/F6-ASI`，原 FileId、4 条硬链接和 5 项即时配置／状态 SHA 保持，`.next` 存在为 `false`。未改启动器选项、MI INI、数据库或 profiles，未查询、启动、退出或操作游戏。

最终唯一交付产物 `build/mi-parameters-20261117/artifact-final/OptiScaler.dll`。以已安装 C90E8B52 完整来源隔离构建，只覆盖 14 项 MI 生产文件及 5 项测试／runner，保留既有 TAA／NR／HDR／Look、创建入口修复和已冻结清理；未整树带入共享 WIP。Release exit 0，1932 项源／构建输入、37 静态库和 2 生成头封存零漂移，既有编译／链接警告保留。构建生成的 commit 标签仅是版本标签，内容身份以完整 manifest 和 DLL SHA 为准。

## 用户已完成的原神基线

用户手动测试的基线为 C90E8B52；本局 PID **92532**、目录 `20261117-152919_YuanShen_92532`，日志版本标签 `744a191`。主日志 SHA256 `85E5AD7DF4772A2C4141EAB25ACE1450A052F844B3F7B34ED227E06A6457D5DB`，8,980,537 B、91,632 行，证据见 `build/mi-creation-routing-20261117/game-92532/run-evidence.json`。

- 本局创建 hook 拒绝／`0x10DD` 为 0；旧 PID78824 的 3 条拒绝作为历史对照。新局未重现不证明旧局唯一根因。
- 日志包含 1122 条 SR evaluate 成功记录、1101 条 FG `Dispatch Result: Ok`，有 NR 模型／历史和 40 条 GPU 完成采样记录；这些是日志计数，不是实际显示帧数。
- 15:30:14.979 的 FG Off+retain 返回 `38/eErrorInvalidState`，随后 Reflex Off 重试、真实 owning queue/fence drain，15:30:15.149 记录 `slFreeResources=eOk`，之后 dispatch 恢复。此项作为独立未解决 FG 问题保留，本轮 MI 参数工作未修改或宣称修复。
- 没有找到同局 crash signature／dump，ReShade 日志有正常退出序列；进程退出码和加载内存 SHA 未知。日志版本／记录 PID及磁盘 DLL 身份不能替代加载内存哈希。
- 本局 GIMI Ini／Component／Libraries 为空；BeforeSR techniques=0，不能作为 MOD 执行或 SR 前滤镜生效验收。画面和性能未从日志推定。

## 动态参数版的用户回归（PID98928）

用户已手动测试 8AA915E5，并明确反馈“未发现异常”。目录 `20261117-164131_YuanShen_98928`，主日志记录 PID98928／版本标签 `8e5d37c`，范围 16:41:31—16:43:48（+08）。日志 SHA256 `87FA373DD5F447FAB2B7ABFB56C85ACBD196BA1E0BCE23721E268E01B6AA153A`，10,798,987 B／107,991 行；当前磁盘 hash 已核对，加载内存 SHA／进程创建身份仍未知。

有 1635 条 DX11 evaluate、1614 条 FG Dispatch Ok、5 条 NR cadence 及 59 条 GPU 完成采样记录；均为日志条数，非显示帧数。未观察到新的创建入口拒绝／0x10DD。16:42:32.039 FG Off+retain 再次 `38/eErrorInvalidState`，随后 Reflex Off 接受，真实 owning queue／fence 排空完成，16:42:32.196 `slFreeResources=eOk`，后续重新创建与 dispatch 恢复。此独立问题未修复。

MI Ini／Component／Libraries 仍为空，BeforeSR techniques=0，因此本局是用户画面／稳定性回归，不是实际 MOD／SR 前滤镜验收。后台收集器记录退出，退出码未知；ReShade 保存日志只有启动段，不能宣称正常退出序列。本次证据单独保存在 `build/mi-parameters-20261117/game-98928/post-deployment-game.json`，不改写原部署回执。

## 参数实现

删除加载时枚举全部标量值域及参数图像组合的旧链。运行期只有一份已提交的 4096×float4 CPU 图像和 revision，按实际到达的参数写入模拟整段 tape；接受时一次提交，取消时保持原图像和 revision。

每个执行 flight 共享 `Dx11ParameterPages`，为每个实际 reader 冻结图像，连续不变 reader 复用版本；每 packet 最多 64 个同时不同的 reader 图像，容量按 action 数和内存预算预分配。**64 限制同时 reader，不限制历史参数值**，不会覆盖在途数据或扩大池绕过断链。VS／PS t120、FormatText／RenderText、DebugOverlay、Mouse 共用这一 transport，删除各自独立参数页路径。完整 RGBA32F Texture1D ABI、默认值和正负零位保持。

上传只发生于真实 reservation 及内部观察抑制之后，沿既有 owning context／queue／fence 和 quarantine 保留资源；不增加每 draw Flush、CPU 空等或按 Present 返回退休。packet 初始 revision 与当前提交状态相符才可预留。

原生 Present PRE／POST 接受连续参数、TIME 和完整标量区间，移除有限值域与 text／mouse／overlay 专属槽位门。纯 CPU POST 不再预留 GPU reader，active predicate 不会阻止 CPU 提交；真实 GPU clear 继续拒绝未知条件执行。公共 SetParameter 入口拒绝 NaN／Inf，POST 失败回滚变量及 pending 参数并保留 PRE；这也覆盖此次独立复核发现的 CPU bypass 漏检。

仍保留整段提前准备模型；本轮**没有完成可在真实效果边界暂停／继续的有序 VM、通用 CustomShader／compute、keys 或完整三游戏 Core**。原生 DX12／Vulkan 的 MI 功能未扩展，既有其他后端纳入 Release 构建。

## 验证

同一个最终 DLL `8AA915E5` 的 **38／38 受控实际宿主**通过：

| 内容 | 数量 |
|---|---:|
| native／wrapped 基础绘制、原请求、拒绝、partial 禁止重放 | 18 |
| 两条 factory 路线的连续参数、参数 partial、真实 Present TIME／CPU PRE+POST 与 active predicate | 6 |
| 两条 factory 路线 × 两个 DX11 后端的 MI＋TAA | 4 |
| 两个 DX11 后端 off／pixel／compute／state-switch | 8 |
| 保留的 HDR NR 历史开／关 | 2 |

实际 DLL reader 通过绑定现场抓取 t120 后独立 GPU 读回，确认 PRE／POST 值不同、跨 Present CPU 提交和原 VS／PS t120 绑定恢复。参数 partial 使用真实捕获失效边界，确认已提交前缀不被原请求重放且 quarantine 保留。

两项公共定向 suite：生产语言／VM **8330**、DX11 plan **40** 项检查通过；语言 5 个翻译单元不依赖 Windows／图形 SDK。新增 NaN／Inf 负测与 native PRE／POST commit／discard／未知 TIME 回滚。独立生产 helper GPU fixture 在 WARP、硬件分别验证 **4100 图像／65 批／25133 项检查**，实际 shader 消费参数，真实 context fence 完成后才复用。该 helper fixture 不属于实际 DLL 或真实游戏测试。

HDR 历史开／关采用相同 90 帧输入，83 帧 RGB 差异 >1e-4，最大差约 0.03515625，有限且 alpha 精确保持；只证明受控宿主仍有历史输出贡献。完整 shared suite **显式跳过**，不是全套通过。初始 099CCB2F 候选及其回执保留为复核前历史，没有部署。

来源 `source-final/manifest.json`、总验证 `validation.json`、GPU `parameter-gpu-final/results.json`、公共 `common-final.log`、部署 `deployment-verification.json`、最终总回执 `delivery-receipt.json` 均位于 `build/mi-parameters-20261117/`。实际游戏加载本轮 DLL、MOD 像素及性能尚待用户手动新局。

## 接续与用户测试

用户可手动退出后重开原神，维持原配置，检查进入场景、移动／转视角、菜单及既有 SR／NR／FG 的稳定性；AI 读取新局日志。本轮合成宿主已经直接执行 MI 参数命令，不要求用户配置已知无效的 Rocket 整包。

后续继续 S3 有序效果边界与 query／store 真实依赖，再补通用 CustomShader／compute 和 keys，并对固定三游戏 Core 逐项闭合。公开 Core 21／4／16 INI 能加载但仍有必需语义编译拒绝；用户 Rocket 的 `CommandList\GIMI\SetTextures` 完整闭包尚未支持。保留 GIMI／ReShade／HUDless／FG／NR 等现有问题，禁止以部署或空配置游戏启动当作完整 MOD 验收。
