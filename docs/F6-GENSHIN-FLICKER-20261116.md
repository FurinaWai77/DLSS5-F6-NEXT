# 原神 PID44888 闪烁与候选误识别

用户本局反馈：仍然闪烁，帧数有改进。改善为用户体感记录，未做相同场景帧时间对照；闪烁与 SR 前滤镜游戏准入仍未验收。

## 本局证据

- 会话启动 2026-11-16 17:07:53.348 +08:00，桥启动 17:07:56.552，PID44888。已冻结实际 F6/Neo 日志、session 和启动器注入路径片段，见 `build/before-sr-run-44888-20261116/`。两源读取前后长度与mtime均稳定。
- F6日志 9,812,213 B，SHA256 `8FB9A9312AB5FF528B48D86BCAFD0C09860E844574AE04A8EF82322EA5151AE7`；桥日志176,666 B，SHA256 `66C8ADD68B6616717D03C5A6DFDF240B9FD557BAC9D5A01C10F4790AA78FD420`。
- 513条F6 V1 Evaluate全部 `status=2 result=1`，旧指针362、新指针151；DX11 Create两次，未观察DX11 Release/Shutdown。桥的未知motion拒绝发生在F6 Evaluate之前。
- 桥17:08:21.853从0切至`0x7000720C000`，17:08:54.375切至`0x70028140000`；两次create均成功。第二实例6条motion49未知拒绝，说明仅在后端检查motion格式不足以避免错误实例进入。
- 启动器记录本局注入路径，桥/F6运行日志均绑定PID44888。分析时磁盘仍为最终727桥和2C F6，分别为既有部署；加载内存SHA为UNKNOWN，不能把当前磁盘哈希冒称加载内存身份。

## 确定问题与修复方向

FSR从实际consumer shader及绑定确认照明Draw被动态候选识别误纳入：t4以法线归一化、t1用于颜色衰减，单RTV且output等于render。本局实际PS为 `4E6D737D1CD719B8F2C3FD5FE3A93D75EDCA04DF998126632C21A2CD42427A60`／31,932 B；DXBC及逐行反汇编已另冻于证据目录 `shader-evidence/`。动态识别把任何同输出尺寸的资源计作history，再按格式给输入角色打分，导致普通深度/法线/遮罩能凑成虚假的FSR组合。不能给这一照明候选猜一个motion解码，也不能以shader哈希黑名单或按场景绑定修补。

修复已由 FSR 实现并经主会话精确集成。六份生产文件的前后像和 SHA256 冻结在桥 `build-neo-release/flicker-candidate-admission-44888-20261116/production-v1.json` 与同名目录；独立最终只读审计未发现新增确定阻断。本轮没有修改 F6 产品代码。

- 候选须有独立的六个必需输入角色和两个输出；动态路径要求单通道权重、与各输出尺寸/格式家族对应的历史对。固定布局保留原有 guide 格式许可，资源不得别名，重排与 1:1 仍有正向覆盖。按深度尺寸去重后，用固定数组增广匹配角色，避免首个 R32_FLOAT LUT 或无关 depth 错当唯一深度锚点。
- 正缓存保存完整角色布局，命中时仍重验本次 Draw 的资源独立性、LUT、history、MRT 和 typed view，缓存不携带上帧资源身份。
- Render 令牌同时匹配 render/display 四维，在环内选最早匹配代次，保留全部实例的既有活性观察。归属与 RepairOnly 排除尺寸不匹配的实例；完全无匹配时，在分配实例槽、接管或消费令牌前返回原生 Draw。
- 没有添加按场景绑定、shader 哈希黑名单、motion49 猜测解码或新的全资源追踪。结构识别不认证 shader 的 temporal 算法或颜色传递函数。

## 最终验证与失败记录

三构型真实产品编译均 exit0，产品目标分别实编 24／22／17 个 CXX 对象，未发现编译器/LNK 警告错误；三个 MAP 的独立 DllMain 均归 Dx11FsrBridge.cpp.obj。最终完整 CTest 为诊断 **100/100**、正式 NGX ON **90/90**、OFF **69/69**，详见桥证据目录 `matrix-final.json`。正式 ON/OFF 均裁掉新增采集 payload 和 UTF16 trace 键，诊断版保留。

