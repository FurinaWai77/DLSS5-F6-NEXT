# tools/shaders — Look 着色器再生成 recipe（已改路径守卫，未生成 shader）

`regenerate-look-shaders.py` 从旧根原样复制后，只改了**路径解析与守卫**，编译/反射/ABI/生成逻辑一字未动。

- 来源：`D:/DATA/Documents/ChatGPT/DLSS F5 NEXT/worktrees/r5-shader-tool-path/audit/r5-shader-tool-path-20261018/regenerate-look-shaders.py`（原 27,884 B / 522 行）
- 本次改动仅 4 处：`PROJECT` 推导、三个目标根常量、`--source/--evidence/--cleanup` 的帮助文字与守卫、新增 `require_output_dir()`。

## 它做什么

用 `dxc.exe` 把 `OptiScaler/shaders/dlssnr/precompile/dlssnr.hlsl` 编成 DXIL 与 SPIR-V，校验指令与 `Params` 偏移（`PARAMS_SIZE=312`、`MASK_OFFSET=308`、`gLook*` 240–308），再重写 `DlssNr_Shader.h` / `DlssNr_Shader_Vk.h` 两个内嵌头，前像备份到 `--cleanup`，证据写 `--evidence`。

## 现在的路径规则

| 项 | 规则 |
|---|---|
| `PROJECT` | `Path(__file__).resolve().parents[2]` —— 由脚本自身位置推导，不硬编码 checkout 路径 |
| `--source` | 必须**等于** `PROJECT/OptiScaler`（解析后），传旧根或任何其它树都被拒 |
| `--evidence` | 必须位于 `PROJECT/build/shaders/evidence` 之下，且是**新目录**；拒绝根本身、已存在目录 |
| `--cleanup` | 必须位于 `PROJECT/build/shaders/backups` 之下，且是**新目录**；拒绝根本身、已存在目录 |
| 其它 | 三个路径都要求绝对路径；evidence/cleanup 互不包含；其余校验（输入 hlsl/hlsli、dxc 及伴生 DLL、并发字节一致性）原样保留 |

## 当前示例命令（绝对路径）

```powershell
$root = (Get-Location).Path
python "$root\tools\shaders\regenerate-look-shaders.py" `
  --source   "$root\OptiScaler" `
  --evidence "$root\build\shaders\evidence\look-20261104-01" `
  --cleanup  "$root\build\shaders\backups\look-20261104-01"
```

## DXC 工具链

着色器再生成默认使用 `OptiScaler/shaders/shader_tools/dxc-home.txt` 指定的 `F6-ASI\Lib\Shader-Tools`。在同一目录保留同套 x64 便携版 DXC `1.9.2602.17` 的 `dxc.exe`、`dxcompiler.dll`、`dxil.dll` 和 `dxv.exe`。这四个文件不随 checkout 落盘，不要复制或链接回源码树、`build` 或临时目录。普通构建用已有着色器字节码，纯 FXC 脚本仍用原工具。

其它安装路径可在当前进程设置 `F6_DXC_HOME` 为完整套件的绝对目录。支持显式 `--dxc` / `-Dxc` 的脚本优先使用指定的绝对 `dxc.exe` 路径；需要 DXV 的脚本从同目录取 `dxv.exe`。缺件时停止，不搜索 `PATH` 或 SDK。已有显式 SDK 调用不受影响；只有验证过 DXIL、SPIR-V 及所需 DXV 的套件才可作为这些脚本的替代。

## 本次验证到哪一步（重要）

**只做了参数与语法验证，没有生成任何 shader**：

- `py_compile` 语法通过；`--help` 正常输出。
- 五条错误路径均按要求拒绝且**零写入**（`build/shaders` 目录根本没有被创建）：旧根 `--source`、`--evidence` 指向根本身、`--evidence` 越界、`--cleanup` 越界、相对路径。
- 未运行成功路径：它会**原地改写产品源码的两个内嵌头**并写备份；实际再生成后需要重新构建和验证。

脚本自带的 `status` 语义不变：成功也只到 `SHADERS_GENERATED_ONLY`（`targetedCompile/fullBuild/dllBuild = NOT_RUN`、`deployed=false`），不等于构建、部署或画面验收。

## 迁移取舍

只复制脚本，未复制同目录 `REPORT.md`、`__pycache__/`（证据/缓存）；未整合 `OptiScaler/shaders/shader_tools/*.bat`，本工具不依赖它们。

## 呈现域 Smooth SM6

共享 SM5 `Match` 的整数匹配和两个亚像素细化分支必须使用相同的当前窗口坐标，尤其在图像边缘。运行 `python -B tools/shaders/regenerate-optical-flow-match.py` 可用仓库 FXC 重新编译并验证内嵌字节；显式 `--write` 仅替换 `F5LowShaderBytecode.h` 里的 `OpticalFlow_Match` 数组，不重新生成其它着色器。

`regenerate-optical-flow-smooth.py --dxc <Windows SDK 10.0.26100.0 的 x64 dxc.exe>` 从现有 `OpticalFlow_Hlsl.h` / `Luma_Hlsl.h` 编译 `Smooth` (`cs_6_0`, `-O3`)，只更新 `OpticalFlow_Smooth_Dxil.h`；加 `--check` 重新编译并验证内嵌字节。默认 `OpticalFlowDx12::Init` 继续使用原 SM5 字节码；仅 `InitForFinishedPicture` 在确认 SM6 后选择新字节码。

`tools/tests/replay_nr_present_turn.py` 只在 D3D12 WARP 上运行：传入 `--capture`、`--scene`、`--labelled`、`--shader` 和 `--expect-shader-sha256`。默认生产模式直接绑定同帧 `GuideMotion` 与半分辨率 `Mask`；`--mode production-dump` 另存导引测量，`--mode ideal` 单独运行带已知运动的对照。离线分数、日志和 SHA256 收据写入 `build/nr-present-turn-warp/`，不是实机验收。

## 呈现域 Endpoint Cross SM6

运行 `pwsh -NoProfile -File OptiScaler/shaders/dlssnr/precompile/build_endpoint_cross.ps1`，编译并用 DXV 校验 `dlssnr_endpoint_cross.hlsl`，在 `build/nr-endpoint-cross-shaders/` 留下 DXIL，并更新 `dlssnr_endpoint_cross_Shader.h`。用 `pwsh -NoProfile -File tools/tests/Test-NrPresentFb16Dispatch.ps1 -Hardware` 定向验证 WARP 与物理 D3D12；离屏结果不代表实机验收。

单次 dispatch 使用同格式的 SDR 原画、鲜图和输出，读取光流一致性导引及上一帧 `RGBA16F` 端点载荷。端点载荷保存原画线性亮度、实际量化输出对应的低频亮度编辑、本帧有界修正和准入位，不保存旧 RGB。禁止位、无编辑位、原画不一致或强几何边缘均以当前鲜图为准；只对准入像素作线性亮度修正，alpha 始终沿用鲜图。
