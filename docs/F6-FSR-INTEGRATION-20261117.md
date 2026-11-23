# F6 / FSR 最终多机位补丁集成与部署（2026-11-17）

## 当前交付

2026-11-17 03:28 +08，最终诊断桥已原位覆盖既有 candidate-before-sr-ao/FSR-neo-AO.dll。SHA256：6E608FA6169A00FDF3BC07EE140E387FB3D180C22EE486656FE5F4ECEDDD38EF；1,280,512 B。FileId 0x000000000000000000020000001cf2d0 与一条硬链接保持，没有 .next。

03:28 桥部署时，F6 为并行 TAA 会话已部署的 5CEA5C6A6FE231F890E160F90FCDECA658F44A4BE33255BA8A70DCF41F1975B9，33,176,064 B、四条硬链接。该步骤只写桥 DLL。15 项即时保护文件的内容 SHA、FileId 与链接关系均保持，Fsr2TraceColorProducers=1 保持；未修改配置、profiles、启动器选择、数据库、ASI 或 ReShade core。部署过程不查询游戏进程、不操控游戏。

本次完成桥源码集成、构建、离线验证与磁盘部署。实际游戏多机位、闪烁、滤镜画面、NR/FG 组合及性能仍待用户手动新局；不宣称延迟或残影改善。

## 集成内容

- 最终补丁 build/fsr-multicamera-fix-20261117/multicamera.patch，SHA256 0A0F59423979D24DE1B1B838FD0B4256C4CCB282C39934159B7884E55556F1F8。10 文件、5 个生产文件，应用前逐字匹配所有基线；应用后逐文件匹配最终 delta SHA。
- 只接受唯一资源正面归属、唯一交集或唯一 pending bootstrap。多路歧义保留原 Draw 与全部未消费 token，不用最新 generation 或排除法猜机位。
- callsite token 接管路径始终保留原生 prepass。Render 可以在 prepass 后交错到来，上一帧成功或瞬时唯一 token 不能证明稍后归属。
- 保留 PID40244 的 trace 闲时 CPU/history 修复与 producer 单次认证证据。完整集成冻结源 152 项、4,141,309 B，构建后共享源与冻结源逐字零漂移。
- 多路相同尺寸持续同时冷启动时可能持续执行原生 FSR；缺乏正面归属证据时不能宣称 DLSS 已持续接管。

## 本机重编与验证

| 构型 | 真正 CXX 编译项 | CTest | DLL SHA256 | 字节数 |
| --- | ---: | ---: | --- | ---: |
| 正式 NGX ON | 75 | 99/99 | 5B8727FEEB1B97810616F192B67FE6EAE5593593EBA1B9ADFA5E6142CD1E277B | 846848 |
| 诊断 NGX ON | 80 | 111/111 | 6E608FA6169A00FDF3BC07EE140E387FB3D180C22EE486656FE5F4ECEDDD38EF | 1280512 |
| 正式 NGX OFF，FSR 翻译 ON | 58 | 70/70 | 03DBFA7805612E394D2F7524A2216CE8B7A17D08D320284B97648D5BBBC4F640 | 751616 |

三构型 configure/build/CTest 均 exit0，无编译或 LNK 警告/错误。各构型从完整冻结源全新编译；本机 DLL 哈希与交付方不同，使用本机实际产物身份。

正式 ON 与诊断各四项实际 F6 + 固定 ReShade core + NVIDIA DLSS SR 联合像素测试通过：sRGB 正例、gamma 拒绝、unknown 拒绝、guide 拒绝。正例每帧滤镜结果实际进入 SR，拒绝例保持当前普通 SR。首轮使用 ABDA；并行 TAA 部署更新为 5CEA 后，部署检查正确拒绝旧 F6 身份。保留旧八例，重新冻结 5CEA 并重跑八例全部通过，最终部署绑定的是新八例。

固定 core SHA256 为 0CEE63F9C9F13F3AC909C5B4903F4DBB4B719A7AB3B4F13B0DEAF83C814B94F7；DLSS 测试运行库为 3975567B8943C53ACCE397F2B72380092F84F162D00B0D2C7D08A1025C563983。实际宿主证据不等于游戏加载或视觉验收。

交付方 prepass 回归使用提取的生产门及本地 shader FNV 259564FA17877B16，正例保留 marker Draw 与两条 token；旧 D8 负控丢失 marker。没有真实游戏四 prehash 字节码，不把夹具当游戏 shader 身份认证。

## 保存点与失败记录

统一证据根：build/fsr-final-integration-20261117/。

- baseline-validation.json、source-before/：补丁前身份和10文件保存点。
- first-apply-byte-difference.json：首次 apply 后两个未跟踪测试文件被 Git 转为 CRLF；LF 归一全文相同，保留记录后仅恢复交付原字节。applied-validation.json 的最终10项 SHA 全匹配。
- source-final/、source-final-manifest.json、source-after-validation.json：完整152项冻结源及零漂移收据。
- validation-formal-on-diagnostics-formal-off.json 与构建/CTest日志：本机全矩阵。
- joint-current-summary.json、joint-current-*/result.json：最终5CEA联合；旧 joint-* 和 f6-installed/ 保留ABDA证据。
- Deploy-IntegratedBridge.first-parse-failure.ps1：首次脚本生成字面替换错误，解析失败未执行文件写入；修正后重跑。
- delivery-ready-abda-refused.json、protected-before-refused-f6-change.json：并行F6更新导致部署前正确拒绝的保存记录。
- deployment.json、protected-before.json、protected-after.json：实际原位部署、FileId/硬链接及15项即时保护。

## 其他未关闭事项

Rocket 三游戏菜单归属和 shader hook 调查见 [独立报告](F6-ROCKET-THREE-GAME-20261117.md)。本桥更新没有修复该 F6 公共呈现问题。

04:33 +08，F6 独立 BeforeSR 最终 59B3AF6F583DAE1E9811A8559A6ECE7D8933A31F5AD0F64C735ECDA0BD62B8E5／33,208,320 B 已原位部署，四链接与16项即时保护身份保持。最终59B3与本桥6E60的九项NGX／Neo联合回归通过，两个DX11后端的六项浮点像素验证通过；相应 source／test-support 冻结、首帧异步编译宿主修订与首次失败均保留。详见 [独立滤镜交付](F6-BEFORESR-INDEPENDENT-20261117.md)。崩铁／绝区零真实游戏滤镜、NR／FG和性能仍待验收，原生DX11当前只支持F6管理的soleRuntime。
