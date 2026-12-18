# F6 内置 HDR10 · 原神 / DLSSG（sm86） / XeFG

本包是给已有 F6 运行目录使用的 Windows x64 更新。使用公开版 F6 的 DX11→DX12 桥，在游戏画面完成合成后、帧生成读取呈现颜色前，直接把原有的一次跨 API 拷贝换成一次全屏绘制。来自游戏的 8 位 SDR 画面经过调色、高光扩展和可选输出 LUT，最终以 R10G10B10A2、BT.2020、ST 2084 PQ 送入 DX12 呈现端。

**已在两块 GPU 和 WARP 上回读像素，并在 RTX 3060 Laptop 上通过 Intel XeFG 2× 隐藏窗口测试；在 RTX 5080 上实际游戏验证了 DLSSG + dlssg_for_sm86 路线。实际游戏长时间运行、实体 HDR 面板和完整 SR / NR / FuFu 组合仍需验收。**

## 路线与性能

- **推荐保留原 F6 帧生成链**：`FGOutput = DLSSG`，由 `dlssg_for_sm86` 保持 DLSSG 宿主并运行自己的 XeSS-FG 模型。F6 在插帧读取呈现颜色前完成 HDR；F6 自身不新增呈现队列或额外帧。
- 旧交付要求 `FGOutput = XeFG` 且 NR 处于场景超分输出（SourceOutput），会强制走 OptiScaler 自带的 XeFG（`libxess_fg.dll`，本机 SDK 最大插 1 帧，即 2×）。该路线在 4K 下 GPU 利用率明显偏低，帧生成效率不如原 `DLSSG + sm86` 链。
- 本版接受 `DLSSG` 与 `XeFG` 两种帧生成输出，不再要求 NR 处于 SourceOutput；`[DlssNr] Enabled` 必须为关（F6 HDR 与 NR HDR 互斥）。
- `F6-HDR.ini` 的 `Enabled` 现在既可由文件控制，也可在游戏内 `NR → HDR` 页面调整。菜单中的亮度/调色项实时生效并写回文件；启用状态切换需要重启游戏（首次创建或销毁 HDR 呈现端）。
- `ToneMapUINits` 仍只在已有可用 UI 遮罩时生效。

## 一次试用

1. 先确认原版 F6 在 SDR 下可工作。保留原运行目录，在一个独立副本上试用。需要原神 FSR → NGX 外部桥、DLSS SR 依赖、按需启用的 NR 模型、现有 FuFu 接入和 MSVC x64 运行库。保留原有目录结构和依赖路径。游戏里沿用桥要求的 FSR 抗锯齿。
2. 退出游戏再操作。把发布包 `runtime` 内的 `OptiScaler.dll` 和 `F6Mod.asi` 按原来的加载方式作为一对更新。将 `F6-HDR.ini` 放到**实际加载的 OptiScaler 模块所在目录**。原始 addon 保留在原压缩包。使用内置模式期间，在对应的 ReShade 配置中停用 `renodx-genshin.addon64`，避免两个 HDR 处理器同时运行。不要再强制外置 ReShade 接管 DX12 最终呈现。
3. 以自己原来的 UTF-8 配置生成一份独立配置（不修改输入文件，不覆盖已有输出）：

```powershell
pwsh -NoProfile -File .\New-F6HdrProfile.ps1 -InputIni "D:\F6\OptiScaler.ini" -OutputDir "D:\F6\trial"
```

脚本保留原 `DLSSG` 倍率，把 `FrameGen` 设为 `Enabled=true`、`External=false`、`FGInput=Upscaler`、`FGOutput=DLSSG`，把 `DlssNr.Enabled` 设为 `false`，并保留原有 NR 位置、模型、纹理、输入 LUT、热键和依赖路径。需要改倍率时可加 `-Multiplier 2` 或 `-Multiplier 4`（映射到 `[DLSSG] InterpolationCount`）。脚本只写 `profile/OptiScaler.ini`；若原配置由启动器管理，请按下一节手工设定或在启动器中对应位置修改。启动器可能在下次启动覆盖手工配置。
4. 把生成的 `OptiScaler.ini` 用作试用副本的配置；保持 `F6-HDR.ini` 中 `Enabled=1`。在 Windows 的 **Settings → System → Display → HDR** 中确认目标显示器的 **Use HDR** 已开启。以无边框窗口启动；桌面未开启 HDR 时，内置阶段会在 10 位交换链里输出 SDR。修改配置后重启游戏生效。
5. 游戏内按 **Insert** 打开 OptiScaler 菜单，进入 **NR → HDR**，使用新增的 **F6 内置 HDR10** 分区。滑块实时生效；可直接拖动、按住 Ctrl 微调，或点击数值输入。启用/关闭 F6 HDR 需要保存，部分切换需要重启游戏。
6. 查看本次 F6 日志。先找 `F6 HDR prepared`（应包含 `fg=DLSSG` 或 `fg=XeFG`），再看 `F6 HDR output`。只有 `transfer=PQ/BT.2020` 表示该呈现端选中了 PQ。再核对 DLSSG（原 sm86 链）或 XeFG 的实际输出记录，分别确认 SR、FG、NR 和模组生效。配置值只能说明发出了请求。

