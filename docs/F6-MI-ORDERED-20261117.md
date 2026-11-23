# F6 MI 有序执行候选（2026-11-17）

## 交付身份

**12031ACF／33,373,184 B，已原位部署**。完整 SHA256：12031ACF8FD59AB3F302912A9A68C5BA31C1FD625734CFC8E0A796AF71B178E4。既有目标为 local/F6-ASI/OptiScaler.dll；部署按真实文件占用处理，原 FileId 与 4 条硬链接保持，5 项即时配置／状态 SHA 未变。实际状态、时间和 .next 见 deployment-verification.json。没有查询或操作游戏进程，没有修改启动器构建选择、数据库、配置或 profiles。

从 DADD 保存点开始实现，期间安装基线先推进到 C485253F，随后到 6321ECD3；最终按 6321ECD3 的完整源码保存点保留 NR 移动细节、皮肤 pending／AutoMask、FG 身份和 Reflex 修订，再叠加本轮 MI 差异。保留 1943 输入、37 静态库、2 生成头，最终构建和封存无漂移。构建标签从封存头读取为 #define VER_BUILD_COMMIT "1cbd3be"，不是 DLL 唯一内容身份。

合版首次增量编译发现菜单直接使用 ProviderIdentity 缺少对应 include，已补直接依赖。清理范围只限 final-isolated/build 的 obj/out/temp，随后全量 Release 编译 exit0；保留既有警告。首次失败 build-delivery-incremental-failed.log 仍保留。先前 035D2540 合版及其 48 项通过是历史证据，未部署；不混作本最终 DLL 测试。

FDAC7639 合版首次宿主复测的原生 pixel／state-switch 在首个计数帧触发真实 GPU Busy，保持原画面，分别只取得17／16个灰色帧，原逐帧断言失败。失败回执 delivery-taa-native 保留。测试夹具现于第5个预热帧之后用自己 immediate context 的 D3D11_QUERY_EVENT 等待本宿主预热提交完成；没有改生产 Busy 拒绝、资源池、逐帧像素断言或 deliberate invalid-jitter 测试。保存点覆盖此测试修正，最终按 delivery-checked-* 的新 PID／同 DLL 身份复测。

## 实现与边界

- 单一生产解释器改用预分配 Frame／PC／调用栈；BeginDraw／ResumeDraw 在真实内容效果和唯一原始边界暂停，宿主提交并接受当前段后才继续同一调用。
- 保留 run／check、PRE／POST、this 和精确原 binding provenance；变量、资源 alias 和参数 journal 按已接受前缀提交，后段拒绝只回滚未提交段。
- 同一 retained packet 通过 Extend／Commit 追加并保留 owner；真实 owning immediate context/fence 继续决定 GPU 退休。CPU 返回、Present 或 ACK 不证明完成。
- 参数页只追加上传新 reader，前缀 reader 不覆写；整次 continuation 只捕获一份游戏管线并在结束时恢复。SO planned/issued 累计保留。
- 发出效果后失败仍 consumed；不确定操作进入 quarantine，外层不能补画原请求。普通后段语义拒绝保留真实前缀，以所属 GPU fence 正常退休。

这是有序 Draw 执行切片。未增加 GPU 内容到 CPU 的 store/readback，不把旧 shadow 当本帧结果；通用 compute、完整三游戏 Core、Rocket SetTextures 整包、Pool／Region／keys 和游戏内 MOD 验收仍待后续工作。原生 DX12／Vulkan MI 未扩展，既有后端随完整 Release 编译保留，运行测试边界分开记录。

## 验证

最终同一 DLL **48／48 实际图形宿主**通过：两条 factory 路线各 16 项 raster，共32；两条 factory 路线和两个 DX11 后端 MI＋TAA 共4；两个 DX11 后端 TAA／NR 共9；HDR 历史开／关与压缩重构共3。

正常 ordered 用例每条路线四次本帧常量 query，均 before_effect=0，真实 t120 前后 reader 保留各自值，GPU 像素为绿／蓝。ordered-failure 在已绘制绿色前缀后故意执行非法后段：每帧只一次 MI 绘制，另一半保持黑色，原始红色没有重放。partial 通过真实 capture revocation 到达 quarantine，恢复和参数、观察／depth 计数也在宿主内断言。

优化语言／VM 8540 项、DX11 adapter 40 项通过，5 个语言翻译单元无 Windows／图形 SDK 头；这些 MI 输入与最终封存逐项同 SHA。FG 实际 producer 方法的 mocked SDK 检查85项通过。HDR 同输入90帧开关对照有 85 帧实际 RGB 差异，alpha与源输入保持；压缩日志确认实际执行重构。完整 shared 明确跳过。只读 Sol high 复核指定 owner／executor／参数文件，0项具体缺陷，已关闭；不把审计当运行证明。

## 用户反馈和下一步

上一局原神 PID73040 的“未发现异常”与单独日志绑定在 build/mi-expression-20261117/game-73040/post-deployment-game.json，SR／NR／FG 有执行证据，但 MI 配置为空，只是常规稳定性回归。并行 NR 画质不佳反馈保留，不被这条总体反馈覆盖。

本最终 DLL 的游戏加载内存 SHA、显示帧、画面和性能均未验收。用户手动重开后，可先按原设置进入场景、转视角、切菜单和正常游玩，作为本合版回归；不要反复要求相同空 MI 输入证明 MOD 功能，也不要让用户填写已知不支持的整包配置。完整 MOD 测试须等相应 Core／代表 Mod 的依赖与执行闭合，再交付明确输入。

总回执 build/mi-ordered-20261117/delivery-receipt.json；源码 source-delivery/manifest.json，验证 validation.json，部署 deployment-verification.json，代码保存点与共享源码合入回执 shared-sync.json 均单列。
