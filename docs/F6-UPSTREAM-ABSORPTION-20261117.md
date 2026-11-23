# F6 上游修复吸收（2026-11-17）

本批五组修复在隔离工作树实现并验证，再按原件 SHA 精确集成到共享 F6 源码。F6 主会话保留产品构建和部署所有权；本线未构建或部署产品 DLL。桥端 history/SourceHistorySession 与真实 producer transfer 认证由 F6 继续维护。

参考 OptiScaler 官方固定提交 `1e568bb3df081988416b8aa85fa4efe0b22c58cf` 下列改动的语义，按 F6 当前公共调用链适配：

- `b23d818972958b03a1b5aad073df8326d9fffb1d`、`ae3e62b9680a02e4b9fd6c71984c398a6fed23b7`：合并原生/桥接 DX11 状态保护，补 compute shader/class instances，按 feature level 选择 UAV 数量并解除读写冲突。
- `6a3d180c5bb9b19e39b0e7725a075a376060ec24`、`6b26d116842d41457e2f97b3925943d568c18493`：不释放借用的 RCAS 资源缓存键，view 替换前释放并置空。
- `8f674b233d5eaf1a79f5c0cf72e7c7f6ae8a1557`：解析并持有真正的 queue 接口，路由、设备查询与提交采用同一结果，移除遮蔽变量。
- `ccf3b8c6a75824d0c9c7cc7156bf666afddde3cc`：同一 resolver 成对解析 DLSSG 入口，按旧 ABI 字节补齐参数后再保存完整副本。
- `3922d9f677a4fad88b5adde4868ccc51d9402d08`：通过公开的 Streamline/ReShade 原始对象 QI 协议查找真实 DXGI 工厂，只改变挂钩目标，保留返回给游戏的代理。

上游：[OptiScaler 官方](https://github.com/optiscaler/OptiScaler/tree/1e568bb3df081988416b8aa85fa4efe0b22c58cf)。原神桥官方固定 HEAD `75857065fd2e2866ae4e0204258f979b06eb2b25` 已在本地，没有需要另行合并的桥更新。

## F6 适配

| 分组 | 实现与所有权 |
|---|---|
| DX11 状态恢复 | 原生 DX11 与 DX11-w-DX12 共用 `Dx11BridgeStateGuard`；保存并恢复 compute shader 及动态 class instances。按 FL11.0/11.1 使用 8/64 个 UAV 槽，进入前解除游戏写绑定，恢复前解除临时写绑定。显式恢复幂等，析构覆盖提前/异常退出，隐藏 append/consume 计数保持。原生路径同时收敛为批量状态查询。 |
| SRV/UAV 与 RCAS 引用 | 释放旧 view 后立即置空，创建失败可安全重试。RCAS 只释放持有的 SRV，depth/motion 借用缓存键不再额外 Release。 |
| 菜单队列 | `PresentQueue.h` 先获取 typed queue，再解包并通过 QI 持有真实 queue。generation 校验、route、GetDevice 与保存的 queue 使用同一解析结果；保留既有真实 GPU 完成与退休条件。 |
| DLSSG 游戏接口 | `DlssgGameInterface.h` 捕获当前 resolver，成对更新 SetOptions/GetState，缺少新入口时不保留旧插件的一半。v1 拷贝 104 字节，v2/v3 112 字节，当前结构 120 字节；补齐 SDK 默认值、归一版本后才缓存完整参数，用户请求副本仍保存在产品 override 前。 |
| DXGI 工厂 | `FactoryHookTarget.h` 持有实际 factory 后向现有 HookOwnership 批次提供函数表。保留游戏代理、现有 hook 退休、模块与 backend 路由；不据此认定真实 BeforeSR 认证阻断已经解决。 |

本轮共修改 11 个既有文件、新增 3 个实现头、6 个测试/提取文件及本报告；工程与公共定向 runner 同步登记。既有改动均有原件，新文件检查冲突；源码/证据清单见 `build/upstream-absorb-20261117/integration.json`，本轮差异见同目录 `task-only.patch`。没有修改游戏设置、配置、profiles、选择或数据库。

## 验证

私有测试使用 WARP、真实系统 DXGI 工厂、真实 Detours 和合成接口代理，不调用游戏或 NGX/NR/FG 运行时。

| 定向套件 | 结果与关键证据 |
|---|---|
| Dx11StateGuardWarp | 110 检查；FL11.0 与 FL11.1 调试层均可用且无警告/错误。正常、异常和双次显式 Restore 后下一次实际 Dispatch 像素为 107，隐藏 counter 为 5；动态 class instance 恢复后的实际像素为 3，原 null shader 也可恢复。 |
| Dx11ShaderOwnership | 17 检查；提取当前生产 5 个函数体，真实 WARP view 成功/失败/同旧键重试；实际 RCAS 析构前后 refcount 确认借用资源未被释放。 |
| PresentQueue | 15 检查；不同地址的 IUnknown/queue 与解包目标、同设备查询、无效接口和引用平衡。 |
| DlssgGameInterface | 32 检查；v1–5 与 99 的结构尾部紧接 PAGE_NOACCESS，旧参数拷贝无越界；A/B resolver 换代及缺入口不混代。 |
| FactoryHookTarget | 9 检查；真实系统工厂、ReShade 与 Streamline→ReShade 合成代理，保留游戏 proxy 与平衡引用。未使用真实 ReShade Core 加载验证。 |
| MenuPreviewOutput | 1000 检查及生产 wiring；实际 WARP 输出像素、持续复制、叠加顺序及退休规则保持。 |
| DlssgOptionsPolicy | 9204 检查。 |
| HookOwnership | 真实 Detours 外部/内部 original、重复安装、失败 rollback、detach/reinstall 通过。 |

八套最终定向回归共 **10387 项计数检查，加 HookOwnership 套件通过**；`-SkipSharedRegression` 明确跳过完整 shared tail，不声称完整公共矩阵通过。runner 使用 `/W4 /WX`，无编译警告。

两项忽略目录中的负控准确以 exit 1 失败：删除 compute shader 恢复触发 `game shader restored on every exit`，重新 Release RCAS 借用键触发 `RCAS releases owned view, not borrowed motion resource`。生产源码未被负控修改。

七个生产 cpp 均以 Release 包含路径、`/std:c++latest /Zs /Y-` 通过独立 MSVC 语法编译。唯一 C4267 位于 Streamline 初始化的 `numFeaturesToLoad = localFeaturesToLoad.size()`，修改前保存原件独立编译复现同一警告。本轮未改该语句。语法编译不包含链接、产品资源生成或 Vulkan 完整产品构建。

主要回执：`final-tests.log`、`syntax/results.json`、`negative-controls/results.json`，均在 `build/upstream-absorb-20261117/`。

## 未重复吸收与验收边界

DLSS 初始化命令提交/信号与 queue-switch 完成轮询在 F6 已有更完整实现，未重复增加 GPU Wait。基础 Shader_Dx11 输出借用引用释放已被移除；本地也无本次 XeFG input presentId 对应入口。没有整枝合并或引入无对应调用者的功能。

本批完成源码集成与定向验证，产品构建部署由 F6 主会话统一执行。游戏内滤镜画面、闪烁、卡顿及性能改善仍需新版本实际加载与用户手动验收。本批工厂适配不代表 `transfer unknown` 已解决；保持真实 writer/颜色认证准入条件。
