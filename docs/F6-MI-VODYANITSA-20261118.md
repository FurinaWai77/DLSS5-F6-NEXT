# F6 MI 原神面部贴图验收候选（2026-11-18）

`local/F6-ASI` 已原位部署 `49BBEC03`，Release x64 DLL 33,648,128 字节，SHA256 `49BBEC03BC7A918757EC4EB29042F5340F729D9DCDA35F3924C414383BE2561A`。使用 `90C4450A` 的已部署源码内容保留 NR 草丛光照修复，仅叠加 7 个 MI 源文件。原 FileId、4 条硬链接和 5 项配置哈希保持，无 `.next`。未启停游戏或启动器，实机新局尚未验收。

## 原神 MI 游戏验收

从现有 F6 启动路线打开原神。游戏内按 `Insert`（若改过则用现有菜单键），进入 **Pro → GIMI → MI 多入口 MOD**，填这三项：

| 界面字段 | 填写值 |
| --- | --- |
| MOD 文件或目录 | `D:\APPS\XXMI\GIMI\Mods\Summer Bikini Vodyanitsa no toggle` |
| 原宿主根 INI | `D:\APPS\XXMI\GIMI\d3dx.ini` |
| 组件入口 | `ps-t0@TextureOverride\Mods\Summer Bikini Vodyanitsa no toggle\Vodyanitsa.ini\VodyanitsaFaceADiffuse` |

组件入口应是单独一行，`ps-t0@` 已指定绑定，其余字段留默认。点 **应用所选入口**，勾 **启用所选入口**，点 **保存设置**，再手动退出并重开原神。F6 读取原宿主配置；此验收不另加载 XXMI 注入器。

让沃雅妮莎（Vodyanitsa）在场景中出现并拉近镜头，看正脸有无贴图替换或异常；重新打开 MI 面板，记录 **执行 / 匹配** 两个数和它们上方的状态文字。匹配增长表示找到了候选；执行增长与面部显示正确需要分别判断。本次只验收面部漫反射贴图，服装、网格、LOD 和骨骼不在此用例内。NR、FG、TAA 用现有设置，不必为这次修改或复测。

## 已验证的边界

- 生产编译器使用原宿主、Core 和 Vodyanitsa MOD 宣告，共导入 24 个 INI，得到 605 个程序、101 个变量和 150 项资源声明。同哈希着色器覆盖由编译器整组准入，按规范节名跑全部 PRE 和 POST。`overrule` 允许合组，不丢弃其他成员；最后一节的默认值可以清除此前的显式 `filter_index`。独立观察只接纳能整组执行的规则。
- 最终 DLL 在原生与 wrapped DX11 离屏宿主中都发布了真实 GIMI 会话，并读取本机原 INI 和 Vodyanitsa 的 BC7 sRGB DDS。合成游戏纹理产生原版入口 `60512e64` 的哈希；真实 MOD 的 `checktextureoverride` 和 `this` 绑定执行后，连续 4 帧每帧只绘制一次，两个核对像素与独立直接绘制原 DDS 的结果一致，原 PS SRV 及绘制状态恢复。离屏宿主把 LocalAppData 定向到各自夹具目录。
- `82` 个离屏宿主使用同一 SHA：72 个三游戏公共绘制、2 个覆盖组顺序用例、2 个 Vodyanitsa、2 个原版 ZZMI 血条、4 个 MI/TAA。组用例同时检查 PRE/POST 的节顺序、状态更新和一次原调用；CPU 定向检查覆盖未经授权的重复组、末节滤值和不可拆分的观察组。完整公共回归未运行。没有真实游戏 PID、画面或耗时结论。
- 崩铁 SRMI 的原 Core 仍阻塞于 `BatchedPose.ini:35`：`checktextureoverride = cs-t0` 要读实际 Dispatch 的 CS SRV/UAV，保留原调用边界和恢复。绝区零 ZZMI 的原 Core 仍阻塞于 `TTLib.ini:1277`：`o0 = set_viewport no_view_cache bb`，同库还有基于资源别名的视口选择，需要真实 RTV 绑定及视口恢复。原版血条的专用 GPU 验证不代表 TTLib 已接通。这两款暂不安排新的 MI 游戏测试。

部署和源码校验见 `build/mi-closure-20261118/delivery-receipt.json` 与 `source-final.json`。同 DLL 的原神、崩铁、绝区零及 MI/TAA 回执在 `build/mi-closure-20261118/final-validation/`。
