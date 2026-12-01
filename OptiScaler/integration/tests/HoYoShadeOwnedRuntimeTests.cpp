#include "../HoYoShadeOwnedRuntime.h"
#include <dxgi1_6.h>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

using Microsoft::WRL::ComPtr;
using HoYoShade::CoreApi;
using namespace HoYoShade::OwnedRuntime;
namespace External = HoYoShade::ExternalBatch;

namespace
{
unsigned checks = 0;
unsigned completionPolls = 0;
ID3D12Fence* completionGate = nullptr;
void Check(bool passed, const char* context)
{
    ++checks;
    if (passed) return;
    std::fprintf(stderr, "FAIL: %s\n", context);
    std::exit(1);
}

HMODULE LoadPinnedCore(const std::filesystem::path& corePath, const std::filesystem::path& fixture)
{
    Check(corePath.is_absolute() && std::filesystem::is_regular_file(corePath), "pinned core must be an absolute file");
    Check(fixture.is_absolute() && std::filesystem::is_regular_file(fixture / "ReShade.ini"), "fixture has a private ReShade.ini");
    Check(SetEnvironmentVariableW(L"RESHADE_BASE_PATH_OVERRIDE", fixture.c_str()) != FALSE, "set private ReShade base directory");
    for (const auto name : {L"RESHADE_DISABLE_GRAPHICS_HOOK", L"RESHADE_DISABLE_LOADING_CHECK",
                           L"RESHADE_DISABLE_INPUT_HOOK", L"RESHADE_DISABLE_NETWORK_HOOK"})
        Check(SetEnvironmentVariableW(name, L"1") != FALSE, "set fixture hook isolation");
    const auto core = LoadLibraryExW(corePath.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    Check(core != nullptr, "load pinned core in place");
    wchar_t loaded[32768]{};
    const auto loadedLength = GetModuleFileNameW(core, loaded, static_cast<DWORD>(std::size(loaded)));
    Check(loadedLength && loadedLength < std::size(loaded) && std::filesystem::equivalent(loaded, corePath),
        "loaded module matches the supplied pinned core");
    const auto getBasePath = reinterpret_cast<CoreApi::GetBasePath>(GetProcAddress(core, "ReShadeGetBasePath"));
    Check(getBasePath != nullptr, "resolve ReShadeGetBasePath");
    char base[32768]{};
    size_t baseLength = sizeof(base);
    getBasePath(base, &baseLength);
    Check(*base && baseLength < sizeof(base) && std::filesystem::equivalent(std::filesystem::u8path(base), fixture),
        "ReShade reports the private fixture base, not the installed directory");
    std::printf("pinned core loaded in place: %ls; fixture base: %ls\n", corePath.c_str(), fixture.c_str());
    return core;
}

struct Commands
{
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    explicit Commands(ID3D12Device* device)
    {
        Check(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))), "create allocator");
        Check(SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr,
            IID_PPV_ARGS(&list))), "create list");
    }
    void ResetWith(ID3D12CommandAllocator* next)
    {
        Check(SUCCEEDED(list->Reset(next, nullptr)), "reset native list");
        External::Submissions().Reset(list.Get());
    }
};

void Wait(const Completion& completion)
{
    const auto event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    Check(event && completion.fence && completion.value &&
        SUCCEEDED(completion.fence->SetEventOnCompletion(completion.value, event)), "set event on actual prep fence");
    Check(WaitForSingleObject(event, 5000) == WAIT_OBJECT_0 && completion.IsComplete(), "preparation completed");
    CloseHandle(event);
}

bool RejectRuntime(reshade::api::device_api, void*, void*, void*, const char*, reshade::api::effect_runtime**)
{
    return false;
}
HRESULT RejectSignal(ID3D12CommandQueue*, ID3D12Fence*, uint64_t)
{
    return E_FAIL;
}
uint64_t CountCompletion(ID3D12Fence* fence)
{
    ++completionPolls;
    return fence->GetCompletedValue();
}
HRESULT GateCompletionSignal(ID3D12CommandQueue* queue, ID3D12Fence* fence, uint64_t value)
{
    const auto waited = queue->Wait(completionGate, 2);
    return FAILED(waited) ? waited : queue->Signal(fence, value);
}
struct TestResource final : Resource
{
    explicit TestResource(unsigned& destroyed) : destroyed(destroyed) {}
    void DestroyGpuObjects(reshade::api::device* device) noexcept override
    {
        if (device) ++destroyed;
    }
    unsigned& destroyed;
};
}

