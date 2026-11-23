# 崩铁 SRMI：Rocket 原包接入进度

## 2026-11-23 晴歌实机结果与画面卡死

用户确认部署 `3DE3F515` 后晴歌贴图恢复，本次测试未再出现大多边形。安装位读回 SHA256 `3DE3F5155CEEFF4AACEC41BB398EEC91D3EBE8B291AEC27B7A60C4EF58ED371A`。测试中仍遇到画面冻结、声音继续。

崩铁 `20261123-182304_StarRail_139912` 在北京时间 18:35:06 的源帧 11398 请求 FG Off+retain，返回 `eWarnOutOfVRAM`。同秒重试后 F6 将 provider 隔离至进程退出。完整 OptiScaler 日志从 18:35:06.145973 到 18:35:57.683223 共记录 898 次 `fg Present failed: 887A0001`，期间 SR Evaluate 和跨 API 复制仍继续。会话快照 `opti-configured-784CEF0274B47D8E-OptiScaler.log` 第 90627 行为首次 Off 失败，第 90657 行为隔离。记录能定位持续停帧的路径，触发首次退出的条件及当时的显存预算仍未证实。回归应覆盖 Off 请求未获确认、provider 隔离后的源帧呈现和旧资源的真实 GPU 退休。

2026-11-22：Rocket `Mods/SR/知更鸟•晴歌` 与原版 `Config/SR/d3dx.ini` 不改文件，完整 7 份 INI／224 节通过加载，头发 A、脸 B、身体 A 的实 DLL 离屏绘制与参考像素一致。**这是整包加载与代表绘制的离屏结果，不是完整角色的游戏画面验收。**

## 2026-11-23，PID 171256 的身体材质漏换

11:09:52.686（北京时间）的截图对应崩铁 PID `171256`。启动器注入路径和 09:16:33 原位部署回执都指向 `A3D9A732`。相隔约 58 ms 的彩色采样帧 `461034915002` 中，Body D/B/C 的父绘制 `799662/799663/799664` 已提交晴歌的 `vb1`，步幅 28。最终 `ps-t2/t3` 仍为原版 `DF6001E1/E65EEA6F`，原包对这两个哈希配置了漫反射和 LightMap 替换。Body A 的 `800442` 走 `$FullSuit=1` 的 `1812@7248` 子绘制，最终 `ps-t0` 也仍为原版 `20834E74`。采样记录的入口为 `unobserved`，最终绑定有可回查的 SRV 身份。单张截图中未见此前的大多边形。[原位回执](../build/zzmi-world-20261123/deployment-receipt.json)

旧 DLL 用原包做离屏对照。普通 PS 通过，去掉 `RDEF` 或加入 TBuffer 均可使纯贴图规则漏换，Body B 的三张贴图各相差 768 像素。DX11 MI 在 PS 创建时从执行指令读取 SRV 和采样器声明，按槽位保留资源类型。已认证的 `Texture2D<float4>` 槽仍走有序 `CheckTextureOverride` 与原 DDS 校验。用同一探针跑 Release 候选 `006AF0F2`，三类 PS、四种资源格式、Body A–D 的 48 组均逐像素一致，原绑定恢复及无关绘制通过。[旧版去反射表](../build/srmi-live-material-171256/installed-stripped/pixels.log) · [旧版 TBuffer](../build/srmi-live-material-171256/installed-tbuffer/pixels.log) · [候选 48 组](../build/srmi-live-material-171256/verify-006AF0F2-121924660/material-results.json)

原包 Body A 离屏另用真实索引和 `vb1` UV 采样。修正夹具的 `t2` 绑定和位置流步幅后，`A3D9A732` 在材质像素断言失败，`006AF0F2` 的四条 DX11 路径通过。候选还通过 Resize 前后 64 组像素、四路后台缓冲、FG 运动、Mini 优先级和 20 项原神材质回归。[Body A 差分回执](../build/srmi-live-material-171256/mesh-t2-stride-124346051/mesh-results.json) · [Resize 像素](../build/srmi-live-material-171256/verify-006AF0F2-121924660/resize-pixels/pixels.log) · [通用回归](../build/srmi-live-material-171256/verify-006AF0F2-121924660/host-results.json)

同一来源帧的 GBuffer 样本中，Body B/D 的额外贴图绑定在 `ps-t6/t7`。原版 Core 的 `CommandListSkin` 在 IB 之前检查 `ps-t0` 到 `ps-t5`，对应的材质在后续颜色绘制出现在 `ps-t4/t5`。该帧的 Body C 颜色绘制 `800388` 还在 `t4` 读原版 `A9E31836`。按两种通道实际槽位运行离屏夹具，Rocket 的三个 PS 变体每组均有 35/35 组像素符合原包参考。旧 F6 在普通 PS 下同样全过，去掉反射表或混入 TBuffer 后三组均为 0/35。初版探针把 `t6/t7` 算作 `CommandListSkin` 应换的槽并给未换槽填了不同的参考纹理，已改用同一份原 SRV 作为参考。[通道与槽位](../build/srmi-live-material-171256/live-frame-133431238/part-evidence.json) · [Rocket 与 F6 像素对照](../build/srmi-live-material-171256/live-pass-parity-132941436/results.json)

13:38:05（北京时间）部署会话已原位更新共用安装位，崩铁缓存读回同一 SHA256 `DE39482A0EBCDB203052261EEDF86A7F30EFD08AD8706DCAA10195B8369C831F`。从安装位复制该 DLL 后，七种实机布槽、五种源纹理格式及五种 PS 变体共 175/175 组像素通过，F6 绘制后恢复了进入时的 SRV 和采样器。崩铁新局尚无日志。[原位回执](../build/zzmi-remielle-20261123/deployment-receipt.json) · [安装读回离屏结果](../build/srmi-live-material-171256/live-pass-parity-132941436/de39482a-readback-134104878/results.json)

