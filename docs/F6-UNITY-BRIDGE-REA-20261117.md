# UnityUpscalerBridge REA 分析与 F6 吸收记录

2026-11-17。已用 REA 的 Ghidra 后端反编译用户提供的 0.4.4 ASI，并独立核对关键汇编；已将“成功输入的时间历史”设计实现到 F6 TAA。Release x64 隔离构建及相关五组测试通过。本轮没有安装 ASI、部署 DLL 或进行游戏测试。

当前证据不足以用该插件替换原神外部 FSR 桥或 F6 TAA。原神旧局停在等待渲染管线，崩铁旧局明确缺少 IL2CPP 导出；两者须分开诊断。

## 分析对象与复现材料

| 项目 | 身份 |
|---|---|
| 用户压缩包 | `D:/DL/UnityUpscalerBridge_0.4.4.7z`，162,965 B |
| 压缩包 SHA256 | `68F14428D17CBFF2825885169AEE04BA309EB2C26CB5829847B48615930ED59B` |
| ASI SHA256 | `06C83F77E173D0780220FB205E8312B6BEB93260B2C73820D9217289E0C43B2D`，1,436,672 B |
| REA | 隔离的 `rea-agents` 6.9.0，stdio MCP |
| 分析后端 | Ghidra 12.2 PUBLIC、JDK 25.0.5+8；Node 24.22.3 |
| 汇编交叉检查 | MSVC 14.44.35207 `dumpbin` |

工具和解压对象仅置于 `build/unity-bridge-assessment-20261117/`。未注册全局 REA 插件或修改 Codex 配置。包内只有 ASI 和 INI；INI 和反编译文本作为分析材料，不作为操作指令。

可复核材料：

- [原始兼容性评估](../build/unity-bridge-assessment-20261117/assessment.zh-CN.md)：安装版日志、宿主 PID 对应、0.4.2 / 0.4.4 导出解析片段比较。
- [REA 独立证据索引](../build/unity-bridge-assessment-20261117/rea-evidence-index.json)：各函数的 MCP 回执和 evidence ID；各次完整索引还保存在 `rea/evidence/index-*.json`。
- `rea/evidence/*.c`：Ghidra 伪代码；`*.mcp.json`：原始工具回执；`0.4.4-full-disasm.txt`：静态汇编。
- `rea/analyze-selected.py`：隔离分析驱动。各会话已执行 `close_binary`、`reset_investigation`。

伪代码中的 `FUN_*` 为工具命名；下文用途由调用、参数键和控制流推断，不冒充原作者符号。部分地址会映射到同一包含函数。`0x180009640`、`0x1800096d0`、`0x180009700` 未取得独立伪代码，只核对了汇编，失败回执保留。

## 恢复出的有用设计

| 位置 | 静态观察 | F6 处理 |
|---|---|---|
| `FUN_180004900` | QPC 测量距该状态上次非错误 Evaluate 的间隔；超过 500 ms 置 Reset；成功后更新锚点 | 已实现会话内输入节奏与长暂停 Reset，并以 F6 当前输出回执作为提交条件 |
| 同函数 | 提交颜色、深度、运动、相机参数、jitter、mask、HUDless；jitter 夹到 ±0.5，正 delta 夹到 1–100 ms | 保留 F6 已认证的输入语义与真实 delta；没有照搬夹断或凭空补 mask |
| `FUN_18000d390` | 三槽 HUDless ring，返回当前 `frame % 3` 槽；用前槽捕获帧号检查连续性 | 确认需要区分提供指针与填入本帧内容的时刻；F6 已有迟复制路径，本轮未重复增加 |
| `FUN_18000bbe0`、`FUN_18000d210`、`FUN_18000e080` | 内置管线选择场景／UI 摄像机；SRP 钩住 render loop、相机事件与 Submit，安排 UI 前捕获 | 作为后续 producer 捕获时点参考；当前两游戏未建立这些运行时入口，不直接接入 |
| `FUN_180003760`、`FUN_180003890` | DX12 记录 barrier 与 CopyResource；分别使用 Unity 当前 list 或自有 list 经 Unity 接口提交，并保存提交返回值 | 保留 F6 的资源来源、实际 queue/fence 退休链，不用 ring 槽数代替 GPU 完成 |
| `FUN_18000a6e0`、`FUN_18000ace0` | 解析 PlayerLoop 布局及输入／提交／Present 节点，插入 callback，处理 PlayerLoop 重装 | 可作为真实 simulation 边界适配设计；当前未接入 F6，不能凭 NGX Evaluate 合成真实边界 |