int wmain(int argc, wchar_t** argv)
{
    Check(argc == 3, "pass the pinned core path and private fixture path");
    const auto core = LoadPinnedCore(argv[1], argv[2]);
    CoreApi api;
    api.registerAddon = reinterpret_cast<CoreApi::RegisterAddon>(GetProcAddress(core, "ReShadeRegisterAddon"));
    api.unregisterAddon = reinterpret_cast<CoreApi::UnregisterAddon>(GetProcAddress(core, "ReShadeUnregisterAddon"));
    api.registerEvent = reinterpret_cast<CoreApi::RegisterEvent>(GetProcAddress(core, "ReShadeRegisterEvent"));
    api.unregisterEvent = reinterpret_cast<CoreApi::UnregisterEvent>(GetProcAddress(core, "ReShadeUnregisterEvent"));
    Check(api.registerAddon && api.unregisterAddon && api.registerEvent && api.unregisterEvent &&
        api.Handshake(GetModuleHandleW(nullptr)), "accept SDK exports");

    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> preparation, consumer;
    const D3D12_COMMAND_QUEUE_DESC queueDesc{D3D12_COMMAND_LIST_TYPE_DIRECT};
    Check(SUCCEEDED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter))) &&
        SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))), "create WARP device");
    Check(SUCCEEDED(device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&preparation))) &&
        SUCCEEDED(device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&consumer))), "create preparation and consumer queues");

    Binding binding;
    binding.owner = 12; binding.generation = 1;
    binding.device = device.Get(); binding.queue = preparation.Get(); binding.factory = factory.Get();
    binding.width = 160; binding.height = 120; binding.format = DXGI_FORMAT_R8G8B8A8_UNORM;
    binding.configPathUtf8 = "ReShade.ini";
    binding.configLifetime = std::make_shared<int>(0);
    binding.exclusiveRuntime = true;
    binding.headless = true;
    binding.externalLaneCount = MaxExternalLanes;
    PublishBinding(binding.owner, binding.generation);

    const auto acquire = [&](const Binding& request, unsigned lane, Lease& lease) {
        Detail detail;
        const auto status = AcquireForRenderLane(request, lane, core, api, lease, &detail);
        std::printf("acquire lane=%u status=%s operation=%s code=%08x\n", lane, Text(status), Text(detail.operation), detail.code);
        return status;
    };
    Lease primary, sibling, rejected;
    Check(acquire(binding, MaxExternalLanes, rejected) == Status::InvalidBinding, "reject out-of-range lane");
    auto wrong = binding;
    ++wrong.externalLaneCount;
    Check(acquire(wrong, 0, rejected) == Status::InvalidBinding, "reject unbounded binding");
    wrong = binding;
    wrong.headless = false;
    Check(acquire(wrong, 0, rejected) == Status::InvalidBinding, "reject windowed siblings");
    Check(acquire(binding, 1, rejected) == Status::Busy, "a sibling requires an existing primary");
    auto wrongApi = api;
    wrongApi.registerEvent = nullptr;
    Check(AcquireForRender(binding, core, wrongApi, rejected) == Status::CoreUnavailable && !rejected,
        "cold admission does not publish incomplete registration exports");
    const auto coldAdmission = Testing::ReadAdmissionChecks();
    Check(AcquireForRender(binding, core, api, primary) == Status::Ready, "legacy acquire selects primary");
    const auto admitted = Testing::ReadAdmissionChecks();
    Check(admitted.coreLookups == coldAdmission.coreLookups + 1 && admitted.adapterLookups == coldAdmission.adapterLookups + 1,
        "first primary proves the pinned exports and adapter");
    Check(acquire(binding, 0, rejected) == Status::Busy, "active primary is never borrowed");
    Check(AcquireForRender(binding, core, wrongApi, rejected) == Status::CoreUnavailable && !rejected,
        "pinned exports do not admit an altered registration API");
    wrongApi = api;
    wrongApi.accepted = false;
    Check(AcquireForRender(binding, core, wrongApi, rejected) == Status::CoreUnavailable && !rejected,
        "pinned exports still require current accept status");
    const auto otherCore = GetModuleHandleW(L"dxgi.dll");
    Check(otherCore && otherCore != core && AcquireForRender(binding, otherCore, api, rejected) == Status::CoreUnavailable && !rejected,
        "pinned exports are not valid for a different module");
    wrong = binding;
    wrong.configPathUtf8 = "\xC0\x80";
    Check(acquire(wrong, 0, rejected) == Status::InvalidBinding, "warm admission still validates config UTF-8");
    ComPtr<IDXGIFactory4> otherFactory;
    Check(SUCCEEDED(CreateDXGIFactory2(0, IID_PPV_ARGS(&otherFactory))) && otherFactory.Get() != factory.Get(),
        "create an independent factory for the same adapter");
    wrong = binding;
    wrong.factory = otherFactory.Get();
    Check(acquire(wrong, 0, rejected) == Status::BindingChanged, "warm adapter proof never transfers to a different factory");
    const auto primaryReceipt = primary.Receipt();
    auto* primaryRuntime = primary.Runtime();
    Check(primary.BeginFrame() == Status::Ready, "begin primary frame");
    const auto primaryBuffer = primary.PrivateBackBuffer();
    Check(bool(primaryBuffer) && primary.NativeList(), "primary has actual private resources");

    Commands old(device.Get()), probe(device.Get());
    const auto oldUse = primary.BeginExternal(old.list.Get());
    Check(bool(oldUse) && SUCCEEDED(old.list->Close()), "arm primary external generation");
    ComPtr<ID3D12Fence> gate;
    Check(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate))) &&
        SUCCEEDED(preparation->Wait(gate.Get(), 1)), "gate primary preparation only");
    Completion prepPrimary;
    Check(primary.Submit(prepPrimary) == Status::Ready && !prepPrimary.IsComplete(), "publish real, pending primary preparation");
    primary = {};

    External::Recording::Observation observed;
    Check(TryObserveExternal(binding, observed, 0) && observed.list == reinterpret_cast<uintptr_t>(old.list.Get()) &&
        observed.preparation.queue == reinterpret_cast<uintptr_t>(preparation.Get()) &&
        observed.preparation.fence == reinterpret_cast<uintptr_t>(prepPrimary.fence.Get()) && observed.preparation.target == prepPrimary.value,
        "lane zero observation binds the actual list and preparation fence");
    Check(!TryObserveExternal(binding, observed, 1) && WaitForExternalGpuIdle(binding, 0, 1) == ExternalWaitResult::NoPending,
        "missing sibling does not observe or wait on primary");
    External::CpuFenceWait noWait;
    Check(WaitForExternalGpuIdle(binding, 1, noWait) == ExternalWaitResult::Replayable && !noWait.calls && noWait.wallMs == 0.0,
        "unexecuted list is replayable, not submitted and not a CPU fence wait");

    ID3D12CommandList* lists[] = {old.list.Get()};
    auto submission = External::Submissions().Begin(consumer.Get(), 1, lists);
    consumer->ExecuteCommandLists(1, lists);
    ComPtr<ID3D12Fence> tailGate;
    Check(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&tailGate))) &&
        SUCCEEDED(consumer->Wait(tailGate.Get(), 1)), "gate the consumer tail independently of preparation");
    submission.Submitted(consumer.Get());
    Check(WaitForExternalGpuIdle(binding, 0, 0) == ExternalWaitResult::ReplayableSubmitted &&
        WaitForExternalGpuIdle(binding, 1) == ExternalWaitResult::Replayable, "classify a real Execute, preserving legacy wait");
    Check(acquire(binding, 0, rejected) == Status::GpuPending, "open replayable lane cannot be acquired");
    wrong = binding;
    wrong.queue = consumer.Get();
    Check(acquire(wrong, 1, rejected) == Status::BindingChanged && !TryObserveExternal(wrong, observed, 0) &&
        WaitForExternalGpuIdle(wrong, 0, 0) == ExternalWaitResult::NoPending, "same group numbers do not grant another queue access");
    auto siblingBinding = binding;
    siblingBinding.configPathUtf8 = "Sibling.ini";
    siblingBinding.configLifetime = std::make_shared<int>(1);
    Check(acquire(siblingBinding, 0, rejected) == Status::BindingChanged && !rejected,
        "a sibling cannot replace the primary configuration path");
    wrong = binding;
    wrong.configLifetime = std::make_shared<int>(0);
    Check(acquire(wrong, 0, rejected) == Status::BindingChanged, "same config path is not another workspace's identity");

    Check(acquire(siblingBinding, 1, sibling) == Status::Ready && sibling.Runtime() != primaryRuntime && sibling.Receipt() != primaryReceipt,
        "sibling is a distinct owned runtime and receipt");
    const auto siblingReceipt = sibling.Receipt();
    Check(sibling.BeginFrame() == Status::Ready, "begin sibling frame while primary is gated");
    const auto siblingBuffer = sibling.PrivateBackBuffer();
    Check(bool(siblingBuffer) && siblingBuffer.Get() != primaryBuffer.Get() &&
        sibling.Queue()->get_native() != reinterpret_cast<uint64_t>(preparation.Get()), "sibling has independent resources and queue");
    Check(!sibling.BeginExternal(old.list.Get()), "one list generation cannot arm two writable domains");
    const auto probeUse = sibling.BeginExternal(probe.list.Get());
    Completion prepSibling;
    Check(bool(probeUse) && SUCCEEDED(probe.list->Close()) && sibling.Submit(prepSibling) == Status::Ready &&
        prepSibling.fence.Get() != prepPrimary.fence.Get(), "sibling arms a different list and signals its own preparation fence");
    sibling = {};
    Wait(prepSibling);
    Check(!TryObserveExternal(binding, observed, 1) && acquire(binding, 1, rejected) == Status::BindingChanged,
        "primary config cannot inspect or reuse sibling");
    Check(!prepPrimary.IsComplete() && TryObserveExternal(siblingBinding, observed, 1) &&
        observed.list == reinterpret_cast<uintptr_t>(probe.list.Get()) &&
        observed.preparation.fence == reinterpret_cast<uintptr_t>(prepSibling.fence.Get()) &&
        observed.preparation.queue != reinterpret_cast<uintptr_t>(preparation.Get()) &&
        WaitForExternalGpuIdle(siblingBinding, 0, 1) == ExternalWaitResult::Replayable, "sibling progress is independent and scoped");

    ComPtr<ID3D12CommandAllocator> fresh;
    Check(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&fresh))), "create fresh allocator for in-flight Reset");
    old.ResetWith(fresh.Get());
    Check(acquire(binding, 0, rejected) == Status::GpuPending &&
        WaitForExternalGpuIdle(binding, 0, 0) == ExternalWaitResult::TimedOut, "Reset closes replay but does not retire GPU work");
    Check(SUCCEEDED(gate->Signal(1)), "release preparation gate");
    Wait(prepPrimary);
    Check(acquire(binding, 0, rejected) == Status::GpuPending &&
        WaitForExternalGpuIdle(binding, 0, 0) == ExternalWaitResult::TimedOut, "completed preparation cannot substitute for the consumer tail");
    External::CpuFenceWait blocked;
    Check(WaitForExternalGpuIdle(binding, 8, blocked) == ExternalWaitResult::TimedOut && blocked.calls && blocked.wallMs > 0.0,
        "a sealed list with a gated consumer tail reports a real CPU fence wait");
    Check(SUCCEEDED(tailGate->Signal(1)), "release consumer tail gate");
    Check(oldUse->WaitForGpuIdle(5000) && oldUse->Complete(), "consumer execution and preparation jointly retire");
    Check(acquire(binding, 0, primary) == Status::Ready && primary.Receipt() == primaryReceipt, "reuse the retired primary identity");
    const auto reused = Testing::ReadAdmissionChecks();
    Check(reused.coreLookups == admitted.coreLookups && reused.adapterLookups == admitted.adapterLookups,
        "warm primary and exact same-group siblings reuse admission without new loader or adapter lookups");
    Check(primary.Submit(prepPrimary) == Status::Ready, "fence primary reuse");
    primary = {};
    Wait(prepPrimary);
    Check(acquire(siblingBinding, 1, rejected) == Status::GpuPending, "primary Reset does not close sibling replay");

    Testing::Hooks hooks;
    hooks.createRuntime = RejectRuntime;
    Testing::SetHooks(hooks);
    Check(acquire(binding, 2, rejected) == Status::CreateFailed, "inject a safely fenced sibling creation failure");
    Testing::SetHooks({});
    Check(acquire(binding, 2, rejected) == Status::CreateFailed && acquire(binding, 0, primary) == Status::Ready &&
        primary.Receipt() == primaryReceipt, "failed sibling does not invalidate the binding or recreate repeatedly");
    Check(primary.Submit(prepPrimary) == Status::Ready, "fence primary after sibling failure");
    primary = {};
    Wait(prepPrimary);

    probe.ResetWith(probe.allocator.Get());
    Check(acquire(siblingBinding, 1, sibling) == Status::Ready && sibling.Receipt() == siblingReceipt, "sibling Reset restores the same receipt");
    Check(sibling.BeginFrame() == Status::Ready && sibling.BeginExternal(probe.list.Get()) && SUCCEEDED(probe.list->Close()) &&
        sibling.Submit(prepSibling) == Status::Ready, "leave second sibling generation replayable for retirement");
    sibling = {};
    Wait(prepSibling);
    auto next = binding;
    ++next.owner; ++next.generation;
    next.externalLaneCount = 1;
    next.exclusiveRuntime = false;
    PublishBinding(next.owner, next.generation);
    Check(!TryObserveExternal(siblingBinding, observed, 1) && acquire(binding, 0, rejected) == Status::StaleGeneration &&
        acquire(next, 0, rejected) == Status::GpuPending, "old exclusive siblings still block a different binding");
    probe.ResetWith(probe.allocator.Get());
    TryCollect();
    const auto beforeNewBinding = Testing::ReadAdmissionChecks();
    Check(acquire(next, 0, primary) == Status::Ready && primary.Receipt() != primaryReceipt && primary.Receipt() != siblingReceipt,
        "new binding only starts after old exclusive lanes retire; receipts cannot alias");
    const auto newBinding = Testing::ReadAdmissionChecks();
    Check(newBinding.coreLookups == admitted.coreLookups && newBinding.adapterLookups == beforeNewBinding.adapterLookups + 1,
        "new generation repeats adapter admission but not the same pinned export lookup");
    unsigned resourcesDestroyed = 0;
    std::unique_ptr<Resource> pendingResource = std::make_unique<TestResource>(resourcesDestroyed);
    std::shared_ptr<Resource> resourceOwner;
    Check(primary.AdoptResource(pendingResource, resourceOwner) && resourceOwner,
        "adopt a resource whose CPU owner outlives the submitted batch");
    hooks = {};
    hooks.signal = GateCompletionSignal;
    completionGate = gate.Get();
    Testing::SetHooks(hooks);
    Check(primary.Submit(prepPrimary) == Status::Ready, "fence replacement binding");
    primary = {};
    completionGate = nullptr;
    hooks = {};
    hooks.completed = CountCompletion;
    Testing::SetHooks(hooks);
    Check(TryCollect().pending == 1 && completionPolls == 1 && resourcesDestroyed == 0,
        "collector checks the actual pending submission and retains its resources");
    Check(SUCCEEDED(gate->Signal(2)), "release replacement binding completion gate");
    Wait(prepPrimary);
    Check(TryCollect().pending == 0 && completionPolls == 2 && resourcesDestroyed == 0,
        "completion does not retire a still-owned resource");
    Check(TryCollect().pending == 0 && TryCollect().pending == 0 && completionPolls == 2,
        "idle native collection makes no repeated fence queries");
    resourceOwner.reset();
    Check(resourcesDestroyed == 0 && TryCollect().pending == 0 && completionPolls == 3 && resourcesDestroyed == 1,
        "late CPU owner release re-enables fence-gated resource collection");
    Retire(next.owner, next.generation);
    Check(TryCollect().destroyed == 1 && completionPolls == 4 && ObservationOwnersIdle(),
        "idle retirement re-enables fence-gated runtime destruction");
    Testing::SetHooks({});

    ++next.generation;
    next.externalLaneCount = 2;
    PublishBinding(next.owner, next.generation);
    Commands failed(device.Get());
    Check(acquire(next, 0, primary) == Status::Ready && primary.BeginFrame() == Status::Ready, "begin signal-failure fixture");
    const auto failedUse = primary.BeginExternal(failed.list.Get());
    Check(bool(failedUse) && SUCCEEDED(failed.list->Close()), "arm the signal-failure list");
    hooks = {};
    hooks.signal = RejectSignal;
    Testing::SetHooks(hooks);
    Check(primary.Submit(prepPrimary) == Status::SignalFailed && !prepPrimary.fence, "signal failure does not mint a preparation fence");
    Testing::SetHooks({});
    primary = {};
    Check(failedUse->TryObserve(observed) && !observed.preparation.fence &&
        WaitForExternalGpuIdle(next, 0, 0) != ExternalWaitResult::ReplayableSubmitted, "unfenced list cannot qualify for sibling admission");
    failed.ResetWith(failed.allocator.Get());
    Check(acquire(next, 0, rejected) == Status::Quarantined && TryCollect().quarantined == 1,
        "Reset does not recycle a lane with unknown preparation retirement");
    std::printf("PASS: %u checks\n", checks);
}
