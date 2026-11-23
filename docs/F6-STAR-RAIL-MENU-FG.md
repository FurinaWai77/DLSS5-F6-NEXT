# 崩铁 TAA 菜单插帧

当前分两步：验证无场景导引的中间帧算子，再确认游戏菜单的来源和实际显示队列。有效 TAA 帧继续由现有 DLSSG 路线负责。SDK 报告 `On`、请求倍率或收到无导引的 Present，都不能证明显示了生成帧。

`ScreenSpaceMidpoint` 使用连续的最终色彩和 `OpticalFlowDx12` 的当前到上一帧矢量。首帧由调用者预热；GPU 切场标志、低置信度、无法匹配的边缘使用当前画面。静态相同像素保持原值。算子目前只进入离屏宿主，尚未接入游戏 Present。宿主用已知位移验证中间像素，并可在硬件上用真实光流跑同一算子：

```powershell
pwsh -NoProfile -File tools/tests/Test-ScreenSpaceMidpoint.ps1
pwsh -NoProfile -File tools/tests/Test-ScreenSpaceMidpoint.ps1 -Hardware
```

真实 Streamline 对照脚本位于 `OptiScaler/framegen/dlssg/tests/input-completion-sdk/run.ps1`。`-Menu off/zero/exact` 分别关闭生成、提交零运动与恒定深度、提交已知菜单平移矢量；脚本对照 SDK 实际报告的额外输出和桌面复制到的测试窗口像素。前台焦点是必要条件。2026-11-20 首轮后台运行得到 `focused=0`、`sdk_extra=0`；它证明了宿主在失焦状态下没有生成帧，**没有**回答零运动方案在有效输出时的画面质量。宿主不会修改已安装 DLL、游戏设置或帧配置。

取证版在崩铁 `StarRail.exe` 的 DX11→DX12、TAA 自动替换、F6 自有 DLSSG 路线上支持 `OPTI_F6_STAR_RAIL_MENU_FG_EVIDENCE=1`。默认关闭。测试用启动器须从设置了该变量的环境启动，后续游戏进程须继承该变量。测试顺序：大世界停留、打开目标菜单并滚动、回大世界、触发技能或加载。每段建议至少持续数秒，给每段记录本地时间；只需配置日志，无需录屏或截图。

查找 `StarRail menu FG evidence` 文本行。它关联同一个源 Present 的完成绘制数量、是否绑定 DSV、最后一个无 DSV 绘制的 PS/VS 和 FG 最终准入：`0` 无当次 Dispatch 准入，`1` 当次 Dispatch 有效，`2` SDK Off 并走原画，`3` 不安全而拒绝输出。只在状态变化或每 60 个绘制观察帧取样。第一帧和未覆盖来源没有记录。无 DSV 也可能是后处理；这些字段不是菜单标记，未观察到深度绘制也不能证明整帧没有深度。日志不记录呈现后的物理显示结果。

菜单信号确定后，生成帧只能在原有 DLSSG 已证明关闭的帧上进入物理输出。显示侧必须用实际创建队列提交、按同一队列的 fence 回收，并保留原始当前画面作为随后提交的源帧。验证时分别计数引擎源帧、接受的额外 Present 和实际显示；另外覆盖菜单返回大世界、遮挡和交换链重建。