## 需要手工设定时

下表给出脚本设置的关键选项。保留启动器中的模型、纹理、输入 LUT、热键和依赖路径。

| OptiScaler.ini 分区 | 取值 |
|---|---|
| Upscalers | Dx11Upscaler = dlss_12 |
| FrameGen | Enabled = true，External = false，FGInput = Upscaler，FGOutput = DLSSG（推荐；也接受 XeFG） |
| DlssNr | Enabled = false（F6 HDR 激活条件）；ColourEncoding = auto |
| DlssNr | 原 NR 位置保持原样（本机为 FinishedPicture = true、GenshinPresentPipeline = false）；不再要求 SourceOutput |
| DlssNr | NativeMotion = false，RunBeforeSR = false，DeferredDLSS = false，LegacyGenshinScene = false |
| HDR | ForceHDR = false，SkipColorSpace = false |
| InitFlags | HDR = auto |
| F6HDR | Enabled = 1，其余亮度/调色项见下文 |

仅对 `YuanShen.exe`、`GenshinImpact.exe` 且输入为 RGBA8/BGRA8 的上述路线启用。`dlssg_for_sm86` 的 `MaxGeneratedFrames` 决定原链的上限（本机为 3，即最多 4×）；OptiScaler 的 XeFG 上限由 Intel SDK 决定（本机测试为 2×）。不要把 `FGOutput` 强制改成 `XeFG` 来"提高兼容性"：那会绕过原 sm86 优化链，反而降低帧率。

## 菜单设置

`NR → HDR → F6 内置 HDR10` 提供与 RenoDX 重叠的开关与滑条。数值与 `F6-HDR.ini` 的 `[F6HDR]` 一一对应；修改实时生效并自动写回文件。

| 分组 | 选项（F6-HDR.ini 键） | 范围 / 默认 |
|---|---|---|
| 启用 | Enabled | 开 / 关；与 NR HDR 互斥 |
| 色调映射 | ToneMapPeakNits | 100–10000 nits / 1000 |
| 色调映射 | ToneMapGameNits | 40–峰值 / 500 |
| 色调映射 | NativeFilmicStrength | 0–100 / 100 |
| 场景调整 | LUTStrength | 0–100 / 100 |
| 自定义色彩调整 | ColorGradeStrength | 0–100 / 100 |
| 自定义色彩调整 | ColorGradeExposure | 0.25–4.00 / 1.10 |
| 自定义色彩调整 | ColorGradeHighlights | 10–100 / 55 |
| 自定义色彩调整 | ColorGradeShadows | 10–100 / 50 |
| 自定义色彩调整 | ColorGradeContrast | 25–75 / 50 |
| 自定义色彩调整 | ColorGradeContrastHighlights | 70–130 / 90 |
| 自定义色彩调整 | ColorGradeContrastShadows | 70–130 / 90 |
| 自定义色彩调整 | ColorGradeSaturation | 0–100 / 50 |
| 自定义色彩调整 | ColorGradeBlowout | 0–100 / 0 |
| 伽马 | SceneGamma / UIGamma | 1.8–2.6 / 2.2 |
| 界面 | ToneMapUINits | 40–峰值 / 300 |

每个滑条旁有单项重置，“重置全部”恢复交付默认值。状态行显示：已生效（R10 / PQ / BT.2020）、呈现端已创建但输出 SDR、已保存待重启、未启用或 NR HDR 接管。重置与启用切换不会修改 NR 位置或 FG 倍率。

本模块只暴露 F6 着色器实际实现的、RenoDX 也覆盖的键；不包含 `ToneMapType`、`ToneMapScaling`（RenoDRT / PsychoV）、`BloomStrengthV2`、`ColorGradeAdaptationContrast`、`ColorGradeHighlightSaturation`、`ColorGradeHueCorrection`、`ColorGradeSaturationCorrection`、`ColorGradeHueShift`、视频 HDR 项和 `DumpLUTShaders`。F6 的算法不是私有 RenoDRT，因此不能承诺与 RenoDX 逐项一致；只保证上述 16 项的数值语义与可调范围一致。

