# 绝区零 TAA 大世界与崩铁 HDR 自动修订（2026-11-17）

## 交付身份

最终 `175C0E7139F3286F078517A022283B7E9B736CA884CDDB7AA62CEE2D7821E16E`／33,396,224 B，已原位部署。先前 `52F8284C` 候选从未部署；部署校验发现并行 MI 按键版本 `78C70FC3` 已安装，故从其完整保存点重合版，保留9项新增／修改输入，再叠加本轮11项 TAA／测试修改。

完整保存点 `build/zzz-world-nr-20261117/rebase-mi-input/source-final/manifest.json`：1949输入、37静态库、2生成头零漂移；Release exit0。源码标签 `0bd40fa` 不是完整构建身份。原 FileId、4条硬链接和5项即时配置状态保持；未操作游戏、启动器选项或 profiles。部署总回执为同目录 `delivery-receipt.json`，加载内存身份未知。

## 绝区零

用户反馈 TAA 下大世界 NR 无效。旧局 PID55616／21:35:23–21:38:06 +08，后期记录 `inverse product mismatch`；近裁剪面约0.03，旧绝对乘积误差首个超限约1.06e-4–2.83e-4。采集到的16份真实相机常量均来自更早阶段，不能证明后期失败矩阵本身正确。

本轮改为逐元素、按该点积乘积尺度计算的 float32 后向残差；保留既有绝对误差下限、空间列正交、W范数、深度列、near/far、有限数、±2px jitter、双向完整 raster inverse 和当前帧资源／线程所有权。拒绝日志补全残差、是否计算 raster，以及实际 current/inverse 四行矩阵，便于再次失败时取得真实输入。未增加 Present NR 兜底、资源池或旧帧复用。

独立双精度解析相机在 CB 边界分别量化为 float32：180正控中旧门误拒108例，900错相机／投影负控全部拒绝。旧 `8CBC5316` DLL 在相同 world-camera 宿主中失败，候选通过。最终同一 DLL 两个 DX11 后端各覆盖 packed、CB范围、40帧拒绝后恢复、256→427最终交付；interop 分支有本帧 Source NR 与细节历史写入。此证据仍不代替游戏大世界验收。

## 崩铁

旧局 PID29148 两次 Off→Replace 均重建 NGX，当前TAA／NR已有输出，但自动 recipe 未声明 HDR。手动 Linear HDR 后转换开启，回 Auto 又退为 transfer unknown；没有证据支持旧对象缓存残留是根因。

仅为完整4384B `PS0835130E06208EA4` 的实际 t1／t2／t3／o0角色、`R11G11B10_FLOAT` 当前颜色视图声明 scene-radiance SR HDR intent。完整字节重算 FNV；泛用、伪装hash或缺失绑定不继承声明。输入效果域保持 `SourceValues`，预曝光、绝对亮度及完整 transfer 仍未知。

PID29148 的光照／雾输出 resource9 供 TAA 使用；TAA 两个输出在 resource10／11间轮换，已接受的6CA消费者读取resource10，再做对数曲线、LUT及明确显示编码。归档在 `build/zzz-world-nr-20261117/intake/starrail-hdr/colour-contract/receipt.json`。TAA采样1219／1350夹住消费者1222，未采到1222同帧TAA metadata；不将其表述为新的完整同帧采集。

## 验证与后续验收

最终同一 DLL **13／13宿主**通过：8项 packed、1项 NR Auto HDR、2项 MI按键、两个后端各1项 MI＋TAA。7套公共定向回归共12564检查，另显式传入真实崩铁／绝区零 DXBC 的82检查通过；完整 shared 明确跳过。NR Auto宿主使用显式HDR源契约，连续90个测量帧有限、alpha正确、原始颜色未改写且亮度跟随输入；它不是实际自动0835游戏 UI 关开循环。

仍需用户手动新局验收：绝区零进入大世界／切场景后 NR 是否持续；崩铁保持 HDR自动，反复关闭／开启TAA替换后颜色、曝光及NR是否恢复。游戏画面、性能与实际加载尚未验收。F5上游NVFP4同步由另线继续，本版未包含该线未完成产物。
