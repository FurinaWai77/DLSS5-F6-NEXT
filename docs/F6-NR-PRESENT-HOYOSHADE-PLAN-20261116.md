# F6 最终修复计划：NR 前后画面交替与 HoYoShade BeforeSR（2026-11-16，UTC+08）

本轮产物是计划。三名新建的 `gpt-6.1-sol/high` 子智能体只读检查 NR 发布、FG 消费、HoYoShade 连接／声明，主会话独立核对实机日志、代码和磁盘身份。未改产品、启动器、配置、profile、ASI 或核心；未构建、部署、运行游戏。用户确认 FSR→DLSS 已恢复，不重开工厂/Draw 调查。

## 已定位到哪里

- **本局**：原神 PID **297484**，02:56:21 开始。实际 F6 日志标记 `3de4270`；Hub 记录对该 PID 注入 `FSR-neo-AO.dll` 和 F6。对应磁盘 SHA 前缀分别 `F7FAF8E0`、`B81F992E`（不是内存映像哈希）。Neo 配置快照 `NgxProvider=external`、`NgxBeforeSrAo=0`。`7f15810` 是已验证但未部署的 F6 typeless 候选，不能用其测试代替这局。
- **可复查的原始证据**：[Neo 与游戏局留档](D:/CODE/DLSS5_NEXT-workers/Neo-FSR-Bridge/build-neo-release/investigation-nr-flicker-20261116-030300/)；[F6 完整日志](D:/CODE/DLSS5_NEXT-workers/Neo-FSR-Bridge/build-neo-release/investigation-nr-flicker-20261116-030300/session/opti-configured-784CEF0274B47D8E-OptiScaler.log) SHA `893F516A1B9CD172643E2E2E23C9F94779B6DB58273D780036B2A487E0C39BE6`；桥日志 SHA `9C1C1F564F8DBE4C1C373E2A50DB73AE1B89F7C1CA96C02A9F36A4F50CFF9FC1`。
- **闪烁**：V1 请求 1–249 均 `status=2 result=1`。以每条回执到下一条回执（最后一条至日志结束）分组，有 **553 次** `dx11Index/fgIndex` 复制记录；每区间分别有 1/2/3/4 次复制的区间数为 21/153/74/1。**206 个区间**先记录 NR 写入再记录等待新源。例：请求 6 行 54668，54669–54678 复制到 FG buffer 1、写 NR、Present 成功；54679–54688 复制到 buffer 0、等待、Present 成功；54689–54697 又复制并 Present。`Late::Say` 只记状态变化，全局 227 写入提示、229 等待提示、1 次预热，不是逐帧计数。回执/指针/Present 返回值不证明上屏像素，也不证明两个 DX11 图像内容相同。写入出现在两种 FG index，不能按奇偶修。
- **核心**：本局启动 `Enabled=auto, Stage=1, latchedEnabled=true`（行 245）；连接结果 `core-not-loaded, accepted=false, core_load=existing-only`（1336），BeforeSR 被同一原因拦下（54215、66484），未走到深度绑定。Hub 记录已安装 HoYoShade，但此局只看到 Neo/F6 的注入路径；不能据此推断用户点击了哪个开关。正控 [PID 299876 的原始快照](D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/log/sessions/20261116-023433_YuanShen_299876/) 记录 Hub 将 F6 排在 ReShade64.dll 之后，核心自身产生日志，F6 API20 注册成功；286592 也注册成功。安装盘上 `HoYoShade/ReShade64.dll` 符合现有固定 SHA `0CEE63F9…`。核心存在于磁盘、已装入该 PID、注册成功、效果拿到深度是四件事。
- **另外两道 BeforeSR 门**：本局输入为格式 27（RGBA8 TYPELESS）、`input_query=no-export, producer_color=legacy-input`（如 54214）。Neo 本局对应的磁盘 DLL 的 PE 导出表**确有** `Dx11FsrBridge_QueryBeforeSrFrameV1`。启动/UI 的 auto+BeforeSR 是开，而 V1 Evaluate 读 `value_or_default()`，auto 是 false，因此未执行查询仍打印默认 `no-export`。`7f15810` 也保留这个判据，不能只换 DLL。另据 Neo 当前生产源码和其测试，V1 发布原始 SRV 读法，但 `color_transfer` 默认且未填，为 `unknown`；本局没有查询到声明，不能说游戏已经观测到某个 transfer 值。仅打开核心或查询仍不足以承诺 MXAO。

## 1 · 优先修呈现：一次 NR 求值，正确供给每次显示输入

