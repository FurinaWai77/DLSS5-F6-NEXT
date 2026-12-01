# 绝区零 CPU 二次审查与第一阶段修复

审查点 `492c8524`；Gemini 给出的 `2087fb18` 是其祖先。ZZZ 已有 `c7c28583`、`3dace466`、`4b3af0f1`，独立 CPU 表见 `70e7ecdc`。不把已部署候选当成已实测版本。通用线另见 `F6-COMMON-CPU-AUDIT-HANDOFF-20261201.md`。

## 有哪些实机证据

- PID 106352、加载 `10dc52c5`，单会话 `20261201-190906_ZenlessZoneZero.exe_106352/diagnostics/nap_cn/OptiScaler.log`：按 `Adding new heap slot:` 实数 1,075 行，最高零基下标 1,074，另有 `Reusing empty heap slot:` 6 行。证明注册表历史长度，不证明同时存活数或 ZZMI 来源占比。它不是 Gemini 引用的 PID 101712。
- 同局双开／双关源间隔 P50 为 34.06／29.78 ms，P95 为 46.78／36.27 ms，NR GPU P50 为 11.81／12.01 ms。并非固定机位；9.52、8.83 ms 是旧版 BeforeSR 的两个调用线程墙钟样本，无已报告退休等待。没有用这两个样本给新版的某个子阶段定责。
- 每帧约 2.5–3 万个 ZZMI scope 不等于同样多次 `GetPrivateData`；`~600/s` 原生提交也不等于 `~600/s` 次代理解析或 fence 查询。不要把跨线程侧车总和当渲染线程阻断，也不要与 Reflex 相加。

## 本线逐项裁决

| 项 | 当前源码与裁决 | 下一步，及明确不做的改法 |
|---|---|---|
| #1 镜像页进入 ResTrack | `ZzmiSkinBindings.h:136` 在首次触页时经 device 创建 CPU-only 页，没有显式私有作用域。`ResTrack_dx12.cpp:738` **已有** `PrivateGraphics::Active()`，否则会登记 CBV/SRV/UAV 或 RTV。CPU/GPU handle 查询有 TLS 命中快路，失配和 Release 才扫表。 | 第一笔小修：仅标记 ZZMI 自有镜像操作，核实实际 hook 链，不假设“原始”入口绕过所有层。实测每个新镜像页导致的 ResTrack 注册增量应为零；同时验证游戏 CPU-only 拷贝源、RTV、FG/HUD 仍被跟踪。内部堆 Release 仍可能过共享 detour，单独计数。禁止按非 shader-visible 一刀切。 |
| #2 单锁与镜像双写 | `ZzmiSkinBindings.h:103` 的同一把锁覆盖目录查询、跨堆复制、页创建与材质快照。目的只有已追踪的 GPU 可见 CBV/SRV/UAV 堆才会写镜像；不能按替换 draw 数反推需要保存的槽。 | 将目录查找与 heap 数据锁分离，先稳定持有堆，再按固定顺序处理跨堆源/目的，同堆只锁一次；验证多范围拷贝与快照的一致性。统计锁获取、持锁、页首次创建、镜像批次/槽位。CPU-only 源可改写；游戏可能在开 MOD 前已写 GPU 堆。没有可证明完整的重建来源前，不按 `skinActive` 延迟镜像。 |
| #3 Record / Source 查询 | `ZzmiRecording.h:30` 确实用 COM 私有数据；`ZzmiDx12.cpp:781` 的 Index 在无效视图上已跳过范围锁，Dispatch 等亦有门控。剩余查询的实际次数、命中率和阻断未知。 | 先分 Record/Source/其他，计实际尝试和命中。优先优化 Record：缓存经生命周期所有者发布的槽与代际，miss/未知走原路径；Reset、同址重用、跨线程接手、提交读取和销毁需分别测试。不能用线程本地裸 `Recording*` 作为所有权或跨线程失效机制。资源负缓存另需登记代际，不能漏掉后注册资源与别名。 |
| #4 ExternalState setter | `HoYoShadeExternalState.cpp:244` 有已登记槽及未命中 TLS 缓存；`:519` 过筛后才 Observe。`:359` 只在堆改变时扫 2×64；根签名 Bind 已比较指针。已知状态下 OM 会立即复制，因为同一个 CPU 句柄可以被覆写。 | 小修候选：用 table 位集只清已赋的 table 项；保持 Reset/ClearState、签名改变、table/constant/根描述符互换正确。比较相同 PSO/heap 的实效后再改强引用赋值；不删除所有权，也不按 OM 句柄相等跳过快照。 |
| #5 BeforeSR / Execute | `HoYoShadeExternalBatch.h:622` 已有 `watching_` 早退，活动时可能锁、刷新、解析包装对象；`HoYoShade.cpp:5360` 有 accepted/自调用门控及 **try_lock**，并非每次等这把锁。`TryCollect` 会筛掉空闲项。SDK flush 和跨队列 Wait 分属不同边界。 | 按候选 PID 先看 `begin_frame_ms`、录制、提交、兄弟 lane 和真实等待；只减实测最大且可消除的工作。分别计原生提交、活动批次、原生直中/包装解析、实际回收。优先无待办世代快速返回；已确认相同身份可走快路，裸指针不等不能拒绝代理对象。保留重复提交、跨队列顺序、停用后不再 Present 时的排空；不移除真实 fence。 |
| 新遗漏：ZZMI 路由的公共锁 | `RoutedHook.h:59` 在 ZZMI 回调之前 `Acquire`；`MethodHooks.h:17` 的 `Call` 进、出各获取一次共享的 `Own::PublicationMutex`，用来保护 trampoline 和在途读者。故很多侧车早退也绕不过这两次获取，且现有回调内计时不覆盖它们。该代码至少在 11 月 14 日的 `44380f86` 已存在，不是新引入或已证明的最大瓶颈。 | 与 #2/#3 一起先用低频、线程本地采样测等待及命中，不给每个 setter 加日志/全局原子热点。只有争用显著才另开路由改造；必须通过并发 detach、正在调用的原始入口、代理嵌套、重新挂接及繁忙拒绝测试。 |

