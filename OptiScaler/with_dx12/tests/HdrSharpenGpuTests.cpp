// SPDX-License-Identifier: GPL-3.0-or-later
// Exercise the shipped depth-adaptive RCAS shader on a typeless 10-bit target.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <include/d3dx/d3dx12.h>
#include <shaders/ColorViewFormat.h>
#include <shaders/rcas/precompile/da_rcas_sharpen_Shader.h>
#include <bit>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <source_location>
#include <stdexcept>
#include <string_view>

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")

namespace
{
using Microsoft::WRL::ComPtr;
constexpr auto Color = DXGI_FORMAT_R10G10B10A2_TYPELESS;
static_assert(f6::ColorViewFormat(Color) == DXGI_FORMAT_R10G10B10A2_UNORM);
static_assert(f6::ColorViewFormat(DXGI_FORMAT_R8G8B8A8_TYPELESS) == DXGI_FORMAT_R8G8B8A8_UNORM);
static_assert(f6::ColorViewFormat(DXGI_FORMAT_R10G10B10A2_UINT) == DXGI_FORMAT_R10G10B10A2_UINT);

void Hr(HRESULT hr, std::source_location site = std::source_location::current())
{
    if (FAILED(hr)) {
        std::fprintf(stderr, "D3D failure at line %u, hr=0x%08X\n", site.line(), unsigned(hr));
        throw std::runtime_error(site.function_name());
    }
}

ComPtr<ID3D12Device> Device(int argc, char** argv)
{
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter1> adapter;
    Hr(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    const bool warp = argc == 1 || (argc == 2 && std::string_view(argv[1]) == "--warp");
    if (warp) {
        Hr(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)));
    } else {
        constexpr auto usage = "HdrSharpenGpuTests [--warp | --adapter N] [--legacy-uint]";
        if (argc != 3 || std::string_view(argv[1]) != "--adapter") throw std::runtime_error(usage);
        UINT index = 0;
        const std::string_view arg(argv[2]);
        const auto parsed = std::from_chars(arg.data(), arg.data() + arg.size(), index);
        if (parsed.ec != std::errc{} || parsed.ptr != arg.data() + arg.size()) throw std::runtime_error(usage);
        Hr(factory->EnumAdapters1(index, &adapter));
    }
    DXGI_ADAPTER_DESC1 desc {};
    Hr(adapter->GetDesc1(&desc));
    if (!warp && (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) throw std::runtime_error("Use --warp for software");
    std::printf("DA RCAS adapter=%ls vendor=%04X device=%04X\n", desc.Description, desc.VendorId, desc.DeviceId);
    ComPtr<ID3D12Device> device;
    Hr(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)));
    return device;
}

// All three input formats use 4 bytes per pixel. A row fits one D3D12 pitch.
constexpr UINT W = 64, H = 16, Pixels = W * H, Bytes = Pixels * 4;
static_assert(W * 4 == D3D12_TEXTURE_DATA_PITCH_ALIGNMENT && Bytes % D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT == 0);
constexpr UINT Swatches[] = { 0xC0000000u | (769u << 20) | (391u << 10) | 113u,
                              0xC0000000u | (157u << 20) | (521u << 10) | 907u };

// b0 matches da_rcas_sharpen.hlsl. FillMotionConstants doubles the UI setting.
struct Params
{
    float sharpness = 0.35f * 2;
    int linear = 0, reversed = 1;
    float depthScale = 35, bias = .001f, depthA = 100, depthB = 1000, depthC = 999.9f;
    int dynamic = 1, displaySizeMV = 1, debug = 0;
    float motionSharpness = .2f, motionScale = 1, mvX = 1, mvY = 1, threshold = 1, limit = 10;
    float depthTextureScale = 1;
    int clamp = 1, width = W, height = H, motionWidth = W, motionHeight = H, depthWidth = W, depthHeight = H;
    UINT padding[3] {}; // Complete the last 16-byte b0 register.
};
static_assert(sizeof(Params) == 28 * sizeof(UINT));