F6 的持久值为 `FullSuit=1`、`SockCL=1`、`Sleeves=1`、`Cuffs=1`、`ArmStraps=2`。Rocket 保存的后三项为 `2/2/0`。按 F6 保存值和原包索引，躯干涉及 Body A `1812@7248` 与 Body D `15786@299184`，两侧前臂裁剪覆盖 Body C `5184@279549`、Body D `1086@3846` 和 Body D 跨两侧的 `159222@442890`。其中先前观察的 Body C `25872@206748` 和 `22752@232620` 受 `ArmStraps` 分支控制，在该持久设置下不会提交。用原包位置、`vb1` 和 IB 做合成姿势裁剪，旧版去反射表后 12/12 组漏换且覆盖仍在，安装版 12/12 组逐像素符合参考。夹具 TEXCOORD0/1 使用字节偏移 4/12。该组的实机 IA 布局仍待捕获。[分件重放](../build/srmi-live-material-171256/live-outfit-replay-134534437/cases-135434647/results.json)

补充对照把 Rocket 沙箱的换装值对齐到 F6，并核对原 INI、VB、IB 和 DDS 共 14 份文件逐字节一致。两套离屏探针各覆盖 6 个躯干／前臂裁剪和两路 UV。其中一套使用与该局 Body B/C/D 彩色父绘制哈希一致的原生 VS `BCAB0367EBD6D16C`，保留它通过 `CB4[1].yz` 选 UV 的逻辑。两套的材料像素结果均为旧版 `A3D9A732` 0/12、安装版 `DE39482A` 12/12、Rocket 12/12。三者 UV 输出各为 12/12。故意绑定错误的 UV 缓冲时 12/12 可检出。互换 UV 通道时 8/12 有差异，另四组的裁剪区域在两路 UV 下输出相同。[对齐换装与原生 VS 的离屏回执](../build/srmi-live-material-171256/live-outfit-replay-134534437/aligned-rocket-actual-vs/results.json)

这组原生 VS 对照仍使用夹具 IA 描述、受控投影和 `CB4`、合成的无反射表 PS。Body A 仅为对照复用该 VS。实际着色仍需新局的 IA 布局、`CB4` 和颜色子绘制证据。已在 9,281 份本机 DXBC 中按完整 MI 哈希查找，未找到相关材质 PS。

该局 134 份留存 PS 中 133 份省略 `RDEF`。留档匹配到 Body B/C/D 的 VS，缺少相关身体 PS 的精确字节码。现有日志每个彩色父绘制采第一个子绘制。下一局先用现有 F6 换装选项复测同一场景。若局部仍错，在同一源帧按部位回查写色像素对应的实际 IB 子段、IA 的 TEXCOORD 输入和最终 SRV，并记录两个引擎的换装值。大多边形仍需用转身时的画面确认。

## PID 21436：上一帧蒙皮与 FG 运动

2026-11-22 16:09:24（北京时间）导出的 FG 源帧 `2538→2539` 对应 SR Evaluate `2537→2538`，两次 `Velocity` 标签均为 `eOk`。两张实际标签运动图已出现大片异常运动，读回采样的最大运动约为 112 和 101 个渲染像素。导出记录磁盘 DLL `5DC4AF99`，进程内 SHA256 未采集。导出带有 NGX 输入运动的资源身份，仍缺同帧写入它的原生 RTV、draw 及 MI 分件，暂无法判断两块多边形来自原模型还是替换绘制。

同局 MI 会话 `621` 在 16:08:06 的 `392528738535` 帧拒绝读取 `vb3`。Hair A（对象 `17568`）、Face B（`17560`）和 Body D 索引范围（`17564`，共用 `_IB_SkinCheck1`，`first=31575`）都读到上一帧 `392528691199` 写出的私有蒙皮缓冲，版本均为 `r3`，没有记到覆写或漏记。这三条拒绝早于导出的 FG 双帧。Body A、B、C 后续有替换提交样本，导出帧缺分件 sample。Body A 的 `ps0=other` 只记录槽内有绑定且未识别为包内静态贴图。

崩铁索引绘制的实际 `vb3` 可读上一成功 Present 对应的隔离输出。实际 `vb0` 须由当帧生成，两次写入须使用相同的包内位置与权重资源。执行器检查实际绑定配对、步幅和写入范围，两份对象经原有 GPU 提交与退休路径持有。之后的原生覆写、过期帧、会话或版本不符仍拒绝。

Release x64 候选 `6CA3C4DA` 以原位 `5DC4AF99` 的隔离源码构建。离屏对照使用本局捕获的四权重 CS、Rocket 原 `BatchedPose.ini`、合成双姿态和独立光栅参考。旧版在同一准入点拒绝，运动覆盖为 0。新版 native、wrapped、interop、interop-wrapped 四路均有 600 像素覆盖，整张 64×64 运动目标与各自参考逐像素一致，反向切换也一致。原生覆写及隔两帧的姿态均被拒。崩铁姿态、`b0`、未改原包、遮罩／面板和原神 SO 运动合计 24 项实 DLL 离屏用例通过，捕获跟踪单测 353 项通过。验证文件在 `%TEMP%/f6-srmi-motion-21436/verification.json`。

