# 原神：第一次蒙皮绘制不能等下一个 Present

## 已复现的问题

PID `68164`（原神会话 `20261127-151219_YuanShen_68164`）运行的是启用了对象追踪的诊断版本，不是修复版。会话 89 已经应用原包。沃雅妮莎 HeadPosition 唯一一次命名非索引绘制（draw 390，148 个顶点）停在 `pipeline-pending`。旧实现等下一次 Present 才准备这条管线；如果游戏不再发出同一笔生产绘制，后来的索引绘制就没有该对象的替换顶点可读。

同局奥黛塔 BodyB 命中 31 次、提交 0 次。两个有出生记录的缓冲 `33659` 和 `33641` 在首次 BodyB 消费前没有观测到写入回执；不能把稍后其他对象的写入算给它们。沃的 UpperB 命中 1 次，UpperA 未命中。奥黛塔 HairPosition 有过提交，但 HairA 在另一条链路上被写入范围检查拒绝。这些部位不共享一个已证实的实机根因。

## 修复边界

在真实的 SO、VS 或 GS 绑定之后，只为已选择的原神会话和合格的直通 SO 预先准备真实顶点着色器阶段。既有的正则匹配、命令、字节码和替换着色器检查仍然执行。耗时的阶段准备不持有 owner 锁；同一源帧至多准备四次，缓存保留十六项，淘汰最近最少使用的阶段。在第一次已匹配的非索引绘制上，使用当次实际布局、步长、拓扑和已准备的阶段组装确切管线。绑定顺序、同签名的不同 shader 对象不会被当作相同身份。额外 setter 钩子安装失败不撤销已有的 SO 写入跟踪。

尚未准备好、授权或世代已变、流偏移未知、目标身份不符等情况继续走原路径。没有在 Present 重放绘制、借用上一帧的姿态、伪造写入或更改 GPU 退休条件。预热在调用线程执行，缓存满或预算耗尽能回退；不把离屏正确性当作实机帧时验收。

## 对照与部署

冻结 `8BC5B971…` 和候选使用同一原包资产、同一 ASI；D3D11 WARP 的调用方着色器和原生输入是受控输入，不是游戏抓帧。测试只发一次目标 producer，立即消费同一对象，再读回原生与替换顶点及像素。负例包含错对象、缺 GS 和错误输入身份。

| 部位 | 冻结基线 | 修复候选：同对象首次消费 |
| --- | --- | --- |
| 沃 HeadA | 只有原生顶点，112 个亮像素 | 68 个替换顶点，95 个亮像素，与原包独立参考一致 |
| 奥黛塔 BodyB | 无替换绘制 | 3 笔替换绘制，像素哈希 `32a873f762a7f0dd` |
| 沃 UpperA | 无替换绘制 | 1 笔替换绘制，像素哈希 `8fa4e3c6fa323bed` |

头部终版矩阵共 17 个用例（含 17 个无关 shader 跨帧填满缓存后的单独压力用例）。重放入口：`build/gimi-68164-cold-warp/replay.py`、`build/gimi-68164-torsos/replay.py`。冻结 Release 中仅替换两个编译对象；主工作树对应源文件另做 MSVC 语法检查，没有将其他并行改动一并发布。

`local/F6-ASI` 原位部署的 DLL SHA256 为 `763ACC576E9BB9249693D0E44DE861BC1D8514D2B9797DCF072CAFF338F063C0`，ASI 仍为 `22675B063701C85842AFA1903E6ED0889A2105E7DD7D274FF6658CA1E0ADE6DE`。详见 `build/gimi-68164-repair/deployment.json`。

## 用户实测：仍未看到替换

部署后的会话 `20261127-161201_YuanShen_73052` 记录了 F6 缓存路径；当局窗口为 16:12:01–16:13:42，capture 1、session 89。版本关联依据是部署时哈希、启动时间、模块路径和新行为，不是从存活进程读取文件哈希。以下行号来自 `build/gimi-73052/OptiScaler-sample.log`。

