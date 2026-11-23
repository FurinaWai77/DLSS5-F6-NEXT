# F6 SR 前滤镜私有 DXGI 边界与原生设置应用修复

日期：2026-11-17；范围为 F6。MI 由用户交给 Astra，本轮未改 MI。

## 已交付身份

- 既有目标：`D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/OptiScaler/local/F6-ASI/OptiScaler.dll`。
- 最终 SHA256：`D78DB7E31517EB1ED8CD8EF8BF1DC8D290791C166D7BF569C086241E49B2F4FE`；33,225,216 B，文件 mtime UTC `2026-11-16T23:20:56.1582256Z`。
- 原位部署时间约 2026-11-17 07:26 +08，状态 `DEPLOYED_IN_PLACE`，并非待替换文件。FileId 和四条硬链接保持；五项即时检查的配置／状态文件 SHA 保持。
- 基线是已装 580D 保存点：`580DC4D98D0F424504618C6AB4DD46B3C5856FD88044964E7958A6C8F22B184B`。本轮保留该基线的 TAA 连续性与全尺寸修订，未混入并行未封版的 HDR、NR、FG、FactoryHookTarget 或 native state guard 改写。
- 冻结 1909 项源／测试资产及 37 项静态库；库身份与基线一致。源码清单：`build/before-sr-private-boundary-20261117/source-final/manifest.json`，SHA256 `EEBAC931C1E011C993BC20A010B8AC925DB2117304ECE2CA6FDC1A1E12420C47`。
- 编译入口为隔离根的 `build.ps1 -Jobs 8`，MSBuild exit 0，最终增量构建 33 秒；原有 C4744／LNK4098 警告仍在。源码、构建、宿主、部署和游戏验收分别记录。

## 问题与实现

### 私有滤镜交换链被公共 DXGI 路由接管

OwnedRuntime 创建隐藏窗口和交换链时，原路径会进入 F6 的公共工厂 hook／wrapper。它能够执行 SetPlainSwapchainInterop、覆盖当前交换链和 DX12 queue/device，并将私链包成游戏的 WrappedIDXGISwapChain4。该路径可以打断原有互操作归属和 TAA 源帧观察；不能仅用跳过 FG 创建的标志解决。

新增 `runtime/PrivateGraphicsScope.h`，用可嵌套的线程局部 RAII 边界标识同步私有图形调用。HoYoShade 的私有工厂、runtime 创建、渲染、flush 和销毁／释放置于该边界。DXGI factory 导出、native hook、wrapped calls 和显式 factory wrapper 在私有边界内直接调用各自的真实入口；后置 Returned observer 同时排除该边界。实际 GPU 提交、D3D11 EVENT／D3D12 queue-fence 退休继续执行。

边界只描述当前线程的同步调用用途，不承担跨线程对象身份认证。自然 ReShade 的普通 RecordStage 调用没有整体被标成私有。Vulkan 原生、Vulkan-w-DX12 及其他公共后端保留；本轮不新增 Vulkan BeforeSR 能力。

### 原生 DX11 SR 隐式依赖普通 Wrapped Present 应用滤镜设置

扩展宿主发现，原生 DLSS 配合 Dx11wDx12SC 呈现时，SR 可连续输出，但滤镜一直不执行。旧路径只有普通 Wrapped Present 和 DX11-w-DX12 Evaluate 创建 RenderOwnerScope；该组合两者都不经过，desiredSettings 永远未进入 applied，BeforeSrDx11 在 Selected 检查即退出。

在 `IFeature_Dx11::EvaluateWithOutput` 的真实原生 SR owner 入口复用既有 RenderOwnerScope，使设置在当前调用边界应用，生命周期覆盖整次 Evaluate。保留 Selected、资源身份、颜色准入与退休条件。

## 同一最终 DLL 验证

| 用例 | 最终结果 | 证据 |
|---|---|---|
| DX11-w-DX12 SR × native public factory | PASS，PID57996 | final-interop-native/receipt.json |
| DX11-w-DX12 SR × wrapped public factory | PASS，PID57732 | final-interop-wrapped/receipt.json |
| 原生 DX11 SR × native public factory | PASS，PID79564 | final-native-native/receipt.json |
| 原生 DX11 SR × wrapped public factory | PASS，PID84672 | final-native-wrapped/receipt.json |
| 托管核心、缺省启用、关闭、缺核心、坏核心、普通 native | 6/6 PASS，均 exit0 | final-managed/result.json |

