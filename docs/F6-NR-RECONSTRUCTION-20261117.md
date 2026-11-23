# NR重构(实验性)，2026-11-17

> 首版游戏反馈更新：用户报告崩铁转视角轻微闪烁，原神对比效果不佳，首版画质验收未通过。后续修订与新交付见 [移动细节修订](F6-NR-RECONSTRUCTION-MOTION-20261117.md)；以下首版合成测试与部署记录按历史时点理解。

入口：神经渲染 → 多帧NR复用 → NR重构(实验性)。默认关闭，不改安装配置。默认强度0.85、空间0.45、历史100ms、变化响应0.75，持久化到[DlssNr]的Reconstruction*字段。

## 实现

独立 `dlssnr_reconstruction.hlsli` 处理 `fresh NR - raw` 的有符号残差；原画不做空间模糊。当前3×3邻域由深度、原画色差和运动差限制；历史采用自身运动及严格四tap深度/原画结构检验，无邻物体运动借用。稳定的NR独有细线逐步退出空间平滑。峰值通道innovation方差控制历史裁剪与Antilag，场景突变快速退回当前结果。保留fresh alpha。

每个源帧完整运行模型，禁用旧跳帧/瓶颈复用的有效执行，关闭后恢复用户保存的旧设置。模式、参数、映射、颜色契约变更重新播种历史。缺失输入或断链返回fresh，不复用旧显示帧，不增CPU等待。复用既有queue/fence/Reset退休机制。

紧凑历史为两个残差/方差RGBA16F、两个原画/深度RGBA32F和一个融合RGBA16F，基础56B/工作像素；不分配旧稳定扩展pair。HDR固定场景域适配另有两张工作图和全尺寸compose。沿用512MiB实际分配预算，超过预算显示原因并保留fresh。CB保持256B，Vulkan原有ABI不变，实验开关不支持Vulkan。

合入并行ResolvedScene网格修正：仅在本帧model/unpack/resolve成功后允许压缩模型的普通UV历史，模型packed网格仍禁止取历史。重构首帧可做空间处理，HDR首帧亦compose。未接入NVIDIA RR API，不伪造法线/材质/粗糙度。

## 验证与证据

证据目录：`build/nr-reconstruction-20261117/`。生产HLSL函数WARP输出共13484检查通过，含实际连续输出回灌、FP16输出、独立随机噪声、稳定单像素线、突变、深度边缘、半像素重投影、缺输入与alpha。两个旧历史缺陷mutation均检出。FXC按薄入口分别编译同一生产算法，避免全入口优化耗时异常；完整入口另以实际DXIL和最终DLL覆盖。

- 独立随机噪声MSE比0.103093，即降低89.69%，均值偏差-0.0014907。
- 稳定单像素线对比0.119629 / 输入0.12，保留99.69%。
- 一致NR突变后第二源帧误差0.000800788。
- 同色异深度空间/半像素历史测试无超阈值串色。
- 物理NVIDIA设备10DE:28E0执行嵌入生产DXIL，连续40帧FP16实际读回，329检查通过；单通道闪烁收敛得到验证。
- 26个独立生命周期/场景域case通过，含压缩网格、模式切换、四项设置失效、HDR首帧及失败回退。

这些指标来自合成场景，不表示游戏效果已达标。实际游戏背景、人物遮挡、转视角、UI及NR+SR+FG组合仍由用户手动验收；新增耗时与延迟没有游戏GPU时间戳证据。完整shared回归显式跳过，定向suite与实际DLL宿主结果见回执。

## 来源与边界

参考SVGF (Schied et al., HPG 2017)的时空滤波思路、NVIDIA-RTX/NRD RELAX的history clamp/Antilag设计，以及NVIDIA Streamline DLSS-RR输入契约。此处针对NR残差自行实现，未照搬辐亮度滤波器，也不声称等价于光线重构。

- https://research.nvidia.com/publication/2017-07_spatiotemporal-variance-guided-filtering-real-time-reconstruction-path-traced
- https://github.com/NVIDIA-RTX/NRD
- https://github.com/NVIDIAGameWorks/Streamline/blob/main/docs/ProgrammingGuideDLSS_RR.md

## 交付状态

最终 **4B6D0AC32F2F715E9DC2223FE43142E647B32C4DFE6E700DA47CEB62401A9B62／33,337,856 B** 已原位部署既有local/F6-ASI；FileId与4条硬链接保持，5项即时安装配置SHA无变化，无.next。默认关闭，由用户在UI启用。

初版基于C90E8B52，部署前发现并行8AA915E5已上线，交付保留其19项源码/测试差异。共享源码采用三方差异集成，保留并行WIP；交付使用独立保存点，1935输入＋37静态库＋2生成头零漂移。源日期较早导致一次增量编译遗漏，已触发真实重编并以最终DLL重新跑全部宿主，未使用早期F329/4CA候选部署。

最终20/20实际DLL宿主覆盖：原生DX11 4回归、DX11→DX12 5组（含Source NR重构）、HDR on/off/compressed-on各1组、MI参数正常/partial/present/TAA两种factory共8组。HDR同90帧输入有87帧RGB变化，最大通道差0.019043，alpha及源图保持。压缩测试实际模型192×192替代224×224，并确认重构active/usable/published。

产物：`build/nr-reconstruction-20261117/artifact-verified/OptiScaler.dll`；源码保存点：`source-final/manifest.json`与`source-final/files/`；总回执`delivery-receipt.json`。实际游戏尚未加载验收，不声称性能改善。