| 部位 | 最先有证据的断点 |
| --- | --- |
| 沃 HeadA | draw 425 首读对象 31958 rev1，没有 writer（75651）。HeadPosition draw 558 确实提交（78939）；约 48 个输入帧后，HeadA draw 642 读同对象 rev2 的 `[0,2704)`，包写入 `[0,2720)`，但主位置被 `needs-current-primary` 拒绝，`issued=false`（80782）。不是字节不足。 |
| 奥 BodyB / HairA | draw 340 对象 28254 / draw 264 对象 29497，均为 VB0 `resource-identity`，rev1，未见该版本生产回执（73927 / 72145）。 |
| 沃 UpperA / UpperB / HairA | draw 417 对象 31945 / draw 598 对象 31972 / draw 502 对象 31970，均为 VB0 `resource-identity`，rev1，无可归于该读的生产回执（75503 / 79769 / 77640）。 |

只有头部在本局证实从冷启动拒绝推进到生产成功，但没有对应的替换消费成功。其余部位不能用头部的生产记录解释；日志未逐部位输出最终累计。画面验收失败，不因 WARP 同帧结果或生产提交而更改。

## 隔帧对照与第二局取证

同一份沃 Head 资产在两个独立 WARP 宿主上对照。一次生产、同来源三次成功 Present 后再首次消费，F6 输出原生图像（112 个亮像素），原宿主输出包图像（95 个亮像素）。测试使用合成着色器和 68 顶点的原生调用，不是游戏中的 148 顶点调用。同值覆写、不同对象、SO 观察中断和脚本重绑 VB0 都不能作为复用旧输出的依据。逐项回执在 `build/gimi-73052-version-test/HANDOFF.md`。这个差异不能靠放开帧检查来修：对象和最后一次已观察到的版本相同，不证明中间没有写入。

PID `50132`（17:59–18:01，capture 1 / session 89）运行带入口计数的 `C837A280…`。身份关联依据为对应安装回执与本版独有的入口报告，而非事后读取进程映像。`build/gimi-admission-50132/OptiScaler-180344.log` 第 77436 行起，最后一次完整快照记录 Draw 33 次、DrawIndexed 391 次、DrawIndexedInstanced 339 次，均在 owner 线程进入解释器，锁忙、错线程、待回执等计数均为零。这只能排除这 763 笔在三个已记录入口内被挡住，不是全游戏的绘制计数。

同局奥黛塔 BodyB draw 218 的 VB0 是对象 27560 rev1，无可证明的 SO 写入或包写入，首拒 `resource-identity`（59364）；当次汇总为 1 次命中、0 提交（69747）。奥黛塔 HairA draw 151 是不同对象 29837 rev1，同样没有写入证据（55685）。draw 663 的 940 顶点普通 SO 没有命名包候选，不归给这两个部位或沃 Head。入口取证结束后已按哈希原位恢复 `763ACC57…`，四处硬链接、ASI 未变；回执 `build/gimi-admission-50132/restore-deployment.json`。这是撤下计数探针，不是新的视觉修复。

BodyB 还有一个可以单独重放的断点：在上述汇总之后，draw 731 停在**原始索引**的 `index-window`（76516），IB 对象 25804 rev1，R16，offset 0，first 31443、count 65046。BodyA 和 BodyD 也在该 IB 的其他区间遇到同类拒绝（55520、61266）。修好原始索引验证不等于已经获得同帧的替换顶点，二者必须分别验证。包在首次完整 Evaluate 前约 26 秒已应用；本局这两条断点不能用包加载太晚来解释。

## 首次消费修复：296CB877

旧的同帧测试在生产前曾用相同管线、相同索引缓冲热身。新对照在不同缓冲上预热，目标缓冲只消费一次，明确区分缺索引范围、缺布局、从未准备过着色器和缺生产输出。