部署会话于 2026-11-22 17:44:23（北京时间）将 `6CA3C4DA` 原位写入 `local/F6-ASI`。开发会话独立回读安装位和三个游戏缓存，完整 SHA256 均为 `6CA3C4DA970142DA3CB3B89E88BD4C957FA6B2C957E107BBFC20D7EE6D29690D`，四条硬链接共用原 File ID `0x000000000000000000020000001b42ff`，四处无 `.next`。部署回执在 `%TEMP%/f6-srmi-motion-21436/deployment-receipt.json`，新局加载及画面待复测。

两张导出源帧的 FG `Result` 至 `Present finished` 日志间隔分别为 32.210 和 34.959 ms。这段 CPU 墙钟包含 Present 收尾。两帧均缺 MI hook 耗时和可归属的 GPU 队列数据，卡顿原因仍待查。实机复测时分别记录运动大多边形、分件材质和卡顿。运动与材质需把同一源帧的原生写入目标、实际 draw、MI 对象及 PS 槽绑定串起来。

## PID 154816：蒙皮常量争锁修复

MI 会话 `621` 的 `1C932707D4D8DF41` 拒绝样本：`b0` 对象 `31387` 分配 4,864 B，实际绑定 `first=288/count=16`，可读窗口 256 B，调用方和替换均只需 96 B；日志却记录 `b0State=unavailable`、可信 0 B，候选顶点输出为 `16962`。实机证据未区分 Map 与写入争锁，也未把这笔派发关联到具体部件或截图帧。

用当局捕获的真实四权重 CS、相同 `b0` 窗口和受控创建争锁复现：旧版 `8359E807` 的原生 DX11 负对照在真实 `UpdateSubresource1` 后拒绝该绑定，丢失替换绘制。修复只让同一即时上下文、纯 `DEFAULT` 常量缓冲的写入争锁撤销 CPU 镜像与已准备绘制，不永久封锁实际 GPU 常量绑定；仍拒绝短窗口、映射、错误所有者和旧 CPU 回执。新版四条 DX11 路径均画出刚上传的新姿态，64 B 短窗口仍被拒并可恢复。

合版 `36A1ADAF` 保留在位版 `EC818B97` 的并行生产增量。Release x64 通过四路共 20 项崩铁 SRMI、8 项有序常量读／Map 和 9 项并行 DX12 离屏回归。[验证回执](../build/srmi-constant-20261122/combined-verification.json)

部署会话已原位更新既有 `local/F6-ASI`。安装位和三处游戏缓存读回相同 SHA256，保留原 File ID 和四条硬链接，四处均无 `.next`，16 个受保护文件未变。游戏新局加载和画面未验证。[部署回执](../build/srmi-constant-20261122/deployment-receipt.json)

材质对照以未改原包的 Body A 索引、UV 和 DDS 测试 `ps-t0`：哈希命中与未命中均和各自参考像素一致，旧版也通过；真实 `ps0=other` 的绑定身份仍未知，不能排除其他部件或 pass 的材质错误。两块随角色转动的大多边形尚未归因到具体运动目标写入，卡顿也未归因到 MI：SR 同步提交和 FG SDK Present 的 CPU 墙钟尖峰不等于 GPU 排队。本轮未调整 FG 运动缩放、翻转或增益。

游戏已由用户退出，未导出新帧对。下次手动进入同场景时，在「FG 运动 → 预览详情／离线双帧」导出连续源帧对。先检查 FG 实际收到的运动数据是否已包含异常；要区分原模型和 MOD 写入，另需同一个源帧内的原始运动目标、写入 draw 和 MI 对象身份。头发与 Body A–D 分别记录首个断点，不跨帧或跨部件拼接。

## PID 84424：闪回争锁与批量蒙皮

`22FA78D1` 对应的崩铁 PID `84424`、MI 会话 `621` 已出现 Body A–D 的替换提交。帧 `377755147199` 的 Hair A 从 `vb0` 读取对象 `17823` 时遇到写入跟踪争锁，替换被拒；同帧的批量 CS 成功写的是另一个对象 `17825`，不能拿它当该笔绘制的姿态凭据。实机没有记录当时哪个线程持锁。另有 243 条 `1C932707D4D8DF41` 的粗粒度预检拒绝，旧日志没有同帧输出对象、`b0` 窗口或具体失败条件，不能归到 Hair A 或关闭面板的那次操作。

Release x64 `5A641E2E` 在安装基线 `22FA78D1` 上把创建线程的贴图哈希和 VS/PS/CS 反射移出渲染所有者锁；发布时重新核对捕获代次、对象和字节预算。四路夹具用同一份真实四权重 CS，精确暂停后台 MI 反射，随后做蒙皮和索引绘制。旧 DLL 四路均在第 3 帧报 `WriteContention` 并丢失该笔替换；新 DLL 同帧各提交一次，600 个覆盖像素与独立参考一致，原版缓冲不变。[旧版负对照](../build/srmi-overlap-20261122/old-final-overlap/results.json) · [新版四路](../build/srmi-overlap-20261122/final-overlap/results.json)

批量预检拆分为着色器布局、常量窗口、顶点数、姿态 ID、派发维度和顶点覆盖。按着色器、命令和原因采样，附同帧号、候选 UAV 对象、实际 `b0` 窗口与可信字节数。不改准入规则，不读回 GPU 常量。四路用例给绑定窗口剩余 64 字节而调用方和替换都要求 96 字节：拒绝当帧的重复蒙皮，旧结果不能再读；恢复完整窗口后，同一帧的重新派发又与参考像素一致。这验证了拒绝和恢复行为，不证明实机的 243 次就是窗口不足。[短窗口四路](../build/srmi-overlap-20261122/final-preflight/results.json) · [未改原包四路](../build/srmi-overlap-20261122/final-sr-package/results.json)

