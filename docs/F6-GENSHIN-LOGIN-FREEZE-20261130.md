# 原神登录画面停帧：区分 Present 与游戏初始化

2026-11-30 本机时间；异常会话 `20261130-180315_YuanShen_66756`，对照 `20261130-180458_YuanShen_63916`。异常进程记录加载 F6 `d15a878b`；安装入口 SHA256 为 `4646E3999F46A287877DAC60E99CCAC410ABFE1DFF634335C542E36DAB5E6F61`（部署回读，不是进程内哈希）。这是停帧定位，不是崩溃转储分析。

| 边界 | 异常局 | 重启局 |
| --- | --- | --- |
| 进入登录初始化 | Unity `output_log.txt.last:2245`，18:03:52.731 `LoginMainPageContext OnGlobalDP` | Unity `output_log.txt:2245`，18:05:41.653 同一标记 |
| 下一条初始化证据 | 18:03:52.749 明确报告 `MiHoYoMTRSDK.dll` 加载失败；随后未见 `enter asyncInitLocker`、初始化成功或 `OnLogin` | 约 307 ms 后出现 `enter asyncInitLocker` 和 `Async init finished : succeed`，再过约 1 ms 出现 `OnLogin` |
| 帧路径 | F6 第 39946 行，18:03:52.749226，SR 请求 23 的交付回执 `status=2`；第 39958–39959 行，18:03:52.751770 FG Present 返回 0、随后 `Present finished`；之后没有第 24 帧 Evaluate | 同一 wDX12 路径随后记录超过 6,000 次 Evaluate 请求 |
| 进程活动 | 停帧后 18:04:18.677 仍枚举适配器；18:04:26.637 Unity 调用 `QuitApplication`，18:04:28.282 外部模块记录进程退出 | 到达 `OnDownloadBunddleFinish` 和 `AfterOnBundleLoadFinish` |

首个可验证分叉是登录页在 `OnGlobalDP` 后没有到达异步初始化完成点。磁盘上存在报错的 DLL；不能把该错误解释为文件必然缺失、反作弊干预或某个特定依赖缺失。`OnShowProtocolTimeout` 两局都有，`focused:no` 时异常进程此前也多次成功出帧。缺少证据支持把这两项、FG 倍率、NR 或绝区零 external BeforeSR 当作触发原因。

F6 的 `FGPresent finished` 不是应用调用的最外层返回点：之后仍可有 DX11-w-DX12 的 source Reflex、pacing、延迟释放和 GIMI Present POST。应用主线程、渲染线程与插件枚举线程也不能凭墙钟当成同一线程。没有实机卡住期间的线程栈或顶层 Present 返回证据，不能判定谁阻塞了谁。若再现，优先在退出前对齐主线程和渲染线程的两次采样，并对照最外层 Present 返回和登录初始化回调；若怀疑模块装载，再核实 Windows loader 返回码/缺失依赖，不替换游戏 DLL。未修改原神运行时或用户预设。
