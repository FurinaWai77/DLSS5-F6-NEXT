# 崩铁 TAA 强制常驻控件（2026-11-17）

## 最终部署：D1197720原位覆盖成功（20:49 +08）

用户确认已退出后，重跑同一Deploy-Current.ps1，结果DEPLOYED_IN_PLACE；安装SHA256为D119772015D981829043A57ED51A6A04C319DF9C250ACAD6FA198547A41D5BA9，33,382,400 B。原FileId／4硬链接／5项即时配置SHA保持。相同候选.next已校验并清理；桥A845117D完整SHA保持。未启动或控制游戏，当前游戏加载／菜单显示和组合效果仍待用户手动重开验收。最终记录为build/taa-residency-ui-current-20261117/deployment-final.json，delivery.json已同步。下方暂存过程为历史。

## 合版和暂存过程：基于BED9894C生成D1197720（历史）

FSR桥通知已只读核对：源码8984af89a6c61e8de2c9a0a57da80668d4c31736，部署诊断DLL SHA256 A845117D750BA3182C0F6219E09BA3E52E1BCB92673EEED50B66F7F430008DE1。通知时的F6 12031ACF随后已推进至BED9894C；此时旧7844.next已不存在，BED完整源码保存点不含TAA置灰条件。因此继续完成原用户需求，基于BED完整保存点仅重新合入相同3项界面修改，未为桥通知修改桥或新增其兼容逻辑。

新候选SHA256：`D119772015D981829043A57ED51A6A04C319DF9C250ACAD6FA198547A41D5BA9`，33,382,400 B。1943源码／测试输入和37静态库零漂移，2项自动构建标识另记；Release exit0／82秒；现有本地化运行检查6361项通过。完整公共回归及游戏菜单未重测。

实际部署结果仍为STAGED_NEXT_FILE_IN_USE：**当前安装BED9894C不变，D1197720已验证写入.next**，原FileId／4硬链接／5项即时配置SHA保持，桥A845保持。用户手动退出后运行 `build/taa-residency-ui-current-20261117/Deploy-Current.ps1`；旧7844候选及旧6321基线入口不再适用。游戏加载、HUDless真实最终来源及新组合FG未验收。

本轮证据：`build/taa-residency-ui-current-20261117/` 的完整source保存点、change.patch、构建／本地化日志及部署回执；桥通知核对见 `build/fsr-bridge-handoff-20261117/receipt.json`。以下7844及6321状态仅为历史。

用户最新要求：崩铁 TAA 模式下直接将 FG 和 NR 的强制常驻选项置灰。

## 实现

- 两项菜单均以 `TaaMode == taa::Mode::Replace` 置灰，显示“TAA 模式下不支持强制常驻。”及英文翻译。
- 不改写已保存选项。退出 TAA 自动替换后恢复原有可用条件；NR 仍要求成品画面处理位置。
- TAA 发现模式不接管输入，保留原有控件条件。
- 本次只修改界面可用性；不更改 SR／NR／FG 执行、资源队列、退休或用户配置。

## 构建与验证

以已部署6321ECD3的完整保存点为基线，隔离加入3项生产界面输入；1943项源码／测试、37静态库零漂移，2项自动生成构建标识单独记录。共享树的并行工作保留。Release x64 exit0，52秒；既有编译／链接警告保留。现有本地化验证覆盖2113词条、2198中文界面字面量，运行检查6361项通过。完整公共回归及游戏菜单未重测。

候选 SHA256：`7844ECB2F42299FA2A4FEB9B2DE2DAA5AE050B20192A26DCAD4D47DFC2AD8802`，33,367,552 B。

## 部署状态

`STAGED_NEXT_FILE_IN_USE`：目标DLL实际被占用，候选已验证暂存为既有 `local/F6-ASI/OptiScaler.dll.next`。安装DLL仍为6321ECD3，尚未替换。原FileId、4条硬链接、5项即时配置身份保持。未查询游戏进程、控制游戏或修改配置／profiles／ASI／启动器选择。

用户手动退出后，执行 `build/taa-residency-ui-20261117/Deploy-Current.ps1` 重试同一原位部署入口；随后由用户手动重开验收菜单。不可将.next暂存当成实际加载或游戏验收。

证据根：`build/taa-residency-ui-20261117/`；完整保存点 `source/manifest.json` 和 `source/files/`，局部补丁 `change.patch`，构建及本地化日志、`deployment.json` 与 `deployment-verification.json`。