- 选中包的索引绘制可以在第一次读取时验证已完整捕获的纯 `IMMUTABLE` 原始索引缓冲。验证整个缓冲的 CRC 和准确的 R16/R32 区间；每个区间的全缓冲校验与范围扫描合计不超过 512 KiB，每源帧最多四次、合计 1 MiB。`DEFAULT` 仍走原有准备与失效路径。现场第 76516 行并未记录对象 25804 的 Usage，不能从 VB0 的描述推断它是 immutable。
- 只有实际 VB0 收到同帧、同对象版本的包写入，才能在缺管线时用已准备好的同 VS/PS/GS 阶段组装新布局，或链接确实不需要字节码正则的阶段。陌生且需正则匹配的着色器仍等 Present，不在 Draw 内编译，也不重试这一次物理绘制。若 VB0 是只有原生写入的 SO 缓冲，本次首读优化不抢先执行包的索引绘制。
- 正式 DLL 对比：`Test-MiRaster.ps1 -Cases cold-index-window` 的 native、wrapped 两路，旧版均在全新的不可变物理 IB 上保留原生像素，新版同一次调用均画出包像素；越界索引、错误全缓冲 CRC、同值覆写和无 writer 的 SO 均仍走原生。另一次正式 DLL 的 `vodyanitsa-package-skinning` 原包离屏测试通过：第一个全新着色器组合未替换，下一次真实准备后再生产、再消费，像素才符合参考。
- 原资产与合成调用方的独立 WARP 对照：奥黛塔 BodyB 5/5、沃 Head 7/7。BodyB 在已准备着色器及同帧写入下，第一次读取目标 IB 即发出三笔正确的包索引绘制，像素哈希 `32a873f762a7f0dd`；仅原生 SO 写入的对照只发一次原生绘制。沃 Head 在同帧具备包写入、着色器已准备但布局和索引范围均未准备时，首次读取得到包图像（95 个亮像素）而非原生（112 个）。这些是离屏几何结果，不是实机画面。

18:46 按原位方式部署 `296CB8778FFC284C80BDBC14E601F4CBC5661879CA95134921278EF395B0C8FD`。四条硬链接一致，ASI 未改；回执 `build/gimi-50132-cold-release/guarded-production/deployment.json`，生产与独立测试清单 `build/gimi-50132-cold-release/guarded-gate.json`。部署时最新完整实机样本仍为 PID 50132，因此没有把新版本标为实机通过。PID 73052 的跨帧 HeadA、PID 50132 中没有可证明包写入的身体和头发仍是未闭合的实机链路。

## 296CB877 实机复验：PID 43940，未替换

`20261127-185050_YuanShen_43940` 是部署后 18:50–18:52 的原神会话。`session.txt` 指向 `784CEF0274B47D8E/OptiScaler.dll` 和 L05；本次核验缓存 DLL 及安装目标的 SHA256 均与 `296CB877…` 部署回执一致（并非事后读取进程映像）。L05 的完整归档 `build/gimi-43940/OptiScaler.log` SHA256 为 `6C61A6C372BE67DACBBDA2BD1F3CBD29A18872BE0F8F04A4DD1473A417CBEBA4`。两包均已选择，18:51:05 请求 3 已应用（第 5439 行）；缺失的眼部高光 DDS 不是全身几何未提交的证据。

| 奥黛塔部位 | 最早打印的 VB0 读取（draw／对象／日志行） | 18:52:34 的命中／网格提交 |
| --- | --- | --- |
| BodyB | 359／29862／82130 | 15／0 |
| BodyA | 478／31248／85067 | 3／0 |
| EyeA | 487／32622／85298 | 3／0 |
| HairA | 632／32628／89170 | 1／0 |
| BodyC | 705／29862／91002 | 1／0 |
| BodyE | 769／29862／92726 | 1／0 |

每条首读都是 stride 40、`DEFAULT/VB|SRV|SO`、rev1；创建身份可知，但没有可读的当前内容、已记录的原生 SO 字节或包写入。此处是首条可见的阻断证据，不断言游戏没写过该物体。第 95031 行有 26 个选中候选、0 提交、10 次管线未就绪、11 次执行拒绝；这 11 次属于 BodyB，错误 `Binding` 未细化到槽。BodyB、BodyA、EyeA 在**其他**绘制另有原始索引范围未就绪（83788、89995、90102）；不能用该项替代缺失的顶点写入。第 89202 行的 SO 绘制 633 未命中包，VB1 `F572797D` 也不是两包的对应混合权重输入，不能归给以上物体。此局没有沃的具名部位提交证据，不能用上一局的 HeadA 补足。用户实测未见替换，故本版实机验收失败。

