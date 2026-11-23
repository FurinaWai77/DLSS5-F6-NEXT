# 皮肤结构模型响应及运行反馈修订（2026-11-17）

当前交付 DLL 为 **6321ECD3205808A0AA278E3B1561FA0A4C944ED98A6EB3865F39E2C012401BD4／33,367,040 B**，已原位覆盖既有 local/F6-ASI。原 FileId、4 条硬链接和部署前后即时采集的 5 项配置／状态 SHA 保持，无 .next。没有修改启动器选择、profiles、用户安装配置或操作游戏。

本轮先以 DADD1CF7 保存点合入修复，部署前检测到并行 NR 移动细节 C485253F 后，保留其全部 5 项源／生成 shader 输入再构建。只认 build/reflex-scene-feedback-20261117/artifact-current、source-current/manifest.json 和当前交付回执；此前 FF362D、0AE541、F75AC4 均为未部署中间候选。共享 dirty 树包含其他会话工作，不能替代隔离源码身份。

## 皮肤结构为什么 20 几乎没有变化

所测模型的皮肤结构参数依赖同层 AutoMask。自动皮肤遮罩关闭时，参数表读回 20 不能证明模型实际使用了该值；报告问题时的游戏配置快照里 base AutoMask=false。另一个独立问题是数值编辑暂存在控件 pending 状态，保存、切页或关闭时未必提交到 Config。

现在所有层使用统一的皮肤控件：有意编辑皮肤结构时，提交 -1～20 的值并开启**该层** AutoMask；仅查看页面不启用遮罩，也不回写范围外的已有值。保存、切页、按钮关闭、快捷键关闭及 HideMenu 共用 pending 提交入口，重置继承会丢弃旧 pending。模型参数记录同时包含请求值、NGX 参数表读回值、遮罩和 Evaluate 结果，明确它是参数记录而非画面验收。

Look 数值框超出拖动范围的有限输入仍保留现有加载／保存／GPU 上传契约。皮肤结构、皮肤细节／光照和皮肤颜色范围 -1～20；模型的 SkinStructure 与后处理 Look 皮肤选项不是同一个参数。

## 实际模型像素测试

使用物理 NVIDIA GPU、实际最终 F6 DLL、TAA Hook → SR → NR，读回完整 256×256 RGBA16F 输出；逐像素检查有限值、alpha=1，以及全部源字节不变。不是只检查 setter 或菜单显示。

NR 模型 SHA 为 CDFA6C1EC784867182164C7836F324F087B5C9F374D0C9FE46F54999FEABF3ED，forwarder 为 346A111F0F5464F0CC910DF48CE8062FD88CC9E895D5B7048432A15FD6EFF8CE；SR 运行库为 3975567B8943C53ACCE397F2B72380092F84F162D00B0D2C7D08A1025C563983。输入为本机 matplotlib Grace Hopper 样图的固定裁剪，来源、裁剪和 SHA 保存在 input-provenance.json。

自动遮罩开启时逐个测试 **1～20 全部整数**，关闭时对照 1／2／5／10／20，共 **25／25**。下表为 sRGB 数值域的平均绝对 RGB 差，基准为 skin=1，不是画质评分或百分比。

| 皮肤结构 | 平均 RGB 差 | 最大通道差 |
|---|---:|---:|
| 2 | 0.005652 | 0.041016 |
| 5 | 0.022064 | 0.109375 |
| 10 | 0.035016 | 0.161133 |
| 20 | 0.040082 | 0.197266 |

另以崩铁预设 A、电影风格、LocalStructure=2／LocalTone=2 测试 2／5／10／20，mask=true；20 相对 2 平均差 **0.042473**、最大差 **0.316650**。重复运行 1／20 的平均差分别为 0.000878／0.000128，明显低于参数变化。mask=false 的小差值在重复运行波动范围内，不能归因于皮肤参数有效。

完整输出、参数回读与 PID 在 model-skin/current-runtime、current-starrail-on-* 和 current-repeat-*；指标为 current-runtime/pixel-metrics.json、current-starrail-pixel-metrics.json，对比图 current-skin-montage.png／current-starrail-strip.png。

**这证明所测模型在离线人像输入上有明显 2～20 响应；游戏内本次加载、二次元人物皮肤识别、画质和性能仍待用户手动验收。**

## 本轮其他反馈

- **崩铁细节保留：** HDR＋GPU 自动曝光＋空间压缩的普通场景网格已与模型压缩网格分开，只有本帧模型成功并完成 unpack／resolve 才能进入历史；保留真实 queue／fence／Reset 退休。该修复已被并行 NR 重构采用，本次合版保留。最终 DLL 的 90 帧 HDR／压缩历史及重构测试 active／usable／recorded 均成立；不代替游戏残影验收。
- **FG 状态与 FPS：** 修复 producer 把 IFGFeature 虚基类地址作为身份、菜单却使用未调整 DX12 派生地址的问题，统一 typed provider identity。实际 producer 方法的 85 项检查覆盖非零虚基偏移；显示以 SDK 观测为准，不用请求倍率推算实际帧率。游戏内最终显示待验收。
- **Reflex：** 嵌套 OwnCallScope 恢复前一 TLS 状态，跨线程设置／统计改为原子，Sleep 观测设备与 SetSleepMode 限帧拥有者分开。设备查询短锁固定身份后在锁外调用 provider；未删除真实 GPU 等待或 Sleep。受控驱动 CPU 和队列／调度测试通过，**没有证据证明原神本次 GPU 前等待或端到端延迟已经降低**；双 Sleep 所有权疑点保留。
- **原神空间压缩：** 所读 PID92532 的 auto 实际解析为默认关闭，不能称为已开启后失效。增加尺寸、pack、guides、model、unpack、resolve 记录。最终 DLL 受控测试 source256、ordinary224、model192，model Evaluate 成功且完整输出读回；这些是离线功能证据，不能代替原神游戏验收。没有替用户修改开关。

## 验证和边界

最终源码保存点含 1943 输入、37 静态库和 2 生成头，构建前后零漂移；Release exit0。有既有 LTO atomic 对齐及默认 CRT 库链接警告，未宣称零警告。

实际最终 DLL：25 项模型 sweep＋6 项 repeat／崩铁预设＋3 项 DX11→DX12 HDR／压缩历史开关＋4 项原生 DX11 SR Hook，共 **38 项支持路线通过**。原生 DX11 HDR NR 扩展测试虽然 SR 像素返回成功，但未执行 NR，历史断言失败；保留失败回执 hdr-current/dlss-history，**不计入通过**。此前合并测试工具目录创建失败，以及 ImmediateExposure＋ExtendedLook 组合首个被测帧未替换的失败也保留，不归入支持路线结果。

生产控件真实 ImGui **25 项**（含活动输入保存、遮罩依赖、继承、只查看不改写）；Look 控件178、Look shader740；FG 输出观测85、Reflex driver seam9、调度1076＋实际 latency adapter780；选定公共 suite 含 MI language8500、队列12、报告62、forwarding35、历史策略138、pacing lifetime323。新 NR 移动细节生产 shader13556 检查和26项历史生命周期通过，两个既有 mutation 验证保留。完整 shared／三游戏／Vulkan 运行测试未执行，未以离线检查替代游戏。

总交付见 build/reflex-scene-feedback-20261117/delivery-current.json 和 deployment-verification.json。旧会话日志、当前磁盘 SHA、离线宿主 PID 与实际游戏加载内存 SHA 分开记录；本版游戏 loaded SHA／画面／性能仍未知。
