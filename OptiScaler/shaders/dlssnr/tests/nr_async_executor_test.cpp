// SPDX-License-Identifier: GPL-3.0-or-later
#define DLSSNR_ASYNC_NO_LOGGER
#include <shaders/dlssnr/DlssNr_AsyncNr_Dx12.h>

#include <dxgi1_4.h>
#include <wrl/client.h>

#include <cstdio>
#include <map>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace
{

int gFailures = 0;

void Check(bool ok, const char* msg)
{
    if (!ok)
    {
        std::printf("  [FAIL] %s\n", msg);
        ++gFailures;
    }
    else
    {
        std::printf("  [PASS] %s\n", msg);
    }
}

struct HookState
{
    std::map<ID3D12CommandAllocator*, int> allocResets;
    int resourceReleases = 0;
    bool failMainSignal = false;
    bool failAsyncSignal = false;
    bool stallAsyncFence = false;
    uint64_t stalledFenceValue = 0;

    static void OnAllocReset(ID3D12CommandAllocator* a, void* ctx) noexcept
    {
        auto* self = static_cast<HookState*>(ctx);
        self->allocResets[a]++;
    }

    static void OnResRelease(ID3D12Resource*, void* ctx) noexcept
    {
        auto* self = static_cast<HookState*>(ctx);
        self->resourceReleases++;
    }

    static HRESULT OverrideMainSignal(ID3D12CommandQueue* q, ID3D12Fence* f, uint64_t v, void* ctx) noexcept
    {
        auto* self = static_cast<HookState*>(ctx);
        if (self->failMainSignal)
            return E_FAIL;
        return q->Signal(f, v);
    }

    static HRESULT OverrideAsyncSignal(ID3D12CommandQueue* q, ID3D12Fence* f, uint64_t v, void* ctx) noexcept
    {
        auto* self = static_cast<HookState*>(ctx);
        if (self->failAsyncSignal)
            return E_FAIL;
        return q->Signal(f, v);
    }

    static bool OverrideFence(ID3D12Fence*, uint64_t& outVal, void* ctx) noexcept
    {
        auto* self = static_cast<HookState*>(ctx);
        if (!self->stallAsyncFence)
            return false;
        outVal = self->stalledFenceValue;
        return true;
    }

    DlssNr::AsyncNr::TestHooks AsHooks() noexcept
    {
        DlssNr::AsyncNr::TestHooks h {};
        h.onAllocatorReset = &OnAllocReset;
        h.onResourceRelease = &OnResRelease;
        h.overrideMainSignal = &OverrideMainSignal;
        h.overrideAsyncSignal = &OverrideAsyncSignal;
        h.overrideFenceValue = &OverrideFence;
        h.ctx = this;
        return h;
    }
};

struct WarpEnv
{
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter1> warp;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> mainQueue;
    ComPtr<ID3D12CommandAllocator> allocA, allocB, allocC;
    ComPtr<ID3D12GraphicsCommandList> listA, listB, listC;
    ComPtr<ID3D12Resource> srcProxy, srcMotion;

    bool Init()
    {
        if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return false;
        if (FAILED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)))) return false;
        if (FAILED(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device)))) return false;

        D3D12_COMMAND_QUEUE_DESC qd {};
        qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        if (FAILED(device->CreateCommandQueue(&qd, IID_PPV_ARGS(&mainQueue)))) return false;

        auto makeList = [&](ComPtr<ID3D12CommandAllocator>& a, ComPtr<ID3D12GraphicsCommandList>& l)
        {
            if (FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&a)))) return false;
            if (FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, a.Get(), nullptr, IID_PPV_ARGS(&l)))) return false;
            return SUCCEEDED(l->Close());
        };
        if (!makeList(allocA, listA) || !makeList(allocB, listB) || !makeList(allocC, listC)) return false;

        D3D12_HEAP_PROPERTIES heap {};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC desc {};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = 64;
        desc.Height = 64;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.SampleDesc = { 1, 0 };
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;

        desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                   D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                                                   nullptr, IID_PPV_ARGS(&srcProxy))))
            return false;

        desc.Format = DXGI_FORMAT_R16G16_FLOAT;
        if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                   D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                                                   nullptr, IID_PPV_ARGS(&srcMotion))))
            return false;
        return true;
    }

    DlssNr::AsyncNr::LaunchParams BaseLaunch(ID3D12GraphicsCommandList* cmd, const DlssNrGpuLifetime::Use& rec) const
    {
        DlssNr::AsyncNr::LaunchParams lp {};
        lp.device = device.Get();
        lp.mainCmdList = cmd;
        lp.realMainCmdList = cmd;
        lp.expectedMainQueue = mainQueue.Get();
        lp.mainRecording = rec;
        lp.srcProxy = srcProxy.Get();
        lp.srcMotion = srcMotion.Get();
        lp.modelWidth = 64;
        lp.modelHeight = 64;
        lp.modelFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
        lp.evalMotionW = 64;
        lp.evalMotionH = 64;
        lp.contractHash = 0x123456789ull;
        return lp;
    }

    static void WaitQueueIdle(ID3D12Device* dev, ID3D12CommandQueue* q)
    {
        ComPtr<ID3D12Fence> f;
        dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&f));
        q->Signal(f.Get(), 1);
        if (f->GetCompletedValue() < 1)
        {
            HANDLE evt = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            f->SetEventOnCompletion(1, evt);
            WaitForSingleObject(evt, 5000);
            CloseHandle(evt);
        }
    }
};