## NR HDR 与 F6 HDR 互斥

- **开启 NR 时**：`DlssNr.Enabled` 为真，F6 HDR 自动失活。菜单里 F6 HDR 开关灰显并显示“NR 已开启，正在使用 NR HDR”。若之前 F6 HDR 正在运行，页面会提示保存并重启；保存后 `F6-HDR.ini` 写入 `Enabled=0`，下次启动完全走原 NR HDR 链路。
- **启动时两者都为开**：F6 初始化会按 NR 优先自动把 `F6-HDR.ini` 的 `Enabled` 写为 0，避免同一帧双重色调映射。
- **关闭 NR 后**：F6 HDR 不会自动重新开启；在 `F6 内置 HDR10` 分区打开开关，保存并重启即可恢复。若只是重启前临时关闭 NR，F6 HDR 在本次会话仍显示为关闭，需重新启用。
- 仅保存 NR 勾选而未点“保存设置”时，NR 与 F6 HDR 的文件状态都不会改变；这与 OptiScaler 其他设置一致。切回 NR HDR 后，原先的 NR 位置、模型与 LUT 设置保持不变。

## 亮度和调色

`F6-HDR.ini` 使用独立的 `[F6HDR]` 段。提供的数值参考附件中的目标设备示例，未按本机显示器校准。菜单与文件对应关系见上一节。

| 选项 | 初值 | 作用 |
|---|---:|---|
| Enabled | 1 | 0 或移除配置可恢复 SDR 呈现（重启后完全恢复原拷贝路径） |
| ToneMapPeakNits | 1000 | 按面板实际峰值填写，范围 100–10000 尼特 |
| ToneMapGameNits | 500 | SDR 线性亮度基准，建议每次调整 25 尼特 |
| ToneMapUINits | 300 | 有当前帧 UI 遮罩时的 UI 白点。两个白点都应在 40 和面板峰值之间 |
| SceneGamma / UIGamma | 2.2 | 直接填写 1.8–2.6 的指数 |
| NativeFilmicStrength | 100 | 0–100 控制从基准向峰值扩展高光的幅度 |
| ColorGradeStrength / ColorGradeExposure | 100 / 1.10 | 总调色权重 0–100，曝光增益 0.25–4 |
| ColorGradeHighlights / ColorGradeShadows | 55 / 50 | 高、低亮度区域增益，10–100，50 为中性 |
| ColorGradeContrast | 50 | 中灰对比度，25–75 |
| ColorGradeContrastHighlights / ColorGradeContrastShadows | 90 / 90 | 中灰两侧曲线指数比例，70–130，100 为中性 |
| ColorGradeSaturation / ColorGradeBlowout | 50 / 0 | 饱和度 0–100，50 为中性。高光向白色过渡的比例 0–100 |
| LUTStrength | 100 | 输出 LUT 权重 0–100。0 完全关闭 |

输出 LUT 可选。把 `F6-HDR.cube` 放在 HDR 配置同目录，使用 2–65 阶标准三维表，红通道变化最快，输入域 [0,1]。以峰值归一化的 BT.709、gamma 2.2 作为输入和输出，三线性采样后转为 BT.2020 PQ。解析失败会记录日志并跳过此表。原来的 `[DlssNr] LutFile` 仍只作用于 NR 输入。

本实现从合成后的 SDR 像素推算高光，采用最大通道曲线。未加载 LUT 时保留黑点，高光强度为 100 时，最高的白色像素会到达设定峰值。按随包配置，8 位中性灰 128 对应约 120 尼特，224 对应约 536 尼特，255 对应约 1000 尼特。这些是输出信号的目标值，显示器还可能自行映射。已经被游戏压成同一白色的细节无法还原。它不能逐像素复刻私有 RenoDRT、PsychoV、游戏内部泛光或视频识别。原 addon 的三个预设和 F8 面板不会随本模块加载。

UI 白点需已有可用的 `[DrawUiMask]`，包括 Enabled、NR 或 Filters 订阅、与游戏版本匹配的 Rules。上游原神示例没有提供规则。当前上游只对匹配的 RGBA8 末尾绘制生成差分遮罩。缺失或不匹配时整幅画面采用场景曲线，纯白菜单可能过亮，可先降低 NativeFilmicStrength。F6 自身叠加层沿用上游的 PQ 样式处理。视频随合成画面处理。

