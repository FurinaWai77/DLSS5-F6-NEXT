#define NOMINMAX
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <runtime/D3D12DeviceIdentity.h>
#include <cassert>
#include <cstdio>
#include <mutex>

using Microsoft::WRL::ComPtr;
namespace dlssg::depth_contract
{
bool SameOwner(ID3D12Device* left, ID3D12Device* right) { return D3D12DeviceIdentity::Same(left, right); }
}

template<class... Args> void IgnoreLog(Args&&...) {}
#define LOG_INFO IgnoreLog
#define LOG_ERROR IgnoreLog

struct DLSSG_Dx12
{
    static constexpr int BUFFER_COUNT = 4;
    std::recursive_mutex _inputContinuityMutex;
    IDXGISwapChain* _swapChain = reinterpret_cast<IDXGISwapChain*>(this);
    ID3D12Device* _device = nullptr;
    ID3D12CommandQueue* _gameCommandQueue = nullptr;
    ID3D12Fence* _scFence = nullptr;
    ID3D12GraphicsCommandList* _scCommandList[BUFFER_COUNT] {};
    ID3D12CommandAllocator* _scCommandAllocator[BUFFER_COUNT] {};
    bool _scCommandListResetted[BUFFER_COUNT] {}, _scCloseFailed[BUFFER_COUNT] {};
    UINT64 _scAllocatorFenceValues[BUFFER_COUNT] {};
    ComPtr<ID3D12Resource> picture;
    bool failSignal = false, testZzzOwner = false;
    unsigned captures = 0;

#include <FgScAllocatorMembers.inl>

    bool CanSubmitInputs() { return true; }
    int GetIndex() { return 0; }
    void CreateObjects(ID3D12Device*) { assert(false); }
    bool CaptureTestBackbuffer(ComPtr<ID3D12Resource>& output)
    {
        ++captures;
        output = picture;
        return output != nullptr;
    }
    ID3D12GraphicsCommandList* GetSCCommandList(int index);
};

bool DLSSG_Dx12::IsZzzSCOwner() const { return testZzzOwner; }
#include <FgScAllocatorProduction.inl>

void Wait(ID3D12Fence* fence, UINT64 target)
{
    const auto event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    assert(event && fence->SetEventOnCompletion(target, event) == S_OK);
    assert(WaitForSingleObject(event, 10000) == WAIT_OBJECT_0);
    assert(CloseHandle(event));
}

int main()
{
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<ID3D12Device> device;
    assert(CreateDXGIFactory1(IID_PPV_ARGS(&factory)) == S_OK);
    assert(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)) == S_OK);
    assert(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)) == S_OK);
    ComPtr<ID3D12CommandQueue> owner, unrelated;
    D3D12_COMMAND_QUEUE_DESC queueDesc {};
    assert(device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&owner)) == S_OK);
    assert(device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&unrelated)) == S_OK);
    ComPtr<ID3D12Fence> progress, unrelatedProgress, gate;
    assert(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&progress)) == S_OK);
    assert(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&unrelatedProgress)) == S_OK);
    assert(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate)) == S_OK);

    DLSSG_Dx12 provider;
    provider._device = device.Get();
    provider._gameCommandQueue = owner.Get();
    provider._scFence = progress.Get();
    ComPtr<ID3D12CommandAllocator> allocators[2];
    ComPtr<ID3D12GraphicsCommandList> lists[2];
    for (unsigned index = 0; index < 2; ++index)
    {
        assert(device->CreateCommandAllocator(queueDesc.Type, IID_PPV_ARGS(&allocators[index])) == S_OK);
        assert(device->CreateCommandList(0, queueDesc.Type, allocators[index].Get(), nullptr,
                                         IID_PPV_ARGS(&lists[index])) == S_OK);
        assert(lists[index]->Close() == S_OK);
        provider._scCommandAllocator[index] = allocators[index].Get();
        provider._scCommandList[index] = lists[index].Get();
    }
    D3D12_HEAP_PROPERTIES heap {};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC pictureDesc {};
    pictureDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    pictureDesc.Width = 256;
    pictureDesc.Height = 1;
    pictureDesc.DepthOrArraySize = 1;
    pictureDesc.MipLevels = 1;
    pictureDesc.SampleDesc.Count = 1;
    pictureDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    assert(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &pictureDesc, D3D12_RESOURCE_STATE_COMMON,
                                            nullptr, IID_PPV_ARGS(&provider.picture)) == S_OK);

    assert(!provider.IsZzzSCOwner() && provider.GetSCCommandList(0) == lists[0].Get());
    assert(provider.GetSCCommandList(0) == lists[0].Get() && provider.captures == 1);
    assert(!provider.GetSCCommandList(1) && !provider._scBusy);
    assert(owner->Wait(gate.Get(), 1) == S_OK);
    assert(provider.SubmitSCWork(0) && provider._scFenceValue == 1 && provider._scWork[0].signalled);
    assert(provider.SubmitSCWork(0) && provider._scFenceValue == 1);
    assert(unrelated->Signal(unrelatedProgress.Get(), 1) == S_OK);
    Wait(unrelatedProgress.Get(), 1);
    assert(!provider.GetSCCommandList(0) && provider._scBusy);
    assert(!provider.GetSCCommandList(1) && provider._scBusy);
    assert(provider.captures == 1 && provider._scWork[0].backbuffer.Get() == provider.picture.Get());
    assert(gate->Signal(1) == S_OK);
    Wait(progress.Get(), 1);
    assert(provider.PollSCWork() && !provider.HasSCWork() && !provider._scWork[0].backbuffer);
    assert(provider.GetSCCommandList(0) == lists[0].Get() && provider.captures == 2);

    provider.failSignal = true;
    assert(owner->Wait(gate.Get(), 2) == S_OK);
    assert(!provider.SubmitSCWork(0) && provider._scFenceValue == 2);
    assert(provider._scWork[0].submitted && !provider._scWork[0].signalled && !provider._scCommandListResetted[0]);
    assert(!provider.SubmitSCWork(0) && provider._scFenceValue == 2);
    assert(!provider.GetSCCommandList(1) && !provider._scBusy && provider.HasSCWork());
    assert(gate->Signal(2) == S_OK);
    assert(owner->Signal(progress.Get(), 3) == S_OK);
    Wait(progress.Get(), 3);
    assert(!provider.PollSCWork() && provider._scWork[0].backbuffer);

    provider._scWork[0] = {};
    provider._scFailed = false;
    provider.testZzzOwner = true;
    assert(provider.GetSCCommandList(1) == lists[1].Get() && provider._requireZzzSCOwner);
    provider.testZzzOwner = false;
    assert(!provider.GetSCCommandList(1) && !provider._scBusy);
    provider._gameCommandQueue = unrelated.Get();
    assert(!provider.SubmitSCWork(1) && !provider._scWork[1].submitted && provider._scFenceValue == 2);
    assert(lists[1]->Close() == S_OK);
    std::puts("PASS DLSSG SC allocator: WARP two queues, exact retirement, failed-Signal quarantine and sticky ZZZ gate");
}