同一候选共通过 24 项离屏检查，包括四路原包透明遮罩、原包 `/` 面板绘制及原神 GIMI 上一姿态运动回归。[完整验证回执](../build/srmi-overlap-20261122/verification.json)

## 合版 8359E807 已原位部署，实机待验

合版基于当时已安装的 `B0344D40`，只合入本轮 SRMI 改动。崩铁四路共 20 项离屏检查通过：创建争锁、短 `b0` 窗口拒绝与恢复、知更鸟整包代表绘制、透明遮罩和换装面板。[合版验证回执](../build/srmi-overlap-20261122/merged-verification.json)

部署会话已原位写入 `local/F6-ASI`。独立读回安装位与三处缓存，均匹配 `8359E8075D18897A3DA869B0C2BD99A6B3F2830716AFA332D4A89285F3667BF7`，原 File ID 与四条硬链接不变，无 `.next`。[部署回执](../build/srmi-overlap-20261122/deployment-receipt.json)

两块随角色旋转的大多边形、贴图错位、原包 `/` 面板关闭及 FG 运动异常尚未定位到同帧绘制或资源。包的 `_IB_SkinCheck1` 刷新 `$ActiveCharacter`，若下一帧未刷新，包的 Present 逻辑可以清掉菜单；尚未捕捉到用户遇到的关闭帧。实机另外记录 SR `srSyncSignalSubmit` 160.864 ms 和 FG SDK Present 90.973 ms，为不同调用的 CPU 墙钟耗时，非 GPU 队列耗时。下一次实机用未改的设置分别观察转镜头的头发与身体、两块多边形、切人返回、`/` 菜单以及 FG 运动和卡顿；出现异常时记发生时间。

## 11-22 09:37 实机同帧顶点读取断点

崩铁 PID `138640`、MI 会话 `621` 使用隔离版 `01243EC9`。用户看到两块随角色旋转的巨大多边形。帧 `369085353037` 中身体、头发和脸均写出私有顶点，随后在读取 `vb0` 时被拒。身体对象 `19939` 的首次拒绝落在 BodyD 段，头发对象 `19947` 落在 HairA，脸部对象 `19943` 落在 FaceB、FaceC、FaceA。五笔拒绝的资源版本和写入帧都相符，当局无对应替换提交样本。两块多边形尚未定位到具体绘制和顶点。

旧版将捕获范围内的资源更新序号纳入每个计算顶点写入凭据。用真实四权重计算着色器和同帧的无关动态常量缓冲 `Map` 离屏复现，旧 DLL 的皮肤顶点对象、版本和帧号都相符，仍拒绝替换读取。修复将凭据的失效归到该顶点对象本身：实际写入撤销旧版本，漏记该对象的写入则作废凭据，下一次完整蒙皮重新发布。同帧、会话、版本及实际写入范围仍参与校验。[旧版负对照](../build/srmi-write-receipt-20261122/old-dll/results.json)

`BD3A43C7` 的四条 DX11 路线通过 28 个离屏用例，覆盖单组和多组真实计算着色器、两种顶点缓冲容量、原包的代表分件绘制、遮罩和面板绘制，另通过 330 项资源跟踪检查。完整衣装、两块多边形和 `/` 面板交互待新局验证。[验证回执](../build/srmi-write-receipt-20261122/verification.json)

部署会话已把 `BD3A43C7` 原位更新到 `local/F6-ASI`，保留原 File ID 与四条硬链接。开发会话读回安装位和崩铁缓存，SHA256 均与候选一致，两处均无 `.next`。[部署回执](../build/srmi-write-receipt-20261122/deployment-receipt.json)

## 11-22 08:57 实机蒙皮写入与顶点隔离

截图对应崩铁 PID `149344`、MI 会话 `621`。本局单组 CS 写入 `u0`，多组写入 `u2/u4`，三个目标均为 `isolated=false`。截图后约两秒统计为 28019 次规则命中、0 次替换提交。末次身体共用入口命中 49536 次，HairA 命中 15890 次，FaceA/B/C 分别命中 1778、12330、3508 次，仍缺同帧分件替换绘制。另有 645 次多组派发在姿态、常量或派发尺寸预检时被拒，旧日志没有细分条件。

在 `90216BDB` 上用真实四权重调用和原版 Core 回放，将身体缓冲创建时机从选包前移到选包后，实际容量由 969240 变为 8300160 字节。旧版会将替换蒙皮写回已够大的游戏 VB，让后续使用原版索引的绘制也读到替换顶点。这个错配与原神 GIMI 的回退问题一致。截图里的长三角尚未逐笔归属。[旧版完整尺寸对照](../build/srmi-isolated-20261122/old-full/results.json) · [GIMI 历史对照](F6-MI-ROCKET-LIVE-20261119.md)

修复版 `01243EC9` 将游戏目标上的替换姿态统一写入私有顶点缓冲，仅供有同帧、同对象和同版本写入凭据的替换绘制读取。选包前后的两种容量均验证了原版缓冲字节、原版绘制和独立姿态参考像素。四路 DX11 共 20 个用例通过。对每个已命中规则，首次索引绘制顶点读取拒绝会记录实际槽位、步长、偏移、对象和写入版本。[验证回执](../build/srmi-isolated-20261122/verification.json)

## 11-22 07:56 复测与蒙皮修复

