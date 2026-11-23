# FSR 多机位审阅与冷启动复现（2026-11-17）

结论：Neo 桥已有按独立 FSR Render 实例隔离的多路 NGX 实现，D970 的四路宿主回归通过；但不能称为完整兼容多机位。本轮使用同一 D970 实际 DLL 复现了“两路同尺寸实例冷启动同时挂起 Render，按正序消费 Draw 时，把 A 归给 B”的缺口。尚无证据将此宿主触发条件归因于用户当前游戏的闪烁或卡顿。

本轮只读上游、桥与部署配置；只在私有目录编译测试宿主/fixture，不修改产品源码、产品 DLL、游戏配置或启动器状态。F6 主会话继续拥有桥修复、产品构建与部署。

## 上游与本地的区别

GitHub API 本轮重新核实 Aizawa 默认分支仍为 `75857065fd2e2866ae4e0204258f979b06eb2b25`，提交时间北京时间 2026-11-16 02:03:47。该固定对象已存在于本地 Git，仅导出 blob 作对照，没有 fetch/pull 或覆盖 dirty 源码。

| 路线 | 代码事实 | 验收边界 |
|---|---|---|
| Aizawa 上游 FFX | `Ffx12Backend.cpp` 每实例 `InstanceRes/SdkContext`，`ctx_for_key` 为最多 4 路 LRU。上游 OPEN-ISSUES 记录了两路 1:1 分屏实测。 | 这是上游记录，未在本轮重跑其 FFX 产品或游戏。 |
| Aizawa 上游 NGX | `NgxBackend.cpp:448` 仍为全局 `NgxInstance g_inst`；`Dx11FsrBridge.cpp:725–727` 对 NGX 强制 single instance。 | 上游自己在 OPEN-ISSUES:615–625 区分 FFX 与 NGX，并注明 NGX 多机位未实机复测。不能把 FFX 验收转给 NGX。 |
| Neo / 固定 D970 NGX | `NgxBackend.cpp:301–302` 为 8 槽实例缓存，与 Render 捕获容量一致；每实例保存 feature、资源池、重置状态。仍在缓存内的 A/B 不因互相切换而重置历史。 | D970 的诊断 104/104 与正式 NGX 94/94 固定日志均含 `NgxMultiSceneIntegration Passed`；测试为 4 路 24 帧，不等于 8 路游戏验收。 |

已读取的候选 `Dx11FsrBridge.ini`：`Ffx12Backend=ngx`、`NgxProvider=external`、`Ffx12SingleInstance=0`；本轮没有更改这些值。读到的候选 DLL SHA256 为 `D970EADB2A1AB731C3EC8DE04BE1EB81274354F40E1CFF3F27A77561CD19B45F`，与其固定部署回执、artifact-final 和本轮私有宿主实际加载副本一致。