### 与独立审查的交叉核验

- **绘制入口：有缺口，没有漏截率。** 原 Rocket 的离屏 `DrawInstanced(37903,1,0,0)` 与 `Draw(37903,0)` 都执行 BodyB 包生产；296C 的 `GenericDepth_Dx11.cpp` 中，非索引 `hkDrawInstanced` 只发原生绘制并通知 SO，不尝试包解释器。PID 50132 的 763 笔是三个已计入口的合计（33、391、339），不是所有引擎绘制。Present 次数、插帧输出次数、或 PID 43940 的 864 次解释器调用均不能作全部物理绘制的分母。不能得出「99.9% 漏截」，也不知上述实机对象由哪种 API 写入。
- **静态输入身份：原宿主匹配创建时的资源，而不是每次上传后的内容。** 原版 Rocket WARP 的 BodyB 11/11 对照中，有初值且匹配的 Position/Blend，在更新任一或两者后仍产出 94,116 个包 SO 点。同一个 Position 整写或部分写，修改一个未被着色器读取的字节，使当前数据连描述符的 CRC 从 `6E92BF69` 变成 `418DF639`，仍命中原包。反过来，两者无初值创建后上传完全相同的输入，只得到 37,903 个原生点。不得把首次上传识别成出生哈希。参见 `build/gimi-43940/original/HANDOFF.md`。F6 的 `IdentityRecord::OpaqueWrite` 对缓冲保留创建哈希，撤销的是 `contentKnown`；候选搜索和实际读取又都依赖当前读取资格。这与「缓冲创建哈希被清空」不同。
- **扩容不是该 BodyB 画面的充分或必要证明。** 原 Rocket 的完整 Odette INI 把真实请求的 1,516,120 B 扩为 3,764,640 B，GPU 报告写入/需要 94,116/94,116 个点。只去掉扩容规则后变为 37,903/94,116，但这三笔包索引最大值为 14,138，仍完整落在已写的前缀；输出像素完全一样。参见 `build/gimi-43940/resize/receipt.json`。这也不能证明其他子部位不需要扩容。
- **有锁不等于因争用漏绘；放弃回退也不是等价重构。** 绘制路由确实在获取和释放原方法的读者计数时拿发布锁；目前没有该锁的等待时间或因它丢失绘制的证据。PID 50132 的 `lockBusy=0` 指的不是这把锁。原宿主直接写游戏对象，F6 则保留原生输出供未命中的消费回退；只删除同帧、范围、索引或资源退休检查会改变后续原生绘制能读到的字节。原位写方案若另行实现，需要分别证明同对象包消费、未命中消费、覆写、换对象和跨帧，不以 PID 73052 的 HeadA 拒绝说明 PID 43940 成因。

### 已复现和修正的窄分支：带初值的纯 DEFAULT 顶点输入整写

同一个离屏调用方、BodyB 资产和 shader 下，旧 296C 源码不写输入时正确生成包几何。只增加一次真实 `UpdateSubresource`，把与创建时相同的内容全量写回 Position、Blend 或两者，三种情况都只留下 37,903 个原生 SO 点。创建哈希仍在，输入可读性被撤销。只写 Blend 时保留一次原生索引绘制；只写 Position 或两者同写时，消费端仍可能发出三笔包索引，却使用原生顶点，像素同样是原生。不能用包索引次数判定换模成功。

窄修复仅在已选包匹配初始化过的纯 `DEFAULT` VB 时，记录该次整写的数据及描述符 CRC 是否与创建身份一致；使用现有更新通知，在 owner 锁外计算，真实 API 返回后才核对同对象、同代、同帧和覆盖连续性，最后发布新的输入内容版本。单笔上限 2 MiB；同源帧最多四次、合计 4 MiB。这是 CPU 上传见证，不是 GPU 完成信号，也不改变下游的 SO 写入依据。无初值、范围更新和内容 CRC 改变均未获此资格；后两者与原宿主仅按创建名查找的语义仍不完全相同。

