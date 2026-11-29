#include <gpu_time/GpuTime_Dx12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <cstdio>
#include <stdexcept>

using Microsoft::WRL::ComPtr;

static void Check(bool result, const char* message)
{
    if (!result) throw std::runtime_error(message);
}

int main() try
{
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<ID3D12Device> device;
    Check(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))), "DXGI factory");
    Check(SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter))), "WARP adapter");
    Check(SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))), "WARP device");

    D3D12_COMMAND_QUEUE_DESC desc {};
    desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    Check(SUCCEEDED(device->CreateCommandQueue(&desc, IID_PPV_ARGS(&queue))), "direct queue");
    Check(SUCCEEDED(device->CreateCommandAllocator(desc.Type, IID_PPV_ARGS(&allocator))), "allocator");
    Check(SUCCEEDED(device->CreateCommandList(0, desc.Type, allocator.Get(), nullptr, IID_PPV_ARGS(&list))), "list");
    Check(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))), "owner fence");
    UINT64 frequency = 0;
    Check(SUCCEEDED(queue->GetTimestampFrequency(&frequency)) && frequency, "queue timestamp frequency");

    GpuTime_Dx12 timer(device.Get());
    constexpr UINT slot = 2;
    Check(timer.StartRecordingSlot(list.Get(), slot), "timestamp start");
    timer.EndRecordingSlot(list.Get(), slot);
    Check(SUCCEEDED(list->Close()), "finish recording");
    Check(!timer.ReadCompletedRecordingSlot(slot, fence->GetCompletedValue(), 1, frequency), "recording is not completion");
    ID3D12CommandList* lists[] = {list.Get()};
    queue->ExecuteCommandLists(1, lists);
    Check(SUCCEEDED(queue->Signal(fence.Get(), 1)), "owner signal");
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    Check(event != nullptr, "fence event");
    const bool completed = SUCCEEDED(fence->SetEventOnCompletion(1, event)) && WaitForSingleObject(event, 5000) == WAIT_OBJECT_0;
    CloseHandle(event);
    Check(completed, "owner retirement");
    const auto retired = fence->GetCompletedValue();
    Check(timer.ReadCompletedRecordingSlot(slot, retired, 1, frequency).has_value(), "read resolved pair for retired slot");
    Check(!timer.ReadCompletedRecordingSlot(slot, retired, 2, frequency), "cannot borrow earlier signal");
    Check(!timer.ReadCompletedRecordingSlot(slot, UINT64_MAX, 1, frequency), "device removal is not completion");
    Check(!timer.ReadCompletedRecordingSlot(slot, retired, 0, frequency), "unsignalled recording");
    std::puts("BridgeSrTimestampTests PASSED (WARP)");
    return 0;
}
catch (const std::exception& failure)
{
    std::fprintf(stderr, "FAIL: %s\n", failure.what());
    return 1;
}
