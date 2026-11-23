# 崩铁 NR 回源、SR 应用与绝区零 TAA 接续（2026-11-16）

## 交付与未完成项

2026-11-16 **21:37:51 +08:00** 已原位部署既有 local/F6-ASI。DLL SHA256 **3D728BC29ABF386803BF285F4C4DCA25B75D1D44FE53545082592769621B302A**，**33,060,864 B**，mtime UTC 2026-11-16T13:31:38.346Z。目标为 D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/OptiScaler/local/F6-ASI/OptiScaler.dll。

FileId 0x000000000000000000020000001b42ff 与4个硬链接保持；16项即时保护文件SHA保持，无.next。没有修改用户选择、profiles、配置、ASI或桥，也没有操作游戏。当前磁盘内容已核对；该DLL的游戏加载、画面和性能尚未验收。

| 用户问题 | 本轮证据与处理 | 当前边界 |
| --- | --- | --- |
| 崩铁进入大世界后NR无深度、停写 | 修复Present NR切回源输出时，旧私有recording缺少继续退休入口；实际DLL源→Present→源通过 | 游戏恢复尚未验收，written=true是本次最终resolve已录制 |
| 可能按SR“应用”之后失效 | 修复SR三阶段重建中feature暂空被误判为context失效，提前释放借用参数的问题 | CPU过渡和所有权回归通过；宿主auto-switch不是菜单Apply，真实菜单场景未验证 |
| 崩铁0.6仍糊 | 本局DLSS确为1536×960→1536×960 DLAA，之后游戏放大到2560×1600 | **全尺寸SR重建尚未实现**，不能以DLSS调用存在替代抗锯齿画面验收 |
| 绝区零没有TAA替换 | PID39836仍121候选、0 ready。新增同owner、同typed-view的producer→resolve联合采样并验证真实B12 | **绝区零TAA替换仍未完成**，本轮只修复诊断链 |

## 固定实局证据

崩铁PID39684日志在 build/taa-sr-apply-20261116/intake-20261116T114603Z/，SHA256 3491C1A68E9AC360230DA7091E5F82DEFF36A8B91CC20630C89DA231C1196303。19:43:18.450已等待previous NR generation，首次SR Apply为19:43:29.840，晚约11.39秒；不能将首次停写归因于Apply。日志末行不完整，不能按完整正常退出解读。截图中的NR/持续细节源0是无观测，FG源1118与最近完成1117不能证明NR输入正常。

绝区零PID39836日志和完整shader在 build/taa-sr-apply-20261116/zzz-intake-20261116T1147Z/，日志SHA256 7A7C8BFA7F1E1A3875D1BC53A973AFEB0E7AE2990C8CA5D5E44C3E47295F76A0。部署前复核两个原日志的SHA均与固定副本相同，没有更晚的实局。该局B12的owner1224/2047与已导出raster owner没有交集。PS52/854/500虽绑定RT1，输出签名只写o0，不能充当运动writer；AABD有o1但CB未知，B909写中性常量。深度复制链、motion是否含jitter与实际raster jitter仍未闭合。

这两局发生时磁盘为4512362E…；未取得加载内存SHA，不能拿后来A695、01BC或3D72的磁盘身份替代当局加载身份。

## 产品修复

SR context采用公共FeatureTransition::HasLiveContext：真实feature存在，或处于Construct/Initialize之前的合法过渡且仍有create recipe，才保留同一handle与参数。释放失败时Session继续持有handle/parameters；成功释放后才reset。构造失败仍清理context，未引入持久SR对象池。

源输出Evaluate通过Late::PrepareDirectEvaluation继续执行原有RetireCompletedPrivateRecordings。它只为切换端点补上收集入口，仍要求原所属队列/fence、每个NR使用者GpuComplete、同设备、非隔离及成功Reset/Close。没有使用CPU返回、Ready或其他对象的fence代替实际GPU完成。每个context/generation首次录制成功的resolve单独记录，避免启动前三次未成功后长期漏报。