候选冻结源码的真实 WARP 重放中，三种同值整写均重新产生 94,116 个包 SO 点并保留 37,903 个原生点；索引消费从私有包顶点发出三笔、共 38,256 个索引，RGBA `519d2002443e465f`，与原宿主 named 及直接资产参考一致，区别于原生 `61869691883b9da5`。实机缺写对象的修订号是 **1**；离屏即便走原生回退，已确认的写入也会让目标进到 **2**。两者不能等同。

公开加载正式 296C DLL 的另组沃 UpperbodyF 用例未到达目标 Draw：一组未通过预热，其他组在早期即未启用。五组均不作正例或负例，详见 `build/gimi-43940/public-test/assessment.md`。此次源码重放不替代正式 DLL 的功能验收，也不改变 PID 43940 的实机结论。

该修复已移植至当前工作树，`GimiRuntime.cpp` 的 MSVC x64 语法检查通过。从 296C 冻结线重建的 Release DLL 为 `7E4CEA242BC4DF8C0100B88160A0E618B043CA3495C00FE9B6B70E7AAEBB7C39`，伴随 ASI 未变。新 DLL 的 950 项导出、12 份内嵌 shader、V6 ABI 均过技术校验。最终冻结源码 `287AC52B…` 的离屏矩阵 8/8（`build/gimi-43940/f6/candidate-final/receipt.json`），旧源码的对照矩阵也完整验证了旧行为。`build/gimi-43940/release/vb-update/technical-receipt.json` 的状态是 `BUILT_NOT_FUNCTION_VALIDATED`，**未部署**，不要求再测旧版。

### 同对象已写而仍报 rev1：独立反例

296C 源码的真实 WARP 控制先绑定一个 SO 对象，实际 getter 与跟踪器均确认该对象。仅在主线程发出原生 `Draw(68,0)` 时由另一测试线程持有 MI 的 `ownerMutex`。读回表明 GPU 字节确已改变，与独立原生参考一致；但跟踪目标仍为 rev1、观察中断代数从 0 变为 1。释放锁后，在同一对象上以 offset 0 重绑并重发，才得到 rev2 及 `[0,2720)`。参见 `build/gimi-so-rev1-gap/result.log:205`。这是 SO 写入回调失去观察的一种真实反例；它既不是发布锁导致漏绘，也不是已证明 PID 43940 发生了争用。对象级见证补丁单列在 `build/gimi-43940/writer-evidence/`，没有编入候选或安装至游戏。下一次若采样，应联结同一对象、同代的真实 SO 绑定、Draw 返回、观察中断及首次 IA 读取，而不是用另一对象的生产回执补齐。

## 19:45 用户实机测试部署

按用户明确要求，将通过上述同值整写源码重放的 Release `7E4CEA242BC4DF8C0100B88160A0E618B043CA3495C00FE9B6B70E7AAEBB7C39` 原位部署到 `local/F6-ASI`，替换 `296CB877…`。安装文件 ID 未变；原神缓存等四条硬链接分别实读 SHA256 一致，ASI 未变，无 `.next`。回执为 `build/gimi-43940/release/vb-update/deployment.json`、`installed-verification.json`。这是供用户实机测试的功能候选，不是已验证换模成功；此前 PID 43940 不用于验收新版。该版本未修改非索引 `DrawInstanced` 或松开跨帧姿态限制。

## 7E4CEA24 实机复验：PID 78308，未替换

用户确认未见模型替换。会话 `20261127-194737_YuanShen_78308`，19:47:37–19:50:17；`session.txt` 的已加载模块路径对应部署时和退出后均实读为 `7E4CEA24…` 的原神缓存，不是对当时进程内存做哈希。以下行号均属该会话 L05（SHA256 `F8DCCD66729DDC949E26578E66253CAFAC1314D9074CD34081C16F16025238D9`）。第 4424 行记录请求 3 已应用（capture 1 / session 89）。