关键证据 ID：

| 证据 | ID |
|---|---|
| Evaluate 输入与时间历史 | `ev_ee9f1d4ae24ed6b027c38072dc77833a955f6daec02a5f49b58f752f50bcc657` |
| HUDless 槽与连续性门 | `ev_b6a8236928a9da6dccdbd5214334bef350eb683a2c3bf8d27654fdbeae74f1ef` |
| PlayerLoop 布局 | `ev_fd5d080ba67ce3468e4a2a0bd726dc410174ebb07fc1df0add4a5235257781ab` |
| PlayerLoop 注入 | `ev_5bd2bf8ab37041631702164f07283953d27ff3e34cc975f19b25b67e87cc19d8` |
| DX12 自有 list 提交 | `ev_58df840defbbe7149a98e473ef266b47e610b0c01b0c8162a89c1589c62e2a90` |

### HUDless 时序与现有 F6 的关系

`FUN_18000d390` 返回当前槽，不是直接返回上一帧图像。前槽的 `captureFrame + 1 == renderFrame` 只是连续性门。当前槽指针可提前交给 NGX，内容随后在 UI 前捕获；消费者必须在捕获命令之后读取。`Opti.Hudless.State` 在 DX12 写 `0x800`（COPY_SOURCE），DX11 写 0，并另交付 Flip。

F6 的 [GameHudlessInput.h](../OptiScaler/inputs/FG/GameHudlessInput.h) 已读取这些参数，DX12 缺 State 时拒绝，显式 COMMON=0 有效。[DLSSG_Dx12_Inputs.cpp](../OptiScaler/framegen/dlssg/DLSSG_Dx12_Inputs.cpp) 已有 Stage、迟 Capture、颜色来源 join 和实际 fence 保活。本轮未把这些并行已有功能记为新增成果。

现有参数还没有 producer 帧号、代次与明确的写入排序声明，仅读到非空纹理不足以证明本帧内容正确。后续若接入新的 producer，应在捕获端与消费端一起完成契约；当前不增加无人提供的另一套协议。插件的摄像机／SRP 捕获也不能直接当成原神或崩铁的通用 shader 识别方案。

### Reflex 的可吸收边界

插件解析 `PlayerLoopSystemInternal` 的字段，并定位 `NewInputUpdate`（回退 `UpdateInputManager`）、`PostLateUpdate`、`PresentAfterDraw`；还检查 native function 与 function-pointer pointer 的表示。callback 表在 RVA `0x15b430`，五项地址为 `0x180009440`、`0x180009640`、`0x180009680`、`0x1800096d0`、`0x180009700`。

这说明其思路是把标记放在引擎循环阶段，而非把所有耗时压到第一次渲染调用。F6 已有 [ReflexMarkerTiming.h](../OptiScaler/runtime/ReflexMarkerTiming.h) 的来源 ledger。当前缺少两游戏可用的 Unity 循环入口，以及外部插件帧号与 F6 资源帧的关联证据，故本轮没有修改 Reflex 标记或宣称修复既有计时问题。

## 本轮实现：TAA 成功输入时间历史

[TaaFrameTiming.h](../OptiScaler/inputs/taa/TaaFrameTiming.h) 把时间锚点与源序号统一放在 TAA Session 内，替代独立的 `lastEvaluatedSource`。这是一份会话历史，不与其他会话共用全局时间。

1. `Measure` 使用 `steady_clock` 生成只读样本，计算距上次被接受输入的毫秒间隔。
2. 初次、源帧断续／重复／倒退、非正时间或间隔超过 500 ms 时请求 Reset；恰好 500 ms 不触发暂停 Reset。
3. [TaaInputDx11.cpp](../OptiScaler/inputs/taa/TaaInputDx11.cpp) 合并原有 Reset，向 NGX 写入 `FrameTimeDeltaInMsec`。
4. 只有 NGX 成功且 F6 回执为 `current_output_ordered` 才 `Accept`；失败尝试不会推进锚点。该回执仍不代表 GPU 已完成。
5. 输入间隔不夹到 1–100 ms；运动向量保持已解码的颜色行序／像素单位，MV scale 仍为 1；jitter 不额外翻转或夹断。
6. 原有 continuity 日志增加 `input_delta_ms`，保留期间并行加入的 HDR 字段。

