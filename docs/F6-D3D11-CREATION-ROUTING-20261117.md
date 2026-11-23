# F6 D3D11 创建入口路由修复（2026-11-17）

最终 DLL 已原位部署既有 `local/F6-ASI`，SHA256 `C90E8B5271DB69B34CDB7AA6C21DCD6B8F055ADC7DF0502B9DA8A3058455B7CC`，33,260,544 B。部署状态 `DEPLOYED_IN_PLACE`；原 FileId、4 条硬链接及 5 项即时配置／状态 SHA 保持，无 `.next`。本轮未操作游戏、启动器选择、数据库或 profiles。

## 原局证据与定位边界

用户已手动启动过的原神局为 PID78824，2026-11-17 14:27:30～14:29:20 +08。证据目录 `D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/log/sessions/20261117-142732_YuanShen_78824`；实际配置日志为 `opti-configured-784CEF0274B47D8E-OptiScaler.log`，SHA256 `F0300F4CDB43E950B7B82A3BA932A9458E18EEE433AED175826B7A0B24E4089D`。

该局有 1495 条 DX11 Evaluate 与 1485 条 FG dispatch Ok，NR 最后累计 modelCalls=1200／modelFailures=0。GIMI INI／组件／HostRoot 为空，未执行 MOD。14:27:34.507847、14:29:03.392945、14:29:05.633742 三次 shader hook transaction refused 为 `0x10DD`，即 Win32 `ERROR_INVALID_OPERATION`，旧日志中的 `hr` 标签不准确。没有精确 `[E]` 或 device-hung/fatal 标记不等于完整稳定性或画面验收。

生产代码可确定复现另一实际实现到来时的所有权冲突：PS／VS／CS 已按实际实现路由，Buffer／Layout 却使用一份 singleton original 与 live Slot，且和 shader 共用事务。第二种实现触发本地 Validate 拒绝，连同新 shader attach 一起回滚。其他五类 GIMI 资源创建也使用相同 singleton 结构，覆盖判断还依赖单组全局 targets。**原局日志缺少阶段／方法名，不能据同一错误码断言游戏三次拒绝都由此机制引发。**

原局已经保存的解析证据：`build/mi-raster-20261117/game-run-78824/run-evidence.json`。加载版本文本为 744a191；当局加载内存 SHA 未知。

## 最终改动

- Buffer、Texture2D、SRV、InputLayout、UAV、GS、GS-SO 统一使用现有 `MethodHooks`：每种真实实现拥有自己的 original、reader pin 与可验证 detach receipt。覆盖判断按该设备的实际 vtable 查询，卸载收集所有 live routes，保留已有容量与所有权拒绝。
- `PublicationMutex` 只用于路由检查，在进入 GIMI owner 回调前释放，避免引入跨锁倒置。PS／VS／CS 保持原有观察去重；Buffer 初始化保留内层实际提交数据，校验返回 ByteWidth，已有 shadow（包括未知初始数据）不被外层调用者输入覆盖。Layout 的 TAA 观察按外层记录一次。
- 创建事务失败记录 group、phase、method、Win32 错误、是否 abort 及其结果。Begin 拒绝不 abort 另一个事务；Begin 自身取得所有权后失败的清理结果也保留。没有放宽资源／生命周期准入。

产品修改仅 `OptiScaler/hooks/D3D11_Hooks.cpp`、`OptiScaler/hooks/HookOwnership.h`；另有两个既有事务测试和新创建路由 fixture／runner，共 6 项源码差异。

## 来源与并行交付保留

最初从已部署 ED86AD4D 的保存点隔离构建。部署前发现并行崩铁 TAA／HDR／Look 交付已原位安装 91E0D994，因此**初始候选没有部署**。最终重新从 `build/taa-detail-feedback-20261117/source-final/manifest.json` 的完整保存点建立 `build/mi-creation-routing-20261117/isolated-merged`，核验六项 overlay 涉及的旧文件在两版基线一致，再只覆盖本轮已审改动。

由此保留该并行交付中的 MI S2、TAA／NR／HDR／Look 修正和 da9b028／744a191 清理，不整树带入共享 WIP，也不混入第五批清理。最终 Release exit 0，所有后端编译闭合；既有编译／链接警告保留。1929 项源／构建／验证输入、37 静态库、2 生成头冻结并核验零漂移。唯一最终产物 `build/mi-creation-routing-20261117/artifact-final/OptiScaler.dll`；其他早期 isolated 输出不属于交付。

## 验证

新 fixture 提取真实生产声明、安装、回调与卸载，使用真实 Detours、三组带身份断言的合成设备方法和 WARP 对象。相同 fixture 对旧源码复现第二实现 `0x10DD`，确认第一路由保持、新 shader 回滚；最终源码通过十类入口的 distinct／native→proxy 转发、覆盖、重复安装、卸载重装、内层扩容及未知初始化保留。MI 策略／write coverage 为桩，不证明实际 MOD 或 GPU 队列行为。公共 4 suite 通过：HookOwnership、MethodHooks、D3D11On12FactoryBoundary（3026 项）、ProviderOutputCreation（114 项），包含真实嵌套事务拒绝、Validate／Attach 阶段及原错误保留。完整 shared 显式跳过。

最终同一 DLL **36／36 受控实际宿主**通过：

| 测试 | 数量 |
|---|---:|
| early／late × native／wrapped 创建历史 | 4 |
| native／wrapped MI 绘制、原请求、拒绝与 partial 禁止重放 | 18 |
| 两种 factory 路线 × 两个 DX11 后端的 MI＋TAA | 4 |
| 两个 DX11 后端的 off／pixel／compute／state-switch | 8 |
| 保留的 HDR NR 历史开／关 | 2 |

HDR 开／关有相同 90 帧当前输入，83 帧 RGB 差异 >1e-4，最大差约 0.03735；全部有限且 alpha 精确保持。这证明受控宿主内仍有实际历史输出贡献，不证明游戏残影、效果或性能改善。

总验证 `build/mi-creation-routing-20261117/validation.json`，创建回归 `routing-merged/results.json`，公共回归 `common-merged.log`；源保存点 `source-final/manifest.json`，部署证明 `deployment-verification.json`，最终总回执 `delivery-receipt.json`。所有最终宿主回执绑定 C90E8B52，不以初始基线的测试替代。

## 交给用户的测试

手动退出并重新启动原神，进入大世界移动、转视角约一分钟，再进入／退出几次菜单。先核对游戏能正常启动、原有 SR／NR／FG 和画面是否保持；之后按新局日志核对创建拒绝、当前输入与实际加载身份。AI 不启停或操作游戏。

完整三游戏 GIMI Core 与用户 Rocket 中依赖 `CommandList\\GIMI\\SetTextures` 的整包仍未完成；本轮不要求用户为已知不支持的整包填写组件或配置 MOD。游戏自动早接入、最终加载内存身份、画面与性能均待用户手动新局。菜单选项、受控宿主和部署不能作为完整 MI 验收。
