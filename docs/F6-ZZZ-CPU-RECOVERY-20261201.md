# 绝区零 MOD + BeforeSR CPU 回归

## 基线与目标

2026-12-01，PID 106352，已加载 `10dc52c5`，1 层 3-pass-in-one 69%、6× FG：

| 窗口 | 源帧间隔 P50 / P95 | NR GPU P50 |
| --- | ---: | ---: |
| MOD + BeforeSR 开 | 34.06 / 46.78 ms | 11.81 ms |
| MOD + BeforeSR 关 | 29.78 / 36.27 ms | 12.01 ms |

两段不是固定机位对照。4.28 ms P50 和 10.51 ms P95 是观测差，不是归因结论。开启段的 ZZMI 录制 P50/P95 4.30/10.71 ms、描述符 5.56/6.17 ms 是跨线程累计；BeforeSR 两次直接墙钟样本为 9.52、8.83 ms，均未报告退休等待。不能将这些值相加，或以 GPU 减负乘以 6 推导显示帧率。

保持原皮肤、滤镜预设、NR 参数和真实 GPU 退休不变。双开目标为观察到约 200 输出 FPS、源帧 P50 ≤ 30 ms，P95 ≤ 同轮双关 P95 + 2 ms；六倍生成节奏不等于测量到显示器逐帧扫描。

## 本轮处理

| 路径 | 减少的工作 | 保留的约束 |
| --- | --- | --- |
| ZZMI 录制 | 无关屏障、空绑定及无效索引视图提前退出；录制与捕获共享命令列表、资源查找 | 有效索引仍查实时范围；保留别名、split barrier、Reset、捕获和替换语义 |
| ZZMI 描述符 | 缓存镜像页 CPU 基址、块级有效位读写、同源范围复用查找、稀疏元数据拷贝 | 保留晚更新、跨页覆盖、无效传播及原镜像和锁的生命周期契约 |
| BeforeSR lane 获取 | 精确的已受理 core 复用 7 次导出查找及模块 pin 的证明；同代精确绑定复用 DXGI LUID 枚举证明 | 新绑定仍验证适配器；队列、设备健康、配置、当前注册 API、真实 runtime/list 和完成状态仍检查 |
| BeforeSR 回收 | 每轮扫描合并无工作的 pool 槽位锁获取 | 实际完成检查、释放与核心析构仍在锁外，同一 queue/fence 的退休条件不变 |

`ZZMI CPU source frame` 每 32 个源 Present 间隔采一次；`*_entries` 是已采到的侧车作用域数，不等于驱动 API 调用数，也不与旧 `scopes` 直接作差。`*_useful` 是实际记录/替换的子集。`descriptor_mirror_writes` 计追加的 CPU 镜像写或拷贝批次，`descriptor_mirror_slots` 计槽位；`descriptor_lock_wait_ms` 包含在 `descriptors_ms` 内。原生 Execute 墙钟不计入 `mod_ms`。

`HoYoShade external BeforeSR wall` 分列绑定、锁获取、回收、lane 获取次数及墙钟、`BeginFrame`、选择/编辑、输入准备、外部录制和提交。`sibling_path_inclusive_ms` 包含发生在兄弟路径的上述子段，不能另加；`wait_call_scope_ms` 含轮询，`retirement_wait_ms` 仅计有超时额度的 `WaitForSingleObject` 调用墙钟，`wait_calls=0` 不算 CPU 围栏等待。CPU 表与 Reflex 的边界不同，独立采样不伪造对齐。

## 实机复测

1. 使用同一固定场景、机位、帧率上限和 Reflex/叠加层配置；预热后每轮取 ≥60 秒。按双关、仅 MOD、仅滤镜、双开、重复双开采样。
2. 每轮绑定 PID、加载构建/SHA256、NR 设置和 FG 倍率；双开要有实际 MOD 替换提交与 BeforeSR `applied=true`，并检查原有皮肤及滤镜画面。
3. 每轮报告源间隔 P50/P95/P99、>50 ms 计数、输出 FPS、NR GPU 时间，并附对应的 ZZMI 侧车和 BeforeSR 分段样本。若未达标，先按锁获取、真实等待、`BeginFrame`、录制和提交的分布定位，不能以增删滤镜或改变 NR 预设替代目标。
