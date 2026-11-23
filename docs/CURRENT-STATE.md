# F6 当前状态

## 原神 NR 重构收尾已部署（2026-11-21，4744D887）

原神用户已确认 `B0BF9909` 无可见人物拖影、效果优于旧「最终稳定」，其完整 NR 设置已归档。`4744D887` 与验收版的 NR 着色器字节码一致，在并行 MI 修复 `7D8DC1E7` 上只合入 NR 菜单整理和按需贡献读回。实验着色器没有可重复收益，未发版。合版通过 90 帧离屏回放及四路 MI 验证，已原位部署 `local/F6-ASI`，四条硬链接、原神 INI 已核对，无 `.next`。合版实机加载和显示延迟未测。[实测配置、性能对照与回执](F6-NR-CAMERA-HISTORY-20261121.md#原神实测通过的设置)

## NR 场景亮度历史已原位部署（2026-11-21，1CE4CEE5）

DX12 最终场景重构以半分辨率稳定 NR 相对原画的亮度，全尺寸单独验证人物移开后的遮挡。预设 A、大尺度光照 1.40 的同帧回放中，转镜远草亮度编辑波动降低 46%，新露地形及石面与当帧 NR 逐位一致；新露草仍有少量差异。相同 1600p 离屏负载，历史段 GPU 中位数从 10.19 降到 1.42 ms。`local/F6-ASI` 已核对，无 `.next`；游戏内人物拖影与端到端延迟待手测。[实现、对照与部署回执](F6-NR-COMPACT-LIGHT-20261121.md)

## GIMI TBuffer 短视图修正已部署（2026-11-20，待实机）

角色蒙皮不再要求原 TBuffer SRV 覆盖反射着色器声明的整个数组；仍校验真实格式、视图字节范围、所有权、代次、映射及写入覆盖。Release x64 `BC870399938575126E2B008ADECAE6031CE2C548BAE620724C4187285DB0AD1B` 通过四条 DX11 路线的 TBuffer、SO 范围与旧尾段隔离回归，共 8 项；旧 DLL 复现短视图拒绝。北京时间 14:24 原位更新 `local/F6-ASI`，安装位与原神缓存读回哈希一致；实机待验。详见[MI 实测记录](F6-MI-ROCKET-LIVE-20261119.md)。

## NR 前移场景历史采样修订（候选，2026-11-19）

场景历史重投影先检查深度，后检查双线性 tap 权重；零权重的远层 tap 也可能触发边缘降权，使有效同表面修正随亚像素移动变弱。现已先跳过零权重 tap，并重生成两个 DXIL 场景历史变体。未构建 DLL、未做前移回放或实机验收，因此远草明暗变化仍未确认改善，也未部署。见[问题与范围](F6-NR-FORWARD-EDGE-20261119.md)及[着色器生成回执](../build/shaders/evidence/nr-forward-edge-20261119/shader-receipt.json)。

## NR 高光热调修复已部署（2026-11-19，989CBBFA）

16:25 原位更新 `local/F6-ASI`。调整最终 Look 会让场景重构以当前编辑重新建立历史。真实预设 A 在同一段草地输入上分别以高光 0、2 输出了可分辨的亮部差异，放宽草层深度与严格设置重复组的远草波动接近。游戏新局的热调、草闪与人物拖尾仍待手测。[验证与对照图](F6-NR-LOOK-RESPONSE-20261119.md) · [部署回执](../build/nr-look-response-20261119/deployment-receipt.json)

## NR 层数、颜色与重构职责检查（2026-11-19，F15CF291）

`F15CF291` 于 15:04 原位部署。最终颜色／强度不会随模型层数重复混合；示例中的逐层同名旧键不生效。最终 Look 与逐层编辑器分开，场景时间重构不再复用最终高光上限。见[链路、验证与优化计划](F6-NR-CHAIN-OWNERSHIP-20261119.md)及[部署回执](../build/nr-chain-ownership-20261119/deployment-receipt.json)。

## 加载滤镜导致 SR 断流的修复已部署（2026-11-19，ECD01848）

原神 `78004` 在滤镜重载完成后失去新 SR 输出（2,282 次请求无输出，Present 继续）。修订版在托管滤镜于渲染中改变选中状态时，按实际滤镜 fence 收尾，只丢弃当帧滤镜结果，DLSS 继续读取当帧原色。Release `ECD01848` 通过真实 Neo、ReShade 和 DLSS 重载回归，17 次请求均交付当前输出，随后 MXAO 恢复使用当帧深度；完整 571 项目录也通过带深度的加载测试。部署会话从 `2C316422` 原位更新 `local/F6-ASI`，原 File ID 和四条硬链接保留，无 `.next`。用户手动新局待验收。[取证与验证](F6-BEFORESR-MXAO-20261118.md#加载滤镜后-dlss-sr-断流2026-11-19) · [部署回执](../build/filter-reload-sr-20261119/deployment-receipt.json)

## 新增超分前滤镜与首次启用保存已部署（2026-11-19，2C316422）

补齐 NiceGuy Lamps 和 iMMERSE ReLight 资源，沿用现有 qUINT SSR、MMJCelShader 和 DH_Anime 1.3；五项可从「加载全部滤镜」找到，默认关闭。F6 等待首次勾选后的运行时确认再保存，真核离屏验证一键启用、立即保存及新进程读回。`local/F6-ASI` 从 NR 版 `DE798BCA` 原位更新，保留 NR 修复、原 File ID 和四条硬链接，无 `.next`。合版通过三项滤镜 GPU 回归，游戏画面和性能待实机确认。[滤镜交接](F6-BEFORESR-MXAO-20261118.md) · [部署回执](../build/filter-shortlist-20261119/nr-merged-verified/deployment-receipt.json)

## TAA、HUDless 与超分前回交降耗已部署（2026-11-19，D3E0F065）

`local/F6-ASI` 由部署会话从 `572AE0D5` 原位更新，保留底栏帧率、MI 管线恢复和滤镜修复。复核原 File ID、四条硬链接及在位哈希，未生成 `.next`。崩铁 TAA 在共享路径下让 DX12 SR 直接读取槽内颜色、深度、运动向量；离屏 DLSS 两组连续性用例确认从第二次 Evaluate 起每帧省三次桥接复制，保留不兼容设备的上传路径。首次创建 DLSS 的耗时不再触发第二帧的额外历史重置。

DLSSG 在禁用 HUDless 或光流 NR 路径上提前跳过 HUDless 上传和捕获。原神 BeforeSR 的桥接私有输入随 SR 输出一并归还 DX11，减少一次队列 signal/wait；游戏可见别名仍提前归还，50 ms 积压等待预算不变。合版通过 6 项 TAA、10 项 Neo／滤镜和 4 条 MI 路线，另有 10 组定向源码回归。实机加载、画面、FPS 和延迟待用户手测。[验证回执](../build/f6-bridge-copies-20261119/footer-bridge-verified/validation.json) · [部署回执](../build/f6-bridge-copies-20261119/footer-bridge-verified/deployment-receipt.json)

## 底栏与帧率已部署（2026-11-19，572AE0D5）

`local/F6-ASI` 从 `6C76BA7C` 原位更新，保留其 MI 和滤镜改动。底栏使用短读数，保存与关闭保持同行；源帧与 SDK 输出使用约 0.4 秒滚动统计，继续只消费已有观测。Release x64、18 组 ImGui 布局和点击、帧率突变及 FG 状态用例通过。四条硬链接与原文件 ID 保留，无 `.next`。下一局待确认实际加载、显示及滤镜预设读回。[验证](../build/footer-fps-20261119/verification.json) · [部署](../build/footer-fps-20261119/deployment-receipt.json) · [滤镜手测与候选](F6-BEFORESR-MXAO-20261118.md)

## 滤镜预设修复与 MI 日记 46 已部署（2026-11-19，FFC05F5E）

MI `EA2A3039` 先由部署会话原位安装；滤镜合版 `FFC05F5E` 保留该批 MI 改动，再原位覆盖 `local/F6-ASI`。当时四条硬链接与 File ID 保留，无 `.next`。滤镜预设可从面板或底部保存；真实 ReShade 核心确认待提交数值写盘后重开恢复。同一合版通过 10 项滤镜 GPU 回归和四条 MI 路线共 8 项验证。后续 `6C76BA7C` 合入 MI 管线恢复，原神当局核对见滤镜交接。REST 仅评估为崩铁、绝区零 UI 定位参考，未安装。[滤镜交接](F6-BEFORESR-MXAO-20261118.md#滤镜滑条预设与编译定义2026-11-19) · [部署回执](../build/filter-slider-20261119/deployment-receipt.json)

## 植被修复、iMMERSE 汉化与 MI 合版已部署（2026-11-19，B12379DB）

北京时间 09:51，`local/F6-ASI` 从 `7A197FC5` 原位更新至 `B12379DB`。合版保留 `96C46CE4` 的植被增量、MXAO 等待和 MI 布局修复，加入六项 iMMERSE 滤镜汉化与 MI 多 mip 纹理修复。通过 10 项 Neo/ReShade/DLSS GPU 回归、28 项 MI 回归和真实 ReShade 核心的预设保存重开检查。原文件 ID、四条硬链接和 14 项受保护文件均保持；相同字节的 `.next` 已清理。新局待验收中文菜单、MXAO 连续性、植被及 4 号位面部。[滤镜与交付记录](F6-BEFORESR-MXAO-20261118.md#immerse-汉化与植被合版2026-11-19)

09:57 的原神 PID `49356` 已加载合版。至 10:01:27，8 组样本均确认两项超分前滤镜使用同帧深度并将结果交给 DLSS，仍记录三次等待超时。画面结果待用户反馈；MI 新诊断已交接给对应会话。

## 原神 MXAO 等待与 MI 布局修复已合版部署（2026-11-19，8BB82A53）

`local/F6-ASI` 已从 `F7A05327` 原位更新为 `8BB82A53`，四条硬链接、文件 ID 和现有预设保持，无 `.next`；保留已有 Astra NR 重构。托管 DX12 超分前滤镜在共享执行锁外等待上一批实际滤镜 fence，每批只等一次，等待预算 50 ms，超时保留本帧原色。等待中的帧仅在相关来源、设置或选中效果变更后撤销；被拒绝的竞争请求不会取消它。

MI 合入 `11888159` 的输入布局生命周期修复。旧局 PID `64220` 在布局表占用 182/256 时停采（候选、匹配、执行均为 0）；新布局登记随 D3D11 对象存活，按捕获代次读取。最终同一 Release DLL 通过 10 项真实 Neo/ReShade/DLSS 回归与 40 项 MI 离屏回归，四条 MI 路线均验证了同时持有 320 个布局时的连续面部替换像素。

合版后原神 PID `74472` 日志确认滤镜颜色有 7,201 个连续源帧交付 DLSS，抽样提交均匹配同帧输出和深度；后段仍记录一次 50.103 ms 的真实积压超时，随后恢复。游戏画面是否仍交替待确认。同局 MI 未再停采，目标 `60512E64` 仍无候选，待确认 4 号位何时出场及实际面部替换。[滤镜与部署记录](F6-BEFORESR-MXAO-20261118.md#原神滤镜等待与-mi-布局合版2026-11-19) · [MI 实机验收](../build/mi-layout-lifetime-20261119/live-acceptance.md)

## 原神 MXAO 交替闪烁修订已部署（2026-11-19，F7A05327）

用户手测 PID `59144` 时，无论 NR 开关，MXAO 与原色都交替出现。第 `2648–5686` 源帧均成功交付 SR 输出，只有 `1800/3039` 帧交付了滤镜颜色。离屏延后前一批滤镜的完成信号复现了后一帧走原色。新版在托管 DX12 BeforeSR 繁忙时等待同一实例的前一批滤镜，完成后录制当帧；空闲时不等待。合版含 Astra NR 重构和 MI 存活输入资源修复，已经原位部署并核对四条硬链接、12 项保护文件。真核积压探针、真实 MXAO 积压、Neo/F6/DLSS `10/10`、MI `36/36`、真实 NR 模型 60 帧回放已通过。实机连续生效及等待开销由用户手动新局核验。[验证与部署](F6-BEFORESR-MXAO-20261118.md#原神滤镜与原色交替2026-11-19)

## 原神 MI 活对象上限修复已合版部署（2026-11-19，6F9F942C → F7A05327）

`471E30DE` 实机 PID `68096` 从启动启用 MI，却在达到 4,096 个存活输入资源后停止捕获，匹配和执行仍为 0。旧 DLL 在原生和 interop 离屏负对照中复现同一停止原因。`6F9F942C` 移除输入对象计数上限，将缓冲区描述符规则移到计划加载时编译，保留实际字节预算、写入撤销和 GPU 退休检查。MI 修复已随 `F7A05327` 原位部署，合版通过全部 36 项 MI 离屏回归，四条路线均在同时持有 9,216 对纹理和 SRV 时完成面部替换像素验证。随后实机的下一处停采原因见上方布局登记记录。[断点、回归与交付](F6-MI-CLI-20261118.md#2026-11-19实机活对象上限与-mi-合版候选)

## 原神 MXAO 普通启动加载修复已部署（2026-11-19，530EE69B）

普通启动 PID `51728` 的五次相同启用请求反复切换预设，外部渲染目标另行编译；该局滤镜颜色交付为零。新版复用私有交换链的同格式工作缓冲，保留既有的未标注色彩模式，并让重复启用只打开 MXAO 参数。完整预设回放通过热启用、缺深度回退、保存重开与阴影读回；同一发布 DLL 通过 Neo/F6/DLSS 10 项和 MI 四路线 32 项。`local/F6-ASI` 已原位读回 `530EE69B`，保留四条硬链接，Neo 仍是 `6FAC1F11`。等用户手动测试新局和固定视角开关差异。[复现和验证](F6-BEFORESR-MXAO-20261118.md#普通启动的-mxao-加载修复2026-11-19)

## 原神 MXAO 热启用与 MI 合版已原位部署（2026-11-19，471E30DE）

以已装 `337F6E4C` 为底，`471E30DE` 让 F6 托管 DX12 滤镜使用独立队列，先完成预设和深度绑定再连接源帧，重载期间原始颜色直通。标准与反向深度的 ReShade 真核热启用、强制重绑、参数保存重开通过。最终同 DLL 的实际 Neo/F6/DLSS 10 项及 MI 四路线 32 项均通过。原位覆盖 `local/F6-ASI` 已核对 SHA、FileId、四条硬链接及 12 项保护文件，Neo 保持 `6FAC1F11`，无 `.next`。由用户手动新开原神，验证启用时持续出帧、同帧深度／DLSS 输出以及 MXAO 开关画面。[热启用验证与步骤](F6-BEFORESR-MXAO-20261118.md#471e30de-热启用修订)

## 原神 MI 资源生命周期修复已合入（2026-11-19，71A89D43 → 471E30DE）

旧版 `337F6E4C` 的普通启动局（PID `24272`）在 `03:35:14` 停在 `resource-ids`，比按 `4` 早 52 秒，匹配与执行均为 0。`71A89D43` 将资源和 SRV 的元数据交给实际 D3D 对象持有，写入撤销按对象归属，提交包仍按实际 GPU fence 释放。隔离 Release x64 与四路线 32 项 MI 回归通过；每条路线在 9,216 对纹理及 SRV 周转后都验证了面部替换像素。此改动已随 `471E30DE` 部署，尚未完成新局角色 MOD 验收。见[实机证据和合版保存点](F6-MI-CLI-20261118.md)。

## 原神 MI 纹理快照预算修复候选（2026-11-19，BA07A101）

`BA07A1015E83D39889BE07D7C93016BFD7298142AB07C96457B9E630FB01967D` 已通过 Release x64、四路线 16 项 MI GPU 用例和两项 MXAO SourceValues GPU 用例。纹理与非 IB 不再保存只用于创建哈希的字节；IB 仍保留索引窗口输入，真实写入仍撤销原内容。旧版 `BE563344` 在 128 MiB 对照中拒绝面部纹理，`BA07A101` 四路线均完成替换及 GPU 像素验证。移除了无读取者的 UAV 登记，并在 Present 记录全局捕获停止的首因和容量。该独立标识未部署；后续合版 `337F6E4C` 的首个停止点已在上文记录。见[验证和交接](F6-MI-CLI-20261118.md)。

## 原神 MI 自主 CLI 后续：TIME 已修，实机仍被捕获器耗尽阻断（2026-11-18，BE563344）

按本轮用户授权，与 F6 滤镜会话错峰完成管理员 CLI 启动、聚焦、入场、按 `4`、朝向相机与精确退出；未使用电脑控制技能。当前安装 **`BE5633442AF44B7B669AA36BEE73AB2A123DAA521D5D0181033B0FAA585637CC`**，Neo 保持 `6FAC1F11`，FileId、硬链接及 12 项保护文件保持，无 `.next`。最终 PID `45676`／FILETIME `134394805109437746` 实际枚举到该 DLL 路径和磁盘 SHA，退出 CLI、held process 和游戏 session 均确认正常结束，终态游戏数 0。

DX11→DX12 的真实源 Present 现在持有 `NativePresentScope`，在第一次 interop copy 前执行 PRE，并按原始 Present／Present1 HRESULT 配对 POST；来源携带已认证游戏 HWND，隐藏交换链和 FG 输出不另造 PRE。无全局 `[Present]` 的 draw TIME 也使用同一真实快照。`86F37D9D` 及后续三轮实机不再出现 TIME 拒绝；最终日志 `timeKnown=true`。

真实 PS-t0 暴露了另一项既有缺口：DEFAULT 纹理只登记元数据。现在允许写入覆盖完整、单 mip／单数组、仅 SRV、无共享等标志且带真实初始 CPU 数据的 DEFAULT 纹理复用创建哈希；原描述符与 CRC 算法保持，Update／Copy 立即撤销内容资格。RGBA8／BC7 的真实替换、写后原画恢复、无初始数据后上传仍拒绝，已在四条 DX11 路线上验证。不得把无初始数据对象的首次上传伪装为 `track_texture_updates=0` 的创建哈希。

**MI 面部仍未验收。** 最终菜单仍为执行 0／匹配 0／隔离 0；入场前后捕获器明确变为 `captureExhausted=true`，随后 draw 计数冻结，而 Session 接受状态与 TIME 保持。末个未捕获纹理的创建原因是 `no-initial-data`，不是已证明的目标面部。CPU 快照接近 128 MiB；尚未记录首先耗尽的具体表／探测槽，不能把 CPU 预算直接认作全会话耗尽首因。后续需补齐资源登记生命周期、首次耗尽原因与真实上传内容见证，不能简单扩大池或放宽拒绝。

`EC4FB602` 四路线 24 项最终有效宿主检查通过（其中 BC7 使用修正后的独立四项回执），旧版两个 DEFAULT 负对照失败符合预期；最终 `BE563344` 四路线 8 项 draw TIME／BC7 写入失效回归和两条 MXAO SourceValues GPU 回归通过。最终源码输入相对已核验的 1306 项清单只变更 Runtime、两项测试和生成日期头，未引入其他生产漂移。详见 [CLI 修复与验收边界](F6-MI-CLI-20261118.md) 与 [最终实机回执](../build/mi-native-pre-20261118/live-creation/receipt.json)。

## 原神 MI 的 SR 恢复局：TIME／原生 PRE 拒绝（2026-11-18）

F6 会话交接 PID `4812`／FILETIME `134394708090019578` 后，MI 会话核验隔离 CLI 加载 F6 `6A3941E3`＋Neo `6FAC1F11`，实际 SR／NR／SDK 输出已恢复。按 `4` 与朝向相机后，两次 MI 菜单均显示 `draw TIME requires this Session's authentic native Present PRE snapshot; complete tape rolled back`，仍为执行 0／匹配 0／隔离 0，MI 未通过实机验收。

主会话与只读 Sol 复核本局冻结源码，确认 `Dx11wDx12SC` 的源路线只准备 Session，没有调用 MI `NativePresentScope::Begin`；包装层又排除 interop，绘制 TIME 的唯一 PRE 快照发布点因此未接通。共用文案仍不能排除其他条件同时失败。独立 Core observer 可在 `matched++` 前查询 TIME，0/0 不能证明面部入口已匹配。历史四路线 40 项矩阵没有 Present TIME 用例，也无直接 draw TIME 专项；现有 interop 宿主是真的 DX11→DX12，但关闭 FG，不代表本局活跃 SDK 输出及异线程。未运行新宿主、修改产品或构建部署，后续接入须保留真实源 PRE／POST 配对与所属线程／代次校验。

结束前关菜单并只按一次 `F6`，Neo 颜色链已交回滤镜会话。精确停止 CLI 返回 0、游戏 session 退出码 0，进程确认退出，操作权已交还。见 [后续实测与证据](F6-MI-CLI-20261118.md) 和 [PID4812 回执](../build/mi-cli-test-20261118/sr-restored-4812/receipt.json)。

## 原神 MI CLI 协作实测：组件已加载，仍为 0/0（2026-11-18）

按本次用户明确授权，通过管理员 CLI 与 F6 滤镜会话错峰完成启动、精确聚焦、入场、按 `4`、短按 `S` 和精确结束。PID `37804`／创建 FILETIME `134394668464810547`，本局模块文件为 F6 `736ECA21`＋Neo `6FAC1F11`。两次菜单文字采样均为 `Loaded 1 exact component(s)`、执行 0／匹配 0／退休 0／隔离 0；没有复现旧输入 owner 隔离，面部贴图尚未验收。

MI draw 入口独立于超分输入；本局无 SR 调用不能直接解释 0/0。现有证据不能区分未出现目标面部、资源哈希或原始管线元数据缺失，不据此盲改拒绝条件。精确停止 CLI 成功、进程与 FPS 宿主已退出，游戏记录退出码 1，未认定正常退出。六份保护配置 SHA256 保持；已交还滤镜会话操作权。本轮未改产品代码或部署，见 [MI CLI 实测](F6-MI-CLI-20261118.md) 和 [回执](../build/mi-cli-test-20261118/receipt.json)。

## 原神超分前 MXAO 已在大世界运行（2026-11-18，BE563344 复测）

安装 `BE563344` 后已补做实机回归：PID `28356` 确认进大世界后有 4 对同帧滤镜提交与 DLSS 输出交付，其中 2 对在按 `4` 后；CLI 与游戏均正常退出。格式与当帧深度验证仍通过。本局未重做开关像素对照，详见[合版复测](F6-BEFORESR-MXAO-20261118.md#be563344-合版复测)。

测试便携版已原位部署 F6 `DCC10210`，Neo 保持 `6FAC1F11`。原神 PID `51252` 通过 CLI 入场，使用独立 INI 显式选择源数值模式；同帧真实执行 Launchpad、MXAO，绑定当前深度并由 DLSS 读取回写后的颜色。大世界源帧 `6379` 和重新开启后的 `17022` 均有输出交付回执；CLI 正常退出。两条 DX11 路径共 7 项 GPU 回归通过。普通启动保留原预设，F6 托管模式不需要启动器注入 HoYoShade，`Home` 不弹面板。[开启步骤与复测](F6-BEFORESR-MXAO-20261118.md)

## 原神 MI 键盘采样与绘制所有权：已原位部署（2026-11-18，92873F1E）

PID 47100 的截图显示 `Unsupported: GIMI input frame/owner changed; reload required`。该局日志确认 `Dx11wDx12SC` 源路线和 DLSSG 物理输出菜单，未记录触发拒绝时采样线程与绘制线程的配对，也不能确认是否发生了 HWND 变化。旧版任一条件不符都会停止整个 MI 会话。

菜单线程只提交当前已选原生 Present 窗口根的键盘快照；按键事务由原渲染所有者在无开放绘制或 Present 事务时处理。无关窗口不参与，切换来源或窗口时丢弃旧快照，首个有效采样只同步按住状态，不重放旧按键。键盘采样被拒或积压不再禁用贴图匹配，GPU 所有权和退休条件不变。

`local/F6-ASI` 已从 `767EEC24` 原位更新到 `92873F1E`，FileId、4 条硬链接和 6 份配置保持，无 `.next`。Release x64、217 项捕获路由检查、246 项按键解释器检查、两项负对照、同 DLL 四条 DX11 路线 40 个离屏用例及 90 帧 NR HDR 回归通过。离屏 interop 不等于实际 DLSSG 菜单路线；新局加载、面部贴图和计数仍待复测。[交付回执](../build/mi-input-authority-20261118/delivery-receipt.json)

## 原神 MI 资源写入争锁：合版已原位部署（2026-11-18，767EEC24）

PID 51808（`20261118-124947_YuanShen_51808`）在 `Dx11wDx12SC` 路线第 49395 行记录 `firstLoss=resource-write-contention`，匹配与执行均为 0。旧原因码无法区分正确即时上下文的 GPU 缓冲区争锁和非授权上下文写入，也无法确定具体 DX11 API。

新版本将授权即时上下文内能够定位到对象的争锁统一为单资源失效，包括 GPU 缓冲区。实际写入照常转发；该对象不能再承载 MI 内容读取、SO 目标租约或生产者凭据，已准备事务需重新验证。错误上下文或线程仍隔离并记录所有权错误，命令列表和已提交 GPU 所有者的退休规则保持。

从 `B82BB5C8` 的冻结源码合入，保留 NR 重构降耗。最终 DLL 通过 Release x64、203 项捕获路由检查、四条 DX11 路线 32 个 MI 离屏用例，以及压缩 Auto HDR NR 90 帧测试；两项回归负对照和 TAA/MI 写回也通过。用户手动退出后，已将 `local/F6-ASI` 从 `B82BB5C8` 原位更新到 `767EEC24`，保留 FileId、4 条硬链接和 6 份配置，无 `.next`。新局加载、面部贴图和计数仍待实机确认。[交付回执](../build/mi-resource-write-contention-20261118/delivery-receipt.json)

## 原神 NR 重构降耗：已原位部署（2026-11-18，B82BB5C8）

基于 `2277DFC6` 保留 MI 流输出等修复，只合入本轮 NR 源码和字节码。RTX 4060 Laptop 的合成重构 dispatch，在原神对应的 2048×1280 工作尺寸夹测中为 `13.277 → 7.981 → 12.280 ms`（旧／新／旧），不代表端到端延迟。Look 1.40、FileId、4 条硬链接和 6 份配置保持，未留下 `.next`。同一最终 DLL 的压缩 HDR 90 帧通过，Vulkan 字节码不变。固定模型输入回放的草区波动与旧版接近，草闪和游戏延迟仍待同场景新局复测。[验证细节](F6-NR-RECONSTRUCTION-COST-20261118.md) · [部署回执](../build/nr-reconstruction-cost-20261118/delivery-receipt.json)

## 原神 MI 流输出记账争锁：修复已原位部署（2026-11-18，2277DFC6）

PID 51308（`20261118-122610_YuanShen_51308`）在 `Dx11wDx12SC` 路线第 53693 行记录 `firstLoss=stream-binding-contention`，当时匹配与执行均为 0。日志没有记录持锁线程或真实绑定槽，不能将检测线程认作触发线程。

真实 `SOSetTargets` 返回后，若正确即时上下文的 SO 记账争锁，只使 SO 游标、旧写入凭据和已准备绘制失效。普通绘制按实际空 SO 槽继续验证；非空且未认证的绑定保持原绘制。显式偏移加后续合格写入才能重新建立生产者凭据，append 不能恢复丢失的游标。命令列表、错误上下文／线程和部分提交隔离仍生效，提交资源继续按原有 GPU 退休条件留存。

Release x64、197 项捕获路由检查、两个负对照、TAA/MI 写回，以及四条 DX11 路线同 DLL 的 32 个离屏用例通过。`local/F6-ASI` 已由 `FF0FB5DC` 原位更新到 `2277DFC6`，保留原 FileId、4 条硬链接及 6 份配置，无 `.next`。尚未验收新局加载和沃雅妮莎正脸，见 [交付回执](../build/mi-stream-contention-20261118/delivery-receipt.json)。

## 原神 MI Map 跟踪争锁：修复已原位部署（2026-11-18，FF0FB5DC）

PID 45612（`20261118-120544_YuanShen_45612`）F6 日志第 40025 行在首个匹配前记录 `firstLoss=map-tracking-contention`。该日志不能区分 Map 起始、失败清理或 Unmap 收尾，也不能认定哪条线程持锁。

同一即时上下文内，能精确定位到普通资源的 Map／写入记录缺口只使该对象在本捕获代次内不可用，并使已准备的光栅事务重新验证；不重新使用旧内容，也不阻止无关资源继续参与匹配。不透明命令列表、错误上下文和 GPU 写入生产者仍按原有捕获隔离规则处理，已提交的所有者及真实退休条件不变。

Release x64、175 项捕获路由检查、TAA/MI 写回和同 DLL 的四条路线 32 个离屏用例通过。`local/F6-ASI` 已由 `DCB9DACF` 原位更新到 `FF0FB5DC`，原 FileId、4 条硬链接和 6 份配置不变，无 `.next`。实机待复测，见 `build/mi-map-contention-20261118/delivery-receipt.json`。

## 原神 MI 常量快照争锁：上一修复版（2026-11-18，DCB9DACF）

PID 17924（`20261118-114611_YuanShen_17924`）的 F6 日志第 42531 行确认 `firstLoss=constant-write-contention`，匹配和执行均为 0。该原因由五处 CPU 快照尝试共用，无法从日志区分具体 API。现在这些尝试争锁失败只留下不可读的常量快照；前置写入失效记录、真实覆盖丢失后的隔离和已提交资源留存不变。动态常量须等原始 `Unmap` 返回并结清映射记录后才发布。

Release x64 构建通过；同 DLL 四条路线 32 项离屏用例、137 项捕获路由检查和 TAA/MI 写回检查通过。旧 DLL 的动态常量绘制对照失败，新版逐帧读到预期值。`local/F6-ASI` 已由 `F780315E` 原位更新到 `DCB9DACF`，原 FileId、4 条硬链接和 6 份配置不变，无 `.next`。实机待用户复测沃雅妮莎正脸与 MI 匹配／执行计数；回执位于 `build/mi-constant-contention-20261118/delivery-receipt.json`。

## 原神 MI 运行中隔离：上一诊断版（2026-11-18，F780315E）

PID 27252 的沃雅妮莎面部入口已通过会话准入，但在第一次匹配前进入运行中隔离。该局只在菜单显示隔离状态，日志没有留下具体首因；不能把上一局的 `creation-hooks` 准入拒绝当成本局根因。

诊断版基于 `9B5A087B` 并保留 NR 草丛改动。每个会话首次因捕获覆盖丢失而隔离时，菜单显示 `firstLoss` 的原因，日志另记录 PID、捕获和会话代次、路由槽、检测线程、会话线程及匹配／执行计数。检测线程不一定是引发丢失的线程。四条 DX11 路线共 24 个离屏用例和 104 项捕获路由检查通过，隔离和已提交资源留存规则不变。这是诊断版，不是实机贴图修复。

用户手动退出后，`F780315E` 曾原位覆盖 `local/F6-ASI` 的 `9B5A087B`，保留原 FileId、4 条硬链接和 6 份配置。随后在 PID 17924 获得上述首次隔离原因。诊断版部署回执位于 `build/mi-runtime-loss-20261118-032433/deployment-final.json`。

## NR 草丛重构：已原位部署（2026-11-18，9B5A087B）

`local/F6-ASI` 已部署 **9B5A087B**，保留上一版 `E369798C` 的 MI 创建覆盖修复。Look 1.40 不变；真实模型离屏回放中，固定与运镜的草区波动分别降 7.0% 和 7.8%，新露石面改变量分别降 36.3% 和 16.9%。通过 30,120 项 WARP 检查、压缩 HDR 90 帧和 Vulkan 字节码一致性。硬链接与配置不变；实机闪烁、同叶细节与延迟待验收。见[草丛验证](F6-NR-GRASS-20261118.md)。

## 原神 MI 的 DX11 状态重置修复（2026-11-18，DED91DDF）

`local/F6-ASI` 已原位部署 `DED91DDF`。`ClearState` 现在只清除对应即时上下文的流输出绑定记录，保留已观测的资源创建历史。MI 无法加载时，日志分别记录创建钩子、上下文覆盖、覆盖丢失和容量耗尽。新 DLL 通过三游戏 26 个离屏用例和 95 项捕获路由检查。原神真实贴图在原生和 wrapped DX11 中都通过状态重置后的四帧像素对照。实机待验收。详见 [F6 交接](F6-HANDOFF.md)。

## 原神 GIMI 真实组件：上一部署基线（2026-11-18，49BBEC03）

`local/F6-ASI` 为 **49BBEC03**。原神的原 `d3dx.ini`、Core 和 Vodyanitsa MOD 已整包编译，面部贴图入口在同 DLL 的两种离屏 DX11 路线上加载原版 DDS、匹配、绘制并通过像素对照。82 个同 DLL 用例通过，保留 `90C4450A` 的 NR 草丛源码、现有 FileId、4 条硬链接和 5 项配置。只有原神这个 MI 组件进入游戏验收；实机加载和正确性仍待确认。崩铁继续补实际 Dispatch 的 CS 绑定，绝区零继续补 TTLib 的动态视口。[验收步骤和交付记录](F6-MI-VODYANITSA-20261118.md)。

## NR 草丛光照稳定：已合入当前版本（2026-11-18，90C4450A）

**90C4450A** 在 852A7236 上为实验重构增加稀疏覆盖层的光照重投影，改动已保留于 49BBEC03。运镜草地回放亮度 RMS 0.02281 → 0.00581，最终稳定为 0.00745；新露石面误差分别为 0.00146、0.00167、0.02512。该回放注入已知 NR 波动；不是游戏实测。90C4450A 的 Release、30119 项 WARP 检查、生产 DXIL 和压缩 HDR 宿主通过；Vulkan 字节码不变。原 FileId、4 条硬链接和 5 项配置哈希保持。详见[草地验证](F6-NR-GRASS-20261118.md)。

## MI 公共计算与读回：已原位部署（2026-11-18，852A7236）

**852A7236** 已由保留其 MI 改动的 90C4450A 接替。852A7236 Release x64 构建通过，同一 DLL 通过 78 个离屏宿主；其中绝区零原版血条在原生和互操作 DX11 均验证了 1 至 3 名角色、连续帧清零和新鲜读回。原 FileId、4 条硬链接和 5 项配置哈希保持。完整公共回归未运行，新局加载、画面和耗时待验收。

三份原始 `d3dx.ini` 均可导入；当时的 GIMI 重复 shader hash 编译阻塞已由 49BBEC03 解决。SRMI 通用 `cs-t0` 和 ZZMI 动态视口仍未闭合。见 [MI 计算交付](F6-MI-COMPUTE-20261118.md)。

## NR 光照历史准入重写：已合入当前部署（2026-11-18，A3FFC7D5）

原神 PID 40680 的上一轮对比未通过，NR 重构仍不及最终细节稳定。A3FFC7D5 拆开光照与细纹理的历史准入，并改用组共享源样本缓存。转向夹具光照 RMS 下降 83.2%，1600p 离线 dispatch 中位 38.664 → 21.555 ms。4 条硬链接与配置已核对，新局画面和耗时待验收。详见[准入重写证据](F6-NR-LIGHTING-ADMISSION-20261118.md)。

## NVFP4 精选合版：已原位部署（2026-11-17，73A73B55）

**73A73B55／33,653,248 B**：以A992完整光照保存点精选NVFP4与已完成TAA输入时间修改，保留MI按键、世界相机和HDR／AutoHdr；1976输入＋37静态库＋2生成头零漂移、Release exit0。接收审查发现的未就绪层早退状态遗漏已修：准入前移至颜色／导引／timer处理之前，12场景30检查和旧位置负控通过。

最终同DLL20／20宿主、16套定向公共检查及82真实DXBC检查通过；完整shared明确跳过。92权重／内核306.6MB已接到既有4个DLL加载位置，368路径SHA一致，原FileId／4条DLL硬链接／5项即时配置状态保持。本机4060仅证明新模型4/16/15拒绝且written=false；RTX50正向、游戏加载／画面／性能未验收，未改模型选择。详见[最终集成](F6-NVFP4-INTEGRATION-20261117.md)，总回执build/nvfp4-integration-20261117/delivery-receipt.json。

## NR 光照与细节分离候选：已原位部署（2026-11-17，A9925EB8）

**A9925EB8／33,425,408 B**，在175C0E71完整保存点合入独立光照历史，保留MI按键／世界相机／HDR。光照与细节分开稳定，严格深度／运动／原画拒绝保持，启动去偏／软拒绝样本量及材质边缘修订；每源帧完整模型，无逐帧Reset。光照使用4倍细节窗口、最多1秒，菜单已说明。名义基础88B/工作像素，实际512MiB预算与真实queue/fence/Reset退休保持。

1951输入＋37静态库＋2生成头零漂移，Release exit0；30097生产HLSL、27生命周期、987物理DXIL及最终同DLL33宿主通过，保留246按键／8618语言检查。受控内部区域光照误差相对旧重构下降93.4%～98.8%，不是游戏百分比；窄图边界及旧mtime构建失败回执保留，10CF未部署。原FileId／4硬链接／5项即时配置状态保持，完整shared明确跳过。**游戏新局加载、闪烁／拖影／性能仍待用户手动验收**；模型权重与内部状态未修改。详见[光照修订](F6-NR-ILLUMINATION-HISTORY-20261117.md)，总回执build/nr-lighting-repair-20261117/delivery-receipt.json。


## UnityUpscalerBridge REA：TAA 时间历史已吸收，未部署（2026-11-17）

已用隔离 REA／Ghidra 反编译用户提供的 0.4.4，提炼成功输入时间、HUDless 捕获时点与 Unity PlayerLoop Reflex 设计。F6 新增会话内 TAA `FrameTimeDeltaInMsec`，仅在当前输出回执成功后推进时间锚点，长暂停／源帧断续时 Reset；13 项时间检查及四组相关测试通过，隔离 Release x64 exit0。未安装 ASI、部署或实机验收。原神旧局等待渲染管线、崩铁旧局缺 IL2CPP 导出，暂不能替换现有外桥／TAA；HUDless 和 Reflex 没有新增接入。来源、精确补丁与验证边界见 [REA 吸收记录](F6-UNITY-BRIDGE-REA-20261117.md)。

## TAA 大世界／HDR 自动修订：已原位部署（2026-11-17，175C0E71）

175C0E71／33,396,224 B，基于期间已交付78C70FC3完整MI按键保存点，保留9项并行输入，仅叠加本轮11项修改。1949输入＋37静态库＋2生成头零漂移，Release exit0；FileId／4硬链接／5项即时配置状态保持。

绝区零相机校验改为元素级float32后向残差，保留资源与投影拒绝；崩铁仅对完整0835字节、角色及实际R11视图声明scene-radiance HDR intent，generic仍unknown、效果域仍SourceValues。最终同DLL13／13宿主、12564公共检查及82真实DXBC检查通过；完整shared明确跳过。未捕获绝区零后期失败CB；NR Auto宿主采用显式源契约，不能替代游戏UI关开验收。两游戏画面／性能及加载仍待手动新局验收。[修订报告](F6-TAA-WORLD-HDR-20261117.md)，总回执build/zzz-world-nr-20261117/rebase-mi-input/delivery-receipt.json。F5上游NVFP4仍由另线同步，本版未包含。

## MI 公共按键处理已原位部署（2026-11-17，78C70FC3）

**78C70FC3／33,393,152 B**：已原位部署，原 FileId／4 硬链接／5 项即时配置状态保持，基于 8CBC5316 完整保存点，1949 输入＋37 静态库＋2 生成头零漂移，Release exit0。

移除 GIMIv8 名字／文件／固定四键限制，由公共声明表处理键盘组合键、多值／多变量 cycle、smart／wrap、条件及 Core／MOD 输入范围；焦点／菜单屏蔽、配对准入、locked 和变量／边沿／游标整体回滚保留。246 输入、8618 语言、40 adapter、186 文本 GPU、68 状态检查和最终同 DLL **118／118 合成宿主**通过，独立复核两项 P2 已修，最终具体缺陷 0。

完整 Core／整包仍未支持；SRMI 已越过 Key 拒绝，当前缺宿主 `$costume_mods`，ZZMI 仍缺真实 compute／store／位运算链。物理游戏输入、加载、画面／性能未验收；完整 shared 明确跳过，无需重复空 MI 测试，独立 NR／FG 问题保留。详见[按键交付](F6-MI-INPUT-20261117.md)、[ZZMI compute 合同](F6-MI-ZZMI-COMPUTE-CONTRACT-20261117.md)，总回执 build/mi-input-20261117/delivery-receipt.json。

## NR 光照闪烁：模型状态对照已完成，未部署修复（2026-11-17）

用户确认20-46-26录像“仍明显闪烁”，补充主要是大尺度光照，重构有效但不足；BED画质验收未通过。隔离实测使用D119与当局同SHA模型：冻结真实颜色/深度/运动后，连续161次输入相同而模型原始输出161次不同；逐次Reset对照完全相同。仅一次Reset后仍恢复波动；普通微小变化输入下逐次Reset反而增加输出波动，不能作为产品修复。九个诊断宿主通过，仅为平面受控证据；未改生产代码或部署，保留并行8CBC5316。详见[模型光照调查](F6-NR-MODEL-LIGHTING-20261117.md)，总回执build/nr-model-lighting-20261117/receipt.json。

## MI 三游戏公共入口与基础契约已原位部署（2026-11-17，8CBC5316）

**8CBC5316…／33,387,520 B**：已原位部署，原FileId／4硬链接及5项即时配置保持。基于BED9894C并精选保留D1197720的TAA置灰修改；1948输入＋37静态库＋2生成头零漂移，Release exit0。

Runtime／菜单按真实exe共用三游戏入口，面板名MI、兼容schema不变；全局声明统一解析并保留locked写权限，持久化按游戏隔离且跳过locked；文本按声明执行SRC_ALPHA／ONE混合，真实context／fence及状态恢复保持。

最终同一DLL **112／112实际合成宿主**，8618语言／40adapter／185文本GPU／68状态／6361本地化检查通过。原神GIMI、崩铁SRMI、绝区零ZZMI完整Core仍未支持：当前首缺口分别宿主变量、Key契约和UAV store，均compiled=false／executed=false。完整shared明确跳过，真实游戏MOD／画面／性能未验收。此前PID15028“未发现异常”仅为空MI合版稳定性回归，FG Off+retain旧错误及NR画质反馈保留。[交付报告](F6-MI-MULTIGAME-20261117.md)，总回执build/mi-multigame-20261117/delivery-receipt.json。

## 崩铁 TAA 常驻控件已原位部署（2026-11-17 20:49 +08，D1197720）

用户手动退出后重试既有入口，D1197720／33,382,400 B已原位覆盖既有local/F6-ASI，完整SHA已核对；原FileId／4硬链接／5项即时配置SHA保持。与已安装候选完全相同的.next已清理，桥仍A845117D。TAA自动替换下FG／NR强制常驻置灰，保留原配置和最新MI／NR修订；既有Release／6361本地化检查通过，新局菜单显示及游戏效果仍待用户手动验收。回执build/taa-residency-ui-current-20261117/deployment-final.json。下方待替换记录为历史。

## 审查线更新：第八批0bd40fa待精选集成（2026-11-17）

第八批精简提交／父提交、推送及验证回执已核对，候选5DF1039C完整SHA一致；该隔离DLL未部署。38源码净减241行，报告中的Release／9套回归／77生产检查／947导出一致为审查线证据，接收会话未重跑。后续从当前完整保存点精选集成，核对前序后端／第七批依赖并保留MI／NR／TAA；当前安装仍D1197720，无.next。详见[第八批报告](F6-DEAD-CODE-CLEANUP-8-20261117.md)和build/dead-code-8-handoff-20261117/receipt.json。

## 历史：FSR 桥交接核对／TAA 置灰重合版待替换（2026-11-17）

FSR桥A845117D／1,285,632 B与部署回执和源码8984af89一致；通知中的F6为当时12031ACF，当前已由并行NR修订推进为BED9894C／33,376,256 B。桥与F6的游戏联合效果、HUDless最终来源仍待验收。

当前完整保存点缺少此前TAA置灰三项界面修改，故按原用户需求保留最新MI／NR后重新合入，生成D1197720／33,382,400 B；Release exit0、6361本地化检查通过，1943输入＋37静态库零漂移。目标DLL被实际占用，D119已验证暂存.next，**安装仍BED9894C**；原FileId／4硬链接／5项即时配置SHA保持，桥A845身份保持。旧7844候选已被本轮取代，不能回填旧版。用户手动退出后运行build/taa-residency-ui-current-20261117/Deploy-Current.ps1。详见[TAA交付](F6-TAA-RESIDENCY-UI-20261117.md)和build/fsr-bridge-handoff-20261117/receipt.json。

## NR 重构移动噪声修订已原位部署（2026-11-17，BED9894C）

用户补充原神 PID69628／20-21-27 录像，确认此前仍有闪烁，旧版画质验收未通过。本轮修复移动结构上的亚像素历史限制导致降噪失效：从已验证原画／NR邻域估计各通道信号，补偿可信插值损失，再进行时域降噪。沿用细节保留深度／运动及用户翻转选项；严格拒绝与真实queue／fence退休保持，无新纹理、dispatch或等待。

最终 **BED9894C…／33,376,256 B** 已原位覆盖既有 local/F6-ASI；原FileId、4硬链接及5项即时配置SHA保持，无.next。基于期间已部署12031ACF完整MI保存点合版，1943输入＋37静态库＋2生成头零漂移，Release exit0，保留并行MI／Reflex／FG／模型修改。

同一最终DLL **20／20宿主**通过，生产HLSL13581、26生命周期及物理生产DXIL329检查通过；17Hz结构叠加噪声测试中，移动交替噪声误差比约0.01522、随机噪声约0.3357，均为合成结果。先前TAA首帧失败负控及回执保留；最终继承MI保存点宿主自身GPU预热完成同步，未放宽产品Busy或逐帧断言。完整shared明确跳过。**新候选的游戏加载、闪烁改善、残影和性能仍待用户手动验收。** 详见[F6 NR稳定性修订](F6-NR-RECONSTRUCTION-STABILITY-20261117.md)，总回执build/nr-reconstruction-severe-20261117/delivery-receipt.json。下方为历史阶段。

## MI 有序执行候选已原位部署（2026-11-17，12031ACF）

**12031ACF…／33,373,184 B**：已原位部署，原 FileId／4 条硬链接及5项即时配置SHA保持。保留期间并行6321ECD3的NR移动细节、皮肤／AutoMask、FG身份和Reflex修改；1943输入＋37静态库＋2生成头零漂移，干净生产编译及最终重链接exit0。

单一VM采用有界Frame／PC／调用栈，在真实效果／原始边界后继续求值；语义journal按成功前缀提交，同一retained packet追加owner，新参数reader只追加上传，真实所属context／fence退休和partial quarantine保持。后段拒绝不重放原draw。

最终同一DLL **48／48实际图形宿主**、8540语言＋40 adapter及85输出观测检查通过；正常有序query均after effect，后段失败保留前缀像素，TAA／NR／HDR／压缩回归通过。完整shared明确跳过。**本版游戏加载／画面／性能、完整三游戏Core及Rocket整包仍未验收／未完成**；此前PID73040空MI“未发现异常”仅为常规回归，不覆盖独立NR画质反馈。详情见[F6 MI有序执行报告](F6-MI-ORDERED-20261117.md)，总回执build/mi-ordered-20261117/delivery-receipt.json。

## 崩铁 TAA 常驻控件置灰：已构建，待替换（2026-11-17，7844ECB2）

按用户最新要求，TAA 自动替换模式下将“强制 FG 常驻”和“强制 NR 常驻”置灰，添加中英文原因提示；保留配置和原有非 TAA 可用条件。以已部署6321完整保存点仅改3项界面输入，Release exit0，本地化6361检查通过。目标DLL实际被占用，7844ECB2候选已验证写入同目录.next，**安装DLL仍为6321ECD3，尚未原位替换**。原FileId／4硬链接／5项即时配置身份保持。用户手动退出后重跑同一部署入口；游戏内显示待验收。详见[F6 TAA常驻控件交付](F6-TAA-RESIDENCY-UI-20261117.md)。

## 皮肤结构与运行反馈合版已部署（2026-11-17，6321ECD3）

**6321ECD3…／33,367,040 B** 已原位覆盖既有 local/F6-ASI；原 FileId、4 条硬链接、5 项即时配置身份保持，无 .next。基于期间并行已部署 C485253F 完整保存点，保留 NR 移动细节、MI／HDR／Look 后精选合入本轮修复；1943 输入＋37 静态库＋2 生成头零漂移，Release exit0。

模型皮肤结构依赖同层 AutoMask；编辑时同步启用，保存／切页／关闭统一提交 pending。只查看页面不改写已有数值。最终同一 DLL 实际物理 GPU 测试：mask-on 1～20 全整数、mask-off 1／2／5／10／20、重复及崩铁预设，共31；另 HDR／压缩三种状态3、原生DX11 SR Hook4，共38支持路线通过。崩铁预设20相对2的平均RGB差0.042473／最大0.316650，完整像素及对比图已保存；这是离线人像模型响应，不是游戏人物验收。

修复FG输出观测的虚基类身份不一致；原神auto压缩所读局实际关闭，新增实际pack／model／unpack记录。Reflex设备／重入／并发修复已合入，**没有证明GPU前等待或游戏延迟降低**。实际ImGui25、输出观测85、shader13556、生命周期26等通过；原生DX11 HDR NR未执行，失败回执保留，不计入通过。完整shared及游戏加载／像素／性能待验收。详见[交付报告](F6-SKIN-REFLEX-FEEDBACK-20261117.md)、build/reflex-scene-feedback-20261117/delivery-current.json。

已收到并行SR后端线9f0962c／1cbd3be交接；其8CCD18AF独立候选未部署，未纳入本轮6321合版。后续须以当前完整保存点精选集成，不直接覆盖该候选DLL。下方各部署为历史时点。

## NR重构移动细节修订（2026-11-17，C485253F）

**C485253F…／33,336,832 B**：已原位覆盖既有 local/F6-ASI；原 FileId、4 条硬链接和 5 项即时配置 SHA 保持，无 .next。保留并行DADD1CF7的MI精确比较修改，1937输入＋37静态库＋2生成头保存点零漂移，Release exit0。

用户首版崩铁PID65164转视角闪烁、原神PID73040三模式对比效果不佳，已记为未通过。修订重复双线性反馈对移动细节的累积平滑，按已验证原画／NR结构限制亚像素历史贡献；历史拒绝播种fresh，保留深度／运动拒绝及原有配置。未增加纹理／dispatch／等待。

24移动合成场景保留93.43%—97.06%对比，最坏波动2.01个百分点；默认正向3组从首版49.6%—59.6%提升到96.89%—97.06%。生产HLSL13556检查、26生命周期case、2旧缺陷mutation、物理生产DXIL329检查及最终DLL20宿主通过；完整shared显式跳过。**新候选游戏画质／加载／性能待用户下一次手动复验。** [详细反馈与交付](F6-NR-RECONSTRUCTION-MOTION-20261117.md)，总回执build/nr-reconstruction-pan-20261117/delivery-receipt.json。下方按各历史时点理解。

## MI 精确比较候选合版已原位部署（2026-11-17，DADD1CF7）

当前 **DADD1CF7…／33,337,856 B** 已原位覆盖既有 local/F6-ASI；FileId／4 条硬链接／5 项即时配置身份保持，无.next。检测并行 NR 重构 4B6D0AC3 后，以其完整保存点隔离合入本轮 6 项生产及 4 项测试输入；1937 输入＋37 静态库＋2 生成头零漂移，Release exit 0。保留 NR／HDR／Look、TAA 和已部署 MI 参数。

表达式解析独立成纯语言模块，共享诊断；`===/!==` 按 float32 位模式比较，`null` 为负零，保持资源 filter、Unknown 回滚、eager 逻辑和 native PRE／POST 准入。仅两个解释器 TU 使用 Precise，语言 suite 用优化精确浮点验证。最终同一 DLL **44／44 实际宿主**、8500＋40 公共检查通过；HDR 90 帧开／关 87 帧有实际贡献，压缩重构执行确认。完整 shared 明确跳过。

用户上一版 PID98928 反馈“未发现异常”，已存档；FG Off+retain 状态错误恢复但未修复，空 MI 输入不证明 MOD 效果。**本版游戏加载／画面／性能尚未验收，完整三游戏 Core 仍未支持。** 固定 Core 复查原神已越过资源比较拒绝，仍缺宿主依赖；星铁 RenderText、绝区零 locked 等缺口保留。无需反复测试相同空输入基线。[交付报告](F6-MI-EXPRESSIONS-20261117.md)，总回执 `build/mi-expression-20261117/delivery-receipt.json`。下方部署按各历史时点理解。

## NR重构(实验性)已原位部署（2026-11-17，4B6D0AC3）

当前 **4B6D0AC3…／33,337,856 B** 已原位覆盖既有 local/F6-ASI；FileId／4条硬链接／5项即时配置身份保持，无.next。保留并行已部署8AA915E5的MI动态参数19项差异，精选合入ResolvedScene网格与完整unpack条件；1935输入＋37静态库＋2生成头保存点零漂移，Release exit0。

神经渲染 → 多帧NR复用 新增 **NR重构(实验性)**，默认关闭。对有符号NR修改量做保边空间滤波、严格深度/运动/原画拒绝、短历史重构与Antilag；每源帧完整模型，关闭恢复旧复用设置。支持DX12及DX11→DX12、HDR和已完成unpack的压缩输出；Vulkan保留既有功能，本实验不支持。基础历史56B/工作像素，继续执行512MiB预算与真实queue/fence/Reset退休。

同一最终DLL **20/20宿主**通过；WARP生产函数13484检查＋2项mutation、26个历史生命周期case、物理NVIDIA生产DXIL329检查通过。随机噪声MSE降低89.69%，稳定单像素线对比保留99.69%，突变第二源帧误差0.0008008；均为合成测试。HDR相同90帧输入开/关87帧有实际RGB差异，alpha/source保持。完整shared回归显式跳过。

**游戏画质、残影、耗时和新局加载身份仍待用户手动验收。** 建议首次使用默认0.85/0.45/100ms/0.75；拖尾缩短历史或提高响应，偏软降低空间降噪。未修改启动器/profile或操作游戏。详见[实现与验收边界](F6-NR-RECONSTRUCTION-20261117.md)，总回执 `build/nr-reconstruction-20261117/delivery-receipt.json`。以下部署为各历史时点。

## MI 动态参数首批候选已原位部署（2026-11-17，8AA915E5）

当前 **8AA915E5…／33,241,600 B** 已原位部署既有 local/F6-ASI；FileId／4 硬链接／5 项即时配置身份保持，.next=false。以 C90E8B52 完整保存点隔离覆盖 14 项 MI 生产及 5 项测试输入，保留并行 HDR／NR／Look 与创建修复，1932 输入＋37 静态库＋2 生成头零漂移，Release exit 0。

参数由有限值域枚举改成统一 CPU 已提交图像＋packet reader 快照，动态 TIME／PRE／POST 保持顺序、revision 与真实 fence 退休；64 是同时 reader 容量。纯 CPU native POST 不消耗 GPU reader，不受 active predicate 影响；公共写入拒绝 NaN／Inf。最终同一 DLL **38／38 宿主**、8330＋40 公共检查、WARP／硬件各 4100 参数图像／25133 检查通过，完整 shared 明确跳过。

用户已完成本版原神测试：PID98928／8e5d37c，反馈“未发现异常”；创建拒绝未重现，SR／NR／FG 有成功记录。FG Off+retain 再次 eErrorInvalidState 后真实 queue/fence drain 与 FreeResources=eOk 恢复，独立问题未修复。MI 输入为空，不是 MOD 效果验收；加载内存 SHA／退出码未知。证据 `build/mi-parameters-20261117/game-98928/post-deployment-game.json`。

**本轮仍是动态参数首批候选，完整三游戏 Core／Rocket SetTextures 整包、有序效果 VM、通用 compute／keys 尚未完成。** 本版用户回归已完成，继续开发；不要求反复测试相同空输入基线或配置已知不支持整包。详见[实现、测试与交付报告](F6-MI-PARAMETERS-20261117.md)，总回执 `build/mi-parameters-20261117/delivery-receipt.json`。下方部署均为各历史时点。

## D3D11 创建入口路由修复已部署（2026-11-17，C90E8B52）

当前 **C90E8B52…／33,260,544 B** 已原位部署既有 local/F6-ASI；原 FileId、4 条硬链接和 5 项即时配置／状态 SHA 保持，无 `.next`。以并行已部署 91E0D994 的完整保存点合入本轮 2 项产品文件及配套测试，保留该版 TAA／NR／HDR／Look 与清理，未带入共享 WIP。

七类资源创建入口统一按真实实现保存 original，覆盖判断与卸载同步，保留嵌套 Buffer 的实际／未知初始化。旧源码在第二种实现上可复现 `0x10DD`，新版生产提取回归及 **36／36 同一最终 DLL 宿主**、4 组公共回归通过；Release exit 0，1929 输入＋37 静态库＋2 生成头零漂移。创建拒绝日志新增阶段／方法／Win32／abort 结果。

**这不是完整 MI Core 交付；原局三次拒绝的实际阶段仍未知，新版游戏加载、画面与性能待用户手动新局。** 先测原神正常进入场景、转视角与菜单、既有 SR／NR／FG，无需配置已知不支持的 Rocket 整包。详见[修复与交付报告](F6-D3D11-CREATION-ROUTING-20261117.md)及 `build/mi-creation-routing-20261117/delivery-receipt.json`。下方部署均按历史时点理解。

## 崩铁 HDR 细节反馈与 Look 输入合版已部署（2026-11-17 15:07:39 +08）

当前 **91E0D994…／33,230,336 B** 已原位覆盖既有 local/F6-ASI；原FileId、4条硬链接及5项即时配置／状态SHA保持，无.next。保留已部署MI S2并合入da9b028／744a191精简，未带入共享WIP或第五批精简。

全局／逐层16项Look允许数值输入超拖动范围，INI精确往返、继承及GPU上传均保留；全部模型层皮肤结构和最终皮肤细节／颜色范围-1～20。崩铁HDR自动曝光细节历史改在最终Resolve后使用固定场景域，独立compute避免新增主shader候选的宿主挂起；真实queue／fence／Reset、fresh回退与guide门保持。显式HUDless消费及相机／TAA guide整理已合入，真实游戏HUDless来源仍未知。

Release exit0；同一最终DLL **33／33实际受控宿主**通过，Look输入／保存178项及生产HLSL738项、TAA／历史／HUDless／MI定向检查通过。HDR工作224×224→输出256×256历史开／关90帧对照，83帧出现实际RGB贡献；完整shared明确跳过。1927输入＋37静态库保存点零漂移。

**游戏新局加载、崩铁细节效果／残影及性能仍待用户手动验收。** 未修改启动器设置、profiles或操作游戏；桥由Neo另行管理，未随本版部署。详见[交付报告](F6-TAA-DETAIL-LOOK-20261117.md)，总回执build/taa-detail-feedback-20261117/delivery-receipt.json。下方为各历史阶段。

## MI S2 基础绘制与 TAA 共存候选已部署（2026-11-17 06:15:35 UTC）

当前 **ED86AD4D…／33,257,984 B** 已原位覆盖既有 `local/F6-ASI`；原 FileId、四条硬链接、五项即时配置／状态 SHA 保持，无 `.next`。基于上一轮 S0／S1 隔离来源精选合入实际 raster 边界，未整树带入共享 WIP。MI 场景绘制统一进入 TAA／consumer／最终绑定观察与 depth，原请求不重复记账；内部 provider context-state 回调在 MI 锁外排除重复绑定，修复联测 terminate。

同一最终 DLL **32／32 实际宿主**通过，覆盖 16 绘制对照、2 partial-submit 禁止重放、4 MI＋DLSS TAA、4 early／late 创建历史、6 普通 TAA；7 定向公共 suite 为 **10354 项检查＋Detours 回归**，完整 shared 显式跳过。Release exit 0，1927 源／构建输入＋37 静态库及生成头冻结。

**这是 S2 基础测试候选，完整三游戏 Core 仍未支持，游戏自动早期接入、加载身份、画面与性能仍待用户手动验收。** 安装配置中的 MI INI／组件仍为空，由用户设置后手动重开。证据与测试步骤见 [MI S2 部署报告](F6-MI-S2-20261117.md)，总回执 `build/mi-raster-20261117/delivery-receipt.json`。下方均为各历史阶段。

## MI S0／S1 首批候选已验证，未部署（2026-11-17）

已抽出无 Windows／图形 SDK 头的生产语言／VM、逻辑资源类型与宿主设置映射，保留 DX11 descriptor 完整 flags 匹配。92 项 compiler／VM、40 项 adapter／生产候选匹配、93 项创建内容路由与 Present 来源回归通过。最终隔离 Release **8E976BCF…／33,255,424 B** 的 early／late × native／wrapped 四组真实 DLL 宿主通过：晚接入旧对象仍 Unknown，未来创建正确登记。

三游戏固定公开 Core 包及 shader／数据已保存并核 SHA；21／4／16 份 Core INI 加载成功，但三者均在现有能力边界编译失败、未执行。S0 的代表 Mod、语义差分与真实游戏自动早接入仍待完成，S2 实际绘制事务尚未实现。**本候选没有部署或游戏验收，不替换下方已部署版本记录。** 来源、验证与下一工作见 [MI 实施记录](F6-MI-S0-S1-20261117.md)。

## FG 输出 FPS、状态、Reflex 与英文合版已部署（2026-11-17 12:06:52 +08）

当前 F6 **4E8D796F…／33,251,328 B** 已原位覆盖既有 local/F6-ASI；FileId／四条硬链接／五项即时配置与状态SHA保持，无.next。以EE231043保存点完整隔离合入本轮FPS/状态/Reflex/英文、TAA E2A6的28项精选差异及精简8cd99b9/237f2ce两批，保留D78D私有DXGI与原生RenderOwnerScope。MI模型替换及后续未冻结精简不属于本版。

监控新增源API Hz及真实SDK总输出FPS（含FG），未知不按请求倍率推算；统一生产快照解决TAA/未知倍率误报关闭，过期样本不续命。source Reflex等待移至本调用释放Present/provider guard之后，Native ZZZ以真实sdkFrame绑定可选lease；generic UI allocator补真实Busy计时，GPU/fence/FG准入/用户cap保持。英文2104词条／2233项UI字面量／7负控通过。

最终隔离Release exit0，1921源＋37静态库1958项零漂移，2生成元数据单列；11公共定向suite、SDK采样/observer/source scheduling与**10/10同一DLL实际宿主**通过，覆盖packed全尺寸/恢复/NR、崩铁continuity/source返回及两DX11后端SR前滤镜。完整shared回归显式跳过，基线静态问题保留，非全套通过。

**游戏新局加载、实际FG显示、Reflex降幅、NR/FG残影、崩铁Auto色块及ZZZ低精度/深度运动仍待用户手动验收。** 本版没有新游戏性能结论。最终总回执 build/f6-monitor-reflex-en-20261117/delivery-receipt.json；[实现、来源及验证报告](F6-MONITOR-REFLEX-EN-20261117.md)。下方为各历史阶段。

## TAA HDR 数值域、后处理回放与 FG 方向合版已部署（2026-11-17 08:02 +08）

当前 F6 **EE231043…／33,230,848 B** 已原位部署既有 `local/F6-ASI`；原 FileId、四条硬链接、五项即时配置与状态 SHA 保持，无 `.next`。以已装 D78D 的完整源码保存点合版，保留私有 DXGI 隔离与原生 RenderOwnerScope；冻结 1912 项源文件和 37 静态库，最终 1949 项零漂移。共享 root 的其他 WIP 未带入。

修复 Auto／直通颜色在降分辨率残差合成中裁到单位范围、导致模型零编辑仍改色的问题；R11 内部 NR 工作面改用 FP16，原格式回写保持。TAA 的 HDR 声明与未知 transfer 分开记录；FG 已准备 guides 仍应用三项独立方向设置，producer 事实在执行 guard 内、推进帧前发布。五种实际后处理程序新增独立高分辨率 GPU oracle。

最终同一 DLL **13/13 实际宿主**通过；HDR GPU **648 项零失败**，五种 consumer **40 组／3346 项、最大像素差 0**，公共定向 **12600 项＋17 组**通过。共享回归的两个旧问题均在 D78D 保存点复现：旧 HEAD 函数比较失效、source pacing CPU fixture 缺少声明；其余共享尾部通过，不能报完整公共全套通过。

**实际游戏加载身份未知；Auto 色块、崩铁 0.6 最终清晰度、FG 方向和绝区零 TAA／大世界挂起仍待用户手动验收。** 未新增游戏性能结论。完整身份、保存点与证据见 [本轮报告](F6-TAA-FG-HDR-20261117.md)。下方为历史阶段。

## 历史：SR 前滤镜私有交换链隔离与原生设置边界已部署（2026-11-17 07:26 +08）

当前 F6 **D78DB7E3…／33,225,216 B** 已原位部署既有 local/F6-ASI；FileId／四条硬链接／五项即时配置与状态SHA保持，非.next。以580D冻结基线集成7项生产cpp与私有调用header，源码保存点1909项／37静态库；并行HDR、NR、FG与FactoryHookTarget未封版修改未混入。

修复滤镜owned factory／隐藏交换链进入公共DXGI路由、覆盖游戏互操作归属的问题；私有同步调用直通原始入口并排除后置observer，真实提交与完成退休保持。另补齐原生DX11 SR的既有RenderOwnerScope，解除滤镜设置依赖先发生普通Wrapped Present的隐式条件。

最终同一DLL **10/10实际DLL宿主**及六个公共定向suite通过，Release exit0。四种SR／public factory组合均唯一公共interop owner、零额外plain／wrapped接管，三阶段12连续当前像素正确。580D两条旧版负控虽像素通过，均检测到额外plain=1、wrapped=1；不能只靠像素证明公共归属。完整共享回归显式跳过，游戏新局加载、滤镜画面、SR+NR+FG、HDR与性能仍待手动验收。MI交给Astra；TAA并行HDR成果待另行合入。详见[私有边界与验证报告](F6-BEFORESR-PRIVATE-BOUNDARY-20261117.md)。下方为历史阶段。

## 历史：崩铁 TAA 全尺寸回放与 NGX 连续性修订已部署（2026-11-17 05:51 +08）

当前 F6 **580DC4D9…／33,222,144 B** 已原位部署既有 local/F6-ASI；原FileId／四条硬链接／16项即时保护SHA保持，无.next。在已装59B3基线上只合入本轮10项TAA修改，保留BeforeSR/FSR并行成果；冻结1904项源与37静态库，编译输入零漂移。

崩铁PID75672仍没有fullsize交付。实际PS6CA/VSF1CE剥离RDEF导致旧回放漏存CB与LUT，现从DXBC声明冻结资源并保留精确程序、当前常量、几何及EVENT认证。候选暂缺不再销毁NGX实例；有效当前输入恢复时reset，已学真实consumer尺寸独立于全局screen，消费者失败不降回低尺寸重建。

最终同一DLL **12/12实际宿主**、矩阵/声明负控**154项**及**10771项定向公共检查**通过，Release exit0。low continuity为1 Create/58 Evaluate/0 Release；fullsize仅真实256→427尺寸变化重建一次，之后同handle；NR长间断前后各18帧当前fullsize输出与恢复recording通过。完整共享回归显式跳过，既有编译警告保留。

**崩铁0.6游戏清晰度、技能期间及恢复画面、NR颜色和绝区零TAA/挂起仍待实机验收。** 本版没有新的游戏加载/内存SHA或性能证据；缺当前合法输入时保留实例但不使用旧帧Evaluate。详见[连续性与全尺寸报告](F6-STAR-RAIL-CONTINUITY-20261117.md)。下方为历史阶段。

## 历史：独立 SR 前滤镜与 FSR 最终集成已部署（2026-11-17 04:33 +08）

当前 F6 **59B3AF6F…／33,208,320 B** 已原位部署既有 local/F6-ASI，保留原 FileId／四条硬链接，16 项即时保护身份保持，无 .next；FSR 诊断桥保持 **6E608FA6…**。以已装 5CEA 保存点隔离合入本轮 31 路径，最终 1901 项源／37 静态库零漂移，未部署共享 root 的后续 WIP。

F6 自有 TAA／普通 NGX BeforeSR 描述已接通公共路线；崩铁和绝区零的实现不依赖 FSR。原生 DX11 与 DX11-w-DX12 的 R11G11B10／FP16／FP32 六项实际 TAA→ReShade→vendor DLSS 像素验证通过，最终九项 NGX／Neo 联合回归及六项公共定向 suite 通过，Release exit0。浮点保留源数值；原生 DX11 当前只支持 F6 管理的 soleRuntime，external／natural 路线尚未接通。Vulkan 原生和 Vulkan-w-DX12 保留编译及接口闭合，本轮没有新增其 BeforeSR 执行。

**三游戏新局加载、滤镜画面、NR／FG、延迟与残影仍待实机验收。** Rocket 三游戏子智能体调查已归档：菜单 owner 在 interop 交付失败后残留，shader hook 0x10DD 单独记录；两项生产修复均未实施。绝区零30952明确加载，71468缺同局加载证据，不能混用旧日志。

详见 [独立滤镜交付](F6-BEFORESR-INDEPENDENT-20261117.md)、[FSR 集成](F6-FSR-INTEGRATION-20261117.md) 与 [Rocket 三游戏调查](F6-ROCKET-THREE-GAME-20261117.md)。下方为历史阶段。

## 历史：崩铁 NR 坐标与最终尺寸链路／绝区零挂起跟进已部署（2026-11-17 03:19 +08）

当前 F6 **5CEA5C6A…／33,176,064 B** 已原位部署既有 `local/F6-ASI`，FileId／四条硬链接／16项即时保护SHA保持，无 `.next`。基于ABDA隔离加入本轮33项修改，冻结1897项源；共享root的并行工作保留，用户配置、profiles、ASI、选择和游戏状态未改。

崩铁PID63092低分辨率SR正常但fullsize为0：旧consumer VS白名单现改为保序、无损字面量与实际几何认证，保留原后处理UV／shader及真实EVENT退休。TAA已准备的depth/MV不再重复native翻转，picture-aligned与optical-flow权限分开。绝区零PID55284的auto实际落FSR2且无current receipt，现按TAA创建身份和明确DX12 DLSS偏好解析后端；实际source-device后端绑定适配先建交换链时序。Shared DX11 guides交还改为运输契约，冻结方向贯穿预检/SetResource；null Map后继AV加入口保护。

最终DLL **20/20实际宿主**通过：DLSS 256→427，正常/反UV/真实后处理回放，source NR深度及反馈，StarRail.exe身份与当前显式dlss_12，原生DLSS、source/Present切换及绝区零packed恢复/负控。定向 **12547检查＋7组**通过，Release exit0；既有警告及完整公共runner旧基线异常单列。

**实机仍待验收：颜色首次翻转层尚未定位，崩铁0.6最终清晰度、绝区零TAA与大世界挂起尚未关闭。** DEVICE_HUNG发生在null Map AV之前，不能以入口修复证明挂起已治好。后续自然新局按本局PID/加载身份读取实际fullsize与ConsumerScope证据；FG已接纳运输与性能仍须实机。详见[本轮报告](F6-TAA-NR-ZZZ-20261117.md)。下方为历史状态。

## 历史：TAA 等待链回归修复已部署（2026-11-17 01:45 +08）

用户最新实测确认上一版仍失败：绝区零 PID57012 与崩铁 PID57688 均曾选中 ready 候选，但没有 TAA evaluate／consumer delivered。绝区零实际为 2544×1584 TAA 目标与 2560×1600 screen；旧版仅凭尺寸差无条件等待全尺寸 consumer，阻断了原本可用的同尺寸 SR。崩铁也卡在等待链，且任何 compute 调度都会取消整条 pending。

现已按 profile 明确输出路线：先保持当前目标的 SR 回写，观察到真实、完整的放大链后才在后续帧延后；每一帧仍独立认证资源、程序、覆盖与几何。无关 compute 只检查实际 UAV 写入，不再整链取消；不透明命令仍撤销。失败 Present 撤销观察权限但保留旧 context 身份，换设备恢复须正常退休旧 Session；provider 尺寸变化在改写输出纹理前判断。

当前 **ABDA7D82…／33,155,072 B** 已原位部署既有 local/F6-ASI，FileId／四条硬链接／16 项即时保护 SHA 保持，无 .next。最终实际 DLL 两 DX11 后端 **9＋8 例通过**；定向 **10672 检查＋7 组**通过，Release exit0。原生、DX11-w-DX12 两路线均覆盖 16 像素尺寸差、全尺寸回放、无关 compute、opaque 取消、packed 恢复与源 NR；SR→Present NR→SR 的切换前后各 18 帧连续正确。

**新的游戏加载、崩铁 0.6 清晰度／NR guides、绝区零 TAA 与稳定性／性能仍待用户手动新局验收。** PID57012 的 device hung／d3d11.dll AV 原因尚未证实；最终宿主通过不等于该崩溃已修。完整公共 runner 的旧基线脚本异常仍保留。详见[本轮报告](F6-TAA-REGRESSION-20261117.md)。下方为历史状态。

## 历史：崩铁全尺寸SR／绝区零TAA部署（2026-11-17 00:37 +08）

当前F6 **D7E49266…／33,145,344 B** 已原位部署至既有local/F6-ASI；FileId／四条硬链接／16项即时保护SHA保持，无.next。独立构建已合入前一F036的NR／预览修复；外部桥D970EADB…保持，未改配置、profiles、选择、数据库或游戏状态。

崩铁0.6旧路线的1536×960同尺寸DLAA已扩展为真实较大consumer驱动的全尺寸SR，保留原低TAA/history/MRT副作用及实际EVENT退休；静态VB失效后可非阻塞恢复。绝区零已接入实际AE相机与B12 resolve、packed motion、同owner jitter门。最终DLL两DX11后端 **4＋5例宿主通过**，含全尺寸像素、AE/B12恢复、source NR及SR/NR往返；定向10649检查和7组通过，Release exit0。完整公共runner受旧HEAD基线脚本异常阻断，不能报全套通过。

**本版游戏实际加载、0.6清晰度、NR深度/运动、绝区零TAA及性能仍待用户手动新局验收。** 完整身份、保存点、回执及边界见[本轮报告](F6-TAA-FULLSIZE-ZZZ-20261117.md)。下方部署与“未实现”等文字为各历史时点。

## SR 前 ReShade 颜色认证已部署（2026-11-16 23:27 +08）

桥 **D970EADB…／1,261,568 B** 已原位覆盖既有候选DLL；FileID／一条硬链接／九项即时保护SHA保持，无.next，Fsr2TraceColorProducers仍1。F6保持并行NR线当前 **F036E363…／33,085,440 B**，本轮未写F6 DLL或改配置、选择、profiles、数据库及游戏状态。

已按真实producer程序、当前CPU常量及整图写入自动认证一次sRGB，独立于诊断采集；未知仍拒绝滤镜。精确15文件合并，其他132项保持，147项源冻结。三个全新构型完整编译0警告错误，完整CTest **104/94/69**，最终诊断／正式ON各四项实际F6+Core+NVIDIA SR联合 **8/8**；512→384→512六帧逐像素证明滤镜在SR前被消费。

**本轮已部署，尚待用户手动新局核对加载、滤镜画面及NR/FG组合／开销；不宣称延迟、残影或闪烁改善。** 详见[本轮交付](F6-BEFORESR-TRANSFER-20261116.md)。桥部署回执位于 Neo-FSR-Bridge/build-neo-release/producer-transfer-srgb-20261116/deployment.json；下方安装身份均为历史时点。

## 原神 NR 时域降噪与预览已部署（2026-11-16 22:17 +08）

当前磁盘 F6 **F036E363…／33,085,440 B** 已原位部署既有 local/F6-ASI；FileID、4 硬链接与16项即时保护SHA保持，无.next，桥仍 **9A129782…**。完整保留并行3D72的八项产品修复，未修改用户配置、选择、profiles或操作游戏。

已重写有符号残差时域估计：移除逐通道亮峰选择，采用快速／独立慢均值、RGB二阶矩、历史整形与启动预热；raw保持当前帧，长短先验单次合成。native模型guides按当前颜色相位准备，历史原始单位／相位及真实queue/fence/Reset不变。预览补SourceOutput私有DIRECT权限、纯模型／最终答案直接采样与Present侧逐slot进度。

Release exit0；最终生产HLSL **8383检查0失败**，原出生／相邻raw两类负控、16套定向公共回归与shared tail、19运行时场景、实体NVIDIA GPU嵌入DXIL两例各329检查、最终实际DLL两DX11后端3＋3例通过。**本版游戏加载、严重闪烁／转视角发白／残影及性能仍待用户手动新局；不调低最终历史稳定，不把合成降噪比当游戏改善。** 旧PID39776的模型中位28.77ms仍为主要已观察成本，本轮不宣称延迟降低。详见[实现、研究与交付](F6-NR-TEMPORAL-PREVIEW-20261116.md)及 `build/nr-temporal-preview-20261116/deployment-verified.json`。下方安装身份为历史时点；崩铁全尺寸SR与绝区零TAA仍未完成。

## 崩铁 NR 回源修复已部署／绝区零仍无替换（2026-11-16 21:37 +08）

当前磁盘 F6 **3D728BC2…／33,060,864 B** 已原位部署既有 local/F6-ASI；FileId、4硬链接与16项即时保护SHA保持，无.next。修复Present→源NR的退休入口和SR Apply过渡context误判；最终独立产品Release exit0、7套定向回归、两DX11后端实际DLL 6+3例、真实shader68检查通过。菜单Apply的实际游戏重建、加载、画面与性能尚未验收。

**崩铁0.6仍为1536×960 DLAA再放大，未实现全尺寸SR；绝区零PID39836仍121候选／0 ready，TAA替换未完成。** 最新采样改为真实输出签名、typed view及同owner的raster→temporal联合记录，真实B12两后端均1 seed+7 joined；这是诊断验证，不是游戏支持成功。PID39684第一次NR停写比首次SR Apply早11.39秒，不能混为同一触发。

本次由已部署A695源码保存点合入8个本轮产品文件形成独立构建，源码观察0漂移；共享树另一轮NR时域／预览WIP未混入交付且保留。不要以共享build/out或当前dirty树代替本版来源。报告：[本轮修复与未完成项](F6-NR-SR-APPLY-ZZZ-JOINED-20261116.md)，总回执：build/taa-sr-apply-20261116/delivery/receipt.json。下方安装身份和验收状态均按历史时点理解。

## 原神 PID728：反馈退休与复制等待修复已部署（2026-11-16 19:55 +08）

最终 F6 **A6950905…／33,043,968 B** 与共享桥 **9A129782…／1,195,520 B** 已原位部署既有目标，FileID、4/1 硬链接保持，无 .next；15 项即时保护 SHA 不变，Fsr2TraceColorProducers 仍为 1。保留并行 4512 的 NR/ZZZ 产品改动，未改用户配置或操作游戏。

本局确认旧 SR feature 停止 Evaluate 而未 Release，使已 GPU 完成的三代 recording 未 Reset，反馈长期 pending=3；现由真实 owner/fence 闭合闲置记录。复制路径分离 allocator/texture 槽，写前保留共享 reader GPU Wait，减少不必要的 CPU 槽等待；桥默认停用首帧/600 周期同步像素诊断。实际双代像素及去 Wait 负控、19 history 场景、七组选定公共回归及共享 tail、最终 F6 实际 DLL 3+3 例、最终桥三配置 104/93/69 与四联合全部通过。

**本版游戏加载、延迟和反馈画面尚待用户手动新局；NR 模型约 30ms 成本仍在。SR 前滤镜仍受真实 producer transfer unknown 阻塞，本轮未放宽准入。** 详见[本轮报告](F6-GENSHIN-LATENCY-FEEDBACK-20261116.md)及 `build/genshin-latency-feedback-728-20261116/deployment-verified.json`。下方 4512、CF0 等部署均为历史时点，不能作为当前磁盘身份。

## 崩铁 NR 关闭状态已核实／绝区零采集修复已部署（2026-11-16 19:29 +08）

最新F6 **4512362E…／33,043,968 B** 已原位部署既有local/F6-ASI；FileId／4硬链接／12项即时保护SHA保持，无.next。崩铁PID1704明确记录NR enabled=false，3300次TAA当前输出回写不能作为NR执行证明；截图源0表示尚无观测，旧界面误显示“缺失”。现在区分关闭、尚未观测、实际资源状态，保留上次完成及独立反馈开关。没有修改用户配置或操作游戏。

绝区零PID31108仍84候选／0 ready／0 SR，唯一CB全unknown。已修复无关draw耗掉producer帧窗口及unknown首样本后不能及时采实际写入的问题，两个DX11后端延后producer实测通过；**绝区零TAA替换仍未完成**。Release exit0，最终实际DLL 5+3例、定向测试与真实shader62项通过；完整公共套件未全跑，本版游戏加载、NR画面与性能未验收。

完整证据和接续见[本轮报告](F6-NR-DIAGNOSTICS-ZZZ-CAPTURE-20261116.md)、`build/taa-new-runs-20261116/delivery/receipt.json`。最终产物固定于 `delivery/product-final/`；共享build/out已由并行构建更新，不能替代4512交付。源码保存点1236项；构建前后存在4项已记录漂移，不能声称隔离构建或零漂移。下方CF0及其他部署均为历史时点。

## 星铁0.6源尺寸NR／绝区零诊断：已原位部署（2026-11-16 18:52 +08）

最新F6 **CF0D8860…／33,035,264 B** 已原位覆盖既有local/F6-ASI；FileId／4硬链接／即时12保护SHA保持，无.next。星铁PID43228已证实14100次当前DLAA输出，1536×960与Present2560×1600的NR guide错配改为同次SR源尺寸NR，持续细节历史与写回mutation收据已修。绝区零精确B12建立完整same-draw/producer诊断，尚缺新局raster jitter与运动契约，**仍不授权替换**。

最终Release、实际DLL两后端7例、真实shader62、source NR/feedback与晚切换补采通过；星铁抗锯齿观感根因、两游戏本版加载/画面/性能仍待用户手动新局。完整身份、修复与接续见[本轮交付](F6-TAA-ZZZ-SOURCE-NR-20261116.md)，证据在 `build/taa-zzz-adapt-20261116/delivery/`。下文安装与待测结论均为各历史阶段；保留并行原神桥交付，不恢复配置。


## 原神 PID44888：候选误识别修复已原位部署（2026-11-16）

用户本局反馈仍闪烁、帧数有改进；日志/实际 shader 证实普通照明 Draw 误入动态 FSR 识别。现统一校验六输入角色、双输出/历史关系与 render/display 令牌，缓存每次重验；错误 Draw 在接管与消费令牌前原样返回，重排/1:1保留。未添加场景绑定或 motion49 猜测解码。

18:48:15 +08:00，桥 **CF7DF084…／1,195,008 B** 已原位覆盖既有 candidate-before-sr-ao，FileId／链接保持，无.next；F6仍 **2C6A1530…／4硬链接**。最终诊断100/100、正式ON90/90、OFF69/69与当前F6四例4/4通过，12轮真实DLL像素/令牌正控及旧727负控闭合。部署前保留了两份外部更新的崩铁INI，重新采集的9项基线前后不变，trace1保持。

**新桥实际加载、闪烁/帧时间和SR前滤镜游戏画面仍待用户手动新局；producer transfer仍unknown。** 本轮没有改变F6产品或FG/NR退休语义；详见[本轮报告](F6-GENSHIN-FLICKER-20261116.md)，下方为并行TAA及历史阶段记录。

## 星铁 PID31040：TAA成功局已确认，性能只读审计（2026-11-16）

用户确认最新崩铁成功。本局主PS083513自动选择，末次采样 **9900 matches／9900 attempts／9900 current_outputs，copied_back=true**；安装仍为 **2C6A1530…**，会话与完整日志已固定，加载内存SHA为UNKNOWN。NR已完成68个GPU采样，总区间中位35.50ms、model27.84ms；这些是inclusive elapsed，不是独占算力或显示FPS。

已确认公共优化入口：TAA＋DX11-w-DX12八次整纹理复制、普通draw事务分配/锁、Resolve/Probe重复状态读取及高频DEBUG。尚未实施或改配置。完整身份、样本和边界见[性能审计](F6-TAA-PERFORMANCE-20261116.md)，证据在`build/taa-performance-31040-20261116/`。下方“待新局”仅代表各历史交付时点。

## 星铁 PID38396：实际深度覆盖判定已原位部署（2026-11-16）

最新安装 **2C6A1530FC494A680EA58909DC4E0E08844125D5735AB57BD2E6B9CE6C7986A7**／33,011,200 B／mtime UTC `2026-11-16T07:23:11.2363497Z`。15:28:37 +08:00 **DEPLOYED_IN_PLACE** 至既有 local/F6-ASI，FileId／4 硬链接／重新采集的12项保护 SHA 保持，无 .next；保留并行产品修改，未改配置、选择或操作游戏。

用户手动新局 PID38396 仍为116 candidate／116 analysis／0 ready／0 selection／0 evaluate，但有16条真实 projection jitter 到 owner_frame4500；主 PS0835 本次明确被 depth/stencil-tested guard 拒绝。29份 resolve 记录无ds0是无DSV强线索，旧采集缺行不能授权。新生产判定直接读实际 OM DSV＋state：无附件或深度／双面模板无条件比较允许；有筛选的 LESS/EQUAL 等仍拒绝，原draw的DS副作用和MRT/history保持。

共用快照补齐显式dsv_bound/valid、view/subresource、完整DS descriptor和coverage；修正原因限频漏报，仍保留300帧上限。Release exit0／39秒；最终实际DLL **DX11-w-DX12 29／29、native DX11 27／27**，新三正例各18帧SR，read-only LESS 320原帧／0SR，timed91帧；旧4E48两无DSV正例均18原帧／0SR负控。自动224／投影141真实回放／shader50真实resolve／Pass WARP9725与共享尾部通过。1,722项输入仅构建生成日期头改变，构建后到部署0漂移。宿主NR/FG关闭，未重测native vendor Shutdown1历史失败，未跑全部公共套件。

**该最终 DLL 的游戏加载、候选恢复、动态画面及性能仍未验收。** 详见[本轮报告](F6-TAA-DEPTH-COVERAGE-20261116.md)、`build/taa-starrail-run-38396-20261116/receipt.json`。以下部署均为各阶段历史。

## 星铁 PID54276：投影 jitter 已接入并原位部署（2026-11-16）

最新安装为固定 DLL `4E48CC0DF41D8D6E65C7FD5FA9E120E13BE4B27DCC6E9152B179912A564A0B76`／33,009,152 B／mtime UTC `2026-11-16T06:09:40.0375403Z`。14:16 +08:00 已 **DEPLOYED_IN_PLACE** 至既有 `local/F6-ASI`，原 FileId、4 硬链接和新采集基线的12项保护SHA保持，无 `.next`；保留并行原神释放修复与其他 dirty 产品改动，未改配置或启动器选择。

用户手动新局 PID54276 仍是117 candidate／117 analysis／0 ready／0 selection／0 evaluate，但本次四段采样已闭合真实投影 jitter：30份已知运动常量，21份同帧直接场景VP＋3份model组合比较，逆投影偏移与实际场景光栅位移相差不超过0.000103像素。新增按完整实际PS／VS字节身份识别的独立每帧来源，校验当前相机矩阵、CB写入、owner／配置代次、motion／depth资源与typed view；仅原Draw／DrawIndexed返回后可用，多相机、未知或过期输入拒绝。运行来源独立于35秒诊断窗口，原GPU退休条件保持。

Release exit0／83秒；固定实际DLL DX11-w-DX12 **25／25**、原生DX11 **23／23**，其中新投影正例连续18帧、长时正例91帧均真实SR回写，四类负例均保留原TAA／history且0 SR。旧 `3BE7F606…` DLL同例18原帧／0 SR按预期失败。自动WARP217／投影45及实际矩阵回放141／shader46及真实resolve50／事务314、HookOwnership／MethodHooks与共享尾部通过。未跑全部公共套件；原生vendor Shutdown1旧失败未重测，宿主NR／FG关闭。

**尚无本版星铁新局加载、真实SR回写、动态相机画面或性能验收。** 不把矩阵数学、绑定关系、CPU返回或宿主回读当作游戏像素／最后写者／GPU完成证明。源码为共享dirty树快照，1719项所列构建输入前后无漂移，2份生成身份头在构建后另行固定。交付与下一步见 [投影适配报告](F6-TAA-PROJECTION-20261116.md) 和 `build/taa-starrail-run-54276-20261116/receipt.json`；下方部署身份均为各自阶段。

## 原神 PID50264：卡顿链修复与滤镜采集最终部署（2026-11-16）

UTC08:02:30 将最终桥 `727BDF6D…`／1,190,400 B **DEPLOYED_IN_PLACE** 至既有 `candidate-before-sr-ao/FSR-neo-AO.dll`，原 FileId/链接保持、无 `.next`，九项配置/核心SHA及 `Fsr2TraceColorProducers=1` 保持。F6 保留并行星铁线当前 `2C6A1530…`／33,011,200 B，四硬链接保持；已用该实际安装字节重新跑最终联合，本线没有覆盖旧F6。

继承固定500ms释放修复、同Draw实际depth/motion SRV及provider变更前输入拒绝，移除按尺寸/可读布局猜选DSV。新增一次性实际VS/PS/CS输入view/资源/sampler/OM状态，实际原Draw/Dispatch返回及Copy/Clear/Update覆盖失配采集；不持有输入纹理引用、不读纹理内容、不增加场景绑定表。EVENT仅退休常量副本，CPU返回不是GPU完成，Map/Resolve/间接/Context1等未观察范围明确列出。

最终三构型实编exit0、77/72/56次CXX、编译器/LNK警告错误0，product map独立DllMain均归主CPP；诊断 **98/98**、正式ON **88/88**、OFF **69/69** 通过。最终727桥＋当前2C F6的release/caller-sRGB/neo-guide-reject/neo-unknown **4/4**通过；有效实例当前像素/三尺寸代次和仅初始provider switch保持。独立A469项/B520项、旧A类和实际DLL四入口各3轮绿色像素正确但旧writer仍真、新B正确拒绝的负控已固定。详见[本局报告](F6-GENSHIN-STUTTER-20261116.md)。

**真实producer transfer与第二实例motion编码仍unknown；SR前滤镜、大世界卡顿/NR闪烁改善和本版实际加载仍待用户手动新局。** 不把宿主/部署当游戏验收。新局采集由最终727桥自动取得，用户无需手动绑定场景资源。FSR保持本轮产品冻结，待新局证据后再推进编码契约。

## BeforeSR 联合验证与桥诊断原位部署（2026-11-16）

与FSR聊天完成生产查询fixture及真实Neo/F6/managed真核/SR联测：最终控制9/9（1正7负及真实旧桥控制）；新桥诊断B330DF14…和正式ON655346A3…实际DLL两例均通过，每例6帧、512→384→512、当前两色完整内部区域RGB±5，unknown被明确拒绝而SR继续输出。最终三套F6均固定并行线已安装3BE7F606…／32,997,888B的副本（早期控制为62CB，不混淆），本线未修改或重编部署F6产品。测试源码冻结、唯一主INI与选择保持、具体回执见[联合报告](F6-BEFORESR-JOINT-20261116.md)。

FSR已于13:19 +08:00将B330诊断桥原位覆盖既有candidate-before-sr-ao/FSR-neo-AO.dll，FileId／链接／INI保持。原神12:19 PID33628仍是external provider_missing失败局；当前游戏专用OptiScaler开关为False（DB晚于该局，不回填历史）。用户须手动启用实际F6，并为采集设置Fsr2TraceColorProducers=1。**真实game transfer仍unknown，SR前滤镜未获游戏验收**；不改设置、不操控游戏、不放宽准入，下方TAA身份由并行线保持。

## 2026-11-16 续接：PID42720 新局采集窗口修复并已部署

用户手动完成了新的星铁测试。固定运行证据在 `build/taa-starrail-run-42720-20261116/`：PID **42720**，日志 SHA256 `4B807DEB086BEB6EF4B3891C85D709FDB0D2CEA6EE8D14A36D64D066E43CD9E6`，本局仍为 **117 candidate／117 analysis／0 ready／0 selection／0 evaluate**。真实 `PS0835130E06208EA4` 的颜色、history、motion、depth 绑定关系保持；运动资源与 TAA `t3` 的对象/view 关联已确认，但仍不能证明最后写者、像素内容或 GPU 完成。跨样本矩阵相等仍不能推出 jitter 为零，场景光栅 jitter 仍 UNKNOWN。

本轮修复了三项采集状态问题：公共 DrawObservation 帧号改为独立 Present 序号，不再依赖从未执行的 SR 计数；采集改为首个目标后的 0／5／15／30 秒四段、每段最多 8 个连续源帧；常量记录绑定 CPU `write_serial`，未知样本带掩码保存，不再静默丢弃。光栅槽位淘汰保留同帧去重 ledger，着色器分析和异步证据提交分离，队列拒绝可在下一采集 checkpoint 重试；原 draw 返回后先封口观察 consumer，再执行 TAA 后续工作。

最终构建产物：`build/taa-starrail-run-42720-20261116/fix/artifact/OptiScaler.dll`，SHA256 `3BE7F60616B45D588C08E63DC7900C17874B7395478F1DDDEF7A9A1F1ABDAD5C`，32,997,888 B，Release exit 0。定向 WARP 217／shader 46／TAA pass 314，HookOwnership／MethodHooks 及共享尾部通过；真实 DLL DX11-w-DX12 **19／19**、原生 DX11 **18／18**，四段定时宿主采集 **6／8／8／8** 通过，旧 `62CB0C23…` DLL 的新采集负控按预期失败。

已按约定原位部署至既有 `local/F6-ASI`：安装 SHA256 同为 `3BE7F606…`，FileId `0x000000000000000000020000001b42ff`，4 条硬链接保持，无 `.next`；12 项受保护内容的当前 SHA 与上一固定回执相同。该交付只证明采集和宿主路径，**不证明星铁已经进入 SR，也不证明 jitter 或画面质量**。下一步仍由用户手动新局后读取 PID、加载身份、temporal／raster 记录，继续闭合真实 jitter。

## BeforeSR 本线更新：生产者绑定取证已合入共享桥，未部署（2026-11-16）

Neo 保存点 `ff1b443` 已补 shader／实际输出 view／GPU CB 快照与 SDK 消费锁存；真实输出的后续覆盖独立跟踪，修正旧追踪表漏记 OM UAV 写入导致的错误匹配。最终诊断 DLL 七项回归全通过（定向218检查、真实DLL普通与覆盖负例、BeforeSR／AO），旧 DLL 在新覆盖宿主中按预期失败；正式 NGX ON／OFF 均实编并核对诊断裁剪、大小及 DllMain。七文件已同步共享桥，保留并行 dirty；固定129项构建输入与共享树一致。详见 [取证交付](F6-BEFORESR-PRODUCER-CAPTURE-20261116.md)。

本批未部署 DLL、修改用户设置或操作游戏，未研究崩铁 TAA；下节并行线继续维护安装身份。**原神 producer transfer 仍 unknown，游戏 BeforeSR 滤镜仍未打通／验收**，绑定字节完整不等于像素编码认证。

## 当前：TAA 场景光栅关联采集已原位部署（2026-11-16）

已修正前版只采到 resolve 伴随 VS 的覆盖缺口：复用公共 DrawObservation 增加独立 TaaEvidence consumer，对实际 TAA 输入关联的颜色／motion／唯一原生 depth 资源采集场景 draw，不再受全屏 3／4／6 顶点和单实例过滤限制。`raster/` 保存实际 PS／VS、声明 CB 范围与 known 掩码、typed view／mip／array、draw 参数、owner frame／epoch 和完成状态。记录只在原 draw 返回后提交；资源匹配仍只是绑定关系，不证明像素写入、最后写者或 GPU 完成，也不授权替换。候选配额为真实 temporal 保留位置，失败入队不消耗成功样本。

最终 DLL SHA256 `62CB0C23FB594CCF3405BE6F7E877E2313E4EA722E8D4848536C8B5B3F7BC9B2`／32,993,792 B／mtime UTC `2026-11-16T04:13:16.1486005Z`，Release exit0／34秒，已 **DEPLOYED_IN_PLACE** 至既有 `local/F6-ASI`。原 FileId 和 4 条硬链接保持，核对的 12 项保护 SHA 不变，无 `.next`。源码为共享 dirty 树快照；1703 项构建输入前后仅生成的 resource_build_date.h 变化，部署前无进一步漂移，未将本批冒称独立提交。

固定最终 DLL：DX11-w-DX12 **19／19**、原生 DX11 普通 **18／18**；新增例证明关联的 indexed instanced 场景 VS 精确导出、连续 owner frame 与当帧 CB stamp 一致，缺 jitter 仍保留18帧原 TAA／辅助 history、0 SR。旧安装 DLL 在同类取证例中按预期失败。自动 WARP89、shader46、事务 WARP314，以及 HookOwnership／MethodHooks 定向与 runner 共享尾部通过；未跑全部公共套件，原生 vendor Shutdown1 既有失败未重测，宿主 NR／FG 关闭。

本次核对的星铁日志仍为旧 PID311924／相同 SHA，没有部署后的新局或真实 jitter。**星铁自动替换仍未成功**。后续读取用户手动新局的 temporal／raster，闭合 motion 资源关联及真实光栅 jitter，不猜零或矩阵布局。交付、最终字节测试、源码保存点及部署前后证据在 `build/taa-raster-evidence-20261116/receipt.json`；详见 [TAA说明](F6-TAA-INPUT.md) 与 [星铁研究](F6-STAR-RAIL-TAA-20261116.md)。下方均为历史阶段。

## 当前：真实星铁 TAA 已识别，光栅 jitter 仍缺证据（2026-11-16）

PID311924 的新日志已固定：Replace开启、107个候选、107项analysis和107份DXBC，0 ready／selection／evaluate。真实 `PS0835130E06208EA4` 确认为t1当前色、t2历史色、t3 UV运动（historyUV=UV-motion）、t0深度邻域；未在resolve中使用可识别的jitter。已修正分支合流丢失history依赖，并将已识别重投影与可替换的完整输入分开；缺jitter仍拒绝，不填零或猜布局。新增自动伴随VS／CPU常量已知掩码／资源编号取证，详见[TAA说明](F6-TAA-INPUT.md)与[真实着色器研究](F6-STAR-RAIL-TAA-20261116.md)。

新DLL SHA256 `799D9A155B12DC35B6301057B6D094917942CBDB5A6E0AA93181913B5DD45138`／32,964,608B／mtime UTC `2026-11-16T02:22:26.1236005Z`，Release exit0／87秒，已 **DEPLOYED_IN_PLACE** 至既有local/F6-ASI；原FileId及本次部署前现存4条硬链接保持，12保护SHA不变、无.next。前一并行批记载6条，不能将历史数量覆盖本次实际4条；本批未改变链接集合。部署前安装为并行 `C20AD1FC…`；已比对 `d563259` 的产品差异，除本批TAA／VS采集／词条及project注册外，只有非产品test fixture差异，NR单写者等产品修改保持。本产物是共享dirty树快照，不能冒称独立d563259提交产物。

固定实际DLL：DX11-w-DX12全套18／18、原生DX11本批选测5／5；真实目标DXBC回归50、shader合成46、自动WARP43、事务WARP314和本地化runtime6181通过。缺jitter的实际DLL例验证完整CPU常量、known掩码及精确VS导出；保留18帧原TAA／辅助history且0 SR。整体UI源码词条检查仍因其他并行内容缺译失败，未跑完整公共回归、未重测原生vendor Shutdown1旧失败。NR／FG宿主关闭，游戏回写／画面／性能未验收。

交付 `build/taa-starrail-failure-20261116/run-311924/delivery/`；1706项构建输入前后只有脚本生成的resource_build_date.h变化，构建后产品无漂移，85文件源码快照及patch保留。下一次用户手动新局读取temporal资源关联与连续常量，不重做REA，不改用户设置，不操作游戏。下方均为各阶段历史。

## 当前交付：源输出 NR 已原位部署；BeforeSR 编码仍阻塞（2026-11-16）

独立保存点 `d563259`／分支 `codex/f6-source-nr-before-sr-20261116` 的正式 DLL 已 **DEPLOYED_IN_PLACE** 至既有 `local/F6-ASI`：SHA256 `C20AD1FC10D496800866B5618A9A1A5924F20BAA44B9D45B15F0B60121F1DDA8`，32,947,200 B，FileId 与 6 条硬链接保持，核对的 12 项保护文件不变，无 `.next`。完整保留下面 TAA 采集修正版的固定快照；未调查 TAA、未改用户设置或操控游戏。

原神 NR 只在成功当前 SR 输出上录制，经原 CopyBack 返回游戏后期／HUD；删除独立 Present NR 写者，修正 Resize 时新 token 被旧代次退休快照误收的问题。严格像素两组各 3520 检查／19 源／16 次真实 NR 写入／3 次 Resize 后恢复通过；Release、正式 DLL 15／15 及定向＋共享公共回归通过。实际生成帧、显示画面及游戏闪烁／残影仍未验收。TAA 兼容原生 compute 首次一帧未替换，原失败保留，同候选单项重跑和已部署对照均通过，原因未确定。

HoYoShade 单 runtime 的真核中灰 sRGB、局部写回、正／反 Z MXAO 及当前深度法线更新通过。Neo `44c437b` 修复 AO 实际 UNORM view 缺失，NGX ON 81／81、OFF 66／66及旧 DLL 负控通过；本轮桥未部署，保留并行桥工作。**原神上游 producer transfer 仍 unknown，游戏 BeforeSR 继续明确拒绝，不能称 SR 前滤镜已打通。** 详见[本轮报告](F6-SOURCE-NR-BEFORESR-20261116.md)；下方 TAA 用户失败仍有效，旧部署身份仅指各自阶段。

## 当前：崩铁 TAA 自动替换未成功；采集修正版已部署（2026-11-16）

用户手测反馈无 DLSS。已固定 PID314288 日志：103 个不同候选，`TAA analysis/selection/evaluate/input` 均为0；没有进入实际超分创建。安装字节核对仍为 `4571F10E…`，加载内存字节未知。旧版没有记录空recipes／Program缺失原因，不能断言该局具体解析失败类型。

已修正 `ClassLinkage != nullptr` 导致 PS／CS DXBC 不被采集的确定缺陷；旧实际DLL负控两项均0／18 SR，新版两项18／18 SR及辅助history正确。新增所有候选的限频解析日志、具体未支持指令、自动后台 DXBC／反汇编／绑定证据，面板显示数量及诊断目录。不更改替换准入、GPU退休、原TAA／history或用户配置。

最终DLL `551CCFF9F80605E0AB9D20899B402B9BA00E6F9B7B4962DCE5F48388B054D477`／32,947,200B，mtime UTC `2026-11-16T01:27:05.8894412Z`，Release exit0／81秒。实际DLL DX11-w-DX12 18／18、原生DX11普通17／17，shader39／自动WARP39和本地化runtime6175通过；完整UI源码词条检查因其他并行UI缺译仍失败，未改该并行内容，原生vendor Shutdown1既有失败未重测。

**DEPLOYED_IN_PLACE** 至既有 `local/F6-ASI`，FileId、6硬链接和核对的12项文件SHA保持，无.next；未改用户配置或操控游戏。证据统一在 `build/taa-starrail-failure-20261116/delivery/`。真实崩铁目标DXBC仍未取得，不能把采集修正或宿主通过当作星铁已可用。下一步读取用户手动新局的自动诊断，不重做REA或要求猜profile。操作及本轮边界见 [TAA输入说明](F6-TAA-INPUT.md)。

下方为历史阶段，不覆盖上述失败结论。

## 历史：TAA 自动替换与用户候选选择已部署（2026-11-16）

按用户最新目标完成无需手填 profile 的 D3D11 TAA／TAAU 自动分析与替换，复用普通 NGX SR／NR／FG 输入链。超分页面现为关闭／发现／自动替换，候选下拉框支持自动选择或按 PS／CS＋完整指纹固定；`*` 表示已推导并通过实际输入检查。缺 jitter／深度证据、候选消失或输入变化时保留原 TAA，不用旧帧补造输入；切换候选遵守旧 provider 的实际 GPU 退休。高级显式 profile 仍可选。

Release x64 exit0／150 秒。已用固定 DLL 跑实际两后端矩阵 **15／15＋14／14**，shader 分析38、自动 WARP39、生产 transaction WARP314、HookOwnership／MethodHooks 和本地化6163通过；完整公共套件未重跑，NR／FG 在宿主中关闭。原生显式 vendor Shutdown1 既有 `_nvngx+0x44e54` AV 未修复，不能计作通过。

**DEPLOYED_IN_PLACE** 至既有 `local/F6-ASI`，SHA256 `4571F10E3B6B6F831C1B7964D82E0295D6540D55D396BC0B805C3481B4DEB2B6`，32,939,520 B，mtime UTC `2026-11-16T00:14:23.2284390Z`。原 FileId、6 硬链接和核对的12项文件哈希保持，无 `.next`，未修改安装配置／启动器选项或查询、操控游戏。源码是 `e9c1d0e` 基础的 dirty 快照，当前身份以 `build/taa-auto-delivery-20261116/source-identity.json`、固定 artifact 和 `receipt.json` 为准，不把并行保存点当作本次提交。

下一步由用户手动重新启动游戏并选择自动替换／自动选择，再确认新局加载身份与 `TAA analysis`／`TAA evaluate`。此前崩铁 `PS 0835130E06208EA4` 只是观察候选，新版星铁适配、NR／FG 画面与性能仍未验收。操作与边界见 [TAA 输入说明](F6-TAA-INPUT.md)。以下全部为各阶段历史记录，其中“当前”“最新”只指当时阶段，不覆盖本节。

## 历史：TAA 显式 profile 首版已原位部署（2026-11-16）

本任务新增独立 D3D11 TAA／TAAU 输入源，将冻结的当前颜色、原生 motion／depth 和真实 CB jitter 接入普通 NGX 后端；默认 Off，超分页面可选择发现／替换，必须显式 profile，未附已确认的星铁预设。按实现路由修复了实际 context state 切换造成的隔帧失效，保留原 TAA 及辅助 history 写入、当次输出回执和真实 GPU 退休条件。

最终 DLL `FA906DC0…`／32,888,320 B，Release exit0。独立实际 DLL：DX11-w-DX12 9／9、原生 DX11 普通 8／8；原生显式 vendor Shutdown1 仍在既有 `_nvngx+0x44e54` 失败，单列保留。WARP314、Hook／GIMI 及选定公共回归通过。按用户“请部署”授权，**DEPLOYED_IN_PLACE** 至既有 `local/F6-ASI`，FileId 与 6 条硬链接保持，12 项受保护文件哈希未变，无 `.next`；本任务未改安装配置、启动器选择或操控游戏。当前安装身份以本节为准，下方为此前阶段记录；本候选的源码身份以 TAA 固定快照为准，不据此宣称并行 `f88e219` 保存点已合入。星铁绑定、NR／FG 实际效果与性能仍未验收。说明和回执见 [TAA 输入实验](F6-TAA-INPUT.md)、`build/taa-delivery-20261116/receipt.json` 及其 `deployment/` 子目录。

## 最新：单 runtime BeforeSR 已部署，NR 闪烁仍未修复（2026-11-16）

独立产品保存点 `f88e219`，测试保存点 `87843d8`；Release x64、真实 DLL 九例及外部核心先加载组均通过，完整公共回归 exit 0（工作树存在并行修改，身份边界见报告）。已向既有 `local/F6-ASI` 原位部署，SHA256 `F37A8ECB414F6652D6CC42F0C6444A9F4DC1B749E2E9E5CCB237E8A8669141CD`，6 条硬链接、FileId 和 12 项受保护内容保持，无 `.next`。自管模式仅一个 DX12 效果 runtime，真实颜色／深度／Launchpad-MXAO／reload／resize 宿主通过；游戏效果尚未验收。

NR 重复 Present 覆盖成品已用真模型像素复现，严格保持红测仍失败；缺最终内容版本，不交付猜测性重放。Neo 输入编码仍 unknown，游戏 BeforeSR/MXAO 仍有独立阻点。并行 TAA 实现未纳入本批；崩铁只读研究不能确认 TAAU。交付及后续条件见 [本批报告](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/docs/F6-SINGLE-RUNTIME-DELIVERY-20261116.md)。下方为历史记录，长期性能继续暂停。

## 最新：Neo Present 入口修复已复核，游戏待验收（2026-11-16）

Neo 已复现真实 Present 恢复 context Draw／DrawIndexed 槽，旧 `50BA73C1…` 两项 provider 负控均失败；新 `682FB302…` 在 Present／Present1 返回前按需恢复入口。已只读核对两项 provider 连续输出、真实 F6 ForHwnd 矩阵8/8及AO硬件4/4。此前本会话8+4项控制没有覆盖 Present，其通过不排除该故障。Neo 已更新原 AO 候选目录的 `FSR-neo-AO.dll`（755200B、SHA256 `682FB302C5FDDF1CAE2DB37586D0B011B39EB127FFB9D6E92598F98E5C52D413`），同目录现为 `external`；本会话未改产品／用户配置或再次部署。安装 F6 仍 `3de4270`／`B81F992E…`，BeforeSR候选 `7f15810` 仍未部署。新局游戏接入、深度／MXAO、残影与性能仍待各自验收，长期性能任务保持暂停。原PID210300／268808证据、旧负控及新回执见 [本次报告](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/docs/F6-NEO-INGRESS-20261116.md)。

## 最新：typeless BeforeSR 候选，未部署（2026-11-15）

产品保存点 `7f15810`；Release x64 和真核颜色／局部写回／深度／Launchpad-MXAO 已通过，固定文件与完整回归见 [本批报告](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/docs/F6-TYPELESS-BEFORESR-20261115.md)。统一本次生产者准入和 typed-view 契约，保留未知／HDR、资源／代次及实际 queue／fence／Reset 边界。**BUILT_NOT_DEPLOYED**：安装仍为 F6 `3de4270`／桥 `13617E0F…`，六硬链接保持，无 `.next`，没有推送或配置修改。

用户已确认崩溃由错误插件导致，当前正常，停止崩溃调查；这一反馈不作为 DLSS／MXAO 验收。无 ReShade 接入、实机深度／MXAO、残影及性能仍各自待证，长期性能任务保持暂停。下方均为此前阶段记录，不能覆盖本节。

接手入口：[2026-11-15 交接快照](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/docs/F6-HANDOFF-20261115.md)，集中记录版本身份、证据边界、未解决项与后续排查顺序。

## 当前：桥缓存工厂与 ReShade 预览修复已部署（2026-11-15）

用户最新确认：无 ReShade 的桥＋F6 仍无 DLSS 输入、画面模糊；加 ReShade 后 NR 细节严重拖影，FG／NR 深度、运动和细节调试无画面。**本次修复两个已复现的兼容缺口，尚未完成游戏验收；严重拖影、MXAO 深度和性能仍未解决。** 长期性能 goal 保持 paused，不恢复已搁置的生命周期重写，不改 NR 细节算法或用户设置。游戏由用户手动操作，不催测。

### 当前源、构建与部署

- **F6 产品保存点 `e4d535c326c805562d9d4ea8889b7dcab91fc5a2`／标记 `e4d535c`。** GuideCapture／GuidePreview 统一识别已知包装设备的实际 native 身份，严格要求 GetDevice 成功；输出 root、PSO、SRV heap 和 reader fence 在实际输出 list 的设备创建，immutable Display 由 worker 准备，每个实际 reader 独立持有，仍需实际 GPU 完成和成功 Reset 才退休。冻结时切换 historyView 立即撤销旧缓存资格。未放宽生产 queue/fence、Reset 或异设备拒绝。
- **桥保存点 `f30747cdfba45b53c592b596a28e9e65ccbe68e4`，已同步并确认 `thx114/genshin_fsr_brigde:main`。** 仅补真实系统模块的两个 D3D11 factory 入口，覆盖先缓存地址、后加载桥的漏观察路径；与现有 provider／IAT 路由共用最外层创建观察，不添加 Draw 全局 detour。两个入口准备完后登记现存调用线程再提交；失败回滚，生产回调模块固定至进程退出，不在 DllMain 等待调用者或摘钩。已重新 fetch `upstream/main` 并确认 `2db978753eb82ae8e4f90b8a0a13023db832b721` 是提交祖先。普通 push 因连接中断失败；最终通过 Git data API 上传完全相同的 blob／tree／commit，以非强制 ref 更新发布，提交与源码树身份不变。远端读取确认及传输失败记录见 `bridge-push-result.json`／`bridge-api-publish.log`。
- **两 DLL 已原位部署，无 `.next`。** F6 为 32,595,456 B／SHA256 `B5734531228320FA2610CE14E9E48B0401AA7F7E85DA4CF440F6E2F1FAE9F515`，mtime UTC `2026-11-14T23:25:57.3801115Z`；桥为 806,912 B／SHA256 `3380716A4BCD3870562CB21C6F2476726D1163703468D31C3592671F47C1BA2F`，mtime UTC `2026-11-14T23:58:20.5617564Z`。原 FileId、F6 的6条及桥的2条硬链接保持，9份受保护内容哈希不变。未更改启动器选择、profiles、INI、ASI 或 ReShade core，未查询或启停游戏。总回执 `build/code-followup-20261115/latest-compatibility/delivery-result.json`。

### 验证与现场边界

- 桥最终 NGX ON／OFF 均 **34/34**，覆盖并发缓存调用、借来事务的冲突保留、第二 Attach 失败后完整回滚及重试，以及 FreeLibrary 后真实 WARP／硬件绘制、像素和生产捕获回执。最终桥＋F6 的独立硬件宿主 PID264464／226772 两种加载顺序均确认 `e4d535c`、实际 ForHwnd、真实像素及 Draw 候选捕获。这不证明游戏实际使用缓存 factory，也不等同游戏 NGX 派发、Present／FG 或性能验收。
- F6 真实 WARP 预览 **1,318,422** 检查、producer replay **58**、menu output **993**、相邻 GuideCapture **24,055** 通过。包装设备测试是转发 COM facade，并非真实 ReShade DLL；覆盖同 native 包装→原生输出的 NR／FG 深度、运动、历史像素与实际异适配器拒绝。完整 shared 未跑。F6 Release exit0／1分52秒，既有构建警告保持；桥最终 ON／OFF 构建 exit0。独立只读复核无确定阻断，标准 Detours allocator 条件限制未动态复现，不宣称已消除。
- **本次用户游戏反馈对应旧 F6 `150f590`、PID213756。** 匹配桥日志证实 NGX Init／Create 成功，F6 有 Evaluate、桥有 DISPATCH_OK；反馈源推进3／600／1200／1800，dispatch1800 的 completed/reset=1798、awaitingReset=0。上次 token 长期未关闭没有复现，但不能把反馈推进当作无拖影。完整直接 F6 快照为 `opti-live-pid213756.log`（11,919,335 B）；Hub 快照较早。无 ReShade 的 PID224756 仅有06:11:34–06:12:20区间且无 NGX，对应桥日志已覆盖，不称整局零调用，也不能配213756桥日志。
- **严重拖影尚未修复，保留旧算法。** 已记录两项待证实的数据对应问题：短稳定器的 previous RGB 来源为长历史出生颜色，和稳定残差时间来源不同；late Present 整张颜色配 earlier SR guides，metadata known 不证明 HUD／空间滤镜后的逐像素对应。尚无当前游戏 GPU 复现，不据静态审计宣布根因。BeforeSR 仍以 `color-transfer-unknown-or-hdr` 拒绝，MXAO 未修；不能绕过色彩合同或拿最终 swapchain 语义授权低分辨率源。

本轮证据目录 `build/code-followup-20261115/latest-compatibility/`，详细发现见 `latest-run-findings.md`；保留所有失败记录。实际加载、新预览、严重拖影、结构参数变化、显示 FPS 及完整 Reflex≤60 ms 均待各自验收。保留既有 dirty `tools/runtime/Invoke-ExactGameEntry.ps1`、`pelican_bicycle.html`。后续自然新局先绑定两个新 DLL 身份及同局日志，不用旧加载或离线通过替代画面结论。

## 历史：ReShade 设备身份适配已部署，游戏验收待定（2026-11-15）

用户最新反馈仍为：无 ReShade 的桥＋F6 无 DLSS 输入；加 ReShade 后进入大世界细节反馈失效、调整“结构强度”附近滑条后 NR 掉效、卡顿、MXAO 无深度。长期性能 goal 保持 **paused**；本轮只处理上述兼容链与现存同局证据，不恢复已搁置的 Execute／Reset 重写、不改 NR 细节算法。游戏仍由用户手动启动、操作和退出，不改启动器选择、配置、profiles 或 ASI，不催测。

**本轮产品保存点 `150f59008a837634d912b606a3888ba40d143750`，标记 `150f590`，已原位部署。** 公共 NR `SameDevice` 统一使用现有 `D3D12DeviceIdentity::Same`：支持已知 ReShade／Streamline 包装设备的实际 native 身份，两个 `GetDevice` 必须严格返回 `S_OK`；未知、空、异设备仍拒绝。历史路径委托同一实现，不改历史算法、队列、实际 execution fence、成功 Reset 或隔离条件。

- **现场与候选的边界：** PID257628／`899d7ca` 的阻塞记录 source395（后为1395）、私有 group0/slot2：实际 execution fence 与私有槽 done 都已完成，`pending=false`、`sourceDepthFinished=true`，但 `tokenClosed=false`。源码退休 helper 原用严格 COM 身份，可能把包装设备与同一 native 设备误判不同；这是已复现的身份判断缺陷，尚不能把它认定为该局唯一根因。04:55:46.187657 的 `tuningChanged=true` 后等待旧 NR 代次，直到结束没有新模型 ready，符合用户所报滑条掉效。不得删除退休守卫或把 GPU 完成直接视为录制关闭。
- **验证：** 新测试在产品修复前准确失败；修复后真实 COM／WRL 的 CPU 身份测试 841 检查／47 场景通过，恢复严格 COM 的负控失败；18 个独立 WARP DetailHistory 生产生命周期用例、NR 重配置 30 场景／191 检查通过，三个不安全退休负控均检出。shared 未全量重跑。独立只读复核无阻断。Release x64 exit0／201 秒，既有 C4744 和 LNK4098 警告仍在，未宣称零警告。
- **部署：** DLL 32,592,384 B；SHA256 `9B7D2154F0DF63DF524EF59BF4CAC414586141833624B07A9D85387D4CAABDD1`；mtime UTC `2026-11-14T21:28:05.8983606Z`。`local/F6-ASI` 回执 `DEPLOYED_IN_PLACE`，原 FileId、6 条硬链接、核对的9份受保护文件哈希保持，无 `.next`。没有构建选择／配置调用，也没有查询或终止游戏进程。证据 `build/code-followup-20261115/device-identity-repair/delivery-result.json`。

**仍未修复／验收的独立链：** PID257628 的6次 BeforeSR 都在深度绑定前以 `color-transfer-unknown-or-hdr`、`sdr=false` 拒绝，不能据此认定深度复制失败。桥的 `forced-off / flags=0xA` 只声明非 HDR；颜色为 RGBA8 TYPELESS，原 Color SRV 的 typed-view/transfer 语义没有随原值复制传到 NGX/F6。当前既无明确低分辨率颜色声明，也不满足现有 typed-format 门。不能用最终 swapchain 的 G22 声明授权低分辨率输入，不能直接设 `sdr=true`；应沿实际生产视图、复制和本次共享输入建立契约，再验证已有深度绑定。未改 ReShade core 或 FinalOutput/生成帧深度。

无 ReShade：PID246464 已确认 F6 加载但完整 F6 日志无 NGX 调用；其目录内 `bridge-live-snapshot.log` 的 header 实为 **PID257628**，不得用于246464。PID257436 桥创建成功但无 `draw_hook_active`，该局没有 F6/ReShade 日志，组合及实际 F6 加载未知，目录名称不能作证明。桥仍为已推送的 `19bc2c6`；本轮未改桥产品代码。新隔离硬件探针证实：预先缓存真实 Draw callable 后，像素正常但绕过当前 vtable 捕获；普通调用对照通过。它证明现有测试覆盖缺口，**不证明游戏走此路径**。禁止据此盲目加函数 detour、截获 wrapper 外层或恢复内部 FSR 捕获。

此前混合 `StartupDeviceProbe` 只有设备／QI／复制，没有 Draw 或交换链，不能作为绘制兼容证明。本轮新增隔离 ForHwnd 夹具，使用246464配置副本（只将日志指向私有目录并关闭控制台／异步日志／ASI，不改安装配置）；实际调用硬件 D3D11CreateDevice→2560×1600、SRGB、单缓冲、Flags2的CreateSwapChainForHwnd。PID252156（F6先）、189948（device-only后getter）、177164（桥先）均确认加载150f590、创建真实Dx11wDx12SC HWND、两次RGBA绘制和桥候选捕获通过。返回A、高版本E、往返base B在本机同址且Draw槽均属于桥，没有复现接口别名漏接。此夹具不加载用户ASI，不做Present/FG派发、显示FPS或游戏验收。初始两次并发及一次顺序运行在F6日志前以0xE06D7363退出；后续夹具增加异常报告后各目标路径通过，初始异常根因仍未知，失败记录与工具回执保留，不能据后续通过抹去。证据 `build/code-followup-20261115/compatibility-restoration/forhwnd-capture-20261115/summary.json`。

同局卡顿统计：04:54:35.979–04:55:46.188 的1560个源调用间隔 P50/P95 为43.77/56.77 ms、最大268.06 ms，7次超过100 ms；128份去重 Reflex 报告 P50/P95 为72.57/119.37 ms。24份 NR 队列分段 P50 总段27.678 ms／模型26.108 ms，不含 SR/FG，不能当独占 GPU 活跃成本。重建后间隔缩短时 NR 已停在等待，不能作为同功能性能改善。显示 FPS、完整含 FG 延迟及≤60 ms 目标仍未验收。统计明细 `build/code-followup-20261115/pid257628-reshade-final/log-timing-analysis.json`。

下一自然新局先确认 `150f590`，核对私有 token 实际关闭、反馈发布继续推进及结构参数重建后出现新 ready；没有新局不得宣布反馈、滑条、预览或性能恢复。保留 `Invoke-ExactGameEntry.ps1`、`pelican_bicycle.html` 既有 dirty。

## 历史：桥接 DLSS 与 ReShade 持续反馈（2026-11-15）

长期性能 goal 已核实为 **paused**。当前仅处理用户报告的“桥＋F6 检测不到 DLSS”和“桥＋F6＋ReShade 细节持续反馈拒绝”；不继续历史算法优化或已归档的 Execute／Reset 生命周期重写。用户手动启动、操作和退出游戏，不改启动器选项、配置、profiles 或 ASI，不催测。

**NR 持续反馈尚未修复。** 已保存 PID251972、F6 `17c8aa2` 的同局原始日志及 SHA256：模型 NGX Evaluate 日志2293行，FG成功派发日志2269行；dispatch600／1200／1800均有1个pending历史记录，拒绝理由为 `recording-awaits-completion-and-reset`。最后发布源停在12，不能把发布者12认定为阻塞记录。GPU计时完成及Reset仍增长，但旧日志没有该记录的list、token、真实queue／fence和私有slot身份，不能据此认定全体Reset漏报、ReShade reader未归还或深度滤镜是根因。无ReShade的PID255468仅保留启动约36秒快照，桥日志被后局覆盖，不能证明整局零NGX。

F6产品保存点 **`899d7cae378a73e7bcefcd816455a77b26d83bd5`**，嵌入 `899d7ca`：只在既有受限cadence闸门内、确实发生该拒绝时，输出阻塞历史记录的token、实际execution fence及匹配Late私有owner状态；不授予复用，不调用Reset／Collect。恢复的11个算法／shader文件与 `5d0f0ae` 哈希仍相同，DetailHistory／DetailReuse与恢复保存点 `088aced` 仍一致。Release x64 exit0／86秒，18个独立DetailHistory生产生命周期用例通过；shared未全量重跑。

桥产品保存点 **`19bc2c68341cad8b33231b59477b3fda760e80bd`**：修复创建接口只返回device、随后才获取immediate context时漏装Draw捕获；同时补全context-only的配对device，并释放临时getter引用，不改变调用者输出或既有代理。旧安装DLL真实WARP负控像素正确但hook／候选捕获失败，新候选NGX ON、OFF各25项回归通过，涵盖WARP／硬件、device-only／context-only／combined和完整RGBA像素。候选日志回执只证明捕获，不能等同NGX派发或实际游戏根因。测试文件流等待失败记录保留；最终在隔离宿主截获既有debugger sink实际生产消息，退出前等待event回执，没有修改生产logger。最终桥＋F6独立硬件宿主两种加载顺序通过。

本次成功fetch上游 `2db978753eb82ae8e4f90b8a0a13023db832b721`，确认是桥提交祖先；非强推至 `thx114/genshin_fsr_brigde:main`，ls-remote已确认 `19bc2c68341cad8b33231b59477b3fda760e80bd`。未改或发布额外运行包。

**两DLL均已原位部署，实际游戏加载尚未验证。** F6：32,592,896B／SHA256 `B6E031EC6CF61F119329F688D8DEE0AA2EA5157821EB4461E2E56E6E8C12FB42`，mtime UTC `2026-11-14T20:23:33.693983+00:00`，既有 `local/F6-ASI/OptiScaler.dll` 保持原FileId及6条硬链接。桥：800,768B／SHA256 `14FCC37DA53916A82E2F53F4BD9EA2CE06D84A37C4C7421C38C9849789C78039`，mtime UTC `2026-11-14T20:36:59.733436+00:00`，既有 `temp3/Dx11FsrBridge (2).dll` 保持原FileId及2条硬链接。两部署回执均 `DEPLOYED_IN_PLACE`，无`.next`；核对的9个配置、ReShade及受保护源码文件哈希未变。部署核对首次把正反斜杠路径直接比较而误报，规范化完整路径后匹配；失败记录保留，DLL未回滚或再次覆盖。

上一阶段旧NR恢复 `088aced`、物理输出预览兼容 `17c8aa2`、桥私有COM槽保留 `e061e2d` 仍保留。它们的离线通过不代表用户画面验收。下一自然新局读取 `899d7ca` 的精确blocker日志，再定位并修复实际断链；当前无新局，不能宣布持续反馈、无ReShade DLSS接入、预览画面或性能已恢复。完整Reflex≤60ms及FPS仍未验收，旧约101–113ms仍未达标。

本轮不可变原日志、最终构建、测试、部署及保护核对在 `build/code-followup-20261115/compatibility-restoration/sr-feedback-investigation/`，桥测试与失败留痕在桥仓库 `build-package-bridge/`。证据总回执 `delivery-result.json`。保留 `tools/runtime/Invoke-ExactGameEntry.ps1` 与 `pelican_bicycle.html` 既有dirty；本轮只读Sol high均已关闭。

## 历史：轮廓稳定与线程归属修复（2026-11-15）

产品保存点 **`1f07b0b464be381951cd9fe220507ccbe525f44e`**，嵌入标记 `1f07b0b`。Release x64 exit0 / 98秒；DLL **32,599,552 B / SHA256 `D6976017E368FEC38F6021C4EC2CED619202CFF741262E70398BE5AB05C908DD`**，mtime UTC `2026-11-14T17:13:38.9097987Z`。UTC17:17 原位覆盖既有 `local/F6-ASI`，部署回执 `DEPLOYED_IN_PLACE`；原 FileId `0x000000000000000000020000001b42ff`、6条硬链接和核对的6份配置/内容哈希保持，无 `.next`。构建前后2084项输入哈希一致，946个导出名称与先前安装DLL一致。本节覆盖下方历史部署身份。

- **细节稳定：** 短稳定器现在检查紧邻源帧 t7 的实际采样跨度，拒绝双线性均值恰好相同的消失轮廓。floor 不覆盖结构失配。复用长历史已验证的当前四邻；cross 判据将拒绝时，再以当前3×3范围和本次footprint最强tap补足二维拐角/单像素的采样衰减。平坦路径不增加纹理读取；不改绑定、常量ABI或退休权限。DXIL/嵌入头字节一致，重新生成的Vulkan字节码不变。
- **Reflex与调度：** PCL递归保护从进程共享数组改为按SDK枚举大小的TLS；Sleep和marker均以RAII恢复嵌套状态。限帧节拍和自动复位timer归同一线程，线程退出关闭HANDLE。ViT `Split` 仍逐项执行原有Drop/TakeGap，仅实际需要改链时物化输出数组；原样提交不分配、不复制launch。timer竞态仅在启用限帧且并发时成立，不能解释旧cap=0局。
- **已验证：** 生产HLSL/WARP正向4197项检查通过，包含长历史开关、floor 0/.65/1、FP16/FP32、三轴消失轮廓及独立CPU双线性重投影的corner/point。单独恢复cross-only的负控336项中96项预期失败，准确捕获有效细节被误拒绝；此前只做cross的候选从未部署。28个历史生命周期场景与3个NVIDIA `10DE:28E0`/嵌入生产DXIL场景通过。Reflex保护31项、ViT等价与原样零分配6712项、真实并发timer48次、Reflex计时/报告与FG pacing/源调度定向回归通过；shared未全量重跑，未运行游戏或Vulkan实卡。
- **阶段成本：** 同宿主、2144×1344工作图、1536×960 guides、平坦合成输入，当前/旧/当前各80样本GPU P50为 **2.475008 / 2.432512 / 2.478080 ms**；本夹具增加约 **0.044 ms**。D3D12 debug errors=0、GBV关闭，exe和两版CSO哈希前后绑定。不能将阶段成本当游戏FPS或完整Reflex改善。

**用户已明确“稍后再测，先继续代码工作”。** 不再催测或运行隐藏FG宿主；只由用户操作游戏/选项。本版实际加载、细节画面、ReShade游戏执行、FPS与完整Reflex≤60ms仍未验收，旧约101–113ms保持未达标。保留SR/NR/FG、用户配置、ASI与既有dirty；没有拆分生产queue。

下一代码项为 [Execute提交与录制代次闭包](F6-SUBMISSION-LIFETIME.md)：已确认公共post按当前裸list查找代次，Execute之后成功Reset但post迟到可能错认旧/新代次；各独立capture/readback也须同步处理。KernelProfile的“90次evaluation即完成”仍未修，不能先接一个不完整的fence判断后宣称安全。此问题未被证明是旧局延迟或残影根因，代码仍保持原行为，须完整实现和定向验证后另行构建。

本轮证据 `build/code-followup-20261115/`：`artifact.json`、`shader-identity.json`、`source-before-build.json`、`build.log`、`deployment.json`、`installed-{before,after}.json`、`protected-{before,after}.json`、`history-corner-regression.log`、`history-runtime.log`、`history-hardware.log`、`pacing.log`、`source-scheduling.log`、`benchmark-*.log`及`benchmark-identity.json`。两项旧稳定器负控和新轮廓/拐角负控保存在`build/common-core-tests/NrDetailHistoryWarp/`。本轮只读Sol high均由当前主会话创建并关闭，未复用旧会话或过期实例。

## 历史：BeforeNR同源颜色授权

更新：**2026-11-14T12:53Z**。当前产品保存点 **`f4e65ad58ec3d09becbc8b0935fe4d1747ab7d67`**，保留细节稳定、深度复用、SDR 单写和 `54b422f` 的实际 SDK Present 后 owning fence 观察，补齐 BeforeNR 的同源颜色授权。Release x64 exit0，67秒；DLL **32,584,704 B / SHA256 `B0B5C60B44DF9BCC8DA74A32A9EFE8371B132DCF7D7EC5CFBC1C0701BD50AE15`**，嵌入标记 `f4e65ad`，mtime UTC `2026-11-14T12:50:26.7831915Z`。12:52Z 原位部署既有 `local/F6-ASI`；原 FileId `0x000000000000000000020000001b42ff`、6 条硬链接和核对的 6 份配置/内容哈希保持，无 `.next`。本节覆盖以下旧部署身份。

- BeforeNR 原本已能取得最终颜色；缺口是滤镜授权，而非缺少私有颜色纹理。统一 `SwapchainColorSpace` 严格检查本链读取成功、长度精确且明确 G22/P709。桥的成功 SetColorSpace1 声明绑定实际 `_real` 源；BridgeScope 按本次原 buffer、child buffer、线程/epoch 与真实 copy queue/fence 核对后读取源声明。删除公共 BeforeNr 的格式推断 `sdr` 入参，不借 child 输出声明授权原图。
- Native DX11/DX12 使用独立 `filterSdrAllowed`；保留 NR/光流原有 `colorSpace` 映射与用户选项。未知/HDR 仅拒绝当前 SDR 滤镜，继续现有 NR；源和深度分别用原真实 fence 退休。Vulkan 映射及默认滤镜拒绝保持，没有新增外桥 ABI。
- 固定真实 ReShade 核心/WARP：颜色 **467264** 检查（含桥与原生 DX12 下游像素、缺失/失败/畸形/错链/HDR、实际 wrapper 方法抽取），深度 **98517**、不确定提交 **24688** 通过；颜色事务 8 路由/16 成败/4恢复、效果深度需求通过。测试局部全局配置的首次提示污染像素已修，失败日志保留且断言未放宽；未改用户配置或核心。两位只读 Sol high 已关闭，最终复核无具体阻断；shared 未全量重跑，未执行 native Acquire/实际 SDK DLL/游戏或 Vulkan GPU。
- **生产队列仍未拆分，无新增 GPU Wait 或复用/退休权限。** `F6 SDK input Present observation` 仍每5秒最多一次，明确 `queue_separated=false` / `receipt_usable_for_retirement=false`；不把数字地址转成对象。上一轮 1471 检查/90 SDK 脚本调用及5项负控见 `owning-input-fence/`，无需重复。
- 活动原神日志仍为 UTC08:06:43 / 60,804,125 B。**当前加载、细节稳定及完整 Reflex ≤60 ms 未验收，约110 ms仍不及格。** 用户选择仍为 BeforeSR，低分辨率桥输入的未知 transfer 不能借最终 backbuffer 声明放行；也没有本版 BeforeNR 游戏执行证据。下一新局核对 `f4e65ad`，不沿用先前请求中的旧候选标记；仅用户操作游戏和选项。

证据：`build/genshin-reshade-20261114/detail-feedback-20261114-140355/before-nr-transfer/`，含 `validation.json`、`review.md`、三种真实核心模式的 `result.log`、`common-targeted.log`、`build.json`、`deployment.json`、`installed-identity.json` 和 `protected-{before,after}.json`。本次授权修复不构成性能改善，60ms目标仍未完成。

### 后续：真实 SDK 独立采样（2026-11-14T13:25Z）

新增独立宿主保存点 `d043e65480b8260febc720dd328b5f42bef7c97a`，入口 `OptiScaler/framegen/dlssg/tests/input-completion-sdk/run.ps1`。**产品 DLL 仍为上方 f4e65ad，没有因工具提交重建或部署。** 真实 NVIDIA D3D12、自有 1920×1080 SDR/深度/MV/HUDless 及同帧 token/constants/Reflex/PCL，自动代理链上 24 次 Present 均 S_OK；每次紧随调用线程查询 ABI4，QI fence 与输入设备相同，但 target 全为0、实际呈现间隔计数全为1。SDK 明确记录 `DLSS-G disabled: window not focused`。结论为 **`NO_CONSUMED_INPUT_PROOF` / exit4**，不能授权队列拆分，也不能据此说 D3D 不支持完成回执。

实际 GetState 位于 `C:/ProgramData/NVIDIA/NGX/models/sl_dlss_g_override_0/versions/134672/files/190_E658700.dll`，SHA256 `3ED9538D…` 与本轮 bundled `sl.dlss_g.dll` 完全一致；路径不同不等于内容不匹配。六份安装 SDK 哈希保持；三项 SDK disable/free/shutdown 均返回0。代理释放先于 SDK shutdown、DLL卸载最后；错误 GPU drain 或 SDK 清理以独立进程 exit5 结束，不能把先前成功样本冒报成功。

宿主 `-Visible` 仅供用户手动启动/聚焦：显示自身窗口但不抢焦点或合成输入，45秒未获手动焦点即无证明退出；本轮**未执行可见模式**。原神活动日志仍停 UTC08:06:43，没有新局。已异步询问用户方便手动原场景还是独立窗口测试，不自动操作游戏或焦点。下一步需要真实活跃 FG 的非零递增回执与当前游戏画面/延迟；不要重复隐藏模式来冒充进展。证据 `build/genshin-reshade-20261114/detail-feedback-20261114-140355/real-sdk-input/` 的 `validation.json`、`result.json`、`result.log`、`runtime-{before,after}.json`、`review.md`。两位本轮只读 Sol high 已完成并关闭；一项 SDK 清理失败退出码漏报已修，未在硬件运行触发失败。

## 历史：共享 SDR 编码部署

更新：**2026-11-14T11:00Z**。当前产品保存点 **`0e599810c053801451d323b047ed91a2d1b57b2e`**，包含下述细节稳定、深度复用与 SDK 观察修复，并让同格式 SDR passthrough 的原图与代理图共享编码输出。Release x64 exit 0，72 秒；DLL **32,572,416 B / SHA256 `9504586CDD1657DE018678AE00F437DAA2BF35F2CD4F7E210074CCAD649337EA`**，嵌入标记 `0e59981`，mtime UTC `2026-11-14T10:59:01.6915523Z`。10:59Z 已原位部署既有 `local/F6-ASI`，原 FileId、6 条硬链接和核对的 6 份配置哈希保持，无 `.next`；别名包括三游戏 cache。本节覆盖下方旧部署身份。

- 只在 passthrough、目标支持 UAV、两张实际存储格式相同时共享；校准和 resolve 读取同一只读编码原图。HDR、不同格式和非 UAV copy-back 保留双输出。调用方 mode 0 与历史编码 contract 不变，仅上传副本选 mode 15；未使用的 keep 槽绑定 typed null UAV。没有减少资源预算、扩大槽、改变队列或放松退休条件。
- 793 项实际 HLSL/WARP 检查通过：UNORM8 / RGB10A2 / FP16 / FP32、舍入边界、alpha、变化源、生产 null UAV 与共享 SRV resolve；输出逐位等价。旧 encoded-domain 负控的 24 项预期失败单列，不算正向失败。颜色事务通过 8 路由、16 成功/失败和 4 个同一组纹理成功→失败→新源恢复场景；28 个历史生命周期场景、Look 控件 80 和输出 WARP 1596 检查通过。完整 shared 未重跑。DXIL / SPIR-V 与嵌入头已同步生成，Vulkan 实卡未验收；只读 Sol high 复核无具体阻断，已关闭回收。
- 同宿主完整生产 DXIL、2144×1344 FP16 平坦合成输入，单写 / 旧双写 / 单写各 80 个样本，GPU P50 **0.098816 / 0.111104 / 0.099328 ms**，本夹具收益约 **0.012 ms**；实际存储逐位一致，debug errors=0，GPU-based validation 关闭，包含转为可读的屏障。不是游戏 FPS 或整体 Reflex 改善，不能解释几十毫秒差距。
- 活动日志仍停在 UTC08:06:43 / 60,804,125 B。**当前候选的加载、细节稳定与整体 Reflex ≤60 ms 仍未验收，用户约110 ms反馈保持未达标。** 下一局先核对 `0e59981`；游戏启动、进入、操作和退出由用户手动完成。生产/呈现队列仍未拆分，后续须按 SDK 实际输入完成与真实 buffer 代次闭合依赖。

本轮证据：`build/genshin-reshade-20261114/detail-feedback-20261114-140355/shared-encode/`，包含 `pixels.log`、`runtime.log`、`transaction-recovery.log`、`output-regression.log`、`benchmark-*.log`、`benchmark-identity.json`、`build.json`、`deployment.json`、`installed-identity.json`、`protected-{before,after}.json`；shader receipt 在 `build/shaders/evidence/shared-encode-20261114/`。

后续队列拆分的具体接线已收敛到同总目录 `completion-observation/queue-separation-plan.md`：实际 buffer 独立代次、SDK 原始 Present 返回后且 teardown 前的 owning fence capture、最后 writer 与 SDK reader 的双向依赖、未决输入及 resize/detach 退休。仅设计，未激活；本轮只读 Sol high 评审已完成并关闭，现有阶段测试与部署无需因该计划重复。

## 历史：SDK 观察部署

更新：**2026-11-14T10:13Z**。产品保存点 **`8390a8735ca6880c3626fdc5c77f897ec600167d`**，保留下述细节稳定修复，增加现有 SDK 查询的输入完成字段观测，并修复异常路径的 LastError。Release x64 exit 0，62 秒；DLL **32,570,368 B / SHA256 `07B80733D1741A5F35400CB641479AE942397810918697A2819CAED7CABCE900`**，mtime UTC `2026-11-14T10:11:57.8610540Z`。10:12Z 原位部署既有 `local/F6-ASI`，原 FileId、6条硬链接和核对的6份配置哈希保持，无 `.next`；别名仍包括原神与崩铁 cache。本节覆盖下方旧部署身份。

- `F6 SDK input completion observation` 每线程最多5秒一条，记录实际查询的线程、序号/时段、调用前后ABI、原始fence地址/目标数字及当时provider身份。不新增SDK/COM/fence调用，不改变排队或等待。调用前后均为已知v3/v4结构才读新增尾字段；其它可选字段同样受调用前版本限制。异常在SDK边界保存LastError，观察后恢复并原样重抛。
- 真实生产查询函数抽取夹具 **1243检查、40次脚本化SDK调用通过**，覆盖尾部不可访问的旧ABI、版本/类型改写、失败残留、零目标、异常、递归、缓存与跨线程。两项隔离负控分别准确触发越界访问和LastError丢失；源调度1065、真实延迟适配780检查及guide wiring通过。未全量重跑shared，未执行SDK DLL或游戏。
- 查询通常在Dispatch、早于SDK Present；source frame只是查询时的上下文。**Present/buffer join、SDK是否写入字段、GPU完成仍未知，不能据此退休或跨队列复用。** 后续拆分必须按swapchain代次和实际buffer identity，闭合最后颜色writer→下一producer及SDK reader→下一producer；共享copy槽不是SDK fake index。SDK要求的present线程回执不能由CPU Present返回、copy fence或物理输出tail替代。此次未拆分队列，未产生游戏降延迟证据。
- 活动日志仍为 UTC08:06:43 / 60,804,125 B 的旧局。**细节稳定游戏验收与整体Reflex ≤60 ms仍未完成**，约110 ms的用户反馈保持未达标。仅用户操作游戏；下一局核对实际加载 `8390a87` 后再分析，不重复此前夹具/部署或拿旧局作当前候选结果。

证据：`build/genshin-reshade-20261114/detail-feedback-20261114-140355/completion-observation/`，含`wrapper.log`、两项`negative-*.log`、`source-scheduling.log`、`guide-wiring.log`、`build.json`、`deployment-console.json`、`installed-identity.json`及前后配置指纹。当前主会话新建的只读Sol high ABI/观察审计已完成并关闭，没有复用旧智能体。

更新：**2026-11-14 17:21（UTC+08）**。当前产品源码保存点 **`c5901203eff7f466964029c607536f0f1f5118b5`**，在下述细节稳定修复上复用已经验证的当前深度，避免短稳定器第二次读取同一深度纹理。Release x64 exit 0，50 秒；DLL **32,566,784 B / SHA256 `B780EB543B4EE2B43A1497B76D3B215A62025DEF8808D3509CCC5146609A36EC`**，嵌入标记 `c590120`，mtime UTC `2026-11-14T09:19:29.6803385Z`。17:21 已原位部署至既有 `local/F6-ASI`，原 FileId、全部 6 条硬链接与核对的配置哈希保持，无 `.next`。这些别名包括原神和崩铁 cache；未创建包、切换选择或改动用户选项。此处部署身份覆盖下述 16:58 条目的身份。

- 候选与保存的前版 HLSL 在 927 次真实 WARP dispatch 的 u0…u4 **8,464,384 个原始 GPU 存储字节完全一致**，覆盖现有 FP16 / FP32、跨帧、无效输入、深度和 inspector 场景；3861 检查零失败。只改 u4 的独立负控于 dispatch 1 被准确检出。28 个生命周期和 3 个实卡 / 嵌入生产 DXIL / FP16 用例重跑通过；CSO / 嵌入头字节一致，重新生成的 Vulkan 字节码不变。只读 Sol high 复核无源码阻断，已关闭回收；未全量重跑 shared，也未做 Vulkan 实卡验收。
- 同宿主 / 同资源 / 平坦合成输入，候选 / 旧 / 候选各 80 个 GPU 时间样本的 P50 为 **2.741760 / 2.777600 / 2.741248 ms**，本次减少约 **0.036 ms**；debug errors=0，GPU-based validation 关闭。仅为细节阶段，不是游戏 FPS 或整体 Reflex 改善；仍包含正常历史到期分支。
- 模型链只读审计未发现重复模型调用：旧 PID225400 日志为单有效层，10,800 dispatch / 10,800 modelCalls / 0 failures。SDR passthrough 存在两张同格式全图的重复 encode 写入，可考虑统一物理输出；尚未实施，整个 encode 阶段 P50 仅约 0.209 ms，不能把它当几十毫秒差距的解释。
- **整体 Reflex ≤60 ms 与细节游戏画面仍待验收。** 原神活动日志仍是 UTC08:06:43 的旧局，不能拿旧 PID225400 或旧两段 101.489 / 113.347 ms 当本候选结果。继续沿 source pacing 和实际 GPU 工作定位，不改 SR / NR / FG 参数，不控制游戏。

本轮证据：`build/genshin-reshade-20261114/detail-feedback-20261114-140355/depth-reuse/`，含 `validation.json`、`bitwise-warp.log`、`comparator-negative/result.log`、`runtime.log`、`benchmark/identity.json`、`build.json`、`deployment.json`、`installed-identity.json` 和前后配置指纹。下方细节稳定修复、旧局定位、ReShade 与桥的未闭环项仍保留。

`Get-F6RunEvidence.ps1 -Latency` 现可统计有效 GPU active、完整 Reflex 的默认 60 ms 阈值，并按线程 / swapchain 分组解析新 source pacing 的成对 QPC；等待子项不与包含它们的收尾区间重复相加。22 项合成解析回归通过，覆盖不同线程 / 链、同设备重复报告与异设备保留；独立只读复核无阻断。旧 PID225400 的完整保存日志复核为 1299 份唯一报告，83 份 ≤60 ms、1216 份超标；全日志混有不同场景，不能取代前台窗口或候选验收。旧32条 pacing 缺新字段，全部保持不可解析而非填零。该工具和文档更新不改变已部署 DLL；使用方法见 `F6-GUIDE-DIAGNOSTICS.md`。

当前源码的队列复核确认 SR 和 DLSSG presenting 共用 WithDx12 queue，且 DLSSG 选择 `eBlockPresentingClientQueue`；这是下一项待证的串行瓶颈，尚未拆分，不能把旧 allocator 27.970 ms 等待直接认作可回收成本。shared writer 的返回 Signal / DX11 Wait 已在本帧 NR / FG 前提交，必须保留；完整拆分还需闭合生产→reader、独立 writer 返回 fence、SDK backbuffer / UntilPresent 与各实际队列退休。主会话核对了源码及随树 SDK，不以历史建议代替证据。四位本轮只读审计智能体均已完成并关闭，结论汇总于 `depth-reuse/read-only-reviews.md`。

更新：**2026-11-14 16:58（UTC+08）**。当前优先级是细节稳定；整体 Reflex **60 ms 为及格线**。下面的 15:26 及更早条目均为历史，不能覆盖本节。

## 当前：稳定修复已部署，游戏画面和整体延迟待验收

唯一产品树 `D:/CODE/DLSS5_NEXT-workers/f6-rewrite`，分支 `codex/f6-rewrite`。源码保存点 **`7c2f11ed7503b8aaf117729541c32fc3a36e45a8`**。Release x64 exit 0，50 秒；嵌入构建标记 `7c2f11e`，DLL **32,567,808 B，SHA256 `3B9EDFBE5D222BB4FC18BD79C85EF8308E573C9C542EAA11D3676FF772EC8F20`**，mtime UTC `2026-11-14T08:56:45.0743464Z`。16:56 已通过 `Deploy-F6.ps1 -BuildId local/F6-ASI` 原位覆盖；原 FileId `0x000000000000000000020000001b42ff` 和全部 6 条硬链接保持，别名逐一同 SHA，核对的 INI / profile / Rocket 配置 / ReShade core 哈希未变。没有切换启动器选项或创建新包。

- **本次稳定修复：** 长细节历史的 RGB 保存可能较老的出生颜色，短稳定器此前误用它判断相邻帧外观。现在用独立 `stabilityContext[2]` 保存紧邻源帧的原始 RGB / 有效位，现有出生颜色和当前高精度深度语义不变。同一 dispatch 写出，跟随既有 source identity、真实 queue/fence 和成功 Reset 退休，预算计入新增纹理；没有扩大录制槽或放松深度 / 运动准入。DX12 表为 8 SRV / 5 UAV；生产 DXIL / 嵌入头逐字节一致，重新生成的 Vulkan 字节码与此前相同。实际 Vulkan GPU 未验收。
- **可复现的像素结果：** 先播种一次强细节、随后弱输出并缓慢改变光照，避免测试不断更新出生颜色。生产 HLSL/WARP 3861 检查通过；恢复滚动出生颜色和恢复短稳定读取老出生颜色，两项独立负控均准确失败。28 个生命周期用例加 3 个实卡生产 DXIL / FP16 用例共 2678 检查通过；新外观场景连续 48 个源帧通过，恢复旧读取在第 8 帧失稳。另过 NR 公共颜色 / 输出 / Look、Reflex 和 FG pacing 定向回归；没有全量重跑 shared。以上不执行完整游戏 NR 模型，不等于游戏画面验收。
- **阶段成本：** 修正计时夹具的 CPU non-visible UAV clear 描述符和异常持有后，当前 / 旧 / 当前在同宿主、2144×1344 工作图、1536×960 guides、平坦合成输入下各测 80 个样本。GPU 时间 P50 为 **2.780160 / 2.698240 / 2.779648 ms**，当前增加约 **0.082 ms**；三局 D3D12 debug layer errors=0，GPU-based validation 关闭，exe / CSO SHA 前后绑定。包含正常历史到期分支；不是持续完整分支的独占成本，也不是游戏帧数。早期 `stability-benchmark-*.log` 的 clear 描述符用法错误，已作废，不作性能结论。
- **整体 60 ms 尚未通过：** 已成功运行的 PID225400 加载的是上一版 `b0eb017` / 磁盘 A9DDE228，不是本候选。两段前台显示采样中，总 Reflex P50 **101.489 / 113.347 ms**，线性插值 P95 **132.8955 / 141.1946 ms**；GPU 活跃时间 P50 **65.043 / 66.662 ms**。总值按同份有效报告最晚结束减最早开始，不重复相加模拟 / 队列 / GPU；不能拿排队子项替代总值，也不能称完整输入到显示延迟。没有有效新旧游戏 A/B；旧版对照失焦，11.09 Hz 无效。
- **下一局定位：** `F6 source pacing` 已改为每线程每 5 秒采样，持续记录真实 SDK Present、PresentEnd 后收尾、解锁、实际 leased Sleep / limiter 的成对 QPC、原 token 和返回值；消除原来 32 条后停止的诊断盲区。不改变等待、准入或用户选项，不声称已降延迟。`present_tail_ms` 是 SDK 返回后的包含性尾段，不能再与其中子项相加。native phase 也区分 legacy history 与独立 feedback，不再拿旧 decision 的 false 误报反馈未工作。

**操作边界以用户本次提供的最新 AGENTS.md 为准：游戏启动、进入场景、操作、调整和退出由用户手动完成，AI 构建、原位部署、读取日志和分析。** 本次续接没有操作游戏。下一局先验收细节跳变 / 残影，再以相同场景核对整体 Reflex ≤60 ms 和显示采样；持续性能目标仍未完成。

证据目录：`build/genshin-reshade-20261114/detail-feedback-20261114-140355/`。当前构建 / 部署分别见 `stability-source-bound-build.json`、`stability-deployment.json`、`stability-installed-identity.json`、`stability-protected-{before,after}.json`；测试见 `stability-validation.json`、`stability-context-warp-final.log`、`stability-final-runtime-and-hardware.log`、`stability-final-hardware-negative.log`；成本与延迟见 `stability-final-benchmark/identity.json` 和 `stability-latency-observations.json`，分析脚本同目录。`native-current-final.log` 与 PID / creation time 绑定；`before-ab` 是其前缀，不能重复统计成独立样本。

ReShade 仍受未知颜色域拒绝，尚无实际前置滤镜执行；当前用户设置仍是 BeforeSR。上一版自然 runtime 的缓存已正常命中，不能据此宣称 BeforeNR 滤镜成功。桥在 14:57 已推送的历史回执保留于下节，本候选没有部署新桥。保留无关 `pelican_bicycle.html` 和既有 `Invoke-ExactGameEntry.ps1` 未提交改动，不 reset / clean。

## 历史：15:26 的缓存修复候选与当时操作条件

更新：2026-11-14 15:26（UTC+08）。当前产品源码为 `b0eb017f1781e73b10f70a39b25d2f6db5ed9098`，包含 `bd79e40` 的 NR 反馈录制恢复与本次 ReShade 缓存事件修复，并保留此前 D3D11On12 / resize / BeforeNR 接线。Release x64 exit 0，1 分 40 秒；DLL **32,558,592 B，SHA256 `A9DDE228CCB4A1F2C144521CE2D2A4B125F462DC0AF094C5E1230BC98B688B70`**，mtime UTC `2026-11-14T07:26:00.5577369Z`。15:26:47 已原位部署到既有 `local/F6-ASI`，`DEPLOYED_IN_PLACE`；原 FileId `0x000000000000000000020000001b42ff`、6 条硬链接及核对的 INI / profile / Rocket 配置 / ReShade core 哈希保持。**新候选加载、游戏画面及性能仍未验收。**

唯一产品树：`D:/CODE/DLSS5_NEXT-workers/f6-rewrite`，分支 `codex/f6-rewrite`。文档提交不改变 DLL 源码身份。2026-11-14 本会话用户重新明确授权 CLI 启停、管理员进入世界，并要求尝试电脑技能点击 Rocket；该授权覆盖下文历史手测限制，但不授权改启动器选择、INI、preset、profiles、数据库或 ASI。用户已确认没有 Rocket CLI；Hub `launch_game` 在 Rocket 模式只准备配置，直接启动游戏 exe 的试验没有加载注入链，不能用于基准。电脑技能和独立控制入口经重置后均在连接前报 `failed to write kernel assets: 系统找不到指定的路径。(os error 3)`，未获得 Rocket 窗口，当前无法自主发起有效新局。不重复裸启动，不把工具失败写成游戏失败。

## 最新：NR 反馈恢复、ReShade 缓存与桥推送（2026-11-14）

- `bd79e40`：已完成 retained generation / source gap 后允许重新录制反馈，保留真实 queue/fence、Reset 关闭与独立历史邻接准入，不扩池、不复用不相邻帧；新增反馈录制 / busy / recovery 计数。28 个隔离运行时用例、policy 135、生产 shader WARP 3763、continuity 104 检查通过；两个真实 NVIDIA / 生产 DXIL / FP16 像素用例各 328 检查通过。修正的是宿主三 list teardown 的 Drain / Reset / Collect 顺序，未放松生产退休条件。这些不执行完整游戏 NR。
- `b0eb017`：删除 `SelectionEvent` 中悬空 Destroy 条件，所有 Init / Reload / Preset / Order / Destroy 均发布代次，包括 owned 重入。保留 `reloadObserved`、revision / generation 及资源拒绝条件。真实固定 ReShade 核心回归覆盖两个顺序敏感 technique、非空 uniform 实时同步、owned 缓存、真实重排、否决 / 改写后的安全拒绝和恢复、二次 reload 与 destroy；713,775 像素 / 状态检查通过，4 次必要 graph build / 2 次私有快照后稳态无重复重建或快照 I/O。隔离副本重新加入 `!ownedOperation` 后准确触发负控失败；旧悬空条件也在真实 Init 断言被检出。BeforeSR 颜色 / 去重 270,398、BeforeNR 颜色 / 去重 147,586 检查通过，均不是游戏性能结论。
- 外部桥同步已完成：隔离树 `D:/CODE/DLSS5_NEXT-workers/fsr-bridge-sync-20261114`，基于当次 fetch 的上游 `2db978753eb82ae8e4f90b8a0a13023db832b721` 合并当前四项有效补丁，NGX ON / OFF 各 18/18 通过；已普通快进推到 `thx114/genshin_fsr_brigde` 的 `main`，提交 `a03e99dc182430a605791f76487bc94acb5e21a8`，14:57:54 核对远端一致。未 force push、发布、部署新桥或动旧 fork 的 49 个未提交文件；本轮 F6 未推送。15:25 再次联网核对遇网络连接中止，不将 14:57 的快照称为持续实时最新。
- 最新可用固定局仍是 `20261114-140355_YuanShen_230344`，实际加载 `8ca0623`，不是新候选。127 个同录制 GPU 样本：NR 总 P50 / P95 30.2756 / 35.6465 ms，模型 28.3832 / 33.408 ms；旧反馈多数被拒绝，history P50=0 不能作为正常低成本基线。582 个去重 Reflex 报告的 GPU 开始前排队 P50 / P95 20.9185 / 43.249 ms，不是受控 A/B，不能据此认定桥回退。
- 该旧局 `Stage=1`，即 BeforeSR；自然 reload 确实到达，但坏事件发布使 `graph_builds=8046` 且缓存始终未命中。实际滤镜还被 `color-transfer-unknown-or-hdr` 拒绝，没有执行像素。源码 / 日志指向全局输出颜色域缺失；`IsHDR=false` 或 8-bit 存储格式不能单独证明低分辨率桥输入的 transfer。BeforeNR 已接线，但私有颜色信息读取仍有格式默认值授权的待修缺口；保持 unknown / HDR 拒绝，不能靠删条件宣称滤镜可用。用户反馈 GIMI 似乎正常，尚未独立确认新候选。

本轮证据总目录：`build/genshin-reshade-20261114/detail-feedback-20261114-140355/`。NR 见 `source-bound-validation.json`、`recovery-teardown-final.log`、`hardware-pixels-teardown-final.log`；当前部署见 `selection-cache-build-identity.json`、`selection-cache-source-bound-deployment.json`、`selection-cache-installed-{before,after}.json`、`selection-cache-protected-{before,after}.json`；定向正负控见 `selection-cache-validation.json` 及其固定日志。完整旧局快照 `OptiScaler-snapshot.log` SHA256 `2DE83794F78BEF027A367A496F58AB6AA49BE42F7CA4F1F230C5603704829510`，28,241,340 B / 289,227 行。桥推送回执为桥树忽略目录 `local-only/push-receipt.json`。

接续优先级：先补清楚颜色事实来源与读取失败语义；只在有效注入新局实际出现后绑定 PID / creation time / 加载身份和当前日志采样。桥普通 draw 的静态审计未发现新增锁、堆分配或原子 RMW，但存在重复 TLS scope；没有路由计时或游戏 A/B 前不做收益断言，也不凭静态计数贸然优化。

## 历史：白屏后退出与 D3D11On12 内部工厂（2026-11-14，13:49）

新局 `20261114-130257_YuanShen_240456`：13:02:54 加载 F6 `d0ca697`，ReShade `6.8.0.2155` 真实加载，桥路径由转储确认是 `temp3/Dx11FsrBridge (2).dll`；本局三个 Rocket 插件均开启，不能沿用此前 ReShade 关闭局的状态。13:03:37.823912 触发异常，13:04:05 收尾记录退出码 `-2147483645`。本局没有 NGX Evaluate、BeforeSR / BeforeNR 或实际 Present 入口，不以初始化的 NGX cache fallback 或 NR 架构警告替代退出根因。

实际转储 unwind 为 `D3D11On12 → 内部 factory EnumAdapterByLuid → ReShade 适配器构造 → 内部 adapter SetPrivateData → dxgi.dll+0x95512`，末端是实际 `int3`。ReShade 在没有 D3D12 proxy 时直接转发 On12，内部 `CreateDXGIFactory2(flags=0x80000000)` 因而进入普通代理链。独立宿主先证明原生 WARP On12 / GPU 读回成功，再加载当前原样 ReShade，复现相同地址和异常；只在系统层补返回边界仍会复现。

F6 现在用可嵌套线程 scope 与本局观察到的内部 flag 共同区分内部 factory。系统 factory2 与 ReShade 自身 factory2 export 的返回分别处理，复用按真实 callable 保存 original 的 MethodHooks，覆盖两种 hook 顺序。按已知 native-object QI 契约逐层持有引用，最终重新 QI 原请求 IID 并转移一个调用者引用；失败清空输出，内部工厂不执行普通包装 / spoof / Luma 策略。On12 使用独立但继承原 Returned 观察的路由 Domain，避免普通 D3D11 创建内嵌套 On12 时漏执行 scope。没有改变公共工厂、队列 / fence 或资源退休契约。

真实宿主另检出了既有 owner 校验对加载后 NT ImageBase 的误拒绝：现在只接受磁盘 preferred base 或精确映射模块地址，其他头字段 / export / 代码仍逐字节验证；错误 ImageBase 负控被拒绝。没有修改 ReShade 核心实现或安装文件。

| 项目 | 本轮证据与边界 |
|---|---|
| 固定核心 / 真实 WARP | `on12-factory-final/results.json`：两项负控均按预期 `0x80000003`；两种加载顺序各 104 检查通过，含重复 On12、GPU buffer 读回、普通代理保留、并发 scope 与 owner 错误 ImageBase 拒绝 |
| CPU / Detours | `boundary-cpu-final.log`：3,026 项 COM 所有权 / 偏移 IID / 失败 / 环 / 线程 / 嵌套创建；MethodHooks 与 HookOwnership 回归通过 |
| 公共设备身份 | `device-identity.log`：814 检查 / 46 场景与 59 项快照 / 接线检查通过；native-object GUID 抽取未改语义 |
| Release x64 | `f6-build.log`，exit 0，1 分 42 秒；保留后端参与编译，既有 C4744 / LNK4098 警告仍在，未做 Vulkan GPU 验收 |
| DLL | 32,555,008 B，SHA256 `BF6B85E99A976F54236116B7730E75EC72F64AE8C1DAA31FDBBD78B69F278755`；mtime UTC `2026-11-14T05:48:45.3595959Z`，含 `8ca0623` |
| 原位部署 | `DEPLOYED_IN_PLACE`；`local/F6-ASI` 与原神 runtime alias 同 SHA，原 FileId `0x000000000000000000020000001b42ff` 和 6 硬链接保持，无 `.next`；核对的用户 INI / Rocket / 桥 / ReShade core 哈希未变 |
| 游戏验收 | `PENDING_USER_TEST`；本轮没有启动 / 操作游戏，没有新候选的实际加载或视觉成功证据；旧局 loaded-memory 完整 SHA 未测 |

新局全部固定证据在 `build/genshin-reshade-20261114/white-screen-exit-20261114-130257/`：原 session / dump、`provenance.json`、`dump-unwind.json`、`run-evidence.json`、`validation.json`、`build-identity.json` 和部署前后回执。真实核心宿主为 `OptiScaler/hooks/tests/on12-factory/`；这些检查不执行 NVIDIA SR / NR / FG，也不能替代游戏画面和性能。全量 CommonCore 的历史结果仍属于下面对应源码，本轮完成的是表内定向回归。

## 原神 BeforeNR 接线与部署（2026-11-14，12:53 历史）

目标顺序已接入 `SR → 游戏最终合成 → ReShade BeforeNR → NR → FG`。先确认本次 source / metadata / slot，再领取单次 source；冻结原 capture serial / epoch 后，在真实 present queue 等待捕获 fence，并以 BridgeScope 原始队列身份进入 `slot.nrFilter.BeforeNr`。该事务先于 NR 私有 allocator / list Reset；公共路径与原神共用 `FilterDepthCapture`，继续使用真实深度 snapshot / reader fence 退休。原神 BeforeNR 不再绕过公共入口。

阶段归属扩展到 BeforeNR：已登记的源链和物理链在自然 Present / worker 仍抑制滤镜，预热或缺必需深度时不挪到末尾补画。`FailedUncertain` 在外层 wrapper 直接阻止后续 FG join / 子链 Present，不能仅靠缺 final-colour tag 或 slot quarantine 允许消费。

| 项目 | 当前证据 |
|---|---|
| 固定核心 BeforeNR 颜色 / 去重 | `before-nr-color.log`，147,594 检查；真实公共 PresentTransaction、当前 DX12 buffer 和下游 GPU copy 像素，含源 / 物理 runtime、worker、resize、关闭后的恢复 |
| BeforeNR 深度 | `before-nr-depth-final.log`，98,512 检查；生产 NrConsumerDepth snapshot、非对称方向与 A/B 交替，真实 capture / filter / consumer fence |
| BeforeNR LP → MXAO | `before-nr-launchpad.log`，129,632 检查；首批不写回、后续改色、法线随当前深度变化、缺深度 / 错帧不写回 |
| 不确定提交 | `before-nr-uncertain.log`，24,679 检查；真实 filter Execute 后注入 Signal 失败，停止消费者，关闭阶段仍不能解除颜色隔离 |
| BeforeSR 回归 | `before-sr-color-after-nr.log`，270,396 检查，真实核心颜色及源 / 物理 / worker 去重仍通过 |
| 生产接线检查 | Direct DLSS scene 37 项、FG guide wiring、interop policy wiring 26 项通过；包括实际 active claim、BeforeNR / Reset 顺序与外层失败阻断，源码检查不等于游戏执行 |
| 完整 CommonCore | `white-screen-common-tests.log` / `white-screen-common-result.json`，exit 0；基于 `ec1fead` 启动，BeforeNR 后续改动由上列专项与新 Release 构建覆盖，没有宣称该套件全程对应同一最终源码 |
| Release x64 | `before-nr-f6-build.log`，MSBuild exit 0，1 分 34 秒；32,541,184 B；mtime UTC `2026-11-14T04:51:17.8794446Z` |
| DLL / 原位部署 | SHA256 `8970947E37DC465DAB4F61B13A41E387306E40B45D1C9AF5B893F2E7C26E1D7C`；12:53 `DEPLOYED_IN_PLACE`，目标 `local/F6-ASI`；FileId / 6 硬链接保持，原神 alias 同 SHA，无 `.next` |

回执位于 `build/genshin-reshade-20261114/`：`before-nr-build-identity.json`、`before-nr-deployment.json`、`before-nr-installed-before.json`、`before-nr-installed-after.json`。核对的原神 INI、Rocket 配置、桥 DLL 和 ReShade core 哈希未变。磁盘 `[HoYoShade] Stage=1` 仍为 BeforeSR；需要测试 BeforeNR 时由用户自己选择阶段并启用 ReShade，AI 未替用户修改。阶段当前保留 8-bit SDR 契约，所有 Vulkan 后端完整参与 Release 编译，未做 Vulkan GPU 验收。

这些真实核心 / WARP 测试执行公共滤镜事务和模拟的 transport seam；没有直接执行 NVIDIA NR 模型或整个游戏 `GenshinPresentation::Apply`。新专用入口由实际 Release 编译及生产接线检查覆盖，游戏正确性仍待用户。首次深度 probe 的缺深度断言失败是测试把可选深度效果当成必需深度；已按实际契约修正后重跑，LP/MXAO 的必需深度拒绝仍由原样效果测试覆盖。

## 原神桥 + F6 白屏诊断与首轮修复（2026-11-14）

- 本局为 `20261114-113109_YuanShen_227276`，`t0=11:31:08.214+08:00`，F6 日志加载版本 `44380f8`。Rocket 开关为桥 / F6 开、ReShade 关；本局没有 ReShade 自然日志，外层 BeforeSR 明确记录 `core-not-loaded`。11:30 的 ReShade 日志属于前一局，不能混用。
- 11:31:37：游戏源链 count=1、sRGB format=29、flags=2；DX12 显示链创建时转换为 count=2 / UNORM，并在 DLSSG provider 中加入 `ALLOW_TEARING`。旧 resize 只转换 count / format，却把源 flags=2 传回 presenter，试图删除创建时固定的 tearing 位。真实 WARP / DXGI 负控以创建 `0x802`、resize `0x2` 复现相同 `0x80070057`。
- 失败状态让 `Dx11wDx12SC::Present` 在颜色 copy、NR 和最终 Present 之前返回。与此同时，本局 NGX Evaluate 仍有 5,884 条入口日志，桥持续 `DISPATCH_OK`；这些不能证明输出像素或显示成功。11:34:04 另出现 DX12 `0x887A0006` fence fault，不能倒推为白屏最早原因。session 最终记录退出码 0。
- 修复统一从该 presenter 的一次真实 `GetDesc` 适配 resize：保留 tearing / waitable / foreground 创建位，继续排除 DX12 不支持的 GDI 位，保留现有 XeFG 全 flags quirk；源 DX11 参数不改。健康且等价的 presenter 可跳过无用 resize，失败状态仍要求实际成功 resize；零宽高交给真实窗口尺寸解析，不当作旧缓冲区尺寸跳过。

| 项目 | 当前证据 |
|---|---|
| 显示链专项 | 259 项 CPU policy、55 项真实 DXGI / WARP 检查；旧 flags 负控 `0x80070057`，修正后真实 resize 成功；26 项生产 wiring 检查 |
| Release x64 | `white-screen-f6-build.log`，MSBuild exit 0，1 分 43 秒；保留后端正常参与构建，未进行 Vulkan GPU 验收 |
| DLL | 32,541,184 B；SHA256 `D6BABF08EAA3917BAB79BB2C28B40A663193DEE1A2AB5CB3B2496E9D37324A0A`；mtime UTC `2026-11-14T04:02:02.9011353Z`；含 `ec1fead` 构建标识 |
| 原位部署 | `DEPLOYED_IN_PLACE`，目标 `local/F6-ASI`；FileId `0x000000000000000000020000001b42ff`、6 个硬链接及当前原神 runtime alias 保持；本轮未产生 `.next` |
| 配置与依赖 | 核对的原神 INI、Rocket 配置、桥 DLL `4BC59AD0…`、ReShade core 哈希未变；不切换启动器选中构建 |
| 完整 CommonCore | `white-screen-common-tests.log`，exit 0；BeforeNR 后续源码的专项覆盖见上一节 |
| 实际验收 | 仅旧局日志绑定 PID / 加载版本；新 DLL 尚无用户新局加载、画面或性能结论，加载内存 SHA 未采集 |

证据位于 `build/genshin-reshade-20261114/`：`white-screen-20261114-113109/` 内为固定 session / bridge / F6 / Rocket 快照与解析回执；另有 `white-screen-build-identity.json`、`white-screen-deployment.json`、`white-screen-installed-before.json`、`white-screen-installed-after.json`。没有覆盖桥源码、桥 DLL、ReShade core 或用户配置。

原神 NR 前滤镜的实现、实际队列 / 当前源 / 深度 reader 生命周期与验证范围见 [兼容性文档](F6-RESHADE-COMPATIBILITY.md#原神-nr-前滤镜实现与验证边界)。本节 `ec1fead` 的白屏候选已被包含该修复及 BeforeNR 的 `d0ca697` 产物原位更新，当前部署身份以上一节为准。

## 本轮实现

以下为此前 `44380f8` 的 BeforeSR / GIMI 阶段记录，当前 DLL 身份以顶部 BeforeNR 部署一节为准。

- `Enabled=auto, Stage=BeforeSR` 正确启用，显式 `false` 优先。外部原神桥继续直连普通 NGX；没有恢复内部原神 FSR 捕获链。
- BeforeSR 接入同源帧 / 代次的颜色与深度，保留真实 producer / reader queue-fence 交接。私有深度 copy / SRV 按尺寸和格式复用，源 A/B 轮换不重建绑定。自然 Present 在登记的源链和物理输出链持续去重，覆盖 worker，不永久修改用户 effects。
- 修复私有 runtime 首次 preset reload 前写深度宏导致 `MXAO_USE_LAUNCHPAD_NORMALS=1` 丢失的问题；等待真实 reload、核对有效定义，避免反射 graph 计数触发重复编译。LAUNCHPAD → MXAO 首批在私有 scratch 预热 IPC，保留实际 completion fence，随后才允许写回 SR 输入。缺深度 / 错帧不写回。
- 内置 GIMI 独立开发提交 `a76896977d3e28a4e58bd71f45dcd261d5bebc8b` 已集成为 `06b0724`。主树补齐 native device / context / swapchain 源代次、晚 HWND 登记、选源与确认共用 owner 锁、可撤销 token，以及嵌套 proxy → native 的 shader / factory 观察。辅助链只退休，不能冒充游戏源；interop global PRE / POST 仍未支持。
- Loader 保留 Win32 / native 原参数、实际初始化状态、last-error / NTSTATUS；仅成功 Hook 才记 applied，目标模块 pin，失败由单个延时 worker 重试。修复 FSR3 重复安装和 OTA 角色漏观察；新增 queue-create / interop / hidden DX11 创建边界日志，为 Rocket 新局定位提供证据。
- 保留 SR / NR / FG、普通 FSR、DX11 / DX12 / DX11-w-DX12 / Vulkan / Vulkan-w-DX12，以及真实 queue / fence、Reset、资源退休和 quarantine。

LAUNCHPAD 为本机 MXAO 提供基础 / 平滑法线，需要当前深度。它也能按请求估计图像光流；F6 当前没有读取其 flow，也没有向 ReShade 发布游戏 motion semantic。API20 可反射该纹理，但图像光流不能直接当成 SR / FG 的游戏几何运动矢量。完整范围与路径限制见 [兼容性评估](F6-RESHADE-COMPATIBILITY.md)。

## 最终构建与部署

本轮证据：`build/genshin-reshade-20261114/`。

| 项目 | 已确认结果 |
|---|---|
| Release x64 | `f6-build-release-final.log`，MSBuild exit 0，3 分 35 秒；已有 C4744 / LNK4098 / u8path 警告仍在 |
| 产物 | `build/out/OptiScaler.dll`，32,540,672 B |
| SHA256 | `082361809BA0256E1AD898CFE280AC21610F9601E59AB680B11191E8380A5F49` |
| mtime UTC | `2026-11-13T23:57:44.4550690Z` |
| `local/F6-StarRail-GapPacing` | `DEPLOYED_IN_PLACE`，FileId `0x000000000000000000070000001df2d3`，2 硬链接保留 |
| `local/F6-ASI` | `DEPLOYED_IN_PLACE`，FileId `0x000000000000000000020000001b42ff`，6 硬链接保留 |

两个既有目标已原位覆盖，实际安装哈希均与候选一致；本轮没有产生 `.next` 待替换。部署只判断目标实际文件可写状态，没有查询游戏进程。前后 FileId、完整硬链接集合、核对的用户 INI 和 ReShade 核心哈希均未变。回执：`f6-build-identity-final.json`、`f6-installed-before-final.json`、`f6-deployment-final.json`、`f6-installed-after-final.json`。

这是磁盘部署证据。需用户手动重开游戏后，用新 PID / 时间 / 加载身份和本局日志验证实际运行。

## 最终验证

| 范围 | 日志与结果 |
|---|---|
| 完整 CommonCore | `common-final3.log`，exit 0；CPU / WARP 主套件及最后的 FG / Reflex / interop / 设置共享回归通过 |
| 真实固定 ReShade 核心颜色 BeforeSR | `real-core-color-final.log`，270,405 检查；含自然链与 worker 去重 / 恢复 |
| 同帧深度与 reader 退休 | `real-core-depth-final.log`，221,337 检查；双源轮换、方向、错帧拒绝与 reader completion |
| 原样 LAUNCHPAD + MXAO | `real-core-launchpad7.log`，75,588 检查；首批不写回、MXAO 改色、真实法线随深度变化、缺深度 / 错帧拒绝 |
| GIMI 公共入口 | `gimi-present-final2.log`，真实双 WARP 设备 / 三条 chain、晚 HWND、源确认锁交错和嵌套 VS / PS；`gimi-routing-final2.log`，93 内容检查、100,000 次并发发布 |
| 真实 Windows loader | `loader-final5.log`，20 个参数 / 嵌套场景、生产 observer、自动失败重试与 OTA |
| MethodHooks | `method-hooks-final.log`，实际 original、native / proxy、嵌套 factory 返回观察、rollback / reinstall；本专项显式跳过 shared，完整 shared 由 CommonCore 覆盖 |
| NGX 生命周期 | `ngx-final.log`，15 router suites、7 release suites，通过 |
| UI / Menu input | `ui-final.log`：6,019 检查；`menu-final2.log`：51,959 检查、8 个执行负控被检出 |
| 工程闭包 | 784 个编译 / 头文件条目，无缺失或重复；最终 Release 编译覆盖全部保留后端，未执行 Vulkan GPU 验收 |

完整 CommonCore 开始后补充的 GIMI token 与嵌套 factory 修改，另由表中最终 GIMI / MethodHooks 专项覆盖；没有将开始时间不同的套件伪称为同一瞬时源码的全量重跑。日志中预期失败的 mutation / negative control 用于检出不安全改动，不是未处理的测试失败。早期 `menu-final.log` 的 vcvars 超时已由 `menu-final2.log` 实际重跑通过覆盖。

以上固定核心、Windows / WARP、CPU fixture 与源码检查各自说明覆盖范围，不能证明实际 NGX SDK / 游戏显示、Rocket 稳定性或 FPS / 延迟改善。

## FSR Bridge PR15 与上游

最终 GitHub API 复核时间为 `2026-11-14T00:09:01.7895314Z`，回执 `upstream-final-recheck.json`：main `c37d3a54ee736595bd9d461e11ab475dd137a00e`；PR15 head `97d2b06af415a6e8b4d4660b3dd6b5c1ae23db95`，仍 open / 未合并。PR head 缺 main 分叉后 10 个提交。

没有整包合入 PR15：其清除低分辨率 MV 标志但继续提交低分辨率纹理，违反 F6 FG 输入契约，新增字段默认值 / 测试也未闭合；预测合并候选的真实 NgxParamMap 测试为 3,657 检查、18 失败。安装器改配置、复制 ReShade、自签和信任根行为不在集成范围。

实际采用 main 加独立 `Ffx12SingleInstance` 接管配置控制，隔离源码保存点 `3ec47e3de096fd7f64872f819d108a0535938884`，归档 `bridge-source-3ec47e3.zip`。Release x64、NGX ON、release runtime ON、diagnostics OFF；4/4 CTest 及 NgxParamMap 的全部 3,657 检查通过。

早期部署的 `B5966CFF…` 桥已被下述提供者转发修正版覆盖；`bridge-deployment.json`、`bridge-installed-after.json` 只保留该次历史部署。

### 续接：提供者与 COM 转发修复

用户补充“只注入 FSR 也会崩溃”。实际旧桥 DLL 的独立宿主复现了两个同名 `d3d11.dll` 共用 original：第二提供者的 GPA / IAT 调用进入第一提供者。成功返回设备后，COM 方法也存在同类错配；同址 Factory2 / Factory 的重复安装还可能保存自身 hook。

运行时修复保存点 `f53873a7943b502e7739f5361c8b8f65c714b602` 按实际 callable 统一创建入口与 COM original，逐线程恢复嵌套调用；用标准 QI 定位实际 context，保留代理的绘制前后处理，内部 bypass 不再全局切换 vptr。接口表按实际 SDK 能力保留完整长度，并纠正 SwapChain4 的 HDR 方法槽 40，保留槽 39 的 `ResizeBuffers1`。最终完整源码为 `586f7f0fd77be27f9ed9884537fff3180b88bbb9`，只追加本局 `ResizeTarget` 回归与 fixture 的 UTF-8 构建设置，生产源码与前一提交一致。未改 Rocket / ReShade 核心或用户配置。

最终 `bridge-routing-final-verified.log` 为 Release x64 / NGX ON / release runtime ON / diagnostics OFF 的构建与 15/15 CTest 通过证据；包含真实 DLL 多提供者、嵌套成功路径、页边界接口表、SwapChain3 / 4、不同布局交换链的 `ResizeTarget` 正反创建顺序和 WARP 字节读回。旧桥负控 `bridge-route-negative-old.log` 检出 5 项错误；SwapChain4 修正前的 `bridge-routing-hdr-negative.log` 检出两个提供者的槽位错配；`bridge-resize-routing-negative-old.log` 与 `bridge-resize-routing-reversed-negative-old.log` 各检出 2 次错误转发。`DllMain` 归属 `Dx11FsrBridge.cpp.obj`，产物含新增提供者绑定日志。首次新增 ResizeTarget fixture 因 provider 未开 `/utf-8` 失败的日志保留，使用既有统一测试配置后实跑通过，不归因于生产路由。

2026-11-14 10:18（UTC+08）已原位覆盖既有 `temp3/Dx11FsrBridge (2).dll`：SHA256 `94D3B633195B55EE8F398FDD837CAB4A732FD718962FD2BEA81FD7FC56C275C0`，818,176 B。原 FileId `0x000000000000000000040000001d8630` 与两条硬链接保留，两个别名哈希一致；桥 INI、ReShade 核心和 F6 DLL 哈希未变。最终回执 `bridge-routing-final-build-identity.json`、`bridge-routing-final-deployment.json`、`bridge-routing-final-installed-before.json`、`bridge-routing-final-installed-after.json`；未生成待替换 `.next`。较早 `bridge-routing-*` 的 A49014B2 是本轮中间部署记录。

完整源码归档 `bridge-source-586f7f0.zip` 留在本轮证据目录；可重建差异随 F6 保存在 [外部桥补丁](../patches/genshin-fsr-bridge/README.md)。独立复核记录了 COM 同址重建与克隆表退休的继承缺口，已列入桥的 `docs/OPEN-ISSUES.md`，不据此解释首次启动退出。

08:54 局的真实 dump 已把该次访问冲突绑定到旧桥原方法 / receiver 错配，具体见下节；更早的 `0xC0000135` 仍无同等调用栈证据，不能归为相同根因。新桥加载及启动稳定性仍需用户手动新局。

## 已锁定游戏证据与待验收

### 最新：仅桥失败局与 GIMI 创建边界

2026-11-14 10:54:47（UTC+08）PID242576，12.4 秒后 `0xC0000005`。Rocket 配置的插件顺序为桥 / F6 / ReShade，启用值 `1|0|0`；本局无新的 F6 / ReShade 日志或加载证据，实际桥日志在本局截断为空。session 的 `mod` 清单为候选路径，不能据此声称 F6 实际加载。证据副本及逐文件 SHA 位于 `bridge-only-1054-20261114/`；此时磁盘桥为 `94D3B633…`，不等于已核对其加载内存身份。本局没有异常栈，根因仍未知。

用户指定的 `thx114/genshin_fsr_brigde` 远端固定源码为 `2c8a91e98d8d93a7ea4a9375c1402c75b9aa4848`；本地历史树 HEAD 为 `366e778221f5b0521ba9c95838f1e731d9db26db`，另有 47 条状态，保持不动。只借鉴本地旧桥的嵌套创建隔离概念，未复制其实现、DLL 黑名单、全局 original、固定长度虚表、加载器或同步读回。旧树的卡顿体感与静态成本点不作为本候选性能结论。

外部桥源码保存点 `5ce2efbf4651a4df7d5e3bd1b0ccfe6a1f45fd5b` 将两个 D3D11 创建 API 纳入同一线程 scope：嵌套调用保持原参数和返回值，最外层包装完成后统一观察返回的设备 / 工厂 / context。原有标准 QI 的执行 context 接入与代理绘制路径保留，未改变每帧路径。新宿主在包装器仍未返回时检查方法身份：旧 `94D3` 在三个用例中分别有 3 项提前改写，新候选均为 0；覆盖 Device → Device、Combined → Device 和失败后重试。combined 用例未创建真实 swapchain，代理 fixture 未执行真实 GIMI BeforeDraw / AfterDraw。首次编译的辅助函数声明顺序错误已修正，失败日志保留。

`bridge-creation-boundary-final2.log` 确认实际重编生产 CPP 和新头，Release x64 / NGX ON / release runtime ON / diagnostics OFF，18/18 CTest 通过，包含此前 15 项。只读独立复核无已知源码阻断。最终 DLL 815,616 B，SHA256 `4BC59AD014795022A2E11A91F7E994A043507F76B68B87EBC114FBC17F3E4883`，11:23 原位覆盖既有 `temp3/Dx11FsrBridge (2).dll`，FileId `0x000000000000000000040000001d8630` 和两条硬链接保留，两别名哈希一致，无 `.next`。桥 INI、Rocket 配置、ReShade core 和 F6 DLL 哈希未变，未操作游戏。详见 `bridge-creation-boundary-result.json`、`bridge-creation-boundary-deployment.json` 与 installed-before / after；可重建差异为桥补丁目录的第二个补丁。此回归证明创建时机改正，不证明本次游戏启动崩溃已解决。

下述会话时间为记录中的 UTC+08，不再追加八小时；均为本轮部署之前的旧候选，不能代替新版本验收。完整统计和 SHA 清单见兼容性文档及 `locked-files.json`。

| 会话 | 已确认事实 |
|---|---|
| 普通局 `20261114-024410_YuanShen_57172` | 1,446 个 Evaluate 入口；816 个前台且 Opti 菜单关闭的源间隔，P50 / P95 47.408 / 58.934 ms，中位源间隔倒数约 21.1 FPS |
| ReShade 局 `20261114-024706_YuanShen_230352` | 1,571 个 Evaluate 入口；341 个对应源间隔，P50 / P95 59.198 / 72.326 ms，约 16.9 源 FPS；旧 F6 `auto + BeforeSR` 实际关闭 |
| Rocket 局 `20261114-042258_YuanShen_228728` | 约 38.3 秒退出 `0xC0000135`，SR / NR / FG 入口全 0；XXMI 的主动 `DoubleBeepExit()` 也使用此码，未定位实际退出分支，无对应 dump / WER |
| Rocket 局 `20261114-082043_YuanShen_227916` | 确认加载 `44380f8`，约 31.1 秒后 `0xC0000135` 退出；隐藏 DX11 swapchain 创建尚未返回，未进入 SR / NR / FG |
| 仅桥对照 `20261114-084512_YuanShen_238544` | 约 8.6 秒后 `0xC0000135` 退出，桥日志停在创建设备接管后；该局不能用旧 F6 日志证明加载了 F6 |
| 新局 `20261114-085448_YuanShen.exe_240612` | 加载 `44380f8` 和旧 B596 桥；隐藏 DX11 链和 DX11-w-DX12 wrapper 创建成功后，旧桥把 F6 wrapper 交给 ReShade 的 `ResizeTarget` 原方法，在 `ReShade64.dll+1804B7` 发生 `0xC0000005`；UEF dump 146,284,432 B，已逐文件复制并 SHA 锁定 |

本局 dump 的真实展开栈为 `ReShade64+1804B7 ← Dx11FsrBridge (2)+16B7C ← YuanShen+AAB844`，活动栈没有 F6 帧，不能把栈扫描的残留地址冒充活动调用。旧桥基址 `7FF871EC0000`，timestamp `6AF7870F` / image size `AA000` 与保留的 `bridge-only-lock-20261114/bridge-baseline-B596.dll` 匹配。主会话重读 dump，核验了全局原方法位置 `7FF871F5EA10` 指向 `ReShade+180480`，receiver 为 F6 wrapper `2A033225A50`；ReShade 把其 `+8` 的 Operations `7FFFF0039FB8` 解释成自己的原对象，再把 F6 函数地址当虚表，在 `call [rax+70h]` 访问冲突。寄存器、模块、指令和匹配 PE 身份见 `dump-resize-routing-analysis.json`；完整加载内存 SHA 未核，wrapper 虚表槽页未保存在 dump 中。本次无需修改 F6 wrapper 布局。新增异构布局专项通过、旧桥负控失败，说明修正版覆盖了这个调用错配；仍不替代新桥游戏验收。

没有这些会话的 Display / PresentMon 数据，不能报 FG 后显示 FPS。两局场景和设置不同，不能把差值直接归因 ReShade。新源码修复和测试不等于 Rocket 崩溃已实机修好。

下一轮由用户手动验证 Rocket / GIMI 进入场景、BeforeSR 的 LAUNCHPAD + MXAO 画面、SR / NR / FG 与实际性能；AI 读取同局新证据。[AGENTS.md](../AGENTS.md) 和 [README.md](../README.md) 的 9 项已知问题、7 项 TODO 继续保留，不据本轮源码或离线测试划掉。

## 历史保存点

- 阶段 0：`5d0f0aebd5cfe690703d89a5012c6c52a5226079`。
- 阶段 1：`2052553`，整体移除内部原神捕获链，将 Hook / 身份 / 计时移至公共模块，拆分 DLSSG Inputs / Lifetime 和 NR GPU execution lifetime。实际 queue / fence 退休保护保留，Vulkan 两条后端完整保留。
- 阶段 1 DLL `E454F55C1A8E185F0B6703BBA6AF1E10F6AED310B2D4931DF91BEECD8E051418` 已被上述 `08236180…` 候选原位覆盖。历史构建 / 回归 / 部署证据保留在 `build/fg-runtime-followup-20261113/phase1-*.json` 与日志中，不代表当前安装内容。
