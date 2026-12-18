// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <d3d12.h>
#include <wrl/client.h>
#include <cstring>
#include "F6HdrSettings.h"
#include "F6HdrLut.h"
#include "F6HdrBytecode.h"

namespace f6hdr
{
inline constexpr DXGI_FORMAT Output = DXGI_FORMAT_R10G10B10A2_UNORM;
inline constexpr bool SdrInput(DXGI_FORMAT format)
{
    return format == DXGI_FORMAT_R8G8B8A8_UNORM || format == DXGI_FORMAT_B8G8R8A8_UNORM ||
           format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
}
inline constexpr DXGI_FORMAT RawFormat(DXGI_FORMAT format)
{
    if (format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB) return DXGI_FORMAT_R8G8B8A8_UNORM;
    if (format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB) return DXGI_FORMAT_B8G8R8A8_UNORM;
    return format;
}

class Pass final
{
    template<class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    Ptr<ID3D12Device> device;
    Ptr<ID3D12RootSignature> root;
    Ptr<ID3D12PipelineState> pipeline;
    Ptr<ID3D12DescriptorHeap> views, targets;
    Ptr<ID3D12Resource> lookup, upload;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint {};
    UINT slots = 0, stride = 0, rtvStride = 0, lutSize = 0;
    bool uploaded = false;

    static void Transition(ID3D12GraphicsCommandList* cmd, ID3D12Resource* resource,
                           D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to)
    {
        D3D12_RESOURCE_BARRIER b {};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
        cmd->ResourceBarrier(1, &b);
    }

