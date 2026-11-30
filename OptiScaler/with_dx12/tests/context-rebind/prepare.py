from pathlib import Path
import importlib.util

root = Path(__file__).resolve().parents[4]
spec = importlib.util.spec_from_file_location(
    'extract', root / 'OptiScaler/dlssnr/tests/nr-reconfiguration/prepare.py')
parser = importlib.util.module_from_spec(spec)
spec.loader.exec_module(parser)
take = parser.extract
replace = parser.replace_once
bridge = (root / 'OptiScaler/upscalers/IFeature_Dx11wDx12.cpp').read_text(encoding='utf-8-sig')
shared = (root / 'OptiScaler/with_dx12/dx11_with_dx12.cpp').read_text(encoding='utf-8-sig')
shared_header = (root / 'OptiScaler/with_dx12/dx11_with_dx12.h').read_text(encoding='utf-8-sig')

evaluate = take(bridge, 'bool IFeature_Dx11wDx12::EvaluateWithOutput(')
prepare = take(shared, 'Dx11WithDx12::PrepareResourcesResult Dx11WithDx12::PrepareUpscalerResources(')
sync = take(shared, 'bool Dx11WithDx12::EnsureSyncResourcesLocked(')
process = take(bridge, 'bool IFeature_Dx11wDx12::ProcessDx11Textures(')
init = take(bridge, 'bool IFeature_Dx11wDx12::BaseInit(')
assert evaluate.index('submissionUnfenced') < evaluate.index('BindImmediateContext(') < evaluate.index('BeginBeforeSrSource(')
assert evaluate.index('BindImmediateContext(') < evaluate.index('ProcessDx11Textures(InParameters, bridgeSrSource, contextUse)')
assert evaluate.index('Dx11DeviceContext.Get(),') < evaluate.index('CopyBackOutput(outputCopy, canDeliver)')
assert 'BridgeInputs(Handle()->Id) : nullptr, &use' in process
assert 'Init(device.Get(), context.Get(), BridgeWorkDevice(), Dx12CommandQueue)' in init
assert 'UpscalerContextInUse != (use && use->active)' in prepare
assert 'WithDx12::GetD3D12' not in prepare and 'WithDx12::GetD3D12' not in sync

create = take(bridge, 'bool IFeature_Dx11wDx12::CreateD3D12Objects(')
create = replace(create, 'lists[slot]->Close()', 'TestClose(lists[slot].Get(), slot)')
create = replace(create, 'CreateEvent(nullptr, FALSE, FALSE, nullptr)', 'TestEvent()')
feature_bind = take(bridge, 'bool IFeature_Dx11wDx12::BindImmediateContext(')
feature_bind = replace(feature_bind, 'nextContext != Dx11DeviceContext',
                       'simulateNewWrapper || nextContext != Dx11DeviceContext')
cache_bind = take(shared, 'bool Dx11WithDx12::BindUpscalerContext(')
cache_bind = replace(cache_bind, 'if (Dx11DeviceContext == context)',
                     'if (!simulateNewWrapper && !simulateCacheDrift && Dx11DeviceContext == context)')
cache_bind = replace(cache_bind, 'if (Dx11DeviceContext != context)',
                     'if (simulateNewWrapper || simulateCacheDrift || Dx11DeviceContext != context)')
order = take(shared, 'bool Dx11WithDx12::OrderContextChangeLocked(')
order = replace(order, 'nextContext->Wait(Dx11FenceTextureCopy, value)',
                'TestContextWait(nextContext, Dx11FenceTextureCopy, value)')
bodies = [take(shared, name) for name in (
    'Dx11WithDx12::UpscalerContextUse::~UpscalerContextUse(',
    'bool Dx11WithDx12::IsImmediateContextForDevice(',
)]
output = root / 'build/common-core-tests/Dx11ContextRebindProduction.inl'
output.parent.mkdir(parents=True, exist_ok=True)
output.write_text('\n'.join([*bodies, order, cache_bind, feature_bind, create]), encoding='utf-8')
depth_types = [take(shared_header, f'using {name} =') + ';' for name in (
    'D3D11_TEXTURE2D_DESC_C', 'D3D11_TEXTURE2D_RESOURCE_C',
)]
(output.parent / 'Dx11DepthTypes.inl').write_text('\n'.join(depth_types), encoding='utf-8')
copy_texture = take(shared, 'bool Dx11WithDx12::CopyTextureFrom11To12(')
copy_texture = replace(copy_texture, 'resource->GetSharedHandle(&transferHandle)',
                       'TestTransferHandle(resource.Get(), &transferHandle)')
prepare_texture = take(shared, 'bool Dx11WithDx12::PrepareTextureFrom11To12(')
prepare_texture = replace(prepare_texture, 'resource->QueryInterface(IID_PPV_ARGS(&texture))',
                          '(++sameFrameQueries, resource->QueryInterface(IID_PPV_ARGS(&texture)))')
desc = shared[shared.index('#define ASSIGN_DESC'):shared.index('Dx11WithDx12::D3D11_UPSCALER_RESOURCE_CACHE_C&')]
(output.parent / 'Dx11DepthCacheProduction.inl').write_text(
    '\n'.join([desc, copy_texture, prepare_texture]), encoding='utf-8')
print('PASS DX11 rebind wiring and production-body extraction')