| 部位 | 首个有记录的失败 | 本局后续证据 |
| --- | --- | --- |
| 奥黛塔 BodyB | draw 846，VB0 对象 37557 rev1，无写入凭据（75258） | 4 命中 / 0 提交。奥黛塔 EyePosition 的 1 次提交不属于身体。 |
| 沃雅妮莎 HeadA | draw 1010，对象 38783 rev1，无写入凭据（81018） | HeadPosition 2 次提交，HeadA 27 命中 / 0 提交。L05 没有能联结本局头部后续消费和这两个生产的同对象记录。 |
| 沃雅妮莎 UpperbodyF | draw 1066，对象 38771 rev1，无写入凭据（82424） | 后来两个对象实际取得包写入：对象 41383／draw 1839 → 1881（105512）；对象 38771／draw 2168 → 2292（118861）。最终 14 命中 / 0 提交。 |

UpperbodyF 两次失败都需要 `[1107680,1108704)`，已提交的包写入是 `[0,1108720)`，**够用且还剩 16 字节**。但晚到的索引命令选用 `stream=original`，校验的是更短的原生 `[0,765440)`，所以报 `outside-write`，没有发出绘制。同一对象上 UpperbodyB 实际请求在原生范围内，走到了 `needs-current-primary`（120942）。单纯扩大分配或放宽边界都不修复流选择。当前日志不能证明间隔内没人覆写；不能仅凭 rev2 发放私有输出。

第 136791 行的 `draws=3003` 是通过入口检查后的解释器调用号；第 136833 行的 `2857` 是 FG 输入帧计数，既不是物理绘制数，也不能证明某个引擎 API 漏截。最终 279 个选中候选有 5 次提交（1 眼部、2 头部、2 上身，均为生产），没有具名索引部位提交。下一版必须验证指定消费者确实提交并读取正确顶点，不能以生产计数或已加载 MOD 代替。

### 上游替换流程对照

