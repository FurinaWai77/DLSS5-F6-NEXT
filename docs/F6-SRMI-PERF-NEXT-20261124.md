# 崩铁与公共链路修复接手清单

## 游戏内 DLSS 新局与本轮候选

北京时间 2026-11-24 14:37 部署会话已原位安装 `1EF34AD3`，安装位复读匹配且没有待替换文件。下一次手测沿用游戏内 DLSS、晴歌、FG 与滤镜设置，先进入大世界，然后在同一场景释放角色特效并重载一次滤镜。[原位部署回执](../build/world-recovery-1124-b/deployment-receipt.json)

- 最终合版 SHA256 为 `1EF34AD3ACB9FC37062EF8CD43FDF57796A09A9BAA3CBEC2DEC6809F8FAF1FC0`，产物在 `%TEMP%/F6-SR-world-1124/mi/out/OptiScaler.dll`。下文的 `6746CCCC` 是第一批独立候选。原生蒙皮后零空位时，允许已预热的栅格批次继续接收通过实际所有者检查的绘制。[旧版阻塞回放](../build/world-1124-pressure-old/results.json)第一笔替换成功，第二笔回退且参考像素不符；[合版四路](../build/world-1124-pressure-new/results.json)在 GPU 未放行时两笔均接管，放行后的像素逐点一致。实机其它闪回原因仍待同帧证据。
- 合版[晴歌整包](../build/world-1124-mi-final-mesh/results.json)的 wrapped 首次准备超时，[单跑通过](../build/world-1124-mi-final-mesh-retry/results.json)；其余三路首轮通过。[运动四路](../build/world-1124-mi-final-motion/results.json)与[真实 DLSS 输出两项](../build/world-1124-mi-final-effects/result.json)通过。公共回归编译与执行部分跑完，更新提取夹具后共享回归退出 0。日志分别为 `%TEMP%/f6-sr-world-core.log` 与 `%TEMP%/f6-sr-world-shared5.log`。

- 生产 DLL SHA256 为 `6746CCCC7D5C7760F07866872556558088A7C69857C48DCBC36D4BAA2E48EFC8`，本机产物在 `%TEMP%/F6-SR-world-1124/prod/out/OptiScaler.dll`。本轮从 PID 158576 的 DLSS 重建及三局 Windows 挂起进入调查。PID 202748 的 SR Evaluate 在滤镜重载后仍交付输出。
- 源包装器对 Present、Present1 和两个 Resize 入口进行同一实例的非阻塞互斥。崩铁的自动 FG 恢复额度按游戏进程消费。普通关闭现在在实际所属队列完成后提交释放型 Off，记录 SDK 原始返回，再由成功的 FreeResources 完成退休。未知所有者、设备移除、释放失败仍拒绝复用。
- [窗口回放](../build/world-recovery-1124-b/result.json)加载独立探针 `2C2124E3` 和真实 Streamline 2.13。另一线程在源 Present 内重入 Resize，收到 WAS_STILL_DRAWING。源帧 12、20 分别注入能力故障，13/14 可见、15 恢复 FG，21–24 继续显示交替源色。普通关闭的释放型 Off 实际成功后由探针将结果改为 39，目标 fence 1 完成，FreeResources 返回 eOk。真实显存耗尽、实际挂起线程栈和游戏可见画面仍待实机。
- 生产候选的[显式 sRGB 与 MXAO 重载](../build/world-1124-effects/result.json)两项通过。[运动蒙皮](../build/world-1124-motion/results.json)四路通过。[晴歌整包](../build/world-1124-mesh/results.json)首轮原生 DX11 等包准备超时，另三路通过，[原生路线单跑](../build/world-1124-mesh-native-retry/results.json)通过。重载后始终有导引的合成用例不能验收实机导引丢失；高亮色块、画面锯齿、晴歌高压闪回与六帧 MI 开关仍待同帧像素回放。

重新接手时先读当前 AGENTS.md 和[审查稿第七、八节](F6-PERF-HARDENING-20261124.md)，核对安装位、待替换文件和最新游戏会话。第八节对应 `0db5440`，记录 PID `204064` 的连续警告和可见画面冻结。

## PID 204064 冻结修复交接

- 实机最后成功显示为源帧 4652。4653 的 GetState 和保留型 Off 均返回 39，4654 再次保留及释放型 Off 均返回 39。旧版随后跳过可见 Present 共 556 次，持续约 24.2 秒。
- 生产候选 `172C79845D54CF1DB1F2DC69E75E896E0C0D964C67F01B5DCEDEC347C290AA53`。首次保留型 Off 告警后，后续源帧直接请求释放型 Off，清除保留资源和全屏菜单检测标志。实际提交后返回 39 的路径仍检查 owner、代次与当前帧 null tags。该返回值只参与呈现准入，GPU 退休仍走既有 queue/fence。
- 独立窗口加载真实 Streamline 2.13。注入首次未提交的保留型 Off 警告，下一帧真实提交释放型 Off 后，以探针将其返回值改为 39；第 13、14 帧的变化像素到达目标窗口，第 15 帧恢复 FG。此回放没有制造系统显存不足。生产版晴歌整包与运动蒙皮各通过四路。NVFP4 准入夹具已修复提取边界，12 例通过；DLSSG 选项策略通过 9,214 项检查。[验证回执](../build/sr-204064-visible/verification.json)。
- 北京时间 10:35 已完成原位部署，目标读回为 `172C7984`，四条硬链接一致，无待替换文件。该 DLL 的晴歌材质、UV 各 12/12，连续警告的 CPU 故障回放 29 组、343 项检查通过。[部署回执](../build/sr-204064-visible/deployment-receipt.json)
- 压力持续期间的游戏实测、设备移除、失焦和 Resize 后的同一警告组合仍需验证。若再冻屏，优先核对新局加载身份、首个 release Off 的 flags/result、清空标签和可见 Present 的实际返回。
- R-02 已在独立构建 `93FCF4A692DF5E77C1B8752EA5945B2E1C370885EB160ADF03F57910101DF8A8` 中修复上采样、下采样及配套滤镜的热切换析构，旧对象由 NR 录制代次和实际提交队列退休。Release 已构建，WARP 退休用例和对象析构测试通过。该构建未部署。NGX 创建键收敛、同画面热切换、MI 同局开关及 BeforeSR 延迟继续按下面条目跟进。