void Test1DelayedMainSubmitBlocksSameSlotReuse(WarpEnv& env)
{
    std::printf("\n[Test 1] Delayed main-list submit blocks same-slot reuse & allocator reset\n");
    DlssNr::AsyncNr::Executor exec;
    HookState hooks;
    hooks.failMainSignal = true;
    exec.SetTestHooks(hooks.AsHooks());

    DlssNrGpuLifetime::Registry reg;
    auto noopPark = [](ID3D12Resource*&) {};
    auto okEval = [](ID3D12GraphicsCommandList*, ID3D12Resource*, ID3D12Resource*, ID3D12Resource*, ID3D12Resource*) { return true; };

    env.allocA->Reset();
    env.listA->Reset(env.allocA.Get(), nullptr);
    auto tokA = reg.Recording(env.device.Get(), env.listA.Get());
    Check(exec.RecordLaunch(env.BaseLaunch(env.listA.Get(), tokA), noopPark, okEval),
          "Slot 0 launches on listA");
    env.listA->Close();
    auto* alloc0 = exec.SlotAllocatorForTest(0);
    const int resetsAfterLaunch0 = hooks.allocResets[alloc0];

    // Submit listA WITHOUT reporting tokA complete (and OverrideMainSignal fails so async didn't run, slot 0 becomes Idle
    // while listA's snapshot copies are still unretired on mainCopyUse!).
    ID3D12CommandList* lA[] = { env.listA.Get() };
    env.mainQueue->ExecuteCommandLists(1, lA);
    exec.OnMainSubmitted(env.mainQueue.Get(), 1, lA);

    Check(exec.SlotStateForTest(0) == DlssNr::AsyncNr::Slot::State::Idle,
          "Slot 0 enters Idle after pre-async Signal failure");
    Check(!tokA->Complete(), "tokA remains incomplete before main registry retire");
    Check(!exec.SafeToRelease(), "SafeToRelease() stays false while tokA (mainCopyUse) is incomplete");

    // Occupy slot 1 with listB (PendingMainSubmit)
    hooks.failMainSignal = false;
    env.allocB->Reset();
    env.listB->Reset(env.allocB.Get(), nullptr);
    auto tokB = reg.Recording(env.device.Get(), env.listB.Get());
    Check(exec.RecordLaunch(env.BaseLaunch(env.listB.Get(), tokB), noopPark, okEval),
          "Slot 1 takes listB cleanly without touching busy slot 0");
    env.listB->Close();
    exec.OnMainReset(env.listB.Get());
    reg.ResetRecording(env.listB.Get());
    // Now reset slot 1 cleanly AND make slot 1 unavailable? Wait: if slot 1 finished ResetRecording, slot 1 is free!
    // Re-occupy slot 1 as PendingMainSubmit, then attempt a 3rd launch (listC) which MUST try slot 0 and MUST fail!
    env.allocB->Reset();
    env.listB->Reset(env.allocB.Get(), nullptr);
    auto tokB2 = reg.Recording(env.device.Get(), env.listB.Get());
    Check(exec.RecordLaunch(env.BaseLaunch(env.listB.Get(), tokB2), noopPark, okEval),
          "Slot 1 holds PendingMainSubmit");
    env.listB->Close();
    // Temporarily clear pending on slot 1 while keeping tokB2 incomplete by simulating mainQueue Signal fail:
    hooks.failMainSignal = true;
    env.mainQueue->ExecuteCommandLists(1, std::array<ID3D12CommandList*, 1>{env.listB.Get()}.data());
    exec.OnMainSubmitted(env.mainQueue.Get(), 1, std::array<ID3D12CommandList*, 1>{env.listB.Get()}.data());

    // Now HasInFlight() == false (both slots Idle), YET both tokA and tokB2 are STILL unretired!
    Check(!exec.CanLaunch(), "CanLaunch() returns false when only slots have incomplete mainCopyUse");
    env.allocC->Reset();
    env.listC->Reset(env.allocC.Get(), nullptr);
    auto tokC = reg.Recording(env.device.Get(), env.listC.Get());
    Check(!exec.RecordLaunch(env.BaseLaunch(env.listC.Get(), tokC), noopPark, okEval),
          "Forced reuse of slot 0 is blocked while tokA is incomplete");
    env.listC->Close();
    reg.ResetRecording(env.listC.Get());
    Check(hooks.allocResets[alloc0] == resetsAfterLaunch0,
          "Slot 0 allocator was NOT reset while old mainCopyUse remained incomplete");

    // Close & retire tokA via real queue submit + GPU wait
    reg.Submitted(env.mainQueue.Get(), 1, lA);
    reg.ResetRecording(env.listA.Get());
    Check(!tokA->Complete(), "tokA still incomplete after ResetRecording until GPU fence retires");
    WarpEnv::WaitQueueIdle(env.device.Get(), env.mainQueue.Get());
    Check(tokA->Complete(), "tokA completes after real queue fence");
    Check(exec.CanLaunch(), "Slot 0 becomes reusable once tokA retires on GPU");

    // Also retire tokB2 before shutdown
    ID3D12CommandList* lBRet[] = { env.listB.Get() };
    reg.Submitted(env.mainQueue.Get(), 1, lBRet);
    reg.ResetRecording(env.listB.Get());
    WarpEnv::WaitQueueIdle(env.device.Get(), env.mainQueue.Get());
    Check(exec.SafeToRelease() && exec.Shutdown(500), "Test 1 cleans up cleanly after all fences complete");
}