    bool CreateLut(const Lut& lut)
    {
        D3D12_RESOURCE_DESC d {};
        d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE3D;
        d.Width = d.Height = lut.size;
        d.DepthOrArraySize = static_cast<UINT16>(lut.size);
        d.MipLevels = 1; d.SampleDesc.Count = 1;
        d.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
        D3D12_HEAP_PROPERTIES h {D3D12_HEAP_TYPE_DEFAULT};
        h.CreationNodeMask = h.VisibleNodeMask = 1;
        if (FAILED(device->CreateCommittedResource(&h, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COPY_DEST,
                                                    nullptr, IID_PPV_ARGS(&lookup)))) return false;
        UINT64 bytes {};
        device->GetCopyableFootprints(&d, 0, 1, 0, &footprint, nullptr, nullptr, &bytes);
        h.Type = D3D12_HEAP_TYPE_UPLOAD;
        d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        d.Format = DXGI_FORMAT_UNKNOWN;
        d.Width = bytes;
        d.Height = d.DepthOrArraySize = 1;
        if (FAILED(device->CreateCommittedResource(&h, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_GENERIC_READ,
                                                    nullptr, IID_PPV_ARGS(&upload)))) return false;
        void* ptr = nullptr;
        const D3D12_RANGE noRead {};
        if (FAILED(upload->Map(0, &noRead, &ptr))) return false;
        for (UINT row = 0; row < lut.size * lut.size; ++row)
            std::memcpy(static_cast<BYTE*>(ptr) + footprint.Offset + row * footprint.Footprint.RowPitch,
                        lut.data.data() + row * lut.size, lut.size * sizeof(lut.data.front()));
        upload->Unmap(0, nullptr);
        lutSize = lut.size;
        return true;
    }

public:
    // Allocate before requesting a different swap-chain format. No PSO or
    // descriptor allocation occurs on the render path.
    bool Init(ID3D12Device* dev, UINT count, const Lut* lut = nullptr)
    {
        if (!dev || !count || count > 16 || device) return false;
        device = dev;
        slots = count;
        D3D12_DESCRIPTOR_HEAP_DESC heap {D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 3 * slots,
                                         D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
        stride = dev->GetDescriptorHandleIncrementSize(heap.Type);
        if (FAILED(dev->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&views)))) return false;
        heap = {D3D12_DESCRIPTOR_HEAP_TYPE_RTV, slots, D3D12_DESCRIPTOR_HEAP_FLAG_NONE};
        rtvStride = dev->GetDescriptorHandleIncrementSize(heap.Type);
        if (FAILED(dev->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&targets)))) return false;

        D3D12_DESCRIPTOR_RANGE range {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 3, 0, 0, 0};
        D3D12_ROOT_PARAMETER params[2] {};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[0].DescriptorTable = {1, &range};
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[1].Constants = {0, 0, 19};
        params[0].ShaderVisibility = params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_STATIC_SAMPLER_DESC sampler {};
        sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        sampler.MaxAnisotropy = 1;
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC layout {2, params, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        Ptr<ID3DBlob> blob;
        if (FAILED(D3D12SerializeRootSignature(&layout, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr)) ||
            FAILED(dev->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root))))
            return false;

        D3D12_GRAPHICS_PIPELINE_STATE_DESC p {};
        p.pRootSignature = root.Get();
        p.VS = {ShaderVS, sizeof(ShaderVS)};
        p.PS = {ShaderPS, sizeof(ShaderPS)};
        p.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        p.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        p.RasterizerState.DepthClipEnable = TRUE;
        p.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        p.SampleMask = UINT_MAX;
        p.SampleDesc.Count = p.NumRenderTargets = 1;
        p.RTVFormats[0] = Output;
        p.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        if (FAILED(dev->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&pipeline)))) return false;
        return !lut || !lut->size || CreateLut(*lut);
    }

    // Recording is not submission. A discarded first list must still upload
    // the LUT on the next attempt. Later draws run on the same DIRECT queue.
    void Submitted() noexcept { uploaded = true; }

    // Caller owns the DIRECT list, its real queue and the completion receipt
    // for this allocator slot. Both API boundaries are COMMON/PRESENT.
    bool Draw(ID3D12GraphicsCommandList* cmd, UINT slot, ID3D12Resource* src, ID3D12Resource* dst,
              const Settings& s, bool pq, ID3D12Resource* mask = nullptr)
    {
        if (!cmd || !src || !dst || !pipeline || slot >= slots) return false;
        const auto a = src->GetDesc(), b = dst->GetDesc();
        if (a.Width != b.Width || a.Height != b.Height || b.Format != Output ||
            a.SampleDesc.Count != 1 || b.SampleDesc.Count != 1 ||
            (a.Format != DXGI_FORMAT_R8G8B8A8_UNORM && a.Format != DXGI_FORMAT_B8G8R8A8_UNORM) ||
            (a.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE) ||
            !(b.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET)) return false;
        if (lookup && !uploaded) {
            D3D12_TEXTURE_COPY_LOCATION from {upload.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
            from.PlacedFootprint = footprint;
            D3D12_TEXTURE_COPY_LOCATION to {lookup.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
            cmd->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
            Transition(cmd, lookup.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        }
        auto cpu = views->GetCPUDescriptorHandleForHeapStart();
        auto gpu = views->GetGPUDescriptorHandleForHeapStart();
        auto rtv = targets->GetCPUDescriptorHandleForHeapStart();
        cpu.ptr += slot * 3 * stride;
        gpu.ptr += slot * 3 * stride;
        rtv.ptr += slot * rtvStride;
        D3D12_SHADER_RESOURCE_VIEW_DESC srv {};
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Texture2D.MipLevels = 1;
        srv.Format = a.Format;
        device->CreateShaderResourceView(src, &srv, cpu);
        cpu.ptr += stride;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE3D;
        srv.Texture3D.MipLevels = 1;
        srv.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
        device->CreateShaderResourceView(lookup.Get(), &srv, cpu);
        cpu.ptr += stride;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Format = DXGI_FORMAT_R8_UNORM;
        device->CreateShaderResourceView(mask, &srv, cpu);
        device->CreateRenderTargetView(dst, nullptr, rtv);
        Transition(cmd, src, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        Transition(cmd, dst, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
        if (mask) Transition(cmd, mask, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        ID3D12DescriptorHeap* heaps[] {views.Get()};
        cmd->SetDescriptorHeaps(1, heaps);
        cmd->SetGraphicsRootSignature(root.Get());
        cmd->SetPipelineState(pipeline.Get());
        cmd->SetGraphicsRootDescriptorTable(0, gpu);
        cmd->SetGraphicsRoot32BitConstants(1, 16, &s, 0);
        const UINT flags[] {UINT(pq), lutSize, UINT(mask != nullptr)};
        cmd->SetGraphicsRoot32BitConstants(1, 3, flags, 16);
        D3D12_VIEWPORT vp {0, 0, float(b.Width), float(b.Height), 0, 1};
        D3D12_RECT rect {0, 0, LONG(b.Width), LONG(b.Height)};
        cmd->RSSetViewports(1, &vp);
        cmd->RSSetScissorRects(1, &rect);
        cmd->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        cmd->DrawInstanced(3, 1, 0, 0);
        if (mask) Transition(cmd, mask, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COMMON);
        Transition(cmd, dst, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
        Transition(cmd, src, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COMMON);
        return true;
    }
};
}