崩铁 PID `146892`、MI 会话 `621` 加载了知更鸟整包。用户看到头脸和拉伸到地面的碎片。日志第 68344–68351 行记录 38111 次部件命中、0 次替换提交。身体共用的 `_ib_skincheck1` 命中 22735 次，无法分到 BodyA–D。HairA 命中 7296 次，FaceA/B/C 分别为 813、5657、1610 次。头发和脸的绘制来源仍待实机验证。

从当局导出的六份原始计算着色器中，单组各声明一个输出，多组各声明五个输出，均省略反射资源表。旧版 `20C64F41` 对真实四权重单组、多组调用都能匹配字节码哈希，却将输出掩码记成零，进入原包命令之前即返回。修复从 SM5.0 可执行声明读取 UAV 寄存器和 CB0 声明长度，同时检查静态链接。无法解析的调用沿原生写入跟踪路径处理。回放还复现了单组调用完整绑定 16 字节 CB0 时的第二处拒绝。修复保留实际绑定窗口，让替换着色器按 DX11 语义读取越界常量；只接受完整的调用方短窗口。

修复版 `90216BDB` 合入安装基线 `665D865B`。新旧对照使用从 PID `146892` 导出的两个四权重 DXBC、原版 `BatchedPose.ini` 和受控的顶点、矩阵及缓冲绑定。旧版两组各 12 帧均无替换。修复版从单组 `u0` 或多组 `u2` 写入，随后索引绘制从同对象、同版本、同帧读取 `1200000:1200120` 字节，两种姿态连续四帧与参考像素一致。单组 16 字节窗口和多组 96 字节窗口均覆盖。四条 DX11 路径共 8 个真实调用、8 个合成调用和 4 个未改整包代表绘制用例通过。[验证回执](../build/srmi-cs-20261122/verification.json)

复跑真实调用时，使用 `tools/tests/Test-MiRaster.ps1 -Game StarRail -Cases srmi-dispatch-resize`，通过 `-SrmiCaller` 传入该局单组 `CS-777ED4E220E667C7.dxbc` 或多组 `CS-B76CAB4AACADF8D6.dxbc`，同时指定 `-GimiHostRoot`、`-Artifact` 和独立的 `-OutputRoot`。实机验收观察躯干、四肢与脚边碎片，切人返回后再用原包的 `/` 面板换装。

部署会话已将 `90216BDB` 原位覆盖到 `local/F6-ASI` 并核对四条硬链接，开发会话另行回读崩铁缓存 SHA256 一致，无 `.next`。修复后的全身画面与换装交互待用户重启崩铁后手动确认。[部署回执](../build/srmi-cs-20261122/deployment-receipt.json)

## Rocket 快速选择卡片

`1CA6898F` 首次交付 Rocket 快速选择卡片。重开崩铁，在「MI 多入口 MOD → Rocket 快速选择」点击「知更鸟•晴歌」即可启用整包，不需要历史记录、手填路径或再次点「应用 MOD」。`Test-MiRocketCards.ps1` 验证了空历史发现与 ImGui 单击；对应 DLL 以卡片选中的最外层目录通过四路 SRMI 离屏绘制。首次部署回执：`C:/Users/thx11/AppData/Local/Temp/f6-rocket-cards-76D1/deployment-receipt.json`。

## 大世界热启用：蒙皮输出与绘制

- **身体。** 崩铁 PID `143248` 从 `hkrpg_bilibili` 缓存加载；启动落在 `1CA6898F` 部署后。`03:03:16` F6 确认选中整包，但后来该会话没有记录任何替换绘制提交。`03:02:57` 记录了 `969240` 字节的原尺寸 UAV/VB 写入争锁；同描述的创建哈希 `7E2EBEC3` 对应原包要求的 `207504 × 40 = 8300160` 字节。启用后日志也确实出现了 `8300160` 字节的对象，不能把两个对象当成同一笔写入。截图有身体网格拉爆，实机未记录同帧的 Dispatch、所用 VB 和身体索引消费；容量断点由离屏同条件对照确认，不等于已证明截图的唯一原因。
- **头发／脸。** 同一日志有 `HairA`、`FaceA/B/C` 分项索引命中，均无替换提交。截图中脸和部分发束可见，不能据此认定是替换模型，也不能套用身体的容量结论。首个实机缺口仍是索引命中后，没有可串联的姿态写入和替换绘制证据。
- **修复。** 对创建哈希、步长和全范围 UAV 明确满足原包扩容声明的旧缓冲，同上下文将蒙皮结果写进受预算约束的私有顶点缓冲，只让拥有同帧、同对象、同版本、在写入范围内的替换绘制临时绑定它。原 Dispatch、游戏缓冲及原绑定位仍保留；GPU 对象由实际 fence 退休。创建哈希使用原始描述，绑定校验使用驱动实际描述。计算型 VB 的写入争锁作废旧写入凭据；不让丢过一次写入永久阻止后续完整蒙皮，其他资源和所有权拒绝规则保留。
- **离屏对照。** [旧版四路](../build/srmi-live-dispatch-20261122/combined-old-control/results.json)在与实机同样的原缓冲尺寸下均拒绝输出范围，[后续安装基线 `A818FF9E` 同阶段复现](../build/srmi-live-dispatch-20261122/A818-old-control/results.json)。[候选四路 Dispatch 8/8](../build/srmi-live-dispatch-20261122/A818-dispatch/results.json)用未改 `MultiSkinning4VG.hlsl` 验证两组姿态：实际替换绘制读取 `1200000:1200120`、超出原缓冲末端，逐像素等于独立参考；无关绘制、等尺寸异对象以及中途被写入后的缓冲不复用该输出。夹具使用相同描述、大小和计算阶段，但不声称等同游戏着色器和完整角色。
- **合版。** `8AFAE460` 因安装位并行更新而[未部署](../build/srmi-live-dispatch-20261122/deployment-receipt.json)。`2C415275` 基于含绝区零顶点流修复的 `A818FF9E` 重新构建，只改三个 DX11 MI 生产文件和自动生成的构建时间戳。[源码核对](../build/srmi-live-dispatch-20261122/A818-source-verification.json)；同一 DLL 另通过[崩铁未改原包 4/4](../build/srmi-live-dispatch-20261122/A818-package/results.json)、[崩铁遮罩／换装界面 4/4](../build/srmi-live-dispatch-20261122/A818-ops/results.json)、[原神 6/6](../build/srmi-live-dispatch-20261122/A818-gimi/results.json)、[绝区零原生 DX12 7/7](../build/srmi-live-dispatch-20261122/A818-zzmi/result.json)。写入归属测试在并行改动进入共享源前通过 295 项。未做游戏画面验收。
- **部署。** 11-22 05:30:12（北京时间）`2C415275` 已[原位部署](../build/srmi-live-dispatch-20261122/deployment-A818-receipt.json)。开发会话独立确认安装位和三个游戏缓存的 SHA256 一致、无 `.next`；回执核对 File ID 和保护项未变。本次实机结果见下节。