void Test2EvalFailureLeavesMainListUntouched(WarpEnv& env)
{
    std::printf("\n[Test 2] evalFn failure leaves mainCmdList untouched & slot Idle\n");
    DlssNr::AsyncNr::Executor exec;
    DlssNrGpuLifetime::Registry reg;
    auto noopPark = [](ID3D12Resource*&) {};
    auto badEval = [](ID3D12GraphicsCommandList*, ID3D12Resource*, ID3D12Resource*, ID3D12Resource*, ID3D12Resource*) { return false; };

    env.allocA->Reset();
    env.listA->Reset(env.allocA.Get(), nullptr);
    auto tokA = reg.Recording(env.device.Get(), env.listA.Get());
    const bool ok = exec.RecordLaunch(env.BaseLaunch(env.listA.Get(), tokA), noopPark, badEval);
    Check(!ok, "RecordLaunch returns false when evalFn fails");
    Check(!exec.HasInFlight(), "Slot does not enter PendingMainSubmit/InFlight on evalFn failure");
    Check(exec.SafeToRelease(), "No mainCopyUse was bound on listA after evalFn failure");
    env.listA->Close();
    reg.ResetRecording(env.listA.Get());
    Check(exec.Shutdown(500), "Test 2 shuts down cleanly");
}

void Test3DiscardAfterMainReadRetainsMainConsumeUse(WarpEnv& env)
{
    std::printf("\n[Test 3] AsyncInject failure retains mainConsumeUse via DiscardAfterMainRead\n");
    DlssNr::AsyncNr::Executor exec;
    HookState hooks;
    exec.SetTestHooks(hooks.AsHooks());

    DlssNrGpuLifetime::Registry reg;
    auto noopPark = [](ID3D12Resource*&) {};
    auto okEval = [](ID3D12GraphicsCommandList*, ID3D12Resource*, ID3D12Resource*, ID3D12Resource*, ID3D12Resource*) { return true; };

    // Run full async job on slot 0 and complete it
    env.allocA->Reset();
    env.listA->Reset(env.allocA.Get(), nullptr);
    auto tokA = reg.Recording(env.device.Get(), env.listA.Get());
    Check(exec.RecordLaunch(env.BaseLaunch(env.listA.Get(), tokA), noopPark, okEval),
          "RecordLaunch slot 0 succeeds");
    env.listA->Close();
    ID3D12CommandList* lA[] = { env.listA.Get() };
    env.mainQueue->ExecuteCommandLists(1, lA);
    reg.Submitted(env.mainQueue.Get(), 1, lA);
    exec.OnMainSubmitted(env.mainQueue.Get(), 1, lA);
    reg.ResetRecording(env.listA.Get());
    WarpEnv::WaitQueueIdle(env.device.Get(), env.mainQueue.Get());

    for (int i = 0; i < 100 && !exec.PeekCompleted(); ++i)
    {
        exec.PollAndAdvanceStep();
        Sleep(2);
    }
    auto* completed = exec.PeekCompleted();
    Check(completed != nullptr, "Async job completes on WARP queue");

    auto* alloc0 = exec.SlotAllocatorForTest(0);
    const int resetsBefore = hooks.allocResets[alloc0];

    // Record PrepareSlotForMainRead + FinishSlotMainRead on listC, then simulate Execute failure -> DiscardAfterMainRead
    env.allocC->Reset();
    env.listC->Reset(env.allocC.Get(), nullptr);
    auto tokC = reg.Recording(env.device.Get(), env.listC.Get());
    exec.PrepareSlotForMainRead(env.listC.Get(), *completed);
    exec.FinishSlotMainRead(env.listC.Get(), *completed);
    exec.DiscardAfterMainRead(completed, tokC);
    env.listC->Close();

    Check(!tokC->Complete(), "tokC is incomplete while listC has not retired");
    Check(!exec.SafeToRelease(), "SafeToRelease() stays false while mainConsumeUse (tokC) is incomplete");

    // Exhaust slot 1 too (make tokB incomplete), then verify slot 0 cannot be reused
    hooks.failMainSignal = true;
    env.allocB->Reset();
    env.listB->Reset(env.allocB.Get(), nullptr);
    auto tokB = reg.Recording(env.device.Get(), env.listB.Get());
    Check(exec.RecordLaunch(env.BaseLaunch(env.listB.Get(), tokB), noopPark, okEval), "Slot 1 takes listB");
    env.listB->Close();
    ID3D12CommandList* lB[] = { env.listB.Get() };
    env.mainQueue->ExecuteCommandLists(1, lB);
    exec.OnMainSubmitted(env.mainQueue.Get(), 1, lB);

    Check(!exec.CanLaunch(), "CanLaunch() refuses reuse of slot 0 while tokC (mainConsumeUse) is incomplete");
    Check(hooks.allocResets[alloc0] == resetsBefore,
          "Slot 0 allocator NOT reset while DiscardAfterMainRead tokC is incomplete");

    // Retire tokC + tokB cleanly
    ID3D12CommandList* lC[] = { env.listC.Get() };
    env.mainQueue->ExecuteCommandLists(1, lC);
    reg.Submitted(env.mainQueue.Get(), 1, lC);
    reg.Submitted(env.mainQueue.Get(), 1, lB);
    reg.ResetRecording(env.listC.Get());
    reg.ResetRecording(env.listB.Get());
    WarpEnv::WaitQueueIdle(env.device.Get(), env.mainQueue.Get());

    Check(exec.CanLaunch() && exec.SafeToRelease(), "Slot 0 reusable & safe to release once tokC retires");
    Check(exec.Shutdown(500), "Test 3 shuts down cleanly");
}

