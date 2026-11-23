# GIMI、SRMI、ZZMI 结构审查与选包修订

2026-11-22。Release x64 候选 `E172F34C` 来自当前共享工作树。完整 SHA256、DLL 位置和各组回执见[验证记录](../build/mi-selection-review-20261122/verification.json)。

## 代码归属

| 范围 | 执行路径与本次决定 |
| --- | --- |
| 三款游戏的包配置和选择历史 | `SelectionFields` 统一保存字段、旧式 `[GIMI]` 键和每款游戏已有的 `selection-v1.ini`。菜单直接编辑一份草稿，开关只作用于已提交的选择。 |
| 原神、崩铁、绝区零的 DX11 绘制 | 三款共用 `GimiRuntime`、`GimiDx11Executor` 和物理绘制入口。菜单和运行时共同调用 `ParseComponents`。运行时携带已解析的着色阶段和槽位进入编译、绘制准备，PRE 检查与部件匹配仍在执行器中完成。 |
| 绝区零原生 DX12 | 与 DX11 共用 `MakeSelectionLoadRequest`、宿主导入、INI 与计划编译。DX12 保有整包模式、原生材质与蒙皮提交。命令列表资源按参与提交的队列和 fence 退休。 |
| 公共菜单与 Rocket 目录 | 从游戏源交换链选择 MI 执行器，能区分原生 DX11、DX11 转 DX12 和绝区零原生 DX12。目录结果绑定游戏、API 和宿主路径。 |

旧菜单拒绝运行时支持的 `vs-t127@Face`。现有回归覆盖显式、旧式和结构化入口、重复名、非法槽位、空子项，以及两个后端的包和依赖列表。打开菜单、应用草稿和恢复配置时，已移除同步的整包宿主修复。准备包的工作线程会验证原宿主的游戏身份。可正常读取同一批文件、却声明另一款游戏的宿主会让位给验证通过的同游戏配套宿主。仍可使用明确指定的合法宿主。 [选包与卡片测试](../OptiScaler/menu/tests/MiRocketCardsTests.cpp) · [宿主恢复测试](../OptiScaler/mods/gimi/tests/user_state.cpp)

## 离屏结果

| 路径 | 使用同一候选 DLL 的结果 |
| --- | --- |
| 原神 GIMI | 沃雅妮莎从带旧宿主的选择历史恢复，原生、包装、互操作、包装互操作四条路线均通过换装子绘制对照。 [4/4](../build/mi-selection-review-20261122/genshin.json) |
| 崩铁 SRMI | 知更鸟「晴歌」原包的头发、脸、身体与参考像素一致。首次并行运行原生和包装两条路线超过夹具 6 秒准备窗口。相同 DLL 与原包独立重跑四路全部通过。 [首次](../build/mi-selection-review-20261122/starrail-first.json) · [重跑](../build/mi-selection-review-20261122/starrail-isolated.json) |
| 绝区零 ZZMI | DX11 的索引绘制、顶点资源检查、关闭回退覆盖四条路线。原生 DX12 实体显卡的内置饰件卡、借用顶点流、网格、现代索引缓冲、材质、管线库和关闭回退均通过。 [DX11 12/12](../build/mi-selection-review-20261122/zzz-dx11.json) · [DX12 7/7](../build/mi-selection-review-20261122/zzz-dx12.json) |
| 菲欧妮 Body A | 实体显卡加载候选 DLL 回放两帧姿态，高索引、材质刷新、运动历史与回退共 14 次像素对照，均为零差异。WARP 源码直连回放也得到 14 次零差异。完整 DLL 走 WARP 时，日志识别出非主适配器，未见蒙皮包激活，第二帧出现 4053 个差异像素。 [实体显卡](../build/mi-selection-review-20261122/body-a-hardware.log) · [WARP 直连](../build/mi-selection-review-20261122/body-a-source-warp.log) · [WARP 完整 DLL](../build/mi-selection-review-20261122/body-a-full-dll-warp.log) |

## 剩余问题

- 绝区零菜单现在单列蒙皮替换提交数。累计处理的原绘制包含静态替换、跳过以及成功提交的蒙皮绘制，无法据此判断最后显示的角色颜色。菲欧妮 Body A 实机外观和持续卡顿仍需在同一局核对颜色 pass、实际提交与最终画面。
- 崩铁代表子绘制的离屏颜色已经对齐。用户反馈的运行中材质错位、FG 运动大多边形和卡顿仍分别待定位。这轮没有游戏内延迟采样。
- DX11 整包模式会在部分未命中的绘制上查询 VS、PS、输入布局和候选资源。共同执行器仍是测量这段 CPU 开销的位置。这轮未取得可归因的每帧毫秒数。
