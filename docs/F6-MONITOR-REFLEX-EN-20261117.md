# F6：含 FG 的输出帧率、统一状态、Reflex 与英文（2026-11-17）

本轮已原位部署既有 local/F6-ASI，状态为 **DEPLOYED_IN_PLACE**，无 .next。游戏实际加载、画面和性能待用户手动新局验收。MI 的模型替换由 MI 会话独立推进，本版未混入其未冻结修改。

## 交付身份与来源

- 最终 DLL：**4E8D796F3C503A80578ECAB01BC447C5A535AB8D1E48CCD013CA96BB8380C408**，**33,251,328 B**，mtime UTC **2026-11-17T03:59:04.020Z**。
- 固定产物：build/f6-monitor-reflex-en-20261117/artifact-final/OptiScaler.dll。完整隔离源码树在同目录 integrated/；不能以共享 build/out 或随后 dirty 树代表本版。
- 基线为已部署 EE231043388B1D281DF356F196BC31B3EA3964DF5AF2175E4068A0D6A2D314A9，保留 D78D 私有 DXGI 边界和原生 RenderOwnerScope。
- 合入 TAA 冻结清单 E2A6F119FA4A724764EB6395E133456649BA00EF0F4EF5682D4675EB827D2851 的28项精选差异，以及精简提交8cd99b9、237f2ce的两批净删527行。后续精简轮次不属于本版。
- 本轮自有23项文件与公共测试入口增量已保存；唯一重叠为公共测试入口，按双方 suite/prepare 增量合并。没有整份覆盖共享入口及其余并行 WIP，没有复制 TAA 的 resource_build_* 生成头。
- 最终源保存点：source-final/manifest.json，SHA256 **589AEC7F90BBA1F1248C7A10380A568F6EC1D3767CF0EFBCD1DD0E9E1B0AD2ED**；1921源＋37静态库构建前后1958项零漂移。另2项 resource_build_* 由本次构建生成，before/after 单列，均早于最终DLL。

## 四项功能

### 输出 FPS

新增公共 FrameOutputRate 与 FgRuntimeStatus。DLSSG 在原有串行 GetState 查询内聚合 SDK 实际输出计数，没有添加额外 GetState；XeFG 在真实 SDK Present 返回之后读取 LastPresentStatus，不在仅表示 Dispatch 的 Present 方法中冒认输出。

左上角保留源 API 的 Hz，并增加“SDK 输出：x FPS（含 FG）”。统计至少覆盖250ms后发布，使用约1秒区间，3秒无新鲜证据失效；API/viewport/owner切换、序列不连续、失败和真实配置提交重置窗口。实际零输出可显示0 FPS。没有可靠计数显示“FG 后输出：未知”。

此值是 SDK 已报告的总输出速率，不能单独证明扫描输出、实际生成倍率或每帧生成成功。没有按请求倍率乘源帧率。真实共享 SDK 路线若每帧重新 SetOptions，统计可能持续未知；本版保留该限制。

### FG 状态

菜单每帧读取一次由生产线程发布的标量快照，监控、状态行和footer共用。UI读状态不调用SDK、不拿provider锁。统一canonical IFGFeature地址、唯一实例号、epoch与时效，避免虚基类地址差、同地址重建或旧owner输出导致错误状态。

状态区分关闭、外部管理、无路由、初始化、等待、暂停、输入中断、已启用但输出未确认、已观测SDK输出、SDK关闭/错误和过期。自有DLSSG、原神独立状态及Streamline输入均使用此状态。不再把未知逐帧倍率或短暂帧号差解释成“未开启”；只有新鲜的正输出才标记已观测输出。

### Reflex 与等待

source pacing按真实交换链、输入/输出角色和执行owner选择，覆盖DX11-w-DX12、Vulkan-w-DX12及原生source，而非游戏白名单。Native ZZZ使用真实sdkFrame。FG输入准入与可选pacing lease分离，lease失败不会将正确输入改成失败；fallback撤销当前lease和marker收据。

同一次调用先释放Present互斥，再结束执行guard，最后用冻结标量和有生命周期保证的lease执行Reflex Sleep/限帧。保留Reflex、用户cap、FG准入及真实GPU退休，不用取消等待来掩盖同步问题。

另在通用 IFGFeature_Dx12::WaitForUIAllocator 的真实Busy分支补充 fgUiAllocatorCpuWait，记录当前fence、slot、目标值和已完成值；覆盖已有注册/等待/核验并在错误日志前结束。未新增同步、GPU查询或等待。StarRail和generic虚调用互斥，无同名嵌套双计。CallerCpuTrace为CPU采样，20ms阈值及5秒预算仍适用，无span不证明无wait。

旧原神PID33236独立报告指出F6入口→回执中位2.138ms、FG源Present中位41.289ms；该局为EE231043＋诊断桥6E60，不能用来证明本DLL改善。普通Draw writer失效链累计CPU成本未测，不能把入口耗时当作外部桥全部成本。参考副本 FSR-PID33236-report.md；本轮未改桥或probe。

