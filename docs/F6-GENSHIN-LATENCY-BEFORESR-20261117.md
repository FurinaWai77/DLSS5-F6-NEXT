# 原神延迟与 SR 前 ReShade 联合推进（2026-11-17）

## 当前交付状态

本轮最终整合 F6 已构建，桥的 history CPU 修复及真实 producer 拒绝证据已完成；FSR 多机位冷启动归属修复由 FSR 会话独立开发，待冻结补丁后统一桥构建和联合回归。**当前尚未部署本轮两 DLL**。不得把候选验证写成新局加载、滤镜画面或性能验收。

- 当前安装 F6：ABDA7D82D39004D072E3A747CFCAAC33513EF46FEB8E3EDDE852AFA50E9C56F1，33,155,072 B；来自 TAA 等待链回归修复，保留其全部 14 owned 文件。
- 当前安装桥：D970EADB2A1AB731C3EC8DE04BE1EB81274354F40E1CFF3F27A77561CD19B45F，1,261,568 B。
- 新 F6 候选：567B2C6F02E5FDC1CB2421C414E92CD37900DB9F21FDFADE13F8E25EA176D57C，33,154,560 B。
- producer evidence 阶段桥：DD82CE69E8E9376D05FFD2DC2E57515C6045C647C5AD1625F9438BFFAD0D5AC3，1,280,000 B，**不含冷启动归属修复**。

## 40244 当局延迟

局名 20261117-000341_YuanShen_40244，00:03:40～00:07:43，用户已退出。F6 日志固定在 build/genshin-latency-40244-20261117/OptiScaler-full.log，SHA256 73C483B24205315F6EDD0600F65616E8581EA6E3A7ECCC069A2186E2082AE784。本局旧加载身份 F036／D970，不能据此声称本轮候选改善。设备 RTX 4060 Laptop，NR 实际 2560×1600，每 source 帧一次，guides 1536×960；precision4 实验实际 fallback FP8，尚未获得 NVFP4 加速。

| 当局采样 | 中位 ms | P95 ms | 最大 ms |
|---|---:|---:|---:|
| Reflex 报告范围，330 个不同端点 | 79.253 | 129.494 | 170.288 |
| GPU 开始前队列 | 22.0535 | 62.434 | 111.684 |
| GPU span | 53.575 | 58.664 | 75.959 |
| NR total，56 份 partition | 34.9092 | 38.9683 | 40.6252 |
| NR model，同组 partition | 29.08365 | 32.0102 | 34.7085 |
| NR history，同组 partition | 4.2025 | 5.3914 | 5.6033 |

330 份中有 262 份超过 60ms，82 份超过 100ms。另有稀疏 completed 样本 NR total 79.871／model 73.515ms，因此表中 partition 最大值不代表整局总上限。各口径、不同帧及包含关系不能相加，Reflex 范围也不是完整点击到显示延迟。

日志 168636 行 srSyncSignalSubmit 为 121.346ms，下一行父 srPrepareResources 为 121.430ms；这一长阻塞在 DX11 Signal 调用内，不是 allocator event wait。该局没有 srAllocatorCpuWait／copyAllocatorCpuWait 长样本，不能把这次 Signal 或 GPU 队列归因到固定槽。未发现可以直接删除的重复 Sleep／双 limiter。本轮没有降低 NR 分辨率、频率、关闭 SR／NR／FG 或改变 NR 模型及历史算法。

## 桥的 CPU 工作量

trace1 保留。历史采样从常驻整拷 DispatchState、绑定 vectors 和 history 维护改为明确的有界采样 Session：F6 上升沿在真实 SDK 点 arm，下一次同 context／instance、严格递增 frame 的 SDK 点 capture，使用本次实际 color／motion。idle 不维护采样历史。calls／writes／resources／payload／SDK／时间都有界；失败、超时清引用，锁外 Release 与文件 I/O，持续按键不重复 arm，失败可松开重试。自动颜色 producer 与 runtime transfer 独立。

