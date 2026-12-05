#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11_4.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <runtime/D3D12DeviceIdentity.h>
#include <runtime/FenceCompletion.h>
#include <runtime/HookCpuTiming.h>
#include <with_dx12/SharedInputRead.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <mutex>
#include <stdexcept>
#include <string>

using Microsoft::WRL::ComPtr;
constexpr size_t DX11WDX12_COMMAND_BUFFER_COUNT = 3;
unsigned checks = 0, waitCalls = 0;
unsigned handoffLogs = 0;
uint64_t observedGeneration = 0;
uintptr_t observedOldContext = 0, observedNewContext = 0;
unsigned transferQueries = 0, sameFrameQueries = 0, depthDispatches = 0;
bool failTransferHandle = false;
ID3D11Texture2D* lastDepthSource = nullptr;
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
#define LOG_TRACE(...) ((void)0)
#define LOG_INFO(...) TestContextHandoff(__VA_ARGS__)
void TestContextHandoff(const char*, DWORD, DWORD, uint64_t generation, uintptr_t oldContext, uintptr_t newContext)
{
    ++handoffLogs;
    observedGeneration = generation;
    observedOldContext = oldContext;
    observedNewContext = newContext;
}
HRESULT TestTransferHandle(IDXGIResource1* resource, HANDLE* handle)
{
    ++transferQueries;
    return failTransferHandle ? E_FAIL : resource->GetSharedHandle(handle);
}
struct DepthTransfer_Dx11
{
    ComPtr<ID3D11Texture2D> output;
    DepthTransfer_Dx11(const char*, ID3D11Device*) {}
    ID3D11Texture2D* Buffer() const { return output.Get(); }
    void CreateBufferResource(ID3D11Device* device, ID3D11Resource* input)
    {
        ComPtr<ID3D11Texture2D> texture;
        Hr(input->QueryInterface(IID_PPV_ARGS(&texture)));
        D3D11_TEXTURE2D_DESC desc {};
        texture->GetDesc(&desc);
        desc.Format = DXGI_FORMAT_R32_FLOAT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
        desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
        Hr(device->CreateTexture2D(&desc, nullptr, &output));
    }
    bool Dispatch(ID3D11Device*, ID3D11DeviceContext*, ID3D11Texture2D* input, ID3D11Texture2D* target)
    {
        ++depthDispatches;
        lastDepthSource = input;
        return target == output.Get();
    }
};
namespace CallerCpuTrace
{
enum class Op { CreateObjects };
struct Scope { template<class... Args> Scope(Args&&...) {} };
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
#include "Dx11DepthTypes.inl"
    inline static std::unique_ptr<DepthTransfer_Dx11> DT;
    inline static D3D11_TEXTURE2D_DESC DepthTransferSourceDesc {};
    inline static bool DepthTransferSourceDescValid = false;
    inline static std::unique_ptr<DepthTransfer_Dx11> retiredTransfer;
    static void RetireAllocationLocked(ID3D12Resource*, ID3D11Texture2D*, HANDLE,
                                       std::unique_ptr<DepthTransfer_Dx11> transfer) { retiredTransfer = std::move(transfer); }
    static void ReleaseSharedResource(D3D11_TEXTURE2D_RESOURCE_C* entry) { *entry = {}; }
    static bool CopyTextureFrom11To12(ID3D11Resource*, D3D11_TEXTURE2D_RESOURCE_C*, bool, bool, bool, bool);
    static bool PrepareTextureFrom11To12(const std::string&, ID3D12Device*, ID3D11Resource*,
                                       D3D11_TEXTURE2D_RESOURCE_C*, bool, bool, bool, UINT64, bool);
    static bool OpenHandle(const std::string&, ID3D12Device*, ID3D11Resource*, D3D11_TEXTURE2D_RESOURCE_C* entry)
    {
        return entry->Dx11Handle != nullptr;
    }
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
#include "Dx11DepthCacheProduction.inl"

void CheckDepthCache(ID3D11Device* device, ID3D12Device* peer)
{
    using Cache = Dx11WithDx12;
    D3D11_TEXTURE2D_DESC desc {};
    desc.Width = desc.Height = 8;
    desc.ArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_R24G8_TYPELESS;
    desc.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    ComPtr<ID3D11Texture2D> first, second, resized;
    Hr(device->CreateTexture2D(&desc, nullptr, &first));
    Hr(device->CreateTexture2D(&desc, nullptr, &second));
    desc.Width = 16;
    Hr(device->CreateTexture2D(&desc, nullptr, &resized));
    Cache::D3D11_TEXTURE2D_RESOURCE_C depth;
    auto prepare = [&](ID3D11Texture2D* source, UINT64 frame) {
        return Cache::PrepareTextureFrom11To12("Depth", peer, source, &depth, true, true, true, frame, false);
    };
    Check(prepare(first.Get(), 1), "initial packed depth obtains the real legacy handle");
    const auto handle = depth.Dx11Handle;
    auto* transfer = depth.SharedTexture;
    Check(prepare(second.Get(), 2) && depth.SharedTexture == transfer && depth.Dx11Handle == handle &&
          depth.SourceTexture == second.Get() && lastDepthSource == second.Get() && depthDispatches == 2 &&
          transferQueries == 1 && sameFrameQueries == 0, "new source frame dispatches without requerying either cache");
    D3D12_HEAP_PROPERTIES heap {};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC consumerDesc {};
    consumerDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    consumerDesc.Width = 16;
    consumerDesc.DepthOrArraySize = consumerDesc.MipLevels = 1;
    consumerDesc.Height = consumerDesc.SampleDesc.Count = 1;
    consumerDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> consumer;
    Hr(peer->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &consumerDesc, D3D12_RESOURCE_STATE_COMMON,
                                    nullptr, IID_PPV_ARGS(&consumer)));
    depth.Dx12Resource = consumer.Get();
    depth.OpenedDx12Device = peer;
    depth.Dx12Handle = handle;
    Check(prepare(second.Get(), 2) && depthDispatches == 2 && sameFrameQueries == 1,
          "same-frame hit verifies the source without another dispatch");
    Check(prepare(first.Get(), 2) && depthDispatches == 3 && sameFrameQueries == 2 && transferQueries == 1 &&
          depth.SourceTexture == first.Get() && lastDepthSource == first.Get(),
          "different source in the same frame cannot reuse preparation");
    Cache::read = std::make_shared<interop::SharedInputRead>(nullptr);
    Check(!prepare(second.Get(), 3) && depth.LastPreparedFrame == 2 && depthDispatches == 3,
          "cached handle cannot bypass an active reader");
    Cache::read->CancelUntouched();
    Cache::read.reset();
    failTransferHandle = true;
    Check(!prepare(resized.Get(), 3) && !depth.Dx11Handle && !depth.SharedTexture &&
          Cache::retiredTransfer && Cache::retiredTransfer->Buffer() == transfer,
          "resize retires the old transfer and a failed query publishes nothing");
    failTransferHandle = false;
    Check(prepare(resized.Get(), 3) && depth.SharedTexture != transfer && depth.Desc.Width == 16 &&
          depth.LastPreparedFrame == 3 && transferQueries == 3, "new transfer retries and publishes once ready");
    Cache::DT.reset();
    Cache::retiredTransfer.reset();
}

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
    using namespace HookCpuTiming;
    control.store(1);
    const auto stage = [](Stage operation) -> const Values& {
        return local.values[HookCount * PathCount + static_cast<unsigned>(operation)];
    };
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
        Check(stage(Stage::Dx11ContextChange)[Calls] == 0 && stage(Stage::Dx11ContextFlush)[Calls] == 0,
              "same context performs no rebind attempt or Flush");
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
        Check(stage(Stage::Dx11ContextSignal)[Calls] == 2 && stage(Stage::Dx11ContextFlush)[Calls] == 2 &&
              stage(Stage::Dx11ContextEnqueueWait)[Calls] == 2, "count only real Signal, Flush and GPU enqueue Wait");
        Check(stage(Stage::Dx11ContextChange)[ResultOk] == 1 && stage(Stage::Dx11ContextEnqueueWait)[ResultFail] == 1,
              "GPU Wait failure is distinct from a published context change");
        Check(handoffLogs == 1 && observedGeneration == 1 && observedOldContext == reinterpret_cast<uintptr_t>(context4.Get()) &&
              observedNewContext == reinterpret_cast<uintptr_t>(context4.Get()),
              "first committed bind emits its observed identities despite a prior rejected attempt");
    }
    control.store(0);
    immediate->Flush();
    Hr(shared12->SetEventOnCompletion(2, feature.Dx12FenceEvent));
    Check(WaitForSingleObject(feature.Dx12FenceEvent, 5000) == WAIT_OBJECT_0, "shared handoff fence completes on WARP");
    Cache::read.reset();
    CheckDepthCache(sourceDevice.Get(), device.Get());
    Cache::ContextOwner.Reset();
}

int main()
{
    try { Run(); }
    catch (const std::exception& error) { std::fprintf(stderr, "FAIL: %s\n", error.what()); return 1; }
    std::printf("PASS DX11 context rebind on WARP (%u checks)\n", checks);
}
