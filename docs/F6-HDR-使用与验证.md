# F6 内置 HDR10 · 原神 / XeFG

本包是给已有 F6 运行目录使用的 Windows x64 更新。使用公开版 F6 的 DX11→DX12 桥，在游戏画面完成合成后、XeFG 读取呈现颜色前，直接把原有的一次跨 API 拷贝换成一次全屏绘制。来自游戏的 8 位 SDR 画面经过调色、高光扩展和可选输出 LUT，最终以 R10G10B10A2、BT.2020、ST 2084 PQ 送入 DX12 呈现端。

**已在两块 GPU 和 WARP 上回读像素，并在 RTX 3060 Laptop 上通过 Intel XeFG 2× 隐藏窗口测试。实际游戏、实体 HDR 面板、完整 SR / NR / FuFu 组合仍需验证。** 本次没有改动任何现有游戏目录、启动器设置或系统显示设置。

## 一次试用

1. 先确认原版 F6 在 SDR 下可工作。保留原运行目录，在一个独立副本上试用。需要原神 FSR → NGX 外部桥、DLSS SR 依赖、按需启用的 NR 模型、兼容的 Intel XeSS-FG 及 XeLL 运行库、现有 FuFu 接入和 MSVC x64 运行库。保留原有目录结构和依赖路径。游戏里沿用桥要求的 FSR 抗锯齿。
2. 退出游戏再操作。把发布包 `runtime` 内的 `OptiScaler.dll` 和 `F6Mod.asi` 按原来的加载方式作为一对更新。将 `F6-HDR.ini` 放到**实际加载的 OptiScaler 模块所在目录**。原始 addon 保留在原压缩包。使用内置模式期间，在对应的 ReShade 配置中停用 `renodx-genshin.addon64`，避免两个 HDR 处理器同时运行。不要再强制外置 ReShade 接管 DX12 最终呈现。
3. 从发布包解压目录打开 PowerShell，用下面的命令从自己原来的 UTF-8 配置生成一份独立配置。请把示例路径换成原文件路径。脚本不编辑输入文件，也不覆盖已有输出。生成的 `profile/OptiScaler.ini` 供试用副本使用。若原配置由启动器管理，可直接按下一节在启动器对应配置中设定。游戏、启动器可能在下次启动覆盖手工配置。

```powershell
pwsh -NoProfile -File .\New-F6HdrProfile.ps1 -InputIni "D:\F6\OptiScaler.ini" -Multiplier 2
```

4. 把生成的 `profile/OptiScaler.ini` 用作试用副本的配置。在 Windows 的 **Settings → System → Display → HDR** 中确认目标显示器的 **Use HDR** 已开启。以无边框窗口启动。桌面未开启 HDR 时，内置阶段会在 10 位交换链里输出 SDR。修改文件后重启游戏生效。
5. 查看本次 F6 日志。先找 `F6 HDR prepared`，再看 `F6 HDR output`。只有 `transfer=PQ/BT.2020` 表示该呈现端选中了 PQ。观察 XeFG 状态里是否有 SDK 的实际输出记录，分别确认 SR、NR 和模组生效。配置值只能说明发出了请求。

## 需要手工设定时

下表给出脚本设置的关键选项。保留启动器中的模型、纹理、输入 LUT、热键和依赖路径。脚本保留原有的 `[DlssNr] Enabled`，是否启用 NR 取决于已有环境。

| OptiScaler.ini 分区 | 取值 |
|---|---|
| Upscalers | Dx11Upscaler = dlss_12 |
| FrameGen | Enabled = true，External = false，FGInput = Upscaler，FGOutput = XeFG |
| XeFG | InterpolationCount = 1，UIComposition = false |
| DlssNr | GenshinPresentPipeline = true，FinishedPicture = false，NativeMotion = false，ColourEncoding = auto |
| DlssNr | RunBeforeSR = false，DeferredDLSS = false，LegacyGenshinScene = false |
| HDR | ForceHDR = false，SkipColorSpace = false |
| InitFlags | HDR = auto |
| fakenvapi | ForceXeLL = false |

仅对 `YuanShen.exe`、`GenshinImpact.exe` 且输入为 RGBA8/BGRA8 的上述路线启用。公开仓库的原神示例默认选用 DLSSG 和 FinishedPicture，直接添加 HDR 文件会让新功能跳过。请在启动前选好 NR 位置。运行中切换到其他 NR 位置会让 HDR 退回 SDR，新的呈现链路需要重启才能完整切换。

2× 代表每帧插入 1 帧。4× 请求用 `-Multiplier 4` 或 `InterpolationCount = 3`，仅在 SDK 的 `maxSupportedInterpolations` 至少为 3 时才可能实现。本机上限是 1。

## 亮度和调色

`F6-HDR.ini` 使用独立的 `[F6HDR]` 段。提供的数值参考附件中的目标设备示例，未按本机显示器校准。

| 选项 | 初值 | 作用 |
|---|---:|---|
| Enabled | 1 | 0 或移除配置可恢复原版拷贝路径 |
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

本实现从合成后的 SDR 像素推算高光，采用最大通道曲线。未加载 LUT 时保留黑点，高光强度为 100 时，最高的白色像素会到达设定峰值。按随包配置，8 位中性灰 128 对应约 120 尼特，224 对应约 536 尼特，255 对应 1000 尼特。这些是输出信号的目标值，显示器还可能自行映射。已经被游戏压成同一白色的细节无法还原。它不能逐像素复刻私有 RenoDRT、PsychoV、游戏内部泛光或视频识别。原 addon 的三个预设和 F8 面板不会随本模块加载。

UI 白点需已有可用的 `[DrawUiMask]`，包括 Enabled、NR 或 Filters 订阅、与游戏版本匹配的 Rules。上游原神示例没有提供规则。当前上游只对匹配的 RGBA8 末尾绘制生成差分遮罩。缺失或不匹配时整幅画面采用场景曲线，纯白菜单可能过亮，可先降低 NativeFilmicStrength。F6 自身叠加层沿用上游的 PQ 样式处理。视频随合成画面处理。

## 排查与回退

- 没有 `F6 HDR prepared` 时，核对实际加载模块、同目录配置、游戏名称、FG 输入输出与当前 NR 位置。出现 `F6 HDR bypass` 时按日志核对配置合法性、原生 HDR 开关和原 addon 是否仍加载。
- 出现 `desktopHDR=false` 时核对游戏所在的显示器。桌面状态每约两秒复核一次，移动窗口或切换显示模式后可稍等再查看日志。若桌面已开、输出仍为 SDR，请检查传输声明是否受支持和当前配置。
- 关闭增强时将 `Enabled=0` 并重启。完整回退时换回原来整套运行目录和对应配置。不要混用不同版本的 DLL 与 ASI。即便保留原版 addon，恢复之前出现冲突的组合仍可能重现原来的黑屏。
- 真实验收建议分别检查无插帧和 2×、NR 开关、明暗场景、高亮 HUD、过场、窗口缩放、切换显示器及退出重进。记录本次实际加载的文件哈希、传输声明和 SDK 输出，再对照画面是否有黑屏、发灰、闪烁或峰值削顶。

## 源码和复测

基于 [DLSS5-F6-NEXT 的 cefba785](https://github.com/thx114/DLSS5-F6-NEXT/tree/cefba785f292e1040322856999aeaaf88f99e845)，本地修改标识为 `cefba785-hdr1`。完整源码包已经包含修改。独立补丁用于同一提交的干净检出，在仓库根目录依次运行 `git apply --check F6-HDR10.patch` 和 `git apply F6-HDR10.patch`。请保留补丁的原始换行。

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
