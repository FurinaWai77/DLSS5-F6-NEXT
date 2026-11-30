# 给基米：原神与绝区零 NR 性能

原神 PID **72812**，会话 `20261130-082248_YuanShen_72812`，启动原始日志载明 `d433a410`。对应原位部署 DLL SHA256 `5758A71AA85213832518981ECB60195973F01FCEABE39F231856AA924C0079C8`；哈希来自部署回执，不是从进程内存读取。上一局对照见 [PID 72080 记录](F6-GENSHIN-SR-NR-20261130.md)。不要将两局当成受控 A/B。

## 已量到的耗时

日志本地时间 `[08:24:00, 08:25:00)`。按行首时间切窗，仅取非测试 `FGPresent flags: 0`。NR 使用同一录制内已在实际队列 fence 完成的分段 GPU 时间；Reflex 与 CPU pacing 各自抽样，**不是同一组帧，不能相加减**。P95 为 nearest rank。

| 指标 | 样本数 | 均值 ms | P95 ms |
| --- | ---: | ---: | ---: |
| 源 Present 间隔 | 1670 | 35.92 | 46.79 |
| NR GPU 总段 | 26 | 16.07 | 20.36 |
| 其中：模型段 | 26 | 13.81 | 18.61 |
| 其中：模型准备 / 编码 / resolve | 26 | 0.38 / 0.17 / 1.71 | 0.39 / 0.18 / 3.07 |
| Reflex 报告 GPU 渲染跨度 / GPU 前时间 | 106 | 36.44 / 6.99 | 44.33 / 21.94 |
| SDK Present / Reflex 等待（CPU 经过时间） | 12 | 1.69 / 12.15 | 9.90 / 23.89 |

模型段约占 NR 总段均值的 **86%**；`history_ms` 在这组分段均为零，不能据此推断整个模型没有时序处理。这个窗口约 28 个源帧/秒，配置生成 5 张；SDK 输出计数不是扫描显示计数。没有标记人物何时起跑，无法证明特定长帧由移动引起。GPU 渲染跨度不是独占 GPU 忙时；不能用 `35.92 - 16.07` 给其他模块分账，也不能把 Reflex 等待全当作可删除的浪费。

## 绝区零：成片重构不是模型分段

会话 `20261130-082808_ZenlessZoneZero_58508`，PID **58508**。会话保存的 `opti-configured-784CEF0274B47D8E-OptiScaler.log` 是截断快照：未保留开头的加载 SHA，不以原神的加载版本代替。日志确认 `algorithm=FB16 implementation=endpoint-cross route=native-dx12 width=2560 height=1600`。在 `[08:30:00,08:31:00)` 保留 22 个 NR 分段，平均总段 **15.41 ms**（9.32–21.96），其中模型 **14.21 ms**，resolve **0.79 ms**。这些是普通 NR Dispatch，**不包含其后在成片上执行的 FB16 端点重构**。`history_ms=0` 或没有 scene-history 行均不能证明 FB16 免费或未执行。

用户实测重构有可见效果，打开后约 190→150 FPS。保留的窗口显示 FG 活跃、请求生成 5 帧；未取得开关前后同步的源/显示计数，不能从这两个 FPS 倒推 FB16 的 GPU 时间。请在固定镜头与预设下同时记 `NR GPU`、`NR 重构 GPU`、源帧 P95 和 SDK 输出。后者的毫秒只归到有完成凭据的成片重构命令；无样本不按零处理。若重构段不足以解释源帧回归，再按实际队列检查复制、跨队列等待和 Present 阻塞。

新增的独立采样仅覆盖绝区零原生 DX12、历史可用时的 FB16 重投影及写回。排除普通模型、另行生成的画面流、首次历史初始化和捕获/调试流程，因此这个数字也不是开关重构的全部增量。前 3 个合格帧、随后每 64 帧取样，完成凭据来自实际提交队列；HUD 中无样本不是 0 ms。

## 崩铁：PID 2200 设置变化