绝区零联合采样只授予精确完整B12内容的诊断observation，不生成可执行recipe。D3DReflect输出签名独立于IR控制流识别，结合实际blend write mask排除不写相应MRT的draw；DSV仍独立记录。SRV/RTV/DSV关联同时核对resource与mip/array span。成功原draw返回且异步证据入队后，才发布带全局recordId的receipt；temporal以同context/thread/frame/owner epoch和完整capture身份关联。

B12先导出1个seed，此后每份temporal必须取得同owner的实际receipt；未join不消耗尝试。producer全unknown也可在原有8样本/16尝试/8MiB限额内继续采样，避免首个unknown错过resolve后整段没有新receipt。request撤销或owner变化清理pending与mailbox，提交再次核对当前context。原TAA draw、MRT/history/DS副作用和现有执行准入保持。

## 验证

最终3D728BC2…产品由独立源码快照全量Release x64编译，exit0，136秒；保留既有C4744 atomic及LNK4098警告。产品源码从完整1236项4512保存点及已部署A695覆盖构建，再合入本轮8个产品文件。NR Dx12相对原字节仅两个hunk：直接入口与首次resolve日志。共享树中另一轮未完成NR时域/预览更改未混入；共享树原样保留。SDK及静态库使用来源清单列明的junction，不宣称全部外部依赖已独立复制。

隔离树1236项构建观察与最终保存点对比0漂移。源码、测试与来源在 isolated/、isolated-provenance.json、delivery/isolated-source-final.json；中间01BC候选包含部分并行WIP，**未部署**，其测试不替代最终交付验证。

- 7套定向公共回归：TaaSourceOutput 48、TaaAutomaticWarp 584、TaaProjectionJitter45、TaaShaderAnalysis54、TaaPassWarp9725、FeatureTransition7组、NrReconfiguration33场景/201检查。三项unsafe mutation负控均按预期失败。完整shared regression未全跑。
- 最终实际DLL：DX11-w-DX12 6/6，native DX11 3/3，覆盖源NR、源→Present→源、自动切换、放大、延后producer与真实B12联合采集。
- 源返回宿主实际通过公共F6 factory/device/ForHwnd interop，24源→24普通Present→24源。两代分别source4/source3首次written=true；期间收集2/3条已完成private recording，读回源像素及辅助history。不是游戏画面验收，也未触发ChangeFeature。
- 真实B12宿主使用完整4668B字节码，前12帧producer CB未知，第4帧轮换color/motion资源。两后端均1 seed+7 joined，其中7个不同unknown producer。逐条核对同owner/capture、temporal t1 resource及真实raster MRT1/input_slot1/output_slot1；该case必须没有SR Evaluate且ready=false。初版测试的全段motion_hint搜索覆盖缺口已改为逐join检查。
- 捕获的星铁083513、绝区零B12、o0-only PS52与真实o1 AABD字节码，最终分析68检查通过。

早期AF2266宿主由于首次成功日志漏报，像素通过但总回执失败；证据保留，最终独立产品已通过相同闭环要求。新增精确断言的第一轮宿主编译遇到局部变量遮蔽警告，改名后/WX通过；没有删除断言。

## 下一步验收与实现入口

由用户自然手动新局确认3D72实际加载，检查源NR写出、深度/运动和持续反馈是否推进；单独验证菜单SR Apply重建。绝区零读取新的same_owner_joined记录，先闭合真实MRT运动writer、resolve CB0[138–140]/[167]、深度复制与raster投影jitter，再建立共享recipe。不能套用星铁矩阵或删掉拒绝条件。

星铁0.6全尺寸重建仍需确认真实低→高后处理链。6CA04A04AFEE2570包含bloom/LUT，88CBD14623C28B8E做linear→sRGB，F63F3FF630FEBDB4虽是blit但已知输入全尺寸；目前缺实际输出RTV/viewport及顺序，不能将任一含后处理的pass改成纯缩放。本轮没有完成这一项。

最终部署及测试总回执：build/taa-sr-apply-20261116/delivery/receipt.json；文件身份、16项保护SHA和状态在deployment-verified.json。构建、磁盘部署、实际加载、画面及性能各自验收。下方历史文档或共享build/out不代表本次交付。
