# Sol 执行交接：原神 NR 交替闪烁 / F6 自管 HoYoShade BeforeSR

2026-11-16，UTC+08。工作区 `D:\CODE\DLSS5_NEXT-workers\f6-rewrite`，分支 `codex/f6-rewrite`。从**当前工作树**接手，不从干净 HEAD 重新开始。本轮交接仅写计划，不开始下一批实现。用户已确认 FSR→DLSS 修复；不要重查工厂、Draw，不恢复 F6 内部 FSR 捕获。

## 0. 有什么可以直接用

| 项目 | 已有证据 | 不代表什么 |
|---|---|---|
| 已提交的 F6 `d05dc23` | V1 Evaluate 的 `auto + Stage=1` 和省略 Enabled 都按有效设置查询本次原始资源；SDR 只由匹配当前输入的生产者声明授权。旧 `7f15810` 在 auto/default 均 exit 1，off/其他阶段通过；新 DLL 的 9/9 实例通过，typeless/auto/default 各 6 次准入。 | 不证明游戏 Neo 能给出 SDR；不证明过滤器或 NR 实际上屏。 |
| 构建与安装身份 | Release x64 编译 exit 0，`build/out/OptiScaler.dll` SHA-256 `CCD0EAEDE6750994031555CA75DA62C2B7323AD92680F5B6058C96E4A7C88FCA`。磁盘 `local/F6-ASI/OptiScaler.dll` 是 `B81F992EB024EFCA91729CDA6CBFFC24F2E5E194D61937D8E1CA7235229BA3EF`；PID 297484 的加载标记为 `3de4270`。 | **新 DLL 未部署**；五个未提交文件也不在上述新 DLL 里。 |
| 本局 NR | 02:56:21 原神 PID 297484：249 个成功 current-output 回执、553 次向 FG 目标复制；206 个区间观察到先写 NR 后再次 raw copy、等待新源。日志实例请求 6，行 54668–54697。 | 不是 553 张真实显示帧；未证明第二次 Present 的 HUD/画面相同，也未证明 FG 生成帧颜色。 |
| 单实例旧路径的红测 | 固定身份的真核 + WARP，保留 DX11 交换链和 DX12 设备，不创建 DX11 效果实例。`single-color -TypelessInput` 连续 160 次 `natural-runtime-unavailable-or-ambiguous`，最终 `FAIL: two filtered source pictures without a DX11 donor`。 | **生产执行仍要求自然 runtime，且连接仍是 existing-only**。现在没有 F6 自主加载器，没有单实例绿测。 |
| 回归状态 | 定向 BeforeSrInput / NR ColourTransaction / NrPresentationSource / NrPresentationOutputWarp 均通过；该次显式跳过 shared 回归。另有此前已启动的完整回归，见下列日志。 | 交接时没有核到该完整回归的终态；先读结尾和退出结果，不能当作最终候选全绿。 |

证据： [旧 DLL 红测](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/f6-eval-v1-20261116-033807-237/result.json)、[新 DLL 九例](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/f6-eval-v1-20261116-034712-560/result.json)、[Release](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/f6-autosr-release-20261116.log)、[定向回归](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/f6-autosr-targeted-20261116.log)、[公共回归](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/f6-autosr-common-20261116.log)、[单实例红测](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/f6-single-red-20261116/result.log)、[实际局及日志](D:/CODE/DLSS5_NEXT-workers/Neo-FSR-Bridge/build-neo-release/investigation-nr-flicker-20261116-030300/session/)。前次计划作证据索引：[11 月 16 日调查](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/docs/F6-NR-PRESENT-HOYOSHADE-PLAN-20261116.md)。**用户之后已允许 F6 自管核心，前次计划的 existing-only 不再是产品目标。**

**恰好五个本轮未提交源码/测试文件**：
- [真实核心宿主](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/integration/tests/before-sr/host.cpp)、[夹具 runner](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/integration/tests/before-sr/run.ps1)：新增 `single-color`、`single-depth`、`single-mxao`。目前只验证了 color 红测。注意 host 的 `Testing::ConnectHost` 仍传 `natural.ini`，而 single 夹具只写 `ReShade.ini`；先统一入口，旧版红测确认的直接返回原因仍是无自然 runtime，不是配置文件读取成功。
- [HoYoShadeSelection.h](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/integration/HoYoShadeSelection.h)：草稿 `CaptureAccess::SoleRuntime`。 [HoYoShadeDepthSemantics.h](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/integration/HoYoShadeDepthSemantics.h) / [实现](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/integration/HoYoShadeDepthSemantics.cpp)：草稿 `InspectCurrent`。**这三处尚未接入、验证，不要原样当成既定设计。** [HoYoShade.cpp](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/integration/HoYoShade.cpp) 与 NR 生产代码没有本轮未提交改动。其余已有 dirty 文档、工具及邻库改动不属于这批，不 reset、不 checkout、不整仓提交。

