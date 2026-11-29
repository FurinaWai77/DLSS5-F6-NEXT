# F6 崩铁卡死交接

更新时间为 2026-11-24。当前工作区是 `D:\CODE\DLSS5_NEXT-workers\f6-rewrite`。

## 当前部署

- 已部署版本为 `1EF34AD3ACB9FC37062EF8CD43FDF57796A09A9BAA3CBEC2DEC6809F8FAF1FC0`。
- 目标为 `D:\APPS\test\TEST\HoYoShadeHub_Portable_1.4.5.0_x64_Full\OptiScaler\local\F6-ASI\OptiScaler.dll`。
- 当前安装位和崩铁缓存位读回同一 SHA256，未发现 `.next`。
- 部署回执见 [deployment-receipt.json](../build/world-recovery-1124-b/deployment-receipt.json)。
- 本次实机继续使用游戏内 DLSS、晴歌、FG 和滤镜设置。
- 运行日志显示 `OptiScaler v0.1.29-final (0db5440)`。本轮没有修改用户配置或启动器选择。

## 最新实机故障

会话为 `20261124-152043_StarRail_75740`，PID 为 `75740`，北京时间 15:20:41 启动。原始日志见 [opti-configured-784CEF0274B47D8E-OptiScaler.log](D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/log/sessions/20261124-152043_StarRail_75740/opti-configured-784CEF0274B47D8E-OptiScaler.log)。

- 启动阶段首次采样到 FG SDK Present 约 `98.2 ms`，对应日志中的 `sdk_wall_ms=98.2204`。这能证明启动阶段存在长停顿，但还不能单独证明停顿来自 SDK、着色器编译或游戏自身加载。
- 15:22:10.789 附近 Streamline 开始释放 FG 资源。15:22:10.872 记录 `F5 FG teardown complete`，实际 `slFreeResources=eOk`。
- 同一次 Present 的外层包装器随后记录返回值 `0x887A0001`。该错误记录为 `fg Present failed`，对应 `fgPresent` CPU span 约 `93.9 ms`，整个 `interopPresent` span 约 `112.4 ms`。这次失败发生在较早的第 59414 行，不能直接当作最终挂起的根因。
- 15:22:11.458 开始重新创建 DLSS feature。汇总同时记录过 `srEvaluate maxMs=780.495`、`srEntryInterval maxMs=9327.530`、`presentEntryInterval maxMs=9323.165` 和 `interopPresent maxMs=613.727`。这些数值是按线程和操作累计的最大值，表示本局发生过长区间，不能把整个区间直接归因给单个函数。
- 15:22:11 至 15:22:26 仍有 Present 和 FG Dispatch，但多次帧间隔达到约 `176 ms`、`324 ms`、`475 ms`、`683 ms`、`1134 ms` 和 `706 ms`。部分采样时 SDK 调用本身只有亚毫秒到数毫秒，说明长停顿至少有一部分发生在 SDK 调用之外。
- Windows 应用事件在 15:22:49 记录 `Application Hang`，对象为 `StarRail.exe`，不是普通退出记录。
- 本局未出现新的 `eWarnOutOfVRAM` 证据。上一轮的连续警告修复不能解释这次卡死。

## 已完成并保留

- DX11-w-DX12 源交换链的 Present、Present1 和 Resize 入口已有同实例非阻塞准入锁。竞争时返回 `DXGI_ERROR_WAS_STILL_DRAWING`。
- StarRail FG 重建已抑制重复 Off，并限制同一游戏局只自动恢复一次。
- 普通 teardown 只有在所属 queue/fence 完成后才提交释放型 Off，并继续要求真实 `slFreeResources` 成功。
- 晴歌 GPU 高压下的栅格批次准入已经修复，离线 native、wrapped、interop 和 interop-wrapped 回放通过。
- Streamline 可见窗口回放已验证一次故障后的源帧显示和一次 FG 恢复。该回放使用探针 DLL，不能替代最终生产 DLL 的实机验收。
- 共享回归最终退出码为 `0`。当前工作区仍有未提交的生产修改，不能用 Git HEAD 单独重建本次在位 DLL。

## 当前判断

最后有完整返回记录的是源帧 1620。15:22:26.130，源帧 1621 的深度、运动和颜色已提交，状态查询成功，Dispatch 返回 Ok，但后续没有对应的 `FGPresent Result`、`Present finished` 或 `PresentFrame` 返回记录。随后出现 Streamline `presentCommon` 的帧间隔警告，归档日志到此结束。Windows 事件 1002（记录 18492，故障 PID `0x127dc`）约 24 秒后确认挂起。需要同次 Present 的线程栈或入口、出口记录来定位等待。日志第 59411–59415 行是一次较早调用的收尾。F6 自身也可返回 `INVALID_CALL`，因此不能由该错误反推出 SDK 已被再次调用或可见链已经失效。代码入口见 [FG_Hooks.cpp](../OptiScaler/hooks/FG_Hooks.cpp#L2411)。

登录界面出现的约百毫秒级停顿还需要和 ReShade runtime 重建、MXAO 或 DO_NOT_ENABLE 编译、FG 初次建立分别对齐。日志中存在多次着色器编译和 runtime 重建，但本文件不把它们直接认定为卡死根因。

## 下一步实施顺序

1. 先对齐最后一帧的源 Present、SDK Present 和可见输出回调的线程、帧号与返回位置。若能重现等待，采集挂起栈，再决定需要修改的锁或资源生命周期。
2. 对 FG teardown 与场景切换建立同一帧的调用顺序回放。要求记录 teardown 开始、所属 fence、`slFreeResources` 返回、子交换链状态、源帧提交和可见 Present 返回。
3. 为 `0x887A0001`、设备移除、连续资源警告和普通 provider 关闭分别定义不同处理。只有 SDK 已确认关闭、输入清理完成且可见交换链仍有效时，才允许源帧 fallback。
4. 在最终生产 DLL 上重跑可见窗口回放，补充失效子交换链和场景切换用例。探针结果只能作为顺序验证，不能替代游戏可见窗口验收。
5. 再单独处理登录阶段的长停顿。使用同一 PID 的 `CallerCpuTrace`、ReShade 编译时间、FG SDK wall time 和 Present 间隔，避免把游戏加载时间误改成同步策略。
6. 通过后重新构建并按 F6 部署会话原位部署，核对产物、目标 DLL、硬链接和 `.next`，再请用户测试登录 3D、进入大世界和重载滤镜三个阶段。

尚待独立验收的项目包括 sRGB 特效满屏色块、重载后深度与运动同时丢失、SR 锯齿和 MI 顶部入口同设备关开六帧。此前结果见 [接手清单](F6-SRMI-PERF-NEXT-20261124.md)。本次 Sol 调查请求返回 model_not_allowed，当局日志由主会话核对。

## 用户测试入口

下一版测试保持游戏内 DLSS、晴歌、FG 和现有滤镜设置。先观察登录界面 3D 是否长时间停顿，再进入大世界。若再次卡死，只需记录大约北京时间、声音是否继续、画面是否自行恢复和游戏是否被 Windows 标记为未响应。开发端按新 PID 读取对应会话，不通过进程控制打断游戏。

## 本轮主会话状态

本轮完成了最新 PID、安装身份、Windows 挂起事件和故障时间线的只读绑定，没有在这次用户反馈后继续写入生产源码，也没有重新部署 DLL。下一位接手应从本文件和 `docs/F6-PERF-HARDENING-20261124.md` 的相关生命周期章节开始。
