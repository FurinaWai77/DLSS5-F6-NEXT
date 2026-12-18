// SPDX-License-Identifier: GPL-3.0-or-later
// Hidden Intel XeSS 3 SDK probe. Real XeLL markers, synthetic static scene and guides.
// Link against external/xess/lib. Run beside the official Intel-signed XeLL and XeSS-FG DLLs.
#define NOMINMAX
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <xell/xell_d3d12.h>
#include <xess_fg/xefg_swapchain_d3d12.h>
#include <cstdio>
#include <stdexcept>
#include "../F6HdrPass.h"
#include "../F6HdrOutput.h"
#pragma comment(lib, "libxell.lib")
#pragma comment(lib, "libxess_fg.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3d12.lib")

namespace
{
using Microsoft::WRL::ComPtr;
void Check(bool ok, const char* name)
{
    if (!ok) throw std::runtime_error(name);
}
void Result(long status, const char* name)
{
    if (status != 0) std::printf("%s result=%ld (0x%08lX)\n", name, status, unsigned long(status));
    Check(status >= 0, name);
}
#define TRY_API(op) Result((op), #op)

struct Probe
{
    HWND window = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"F6 HDR XeFG test", WS_POPUP,
                                  0, 0, 1280, 720, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Fence> done;
    ComPtr<IDXGISwapChain3> chain;
    xell_context_handle_t ll {};
    xefg_swapchain_handle_t fg {};
    UINT limit = 0, serial = 0;
    f6hdr::Pass pass;
    static constexpr UINT flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;

