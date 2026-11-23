# F6 / Neo FSR 显式 HUDless 接入合同（2026-11-17）

消费端由 F6 主会话独占；本轮 F6 消费逻辑已随最终 `91E0D994…` DLL 原位部署。提供端由 Neo-FSR-Bridge 会话维护。当前没有要求 F6 增加新的 DLL 导出；优先复用同一次 NGX Evaluate 的显式参数，避免两个时序和所有者通道。

Neo 本轮新增的是独立的 `HudlessV1` provider 注册 API，由 Neo 所有者管理，未随本轮 F6 DLL 或桥部署。F6 仍只消费 NGX 参数中的显式候选，不把普通 SR、旧 `final_scene_snapshot` 或同尺寸资源当作 HUDless 来源。真实游戏最终 HUDless 提供者仍待确认。

## 当前实现的参数 ABI

- Opti.Hudless：DX11 为 ID3D11Resource*（实际 Texture2D），DX12 为 ID3D12Resource*；同时接受现有 NGX void* Get 回退。提供端在当前成功 Evaluate 的参数中设置；无候选时必须 Erase/清空，不能遗留上帧。
- Opti.Hudless.State：unsigned；DX12 必填真实 D3D12_RESOURCE_STATES，显式 COMMON=0 有效，缺失拒绝；DX11 不需要此键。
- Opti.Hudless.Flip：unsigned，可选；0原行向，1上下翻转。不取反颜色、不改alpha。

没有实现或承诺 Opti.Hudless.Frame 等额外键。来源身份由本次被选中、实际成功的 NGX Evaluate 绑定到 F6 source receipt；它包含 frame/generation/owner epoch/feature/config/output/provider/swapchain。本帧后续 NR 变更或 Uncertain 会拒绝旧候选，不能旁路。

## 提供端必须满足

1. 资源来源须明确证明该图像没有 HUD；普通 SR output、早期颜色或历史输出本身不能证明。若没有真实提供者，请报告缺口，勿填充一个看似同尺寸的资源。
2. 与该成功 Evaluate 输出属于同一帧、同一相机、同一画面空间；尺寸为该实际最终输出尺寸。2D、单样本、单层、单mip，完整颜色格式和alpha。颜色数值域、曝光及后处理状态与最终用于FG的Present颜色相匹配。
3. DX11 的生产写入与当前 Evaluate 使用同一 immediate context；候选需一直保持有效到该帧 Present 捕获。晚期内容复制发生在 F6 backbuffer copy 后、既有 DX11 Signal/Flush 前；F6 ComPtr持源，随后 DX12 Wait同一个实际fence，再在已有copy list捕获到FG owned颜色。
4. F6不消费外部 Ready/CPU return 作为GPU完成。DX11资源的再次写入必须遵循同一immediate-context顺序；多队列/跨设备来源不满足这个已有合同，应先暂停并提出真实fence/owner接口，不能猜一个COMMON状态或复用旧帧。
5. 原生DX12在最终颜色mutation确认后由真实UI list晚期复制；保留源ComPtr直到该实际UI recording的fence完成，保留/隔离失败退休；SDK颜色复用继续走既有退休门。
6. NR后没有匹配的HUDless素材时保持无HUDless，不把pre-NR来源发布到NR后最终图像。要支持NR后的HUDless，需要另行闭合相同NR/后处理的明确生产者，不改现有拒绝条件。

## 对接验证

F6 与 Neo 已冻结 76 项联合夹具，覆盖生产参数解析／复制／colour policy，以及同适配器 D3D11→D3D12 共享纹理和双向 fence。该夹具不等同于完整 F6 DLL、SDK 或 Present 联测。Neo provider API 的候选与回归记录见 Neo 工作区的 `build-neo-release/hudless-api-20261117-143119/RESULT.md`；候选仍由 Neo 所有者决定是否部署。

提供端请留痕：实际来源点、原始frame/owner/output与新HUDless资源身份、为何可证明无HUD、实际尺寸/格式/颜色/曝光/行向、真实队列顺序；可交付一个合成且有非对称RGBA/晚期写入的联合宿主。F6已有生产copy的WARP晚写/flip/alpha回归和colour mutation拒绝回归，仍需联合宿主证明提供和消费接通。不要操作游戏、修改用户配置或部署桥；最终部署由各所有者在协调后执行。
