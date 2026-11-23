# F6 → Astra：全地图 4K 材质包与 DirectStorage（2026-11-22）

**任务：** 在 F6 的 MI 中加入按需加载的纯贴图入口和可选的 DirectStorage / GDeflate 后端。先用已下载的原神 Mini 包验证替换链，再用同一块地图、同一批真实 4K 替换纹理对比后台 DDS 和 DirectStorage 的画面、进图、走图卡顿和显存。目标是全地图物件都可以匹配替换，**不是把全地图纹理同时留在显存**。

**进度更新：** 已实现独立材质流、后台 DDS／PNG、分包排序和可选 DirectStorage。候选和离屏结果见[材质按需加载](F6-MI-TEXTURE-STREAM.md#候选与验证2026-11-22)。本机 DirectStorage 退回 DDS；未部署，实机画质、覆盖及性能待测。

**历史范围：** 下文保留最初评估时的证据与实施顺序，不替代[绝区零原包与 MI 性能交接](F6-MI-ASTRA-HANDOFF-20261121.md)。

## 已有输入：Texture++ Mini

- 本机包入口：`D:/DL/modtest/Texture++ Mini/Mini.ini`。只读核对得 **373 条唯一哈希，373 条 `this` 映射全部指向存在的 PNG**；其中 359 张 `2048×2048`，无 4K、DDS 或 GDDS。文件名全部为角色贴图，不覆盖地图物件。PNG 合计约 965 MiB；若全按 RGBA8 解码、只算 mip 0，约 5.64 GiB。这是理论大小，不是实测显存；足以验证不会整包预载。
- 原 INI 映射含 `match_priority = -1`，前部还通过 `[Present]` 调用 `ShaderFixes/help.ini` 做通知。首轮验证纯贴图入口能独立读到纹理映射、保留优先级语义，不执行通知脚本、不改原包。用户手动展示命中的角色，核对按需读取、缓存、关闭恢复以及同帧 SR 输入；不能据此验收地图覆盖率。
- DirectStorage 功能测试可先挑几张 Mini PNG，离线生成同一份带 mip 的 BC 纹理，再分别封为 DDS 和 GDeflate 流；两条路径比较同一批内容，**不拿 PNG 解码与 GDeflate 解压当等价对照**。后续再补一块有代表性的真实 4K 地图包做走图压力验证，不必等全量 4K 下载才开工。

## 为什么不是给预载器加一个扩展名

- 本机是 RTX 4060 Laptop（约 8 GiB 显存），`D:` 是 NVMe。一张 `4096×4096` BC7 纹理带完整 mip 链约 **21.3 MiB**，100 张约 **2.08 GiB**，还没算原贴图、游戏和 SR／NR／FG。GDeflate 压的是盘上数据；解压后仍是同样的 BC 纹理，显存占用不会因此下降。
- **DX11 MI**：[`GimiResources.h`](../OptiScaler/mods/gimi/GimiResources.h) 的 `PreloadLimits` 为单文件 256 MiB、整包 512 MiB；[`GimiResources.cpp`](../OptiScaler/mods/gimi/GimiResources.cpp) 会读入文件字节，再解析 DDS 或 PNG。`GimiRuntime.cpp` 的 `Present → ApplySelection → PrepareSelection → PreloadResources` 仍在 Present 调用内；释放捕获锁不等于后台加载。普通包的 `TextureOverride` 由已有着色器入口查询，**纯 `hash → texture` 映射不能当作现有换装包的自动入口**。
- **原生 DX12 ZZMI**：[`ZzmiMesh.cpp`](../OptiScaler/mods/zzmi/ZzmiMesh.cpp) 的 `MeshSession::Load` 在源 Present 读文件并建包，读入预算是 256 MiB；[`ZzmiMaterial.cpp`](../OptiScaler/mods/zzmi/ZzmiMaterial.cpp) 对 DDS 逐 mip 写 staging、提交复制，再由 [`ZzmiDx12.cpp`](../OptiScaler/mods/zzmi/ZzmiDx12.cpp) 轮询上传 fence。目前是已知网格／材质槽的换装路线，不是全地图纹理匹配。
- **实机线索，不是基线成绩**：原神 PID `81244` 的保存日志中，首次应用 MI 的外层 `interopPresent` 为 **1,892.600 ms**；里面还有其它路径，不能全算给 MI，也不是稳态帧耗时。日志：`D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/log/sessions/20261121-174018_YuanShen_81244/opti-configured-784CEF0274B47D8E-OptiScaler.log:1597`。

## 可吸收的上游设计

| 来源 | 吸收什么 | 不照搬什么 |
| --- | --- | --- |
| [原神桥 TextureLoader，固定 `cce7c97`](https://github.com/AizawaHikaru233/genshin_fsr_brigde/tree/cce7c97c5b646c426b19cbda2cc8f52aae2e2ab5/TextureLoader) | 纯贴图映射、同适配器的 D3D11／D3D12 共享纹理和 fence、按显存压力回收闲置贴图。 | 独立 DLL 和第二套 hook；`gdds_interop.cpp` 只写一个切片的 mip 0，而且加载调用会等 I/O 完成。上游 NVIDIA 默认同步并记录过丢贴图，不能把它当作本机的现成异步方案。 |
| [XXMI DirectStorage PR #59](https://github.com/SpectrumQT/XXMI-Libs-Package/pull/59) | 参考 GDDS 的单流／多流布局及能力探测。评估时 PR 仍未合并，本机 Rocket 的 XXMI 1.2.2.0 不因此获得该功能。 | 不替换 Rocket、不合入整个 PR；其同步 `LoadFromFile` 路线不满足走图流式加载。 |
| [Microsoft DirectStorage / GDeflate](https://github.com/microsoft/DirectStorage) | 以官方 SDK 为实现依据。核对 [`GetCompressionSupport`](https://learn.microsoft.com/windows/win32/dstorage/dstorage/nf-dstorage-idstoragequeue2-getcompressionsupport) 和[纹理子资源写入约束](https://learn.microsoft.com/windows/win32/dstorage/dstorage/ns-dstorage-dstorage_destination_multiple_subresources_range)。 | 不把 GDDS 当成标准 DDS，也不把普通 DDS 当成 GDeflate 数据。若采用第三方代码或随包分发 SDK runtime，记录固定版本、授权及来源。 |

## 实施顺序

1. **先核对真实包的输入。** Mini 用于验证映射语法和原纹理哈希匹配；拿到地图包后另核对其 DDS／GDDS 变体、mip、格式及是否需要离线转换。共享入口解析受支持的纯贴图映射（例如 `[TextureOverride] hash= / this=Resource`），沿用 MI 的包选择、命名空间和文件边界。采用 [`GimiIdentity.cpp`](../OptiScaler/mods/gimi/GimiIdentity.cpp) 的现有原纹理身份和真实源 SRV 观察，先证明目标角色或地图物件确实命中；哈希未知就保留原图，不按尺寸猜。只支持已验证的纹理与视图类型，不把混合换装包静默当成纯贴图包。
2. **做一个共享流式缓存，先让后台 DDS 成为对照。** 启用只解析索引，不读完整包内容；真实绑定首次命中才请求，重复命中合并，优先近期使用的资源。后台负责读盘和 CPU 解析；渲染热路径只查已发布的纹理，没就绪画原贴图，不等 I/O、不等满队列、不在绑定中同步解码。设备相关创建、发布和绑定恢复仍归实际后端，不能默认原 D3D11 设备或即时上下文能在 worker 跑。保持 sRGB／线性、BC 格式和完整 mip 语义，照顾跨 Draw 持续绑定及关闭后的原图恢复。首版以整张纹理为缓存单位，不引入虚拟纹理系统。
3. **在同一个缓存后接 DirectStorage。** 按需初始化有版本记录的 Windows runtime，使用实际游戏适配器的 LUID。原神 DX11：由同适配器 DX12 侧把 GDeflate 资源写进已验证可共享的目标，再在原 DX11 设备上消费 SRV；若共享能力不成立，走可用的 DDS 路径或保留原图。原生 DX12：后续复用相同排队、预算和完成模型，写本设备的目标纹理；不要假定 DX11 的哈希或绑定能直接搬到 DX12。真实文件若是单 mip 的旧 GDDS，可作兼容样本，**不算完整 mip 链验收**；完整 mip 版要能复现资产转换，按 SDK 的子资源、块边界和 copy footprints 校验。DirectStorage 队列在后台限量提交，官方文档确认[满队列时 `EnqueueRequest` 会阻塞](https://learn.microsoft.com/windows/win32/dstorage/dstorage/nf-dstorage-idstoragequeue-enqueuerequest)。有匹配 DDS 才能切该后备路径；不要把 `.gdds` 改名或误送 DDS 解码器。
4. **完成与退休用两套证据。** 请求结果成功、生产 fence 完成且在原设备上正确建立可见性后，才在源帧边界公开该纹理；迟到的旧请求不能覆盖新选择。停用／换包／淘汰后，旧视图、共享别名和纹理继续保留到实际消费者退休；DX12 还要保留已记录、可能重放的命令列表所持引用。上传完成不代表绘制结束。按实际适配器的 DXGI `Budget / CurrentUsage` 控制新入队，分别计缓存、尚在上传和待退休对象，给游戏与 SR／NR／FG 留余量。优先回收闲置资源；没有安全余量就延后请求或用原图，不扩大预算硬塞，也不用固定显存百分比代替进程实时预算。

## 验收与交付

- **离屏正确性**：用同源 BC5／BC7 等代表纹理产生 DDS 与 GDeflate 样本，至少验证 mip 0、低一级和尾 mip 的实际采样、颜色空间、正常替换与非目标绘制不变。另验慢读／队列饱和时仍画原图，加载中切换或关闭不接收旧请求，显存受压能退出且不提前释放，runtime 不可用时 DDS／原图仍工作。测试入口参考 [`Test-MiRaster.ps1`](../tools/tests/Test-MiRaster.ps1)、[`Test-ZzmiPhoenixMaterials.ps1`](../tools/tests/Test-ZzmiPhoenixMaterials.ps1)。WARP 可验语义，不能证明 GPU 解压和收益。
- **原神实机画面**：由用户手动进同一地图，比较未启用、后台 DDS 和 DirectStorage。对照替换命中的该源帧 **SR Evaluate 实际读入的颜色及输出**，不能只看 Present 画面。历史[上身替换记录](F6-MI-ROCKET-LIVE-20261119.md#sr-与-fg-的场景顶点流2026-11-20)只表明有替换提交早于 SR，不能证明所有贴图、深度或运动链均已正确。
- **实机性能**：固定 DLL／桥 SHA、适配器／驱动、分辨率、材质内容与 mip、相机路线和 SR／NR／FG 设置。冷进图、已热缓存与移动穿越分开测，记录源帧 P50/P95/P99、首批贴图出现时间、GPU 解压／复制及 GPU 排队、CPU hook 和真实等待、显存峰值、命中及重载。记录 `GetCompressionSupport` 返回的 GPU 优化／GPU 通用／CPU 回退及请求结果；不能把 DLL 加载成功或队列选择当成已测得的 GPU 加速。验收优先看走图尖峰和显存，不用总 FPS 替代。没有真实材质包或可复测地图时，报告离屏结果和缺失项，不宣称全地图通过。
- **保持 F6 边界**：不动外部原神 FSR 桥、不替换 Rocket、不叠一套全局纹理 hook，不影响现有 GIMI／SRMI／ZZMI 换装和 SR／NR／FG。两条 Vulkan 后端保留；本任务不承诺 Vulkan DirectStorage，公共接口改动须兼顾现有后端。构建用 [`build.ps1`](../build.ps1)，运行证据用 [`Get-F6RunEvidence.ps1`](../tools/runtime/Get-F6RunEvidence.ps1)。交付注明冻结候选路径、完整 SHA256、当前在位基线及未验收项；如需部署按 `AGENTS.md` 交指定部署会话原位覆盖，不改启动器选择、配置或游戏进程。