- **GIMI 是游戏适配配置。** [GIMI/d3dx.ini](https://github.com/SilentNightSound/GIMI-Package/blob/5c5328968d189726660337d1a00cbef895bd8120/GIMI/d3dx.ini#L40-L51) 加载核心并递归加载 Mods。[核心 main.ini](https://github.com/SilentNightSound/GIMI-Package/blob/5c5328968d189726660337d1a00cbef895bd8120/GIMI/Core/GIMI/main.ini#L43-L63) 从 VS 型号触发 `CommandListSkin`，在 `$costume_mods` 开启时检查 `ps-t0…3/vb0/vb1/vb2/ib`。固定 hash 的 `ShaderOverrideCharacterRoot` 的 `run` 是注释；不能把它当唯一入口。
- **ProjectBunny 是独立的运行时参考，不是本机 Rocket 二进制的源码身份证明。** [DX11 CreateBuffer](https://github.com/StarBobis/ProjectBunny/blob/69295c40e02860621e91add77f98449e29e7fb09/src/DirectX11/HackerDevice.cpp#L2082-L2129) 用可选初值及原始描述计算匹配 hash，再以覆盖后的描述创建真正的缓冲；[SOSetTargets](https://github.com/StarBobis/ProjectBunny/blob/69295c40e02860621e91add77f98449e29e7fb09/src/DirectX11/HackerContext.cpp#L1900-L1908) 转交实际目标。[Draw / DrawIndexed / DrawInstanced](https://github.com/StarBobis/ProjectBunny/blob/69295c40e02860621e91add77f98449e29e7fb09/src/DirectX11/HackerContext.cpp#L3328-L3451) 都执行 BeforeDraw / AfterDraw；[DrawCommand](https://github.com/StarBobis/ProjectBunny/blob/69295c40e02860621e91add77f98449e29e7fb09/src/DirectX11/CommandList.cpp#L2489-L2502) 发出实际包索引绘制。这里用的是 DX11 而非 Bunny 的 DX12 文档。
- **现场用的沃包。** `UpperbodyPosition` 把 `83b4afa7` 匹配的 VB0 换成包 Position；`UpperbodyBlend` 匹配 `7c7d6532`、换 VB1、跳过原绘制，发 `draw=27718,0`；`UpperbodyVertexLimitRaise` 指定 `d8ac7050` 和 27,718 × 40。之后 `UpperbodyF` 按 `ib=d5ae71a3`、`match_first_index=70257` 匹配，换包 IB 并发 `drawindexed=48,0,0`。该消费规则没有把 VB0 重新指向另一个 SO。原 Rocket 对照用同一物理缓冲实现这个数据依赖；F6 把包顶点放在私有缓冲，因此单有 INI 匹配和包生产还不够。

### UpperbodyF：恢复同一物理缓冲的尾段

用实际宿主配置和两个包的 INI 重放冻结版解析器：对于 `DrawIndexed(849,70257,0)`，首个命中的程序确为 131（UpperbodyF），不是 127（通用 IB）。程序 131 直接使用同一 INI 声明的 UpperbodyFIB；48 个 R32 索引为 27,692–27,717。独立运行的原 Rocket 在同一实际缓冲上隔四次成功 Present 仍能画出 2,864 个像素，与直接读取包资产逐字节一致；去掉扩容、漏掉生产或整对象覆写都会丢失画面。详见 `build/gimi-78308/consumer-review/selection/result.txt` 和 `build/gimi-78308/retained-original/receipt.json`。

F6 在实际扩容已证实、SO 声明完整且真实的原生和包生产均已提交时，才用 GPU 将包写好的扩展部分复制回该次绑定的游戏缓冲。沃上身对应 `[765440,1108720)`；不改变原生前缀，不复制往帧姿态。索引绘制前再次核对实际绑定的顶点和索引缓冲、对象和写入版本、同包来源及整个读取范围。其他对象、跨边界、显式重绑或写入观察丢失均不能使用该凭据。复制后恢复原生 SO 追加游标；保留现有 GPU 退休机制，不引入 CPU 等待。

精确冻结生产与消费头在普通 D3D11 WARP 上 **10/10**：四帧后实际提交 48 个包索引，2,864 个像素逐字节与原 Rocket 一致，原生前缀逐字节未变；负控均只绘制一次原生 849 索引。覆盖了同对象覆写、别的 IA 对象、跨界、缺失复制来源、追加游标和 predication。回执 `build/gimi-78308/retained-frozen/physical/receipt.json`，SHA256 `3A4CFCC923BAB2574D86824B942EABD0FC6E9256CDD973C0C0E07D420EF4BE1C`。主工作树 `GimiDx11Plan` 85/85（新增 27 条）。这些是模块与离屏证据，不是游戏画面验收，也不解释没有生产凭据的 BodyB 或 HeadA。

新局需分别核对生产记录 `MI physical package SO tail` 和同一对象、修订及部位的消费记录 `stream=physical-tail`、`issued=true`。生产另须证明现场 SO 声明实际写满 40 字节；原 Rocket 夹具模拟 24 字节输出、40 字节步长，而 F6 模块正控使用完整 40 字节声明，两者都不代表现场着色器。UpperF 不绑定 VB1；独立的 `05f1a16b` Texcoord 规则若生效，27,718 × 20 的包缓冲恰好足够，未生效则该槽仍可能拒绝绘制。即使日志确认提交，画面仍要在新局单独验证。

### 21:59 发布给用户测试

从上局实际部署的 `7E4CEA24…` 冻结线增量构建：12 个受影响编译单元全部检查实际 include 后重编，Release LTCG 链接成功，950 个导出、12 份嵌入 shader 与 ASI V6 校验通过。独立移植至当前工作树的九个产品文件已逐文件核实；当前树的 Runtime、Executor、GenericDepth 三个直接改动单元也通过 MSVC `/Zs`。没有并入其他在研功能。

2026-11-27 21:59:50 +08:00，`local/F6-ASI` **DEPLOYED_IN_PLACE**，新 DLL SHA256 `F882A7E48CBEB7878DE235A5CE7914D2DD9E9352B7C71032D3B648E74333E151`。四条已有硬链接的实际内容和文件 ID 均一致，ASI 未变，未留 `.next`，回滚副本实算为 `7E4CEA24…`。技术回执 `build/gimi-78308/release/upperf/package/technical-receipt.json`；部署和四路径回执分别为同一 `upperf/` 目录下的 `deployment.json`、`installed-verification.json`。尚无新 PID 或画面验收；首要目标是 4 号沃雅妮莎 UpperbodyF 的 48 索引局部，不是整个上身。