## 实机复测：F6 内置 MI 未见替换提交

11-22 05:38:18 截图对应崩铁 PID `61772`、MI 会话 `621`。身体缺失并有拉伸碎片；脸和部分头发可见，但不能判定为替换网格。日志目录为 `D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/log/sessions/20261122-053616_StarRail_61772/`。启动器在 `HoYoShadeHub_261122.log:1907` 确认向该 PID 注入 `784CEF0274B47D8E/OptiScaler.dll`，随局构建快照指向 `local/F6-ASI`。注入晚于 `2C415275` 原位部署；进程日志还出现该版相对 `A818FF9E` 新增的 `refreshable=true` 字段。加载证据与 `2C415275` 一致，但未采集进程内 DLL 的 SHA256，不能把安装回读当作进程哈希。

`opti-configured-784CEF0274B47D8E-OptiScaler.log:1978` 确认整包应用。最后一次分项汇总（05:38:02，第 41513–41520 行）有 180 次候选、0 次替换提交。最早能确认的分项证据缺口如下；命中计数不是绘制计数。

| 部件 | 原包 `match_first_index` | 本局最后汇总与首个证据缺口 |
| --- | ---: | --- |
| `BodyA` | 0 | 只有共用 `97f03a66` 的 `_IB_SkinCheck1` 索引入口命中 108 次；它只设激活标志。没有 `BodyA` 的独立准入或提交。 |
| `BodyB` | 453 | 同一共用入口；没有 `BodyB` 的独立准入或提交。 |
| `BodyC` | 5385 | 同一共用入口；没有 `BodyC` 的独立准入或提交。 |
| `BodyD` | 31575 | 同一共用入口；没有 `BodyD` 的独立准入或提交。 |
| `HairA` | 0 | 索引命中 36 次，未见替换提交。 |
| `FaceA` | 0 | 索引命中 4 次，未见替换提交。 |
| `FaceB` | 1188 | 索引命中 26 次，未见替换提交。 |
| `FaceC` | 16512 | 索引命中 6 次，未见替换提交。 |

日志记录 `object=5291` 和 `object=18182` 的 `8300160` 字节缓冲有写入跟踪争锁（第 38431、43455 行），但没有把它们和身体绘制串起来的对象、版本、源帧证据。整局没有 `MI Dispatch preflight refused`、`MI Dispatch wrote vertex range` 或 `MI compute mesh read`。旧局 `143248` 也是共用身体入口及头脸命中、无已记录替换提交。不能把新截图归因于旧的容量拒绝；原包实际索引中，`BodyA/B` 最大顶点编号是 `1702/3008`，都低于旧容量 `24231` 顶点，而 `BodyC/D` 达到 `94546/207503`。这也说明只验证 `BodyA` 不足以检验容量修复。

## Rocket 画面对照与原包换装面板

