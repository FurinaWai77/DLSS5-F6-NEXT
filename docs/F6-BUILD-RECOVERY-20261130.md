# F6 本地 build 退役：恢复入口

本页记录本地 Git 和保留库，不是推送、重新构建或部署回执。日常开发以当前分支为准。归档分支独立于 `build` 下的目录；检查归档请用 `git show`、`git ls-tree`，不要整树检出旧版本（旧树可能跟踪现已受限的二进制）。

| 对象 | 恢复入口 | 边界 |
| --- | --- | --- |
| 当前共享源码 | `35071b8`，后续 DXC 路径变更 `254d6419` | 含此前未提交源码和基米基准源码，不是已部署版本 |
| 已部署 10359 对应冻结源码 | `codex/f6-frozen-10359a561706` (`c84e89de`) | 23/23 个回执列出的生产文件匹配；不是独立完整 SDK 或可复现编译证明 |
| 历史开发候选 | `git branch --list 'codex/f6-frozen-*'` | 见各提交说明；`partial-67231f7c` 和 `partial-ac37191f` 不完整 |
| 性能 A 基线 | `codex/f6-perf-ab-20261129` (`e118b840`) | 已检查嵌套工作树无未提交源码，不需要保留其物理工作树。删除后分支仍存在；不要为清理该目录而删除分支或全局清理其他工作树 |
| 普通回归脚本和验收摘要 | `git show codex/build-evidence-20261130-other:recovery/README.md` | 列明所收文本、私有恢复记录和原始证据缺口，不是完整回放 |
| 嵌套夹具 | `codex/build-nested-fixtures-20261130` (`25b7f790`) | 28 个嵌套 Git 入口盘点；保存修改的文本差异、未追踪源码、删除路径和基线 ID；不含第三方仓库的所有对象 |
| 旧原神 Bridge 本地提交 | 同上分支中的四个 `bridge-*.patch` | 在临时 Git 索引按序应用到原仓库 `c37d3a54`，结果树与本地 `5ce2efbf` 完全相同；不是当前部署 |

运行件位于指定安装的 `OptiScaler/local/F6-ASI/Lib/Frozen-10359`。`F6Mod.asi` 由三个 MI 适配共用；`ReShade64.dll` 是独立运行库。两者每种各一份，哈希和来处见 `Lib/retention-receipt-mi-reshade-frozen-10359.json`。`Lib/NR-AB` 的另一份 OptiScaler 用于 NR 对照，不是第二套 MI / ReShade。原始私有回放索引单独保存在 `D:/DATA/F6-Recovery/quark-offload-20261121`，不入 Git。

`build` 包含指向目录外的 junction（包括源码依赖）。清理时不能递归进入链接目标。删除 `build` 不等于删除已提交的源码，但会丢失未保留的旧 EXE、日志、原始像素、转储和部分历史夹具。不要把历史路径或哈希清单当作原始文件可恢复的证明。

## 最小回归数据

部署更新（2026-11-30）：经用户授权，已移除 `Frozen-10359` 中的旧 DLL 和 ASI 保留件；该目录只保留原 ReShade。新配对位于 `Lib/Candidate-c7e5e8c7`，`OptiScaler.dll` SHA256 `50D370B5669E9B7D3D8CEABDC0C3E57815343B9B959799ACD18717C2F29A5318`，`F6Mod.asi` SHA256 `5D7F3535BA57F69986032A0943E434A59EF119B3D62166C1D833C69156DF1A0D`（ABI 5）。结果 `DEPLOYED_PAIR_IN_PLACE`；安装槽及三个缓存目录共八条路径独立读回匹配，四个 DLL 硬链接保留，无 `.next`。`Lib/NR-AB` 保持不变。此记录不证明游戏已加载或性能改善。

- **原神 NR**：Recording B 的 24 帧同源 A/B 输入、FB16 对照与最终端点沿用 `Lib/Replay-Inputs` 中的各一份文件；掩码、逐帧表和历史参照值在私有目录 `D:/DATA/F6-Recovery/nr-recording-b-46092-20261130`。独立复算比对 1,927 项，最大差为零；这不是实机验收。旧 90 帧和 48 帧实验缺少完整同源输入，不视为已保存。
- **绝区零 MI**：`D:/DATA/F6-Recovery/mi-remielle-wings-20261130` 保存了 Remielle 翅膀双姿态输入及其身份回执。它不是完整可安装 MOD，也不证明当前宿主能重放。