官方证据：[单实例强制](https://github.com/AizawaHikaru233/genshin_fsr_brigde/blob/75857065fd2e2866ae4e0204258f979b06eb2b25/Dx11FsrBridge/Dx11FsrBridge.cpp#L718-L737)、[全局 NGX 实例](https://github.com/AizawaHikaru233/genshin_fsr_brigde/blob/75857065fd2e2866ae4e0204258f979b06eb2b25/Dx11FsrBridge/NgxBackend.cpp#L448)、[上游多机位边界记录](https://github.com/AizawaHikaru233/genshin_fsr_brigde/blob/75857065fd2e2866ae4e0204258f979b06eb2b25/docs/OPEN-ISSUES.md#L615-L625)。

## 已证冷启动缺口

现有 `NgxMultiSceneFixture.h` 前 16 帧先逐路发布 Render 并绘制，建立输入/输出归属；最后 8 帧才每组同时挂起四路 Render、反序消费。这验证了已建立关联后的并存，未覆盖冷启动时多个同尺寸 token 没有归属记忆的情况。

私有宿主沿 D970 的冻结 `source-final` 复制构造，保留 A/B 的 256×128 同尺寸与 C/D 的不同尺寸、24 帧像素/输入/feature/Reset 检查。两宿主共同把 `k_simultaneous_begin` 从 16 改成 0，唯一差异为 Render 发布顺序，Draw 始终使用原 A/B/C/D 顺序。

| 私有对照 | 结果 |
|---|---|
| 反序发布 D/C/B/A，再消费 A/B/C/D | exit 0；24/24 帧通过，6 次 Create、2 次 Release，独立输入/feature/Reset 与当前中心像素保持。 |
| 正序发布 A/B/C/D，再消费 A/B/C/D | exit 1；第一帧 A 即 `matched=0`，无法通过实例身份检查。使用的桥与原始 provider 二进制与上行完全相同。 |
| 给私有 provider 只增加身份打印，再重复上述二者 | 反序仍 24/24；正序首帧 `query=00000000 actual_scene=1 expected_scene=0`，即查询成功但 A 被标为 B。没有将 query 失败或宿主本身未接通误称为归属错误。 |

第二对日志示例：`multi identity: query=00000000 actual_scene=1 expected_scene=0 actual=98D1B8E5E8 expected=98D1B8E560`。地址只标识本次私有进程，不是游戏地址。

代码闭环：

1. `runtime/FrameAttribution.cpp:15–57` 在没有 output/source 归属时按最新 generation 选择 bootstrap。冷启动 A/B 同尺寸且 token 都在窗口内，Draw A 无法据资源记忆排除 B，因而选择后发布的 B。
2. `Fsr2FamilyTakeover.cpp:132–140` 的 token-only 拒绝条件在 `single_instance_takeover=false` 时直接返回 false。当前全量接管配置不会在此阻止这次认领。
3. D970 `Dx11FsrBridge.cpp:11342` 使用 `call_params.instance` 派发；NGX `ensure_instance` 按该 key 选择 feature，BeforeSR 描述也携带该实例。因此测试查询能直接看到 A 的输入被赋予 B 的身份。

这些归属函数在当前共享源码中与 D970 冻结版本字节一致；F6 正在补充的 producer transfer 拒绝证据不改变本轮已证选择逻辑。本报告没有用私有 provider 的失败推断真实 NGX 会返回失败，也没有把宿主误归属当成用户当前游戏症状的已证原因。

## 仍需分别验证的边界

- 捕获键来自 `FFX_FSR2::Render` 的 `this` 指针；`context` 被记录，但实际实例缓存未按 camera 指针分开。同一 FSR 对象被不同 camera 复用，不具有本轮独立历史证明。
- 四路测试没有覆盖冷启动共享输出资源、任意 Render/Draw 重排及同一对象的 camera 切换。已有多路缓存只能解决存储隔离，不能单独证明每个 Draw 的真实所属机位。
- BeforeSR 的颜色传递函数认证逐实际 writer/资源执行。多实例 SR 通过不表示各路滤镜认证、NR/FG 组合或游戏画面已通过。

修复优先级是闭合本次 Draw 与真实 Render 实例的关联，并增加上述冷启动正反序回归。不能仅把 latest 改成 oldest：两种顺序都可能出现，单纯换排序仍不能认证 Draw 属于哪个机位。上游全局 NGX/强制单实例实现不应覆盖 Neo 的多路状态。

## 可复核资料

共享证据根：`build/fsr-multicamera-20261117/`。

- `sources.json`、`upstream/`：本轮固定官方源码；`deployed-sources.json`、`deployed-source/`：D970 关键源码身份与当前比较。
- `run_cold_start_probe.py`、`cold-start-probe/results.json`：同一桥/原始 provider 的冷启动对照。
- `run_identity_probe.py`、`cold-start-probe/identity-confirmation/results.json`：同一桥、只增加身份打印的 provider 对照。
- `cold-start-probe/` 保留私有源码、两份宿主、桥/provider 副本、编译/运行日志及各进程独立配置和回执。没有写游戏目录。

本轮产出为审阅和已证复现，尚未修复或部署该多机位冷启动缺口。已将代码闭环与复现证据交给 F6 主会话协调后续修复。