**先让旧产品在像素测试里失败，再改呈现所有权。** [DX11→FG 复制与 Present](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/with_dx12/dx11_with_dx12_sc.cpp#L534) 每次先复制原图；[原神 NR 发布](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/shaders/dlssnr/DlssNr_GenshinPresentation.inl#L69) 则按源只认领一次，第二次 `Available=false` 后直接返回。两条各自合理的规则组合，会让旋转中的显示目标重新拿到原图。没有证据要求改 NR 网络、历史权重或 FG 倍率。

1. **红测**：沿用实际 F6 DLL、DX11-w-DX12 交换链和生产复制/NR 发布路径；用可区分的场景 A/B、NR 输出和 HUD 标记，读取每次交给 FG 的真实 backbuffer，能取到则一并读 `PresentColor`。一帧源执行一次 Evaluate、2–4 次普通 Present/Present1、两个 FG buffer 轮换。旧版本应在同一未变内容的后续呈现读回原色；只跑 `SourceClock`、mock 或断言日志不算复现。加入两个反例：同一 DX11 指针中途改 HUD / 改整张画、A 后 B Evaluate 提前 skip/失败（A 不能再认领 B）。同时记录当前源→raw copy→NR 发布→FG 输入，用真实 owner/index/queue/fence 对齐。区分源 Present、外层重复、SDK 输出和物理显示，不能按回调数猜类型。
2. **实现方向**：把[源准入](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/runtime/NrPresentationSource.h#L29)的「可否运行模型」与「这次拷到哪个呈现目标、应该拷哪个成品」拆开。由 DX11-w-DX12 外层单一提交者做颜色选择，不让 raw copy 与 NR 成为互不知情的两个最终写者。NR+细节仍只执行一次，FG 仍只为该源封存一次输入；重复显示同一**已认证、未变**成品可发布到当前旋转目标，优先复用现有已排序的工作资源与 copy 阶段，能替代整图 raw copy 就不追加等量复制。不重跑模型，不跳过真实 Present，不强行返回成功。
3. **准入条件**：源 feature/context/generation/ordinal、最终呈现内容的生产者与写入版本、swapchain 代次、区域/格式和读写队列均相符，且 NR 成品已经正确提交。相同 source token、纹理地址或“还没有下一次 Evaluate”都不能证明 HUD/游戏像素未变。若现有接口拿不到最终内容版本，先在拥有最终成品的生产/合成边界确立版本，再分发；有独立 HUD/后处理更新时保留当前层，否则明确报告无法判定、呈现当前图，**不拿上一帧遮闪**。若测试显示这些是真正的新场景而非重复发布，回到新场景生产边界补当帧交接，不把新内容标成重复。如果无法在当前接口安全区分，不交付伪修复。
4. **失败/生命周期**：新源尝试（含 skip、feature release、未 copyback）、resize、换链/代次、关 NR 撤销旧成品资格，不影响其他 feature/stream。warmup、关效果、明确没有写入 → 当前原图；提交/Signal 不确定 → 保留既有阻断及隔离，不伪装原色成功。复用现有槽须纳入最后实际消费者的 queue/fence 和成功 Reset，不能把第一次生产完成当成后续读者退休。无新池、无全局 Draw hook、无逐帧 CPU 读回或常驻 GPU 比较。
5. **绿测**：同一源每次呈现期望 `NR(A), NR(A), …`，模型/历史推进仅一次；新源 B 不显示 A，HUD 改变不冻结/丢失。成功→可证明未写的失败→成功应得 `NR(A), raw(B), NR(C)`；延迟 fence、失败 Reset、尺寸/环轮换、NR 关闭、FG 关闭/开启都覆盖。若 FG 的实际输入始终正确而屏幕仍闪，转为采样 SDK 输出/显示；无受支持生成帧身份写 `unknown`，不用倍率当显示证据。不为当前问题改 XeFG、HUDless 或 ASI。

## 2 · 核心：先解决同局加载所有权，再验证热连接

- **保留一个加载者**：现有产品约定由 Hub 提供受支持的 HoYoShade 核心，F6 负责连接、安排阶段。用正控的既有启动组合验证 Neo + F6 + 外部核心；游戏与启动器选择都由用户操作。这局只有 F6/Neo 时，F6 应明确显示「本进程未发现 HoYoShade 核心；请使用现有启动器加载 HoYoShade」，而非归因于深度、shader 或未安装。不在 F6 里搜索/加载第二个 ReShade，不把普通 `Plugins.LoadReShade` 当修复，不改启动器或 profiles。若需求改为 **F6+Neo 不经 Hub 也必须自行加载核心**，另列产品所有权变更，不让两个加载者竞争。
- [连接入口](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/integration/HoYoShade.cpp#L2718) 只枚举当前模块，验证既有身份、导出及 API20 后注册；当前连接最多约 30 秒，失败后一次性 `connectStarted` 阻止重连。用独立宿主分别测核心先到、稍晚到、超时后由外部加载再显式重连、缺失／重复／错误身份、已注册重复请求；旧版必须在「超时后重连」失败。修为每次明确的新连接请求最多一个后台任务，成功只注册一次。不在 Draw/Evaluate/Present 热路径扫描模块，不因渲染状态改变无限重试，关功能不启动新任务。
- UI/日志由同一个结果驱动：未请求／等外部核心／发现但身份或 ABI 被拒／已注册但未观察到匹配的自然 runtime／颜色或深度准入失败／效果已提交。API20 注册不等于选中技术运行；同步核对完整启动顺序，有真实 runtime/techniques 才进入下一步。保持自然 ReShade 配置，不恢复用户撤回的独立配置。

## 3 · BeforeSR：统一 auto 策略，把生产者声明送到真正的输入

1. [实际 DLL 回执宿主](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/tools/tests/Test-F6EvalReceipt.ps1#L44) 现在把 BeforeSR 写死为 `true`；新增 `auto + Stage=1`、省略 Enabled、显式 on/off、其他阶段。正例检查实际被调用的查询和当前资源/代次，而非仅检查最终 SR 像素。以 `3de4270`、`7f15810` 区分旧 typeless 不支持与 auto 根本不查。把 [V1 Evaluate](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/inputs/NVNGX_DLSS_Dx11.cpp#L935) 改成与渲染阶段一致的本次有效设置快照；显式关闭/其他阶段零查询；未请求、调用方无导出、无同次匹配、声明非法分别报告。保持同线程、原参数袋和现有 V1 ABI，不扫描进程寻找同名导出。
2. **分清 Neo 和 F6 的责任**：[Neo 生产声明](D:/CODE/DLSS5_NEXT-workers/Neo-FSR-Bridge/Dx11FsrBridge/NgxBackend.cpp#L3177) 必须从本次实际输入的生产者取得可核实的内容编码，绑定实际原纹理/视图、拷贝、区域、instance/frame；只有证实支持的 SDR 才声明。优先通过真实 Neo→F6 组合验证，不能拿宿主伪造的 `srgb` 描述当生产证据。Neo 原生 AO 若产生新颜色需自己的输出契约，不能借 AO 前视图；此局桥 AO 是关的。源没法证明就维持 `unknown`，把阻点交给桥维护方，不改 FSR 捕获/Present 路由；不从 SRGB view、`NgxHdr=0` 或最终 swapchain 猜 transfer。
3. 保留 `7f15810` 的 storage/view/transport 绑定；[F6 准入](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/OptiScaler/integration/HoYoShadeBeforeSrInput.h#L44)对该 Neo 输入不得以 legacy 的最终 G22 输出替代输入声明。增加 typed 输入无声明但输出 G22 的负控，unknown/linear/PQ、错资源/区域/错帧、缺深度保持可解释的拒绝。复用原来的 BeforeSR 深度读取与归还，正常继续 SR；不静默切 Present 滤镜。
4. **验收梯级**：核心注册 → 匹配自然 runtime／技术 → 生产者声明获准 → 同源同帧深度绑定 → 效果实际写入、被 SR 消费。宿主逐层验证 `color`（整图及局部）、`depth`（有效/缺失/反向 Z／错帧）、Launchpad→MXAO 的像素差、作用区域和 SR 前顺序；不得将同一技术在自然 Present 重画一次。最后在用户新局核同 PID、技术状态与实际 MXAO 画面。

## 保存点与交付

- 每条线先保存旧版负控、后保存修复与定向回归。先做 NR 像素复现；核心连接、auto 输入测试可各自完成，不以反复启动游戏代替宿主。前一线卡在权限/生产者身份/显示可观测性时，记录缺什么并继续独立项。
- 完整候选再做 Release x64 及公共回归；公共接口覆盖 DX11、DX12、DX11-w-DX12、Vulkan 原生和 Vulkan-w-DX12，编译闭合与实际 GPU 验证分列。若桥需要改声明，由桥侧验证 NGX ON/OFF 与真实外部 F6 组合；不默认推送或切换桥候选。
- 分列构建、部署、新 PID 加载、实机画面。以后执行交付才核 SHA/文件 ID/硬链接，F6 仅原位覆盖既有 `local/F6-ASI`，占用则 `.next` 待替换。闪烁分别验 FG 关／开；核心、深度、MXAO 和实际显示单独验收。弱 NR 拖影、长程性能/Reflex 不归入这次修复，不用关闭功能换取通过。
