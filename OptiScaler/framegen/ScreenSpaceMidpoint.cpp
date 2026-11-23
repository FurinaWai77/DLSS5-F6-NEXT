// SPDX-License-Identifier: GPL-3.0-or-later
#include "ScreenSpaceMidpoint.h"
#include <d3dcompiler.h>
#include <utility>

namespace framegen
{
namespace
{
using Microsoft::WRL::ComPtr;

constexpr char Shader[] = R"(
Texture2D<float4> nowColor : register(t0);
Texture2D<float4> oldColor : register(t1);
Texture2D<float4> motion : register(t2);
Texture2D<uint> cut : register(t3);
RWTexture2D<float4> outputColor : register(u0);
SamplerState linearClamp : register(s0);

[numthreads(8, 8, 1)] void main(uint3 id : SV_DispatchThreadID)
{
    uint width, height;
    outputColor.GetDimensions(width, height);
    if (id.x >= width || id.y >= height) return;
    float4 now = nowColor.Load(int3(id.xy, 0));
    if (cut.Load(int3(0, 0, 0)) != 0 || all(now == oldColor.Load(int3(id.xy, 0)))) {
        outputColor[id.xy] = now;
        return;
    }

    // Invert the half-step from current pixels to the midpoint. Sampling
    // the offset only at the destination drags foreground motion across edges.
    float2 size = float2(width, height);
    float2 at = (id.xy + 0.5) / size;
    float2 fromNow = at;
    [unroll] for (int i = 0; i < 3; ++i)
        fromNow = at - 0.5 * motion.SampleLevel(linearClamp, fromNow, 0).xy / size;
    float3 flow = motion.SampleLevel(linearClamp, fromNow, 0).xyz;
    float2 fromOld = fromNow + flow.xy / size;
    float2 halfPixel = 0.5 / size;
    if (!all(isfinite(flow)) || any(fromNow < halfPixel) || any(fromNow > 1.0 - halfPixel) ||
        any(fromOld < halfPixel) || any(fromOld > 1.0 - halfPixel) || flow.z <= 0.25 ||
        length((fromOld + fromNow - 2.0 * at) * size) > 1.5) {
        outputColor[id.xy] = now;
        return;
    }

    float4 a = nowColor.SampleLevel(linearClamp, fromNow, 0);
    float4 b = oldColor.SampleLevel(linearClamp, fromOld, 0);
    float3 delta = abs(a.rgb - b.rgb);
    float3 scale = max(1.0, max(abs(a.rgb), abs(b.rgb)));
    float reliability = 1.0 - smoothstep(0.05, 0.18, max(delta.r / scale.r,
        max(delta.g / scale.g, delta.b / scale.b)));
    // Avoid double edges in disocclusions and keep unchanged glyphs exact.
    outputColor[id.xy] = lerp(now, (a + b) * 0.5, reliability * smoothstep(0.25, 0.8, flow.z));
})";

bool Picture(const D3D12_RESOURCE_DESC& d)
{
    return d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && d.Width && d.Height &&
        d.MipLevels == 1 && d.DepthOrArraySize == 1 && d.SampleDesc.Count == 1;
}
}

bool ScreenSpaceMidpoint::Init(ID3D12Device* device)
{
    if (device_) return device_.Get() == device;
    if (!device) return false;

    const D3D12_DESCRIPTOR_RANGE ranges[] = {
        {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 4, 0, 0, 0},
        {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, 4},
    };
    D3D12_ROOT_PARAMETER parameter{};
    parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameter.DescriptorTable = {2, ranges};
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    sampler.MaxAnisotropy = 1;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    D3D12_ROOT_SIGNATURE_DESC signature{1, &parameter, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob> serialized, shader;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipeline;
    ComPtr<ID3D12DescriptorHeap> heap;
    if (FAILED(D3D12SerializeRootSignature(&signature, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, nullptr)) ||
        FAILED(device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(),
            IID_PPV_ARGS(&root))) ||
        FAILED(D3DCompile(Shader, sizeof(Shader) - 1, "F6 screen-space midpoint", nullptr, nullptr, "main", "cs_5_0",
            D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &shader, nullptr))) return false;
    D3D12_COMPUTE_PIPELINE_STATE_DESC pso{};
    pso.pRootSignature = root.Get();
    pso.CS = {shader->GetBufferPointer(), shader->GetBufferSize()};
    D3D12_DESCRIPTOR_HEAP_DESC descriptors{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 5,
        D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
    if (FAILED(device->CreateComputePipelineState(&pso, IID_PPV_ARGS(&pipeline))) ||
        FAILED(device->CreateDescriptorHeap(&descriptors, IID_PPV_ARGS(&heap)))) return false;
    root_ = std::move(root);
    pipeline_ = std::move(pipeline);
    heap_ = std::move(heap);
    device_ = device;
    return true;
}

bool ScreenSpaceMidpoint::Record(ID3D12GraphicsCommandList* list, ID3D12Resource* current,
                                ID3D12Resource* previous, ID3D12Resource* flow, ID3D12Resource* cut,
                                ID3D12Resource* output) const
{
    if (!list || !pipeline_ || !current || !previous || !flow || !cut || !output ||
        output == current || output == previous || output == flow || output == cut) return false;
    const auto a = current->GetDesc(), b = previous->GetDesc(), m = flow->GetDesc(),
        c = cut->GetDesc(), o = output->GetDesc();
    if (!Picture(a) || !Picture(b) || !Picture(m) || !Picture(c) || !Picture(o) ||
        a.Format != b.Format || a.Width != b.Width || a.Height != b.Height ||
        a.Width != o.Width || a.Height != o.Height || !(o.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) ||
        m.Format != DXGI_FORMAT_R16G16B16A16_FLOAT || c.Format != DXGI_FORMAT_R32_UINT ||
        m.Width != (a.Width + 1) / 2 || m.Height != (a.Height + 1) / 2 || c.Width != 2 || c.Height != 1) return false;

    D3D12_FEATURE_DATA_FORMAT_SUPPORT support{o.Format};
    if (FAILED(device_->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support))) ||
        !(support.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE)) return false;

    auto handle = heap_->GetCPUDescriptorHandleForHeapStart();
    const auto stride = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    for (auto* source : {current, previous, flow, cut}) {
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = source->GetDesc().Format;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MipLevels = 1;
        device_->CreateShaderResourceView(source, &srv, handle);
        handle.ptr += stride;
    }
    D3D12_UNORDERED_ACCESS_VIEW_DESC uav{};
    uav.Format = o.Format;
    uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
    device_->CreateUnorderedAccessView(output, nullptr, &uav, handle);
    ID3D12DescriptorHeap* heaps[] = {heap_.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(root_.Get());
    list->SetComputeRootDescriptorTable(0, heap_->GetGPUDescriptorHandleForHeapStart());
    list->SetPipelineState(pipeline_.Get());
    list->Dispatch(static_cast<UINT>((o.Width + 7) / 8), (o.Height + 7) / 8, 1);
    return true;
}
}
