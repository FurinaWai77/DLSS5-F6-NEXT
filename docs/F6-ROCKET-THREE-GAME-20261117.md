# Rocket 三游戏注入、菜单与卡顿调查（2026-11-17）

用户手动测试；本轮由当前主会话创建只读子智能体调查。没有启停或控制游戏、修改启动器选择、配置、profiles、数据库、ASI 或 ReShade core。此报告记录问题和修复设计；菜单所有权及 shader 路由代码尚未修改。

## 当局与证据

日志根：`D:/APPS/test/TEST/HoYoShadeHub_Portable_1.4.5.0_x64_Full/log/sessions/`。当局日志与配置副本、逐文件 SHA256 保存在 `build/rocket-three-game-20261117/sessions/` 与 `evidence-manifest.json`。

| 游戏 / PID | session | 已证状态 |
|---|---|---|
| 崩铁 70920 | `20261117-030119_StarRail_70920` | F6 明确加载，Present 7329+；interop 未交付，native fallback 的菜单一直 owner-excluded。 |
| 原神 62296 | `20261117-030414_YuanShen_62296` | F6 明确加载，NR 实际成功；127 条 overlay 采样全部 owner-excluded，累计 calls=20700 / written=0。 |
| 绝区零 30952 | `20261117-030743_ZenlessZoneZero_30952` | F6 明确加载；6460 次 LocalPresent，47 条 overlay 采样全部 owner-excluded，末 calls=6300 / written=0；无实际 SR / NR / FG dispatch。 |
| 绝区零 71468 | `20261117-031008_ZenlessZoneZero_71468` | configured/runtime Opti 日志均 miss；原文件仍属30952，不能证明此局加载 F6。 |

原神完整 Opti 日志 SHA256：`A32AFF2F4903F4AF38448A8D0711AC3A48CCD110C7B778CB578F1EA22935359A`。绝区零30952完整 Opti 日志 8352行 / 509360 B，SHA256 `B96E60E43B6434FB1C2AFE354D014C57AADBE090DA686AF8A079D966BBF14205`。

前三局对应当时磁盘 F6 ABDA7D82…，已记录四硬链接与 Rocket cache 绝对路径交接；这证明 DLL 路径可达及部分局已运行，进程内已加载字节 SHA 仍 UNKNOWN。随后 TAA 会话已部署5CEA5C6A…，旧局不能证明新版本加载。

## 菜单共同断点

实际顺序为：FG SDK 创建与 hook 成功 → `SetFGSwapchain` 提前发布同 HWND 的菜单 owner → 最终 DX11 interop 的真实链 / FG4 接口或 wrapper 未交付 → native fallback 继续 Present → `OwnsMenuOverlay` 仍认可残留 candidate，`LocalPresent` 在进入 `MenuOverlayDx::Present` 之前以 owner-excluded 排除菜单。

原神日志1522行仅证 `real 0, fg 0`；不能套用另两局的 80070005。绝区零30952的1612/1613行是 HWND 路线 `real 0, fg 0` / 80070005，1654/1655行 legacy 同样失败并回退。`QI(IDXGISwapChain4)` 的 HRESULT 未单列，现证据不足以唯一归因为访问拒绝或哪一层接口。

源代码点：`hooks/FG_Hooks.cpp` 的 SetFGSwapchain / OwnsMenuOverlay；`wrapped/wrapped_swapchain.cpp` 的 LocalPresent；`hooks/DxgiFactory_Hooks.cpp` 与 `DxgiFactory_WrappedCalls.cpp` 的 interop 最终 QI / wrapper 交付及失败回退；`native/VkPresentBridge.cpp` 的 core.Create / LetGoOfOutput。

维护性修复设计：分离 FG GPU owner 与菜单 presentation binding；candidate 不授予排他权，完整交付后才按 generation + canonical COM identity 提交，失败或对应 source 结束时精确撤销。DX11 两套 factory、direct DX12、Vulkan-w-DX12 都要在各自最终成功边界闭合。Present 只读独立快照，不新增 fgLifetimeMutex 阻塞、不清 currentFGSwapchain、不强制 Release GPU owner。

菜单 output registry 也必须绑定实际 provider 输出身份和代次；仅同 HWND 与不同 queue 不足以归属。保留真实 queue/fence 完成、provider matching receipt、provider 后 queue 完成与 ReleaseFGPin 的退休顺序。

## Shader hook 独立问题

三局均出现 EnsureShaderHooks transaction refused `0x10DD`。这是 Win32 ERROR_INVALID_OPERATION，现标签 hr 容易误导。PS / VS / CS 已按真实实现路由，但 CreateBuffer / CreateInputLayout 用固定单 slot 与它们混同一事务；后两者 Add 返回值未检查。live slot 的实现入口变化可在 HookOwnership 本地触发此错，同批新 shader hook 随后回滚。现日志不能区分该路径和真正 Begin / Attach / Commit 失败，不能断言 Rocket 共享 Detours 事务。

后续沿既有 MethodHooks 收敛 Buffer / Layout 的 per-implementation original / thunk，同步 GIMI coverage / 安装 / 卸载 / 签名断言，并输出 phase、method、Win32 首错与 abort 结果。不能删除 live slot 所有权保护；该问题不能代替菜单断点的归因。

## 性能证据与边界

- 原神 NR 有570条 evaluate receipt；11条真实 queue/fence 完成的 NR GPU 分区：total 27.98–41.10 ms（均35.31），model 25.03–34.13 ms（均29.46），history 1.40–5.52 ms（均4.37）。这些不是排他整帧分区，不能相加推 FPS 或端到端延迟。
- 原神初次 CPU Evaluate 4022.720 ms（provider3329.145 / NRafter681.300），第二次1110.695 ms（NRafter987.835）；540条 Evaluate 仅2条≥50 ms。538条 srOutsideUnknown 中89条≥50 ms，最大1697.018 ms，持续停顿大量位于相邻 SR 调用之间尚未归属。
- 绝区零30952有20次相邻 LocalPresent 日志间隔>100 ms，最大6506.675 ms（6305→6306行）；这是 CPU 进入 Present 的间隔，缺少同期 GPU 分区和实际 SR / NR / FG 执行证据。
- 绝区零的 NR metadata / 签名探测告警不能直接判成 F6 NR 主路径根因；71468缺少加载证据，不能套用30952。

FSR桥最新集成与部署见 [FSR集成报告](F6-FSR-INTEGRATION-20261117.md)。桥部署、独立 SR 前滤镜开发和上述 Rocket 菜单缺陷分别记录；本轮调查尚不构成游戏修复验收。
