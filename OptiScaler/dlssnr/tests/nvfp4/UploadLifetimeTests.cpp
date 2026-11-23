#define NOMINMAX
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <dlssnr/nvfp4/NrUploadLifetime.h>
#include <cstdio>
#include <stdexcept>

using Microsoft::WRL::ComPtr;
static void Require(bool value) { if (!value) throw std::runtime_error("NVFP4 private upload retirement failed"); }
static void Check(HRESULT result) { Require(SUCCEEDED(result)); }
int main()
{
    try
    {
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter> warp;
        ComPtr<ID3D12Device> device;
        Check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
        Check(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
        Check(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)));
        D3D12_COMMAND_QUEUE_DESC desc {};
        ComPtr<ID3D12CommandQueue> upload;
        ComPtr<ID3D12Fence> gate, ownCompletion, unrelated;
        Check(device->CreateCommandQueue(&desc, IID_PPV_ARGS(&upload)));
        Check(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate)));
        Check(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&ownCompletion)));
        Check(device->CreateFence(100, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&unrelated)));
        Require(DlssNr::Nvfp4::UploadRetired(nullptr));
        Check(upload->Wait(gate.Get(), 1));
        Check(upload->Signal(ownCompletion.Get(), 1));
        Require(DlssNr::Nvfp4::UploadRetired(unrelated.Get()));
        Require(!DlssNr::Nvfp4::UploadRetired(ownCompletion.Get()));
        const HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        Require(event != nullptr);
        Check(ownCompletion->SetEventOnCompletion(1, event));
        // This CPU signal only opens the gate; completion still comes from the upload queue.
        Check(gate->Signal(1));
        const auto waited = WaitForSingleObject(event, 10000);
        CloseHandle(event);
        Require(waited == WAIT_OBJECT_0 && DlssNr::Nvfp4::UploadRetired(ownCompletion.Get()));
        std::puts("NVFP4 private upload: unrelated completion refused; actual owned queue/fence required");
        return 0;
    }
    catch (const std::exception& error) { std::fprintf(stderr, "%s\n", error.what()); return 1; }
}
