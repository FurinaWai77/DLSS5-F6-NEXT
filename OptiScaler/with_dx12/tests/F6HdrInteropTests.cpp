// SPDX-License-Identifier: GPL-3.0-or-later
// Standalone hidden DXGI presenter. Tests the production pass and interop, not a game or FG SDK.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d11_4.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string_view>
#include <vector>
#include "../F6HdrPass.h"
#include "../F6HdrOutput.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "user32.lib")

namespace
{
using Microsoft::WRL::ComPtr;
constexpr auto R10 = DXGI_FORMAT_R10G10B10A2_UNORM;
constexpr auto Pq = DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
constexpr auto Sdr = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;

void Require(bool ok, const char* why)
{
    if (!ok) throw std::runtime_error(why);
}
void Hr(HRESULT hr, const char* step)
{
    if (FAILED(hr))
    {
        std::fprintf(stderr, "HRESULT=0x%08X ", unsigned(hr));
        throw std::runtime_error(step);
    }
}

struct HiddenWindow
{
    HWND hwnd = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"F6 HDR interop", WS_POPUP,
                                0, 0, 400, 240, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    HiddenWindow() { Require(hwnd && !IsWindowVisible(hwnd), "hidden HWND"); }
    ~HiddenWindow() { DestroyWindow(hwnd); }
};

ComPtr<IDXGIAdapter1> SelectAdapter(IDXGIFactory4* factory, int argc, char** argv)
{
    ComPtr<IDXGIAdapter1> adapter;
    const bool warp = argc == 2 && std::string_view(argv[1]) == "--warp";
    if (warp)
        Hr(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)), "EnumWarpAdapter");
    else
    {
        UINT index = 0;
        if (argc != 1)
        {
            constexpr auto usage = "usage: F6HdrInteropTests [--adapter DXGI_INDEX | --warp]";
            Require(argc == 3 && std::string_view(argv[1]) == "--adapter", usage);
            const std::string_view arg(argv[2]);
            const auto parsed = std::from_chars(arg.data(), arg.data() + arg.size(), index);
            Require(parsed.ec == std::errc{} && parsed.ptr == arg.data() + arg.size(), usage);
        }
        Hr(factory->EnumAdapters1(index, &adapter), "EnumAdapters1");
    }
    DXGI_ADAPTER_DESC1 desc {};
    Hr(adapter->GetDesc1(&desc), "GetDesc1");
    Require(warp || !(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE), "software adapter requires --warp");
    std::printf("Adapter %ls vendor=%04X device=%04X\n", desc.Description, desc.VendorId, desc.DeviceId);
    return adapter;
}

struct Bridge
{
    ComPtr<ID3D11Device5> d11;
    ComPtr<ID3D11DeviceContext4> context;
    ComPtr<ID3D12Device> d12;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D11Fence> writer;
    ComPtr<ID3D12Fence> ready, completed;
    ComPtr<IDXGISwapChain3> chain;
    f6hdr::Pass pass;
    UINT64 serial = 0;
    UINT pqPresents = 0, sdrPresents = 0;