上述四例使用真实 F6 DXGI 导出、真实隐藏 HWND、真实 ReShade 与 vendor DLSS。公共工厂分别通过自定义 IID 验证 native／wrapped 身份。每例先建立公共 Dx11wDx12SC，再执行 FP16 源滤镜：三阶段、每阶段四帧，12 次连续当前输出正确，源字节与辅助 MRT 保持。日志断言为一个公共 interop owner、零额外公共 plain／wrapped 交换链；实际 effects 执行另有独立日志。

新测试参数 `Test-TaaHook.ps1 -FactoryRoute native|wrapped` 仅影响一次性宿主 INI 与可选第三宿主参数。默认用例路径保持，已装用户配置不改。设置 FGInput=Upscaler、FGOutput=DLSSG、External=false、Enabled=false 只为建立真实呈现互操作，测试不声称产生 FG 帧。

公共定向六个 suite 全通过：PrivateGraphicsScope、MethodHooks、ProviderOutputCreation、BeforeSrInput、SwapchainHookBoundary、D3D11On12FactoryBoundary。TLS 的九项检查包括跨 translation unit、嵌套、异常恢复、Invoke 返回值与线程隔离；其他已计数项为 109／40／3026／114。完整共享回归显式跳过。

### 负控与覆盖边界

580D 使用同一冻结宿主和核心，native／wrapped 两种公共工厂路由均 process exit0、像素正确，但新增公共归属断言均按预期 FAIL：额外 plain=1、额外 WrappedSwapChain=1。说明只做像素测试不能发现私链公共接管。修复版两项均为0。

原生 owner 修复前中间版 6DCE9E66 的 native+interop 宿主 PID35068 持续有 TAA 输出，却无 settings applied／owned runtime／滤镜执行；加入现有 RenderOwnerScope 后，最终 D78DB7E3 两个原生组合均通过。普通原生呈现控制 PID86572 也已通过。

实际两种公共 factory 配置有动态覆盖。修复版的 owned factory 在工厂出口即直通 original，因此未声称动态执行了深层 wrapped private early-return；该防线及 Returned 排除由源码复核和定向公共测试约束。未向生产 DLL 增加测试状态探针。

## 游戏测试与其余问题

本轮未操作或启停游戏，也没有新游戏 PID／已加载内存 SHA。手动游戏画面、SR+NR+FG 组合、延迟与残影均待验收；宿主时间不是游戏性能。

F6 托管 SR 前路线会自行加载兼容核心，无需再额外注入 ReShade。用户手动重开游戏后，在 F6 选择 HoYoShade 超分前，确认游戏根目录 ReShade.ini 指向有效 preset，且 preset 有启用技法，再检查效果与 SR 是否持续。PID68516 的旧局已有失效 preset 路径证据，本轮没有更改该用户配置。原生 DX11 仍只支持 F6 管理的 soleRuntime，external／natural 原生路线尚未接通。

崩铁、绝区零使用 F6 自有 TAA／NGX 输入，不依赖原神 FSR；原神继续外部桥。浮点 SourceValues 保留源数值，不据格式推断 linear／sRGB，也不新增曝光／gamma／tone mapping。

HDR 色块的 transfer／曝光与 NR 回贴问题仍由 TAA 并行会话核查。本次 DLL 不含其尚未封版的新 HDR 修改，不据用户切换 Linear HDR 的反馈宣称因果已证或画面已修复。Rocket 三游戏 overlay／hook、NR 残影及延迟等既有待办继续保留。

## 证据入口

全部路径相对于 `build/before-sr-private-boundary-20261117/`：

- `build-receipt.json`、`build-final.log`、`source-final/manifest.json`：构建与源码身份。
- `verification.json`：同一最终 DLL 的10个正例、两个旧版负控和公共检查。
- `negative-580d-native/`、`negative-580d-wrapped/`：负控进程、像素与公共接管日志。
- `deployment-before.json`、`deployment.json`、`deployment-verification.json`：原位部署、FileId、硬链接和保护身份。

本轮主会话统一实现和集成；只读 Sol high 子代理独立复核了私有路由、测试方案、旧版负控及原生 owner 缺口。