- **良好画面对照。** 用户补交的 [06:06 背面全身](../build/srmi-live-dispatch-20261122/reference-robin-back.png)及 [06:07 正面／面板](../build/srmi-live-dispatch-20261122/reference-robin-menu.png)中，身体、四肢、头发和脸均正常可见，原包换装面板已显示。两张图证明这个包在当前游戏中能正常显示，不代表同帧所有分段或按钮都已跑过。Rocket 的 `Config/SR/d3dx_user.ini` 于 06:07:35 写入该包的服装和面板位置，而 F6 自己的 StarRail `persist-v1.ini` 未在该局更新。Rocket 记录 `$FullSuit=1`，F6 的留档值为 `0`；逐像素或逐子绘制复测要先对齐服装状态。
- **宿主归属。** 同一时段 [PID 20752 的 RTXMFG 日志](../build/srmi-live-dispatch-20261122/20752-RTXMFG.log)第 5、15 行确认也加载了 F6。[该局 F6 日志](../build/srmi-live-dispatch-20261122/20752-OptiScaler.log)第 2007 行确认内置 MI 应用，但没有 `MI admission`、分件替换提交或蒙皮结果消费记录；没有足够信息给这局判零，也不能把良好画面归为 F6 内置 MI 的成果。这是 Rocket 包状态与画面的成功参考，不是 F6 已卸载的 A/B 或原宿主同帧调用跟踪。
- **是 Mod 的 UI，不是 F6 选包页。** 原包 `Robin•Summeretto_SFW.ini:40` 的 `_IB_SkinCheck1` 在真实 `CheckTextureOverride = ib` 中刷新 `$ActiveCharacter`；第 836 行声明角色在场时用 `/` 切换 UI，第 842 行用左键处理换装／拖动。第 849 行的 `[Present]` 根据 `$menu && $ActiveCharacter` 绘制面板，POST 清掉角色标记，下一帧未再命中就关菜单。面板由第 1310 行的 `CustomShaderElement` 绘制，包括原包 `draw_2d.hlsl` 和 PNG；截图内的文字不是安装其它插件的请求。
- **整包命令联调。** 从 `2C415275` 封存源码编译[离屏命令探针](../build/srmi-live-dispatch-20261122/probe-original-package-ui.cpp)，原样载入 Rocket 的 `d3dx.ini`、SRMI Core 和角色原包，给出已知 IB、资源租约、鼠标和键盘输入。在[结果](../build/srmi-live-dispatch-20261122/probe-original-package-ui.log)中，未激活时 `/` 不打开；命中身体后 `/` 产生 24 笔原包面板绘制；点击 `FullSuit` 后状态从 `0` 变 `1`，`BodyA` 下一次子绘制由 `7248@0` 变为 `1812@7248`；移除角色命中后面板关闭。这个测试比单独贴图验证多覆盖了原包激活、菜单和服装分支，仍不等同真实按键焦点、GPU 提交或游戏画面。
- **下一处要查。** PID `61772` 的匹配计数增在读取 VS 需要的 IA 顶点槽之前，最后一次汇总连 pipeline miss 都是 `0`；先取命中后、准备管线前的具体退出点，再与真实蒙皮写入及 `[Present]` 的角色标志串联。单独更换 `/` 热键不能解释身体失败；不因这张对照图改包或发布新 DLL。

## 离屏验证与部署

- 构建 `B223F403792CB9FBB54F3C7B4EA156DF7A3B089D8E8C71C6CDDFA9EBD575660C`，基线 `AD47A38FB36ED3E493684E6ACBB1C15B092ED4ABCFBB1697DC05A3AF803AA09F`。同一 DLL 通过未改原包 4/4、SRMI 分项 12/12、GIMI 6/6、ZZMI DX12 5/5。四条 DX11 路径为 native、wrapped、interop、interop-wrapped。未启停游戏、未变更 Rocket 或启动器选项。
- 部署会话已原位更新 `local/F6-ASI`。回执为 `C:/Users/thx11/AppData/Local/Temp/f6-srmi-20261122/final-B223/deployment-receipt.json`；File ID 和四条硬链接不变，安装位及三个游戏缓存均回读为 `B223F403`，无 `.next`。仍需新进程的加载身份和游戏画面实机确认。
- `srmi-dispatch` 由实际 `ID3D11DeviceContext::Dispatch` 触发通用覆盖。原调用恰好提交一次，后续按命中的资源执行原 `MultiSkinning1VG.hlsl`，继承实际矩阵视图和常量缓冲区；两组骨骼姿态交替，绘制使用同次 Dispatch 的顶点范围。原版覆写和等尺寸不同资源不能沿用该范围。结构化计算输出在实际即时上下文里复制到合法的顶点目标，复用暂存不跨上下文，COM 与参数页随原 D3D11 fence 退休。
- `srmi-coverage` 加载原包六个 Pattern，对深度和无 UV 阴影运行真实匹配、重组、绘制。64×64 深度像素覆盖：黑 0、灰 2058、白 4096；未遮罩与无关绘制均为 4096。阴影仅在包纹理绑定时裁掉；不兼容的 VS 不扩大 PS 签名。六条规则均编译为正则，但本轮离屏直接验证的是上述两类匹配，不代替其它真实游戏通道。
- `srmi-backbuffer` 使用原 `draw_2d.hlsl` 和图片验证换装界面绘制；SDK 无关的 `MiKeyInput` 283 项验证裸标点、条件 `hold`、失焦和按住只触发一次。`GimiLanguage` 8650 项。真实菜单焦点、拖动、换装交互仍需游戏验收。

维护参考：Rocket SRMI 2.4.3 `BatchedPose.ini` 与其 12 个 HLSL；XXMI `HackerContext.cpp` 的 `BeforeDispatch`、`CommandList.cpp` 的 `FROM_CALLER`、`Override.cpp` 的 `HOLD`。生产代码按绑定、反射 ABI 和可证写入范围工作，不按角色名分派。此 GPU 用例没有游戏原始 CS 字节码或同一帧真实资源，不能证明游戏实际蒙皮变体、输出复制路径和全部材质都命中。

## 上一版对照

## 完整原包

使用 `Config/SR/d3dx.ini`、它声明的 `../../Mods/SR` 和原角色目录。宿主指定 `StarRail.exe`、`d3d11.dll`，包含 SRMI 2.43 的 `main.ini`、`d3dx_patch.ini`、`help.ini`、`BatchedPose.ini`。加上宿主和两份 MOD INI，共 7 个文件、224 节。[完整导入结果](../build/srmi-robin-20261121/package.json)中 `hostImported=true`、`compiled=false`、`executed=false`。原包、Rocket 选项、启动器及游戏目录未改。