    Bridge(IDXGIFactory4* factory, IDXGIAdapter1* adapter, HWND hwnd, UINT width, UINT height)
    {
        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> immediate;
        Hr(D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0,
                             D3D11_SDK_VERSION, &device, nullptr, &immediate), "D3D11CreateDevice");
        Hr(device.As(&d11), "ID3D11Device5");
        Hr(immediate.As(&context), "ID3D11DeviceContext4");
        Hr(D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&d12)), "D3D12CreateDevice");
        D3D12_COMMAND_QUEUE_DESC q {};
        Hr(d12->CreateCommandQueue(&q, IID_PPV_ARGS(&queue)), "CreateCommandQueue");
        Hr(d11->CreateFence(0, D3D11_FENCE_FLAG_SHARED, IID_PPV_ARGS(&writer)), "shared D3D11 fence");
        HANDLE handle = nullptr;
        Hr(writer->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &handle), "share fence");
        const auto result = d12->OpenSharedHandle(handle, IID_PPV_ARGS(&ready));
        CloseHandle(handle);
        Hr(result, "open D3D11 fence");
        Hr(d12->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&completed)), "completion fence");
        DXGI_SWAP_CHAIN_DESC1 desc {};
        desc.Width = width;
        desc.Height = height;
        desc.Format = R10;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        ComPtr<IDXGISwapChain1> created;
        Hr(factory->CreateSwapChainForHwnd(queue.Get(), hwnd, &desc, nullptr, nullptr, &created), "R10 flip chain");
        Hr(created.As(&chain), "IDXGISwapChain3");
        Require(pass.Init(d12.Get(), desc.BufferCount), "HDR pass init");
    }

    void Drain()
    {
        Hr(queue->Signal(completed.Get(), serial), "completion signal");
        HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        Require(event != nullptr, "completion event");
        const auto hr = completed->SetEventOnCompletion(serial, event);
        const auto status = SUCCEEDED(hr) ? WaitForSingleObject(event, 15000) : WAIT_FAILED;
        CloseHandle(event);
        Hr(hr, "completion event registration");
        Hr(d12->GetDeviceRemovedReason(), "D3D12 device status");
        Hr(d11->GetDeviceRemovedReason(), "D3D11 device status");
        Require(status == WAIT_OBJECT_0 && completed->GetCompletedValue() == serial, "GPU readback timeout");
    }

    void Run(UINT width, UINT height)
    {
        DXGI_SWAP_CHAIN_DESC1 desc {};
        Hr(chain->GetDesc1(&desc), "presenter description");
        Require(desc.Width == width && desc.Height == height && desc.Format == R10 &&
                desc.BufferCount == 2 && desc.SwapEffect == DXGI_SWAP_EFFECT_FLIP_DISCARD, "presenter format or extent");
        D3D11_TEXTURE2D_DESC src {};
        src.Width = width;
        src.Height = height;
        src.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        src.MipLevels = src.ArraySize = 1;
        src.SampleDesc.Count = 1;
        src.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        src.MiscFlags = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE;
        ComPtr<ID3D11Texture2D> texture;
        Hr(d11->CreateTexture2D(&src, nullptr, &texture), "shared R8 texture");
        ComPtr<IDXGIResource1> resource;
        Hr(texture.As(&resource), "IDXGIResource1");
        HANDLE handle = nullptr;
        Hr(resource->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ, nullptr, &handle), "share R8 texture");
        ComPtr<ID3D12Resource> opened;
        const auto open = d12->OpenSharedHandle(handle, IID_PPV_ARGS(&opened));
        CloseHandle(handle);
        Hr(open, "open D3D11 texture");
        Require(opened->GetDesc().Format == src.Format, "opened format");

        const bool desktop = f6hdr::HdrDesktop(chain.Get());
        UINT flags = 0;
        const auto probe = chain->CheckColorSpaceSupport(Pq, &flags);
        std::printf("%ux%u desktopHDR=%u PQ check=0x%08X flags=0x%X\n",
                    width, height, unsigned(desktop), unsigned(probe), flags);
        auto select = [&](bool request, bool previous) {
            const bool pq = f6hdr::SelectOutput(chain.Get(), request, previous);
            Require(SwapchainColorSpace::Read(chain.Get()) == (pq ? Pq : Sdr), "presenter color-space readback");
            Require(!pq || (request && SUCCEEDED(probe) && (flags & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT)),
                    "PQ without permission or support");
            return pq;
        };
        Require(!f6hdr::BridgeTransfer(chain.Get()), "unrelated chain has bridge marker");
        const bool automatic = select(desktop, false);
        Require(f6hdr::PublishTransfer(chain.Get(), automatic) &&
                f6hdr::BridgeTransfer(chain.Get()) == automatic, "automatic bridge marker");
        Frame(texture.Get(), opened.Get(), width, height, automatic, true, "desktop");

        // Preserve the original gamma-coded bytes when copying an sRGB game surface.
        src.MiscFlags = 0;
        src.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        ComPtr<ID3D11Texture2D> game;
        Hr(d11->CreateTexture2D(&src, nullptr, &game), "sRGB source");
        // A hidden PQ probe can succeed even on an SDR desktop. If DXGI refuses PQ,
        // read back its codes without presenting and explicitly return to SDR.
        const bool forced = select(true, automatic);
        Require(f6hdr::PublishTransfer(chain.Get(), forced) &&
                f6hdr::BridgeTransfer(chain.Get()) == forced, "requested bridge marker");
        Hr(chain->SetPrivateData(f6hdr::BridgeKey, 0, nullptr), "remove bridge marker");
        Frame(texture.Get(), opened.Get(), width, height, true, forced, "sRGB copy, hidden PQ probe", game.Get());
        const bool fallback = select(false, forced);
        Frame(texture.Get(), opened.Get(), width, height, fallback, true, "sRGB copy, SDR fallback", game.Get());
    }

    void Frame(ID3D11Texture2D* texture, ID3D12Resource* opened, UINT width, UINT height, bool pq, bool present,
               const char* mode, ID3D11Texture2D* game = nullptr)
    {
        // Rewriting the pattern exposes stale reads of either the shared texture or a resized buffer.
        ++serial;
        constexpr UINT grays[] = {0, 128, 255};
        constexpr int pqCodes[] = {0, 530, 769};
        constexpr int sdrCodes[] = {0, 514, 1023};
        auto pattern = [this](UINT x, UINT y) { return (x / 13 + y / 7 + serial) % 3; };
        std::vector<UINT> data(size_t(width) * height);
        for (UINT y = 0; y < height; ++y)
            for (UINT x = 0; x < width; ++x)
                data[size_t(y) * width + x] = 0xff000000u | (grays[pattern(x, y)] * 0x010101u);
        context->UpdateSubresource(game ? game : texture, 0, nullptr, data.data(), width * 4, 0);
        if (game) context->CopyResource(texture, game);
        Hr(context->Signal(writer.Get(), serial), "D3D11 producer signal");
        context->Flush();
        Hr(queue->Wait(ready.Get(), serial), "D3D12 producer wait");

        const UINT index = chain->GetCurrentBackBufferIndex();
        ComPtr<ID3D12Resource> back, readback;
        Hr(chain->GetBuffer(index, IID_PPV_ARGS(&back)), "presenter GetBuffer");
        const auto dst = back->GetDesc();
        Require(dst.Format == R10 && dst.Width == width && dst.Height == height, "actual back buffer");
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT placement {};
        UINT64 bytes = 0;
        d12->GetCopyableFootprints(&dst, 0, 1, 0, &placement, nullptr, nullptr, &bytes);
        D3D12_HEAP_PROPERTIES heap {};
        heap.Type = D3D12_HEAP_TYPE_READBACK;
        heap.CreationNodeMask = heap.VisibleNodeMask = 1;
        D3D12_RESOURCE_DESC buffer {};
        buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buffer.Width = bytes;
        buffer.Height = buffer.SampleDesc.Count = 1;
        buffer.MipLevels = buffer.DepthOrArraySize = 1;
        buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        Hr(d12->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_COPY_DEST,
                                        nullptr, IID_PPV_ARGS(&readback)), "readback buffer");
        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<ID3D12GraphicsCommandList> list;
        Hr(d12->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)), "allocator");
        Hr(d12->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(),
                                  nullptr, IID_PPV_ARGS(&list)), "command list");
        f6hdr::Settings settings {};
        settings.peakNits = 1000.f;
        settings.gameNits = 500.f;
        settings.exposure = settings.highlights = settings.saturation = 1.f;
        Require(pass.Draw(list.Get(), index, opened, back.Get(), settings, pq), "HDR pass Draw");
        D3D12_RESOURCE_BARRIER barrier {};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition = {back.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                              D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE};
        list->ResourceBarrier(1, &barrier);
        D3D12_TEXTURE_COPY_LOCATION from {back.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        D3D12_TEXTURE_COPY_LOCATION to {readback.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        to.PlacedFootprint = placement;
        list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
        barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
        list->ResourceBarrier(1, &barrier);
        Hr(list->Close(), "command list close");
        ID3D12CommandList* lists[] = {list.Get()};
        queue->ExecuteCommandLists(1, lists);
        const auto result = present ? chain->Present(0, 0) : S_FALSE;
        Drain();
        if (present)
        {
            Hr(result, "Present");
            if (result == S_OK) ++(pq ? pqPresents : sdrPresents);
        }

        void* address = nullptr;
        Hr(readback->Map(0, nullptr, &address), "map readback");
        bool matched = true;
        for (UINT y = 0; y < height; ++y)
        {
            const auto row = reinterpret_cast<const UINT*>(static_cast<BYTE*>(address) + y * placement.Footprint.RowPitch);
            for (UINT x = 0; x < width; ++x)
            {
                const int expected = (pq ? pqCodes : sdrCodes)[pattern(x, y)];
                for (UINT shift = 0; shift < 30; shift += 10)
                    if (matched && std::abs(int((row[x] >> shift) & 1023) - expected) > (pq ? 2 : 1))
                    {
                        std::fprintf(stderr, "first mismatch (%u,%u) packed=%08X expected=%d\n", x, y, row[x], expected);
                        matched = false;
                    }
            }
        }
        D3D12_RANGE empty {};
        readback->Unmap(0, &empty);
        Require(matched, "wrong R10 readback");
        std::printf("  %s: %s buffer=%u pixels=%u Present=%s hr=0x%08X\n", mode, pq ? "PQ" : "SDR", index,
                    width * height, present ? "called" : "skipped", unsigned(result));
    }
};
}