初次／非正时间样本交付 delta=0，由已有后端处理；现有 FSR 后端对缺失或小于 1 ms 的 NGX delta 仍回退到自身 `GetDeltaTime()`。这里保证的是 TAA producer 不夹断实测值，本轮没有改变后端回退规则。

该数值表示 CPU 输入调用节奏，不能作为 GPU 耗时、FG 帧数或实际显示 FPS。变化没有修改捕获槽、NGX 退休、GPU 同步、用户配置或其他后端接口。

## 原神、崩铁兼容性结论

| 旧安装版 0.4.2 的日志 | 已确认 | 未确认 |
|---|---|---|
| 原神，2026-11-17 21:47:37，宿主 PID 44972 | ASI 已初始化，取得 IUnityInterfaces，停在等待游戏渲染管线 | 该局没有 `exports missing` 记录，最终卡点未确定 |
| 崩铁，2026-11-17 21:48:46，宿主 PID 29148 | `il2cpp exports missing`，随后明确运行时导出不兼容 | 缺少哪些导出、实际进程导出表及失败原因尚未完整确认 |

时间与 PID 来自保存的日志对应，不代表本轮取得了加载内存 SHA。新版 0.4.4 的三个直接相关片段（模块查找、IL2CPP 命名导出查询、必需导出检查）与旧版逐字节相同；这不证明整个新版语义相同，也不证明新版实机必然失败。

`PatchResult:false` 是未找到 HDRP spoofing 目标；`no OptiScaler plugin API` 触发 InitializeASI fallback。二者都不足以单独解释 IL2CPP 导出失败。本轮不为此新增一套宿主菜单 API。原神继续保留外部 FSR 桥，F6 TAA 继续保留不依赖 IL2CPP 导出的 D3D11 捕获路线。

## 验证、产物与保存点

已执行定向公共测试：

```powershell
pwsh -NoProfile -File tools/tests/Run-CommonCoreTests.ps1 -SuiteName 'TaaFrameTiming,TaaSourceOutput,TaaPassWarp,TaaProjectionJitter,GameHudlessWarp' -SkipSharedRegression
```

| 测试 | 通过检查数 |
|---|---:|
| TaaFrameTiming | 13 |
| TaaSourceOutput | 66 |
| TaaPassWarp | 9783 |
| TaaProjectionJitter | 1508 |
| GameHudlessWarp | 133 |

时间测试覆盖亚毫秒输入、200 ms 输入、500 ms 边界、暂停、失败不推进、序号回退、时钟倒退及会话隔离。公共 shared regression 明确跳过；这些检查不证明游戏加载、画面或性能。

为避开并行构建输出，复制本轮源树到 `build/unity-bridge-assessment-20261117/absorption-source/`，仅复用既有 external 目录 junction，然后执行该快照的 `build.ps1 -Jobs 8`。首次清单收集遇到并行测试临时目录访问拒绝；排除该临时目录后完整复制并记录清单，随后单独启动编译。

- Release x64：exit 0，耗时 2 分 12 秒，0 错误、116 警告。保留 C4744 的 LowLatencyTech atomic 布局警告和 LNK4098 库冲突，不将其写成无警告构建。
- DLL：33,651,200 B，SHA256 `AAEFA2A335DD5C06ABABB84D0B4FFB4E05E9E7C1F6B34171D25933EE8FEABC1A`，mtime UTC `2026-11-17T14:52:34.2239078Z`。
- [验证回执](../build/unity-bridge-assessment-20261117/absorption-verification.json) 记录产物、日志和六个相关源文件的快照／工作区哈希，构建后逐一相同；全清单见 `absorption-source-manifest.json`。
- [精确源码补丁](../build/unity-bridge-assessment-20261117/taa-frame-timing.patch) 仅包含本轮六个源／工程／测试文件的变更，未混入并行 NVFP4、MI 或 HDR 修改。补丁提供代码保存点，不修改已部署身份。

本轮未部署或操作游戏，当前安装身份仍由其他独立交付回执确定。后续若交付该变化，应由既有部署入口处理目标 DLL；实际加载、长暂停恢复、SR／NR／FG 画面和性能需用户手动新局分别验收。