时间线也不能倒推因果：镜像分页在 `e6f7609a`（11 月 23 日）已有；换堆扫描在 `35071b82` 已有；`c51a14e0`（11 月 30 日 16:24）将 ExternalBatch 的 Begin 接入原生 Execute。前两者可以放大新负载，但不是 12 月 1 日五笔提交新加的调用。

## 第一阶段：只隔离私有镜像

- 只给 CPU 镜像页的建堆与合成写入设置同步私有作用域。建堆跳过 ResTrack 登记和代际刷新；合成 SRV/UAV 和描述符复制仍执行原生调用，不再作为游戏描述符写入扫描。游戏自己的 CPU-only 堆、RTV、GPU 可见堆走旧路径；共享 `Release` 不变。保留镜像写入、晚更新、材质快照及退休顺序。
- `ZZMI CPU source frame` 的 `mirror_pages_*_total` 是进程累计；`restrack_bypassed` 仅计成功调用在同线程、同描述符参数上得到的旁路回执。解析层未挂住或代理重建参数时可以没有回执，不能按差值估算误登记数。
- `*_get_private_calls/hits` 仅计当次采样中已完成侧车里的真实 COM 查询；空对象不计。`descriptor_lock_wait_ms` 是获取调用墙钟（包含无争用成本），`descriptor_lock_hold_ms` 是已持锁时间，`descriptor_mirror_page_ms` 含在持锁时间内。`route_lock_*` 每线程每 63 次路由读者锁获取取 1 次，仅统计获取前至取得锁，不是纯阻塞、不外推整帧，不并入 MOD 或 Reflex 延迟。
- WARP 对照使用实际登记和查找代码：镜像页分配成功且不改变 `fgHeaps` / `gHeapGeneration`，随后同类普通堆仍登记。ZZMI WARP 另验证跨页、复用、晚写和材质替换。本地 WARP 不代表 ZZZ 实机 FG/HUD 状态等价；双开复测必须同时检查蒙皮材质、非替换对象、HUD 及生成帧画面。
- 本阶段不改变描述符锁粒度、不缓存借用的 COM 指针、不改 ExternalState 或 BeforeSR 提交策略。没有新固定机位实测前，不给这些路径定 CPU 收益。

### 第一阶段回执

- 源码提交 `5191d7e1`；干净发布工作树在通用版 `259cc444` 上合并为 `98f51e50`，保留通用线已经部署的改动。合并版通过 ZZMI／描述符 WARP、私有作用域、Detours 所有权、PipelineTiming 和 HookCpuTiming 六套定向测试，以及 Release x64 编译链接。
- 2026-12-01 21:02（北京时间）原位配对部署到 `local/F6-ASI`，状态 `DEPLOYED_PAIR_IN_PLACE`。安装和缓存共十个路径的配对 SHA256 均复核；未改启动器选项，无 `.next`。发布工作树回执：`build/f6-lib-pair-20261201T130236835Z-e641cdd8f3e64eaea4beec1b41157e6c/deployment-receipt.json`。
- 尚未验收游戏实际加载、画面、CPU 帧时或 200 FPS；第二阶段需先拿到新会话的固定机位对照数据。

## 实施与验收顺序

1. 锁定实机实际加载的 DLL/ASI 身份和固定机位。先吃现有分段，再补缺的镜像页来源、真实 COM 次数、路由锁与有效提交次数；启动首次分配与稳态分列。以 #1 为首笔可单测的修复。
2. 按锁争用、实际查询及分段墙钟选 #2/#3 或 #5 的最大项，独立改、独立对照；#4 位集单独测，若没有可区分收益不将其列为帧率修复。通用 Execute 的 FG/provider 门控归另一线，避免两边改同一个入口。
3. 先做 ZZMI WARP（跨页、跨堆、多线程、启用前写和晚写）、ExternalState 快照/恢复、BeforeSR 三 lane／代理／重复提交／退休定向回归。遵循既有配对部署流程，不动预设。
4. 固定 1 层、3-pass-in-one、69%、6× FG，同场景预热后双关、仅 MOD、仅滤镜、双开、重复双开各 ≥60 s；确认真实替换提交和 `applied=true`、画面不变。报告平均源 FPS、源间隔 P50/P95/P99、>50 ms 帧数、实测输出 FPS 和 NR GPU。双开目标约 200 输出 FPS、源 P50 ≤30 ms、P95 ≤同轮双关 +2 ms。不以 FG 倍率推算显示帧率或用旧 PID 验收新代码。
