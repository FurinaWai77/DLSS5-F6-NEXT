# F6 BeforeSR 消费接入（2026-11-15，UTC+08）

本批承接 Neo 的 `BeforeSrV1`，实现 F6 消费侧。源码保存点 `3de42706cf7175d2b5de0ad67ffed34113b72c9d`，已构建、验证，并于北京时间 **2026-11-15 21:22 原位部署**既有 `local/F6-ASI`。游戏实际加载、深度、MXAO、残影及性能仍待用户新局验收。

## 生产改动

- 在现有六参 `F6_NGX_D3D11_EvaluateFeatureV1` 中读取原始 DX11 参数袋，按调用地址解析实际模块的 `Dx11FsrBridge_QueryBeforeSrFrameV1`，不依赖桥 DLL 文件名。只在用户启用了 HoYoShade BeforeSR 时查询；没有注册直连 NGX 回调、重复 Evaluate 或跨帧查询缓存。
- 复制声明到本次调用的栈对象，通过内部 DX11 `EvaluateWithOutput` 显式传递到互操作消费者，不改外部 V1 ABI 或旧 NGX 导出。查询及资源描述仅供本次同步调用；无新资源槽、复制、queue/fence 等待或退休授权。
- 查询核对原始 context/Color/Depth/Motion、ABI、即时 context、纹理尺寸及格式；消费端再次与现有 `SharedInputRead` 保留的源身份、当前区域和实际共享颜色存储格式绑定。相符时使用生产者的深度方向，继续走现有深度 reader 和归还链。
- 支持的显式 SDR 声明不再受全局最终输出色彩空间影响。`unknown`、当前处理链不支持的 linear/PQ、失配身份/区域/typed view/共享格式均不准入。旧桥缺导出或没有当次匹配，仍沿用原路径。
- 有界诊断区分原始/有效 NGX flags、源纹理与共享格式、实际 typed view 格式、transfer、生产者 frame/instance、render/display 区域、最终输出空间与实际准入结果。声明不等于已绑定 SRV，也不等于滤镜已执行。

初次契约交接的 Neo 桥 SHA256 为 `52501389E2AC9E719C6C56B2686BC8A39AD1D9A40AB9C9ECC356083B56FB75FE`；本轮期间桥侧继续更新，最终联测固定副本见下表。接口头除本侧来源注释外与 Neo 保持一致，其声明仍为 `color_transfer=unknown`。**本批因此不会宣称 MXAO 已恢复**；不能靠 IsHDR、UNORM 或最终输出空间替它推定颜色声明。

## NR 和 Reflex 的本轮边界

当前源码已包含 `95d9163` 的原始 RGB／稳定残差同代双槽发布，也已有三帧出生色分离测试。本批将恢复旧短稳定器出生色读取的独立负控纳入公共测试入口，要求两条三帧断言都失败；不重复修改已实现的算法。原预算及真实 GPU／Reset 退休条件保留，关闭细节保留后的微弱残影仍待分层取证。

当前默认 Reflex 路径已把含 GPU 执行的 OS 区间与 GPU 前区间分开，并记录缺 submit 时的 Present 估计来源。本轮只复核相关测试，不重复改归项，也不据此宣称真实队列或总延迟下降；暂停的长期性能目标保持暂停。

## 验证与部署

固定 [OptiScaler.dll](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/f6-before-sr-3de4270/OptiScaler.dll)：32622592 B，SHA256 `B81F992EB024EFCA91729CDA6CBFFC24F2E5E194D61937D8E1CA7235229BA3EF`，ProductVersion `0.1.29-final (3de4270)`，mtime UTC `2026-11-15T13:05:56.2201866Z`。[总回执](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/f6-before-sr-3de4270/result.json)。

