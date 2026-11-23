# F6 NVFP4 最终集成与部署（2026-11-17）

## 交付身份

最终 `73A73B555A67F7D1E4BFF2B68F50894AA14425556949475B07CDB0F9BED913B2`，33,653,248 B，**已原位部署**。完整保存点 `build/nvfp4-integration-20261117/source-final/manifest.json`，1976输入、37静态库、2生成头零漂移；Release exit0。总回执为同目录 `delivery-receipt.json`。保留原FileId、4条DLL硬链接和5项即时配置状态；没有游戏操作、启动器选项修改或profiles改写。源码标签不是完整构建身份。

以当前已安装 `A9925EB8` 光照与细节分离完整保存点为基线，按NVFP4专属31文件补丁三方合并；不使用旧 `AA0C1702` 整体候选。保留A992光照历史、MI按键、TAA世界相机与HDR声明；另精选此前完成的6文件TAA时间修订，仅成功当前输出推进时间锚点。唯一列表冲突保留MI与NVFP4各自测试登记。共享工程内四项并行头文件登记保留，未整份覆盖共享WIP。

## 模型和资源

来源为wils `v0.9.0`固定commit `4016cd4b08903cd4d658840620ba52c1580a98ec`。三项模型分别为Original NVFP4 `4`、2xPass-in-one `16`（set13）、3xPass-in-one `15`（set12）。原始模型ID继续参与配置、feature与历史；仅NGX创建映射preset1，每个F6外层仍一次evaluation。外层数量、Look与旧`Precision=4`保持。原生Vulkan只拒绝新NVFP4请求，普通路线保持；Vulkan-w-DX12走公共DX12。

标准包完整SHA256 `0E95E7FCD278E1FD97460D3C1C12DE6F2F85CB83CDF94D1DD4C6F8EDDE7CAFA5`。只安装92项权重／内核，306,593,493 B，到既有local/F6-ASI DLL旁`OptiScaler/nvfp4`，并为当前三游戏硬链接加载目录建立逐文件硬链接：共4个消费者根、368个路径SHA读回一致。真实FFN／Swin／Net生产加载器验证trained-only布局及set1/12/13、缺集拒绝；未安装上游DLL或新建Opti包／版本。安装回执`asset-deployment.json`。

## 接收复核与修正

接收审查发现原NVFP4补丁在附加层未就绪时，于颜色／导引转换之后直接返回，绕过恢复与timer结束。本轮将完整模型就绪计数与拒绝前移至这些处理之前，保留普通模型已有ready-prefix语义。

新增生产块提取测试覆盖12个分支、30检查：scratch缺失、feature缺失／pending、后续NVFP4层、全层就绪与普通模型前缀。旧位置负控明确失败。未更改真实消费者queue/fence、私有上传退休或独立光照历史实现。复核及修正回执见`review.json`。

## 验证与验收边界

最终同一DLL **20／20实际宿主**通过：模型4/16/15、缺资产拒绝，普通Model A实际RGBA16F像素，原生DX11 SR，两后端各4项packed世界相机／CB范围／中断恢复／最终尺寸交付，两项NR HDR Auto＋光照重构（含空间压缩），MI两路按键及两后端MI＋TAA。

共16项定向公共套件通过，含99选择／失败检查、私有上传所属queue/fence WARP、30新准入检查、NR生命周期／reconfiguration、TAA时间13检查、世界相机及HDR解析、MI按键246检查；另外显式传入真实崩铁／绝区零DXBC的82检查通过。完整shared明确跳过。A992光照生产HLSL／DXIL未改；其旧画质数据仍是旧版受控证据，不能写成本版游戏性能结果。

本机RTX4060的三项NVFP4测试均为明确拒绝、`running=false`、`written=false`，未发布普通模型前缀。**没有RTX50正向执行、游戏新局加载、画面或性能验收。** RTX50后续须逐个4/16/15验证真实running、当前完整输出和退休，正向宿主必须使用实际模型像素输入；由用户手动完成游戏测试。本轮未选择任何模型或更改用户参数。
