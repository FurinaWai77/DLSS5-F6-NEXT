# 原图草坡离线夹具

输入是 2560×1600 的原神 NR 关闭截图，不是引擎 G-buffer。不生成草叶、树、人物或动态光照。截图里的纹理已经包含游戏原有的抗锯齿、光照和材质过滤，不能据此还原更早的渲染分辨率。

`render_nr_photo_planes.py` 把截图中三个明确的草地区域和一块岩石校正为纹理，映射到不同深度、不同坡度的台地和岩壁。用它检查近远视差和投影，不用平铺纹理评价游戏的原生细节。`source-patches.jpg` 标出取材位置；`plane-camera.mp4` 是没有 NR 的镜头预览。相机运动按静止、转镜、前进、前进同时转镜排列。

`render_nr_photo_native.py` 用于原像素远坡对照。草纹来自原始截图，不平铺、不重画。相机和几何都是近似值，仅基准姿态有逐像素真值；运动后的画面不是真实游戏的下一帧。

```powershell
python -B tools/tests/render_nr_photo_planes.py $originalPng $previewDirectory $newHostInputDirectory
python -B tools/tests/render_nr_photo_native.py --help
python -B -m unittest discover -s tools/tests -p 'test_nr_photo*.py'
```

每帧宿主输入由 `nr_photo_pack.py` 写为 RGBA16F（sRGB 码值）、R32F 反转设备深度、RG16F 当前到上一帧的像素运动。并排比较时保持源帧和 Look 不变，只改工作网格；同帧区分模型前颜色、当前帧 NR 合成及额外的呈现重构。`terrain-ids.u8` 只用于评分，不输入模型。分开报告静止和运动结果；八帧足够检查模型处理的阶段差异，不是长期闪烁、人物拖影或实机性能门禁。