精确 D970→DD82、同一个新 host 的六进程交错试验全部通过：每进程七轮、每批 20000 个零图元真实 Draw／DrawIndexed、2 RTV／7 SRV／PS 和 VS CB、真实 producer 完成，批量两次 QPC，Flush 在外。Draw 中位 2362.95→1332.095ns（减少 43.6258%），Indexed 2338.595→1323.625ns（减少 43.4008%）。这仅证明隔离 WARP CPU 路径成本；不换算游戏 FPS 或 Reflex 收益。中间产物旧约 45% 数字不作最终证据。

证据：Neo-FSR-Bridge/build-neo-release/producer-evidence-40244-20261117/bench/result.json。

## SR 前滤镜的真实阻断与实现

本局八条 F6 BeforeSR input 均为 current-input，typed view／尺寸匹配，但 input_transfer=0，stage 为 color-transfer-unknown-or-hdr。这是该局唯一已证阻断。managed runtime 已 accepted，不能由 init0／live0 推断另一个已证故障。

本局 PS、VS 与 39776 认证基准逐字相同；PS cb0 为 1680 B，offset 320／324／400 为 0／1／0。旧 capture 缺少真实几何、CPU mirror、owner／epoch 和首个拒绝位置，不能猜布局变化或凭 swapchain／非 HDR 授权颜色。

新接口在 ProducerTransfer 本来的 gate 旁记录固定、无 COM 所有权的可选 evidence。只有 automatic capture 真正锁存的 writer 才启用，不改变认证谓词／短路顺序；普通 Draw nullptr 不增加 Get、堆分配、时钟或日志。唯一 take_transfer 在同锁内保存真实本次消费证据，没有第二次 take。writer 绑定同 context＋sequence，consumer 绑定同 context＋实际 color 的首次 SDK；RTV0 认证身份与其他 captured output 明确分开。JSON 增加 runtime_transfer_attempt／runtime_transfer_consumption，记录 checked／passed、first rejection、CB shadow、几何、serial、owner、epoch，非有限浮点为合法 null。

真实滤镜→NVIDIA SR 像素已在隔离宿主通过，**实际游戏滤镜＋NR＋FG 组合仍未验收**。下一自然新局先核实本轮 DLL 加载身份，再读取自动输出的真实 gate 证据；不要求按场景手工绑定，不删除颜色准入。

## 构建与回归

桥 producer evidence 三个完整构型为 diagnostics 107/107、formal-on 95/95、formal-ngx-off 70/70，零 compiler／linker 警告错误。首轮两项夹具失败及第三构型误关翻译层的编译失败均保留，修正后通过；没有改生产 gate 掩盖失败。

上游 21 文件吸收包含 DX11 状态恢复、RCAS 资源所有权、typed queue、DLSSG 接口成对保存和 factory hook 解包。实际产品 CP936 编译暴露 UTF-8 无 BOM 注释问题，八文件只加 BOM，文本逐字相同；前两次失败、第三次成功完整日志保留。F6 工程既有编译／链接警告仍存在，不能称零警告。

正式整合候选的 1905 个输入已完整保存于 build/genshin-latency-40244-20261117/product-final-20261117/source-before/；重新增量构建并显式 relink，exit0，前后源码零漂移。新 567 候选的原生 DX11 8/8、DX11-w-DX12 9/9 TAA 回归通过，包括 source NR 和 source→Present→source；V1 SR 前消费者八例 8/8，包括 sRGB、unknown／linear／PQ、错误 view／color／extent 和 closed-scope。

旧 472 候选与 DD82／正式桥各四例真实联合已通过，且其 V1 caller 八例通过；**新 567 与待收冷启动修复桥的最终联合仍待执行**。以上宿主没有验收游戏 FG、vendor Shutdown 或整局性能。

## 多机位分工

D970 冷启动同尺寸多 Render 时 A→B 已由实际 DLL 复现。FSR 会话负责 FrameAttribution／Render-Draw 关联及必要测试，本会话不并改。待收修复要求唯一且无冲突的真实 source／output 证据；持续歧义保留原 Draw 和 token，不按 generation 新旧猜机位。安全拒绝不等于所有多机位都能使用 SR，同一 Render 对象被 camera 复用的历史隔离仍需另证。

部署只使用既有目标的原位入口，保留 FileId／硬链接；实际文件占用才写同目录 .next。不得查游戏进程阻止部署、强退游戏、改设置或切构建选择。新局操作由用户手动进行。
