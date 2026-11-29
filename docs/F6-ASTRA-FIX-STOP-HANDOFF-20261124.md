# F6 修复停工交接 · 2026-11-24

工作树 `D:\CODE\DLSS5_NEXT-workers\f6-rewrite`，分支 `audit/f6-perf-hardening-20261123`，本轮改动与已有未提交改动并存。已按用户要求停止。未部署、未修改启动器配置、未操作真实游戏。原始报告、会话索引及根因审查见[原交接第二节](F6-ASTRA-FIX-HANDOFF-20261124.md#二审查决议与实施顺序)。

## 产物与验证

| 状态 | 证据 |
| --- | --- |
| 最后一次 Release x64 构建成功 | [OptiScaler.dll](../build/out/OptiScaler.dll)，35,049,472 字节，SHA256 `371B6881EC535892F2C4EAAB57A9859629453F7C719CAB4AEE6FF34FBC1C23C6`。[MSBuild 日志](../build/msbuild.log) |
| 已跑产物回放的上一份 Release DLL | SHA256 `D2F32E4DE0937FFBC50CC7CD9A5B64A5DC34F3E55E4BB07A29C994F7671CD575`。崩铁隔离窗口 PID 211360 完成 20 次 Present 和真实等尺寸 ResizeBuffers，SR 绑定前后及 resize 后的原生 waitable 对象一致，深度设置保持为 2。[崩铁回执](../build/f6-presentation-20261124-212422/result.json) |
| 原神产物回放 | 同一 D2F32E4D 产物，native、wrapped 各通过沃佳妮察 pipeline 恢复、整套服装、filter-restore、check-unregistered，共 8 项。[逐项回执](../build/mi-astra-final/results.json) |
| 定向测试 | 9 个套件通过，含 GuidePreview WARP、InteropSwapchainPolicy、GimiLanguage、FeatureTransition、Dx11BackendBinding 和 Reflex 计时。另有帧延迟适配器 780 项、FG 调度 1,076 项、FG 抑制 29 个场景、GIMI 路由及内容 364 项通过。 |
| 未通过的范围验证 | `-Scope Changed -Fast` 选中 89 个套件，运行退出码 1，尚未定位首个失败项。[一次完整保留的控制台输出](../build/astra-changed.log)。最后的 371B6881 产物尚未重跑上述产物回放。 |

## 已落地改动及证据边界

- **崩铁挂起**。源包装器统一三个延迟 API 的实际接收者，日志输出最终路由。两个 resize 入口在同尺寸时也检查对应 FG owner 的挂起退休。窗口回放使用 `CompareObjectHandles` 比较内核对象；DXGI 返回的句柄数值可以不同。原游戏 PID 209184 的事件 1002 已确认，最终挂起线程和等待位置仍未知。
- **原神角色**。GIMI 索引窗口改为四路缓存，保留资源内容代次，新增 VB 绑定、IB 绑定、索引窗口三个失败计数。强制同桶用例覆盖连续八帧和写入换代。Mermaid 的纹理过滤查询区分已知无候选、空槽和未知。沃佳妮察实机的 50% 提交率是否由同桶驱逐引起，以及画面闪烁是否消失，仍需新会话逐部件验证。
- **崩铁进场**。缺曝光贴图的判定记在源 DX11 设备上，显式配置优先；同后端曝光重建尝试保留 FG，在源代次变化时使旧输入失效。XeFG 派生配置按值去重写盘；BeforeSR 分别记录绑定建立与退休、慢 runtime 获取。生产窗口通过，真实切场是否保住 FG 分配、首次 BeforeSR 是否缩短，仍待测量。
- **GPU 时间显示**。NR 独立于 Reflex 轴绘制，按文本实测宽度排版。原神外部 SR 尝试复用已跟踪命令列表的录制代次、实际队列和完成 fence 发布 GPU 耗时。缺少录制凭据时显示缺测。实机非空采样率和 300 px 中文布局尚未验收。

## 接手优先级

1. 先定位 89 套件运行的退出码 1。固定最终 DLL 的哈希后，用 `Test-F6Presentation.ps1 -StarRailResize` 重跑生产窗口，并重跑原神 8 项。原交接中的 `-StarRailRecovery` 依赖探针专用导出，仅适用于探针构建。
2. 若用户另行授权部署，再绑定新 PID、实际加载版本及对应 DLL 哈希，分别检查崩铁进大世界、沃佳妮察 D/Accessory 的逐 pass 结果及原神 SR GPU 样本。当前没有真实游戏画面或性能验收。
