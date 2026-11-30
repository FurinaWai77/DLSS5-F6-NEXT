#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11_4.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <runtime/D3D12DeviceIdentity.h>
#include <runtime/FenceCompletion.h>
#include <with_dx12/SharedInputRead.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <mutex>
#include <stdexcept>

using Microsoft::WRL::ComPtr;
constexpr size_t DX11WDX12_COMMAND_BUFFER_COUNT = 3;
unsigned checks = 0, waitCalls = 0;
bool simulateNewWrapper = false, simulateCacheDrift = false, failClose = false, failEvent = false, failWait = false;

void Check(bool condition, const char* message)
{
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
void Hr(HRESULT result) { Check(SUCCEEDED(result), "WARP API failed"); }
HRESULT TestClose(ID3D12GraphicsCommandList* list, size_t slot)
{
    return failClose && slot == 1 ? E_FAIL : list->Close();
}
HANDLE TestEvent() { return failEvent ? nullptr : CreateEvent(nullptr, FALSE, FALSE, nullptr); }
HRESULT TestContextWait(ID3D11DeviceContext4* context, ID3D11Fence* fence, UINT64 value)
{
    ++waitCalls;
    return failWait ? E_FAIL : context->Wait(fence, value);
}
#define LOG_ERROR(...) ((void)0)
namespace CallerCpuTrace
{
enum class Op { CreateObjects };
struct Scope { template<class... Args> Scope(Args&&...) {} };
}
namespace HookCpuTiming
{
enum class Stage { FenceQueryApi };
enum class ResultKind { Fence };
template<class Fn> auto Call(Stage, Fn&& fn, ResultKind) { return fn(); }
}
enum class FGExecutionScope { Lifecycle };
struct FGExecutionGuard {};
struct DLSSG_Dx12
{
    bool Owning = true, sealAllowed = true;
    unsigned seals = 0;
    bool OwnsUpscalerDepthContract() const { return Owning; }
    FGExecutionGuard GuardExecution(FGExecutionScope) { return {}; }
    bool SealDx11GuideInputs(bool accepted, ID3D12CommandQueue*) { ++seals; return accepted && sealAllowed; }
};
struct State
{
    DLSSG_Dx12* currentFG = nullptr;
    static State& Instance() { static State state; return state; }
};
struct Dx11WithDx12
{
    class UpscalerContextUse
    {
        friend struct Dx11WithDx12;
        bool active = false;
      public:
        ~UpscalerContextUse();
    };
    inline static ComPtr<ID3D11DeviceContext4> ContextOwner;
    inline static ID3D11DeviceContext4* Dx11DeviceContext = nullptr;
    inline static ID3D11Device5* Dx11Device = nullptr;
    inline static ID3D12Device* Dx12Device = nullptr;
    inline static ID3D12CommandQueue* Dx12CommandQueue = nullptr;
    inline static ID3D11Device5* SyncDx11Device = nullptr;
    inline static ID3D12Device* SyncDx12Device = nullptr;
    inline static ID3D12CommandQueue* SyncDx12CommandQueue = nullptr;
    inline static ID3D11Fence* Dx11FenceTextureCopy = nullptr;
    inline static ID3D12Fence* Dx12FenceTextureCopy = nullptr;
    inline static UINT64 TextureCopyFenceValue = 1, preparedFrame = 49;
    inline static bool UpscalerContextInUse = false;
    inline static std::atomic<bool> FgGuideWritesBlocked = false;
    inline static std::recursive_mutex InputReadMutex;
    inline static std::mutex SyncMutex;
    inline static interop::SharedInputReadRef read;
    static bool CanWriteUpscalerInputs() { return !read || read->CanOverwrite(); }
    static void ClearLastPreparedUpscalerFrameState() { preparedFrame = 0; }
    static bool IsImmediateContextForDevice(ID3D11DeviceContext* context, ID3D11Device* device);
    static bool BindUpscalerContext(ID3D11Device5*, ID3D11DeviceContext4*, ID3D12Device*, ID3D12CommandQueue*,
                                    UpscalerContextUse&, ID3D12Fence*, UINT64);
    static bool OrderContextChangeLocked(ID3D11DeviceContext4*);
};
struct IFeature_Dx11wDx12
{
    struct FeatureHandle { unsigned Id = 1; } handle;
    unsigned _frameCount = 0, timingClears = 0;
    ID3D11DeviceContext* DeviceContext = nullptr;
    ID3D11Device5* Dx11Device = nullptr;
    ComPtr<ID3D11DeviceContext4> Dx11DeviceContext;
    ID3D12Device* workDevice = nullptr;
    ID3D12CommandQueue* Dx12CommandQueue = nullptr;
    D3D12_COMMAND_LIST_TYPE Dx12CommandListType = D3D12_COMMAND_LIST_TYPE_DIRECT;
    ID3D12GraphicsCommandList* Dx12CommandList[DX11WDX12_COMMAND_BUFFER_COUNT] {};
    ID3D12CommandAllocator* Dx12CommandAllocator[DX11WDX12_COMMAND_BUFFER_COUNT] {};
    ID3D12Fence* Dx12Fence = nullptr;
    HANDLE Dx12FenceEvent = nullptr;
    UINT64 Dx12FenceValue = 0, Dx12CommandAllocatorFenceValue[DX11WDX12_COMMAND_BUFFER_COUNT] {};
    FeatureHandle* Handle() { return &handle; }
    ID3D12Device* BridgeWorkDevice() { return workDevice; }
    void ClearBridgeSrTiming() { ++timingClears; }
    bool BindImmediateContext(ID3D11DeviceContext*, Dx11WithDx12::UpscalerContextUse&);
    bool CreateD3D12Objects();
    bool Empty() const
    {
        return !Dx12Fence && !Dx12FenceEvent &&
            std::all_of(std::begin(Dx12CommandList), std::end(Dx12CommandList), [](auto* list) { return !list; }) &&
            std::all_of(std::begin(Dx12CommandAllocator), std::end(Dx12CommandAllocator), [](auto* allocator) { return !allocator; });
    }
    ~IFeature_Dx11wDx12()
    {
        for (auto* list : Dx12CommandList) if (list) list->Release();
        for (auto* allocator : Dx12CommandAllocator) if (allocator) allocator->Release();
        if (Dx12Fence) Dx12Fence->Release();
        if (Dx12FenceEvent) CloseHandle(Dx12FenceEvent);
    }
};
#include "Dx11ContextRebindProduction.inl"

void Run()
{
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue, otherQueue;
    ComPtr<ID3D12Fence> gate, shared12;
    ComPtr<ID3D11Device> sourceDevice, foreignDevice;
    ComPtr<ID3D11Device5> device5;
    ComPtr<ID3D11DeviceContext> immediate, foreign, deferred;
    ComPtr<ID3D11DeviceContext4> context4;
    ComPtr<ID3D11Fence> shared11;
    Hr(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    Hr(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)));
    Hr(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)));
    D3D12_COMMAND_QUEUE_DESC desc {};
    Hr(device->CreateCommandQueue(&desc, IID_PPV_ARGS(&queue)));
    Hr(device->CreateCommandQueue(&desc, IID_PPV_ARGS(&otherQueue)));
    Hr(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate)));
    Hr(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                         &sourceDevice, nullptr, &immediate));
    Hr(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                         &foreignDevice, nullptr, &foreign));
    Hr(sourceDevice->CreateDeferredContext(0, &deferred));
    Hr(sourceDevice.As(&device5));
    Hr(immediate.As(&context4));
    Hr(device5->CreateFence(0, D3D11_FENCE_FLAG_SHARED, IID_PPV_ARGS(&shared11)));
    HANDLE handle = nullptr;
    Hr(shared11->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &handle));
    const auto opened = device->OpenSharedHandle(handle, IID_PPV_ARGS(&shared12));
    CloseHandle(handle);
    Hr(opened);

    IFeature_Dx11wDx12 feature;
    feature.workDevice = device.Get();
    failClose = true;
    Check(!feature.CreateD3D12Objects() && feature.Empty(), "failed second Close publishes no slot");
    failClose = false;
    failEvent = true;
    Check(!feature.CreateD3D12Objects() && feature.Empty(), "failed event leaves no fence or command objects");
    failEvent = false;
    Check(feature.CreateD3D12Objects(), "clean command creation retries after partial failures");
    auto* originalFence = feature.Dx12Fence;
    auto* originalList = feature.Dx12CommandList[0];
    Check(!feature.CreateD3D12Objects() && feature.Dx12CommandList[0] == originalList,
          "creation refuses to overwrite an existing generation");

    using Cache = Dx11WithDx12;
    Cache::Dx11Device = Cache::SyncDx11Device = feature.Dx11Device = device5.Get();
    Cache::Dx12Device = Cache::SyncDx12Device = device.Get();
    Cache::Dx12CommandQueue = Cache::SyncDx12CommandQueue = feature.Dx12CommandQueue = queue.Get();
    Cache::Dx11DeviceContext = context4.Get();
    Cache::ContextOwner = feature.Dx11DeviceContext = context4;
    Cache::Dx11FenceTextureCopy = shared11.Get();
    Cache::Dx12FenceTextureCopy = shared12.Get();
    feature.DeviceContext = immediate.Get();
    DLSSG_Dx12 fg;
    State::Instance().currentFG = &fg;
    {
        Cache::UpscalerContextUse use, secondUse;
        Check(!feature.BindImmediateContext(foreign.Get(), use), "foreign immediate context rejected on same adapter");
        Check(!feature.BindImmediateContext(deferred.Get(), use), "same-device deferred context rejected");
        Cache::Dx12CommandQueue = otherQueue.Get();
        Check(!feature.BindImmediateContext(immediate.Get(), use), "different queue cannot authorize a cached frame");
        Cache::Dx12CommandQueue = queue.Get();
        Check(feature.BindImmediateContext(immediate.Get(), use), "unchanged immediate context takes the fast path");
        Check(!feature.BindImmediateContext(immediate.Get(), secondUse), "second reservation refused");
        Check(Cache::preparedFrame == 49 && fg.seals == 0, "unchanged binding preserves FG preparation");
    }

    feature.Dx12CommandAllocatorFenceValue[0] = 2;
    Hr(queue->Wait(gate.Get(), 1));
    Hr(queue->Signal(originalFence, 2));
    {
        Cache::UpscalerContextUse use;
        simulateCacheDrift = true;
        Check(!feature.BindImmediateContext(immediate.Get(), use), "cache-only rebind also requires the actual feature fence");
        simulateCacheDrift = false;
        simulateNewWrapper = true;
        Check(!feature.BindImmediateContext(immediate.Get(), use), "pending real slot fence defers rebind");
        Hr(otherQueue->Signal(gate.Get(), 1));
        Hr(originalFence->SetEventOnCompletion(2, feature.Dx12FenceEvent));
        Check(WaitForSingleObject(feature.Dx12FenceEvent, 5000) == WAIT_OBJECT_0, "real owner fence completes");
        Cache::read = std::make_shared<interop::SharedInputRead>(nullptr);
        Check(!feature.BindImmediateContext(immediate.Get(), use), "borrowed input defers rebind");
        Cache::read->CancelUntouched();
        fg.sealAllowed = false;
        Check(!feature.BindImmediateContext(immediate.Get(), use) && waitCalls == 0,
              "FG handback refusal prevents fence handoff");
        fg.sealAllowed = true;
        failWait = true;
        Check(!feature.BindImmediateContext(immediate.Get(), use), "failed incoming GPU wait defers publication");
        Check(!Cache::UpscalerContextInUse && Cache::preparedFrame == 49 && feature.timingClears == 0,
              "refused rebind keeps both bindings and frame metadata");
        failWait = false;
        Check(feature.BindImmediateContext(immediate.Get(), use), "next Evaluate can retry the same context change");
        Check(Cache::preparedFrame == 0 && feature.timingClears == 1 && waitCalls == 2,
              "successful GPU handoff invalidates old preparation");
        Check(feature.Dx12Fence == originalFence && feature.Dx12CommandList[0] == originalList &&
                  Cache::Dx12FenceTextureCopy == shared12.Get() && Cache::TextureCopyFenceValue == 3,
              "retain the original queue, command objects, and monotonic shared-fence timeline");
    }
    immediate->Flush();
    Hr(shared12->SetEventOnCompletion(2, feature.Dx12FenceEvent));
    Check(WaitForSingleObject(feature.Dx12FenceEvent, 5000) == WAIT_OBJECT_0, "shared handoff fence completes on WARP");
    Cache::read.reset();
    Cache::ContextOwner.Reset();
}

int main()
{
    try { Run(); }
    catch (const std::exception& error) { std::fprintf(stderr, "FAIL: %s\n", error.what()); return 1; }
    std::printf("PASS DX11 context rebind on WARP (%u checks)\n", checks);
}