void Run(ID3D12Device* device, bool legacy)
{
    CD3DX12_DESCRIPTOR_RANGE ranges[] = {{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 3, 0},
                                         {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0}};
    CD3DX12_ROOT_PARAMETER roots[2];
    roots[0].InitAsDescriptorTable(2, ranges);
    roots[1].InitAsConstants(sizeof(Params) / sizeof(UINT), 0);
    CD3DX12_ROOT_SIGNATURE_DESC signature(2, roots);
    ComPtr<ID3DBlob> blob;
    Hr(D3D12SerializeRootSignature(&signature, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr));
    ComPtr<ID3D12RootSignature> root;
    Hr(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root)));
    D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline {};
    pipeline.pRootSignature = root.Get();
    pipeline.CS = {da_rcas_sharpen_cso, sizeof(da_rcas_sharpen_cso)};
    ComPtr<ID3D12PipelineState> pso;
    Hr(device->CreateComputePipelineState(&pipeline, IID_PPV_ARGS(&pso)));
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    Hr(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)));
    Hr(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), pso.Get(), IID_PPV_ARGS(&list)));

    const auto create = [&](D3D12_HEAP_TYPE type, D3D12_RESOURCE_DESC desc, D3D12_RESOURCE_STATES state) {
        CD3DX12_HEAP_PROPERTIES props(type);
        ComPtr<ID3D12Resource> resource;
        Hr(device->CreateCommittedResource(&props, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource)));
        return resource;
    };
    const auto upload = create(D3D12_HEAP_TYPE_UPLOAD, CD3DX12_RESOURCE_DESC::Buffer(3 * Bytes), D3D12_RESOURCE_STATE_GENERIC_READ);
    const auto readback = create(D3D12_HEAP_TYPE_READBACK, CD3DX12_RESOURCE_DESC::Buffer(Bytes), D3D12_RESOURCE_STATE_COPY_DEST);
    void* mapped = nullptr;
    Hr(upload->Map(0, nullptr, &mapped));
    auto* data = static_cast<UINT*>(mapped);
    for (UINT i = 0; i < Pixels; ++i) {
        data[i] = Swatches[(i % W) / (W / 2)];
        data[Pixels + i] = 0x00004400u; // half2(4, 0), above the motion threshold
        data[2 * Pixels + i] = std::bit_cast<UINT>(.5f);
    }
    upload->Unmap(0, nullptr);

    ComPtr<ID3D12DescriptorHeap> heap;
    const D3D12_DESCRIPTOR_HEAP_DESC hd {D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 4, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
    Hr(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&heap)));
    CD3DX12_CPU_DESCRIPTOR_HANDLE slot(heap->GetCPUDescriptorHandleForHeapStart());
    const auto view = legacy ? DXGI_FORMAT_R10G10B10A2_UINT : f6::ColorViewFormat(Color);
    const DXGI_FORMAT formats[] = {Color, DXGI_FORMAT_R16G16_FLOAT, DXGI_FORMAT_R32_FLOAT};
    ComPtr<ID3D12Resource> inputs[3];
    for (UINT i = 0; i < 3; ++i) {
        const auto desc = CD3DX12_RESOURCE_DESC::Tex2D(formats[i], W, H, 1, 1);
        inputs[i] = create(D3D12_HEAP_TYPE_DEFAULT, desc, D3D12_RESOURCE_STATE_COPY_DEST);
        const D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp {i * Bytes, {formats[i], W, H, 1, W * 4}};
        const CD3DX12_TEXTURE_COPY_LOCATION src(upload.Get(), fp), dst(inputs[i].Get(), 0u);
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        const auto barrier = CD3DX12_RESOURCE_BARRIER::Transition(inputs[i].Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                                                                 D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        list->ResourceBarrier(1, &barrier);
        D3D12_SHADER_RESOURCE_VIEW_DESC srv {};
        srv.Format = i == 0 ? view : formats[i];
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MipLevels = 1;
        device->CreateShaderResourceView(inputs[i].Get(), &srv, slot);
        slot.Offset(1, device->GetDescriptorHandleIncrementSize(hd.Type));
    }
    const auto output = create(D3D12_HEAP_TYPE_DEFAULT, CD3DX12_RESOURCE_DESC::Tex2D(Color, W, H, 1, 1, 1, 0,
                               D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS), D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    D3D12_UNORDERED_ACCESS_VIEW_DESC uav {};
    uav.Format = view;
    uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
    device->CreateUnorderedAccessView(output.Get(), nullptr, &uav, slot);
    const Params params;
    list->SetDescriptorHeaps(1, heap.GetAddressOf());
    list->SetComputeRootSignature(root.Get());
    list->SetComputeRootDescriptorTable(0, heap->GetGPUDescriptorHandleForHeapStart());
    list->SetComputeRoot32BitConstants(1, sizeof(params) / sizeof(UINT), &params, 0);
    list->Dispatch(W / 16, H / 16, 1);
    const auto barrier = CD3DX12_RESOURCE_BARRIER::Transition(output.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                                                             D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->ResourceBarrier(1, &barrier);
    const D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp {0, {Color, W, H, 1, W * 4}};
    const CD3DX12_TEXTURE_COPY_LOCATION src(output.Get(), 0u), dst(readback.Get(), fp);
    list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    Hr(list->Close());

    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Fence> fence;
    const D3D12_COMMAND_QUEUE_DESC qd {};
    Hr(device->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue)));
    Hr(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
    ID3D12CommandList* commands[] = {list.Get()};
    queue->ExecuteCommandLists(1, commands);
    Hr(queue->Signal(fence.Get(), 1));
    Hr(fence->SetEventOnCompletion(1, nullptr)); // A null event blocks until completion.
    Hr(device->GetDeviceRemovedReason());
    Hr(readback->Map(0, nullptr, &mapped));
    const auto* pixels = static_cast<const UINT*>(mapped);
    UINT errors = 0;
    for (UINT i = 0; i < Pixels; ++i) {
        const UINT x = i % W;
        if (x == W / 2 - 1 || x == W / 2) continue; // Sharpening changes the shared edge.
        const auto expected = Swatches[x / (W / 2)];
        for (UINT shift : {0u, 10u, 20u})
            if (std::abs(int((pixels[i] >> shift) & 1023) - int((expected >> shift) & 1023)) > 1) ++errors;
    }
    std::printf("DA RCAS %s packed RGB10A2=%08X,%08X mismatched channels=%u\n",
                legacy ? "legacy UINT (observation only)" : "UNORM", pixels[W / 4], pixels[3 * W / 4], errors);
    readback->Unmap(0, nullptr);
    if (!legacy && errors) throw std::runtime_error("DA RCAS changed flat 10-bit colors");
}
}

int main(int argc, char** argv)
try {
    const bool legacy = argc > 1 && std::string_view(argv[argc - 1]) == "--legacy-uint";
    Run(Device(argc - int(legacy), argv).Get(), legacy);
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "HdrSharpenGpuTests failed: %s\n", e.what());
    return 1;
}