## 1. NR 闪烁：先做真实像素红测，再决定改哪个生产者

**第一项动手工作**：扩展隔离宿主，不动游戏和模型。组合 [Neo 真交换链宿主](D:/CODE/DLSS5_NEXT-workers/Neo-FSR-Bridge/Dx11FsrBridge/tests/create-routing/Host.cpp#L235) 的 ForHwnd / Present / Present1 与 [F6 真 SR 宿主](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/inputs/tests/F6EvalReceiptHost.cpp)。宿主获准使用隔离配置与真实 NGX/NR runtime；禁用宿主内 ASI、不读游戏 profiles、不启动游戏。若路由依赖 exe 名，可给测试专用 exe 使用匹配名并验证真实 wrapper 身份，不能把宿主说成游戏。真 NR 不可用时可先用像素哨兵验证采样位置，结论标记“测试写者”，不替代真 NR 红测。

- **观测点**：在[外层复制 / Present](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/with_dx12/dx11_with_dx12_sc.cpp#L534)实际交给 FG 的 backbuffer 上读回，分别采 raw copy 后、[NR 发布后](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/shaders/dlssnr/DlssNr_GenshinPresentation.inl#L268)、FG 基帧实际输入。使用夹具限定的读回，在真实所属 queue 排序、等该读回自己的 fence；不上线逐帧 readback。wrapper 的公共 `GetBuffer` 转发至 `_real`，**不能**当 FG 输出。可以通过测试构建用窄观察点拿函数已有的实参；不用私有成员偏移。无 SDK 生成帧身份时注明 unknown。
- **必须区分的输入**：A Evaluate 一次后对未改内容 Present 2–4 次并轮转两个 FG 缓冲；同一纹理/同一 SR token 中途只改 HUD，然后换整幅画；B Evaluate skip/失败；随后 C 成功。记录 source/attempt、DX11/FG index、资源身份、队列、fence 值、图像标记、模型真实写入次数和 FG 封存次数。FG 开/关分组。基帧交给 FG 已对而显示闪，不再改复制层，转查生成/显示。
- **绿测与架构**：模型和历史按源只推进一次，FG 基帧按源封存一次；最终颜色由一个呈现提交者决定。对确认未变的成品允许多目标发布，热路径优先替代已有 raw copy，不追加另一份全图拷贝。对 HUD/整图改写必须保留当前版本；A→失败 B→成功 C 应得到 `NR(A), raw(B), NR(C)`。新尝试、resize、换链、关 NR 撤销旧资格；已有 GPU 读者按**最后实际消费**队列/fence 和成功 Reset 退休。`Ready`、CPU 返回不作退休证据。
- **关键决策门**：[SourceClock](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/runtime/NrPresentationSource.h) 只能认证 SR 源，不能认证最终像素版本；普通 Present 无 dirty rectangle，当前 Present1 还丢参数。把版本放在真正拥有最终写入的生产/合成边界；必要时正确传递 Present1 参数，但参数/指针/奇偶不是全图相同的证据。若安全区分不了“重复成品/新 HUD/新场景”，保留当前原图并报告缺失的生产证据；**不交付重放上一帧、不重跑 NR、不跳过 Present、不加全局 Draw hook、常驻 GPU 比较或额外池**。NR 卡住就转做第 2 项，不让整条线等待实机。

## 2. HoYoShade：运行两个图形设备，但只创建一个效果 runtime

**选择**：原神外桥 + DX11-w-DX12 的 BeforeSR 先实现 **F6 管理的单 DX12 效果实例**。DX11 游戏设备和交换链仍正常工作，但没有 DX11 ReShade runtime。单实例读取用户现有主 `ReShade.ini`、preset、顺序和实时值；效果必须写回本次 SR 输入，不能移到 Present。外部核心已装入的旧模式保留为兼容路径，不宣称其双实例问题已解决。

1. **先接渲染器，不先抢着 LoadLibrary。** 在真核宿主用唯一显式主 INI、受控加载、DX11 与 DX12 都真实存在。将[阶段调度/记录](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/integration/HoYoShade.cpp#L1407)里的“选择来源、是否需抑制自然 Present”与“实际 DX12 资源、队列、输入和提交”分离。外部模式仍需原有自然匹配/抑制；F6 自管模式由唯一已验证 runtime 作为选择来源，无自然 donor、无需抑制。**不用造假的 `State::Natural` / epoch；不要复制一份 RecordStage。** 保留当前桥输入的区域/颜色/代次以及原有深度 reader 和 copyback 消费验证；无声明或其他阶段不能搭便车。
2. **目标是少做工作，不只是少写一个 INI。** 单模式中禁用自然→私有配置快照、重复实例、排序/值同步回自身、重复扫描目录/枚举整份技术库。第一次实际 reload 后读取当前选择；在真实 reload、preset、启停、重排、相关手动 uniform 或 generation 改变时刷新。动态 uniforms 让 core 自己更新。按同一 runtime / list / RTV 的 begin→technique→finish 和真实 fence 验证写回。直接模式不得修改用户宏、保存 preset 或生成私有 INI；深度方向由真实输入和编译定义核对。草稿 `InspectCurrent` **没有证明已编译宏/实际方向，也未证明每帧扫描的开销合理**：用真实 reload 代次 + 当前启用效果检查覆盖关系，缓存验证而非每帧全图/全库扫描。若方向不匹配，禁用依赖深度的效果并报具体原因；不偷偷改用户文件。需要支持实际相反方向时，先验证既有深度供给能否按目标约定提供正确纹理，不能仅翻状态位。
3. **把真核红测变绿再接启动**。`single-color -TypelessInput`：两个源帧整图红通道从 32 到 64，其他通道/alpha 保持，部分区域外不改；无 donor 抑制、无 Present 二次绘制。`single-depth`：非对称深度图、正确方向、反向 Z、错帧/缺深度不能绑定旧值。`single-mxao`：实际 Launchpad→MXAO、同帧深度、顺序与像素差；再换图案验证不是旧 normals。修正夹具只使用主 INI；运行期统计 DX11 init=0、DX12 init=1、稳定期间 peak live=1，resize/改配置/切开关不能在旧 GPU 持有者未退休时创建第二个实例。fixture 结束核唯一主 INI、没有编号副本，检查原配置/preset 的实质内容未被 F6 改写；老模式 `color/depth/launchpad/selection-cache` 不可退化。
4. **产品启动所有权**：[当前连接入口](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/integration/HoYoShade.cpp#L2718)先判进程中已有核心。已加载则验证 pinned 身份/API20，保留外部 ownership；发现多个、错误核心或 ABI 则明确拒绝，绝不补载一份。无核心、已选择 BeforeSR、能从已授权的安装布局确定唯一 pinned `HoYoShade/ReShade64.dll` 和用户现有游戏主 `ReShade.ini` 时，才在 **DllMain 外的单一启动任务**建立自管模式。不要硬编码本机盘符、递归扫描磁盘、从 preset/shader 路径猜 DLL 或创建/删改用户配置。若布局不确定，报明确状态，不去碰启动器。第一次加载之前使用固定核心支持的 `RESHADE_DISABLE_GRAPHICS_HOOK`，只针对本次进程已有/临时设置，保存并正确恢复进程环境；已加载后再设无效。不要照抄宿主的 loading/input/network 全套测试设置。验证预加载实际文件身份、显式路径、注册一次；若外部抢先/另有加载者、设置切换或配置不符合单实例前提则不宣称 self-owned。禁止在 Evaluate/Draw/Present 热路径加载或扫描。核心只在功能有效时请求；其他阶段保留确定的兼容行为或清楚报告需要外部所有者，不静默改 placement。
5. **单独测产品加载**：实际 F6 DLL + 两个图形设备；宿主这次**不得自己 LoadLibrary 核心、不得预设禁 hook 环境变量替 F6 过关**。覆盖核心缺失、身份/导出错、外部已先到、重复启动、默认/显式关闭、resize/重建。统一报告“连接者、核心路径/身份、主 INI、DX11/DX12 runtime 计数、选择、颜色准入、深度绑定、执行/写回”中真正观测到的项。若外部模式能证明两个设备下同样只创建一份 runtime/INI 且先于 SR，并且成本不高于自管模式，才考虑替换默认方案，不同时启用两个加载者。

## 3. Neo→F6：消除游戏 BeforeSR 的独立数据障碍

[Neo BeforeSR 输入生产点](D:/CODE/DLSS5_NEXT-workers/Neo-FSR-Bridge/Dx11FsrBridge/NgxBackend.cpp#L3177) 交出资源/视图但未填 `color_transfer`；[测试](D:/CODE/DLSS5_NEXT-workers/Neo-FSR-Bridge/Dx11FsrBridge/tests/F6ReceiptProvider.cpp#L392) 目前明确期望 `unknown`。这与核心是否加载相互独立。邻库已有并行未提交工作；先读 producer，只有在能分离改动且有真实编码证据时才修改桥。

- 在实际颜色生产/拷贝点绑定原纹理、view、目标、extent/区域、instance/frame 和内容编码；支持且已证实的 SDR 才声明，HDR/未知继续拒绝，不以 `NgxHdr=0`、typed SRV、最终 G22 代替输入内容。AO 关与 AO 开分别验：AO 生成新颜色时需独立输出契约，不借原图证明。**若拿不到可靠声明，只发布核心/宿主已验证的进展，不承诺游戏 MXAO 可用。**
- 组合验收是 **真实 Neo DLL → 实际 F6 → 唯一核心滤过的当前输入 → 同次 NGX SR 输出读回**；用可辨识探针和禁用对照，不能只匹配日志。需要动桥时测 NGX ON/OFF，并保留既有 FSR→DLSS 直连。无需为此改捕获路由、工厂或 launcher。

## 4. 保存点、测试指令与真实验收

- 实现分批保存：**N1** 呈现红测；**N2** 有最终内容权限才提交 NR 修复；**H1** 单核 stage+像素；**H2** 单核启动+真 DLL 宿主；**B1** 有证据才提交 Neo 声明。只提交明确列出的本批文件。无默认 push、无新安装包、无启动器/ASI/profile 修改。每批留下旧负控、新正控、产物身份和未到达的层。构建、部署、加载、画面、性能分别记。
- 以下在 F6 根目录用 PowerShell；`<本批新目录>` 必须是全新的 build 子目录，避免遗留 INI/日志误判。保存点后重建 Release x64 再验证最终 DLL；更改公共接口需覆盖 DX11 / DX12 / DX11-w-DX12 / Vulkan / Vulkan-w-DX12，不把编译当设备实测。

```powershell
./OptiScaler/integration/tests/before-sr/run.ps1 -Mode single-color -TypelessInput -OutputDirectory 'build/<本批新目录>/color'
./OptiScaler/integration/tests/before-sr/run.ps1 -Mode single-depth -TypelessInput -OutputDirectory 'build/<本批新目录>/depth'
./OptiScaler/integration/tests/before-sr/run.ps1 -Mode single-mxao -TypelessInput -OutputDirectory 'build/<本批新目录>/mxao'
./build.ps1
./tools/tests/Test-F6EvalReceipt.ps1 -Artifact ./build/out/OptiScaler.dll -DlssRuntime '<现有已核身份的 nvngx_dlss.dll>'
./tools/tests/Run-CommonCoreTests.ps1
# 全部相应门槛满足、进入部署时才执行；脚本默认是 official/F6，必须覆盖 BuildId。
./tools/runtime/Deploy-F6.ps1 -Artifact ./build/out/OptiScaler.dll -BuildId 'local/F6-ASI'
```

- 部署前后核 SHA、构建标记、file ID、硬链关系；可写则原位更新，被占用只写 `.next` 并报**待替换**。不查杀游戏、不自动启动测试。仅在候选能回答明确的实机问题时才请用户开新局，按新 PID / 加载标记匹配。
- **用户手动实机验收**：① FG 关/开分别看基帧、生成帧和实际显示是否仍在 NR 前/后间切换，移动 HUD 不冻结；② 不由 launcher 重复注入核心时，F6 是否加载唯一核心、一份主 INI、BeforeSR 效果只画一次；③ 同局开关 MXAO，看深度、阴影和 SR 消费；④ 同分辨率/同队列/同功能状态比较重复复制、模型 dispatch、核心实例数及 GPU 时间；不得以降低功能或宿主 FPS 报称优化。Reflex/长期性能、弱 NR 拖影、HUDless、XeFG 不混入本批。