    void Init()
    {
        Check(window && !IsWindowVisible(window), "hidden window");
        ComPtr<IDXGIFactory4> factory;
        TRY_API(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
        ComPtr<IDXGIAdapter1> gpu;
        for (UINT i = 0; ; ++i)
        {
            TRY_API(factory->EnumAdapters1(i, gpu.ReleaseAndGetAddressOf()));
            DXGI_ADAPTER_DESC1 info {};
            TRY_API(gpu->GetDesc1(&info));
            if (info.VendorId == 0x10de)
            {
                std::printf("GPU=%ls\n", info.Description);
                break;
            }
        }
        TRY_API(D3D12CreateDevice(gpu.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device)));
        D3D12_COMMAND_QUEUE_DESC q {};
        TRY_API(device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue)));
        TRY_API(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&done)));
        TRY_API(xellD3D12CreateContext(device.Get(), &ll));
        xell_sleep_params_t sleep {};
        sleep.bLowLatencyMode = 1;
        TRY_API(xellSetSleepMode(ll, &sleep));
        TRY_API(xefgSwapChainD3D12CreateContext(device.Get(), &fg));
        TRY_API(xefgSwapChainSetLoggingCallback(fg, XEFG_SWAPCHAIN_LOGGING_LEVEL_WARNING,
            [](const char* msg, xefg_swapchain_logging_level_t, void*) { std::printf("SDK %s\n", msg); }, nullptr));
        TRY_API(xefgSwapChainSetLatencyReduction(fg, ll));
        xefg_swapchain_properties_t properties {};
        TRY_API(xefgSwapChainGetProperties(fg, &properties));
        limit = properties.maxSupportedInterpolations;
        std::printf("maxSupportedInterpolations=%u\n", limit);
        Check(limit > 0, "no FG support");
        DXGI_SWAP_CHAIN_DESC1 desc {};
        desc.Width = 960;
        desc.Height = 540;
        desc.Format = f6hdr::Output;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 3;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        desc.Flags = flags;
        DXGI_SWAP_CHAIN_FULLSCREEN_DESC fs {};
        fs.Windowed = TRUE;
        xefg_swapchain_d3d12_init_params_t init {};
        init.maxInterpolatedFrames = limit;
        init.uiMode = XEFG_SWAPCHAIN_UI_MODE_AUTO;
        init.initFlags = XEFG_SWAPCHAIN_INIT_FLAG_HIGH_RES_MV;
        TRY_API(xefgSwapChainD3D12InitFromSwapChainDesc(fg, window, &desc, &fs, queue.Get(), factory.Get(), &init));
        TRY_API(xefgSwapChainD3D12GetSwapChainPtr(fg, IID_PPV_ARGS(&chain)));
        Check(pass.Init(device.Get(), 3), "pass init");
    }
    ~Probe()
    {
        chain.Reset();
        if (fg) xefgSwapChainDestroy(fg);
        if (ll) xellDestroyContext(ll);
        if (window) DestroyWindow(window);
    }

    void Run(UINT w, UINT h, UINT count)
    {
        std::printf("%ux%u desktopHDR=%d ", w, h, int(f6hdr::HdrDesktop(chain.Get())));
        const bool pq = f6hdr::SelectOutput(chain.Get(), true, false);
        std::printf("hiddenPQ=%d metadataPQ=%d target=%ux\n", int(pq),
                    int(SwapchainColorSpace::Read(chain.Get()) == f6hdr::Pq), count + 1);
        Check(pq && SwapchainColorSpace::Read(chain.Get()) == f6hdr::Pq, "XeFG PQ declaration");
        Check(f6hdr::PublishTransfer(chain.Get(), pq) &&
              f6hdr::BridgeTransfer(chain.Get()) == pq, "XeFG composition marker");
        TRY_API(xefgSwapChainSetNumInterpolatedFrames(fg, count));
        TRY_API(xefgSwapChainSetEnabled(fg, 1));
        ComPtr<ID3D12DescriptorHeap> heap;
        D3D12_DESCRIPTOR_HEAP_DESC hd {D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 3};
        TRY_API(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&heap)));
        ComPtr<ID3D12Resource> inputs[3];
        UINT seen = 0;
        for (UINT frame = 0; frame < 10; ++frame)
        {
            ++serial;
            TRY_API(xellSleep(ll, serial));
            auto marker = [&](xell_latency_marker_type_t m) { TRY_API(xellAddMarkerData(ll, serial, m)); };
            marker(XELL_SIMULATION_START);
            xefg_swapchain_frame_constant_data_t c {};
            c.viewMatrix[0] = c.viewMatrix[5] = c.viewMatrix[10] = c.viewMatrix[15] = 1;
            c.projectionMatrix[0] = float(h) / float(w);
            c.projectionMatrix[5] = c.projectionMatrix[11] = 1;
            c.projectionMatrix[10] = 1.0001f;
            c.projectionMatrix[14] = -0.10001f;
            c.motionVectorScaleX = c.motionVectorScaleY = 1;
            c.frameRenderTime = 16.67f;
            c.resetHistory = frame == 0;
            marker(XELL_SIMULATION_END);
            marker(XELL_RENDERSUBMIT_START);
            ComPtr<ID3D12CommandAllocator> alloc;
            ComPtr<ID3D12GraphicsCommandList> list;
            TRY_API(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc)));
            TRY_API(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc.Get(), nullptr, IID_PPV_ARGS(&list)));
            // Static neutral gray with constant depth and zero motion. Retain guides until FG has stopped.
            if (!frame)
            {
                const DXGI_FORMAT formats[] = {DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R16G16_FLOAT};
                auto rtv = heap->GetCPUDescriptorHandleForHeapStart();
                for (UINT i = 0; i < 3; ++i)
                {
                    D3D12_HEAP_PROPERTIES props {D3D12_HEAP_TYPE_DEFAULT};
                    props.CreationNodeMask = props.VisibleNodeMask = 1;
                    D3D12_RESOURCE_DESC tex {};
                    tex.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
                    tex.Width = w; tex.Height = h;
                    tex.MipLevels = tex.DepthOrArraySize = 1;
                    tex.SampleDesc.Count = 1;
                    tex.Format = formats[i];
                    tex.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
                    TRY_API(device->CreateCommittedResource(&props, D3D12_HEAP_FLAG_NONE, &tex,
                        D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr, IID_PPV_ARGS(&inputs[i])));
                    device->CreateRenderTargetView(inputs[i].Get(), nullptr, rtv);
                    const float v = i == 2 ? 0.f : .5f;
                    const float values[] = {v, v, v, 1.f};
                    list->ClearRenderTargetView(rtv, values, 0, nullptr);
                    D3D12_RESOURCE_BARRIER b {};
                    b.Transition = {inputs[i].Get(), 0, D3D12_RESOURCE_STATE_RENDER_TARGET,
                                    i ? D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE : D3D12_RESOURCE_STATE_COMMON};
                    list->ResourceBarrier(1, &b);
                    rtv.ptr += device->GetDescriptorHandleIncrementSize(hd.Type);
                }
            }
            const auto index = chain->GetCurrentBackBufferIndex();
            ComPtr<ID3D12Resource> back;
            TRY_API(chain->GetBuffer(index, IID_PPV_ARGS(&back)));
            const auto d = back->GetDesc();
            Check(d.Width == w && d.Height == h && d.Format == f6hdr::Output, "R10 buffer");
            Check(pass.Draw(list.Get(), index, inputs[0].Get(), back.Get(), {}, true), "production HDR draw");
            TRY_API(list->Close());
            ID3D12CommandList* lists[] = {list.Get()};
            queue->ExecuteCommandLists(1, lists);
            TRY_API(xefgSwapChainTagFrameConstants(fg, serial, &c));
            for (UINT i = 1; i <= 2; ++i)
            {
                xefg_swapchain_d3d12_resource_data_t res {};
                res.type = i == 1 ? XEFG_SWAPCHAIN_RES_DEPTH : XEFG_SWAPCHAIN_RES_MOTION_VECTOR;
                res.validity = XEFG_SWAPCHAIN_RV_UNTIL_NEXT_PRESENT;
                res.resourceSize = {w, h};
                res.incomingState = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
                res.pResource = inputs[i].Get();
                TRY_API(xefgSwapChainD3D12TagFrameResource(fg, nullptr, serial, &res));
            }
            marker(XELL_RENDERSUBMIT_END);
            TRY_API(xefgSwapChainSetPresentId(fg, serial));
            marker(XELL_PRESENT_START);
            const auto hr = chain->Present(0, DXGI_PRESENT_ALLOW_TEARING);
            marker(XELL_PRESENT_END);
            TRY_API(hr);
            xefg_swapchain_present_status_t s {};
            const auto status = xefgSwapChainGetLastPresentStatus(fg, &s);
            std::printf("id=%u result=%d enabled=%u fgResult=%d framesPresented=%u\n",
                        serial, int(status), s.isFrameGenEnabled, int(s.frameGenResult), s.framesPresented);
            if (hr == S_OK && !status && s.isFrameGenEnabled && !s.frameGenResult && s.framesPresented == count + 1) ++seen;
            TRY_API(queue->Signal(done.Get(), serial));
            const auto start = GetTickCount64();
            while (done->GetCompletedValue() < serial && GetTickCount64() - start < 10000) Sleep(1);
            Check(done->GetCompletedValue() == serial, "GPU timeout or device removed");
        }
        TRY_API(xefgSwapChainSetEnabled(fg, 0));
        std::printf("target %ux matched %u/10 SDK reports\n", count + 1, seen);
        Check(seen >= 9, "not enough matching interpolated frame reports after warmup");
    }
};
}

int main()
try
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    Probe p;
    p.Init();
    p.Run(960, 540, 1);
    TRY_API(p.chain->ResizeBuffers(3, 1280, 720, f6hdr::Output, p.flags));
    if (p.limit < 3) std::puts("4x unavailable under SDK device limit");
    p.Run(1280, 720, p.limit >= 3 ? 3 : 1);
    p.chain.Reset();
    TRY_API(xefgSwapChainDestroy(p.fg));
    p.fg = nullptr;
    TRY_API(xellDestroyContext(p.ll));
    p.ll = nullptr;
    std::puts("PASS XeFG hidden R10/PQ and resize; no physical display verification");
    return 0;
}
catch (const std::exception& error)
{
    std::fprintf(stderr, "FAIL %s\n", error.what());
    return 1;
}