### 英文

补齐新增监控/状态以及原有遗漏文案，GenericDepth DX11/Vulkan原始ImGui文案统一经过翻译入口。SwitchRow使用StableLabel保留canonical ImGui ID。最终检查通过2104词条、2233项中文UI字面量覆盖和7项负控，未用翻译改变控件ID。

## TAA/HDR/NR 合版

TAA线12项生产源由对方独立验证与冻结源完全一致，回执 build/taa-zzz-feedback-20261117/final-main-production-comparison.json。修复包含packed consumer观察与9810 VertexID全屏VS、当前最终尺寸交付、NR guide key48与0.6 MV比例、未知transfer保持、Deferred Before/After颜色契约冻结、普通passthrough不因无关meter参数清掉历史。

详细来源和旧局限制见 [TAA专题](F6-TAA-ZZZ-FEEDBACK-20261117.md)。ZZZ frame5400投影缺CB只补诊断，未放宽合法producer/矩阵门。

## 验证

- 最终隔离Release x64 exit0，约111s；保留C4819/C4267/C4996/C4244/C4250/C4018/C4744/LNK4098等既有编译/链接警告，非零警告构建。DX11、DX12、DX11-w-DX12、Vulkan native与Vulkan-w-DX12生产编译项保持。
- 11个公共定向suite通过，包括输出率、状态、Reflex计时/转发、TAA投影/分析、颜色35项、Deferred seam87项、实际Look HLSL WARP688项、pacing生命周期21场景323检查。
- source scheduling CPU1065项（含780实际frame-latency adapter）、Reflex ownership19项、DLSSG state observation1471项/90次SDK模拟调用、实际producer observer方法83项均通过。
- runtime过期采样负控已按预期失败，证明持续Present不能续命旧SDK样本。最终本轮源码未改变该observer实现。
- **最终同一DLL 10/10实际宿主通过**：packed native/interop/fullsize/recovery/SourceNR，崩铁low/fullsize continuity，pixel SourceNR与source→Present→source，以及native/interop两项FP16 SR前滤镜。宿主PID与DLL/runtime hash记录在host-final-receipts.json；这些PID不代表游戏加载。
- low continuity为1 Create/58 Evaluate/0 Release，fullsize仅256→427真实尺寸变化多建一次后稳定；不在缺当前输入时用旧帧Evaluate。
- 完整公共shared未跑；runner明确SkipSharedRegression。moving-HEAD选项比较脚本和cleanup-entrypoints静态断言是已记录的基线限制，不能报完整回归全绿。原source scheduling fixture缺少StarRailF5DsTransport声明已修且最终通过。

## 部署与下一局

原位入口 tools/runtime/Deploy-F6.ps1，BuildId=local/F6-ASI。DLL最终SHA核验一致；FileId保持 **0x000000000000000000020000001b42ff**，local/F6-ASI及hk4e_cn/hkrpg_bilibili/nap_cn的四条硬链接保持；state、INI和三个profile即时5项SHA不变，无.next。没有改启动器选项/数据库/profiles，没有启动、退出或操作游戏。

用户手动新局重点：

1. 左上角源API与SDK输出FPS，尤其FG开启/关闭及恢复；未知需结合计数支持/时效，不按倍率推算。
2. TAA FG状态与输入空窗后的恢复，分别确认“已启用”与真实生成输出。
3. Reflex同报告分项、实际CPU等待和体感；新fgUiAllocatorCpuWait按同PID/TID/QPC/fence关联，不能跨样本相减或相加嵌套span。
4. 崩铁Auto色块/持续反馈，ZZZ低精度最终尺寸/NR深度运动/FG，以及两游戏残影。

本轮不宣称实机降低多少ms，也不宣称残影或Auto色块已验收。安装、实际加载、画面和性能分别记录。

总回执 build/f6-monitor-reflex-en-20261117/delivery-receipt.json；详细验证 verification.json；部署 deployment-verification.json；源代码保存点 source-final/，可在代码层面回退。本会话没有提交或推送并行dirty树。

## 等待语义参考

核对微软官方 [GetCompletedValue](https://learn.microsoft.com/windows/win32/api/d3d12/nf-d3d12-id3d12fence-getcompletedvalue)、[SetEventOnCompletion](https://learn.microsoft.com/windows/win32/api/d3d12/nf-d3d12-id3d12fence-seteventoncompletion) 和 [CommandQueue::Wait](https://learn.microsoft.com/windows/win32/api/d3d12/nf-d3d12-id3d12commandqueue-wait)：device removed的UINT64_MAX不是allocator退休证明，CPU event等待与GPU queue等待分别解释。本版保留原有同步，仅补generic Busy分支CPU计时，没有将教学示例的整帧等待引入产品。