| 验证 | 结果与边界 |
|---|---|
| Release x64 | [最终构建日志](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/f6-before-sr-release-final.log)，exit0，52秒；包含 DX11/DX12/DX11-w-DX12/Vulkan/Vulkan-w-DX12 产品后端。原有 C4819/C4250/C4744/LNK4098 等警告保留。 |
| 查询与准入 | [公共回归日志](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/f6-before-sr-shared.log)：BeforeSrInput 最终39检查，覆盖按真实调用模块找导出、原始身份、跨线程/作用域失效、unknown与unsupported transfer、区域及存储/view/transport失配；支持的显式SDR与输出空间独立。 |
| 实际 F6 DLL | [result.json](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/f6-eval-v1-20261115-211046-859/result.json)：interop PID289720、skip PID272352、native PID273444、before-sr PID235584，4/4、均exit0、每项112检查、最终DLL哈希一致。开启BeforeSR的宿主EXE模拟改名桥的查询导出，六次查询原始DX11资源全部匹配；关闭零查询。涵盖真实SR像素、改色、尺寸往返、跳帧及旧ABI。此项不运行ReShade核心。 |
| 固定 Neo / F6 | 桥 `48B99E7126BC1F0EFBCA746905C22D1F9EDCF74DFC50732E86B5D912DF45105B`，宿主 `F3E1FC821C4497CDB6B5349D8F68F35B7E2C1677BAB6C3B1A2A1C4E68EDC55FE`，均在复制前后核对后冻结。interop 普通/resize/skip PID288816/264376/246984；native PID288280/265076/288552，6/6、均exit0、无timeout、使用最终F6。原始回执位于 [interop](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/f6-before-sr-3de4270/neo-fixture/providers-20261115-211908-589/result.json)、[native](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/f6-before-sr-3de4270/neo-fixture/providers-20261115-211955-751/result.json)。这组是纯SR、HoYoShade关闭，不宣称实机BeforeSR查询或滤镜执行。未修改桥生产源码，故未重做NGX ON/OFF桥构建。 |
| ReShade pinned 真核 | 核心SHA `0CEE63F9C9F13F3AC909C5B4903F4DBB4B719A7AB3B4F13B0DEAF83C814B94F7`；color **270398**、depth **270523**、Launchpad/MXAO **75789** 检查通过，含实际像素、深度轮换、反Z、缺深度/错帧/格式拒绝和法线变化。日志分别为 `build/f6-before-sr-real-core-{color,depth,launchpad}.log`。此宿主自行提供声明与深度，不经过真实Neo，也不证明游戏提供了合格transfer。 |
| NR / 生命周期 | [定向日志](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/f6-before-sr-targeted.log)：3816项生产shader WARP、18组运行时用例、38项输出复制、NGX资源翻译通过；滚动出生色负控与新增相邻raw负控都按预期失败，后者命中两条三帧断言。当前算法未改，不把结果归因到游戏微弱残影。 |
| Reflex / 公共回归 | [生产函数抽取日志](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/f6-before-sr-reflex-policy.log)：62项布局策略、12项区间、38项实际报告方法和原生补标通过。公共入口所选 BeforeSrInput/HoYoShadeEffectRequirements/FgHandoffWarp/NrDetailHistoryPolicy 及随后全部 shared regression，exit0；包括1314项WARP handoff及负控、8项连续性Python检查。不是全部可选CPU/WARP套件。另执行 [NrDetailContinuity](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/f6-before-sr-continuity.log)。 |

旧直接宿主显式 Shutdown1 AV、普通 CRT 返回 exit2170 的边界继续保留；本轮真实DLL测试沿用原宿主 ExitProcess，未覆盖 vendor Shutdown。宿主退出方式不是产品 teardown 修复，旧失败说明见 [V1 交付](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/docs/F6-V1-DELIVERY-20261115.md)。

部署为 [DEPLOYED_IN_PLACE](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/f6-before-sr-3de4270/deployment.json)，最终核对见 [deployment-verified.json](D:/CODE/DLSS5_NEXT-workers/f6-rewrite/build/f6-before-sr-3de4270/deployment-verified.json)：既有目标文件ID `0x000000000000000000020000001b42ff`、6条硬链接及9份配置/ASI内容哈希保持，无 `.next`。构建、哈希、文件对象及安装状态已核对；未操作游戏、未改启动器选择、配置、profiles、ASI或ReShade核心，未推送。既有未提交文件保持。

安装桥在本轮部署前后仍为 `13617E0FAAF7DDCAD227A52EA5127844EE9F92D93FC26D0C9345A21FB9C554E9`，本轮未覆盖。它与本轮固定联测桥不是同一身份；没有新局加载标记，不能把磁盘DLL或离线组合当作实际游戏证明。下一场先核F6 `3de4270`和桥身份，再按SR当帧输出→BeforeSR声明→实际深度/MXAO→残影及计时的顺序验收；缺颜色声明时明确停在该层，不要求用户反复切换或用Present绕过。