`20261130-083808_StarRail_2200` 的 OptiScaler 快照：08:42:03 和 08:43:38 发起 FG 关闭，08:42:13 和 08:43:42 重新 Activate；08:42:15 和 08:43:49 的 `F5 actual MFG` 均为 `requested 5, sent 5, stateResult 0, presented 6, status 0; generated UNKNOWN`。这两次 SDK 计数恢复，不能证明持续均匀实显或排除设置切换瞬时卡顿。没有据此改动倍率。

08:41:23 的 ReShade BeforeSR 为 `depth_bound=true depth_direct=true depth_transform=2`，效果输出已提交；不是深度像素正确的凭据。08:41:25→31 的 NR motion scale 从 `-1280,-800` 切到 `-1280,+800`，样本为倒 Z、1280×800 guides、输出 2560×1600。08:41:37 的 `reuseAccepted=0`，不能把该段残影归于跳过模型的复用。复查时把 **FG 关、实验重构关、基础 NR 开** 作为独立状态；在同一源帧对比模型输入、模型原输出和最终画面，区分基础模型与后处理残影。

该段坐标键不是固定值：08:41:26 原生样本为 `coordinateKey=0`；08:41:30.886 为 `coordinateKey=2 modelReset=true`；08:41:33 已稳定为键 7。故不能仅凭正负号断言模型从未重置，也不应未经逐帧证据再强制每帧重置。关 FG 和实验重构不等于基础 NR 或 DLSS 超分丢弃自己的时序历史。

BeforeSR 离屏回归（真实 ReShade 核心、WARP 和 RTX 4060）：直读与复制均通过深度像素回读，Y 宏两种约定都匹配，无深度的下一帧不会采到上一帧；MXAO 单技术也能产生阴影。`depth_direct=true` 是转换着色器直读源深度，效果采样的是转换结果。以上不构成 PID 2200 的最终画面凭据；下一步在同一 Evaluate 对齐源深度、滤镜写回、SR 输出与非生成的呈现帧。

另有一条可直接复核的预设路径差异：会话中的 `cfg-ReShade.ini` 和 `cfg-ReShade2.ini` 都把 `PresetPath` 指向旧 `1.4.5.1_x64_Full`，复核时文件不存在；当前 `1.4.5.0_x64_Full/cache/games/hkrpg_bilibili/Mod OFF - 星穹铁道.ini` 存在，启用顺序是 Launchpad、MXAO。实机 BeforeSR 记录 `techniques=1`，未按名证明是哪项。请先在实际生效的 ReShade 实例中核实预设及技术名称，再看 DisplayDepth/MXAO；这条路径差异并不证明源深度丢失，未更改玩家配置。

## 下一步怎么查

1. 固定同一场景、模型及 SHA、渲染/输出分辨率、Look、倍率和前台焦点。分开采原地 10 秒及固定路线跑动 10 秒，NR 开/关交替多次。报告源间隔 median/P95/P99、NR 分段和采样数；仅把同一完成 fence 的分段用于 NR 内部比较。优先核实实际模型、输入尺寸、每个源帧执行几次，再优化模型段；不要靠关闭历史或放松拒绝阈值换速度。
2. 在同路线关闭 NR 后独立测 SR、BeforeSR 滤镜、DX11→DX12 复制和等待；分别对照开关 FG 的源帧和显示事件。标注 CPU 阻断、GPU 时间、重叠队列跨度，缺哪个就留空。现在没有足够证据把剩余耗时归给 ReShade、MOD 或 CPU 钩子。
3. 复核用实际会话中指向的 `OptiScaler.log`，在该窗口找 `F6 NR GPU partition:`、`R858 Reflex raw:`、`F6 source pacing:`。可用 `tools/runtime/Measure-F6PresentWindows.py` 指定 PID、提交及窗口复算源帧/Reflex 均值。HUD 等级为 6；该窗口 106/106 份报告均 `bridge_enriched=false nr_enriched=false`。缺的是与报告匹配的起点，不是没有 GPU 耗时；HUD 中标 `~` 的位置只用于看顺序，不得用作跨阶段计时或性能验收。
