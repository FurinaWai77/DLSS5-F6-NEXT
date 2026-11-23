# ZZMI Healthbar compute 与读回实施边界（2026-11-17）

后续实现及两条 DX11 路线的离屏结果见 [MI 计算交付](F6-MI-COMPUTE-20261118.md)。以下保留早期依赖分析。

本记录为固定公开 Core 的只读依赖分析，未实现 GPU store，也未取得游戏输入／性能验收。当前生产仍拒绝未闭合的命令；不能仅放开 `store` 解析便宣称 ZZMI 可用。

## 固定输入与语义

样本位于 `build/mi-internal-start-20261117/corpus-public/inputs/ZZZ/ZZMI/Libraries/HP bar/`。`hp.ini:74` 的 store 读 GPU 缓冲到 `$store_temp`，索引按 4 字节 float 标量计算；7／15 对应两个 32 字节结构的 `acc.summ`。两份原始 CS 将打包整数数值转换为 float，脚本读回后再转整数做位运算，不能把 IEEE float 位模式当打包整数。

`SummHp.CS.hlsl` 从实际 PS CB 的深度门槛与 HP 值、VB 横坐标累积并排序，打包三个 7 位 HP；`OrderIds.CS.hlsl` 排序并打包三个 8 位角色 ID。两者均 `Dispatch(1,1,1)`，写入私有 `StructuredBuffer(stride=32,array=2)`／64B，结构化 UAV 格式为 UNKNOWN。

依赖还包括 `cs-t0=vb0` 的真实输入复制／视图语义、`first_vertex`、VB stride／offset、PS CB 实际范围、t120 参数快照、整数数值转换及 `>>`／`&`。`Buffer<float>` 的标量大小不能由 IA stride 代替。

## 公共实现要求

沿用公共 typed Compute／Store 命令和既有 VM 的分段／前缀提交规则，将 Present 纳入同一可暂停执行边界：当帧 UI dispatch → 同一 immediate context 的结构对齐复制到 staging → store 点同步 Map 成功 → 更新变量继续 VM → Present POST 条件 clear。

Session／packet 持有源缓冲、输入副本、视图及 staging，并绑定设备代次、源写入版本和本次调用身份。Map 失败或结果未就绪时拒绝后续消费，不读旧帧充当本帧。现有 fence 退休只证明对应 GPU 使用完成，不能代替本次 store 的可见性证明；clear 等后续使用仍按实际 context／fence 退休。同步等待的耗时需要单列实测。

当前还缺通用可写结构缓冲创建、真实 CS bind／dispatch、Present store、位运算，以及资源 Stride／Width／Height／Format／Mips 查询。完整 Core 后续的 Pool／TTLib 多 UAV 仍需独立闭合。

## 可执行验收切片

实际 DX11 宿主执行未经改写的两份原始 CS，覆盖 1／2／3 角色、乱序位置、连续帧不同值、非零 VB offset、CB 范围、状态恢复和读回失败。排序 HP=[100,50,25]、ID=[2,9,7] 时，独立打包 oracle 为 1644825／133383，必须由真实 GPU 写入和 store 解包得到。

脚本本身约 0.35 秒的 HP 缓存与底层读回新鲜度分开验证。游戏真实 VB／CB ABI、dispatch 完整性、MOD 画面和开销仍未知。

## 参考与复核

直接参考 SpectrumQT/XXMI-Libs-Package 固定提交 `065dc746c21c71ef48bbc93cb6b90b3dcdf766e6`：`DirectX11/CommandList.cpp` 的 float 标量读回、结构边界复制、同步 Map 及整数位运算。原文已按固定提交下载到 `build/mi-input-20261117/reference/`，URL、字节数和 SHA256 见其 `manifest.json`；这是分析参考，没有复制旧全局 device／loader owner。

只读 Sol high 审计由本主会话创建，ID `01a1e9d0-9124-7782-a47d-f5c1d820941e`，已关闭；未修改代码或操作游戏。