F6 HDR 生效时，DLSSG 与 XeFG 的独立 HUDless / UI 输入会被拒绝，插帧改为对包含 UI 的完整 HDR 合成画面做插值。这些独立输入仍是游戏原始的 8 位 SDR 资源，不能与 R10 PQ 主画面直接混用。这样可避免生成帧与真实帧的亮度/色彩不一致，但插帧中的 UI 不是独立合成，快速移动的 HUD 可能与传统 UI 合成路径略有差别。

## 排查与回退

- 没有 `F6 HDR prepared` 时，核对实际加载模块、同目录配置、游戏名称、FG 输出（`DLSSG` 或 `XeFG`）、FG 输入和 NR 是否关闭。出现 `F6 HDR bypass` 时按日志的 `valid`、`fg`、`input`、`nr`、`NRencoding`、`addon` 和 `source` 核对原因。
- 出现 `desktopHDR=false` 时核对游戏所在的显示器。桌面状态每约两秒复核一次，移动窗口或切换显示模式后可稍等再查看日志。若桌面已开、输出仍为 SDR，请检查传输声明是否受支持和当前配置。
- **帧率偏低、GPU 利用率低**：先确认 `FrameGen.FGOutput` 不是被改成 `XeFG`。原 F6 的 `DLSSG + dlssg_for_sm86` 链是本机优化路线；`sm86` 日志中的 `xefg_context` 应显示 `R10G10B10A2_UNORM`（HDR 开启）并持续有实际输出。若使用 XeFG，则受 SDK 2× 上限和 OptiScaler 自身呈现路径限制。
- **F6 HDR 不生效**：菜单显示“NR 已开启”时先关 NR；显示“需要重启”时保存并重启；显示“输出 SDR”时确认 Windows HDR 和显示器。F6 HDR 只对 `YuanShen.exe` / `GenshinImpact.exe` 的 RGBA8/BGRA8 DX11→DX12 路线启用。
- 关闭增强时在菜单关闭开关并保存（写入 `Enabled=0`），或直接编辑 `F6-HDR.ini` 后重启。需要完全回到 SDR 拷贝路径时重启游戏，让桥不再创建 HDR 呈现端。完整回退时换回原来整套运行目录和对应配置。不要混用不同版本的 DLL 与 ASI。即便保留原版 addon，恢复之前出现冲突的组合仍可能重现原来的黑屏。
- 真实验收建议分别检查 2×/4×（按原 DLSSG 设置）、NR 开关、明暗场景、高亮 HUD、过场、窗口缩放、切换显示器及退出重进。记录本次实际加载的文件哈希、传输声明和 DLSSG/XeFG 实际输出，再对照画面是否有黑屏、发灰、闪烁或峰值削顶。

## 源码和复测

基于 [DLSS5-F6-NEXT 的 cefba785](https://github.com/thx114/DLSS5-F6-NEXT/tree/cefba785f292e1040322856999aeaaf88f99e845)，F6 内置 HDR10 在 `codex/f6-rewrite` 分支继续维护；用户可见的改动包括 HDR 阶段、`DLSSG + sm86` 路线、`NR → HDR` 菜单和 NR HDR 互斥。完整源码以该分支为准。上游公开版本本身不包含本 HDR 阶段。

使用 Windows x64、PowerShell 7、VS 2022 C++ Build Tools、MSVC 14.44.35207、Windows SDK 10.0.26100.0 和 FXC。在路径较短的目录解压源码，从源码根目录运行以下命令。两个模块输出到 `build/release/out`，脚本会生成带 UTC 时间的版本头，各次构建的文件哈希可能不同。可以用 `-Kit` 和 `-Toolset` 指定 SDK 和 MSVC 版本目录。

```powershell
pwsh -NoProfile -File .\tools\hdr\Build-F6Hdr.ps1 -RecompileShaders
```

在已加载 x64 编译环境的 Developer PowerShell 中复测。第一条运行配置、LUT 与 WARP 测试。第二条另测 DXGI 适配器 0 和 1，并在 NVIDIA 设备上执行 XeFG 测试。请按设备数量调整索引，XeSS 路径指向含 Intel 签名的 `libxell.dll` 和 `libxess_fg.dll` 的目录。仅在运行第二条命令时需要这些 DLL。

```powershell
& .\tools\hdr\Test-F6Hdr.ps1
& .\tools\hdr\Test-F6Hdr.ps1 -Adapters 0,1 -XeSSBin 'D:\XeSS\bin'
```

各项测试直接编译使用生产代码中的颜色转换、资源与呈现辅助函数。它们没有把发布的 DLL 加载进游戏。隐藏窗口主动声明 PQ 用于验证 DXGI 与 SDK 接口，实际模块会先检查桌面 HDR。SDK 测试用合成图像、深度和运动向量，逐帧等待以便核验状态，不能用来推断游戏延迟。