## 基线

- 用户在 `3DE3F515` 实机确认晴歌贴图恢复、本次无大多边形。`7FEE405E` 验证了真实 Streamline 2.13 下的一次 Off 警告恢复，隔离窗口源帧 13/14 可见，帧 15 重新启用 FG。持续警告另案。
- PID `200236` 属于部署 `9093B54C` 之前。关闭前一次汇总 98,981 笔替换提交、1,457 次管线未准备、执行器拒绝 0。08:34:58 顶部入口关闭使会话 1241 隔离；08:35:02 已进入新会话 69751，首份汇总 candidates=0。没有同帧像素可归属每次肉眼闪回。
- 已原位部署 `9093B54C29B2BAA37F3DB3689FBB8A7F2C31AA8E1802E4BDF0D94B355943F5E9`。当前工作树有未提交的生产修改，审查文档提交不能重现整个在位 DLL。晴歌三个冷管线从旧版四路各 3 次 Present 降至新版 1/1/1/2 次；整包和蒙皮各 4/4，材质及 UV 各 12/12。DX11 传输日志改为首次及模式切换时报告。NGX 三个导出已处理空参数，Vulkan 函数指针检查已修。[验证](../build/srmi-cold-pipelines-200236/verification-9093B54C.json) · [部署](../build/srmi-cold-pipelines-200236/deployment-receipt.json)

## 下一批按顺序执行

1. **MI 同局关开。** 先做真实 DX11 六帧回放。F1/F2 显示晴歌；F3/F4 关闭所选入口，复用同一设备和对象，覆写可变贴图和两个姿态缓冲；F5/F6 重开。将设备寿命内可核实的着色器、输入布局及不可变资源身份与会话内可变内容分开。复核关闭期间新建对象、设备替换和指针复用。F5 能恢复已具备凭据的部件，拒绝旧 vb3；F6 在确有 F5/F6 两笔新写入后，几何、材质和运动像素与参考一致。按需贴图单独验收。在关闭时检查替换绘制为零、分别计时保存、Park 和 GPU 退休。
2. **NR 热重建与下采样器退休（R-02）。** 同场景重复修改 Look、遮罩、皮肤开关及真正改变 NGX 创建参数的设置，逐次记录创建键、创建次数和 srNrAfter 耗时。把可热调参数与重建参数拆开；必须重建时按实际设备、队列与提交围栏切换及退休。覆盖快速连续修改、旧命令未提交/已提交未完成、resize、创建失败、设备移除。比较峰值和 P95/P99、VRAM、相同配置下的像素与历史。PID 200236 的约 743 ms 是整个 srNrAfter 区段，先用内部阶段补证。
3. **DX11→DX12 提交及 BeforeSR（R-06）。** 同线程同 QPC 对齐 Signal、copy Execute、Present 和上下游 fence；约 257 ms 的父子 span 只计一次。用相同场景、滤镜开关及负载分别复测 CPU 阻断和 GPU 队列。测 BeforeSR 正常与超时次数、P95，检验当帧颜色、深度和滤镜常量。高成本效果若需要并行录制，必须有独立的在途常量与真实退休凭据。未归属的秒级间隔保留为区间外未知。
4. **崩铁持续 FG 显存警告（R-01）。** 对安装的 2.13 实测默认与释放型 Off 的实际 flags、每次返回码、可见窗口像素及后续状态。覆盖单次警告、连续警告、真实设备移除、Resize、前台及失焦、同局至多一次恢复。仅有警告或 Present 成功均不能证明旧资源已退休。晴歌已验收的贴图、蒙皮、SR、NR、FG 时序分别回归。
5. **公共生命周期与绝区零。** R-04/09 覆盖 Prepare 与 AllocateSession 的正常完成、Signal 失败及等待超时，做循环建销和句柄/显存计数；R-05/10/11/14 覆盖 Vulkan 与 Vulkan-w-DX12 的设备丢失、有界等待、reset、resize、退出以及 DX12 移除哨兵。补 Vulkan ReleaseFeature 的固定等待，R-03 能力导出的已修部分只回归。绝区零先收错误队列的 DRED、列表名、最后完成位置和 VA，再用切角色与失焦复测。R-08/12/13 的缓存与计时整合按实测收益单独提交。R-07 等遇到确实使用 StoreBuffer 的包再定是否允许跨帧。死文件清理独立查引用和全后端链接。

## 用户手测

当前在位版为 `172C7984`。新开崩铁，保持原画质、晴歌及 FG 配置，按平时方式游玩。若出现停画，记下大约时间、声音是否继续、画面是否自行恢复；本轮无需操作 MI 开关。开发端读取新 PID、运行身份与日志。

本轮公共回归越过原 NVFP4 夹具阻塞，后在 Dx11OutputCopy 旧夹具的未使用参数处停止。已按当前生产复制契约修正夹具并单跑通过 110 项检查。全量尚未取得通过回执。