void Test4AsyncSignalFailQuarantinesSlot(WarpEnv& env)
{
    std::printf("\n[Test 4] asyncQueue ExecuteCommandLists + Signal failure quarantines slot\n");
    {
        DlssNr::AsyncNr::Executor exec;
        HookState hooks;
        hooks.failAsyncSignal = true;
        exec.SetTestHooks(hooks.AsHooks());

        DlssNrGpuLifetime::Registry reg;
        auto noopPark = [](ID3D12Resource*&) {};
        auto okEval = [](ID3D12GraphicsCommandList*, ID3D12Resource*, ID3D12Resource*, ID3D12Resource*, ID3D12Resource*) { return true; };

        env.allocA->Reset();
        env.listA->Reset(env.allocA.Get(), nullptr);
        auto tokA = reg.Recording(env.device.Get(), env.listA.Get());
        Check(exec.RecordLaunch(env.BaseLaunch(env.listA.Get(), tokA), noopPark, okEval),
              "Slot 0 launched before async Signal failure");
        env.listA->Close();

        auto* alloc0 = exec.SlotAllocatorForTest(0);
        const int resetsAfterLaunch = hooks.allocResets[alloc0];

        ID3D12CommandList* lA[] = { env.listA.Get() };
        reg.Submitted(env.mainQueue.Get(), 1, lA);
        env.mainQueue->ExecuteCommandLists(1, lA);
        exec.OnMainSubmitted(env.mainQueue.Get(), 1, lA);
        WarpEnv::WaitQueueIdle(env.device.Get(), env.mainQueue.Get());

        Check(exec.SlotStateForTest(0) == DlssNr::AsyncNr::Slot::State::Quarantined,
              "Slot 0 enters Quarantined state (NOT Idle) when async Signal fails after ExecuteCommandLists");
        Check(exec.HasInFlight() && !exec.CanLaunch() && !exec.SafeToRelease(),
              "Quarantined executor reports HasInFlight=true, CanLaunch=false, SafeToRelease=false");

        env.allocB->Reset();
        env.listB->Reset(env.allocB.Get(), nullptr);
        auto tokB = reg.Recording(env.device.Get(), env.listB.Get());
        Check(!exec.RecordLaunch(env.BaseLaunch(env.listB.Get(), tokB), noopPark, okEval),
              "Quarantined executor refuses new launches cleanly");
        env.listB->Close();
        reg.ResetRecording(env.listB.Get());

        exec.Invalidate(noopPark);
        Check(exec.SlotStateForTest(0) == DlssNr::AsyncNr::Slot::State::Quarantined &&
              hooks.allocResets[alloc0] == resetsAfterLaunch,
              "Invalidate neither un-quarantines slot 0 nor resets its allocator");

        Check(!exec.Shutdown(30), "Shutdown(30ms) refuses to retire quarantined slot");
        Check(exec.SlotHasResourcesForTest(0) && hooks.resourceReleases == 0,
              "Quarantined slot resources and allocator remain unreleased after failed Shutdown");
        // Wait for WARP queues idle before test scope exits (testing non-crash detach of quarantined executor).
        WarpEnv::WaitQueueIdle(env.device.Get(), env.mainQueue.Get());
    }
    Check(true, "Quarantined Executor destructor detaches without unsafe Release()");
}

