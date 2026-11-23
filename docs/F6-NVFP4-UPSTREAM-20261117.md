# F6 NVFP4 上游同步（2026-11-17）

已在共享 F6 源码接入 wilsjo2 v0.9.0 的三种 NVFP4 模型，隔离 Release x64 和最终同一 DLL 的六项宿主检查通过。**本线未部署。RTX 50 正向执行、实际游戏加载、画面和性能尚未验收。** F6 主开发会话负责在最新完整保存点集成和部署；不能用本候选的整个隔离目录覆盖其后续修改。

## 固定来源与模型含义

- 上游：[wilsjo2/OptiScaler-DLSSNR-PreSR-Multipass v0.9.0](https://github.com/wilsjo2/OptiScaler-DLSSNR-PreSR-Multipass/releases/tag/v0.9.0)，commit `4016cd4b08903cd4d658840620ba52c1580a98ec`，prerelease 发布于 `2026-11-17T10:22:06Z`。默认 main 的 `6125a75b` 不是这份发布源码。
- 导入 `standalone/NrCapture/nvfp4/{NrFfnV2,NrSwin4,NrNet4}.{cpp,h}`，在 F6 NR 模块内组织；不导入独立采集程序、pass borrowing 或上游 OptiScaler DLL。
- 标准包 SHA256：`0E95E7FCD278E1FD97460D3C1C12DE6F2F85CB83CDF94D1DD4C6F8EDDE7CAFA5`。只提取 `OptiScaler/nvfp4`：92 文件、306,593,493 字节。下载 API、源码归档和发布包保存在 `build/reference/wils-v0.9.0/`。

| 菜单模型 | 保存的 Preset | 训练权重集 | 每个 F6 外层的执行 |
|---|---:|---:|---|
| Original - NVFP4 | 4 | 1 | 一次完整模型 |
| NVFP4 2xPass-in-one | 16 | 13 | 一次融合模型 |
| NVFP4 3xPass-in-one | 15 | 12 | 一次融合模型 |

只有传给 NGX 的创建预设映射为 1。配置、feature 重建键和历史键保留原始模型 ID；模型切换能重建并失效旧历史。既有每层 profiles 继续生效，未改变外层数量、用户 Look 或旧 FFN 混合精度 `Precision=4` 的保存值。没有据此声明同步了上游独立程序的全部功能或性能实验。

## F6 适配与修订

- NVAPI 的两条 query 路由均接入 Net→Swin→FFN 包装，再进入旧混合精度包装及真实驱动。仅请求 NVFP4 的 NR evaluation 开启新内核，并强制该层完整 ViT；其他 evaluation 保持空闲透传。
- 发布包只带 trained/numbered 权重，源加载器却要求基础 `*.bin`。`NrAssetLayout.h` 在基础文件缺失时以训练权重校验同布局 manifest；各层仍分别验证所选 set，不能借另一个模型的权重通过。真实三层生产加载器已验证 set 1/12/13。
- 使用结构化执行快照，移除解析状态文本的判断。Split、ViT、Swin、FFN 都须实际有对应工作；网络部分透传、Swin 序列失配、FFN 任意阶段失败及缺资产均拒绝整次 NVFP4 结果。不能仅凭前面一部分成功、NGX 返回成功或菜单选择认定模型运行。
- NVFP4 后续层未准备好、任一 evaluation 或两处 interpass clamp 失败时，不显示普通模型前缀，也不发布完整模型历史；原图保留。明确拒绝 D3D12 驱动代理与原生 Vulkan 的 NVFP4 请求，普通 Vulkan 保持；Vulkan-w-DX12 使用公共 DX12 入口。
- 共用 NR recording registry 证明实际消费者退休后才释放模型资源。另为各私有上传保存自身 queue/fence，Net 按家族保存；超时、Signal 失败或重新 Enable 不能用主模型 fence 丢弃未完成上传资源。
- 菜单使用显式稀疏值映射，旧未知值保持显示，不在绘制时重写配置。工程登记新源；三种现有编译配置统一 `/utf-8`，修正隔离构建中无 BOM UTF-8 菜单源码的 C2001，而未编辑并行会话的 `menu_common.cpp`。
- `Install-F6Nvfp4Assets.ps1` 校验固定完整包后只安装权重目录。`Test-Nvfp4Assets.ps1` 编译真实生产加载器；公共测试登记选择及私有上传生命周期套件。TAA 宿主现在实际写入请求 Preset，正向 NVFP4 必须带模型像素输入并检查运行标志。

更详细的导入边界在 `OptiScaler/dlssnr/nvfp4/UPSTREAM.md`。

## 构建与验证

证据根：`build/upstream-wils-nvfp4-20261117/`。

最终隔离 DLL：`isolated/build/out/OptiScaler.dll`，**33,646,592 字节**，SHA256 **`AA0C1702E9F2B5EF4EF97C83CD509B42FB96DEC919E829B30F40B7B9C0B50FB2`**，mtime UTC `2026-11-17T15:25:59.4483457Z`。`build.log` 记录 MSBuild exit 0；全产品构建覆盖现有 DX11、DX12、互操作及 Vulkan 编译单元。

| 检查 | 结果与证据 |
|---|---|
| 选择、继承、失败拒绝 | 99 检查；生产 orchestrator + 确定性内核替身，不能作为 NVIDIA 执行证据。`nvfp4-final.log` |
| 私有上传寿命 | 真 WARP queue 被 gate 阻塞，另一 fence 完成仍不允许退休；仅所属上传 fence 完成后允许。`nvfp4-final.log` |
| 实际发布资产 | 三套生产加载器、set 1/12/13、缺失 set 拒绝及 trained-only 布局通过；92 文件逐个 SHA。`assets-verified-final/receipt.json` |
| 公共定向回归 | 8 套件通过，包括两个 NVFP4 套件、NR reconfiguration、GPU execution lifetime、DetailHistory runtime、deferred contract、Look controls、guide metadata。DetailHistory 27 独立场景，reconfiguration 33 场景/201 检查；三项不安全 mutation 按预期失败。`common-final.log`。末轮内核修订后重跑两个 NVFP4 套件及资产检查；完整 shared regression 明确跳过。 |
| 最终实际 DLL 宿主 | 以下 6/6 全部 exit 0、无超时，产物 SHA 一致。`final-host-summary.json`、各目录 `receipt.json` |

| 最终宿主 | PID | 关键结果 |
|---|---:|---|
| final-refuse-4 | 98764 | 权重已加载；RTX 4060 的内核创建被拒；无 running、无 source write，42 次像素采样保持 SR |
| final-refuse-16 | 21352 | 同上，所选 set 13 |
| final-refuse-15 | 70588 | 同上，所选 set 12 |
| final-missing-assets | 1936 | 明确加载失败，不发布模型输出，SR 保持 |
| final-original-1 | 34584 | 普通模型 A 实际 `written=true`，完整 RGBA16F 回读有限、alpha 保持、源纹理字节保持 |
| final-native-dx11 | 22124 | 普通原生 DX11 SR 的实际连续像素通过 |

本机枚举为 NVIDIA GeForce RTX 4060 Laptop GPU，驱动 `32.0.16.1664`；三种 NVFP4 的拒绝日志含 `needs an RTX 50 series GPU` / NVAPI status -1。上述三个拒绝测试证明请求失败时不会展示普通模型回退，**不证明 NVFP4 在 RTX 50 上执行成功**。普通模型测试使用 SR `3975567B...`、自备 NR `3E83DFE5...`，具体完整哈希见总回执。

早期 `gpu-model-4` 未真正写入 Preset，不能作为 NVFP4 证据；`gpu-nvfp4-4` 暴露 trained-only 资产问题；`gpu-original-1` 暴露中性灰测试 oracle 不适用于真实模型 A。失败记录保留，最终用明确 Preset、运行/拒绝标志、模型 RGBA16F 回读和 source publication 分别验收，未把旧失败改写为通过。

## 保存点与合入

`owned-source/` 保存本轮文件的原件和任务专属 after；`task-only.patch` 及 `owned-source.json` 是可审查保存点。已剔除期间并行加入的 NR 光照、TAA 时间、MI 按键和 AutoHdr 修改；`excluded-concurrent-edits.json` 列出排除项。补丁已在 `patch-check/` 从原件实际应用并逐文件核对。共享目录保留并行修改，未 reset、stash、整文件回滚或提交其他人的 WIP。

合入应以 F6 主会话的最新完整源码为基线，按本补丁及原件做三方合并，重新构建后再按既有原位入口部署。必须同步安装权重目录；本线的 assets 仅在隔离证据目录，未装进用户运行目录。后续在 RTX 50 上逐个验证 4/16/15 的 `running`、真实像素和资源退休，再由用户手动完成各游戏画面／性能验收。未操作游戏、启动器设置、profiles 或数据库。
