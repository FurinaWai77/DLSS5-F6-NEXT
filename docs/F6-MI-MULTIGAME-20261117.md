# F6 MI 三游戏公共入口与基础契约（2026-11-17）

## 交付身份

**8CBC5316／33,387,520 B，已原位部署**。完整 SHA256：8CBC53167F1DF96D17BBB110D13AAF9A819510AAE1257D26F4AC730A98F8B3DA。继续使用既有 local/F6-ASI/OptiScaler.dll，部署按文件实际占用处理；FileId／4 条硬链接、5 项即时配置／状态保持。本次未部署桥。未启停或操作游戏，未替用户选择启动器构建或修改配置、数据库、profiles。

当前合版从已部署 BED9894C 的完整保存点隔离实现，随后将并行已部署 D1197720 的三项 TAA 常驻控件输入精选保留。本轮不覆盖共享树其它 WIP，1948 项输入、37 静态库和2生成头完整封存，零漂移。初版 1C0ADAB0／112宿主通过属于旧候选；随后补齐状态隔离和界面门控，最终仅以下同 SHA 回执计入本版。

## 实现

- `MiGame.h` 按实际进程 basename 识别原神、星穹铁道和绝区零。Runtime 与 MI 面板共用该规则；默认关闭、显式选择及全部资源／执行准入保留，未知进程不开放。可见面板名统一 MI，原 ImGui 稳定 ID 和 `[GIMI]` 兼容 schema 保留。
- 三游戏共用现有 compiler／VM／DX11 执行器，不复制各游戏工程。原神 GIMI、崩铁 SRMI、绝区零 ZZMI 是分别验证的 Core 契约；目录和旧 API 名不代表只做原神，也不代表完整 Core 已兼容。
- 全局声明解析收敛为一个结果，规范名字、persist／locked 和来源供声明收集与有序初始化共用。locked 初值可读，普通赋值／PRE／POST／store／固定 Key 目标统一拒写；持久化不收集 locked 项，声明默认值不被旧文件覆盖。
- 文本 RGB 源因子类型化为 SRC_ALPHA 或 ONE，目标保留 INV_SRC_ALPHA；alpha 保留 ADD ONE ZERO。Load 为每条原 TextPrinter pipeline 创建不可变 blend state，绘制按真实声明使用；没有按游戏名改色、改源 INI 或放宽 shader 字节认证。
- 持久化位置由 Session 的实际游戏身份传递。原神旧 GIMI/Genshin 路径保持；StarRail 与 ZZZ 各自独立。生产选择 LocalAppData，测试只用夹具目录；首次导入、已存在文件权威与未知字段保留规则保持。
- 参数 reader、格式化 CS→GS 资源身份、真实 backbuffer／context、完整状态恢复及实际 queue/fence 退休未放宽。部分失败 consumed/quarantine 与原请求不重放继续沿用。

## 验证

Release exit0，保留既有编译／链接警告。最终同一 SHA DLL **112／112 实际图形宿主**：三种实际 exe 名各32项 raster（native／wrapped）共96；MI＋TAA 两后端4；TAA／NR9；HDR开／关／压缩3。这些是自有隐藏测试窗口和合成输入，**并非三款真实游戏 MOD 验收**。

8618项语言／VM、40项adapter通过；5个语言翻译单元不引入Windows／图形SDK头。文本GPU 185项，WARP／物理硬件各4次原始TextPrinter半透明绘制，两种混合顺序均符合独立RGB／alpha公式，逐次恢复OM、viewport和topology，真实绑定backbuffer读冲突仍拒绝。68项真实文件导入／保存／重载检查证明三游戏同名变量独立、locked+persist不阻止加载且拒写；6361项实际本地化检查通过。独立只读Sol high复核发现的两项状态问题已修，后续具体缺陷0项，已关闭。

HDR同输入90帧对照有90帧RGB贡献，最大差0.029541016，alpha／源输入保持；压缩重构实际执行。三游戏所有ordered query均在已提交效果后；后段拒绝保留前缀且不重放原draw。完整shared回归明确跳过。

## 三游戏 Core 的当前边界

| 固定Core | INI | 实际首拒绝 | 下一步 |
|---|---:|---|---|
| 原神 GIMI | 21 | `$costume_mods` 宿主变量未导入 | 闭合明确原始HostRoot与真实代表Mod依赖 |
| 崩铁 SRMI | 4 | `main.ini:5` 的非GIMI固定Key契约 | 共用输入／按键owner；后续BatchedPose compute与消费 |
| 绝区零 ZZMI | 16 | `HP bar/hp.ini:74` 的UAV store | 本帧真实compute结果读回、可见时序和位运算；后续Pool／Region |

崩铁已越过旧RenderText混合拒绝，绝区零已越过locked声明拒绝；三者仍是compiled=false、executed=false。未知依赖继续拒绝，没有空实现、虚构值或跳过Core来冒充支持。完整Rocket SetTextures整包、通用compute／GPU store、Pool／Region和通用keys尚未完成。

## 用户回归与后续

上一版原神PID15028／20:28:24–20:29:45 +08用户反馈“未发现异常”；日志有639行SR Evaluate、618行FG成功及NR记录。MI INI／组件为空，仅常规稳定性回归。仍有1次FG Off+retain eErrorInvalidState，独立NR画质反馈保留；加载内存SHA和显示性能未知。采集期间安装推进到BED9894C，不能把采集时磁盘SHA当这局内存身份。

本版新局加载、界面显示、画面与性能待手动验收。无需重复相同空MI局作为MOD验收；下一步先补SRMI按键和ZZMI真实compute结果契约，再交付明确代表MOD输入。总回执build/mi-multigame-20261117/delivery-receipt.json；源码／测试／部署／共享合入分别留证。