| 实际 DLL / 离屏宿主 | 未改包的首个拒绝 |
| --- | --- |
| [当时的安装版 `2FC9E6D3`](../build/srmi-robin-20261121/installed-package/native-srmi-mesh/stdout.log) | `Robin•Summeretto_SFW.ini:1316`：`CustomShaderElement` 的顶点着色器。安装版与候选在同一原包上对照。 |
| [本轮开发候选 `685FAF81`](../build/srmi-robin-20261121/final-package/native-srmi-mesh/stdout.log) | `Robin_MaskTransparency.ini:29`：角色透明遮罩改写像素着色器，同时声明 `ps_4_0 ps_5_0`。整包未进入替换绘制，不是未找到 MOD，也不是 `$costume_mods` 缺失。 |

候选是从 `E773B50B` 封存源码构建的 `685FAF8150D365A63A4394D600C89B9B9074A4246191179BC9B4A274329F3C61`（34,390,528 B）；[重链回执](../build/srmi-robin-20261121/relink-final.log)。本轮期间另一路将安装位更新为 `2FC9E6D3`；本候选不含该次增量，不能直接覆盖安装位。

## 已验证的公共行为

- **原包绘制。** [候选实际 DLL 的两条 DX11 路径](../build/srmi-robin-20261121/final-raster/results.json)均用原包的网格节、材质节、`R32_UINT` 索引及 BC7 sRGB DDS。测试宿主提供已知的源 IB / 纹理身份、投影后的原包顶点、材质检查槽 `ps-t1`，默认 `$Eyes=0`、`$FullSuit=0`。四个连续帧中，每一笔替换的整幅颜色校验值和覆盖数都等于独立直绘；不同 IB 和纹理的绘制与原画一致。头发 A：`296E2EB4 / 1258` 像素；脸 B：`60F2EFA1 / 2486`；身体 A：`9A151EFD / 507`。不据此认定游戏实际槽位、蒙皮生产者或身体 C/D 的透明度。
- **蒙皮输入。** 公共文件型 `StructuredBuffer` 以实际文件长度和对齐步长确定元素数，不改变私有可写数组限制。原包位置/混合权重步长分别为 40/32 字节。[物理显卡和 WARP](../build/srmi-robin-20261121/final-mesh/results.json)均使用生产加载器创建的六个 SRV，直调原 `MultiSkinning4VG.hlsl`；头发 5,103、脸 4,285、身体 207,504 个顶点，在两组骨骼姿态下逐顶点对照 CPU，最大绝对误差 `2.38419e-7`，错 UAV 槽和输出末端哨兵不变。此测试**没有**经由 F6 拦截游戏 Dispatch，也没有把该输出传给上一个网格测试。[旧版同输入拒绝](../build/srmi-robin-20261121/before-mesh/hardware.log)。
- **换装界面。** 当前支持原生 Present PRE 里的这类顶点 ID 三角带：明确清除其它着色阶段，清空输出、绑定当前后缓冲与视口，再按声明的混合状态绘制、恢复。用反射确认 VS/PS 的资源和接口，加载包内 HLSL 和有界 PNG，不按作者、角色、着色器名称或文件哈希分派。两条路径均用原始 `draw_2d.hlsl` 和 `Selected.png`、`Push.png`，在同一 Present 绘制两个重叠区域；连续 4 帧各改变 203,662 个像素，逐像素 RGB/alpha 与独立 PNG 解码和混合参考一致（区域内误差不超过 2/255，区域外逐字节相等）。测试 Present 和未触发分支不改色，着色器、输入和视口恢复；RTV 与不运行该绘制的同宿主 Present 对照一致。此测试不是原包交互、拖拽或按键验收。
- **回归。** 同一候选的[原神上一姿态运动和有序深度复制](../build/srmi-robin-20261121/gimi-regression/results.json)在 native/wrapped 两路 4/4；[语言、按键、分游戏选择](../build/srmi-robin-20261121/language-regression.log)分别为 8,650、246、89 项。未跑整个公共回归，也没有改绝区零的生产代码。

## 上一版留下的缺口

1. 支持由资源约束的 PS 透明遮罩：按当前命中的 shader model 验证和组装，只在对应绘制读取 `ps-t119`；区分普通材质、深度、描边和无 UV 的运动/阴影通道。用绑定/未绑定、黑/白/灰遮罩的覆盖率和下一笔恢复验证，不删除规则或改包。
2. 接通原生 CS：将同一次游戏 Dispatch 的 shader、SRV/UAV、常量和 `DRAW_TYPE=8` 提供给 SRMI。`BatchedPose.ini` 会按当前变体选择矩阵源和输出槽；必须证明同一笔生成的顶点实际由随后的 `vb0` 绘制消费，不能以独立直发计算或旧的 SO 写入当作证明。
3. 用原宿主和完整原包复跑准入，按实际出现顺序继续处理其它声明，包括原包的按住/释放输入。只有整包的替换绘制出现且其它绘制不变后，才从届时的安装基线合入、交部署会话，再由用户手动验收。

复跑：`tools/tests/Test-MiRaster.ps1 -Game StarRail -Artifact <DLL> -SrmiSource <原始主INI所在目录> -Cases srmi-coverage,srmi-dispatch,srmi-backbuffer -GimiHostRoot <Config/SR/d3dx.ini>` 测分项；改为仅 `-Cases srmi-mesh`，另加 `-UseFullSrmiPackage -GimiModsRoot <Mods/SR>` 测未改整包。`tools/tests/Test-SrmiMeshInputs.ps1 -PackageIni <原始主INI> -CoreRoot <Config/SR/SRMI>` 可单独复测计算资源。均为自建进程，不启停游戏。