实际 DLL 的按需与 generic 两入口各六轮，覆盖两实例、RG8/packed 光照、错误 display、历史别名、重排与 1:1。最终夹具的 12 轮假 Draw 均保持原生像素且 Evaluate 不增长；同帧不发布第二个 Render 的真累积，均交付当前输入像素且 Evaluate 恰好加一。相同最终夹具下旧727两入口均 exit1；generic 的 RG8 拒绝却消费 gen1，packed 光照错误派发 gen2 并破坏原生像素；按需单RT本来就预筛拒绝，错误 display/alias 才触发旧版失败。原局绑定由单元负控另覆，不能把合成 HDR 法线夹具当原游戏 shader 执行证明。旧/新真实像素、计数和失败日志全部保留。

完整矩阵发现的夹具修正单独留档：默认多通道占位 LUT 导致两项 mirrored 正例合理拒绝；改成单通道后，1:1 的 RGBA 占位 flags 又可合法充当额外 history，污染 alias 负控。最终 `DrawCapture.h` 使用真实单通道权重/flags，SHA256 `79C49C8E688DDC8067C57F394049C6187ED4E15B20B6C27EA1FCD561B2DE676B`；相关生产六文件始终未变。三处依赖 CPP 仅更新时间，确认实际 CXX 重编；初始失败日志未覆盖。129 项具名源文件快照构建前后无漂移，该清单不冒称完整依赖闭包。

当前安装 F6 `2C6A1530FC494A680EA58909DC4E0E08844125D5735AB57BD2E6B9CE6C7986A7` 与最终桥的四项联合 **4/4**：release、before-sr-caller-srgb、before-sr-neo-guide-reject、before-sr-neo-unknown；当前像素、尺寸往返及 unknown 明确拒绝均通过。回执 `build/before-sr-run-44888-20261116/final-joint/diagnostics-final-v4/result.json`，没有以旧 F6 代替并行 TAA 产品。

## 原位部署

2026-11-16 **18:48:15 +08:00**，诊断桥 **CF7DF084084D059988E907E7A9DFEDED8F91CB52F64201462E99466009F85B15**／1,195,008 B 已 **DEPLOYED_IN_PLACE** 至既有 `Neo-FSR-Bridge/build-neo-release/candidate-before-sr-ao/FSR-neo-AO.dll`。FileId `1cf2d0`／1 条链接保持，无 `.next`；F6 仍为上述2C／33,011,200 B，FileId `1b42ff`／4 硬链接保持。部署只依实际文件可写状态处理，游戏进程查询与控制均为0。

首次部署前检查发现 intake 后两份崩铁 INI 已被外部更新，于写 DLL 之前中止；没有恢复旧配置。重新只读冻结当前九项基线后部署，前后 SHA 全保持，原始差异见 `deployment-blocked-baseline-drift.json`。`Fsr2TraceColorProducers=1` 的 INI 始终为 `ACC3F7A8…`。正式 ON `E5B1DEFF…`／761,856 B，OFF `AEE5CC75…`／668,160 B 已固定验证，未部署；OFF 的最终重链接仅四个 PE/debug 时间戳字节变化，初始产物保留。完整身份、MAP、保护基线和部署回执见桥证据目录。

## F6独立只读审计

8轮FG停用均为Present超过3次未收到新source后触发的现有gap策略，无Resize/Shutdown/Release关联；SDK的Off+retain报告invalid state后，仍等所属queue/fence退休再free。未确认其为独立颜色闪烁根因，本轮不通过修改FG拒绝/退休条件掩盖断流。

NR仅观察一次primary ready与epoch1，没有反复开关、异步拒绝或重建。限频日志证实本局至少100次caller-reset，表示本次NGX Reset输入，不等同模型重建数。完整表与日志位置见 `build/before-sr-run-44888-20261116/f6-readonly-audit.json`。

## 验收边界

保持用户配置、profiles、选择、SR/NR/FG语义及硬链接；`Fsr2TraceColorProducers=1`保持。真实producer transfer仍unknown。修复后的实际加载、闪烁、性能及SR前滤镜画面由用户手动新局验收；不以编译、测试或部署替代。
