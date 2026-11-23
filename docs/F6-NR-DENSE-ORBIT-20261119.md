# 密草第三人称环绕对照

产物：`build/nr-orbit-20261119/orbit-nr-before-after.mp4`（5 秒、30 fps、150 帧），同帧无损封面 `orbit-before-after.png`。左侧是 NR 关的 SR 输出；右侧是相同 SR 加上预设 A 与重构。两边均从实际宿主的 FP16 输出读回，没有用参考截图做贴图或套离线滤镜。截图提供的是构图和 Look 参考，不是配准帧。

镜头半径 3.65，朝向角色身高 1.02 处，竖直视场角 47°。角色原地不动，镜头匀速转 360°，草叶有独立风摆。近景草会遮挡人物和石块，远景树木可用于区分相机运动和局部草闪。固定种子生成 115,500 片草；按每像素中心的可见表面统计，全片平均 61.1%、最低 57.4% 是草。

## 本次回放

- 两个独立的 D3D11→D3D12 宿主进程，使用相同的颜色、反向深度和像素运动矢量，先以首帧零运动预热 16 帧。两份配置只有 NR 开关和各自的库／插件目录不同。
- `640×360` 每侧，80% 工作网格 `512×288`，压边后实际模型 `416×224`。第一层标准、A、皮肤 −1、自动遮罩开；中间调 1.36、高光 1.35、大尺度光照 1.31、细节 0.96、半径 0.25。
- `after/OptiScaler.log` 采样确认模型成功、预设和皮肤设置匹配、历史可用且记录了融合；关闭侧无模型记录。`replay.json` 记录了输入、库和两份完整输出的 SHA256；冻结 F6 标识 `059dd94ed3846312fa2dd8b3ab41c31bc207dfa05aa51c6a7257457980aff790`。
- 导出时逐帧检查 RGB 有限、非空白和两侧在显示域有区别，并解码核对视频帧数。MP4 供观看，像素分析应读 `before` 和 `after` 的 `grass-output.rgba16f`。这是 NR 开关的整体外观对照，不是同一次 Evaluate 的历史归因，也不能验证游戏中约 `1632×1024` 模型尺寸下的闪烁、拖影或帧耗。

## 复现

在仓库根的 **x64 VS 开发者 PowerShell** 执行。运行库目录应包含已验证的候选 DLL、三个 SDK DLL 及其 `OptiScaler.ini`。回放使用 NTFS 硬链接，宿主、运行库和输出须在同一卷。场景和两组回放使用新目录以保留旧证据。默认约需 1.1 GB 用于帧流。

```powershell
$out = 'build/nr-orbit-new'
$runtime = 'build/nr-surface-f6-20261119/delivery/wind-and-camera/candidate-reconstruction'
$env:PYTHONPATH = "$PWD/build/nr-orbit-deps"
python -m pip install --target $env:PYTHONPATH moderngl==5.12.0 numpy pillow imageio-ffmpeg
python tools/tests/render_nr_orbit.py "$out/scene"
cl /nologo /std:c++20 /utf-8 /EHsc /O2 /DNOMINMAX /IOptiScaler "/Fo$out/NrOrbitHost.obj" "/Fe$out/NrOrbitHost.exe" OptiScaler/inputs/taa/tests/NrOrbitHost.cpp /link d3d11.lib dxgi.lib d3dcompiler.lib user32.lib
python tools/tests/replay_nr_orbit.py --runtime $runtime --scene "$out/scene" --host "$out/NrOrbitHost.exe" --out $out
python tools/tests/compare_nr_orbit.py $out --scene "$out/scene"
```