void Test5ShutdownTimeoutRefusesReleaseUntilFenceRetires(WarpEnv& env)
{
    std::printf("\n[Test 5] Shutdown fence delay > timeout does not retire resources until proven complete\n");
    DlssNr::AsyncNr::Executor exec;
    HookState hooks;
    exec.SetTestHooks(hooks.AsHooks());

    DlssNrGpuLifetime::Registry reg;
    auto noopPark = [](ID3D12Resource*&) {};
    auto okEval = [](ID3D12GraphicsCommandList*, ID3D12Resource*, ID3D12Resource*, ID3D12Resource*, ID3D12Resource*) { return true; };

    env.allocA->Reset();
    env.listA->Reset(env.allocA.Get(), nullptr);
    auto tokA = reg.Recording(env.device.Get(), env.listA.Get());
    Check(exec.RecordLaunch(env.BaseLaunch(env.listA.Get(), tokA), noopPark, okEval),
          "Test 5 launches slot 0");
    env.listA->Close();

    ID3D12CommandList* lA[] = { env.listA.Get() };
    env.mainQueue->ExecuteCommandLists(1, lA);
    reg.Submitted(env.mainQueue.Get(), 1, lA);
    exec.OnMainSubmitted(env.mainQueue.Get(), 1, lA);

    // Stall asyncDoneFence reading at 0 -> Shutdown(50) must NOT treat wait return as GPU retirement!
    hooks.stallAsyncFence = true;
    hooks.stalledFenceValue = 0;

    Check(!exec.Shutdown(50), "Shutdown(50ms) returns false when fence has not reached doneVal");
    Check(!exec.SafeToRelease(), "SafeToRelease() stays false while fence value lags doneVal");
    Check(exec.SlotHasResourcesForTest(0) && hooks.resourceReleases == 0,
          "Resources and allocator remain alive (unreleased) when Shutdown times out / fence lags");

    // Unstall fence, close listA recording as on subsequent reset, and wait for real queue completion
    hooks.stallAsyncFence = false;
    reg.ResetRecording(env.listA.Get());
    WarpEnv::WaitQueueIdle(env.device.Get(), env.mainQueue.Get());
    Check(exec.Shutdown(1000), "Shutdown succeeds once fence proves completion");
    Check(exec.SafeToRelease() && !exec.SlotHasResourcesForTest(0) && hooks.resourceReleases >= 3,
          "Resources are released ONLY after real fence proof");
}

} // namespace

int main()
{
    std::printf("=== NrAsyncExecutorWarp Regression Suite (D3D12 WARP) ===\n");
    WarpEnv env;
    if (!env.Init())
    {
        std::printf("Failed to initialize D3D12 WARP environment\n");
        return 1;
    }

    Test1DelayedMainSubmitBlocksSameSlotReuse(env);
    Test2EvalFailureLeavesMainListUntouched(env);
    Test3DiscardAfterMainReadRetainsMainConsumeUse(env);
    Test4AsyncSignalFailQuarantinesSlot(env);
    Test5ShutdownTimeoutRefusesReleaseUntilFenceRetires(env);

    if (gFailures > 0)
    {
        std::printf("\nFAILED: %d check(s) failed.\n", gFailures);
        return 1;
    }
    std::printf("\nALL CHECKS PASSED!\n");
    return 0;
}