int main(int argc, char** argv)
try
{
    ComPtr<IDXGIFactory4> factory;
    Hr(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "DXGI factory");
    auto adapter = SelectAdapter(factory.Get(), argc, argv);
    HiddenWindow window;
    Bridge bridge(factory.Get(), adapter.Get(), window.hwnd, 257, 139);
    bridge.Run(257, 139);
    HiddenWindow shadow;
    Require(SetWindowPos(shadow.hwnd, nullptr, 0, 0, 1, 1, SWP_NOACTIVATE | SWP_NOZORDER) &&
            SetWindowPos(window.hwnd, nullptr, 0, 0, 385, 203, SWP_NOACTIVATE | SWP_NOZORDER), "client resize");
    UINT width = 0, height = 0;
    Require(f6hdr::ResolveExtent(window.hwnd, width, height) && width == 385 && height == 203, "window extent");
    DXGI_SWAP_CHAIN_DESC1 d {};
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.BufferCount = 2;
    d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    ComPtr<IDXGISwapChain1> hidden;
    Hr(factory->CreateSwapChainForHwnd(bridge.d11.Get(), shadow.hwnd, &d, nullptr, nullptr, &hidden),
       "create 1x1 shadow");
    Hr(hidden->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0), "resize shadow");
    Hr(hidden->GetDesc1(&d), "shadow description");
    Require(d.Width == width && d.Height == height, "resolved shadow dimensions");
    Hr(bridge.chain->ResizeBuffers(0, width, height, R10, 0), "ResizeBuffers");
    bridge.Run(385, 203);
    std::printf("PASS shared R8 -> R10 readback before and after resize. Hidden Present S_OK counts: PQ=%u SDR=%u\n",
                bridge.pqPresents, bridge.sdrPresents);
    return 0;
}
catch (const std::exception& error)
{
    std::fprintf(stderr, "FAIL %s\n", error.what());
    return 1;
}
