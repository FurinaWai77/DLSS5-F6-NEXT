# 四游戏离线覆盖包 / Full 1.5.0 暂停交接（2026-12-02）

**状态：用户要求立即暂停。覆盖 ZIP 已生成，最终配套启动器未交付，整套不可标记为已验收。** 已中断启动器构建、干净导入验收和路径复核三个协作任务。不要自动续跑、部署或上传。

## 交付约定

- 用户最终只拿两个 ZIP：完整启动器 Full 和一个覆盖包。新装 Full，定位游戏，拖入覆盖包并确认，即完成四游戏预设及 ASI 绑定。接收机不联网、不运行制包脚本、不再手装 MFG。
- 覆盖包直接包含 `MFGUnlocker.asi`；与 `F6Mod.asi` 不同。原神、蓝色星原共享 V4；崩铁、绝区零使用默认 SF。原神保留 Neo Bridge。以用户四个现用配置为模板，但所有路径与蓝原自定义游戏 ID 都在接收机解析，不带作者的 `custom_6bb2fb6c098e.ini` 或个人 MOD 本体。
- 保持 F6 运行源码冻结：发行基线 `9038646c`、ABI 7。复用启动器已有 `import_opt_config_with_asi`，不另造 ASI 绑定机制。本次打包工作没有替换现场 Full，没有部署新覆盖包，没有启动游戏或上传。

## 已留下的文件

| 用途 | 精确位置 / 标识 | 状态 |
| --- | --- | --- |
| 四游戏离线覆盖 ZIP | `D:\CODE\HoyoDLSS5\build\delivery\F6-v5.3\F6-v5.3-四游戏离线覆盖包.zip` | 1,239,430,661 字节，1,175 项，已按清单回读；SHA256 `59CF19145055E3CE91E9811111E862AE67E7C01CBA93591C589C57811F32079B`。不是整套导入验收结论。 |
| 启动器工作树 | `D:\CODE\F6-launcher-1.5.0-v53-20261202` | detached HEAD `368c60db`，本轮修改仍在工作区，不能用单独检出 HEAD 复现。不要覆盖未跟踪的 fixture 或改动另一个 `HoyoDLSS5` 工作树。 |
| 首轮 Full 构建目录 | `D:\CODE\F6-launcher-1.5.0-v53-20261202\build\v53-final-full-release-20261202-170053-644` | 中间产物；未包含最后的 `NamespaceRoot` 和 INI 值 `Trim()`，也不含下列待修项。**不要作为最终 Full 分发。** |
| 发布端制包脚本 | `D:\CODE\F6-launcher-1.5.0-v53-20261202\scripts\package-f6-offline-four.py` | 仅发布者使用。四份模板在 `D:\CODE\DLSS5_NEXT-workers\f6-release-combined-perf-20261201\build\f6-live-four-9038646c\profiles`。 |
| 随包 MFG | ZIP 内 `OptiScaler/F6/v5.3/plugins/MFGUnlocker.asi`（相对覆盖内容根） | v1.7.2，文件 SHA256 `A9B1C01727FA72763BEF8F604E44EC165CE1C98272DE00719572B766A11CF28F`；包内附第三方许可与来源，启动器校验此指纹，不下载 MFG。 |

## 启动器已做的改动

在启动器工作树的 `src/HoYoShadeHub.Extensions/Services/` 查看 `OverlayManifest.cs`、`LocalPackageInstaller.cs`、`F6OverlayRecipient.cs`、`F6PortableMods.cs`；UI 接线在 `src/HoYoShadeHub/Features/Plugins/GlobalPluginPage.xaml.cs` 与 `LauncherActionRunner.OptConfig.cs`。蓝原以登记的 `AzurPromilia.exe` 和持久化 GameEntry ID 生成接收机配置键；已有 ASI 动作负责保存本机绝对插件目录及启用状态。三个官方游戏使用各自的 MOD 目录；蓝原不借用它们的 MI 核心。

## 尚未修复的阻断（只读审查结果，不是实机复现）

1. **重复导入可能污染当前活动游戏配置，优先处理。** `F6OverlayRecipient.PrepareMfgAsync` 和 `LocalPackageInstaller` 会把修改过的模板覆盖既有共享 `OptiScaler.ini`，未同步 `.hub-runtime-owner` / baseline。后续 `OptiScalerProfiles` 可能把模板当作原 owner 的运行时改动而回写，或因缺 baseline 阻断。建议只在 main 不存在时初始化；已有 main 要保留，由现有游戏动作绑定。补“其他游戏为 owner → 重复导入 / 取消确认”验证，检查主 INI、原 profile 与选择未变。
2. **旧 MOD 根的回退不可靠。** `F6PortableMods.Bind` 按旧 profile 的路径是否存在选择，`ResolveScanFolder` 对无效目录抛出会中断整项动作，另一个游戏的普通 Mods 也可能被错选。只复用能证明属于当前游戏的路径；对无效旧候选继续尝试匹配本游戏的后端或独立自管目录。不要因此放宽路径安全校验。
3. **缺游戏表路径与未登记蓝原行为不一致。** `F6OverlayRecipient.ResolveAzur` 在 `gameStorePath` 为空时直接抛出；未登记蓝原则只跳过蓝原。`overlay-fixture` 未传该可选参数，UI 也存在返回空路径的情况。明确两种入口的缺登记策略，保证其余三游戏可导入；多匹配 / ID 冲突不要猜选。

## 用户明确恢复后

1. 在上述启动器工作树修复三项，先做定向测试。若覆盖 ZIP 内容无需改变，保留既有 ZIP 和 SHA；若改配方或内容，重建并记录新 SHA。
2. 从最终源码重新用标准 `package-full.ps1` 构建 **Full**（不是普通便携版），使用隔离输出与 `-ProtectedPackagePath` 保护既有包和用户安装。
3. 用最终 Full 内的真实安装器、迁移动作和配置处理器做隔离离线导入：不同 exe 路径 / 不同蓝原 ID、无蓝原、歧义、旧 Mods、重复导入、取消确认、旧 Full 写入前拒绝。检查每游戏最终 profile、缓存、ASI 目录与实际 MFG 文件 SHA、NR 选择；不使用真实用户安装槽。
4. 全部通过后才把最终 Full 放入上述交付目录，与覆盖 ZIP 并列；记录两包 SHA、实际验证范围。没有做 GUI 拖放或实机游戏验收就不要报告为已完成。
