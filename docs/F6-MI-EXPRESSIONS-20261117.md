# F6 MI 精确比较与资源空值候选（2026-11-17）

## 交付

**DADD1CF7／33,337,856 B** 已原位覆盖既有 `local/F6-ASI/OptiScaler.dll`，完整 SHA256 `DADD1CF7A5E2C37C4CE3BA9EBE4DFBDD321B106F9DB16096FED8BC0AEE53A689`。部署回执 `2026-11-17T09:33:34.8808102Z`，原 FileId、4 条硬链接、5 项即时配置／状态 SHA 保持，无 `.next`。没有更换启动器构建、配置、profiles、数据库或 MOD 输入，没有查询或操作游戏进程。

部署前发现并行 NR 重构实验版 **4B6D0AC3** 已安装，最终以其已验证完整来源重新隔离构建，仅合入本轮 6 项生产输入和 4 项测试／runner 差异，保留该版 NR、HDR、Look、TAA 及既有 MI 动态参数。Release exit 0，1937 源／构建输入、37 静态库、2 生成头封存零漂移；保留已有编译／链接警告。回退保存点为完整源码／依赖 manifest，不创建新的运行包或启动器版本。

## 实现

- 从巨型 `GimiPlan.cpp` 抽出纯 `GimiExpressionParser.h`，编译器和解析器共用 `GimiCompileDiagnostic.h`，保留源文件／行号与失败分类。
- 追加 `Identical/NotIdentical`，保持既有枚举 ID；`===/!==` 使用 `bit_cast<uint32_t>` 比较完整 float32 位模式，与普通等号同级，最长 token 优先。加载期常量和运行期共用 `Binary()`。
- 表达式 `null` 编译为 `-0.0f` 常量。真实资源的 filter 仍由实际 binding／匹配查询获得：已知空为负零，已绑定但无匹配为正零；资源比较是 filter 值比较，不是指针身份比较。Unknown binding/filter 保持拒绝和回滚。
- `&&/||` 保持 eager，未知右操作数不能靠短路伪造成功。native PRE／POST 保持资源别名准入和原有 draw-query 拒绝。
- 项目全局使用快速浮点优化；仅两个解释器单元 `GimiPlan.cpp/GimiCommands.cpp` 改为 Precise。生产语言 suite 改用 `/O2 /fp:precise` 验证正负零、非有限中间值和有限参数边界。这不声称其他 MI 适配器均已受 Precise 保护。

语义来源为已固定的 [XXMI 065dc746 CommandList.cpp](https://github.com/SpectrumQT/XXMI-Libs-Package/blob/065dc746c21c71ef48bbc93cb6b90b3dcdf766e6/DirectX11/CommandList.cpp#L5236) 及 b0bff3fa 对照；本地引用／SHA 见 `build/mi-internal-start-20261117/reference/manifest.json`。使用上游行为规范，没有复制其指针别名转换。

## 验证

同一个最终 DLL **44／44 受控实际宿主**通过：

| 内容 | 数量 |
|---|---:|
| 两种 factory 路线基础 raster、拒绝、partial、动态参数及新增 exact／exact-present | 28 |
| 两种 factory 路线 × 两个 DX11 后端的 MI＋TAA | 4 |
| 两个 DX11 后端 off／pixel／compute／state-switch，另含 interop Source NR 重构 | 9 |
| HDR 重构开／关、压缩 HDR 重构 | 3 |

新增实际 DLL 条件必须产生独立 GPU 绿／蓝像素和两次物理绘制；清空别名后的错误分支包含非法 draw 负控，全部不执行分支不能通过。真实 t120 reader 和 Present PRE／POST 连续参数增量确认解释器结果被消费，绑定恢复与观察记账继续检查。

优化生产语言／VM **8500**、DX11 plan **40** 项通过；5 个语言翻译单元不依赖 Windows／图形 SDK。覆盖常量／运行一致、正负零、NaN 位模式 helper、优先级、畸形运算符来源、known-null／bound-no-match、Unknown 回滚、eager 查询、native 阶段边界。HDR 相同 90 帧输入，87 帧有 RGB 差异，最大约 0.019043，alpha 与原输入保持；压缩输出日志确认实际执行重构。完整 shared 回归明确跳过。

初始 BE499F74 候选未部署。首次新增实际宿主因测试脚本误用 `post if` 失败；固定上游只允许普通 `if` 中包含 `post` 命令，现测试按真实语法修正，未增加产品特例或放宽拒绝。初始失败和修正回执均保留。最终合版在修正测试上完整复测。

## 用户上一局及剩余边界

用户已完成上一版 8AA915E5 原神 PID98928 测试并反馈“未发现异常”；SR／NR／FG 有成功日志，没有新的创建入口拒绝。FG Off+retain 再次出现 eErrorInvalidState，真实 queue／fence drain 与 FreeResources=eOk 后恢复，此独立问题未修复。MI 输入为空，该局是稳定性回归；加载内存 SHA／退出码未知。证据单列 `build/mi-parameters-20261117/game-98928/post-deployment-game.json`。本次 DADD1CF7 尚无游戏新局画面或性能验收。

固定公开 Core 复查仍为加载成功、编译失败、未执行：原神 21 INI／770 sections 已越过资源比较拒绝，现缺宿主 `$costume_mods`；该 fixture 未导入宿主，不能注入默认值绕过。星铁 4／77 仍在 RenderText 状态拒绝，绝区零 16／357 仍在 `global locked` 拒绝。结果见 `core-probe/YS.json`、`SR.json`、`ZZZ.json`。

本轮是有实执行验证的语言切片，**不是完整三游戏 Core 或 Rocket SetTextures 整包支持**。有序效果可暂停／继续 VM、通用 typed shader／compute、完整调度、Pool／Region／keys 继续按主计划保留。原生 DX12／Vulkan 的 MI 功能未扩展，既有后端随完整 Release 编译保留。无需反复测试相同空 MI 基线。

最终来源 `source-delivery/manifest.json`、验证 `validation.json`、部署 `deployment-verification.json`、总回执 `delivery-receipt.json` 均在 `build/mi-expression-20261117/`。
