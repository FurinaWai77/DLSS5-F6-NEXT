# F6 的 HoYoShade 滤镜放在哪里

F6 优先从**游戏实际加载的 F6 DLL 同级目录**读取 `HoYoShade/`。随 F6 发布独立包时，让整个目录与 DLL 一起就位；如果从运行缓存或 ASI 目录加载，以实际加载位置为准。

已有 HoYoShade Hub 安装时，也可以复用启动器的滤镜库。DLL 旁没有独立滤镜包，且游戏的 `ReShade.ini` 没有指定搜索路径时，F6 会从已识别的 HoYoShade 核心旁查找 `reshade-shaders/Shaders/` 和 `reshade-shaders/Textures/`。这个默认路径只写入 F6 的临时运行配置。

## 在启动器下载和安装

1. 在 HoYoShade Hub 的「设置 → 管理」依次选择「安装HoYoShade框架」和「安装ReShade着色器和插件」。已经下载过的资源可以直接复用。
2. F6 安装包可调用启动器的 `install_opt_filters` 动作，令 `build` 指向已安装的 F6 构建 ID，并设 `source` 为 `launcher`。启动器会把核心、着色器和纹理装到该构建的 `HoYoShade/`，写入相对搜索路径，并在缺少时创建默认预设。没有配置这个动作的安装包可以按下方目录手动放置。

当前 F6 要求配套的 HoYoShade `ReShade64.dll`（`6.8.0.2155`，按文件 SHA256 匹配）。如果启动器下载了更新的核心，F6 目录内仍需使用配套的那一份。

## 核对运行目录

```text
F6 运行目录/
├─ OptiScaler.dll
└─ HoYoShade/
   ├─ ReShade64.dll
   ├─ ReShade.ini
   ├─ Presets/
   │  └─ BeforeSR-Default.ini
   └─ reshade-shaders/
      ├─ Shaders/     ← 滤镜和头文件
      └─ Textures/    ← 滤镜用的纹理
```

手动放置时，从启动器的 `HoYoShade/` 取 `ReShade64.dll`、`reshade-shaders/Shaders/` 和 `reshade-shaders/Textures/`，保留子目录、`.fxh` 头文件和纹理。使用 F6 配套的 `ReShade.ini` 和默认预设；启动器原来的 INI 可能写有本机绝对路径。下面是可随包移动的配置：

```ini
[GENERAL]
EffectSearchPaths=reshade-shaders/Shaders/**
TextureSearchPaths=reshade-shaders/Textures/**
PresetPath=Presets/BeforeSR-Default.ini
PreprocessorDefinitions=RESHADE_DEPTH_LINEARIZATION_FAR_PLANE=1000.0,RESHADE_DEPTH_INPUT_IS_UPSIDE_DOWN=0,RESHADE_DEPTH_INPUT_IS_REVERSED=1,RESHADE_DEPTH_INPUT_IS_LOGARITHMIC=0

[OVERLAY]
TutorialProgress=4
```

新建 `Presets/BeforeSR-Default.ini`，内容写一行 `Techniques=`，表示首次启动不自动启用滤镜。整组文件随 DLL 移动后无需改路径。

使用 iMMERSE MXAO 时，确认 `Shaders/iMMERSE/` 同时有 `MartysMods_MXAO.fx` 和 `MartysMods_LAUNCHPAD.fx`，并带上包内的头文件和纹理。缺少时从启动器下载对应的着色器包，或从 [iMMERSE 作者仓库](https://github.com/martymcmodding/iMMERSE) 获取。

## 在游戏里启用

保持启动器的独立 HoYoShade 和 OpenHoYoShade 注入关闭。从 `Insert → Pro → HoYoShade 滤镜` 选择「超分之前」，启用「由 F6 安排滤镜位置」，再点「加载全部滤镜」。使用 MXAO 时可以点「启用 iMMERSE MXAO」，它会一并启用 Launchpad。点「保存滤镜预设」后，个人设置保存在 `%LOCALAPPDATA%\OptiScaler\HoYoShade\<游戏程序名>\BeforeSR.ini`，下次启动优先读取。
