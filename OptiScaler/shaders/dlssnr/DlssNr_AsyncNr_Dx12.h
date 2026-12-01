// SPDX-License-Identifier: GPL-3.0-or-later
// Decoupled Async-NR D3D12 Queue Executor (Phase 3).
// Executes nvngx_dlssnr on a dedicated secondary D3D12 DIRECT queue so the main
// Present queue never stalls synchronously waiting for NR neural inference.
// Strict real-GPU-fence retirement and zero-CPU-wait submit-time cross-queue sync.
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <cstring>

#include "NrGpuExecutionLifetime.h"
#include <runtime/PrivateGraphicsScope.h>

#ifndef DLSSNR_ASYNC_NO_LOGGER
#include <logger.h>
#else
#ifndef LOG_INFO
#define LOG_INFO(...) ((void)0)
#endif
#ifndef LOG_WARN
#define LOG_WARN(...) ((void)0)
#endif
#endif

namespace DlssNr::AsyncNr
{

struct StatsSnapshot
{
    bool available = false;
    bool inFlight = false;
    bool hasCompleted = false;
    bool quarantined = false;
    uint64_t launched = 0;
    uint64_t injected = 0;
    uint64_t reprojected = 0;
    uint64_t discarded = 0;
    double avgStride = 0.0;
};

struct TestHooks
{
    void (*onAllocatorReset)(ID3D12CommandAllocator* allocator, void* ctx) noexcept = nullptr;
    void (*onResourceRelease)(ID3D12Resource* resource, void* ctx) noexcept = nullptr;
    HRESULT (*overrideAsyncSignal)(ID3D12CommandQueue* queue, ID3D12Fence* fence, uint64_t val, void* ctx) noexcept = nullptr;
    HRESULT (*overrideMainSignal)(ID3D12CommandQueue* queue, ID3D12Fence* fence, uint64_t val, void* ctx) noexcept = nullptr;
    bool (*overrideFenceValue)(ID3D12Fence* fence, uint64_t& outValue, void* ctx) noexcept = nullptr;
    void* ctx = nullptr;
};

struct Slot
{
    enum class State
    {
        Idle = 0,
        PendingMainSubmit,
        InFlight,
        Completed,
        Quarantined
    };

    Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator;
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> cmdList;
    ID3D12Resource* snapProxy = nullptr;   // Resting state: COMMON
    ID3D12Resource* snapMotion = nullptr;  // Resting state: COMMON
    ID3D12Resource* snapDepth = nullptr;   // Resting state: COMMON
    ID3D12Resource* asyncOutput = nullptr; // Resting state: COMMON

    uint32_t proxyW = 0, proxyH = 0;
    DXGI_FORMAT proxyFormat = DXGI_FORMAT_UNKNOWN;
    uint32_t motionW = 0, motionH = 0;
    DXGI_FORMAT motionFormat = DXGI_FORMAT_UNKNOWN;
    uint32_t depthW = 0, depthH = 0;
    DXGI_FORMAT depthFormat = DXGI_FORMAT_UNKNOWN;
    uint32_t outputW = 0, outputH = 0;
    DXGI_FORMAT outputFormat = DXGI_FORMAT_UNKNOWN;

    ID3D12CommandList* pendingMainCmdList = nullptr;
    ID3D12CommandQueue* expectedMainQueue = nullptr;
    DlssNrGpuLifetime::Use mainCopyUse;
    DlssNrGpuLifetime::Use mainConsumeUse;

    uint64_t generation = 0;
    uint64_t contractHash = 0;
    uint64_t inputReadyValue = 0;
    uint64_t doneFenceValue = 0;
    uint32_t stepsElapsed = 0;
    uint32_t modelWidth = 0;
    uint32_t modelHeight = 0;
    float jitterX = 0.0f;
    float jitterY = 0.0f;
    bool subRes = false;
    State state = State::Idle;
};

struct LaunchParams
{
    ID3D12Device* device = nullptr;
    ID3D12GraphicsCommandList* mainCmdList = nullptr;
    ID3D12CommandList* realMainCmdList = nullptr;
    ID3D12CommandQueue* expectedMainQueue = nullptr;
    DlssNrGpuLifetime::Use mainRecording;

    ID3D12Resource* srcProxy = nullptr;  // Current state NPSR
    ID3D12Resource* srcMotion = nullptr; // Current state NPSR
    ID3D12Resource* srcDepth = nullptr;  // Optional, current state NPSR

    uint32_t modelWidth = 0;
    uint32_t modelHeight = 0;
    DXGI_FORMAT modelFormat = DXGI_FORMAT_UNKNOWN;
    uint32_t motionBaseX = 0;
    uint32_t motionBaseY = 0;
    uint32_t evalMotionW = 0;
    uint32_t evalMotionH = 0;
    uint32_t depthBaseX = 0;
    uint32_t depthBaseY = 0;
    uint32_t evalDepthW = 0;
    uint32_t evalDepthH = 0;
    float mvScaleX = 1.0f;
    float mvScaleY = 1.0f;
    float jitterX = 0.0f;
    float jitterY = 0.0f;
    bool subRes = false;
    uint64_t contractHash = 0;
};

class Executor
{
  public:
    static constexpr uint32_t kSlotCount = 2;

    ~Executor()
    {
        if (!Shutdown(2000))
            DetachUnprovenObjects();
    }

    void SetTestHooks(const TestHooks& hooks) noexcept { hooks_ = hooks; }

    template <class ParkFn>
    bool EnsureDevice(ID3D12Device* device, const ParkFn& park)
    {
        if (!device)
            return false;
        if (device_ == device && asyncQueue_ && inputReadyFence_ && asyncDoneFence_)
            return !failed_ && !quarantined_;
        if (device_ != nullptr && device_ != device)
        {
            if (!Shutdown(2000))
            {
                failed_ = true;
                return false;
            }
        }
        if (failed_ || quarantined_)
            return false;

        D3D12_COMMAND_QUEUE_DESC qDesc {};
        qDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        qDesc.Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL;
        qDesc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
        PrivateGraphics::Scope privateScope;
        if (FAILED(device->CreateCommandQueue(&qDesc, IID_PPV_ARGS(&asyncQueue_))) ||
            FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&inputReadyFence_))) ||
            FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&asyncDoneFence_))))
        {
            LOG_WARN("DLSS-NR Async: failed to create dedicated async queue/fences; using sync NR");
            ReleaseAllInternal(park);
            failed_ = true;
            return false;
        }
        asyncQueue_->SetName(L"OptiScaler_AsyncNR_Queue");
        device_ = device;
        nextInputReadyValue_ = 0;
        nextDoneFenceValue_ = 0;
        stepsSinceLastLaunch_ = 0;
        hasLaunchedOnce_ = false;
        LOG_INFO("DLSS-NR Async: dedicated D3D12 background queue initialized");
        return true;
    }

    // Must be called every frame from the NR render path (under g_nrMutex).
    // Performs ONLY non-blocking fence checks; zero CPU waits.
    void PollAndAdvanceStep() noexcept
    {
        PollFenceOnly();
        for (auto& s : slots_)
        {
            if (s.state == Slot::State::InFlight || s.state == Slot::State::Completed)
                ++s.stepsElapsed;
        }
        if (hasLaunchedOnce_)
            ++stepsSinceLastLaunch_;
    }

    uint32_t StepsSinceLastLaunch() const noexcept
    {
        return hasLaunchedOnce_ ? stepsSinceLastLaunch_ : 0u;
    }

    bool HasInFlight() const noexcept
    {
        if (quarantined_)
            return true;
        for (const auto& s : slots_)
        {
            if (s.state == Slot::State::PendingMainSubmit ||
                s.state == Slot::State::InFlight ||
                s.state == Slot::State::Quarantined)
                return true;
        }
        return false;
    }

    Slot* PeekCompleted() noexcept
    {
        for (auto& s : slots_)
        {
            if (s.state == Slot::State::Completed)
                return &s;
        }
        return nullptr;
    }

    // Discards a Completed slot BEFORE PrepareSlotForMainRead touches it on any command list.
    void DiscardCompleted() noexcept
    {
        for (auto& s : slots_)
        {
            if (s.state == Slot::State::Completed)
            {
                s.state = Slot::State::Idle;
                ++stats_.discarded;
            }
        }
    }

    // Discards a Completed slot AFTER PrepareSlotForMainRead/FinishSlotMainRead recorded main-list barriers.
    // Always retains slot resources on consumeUse so reuse waits for real GPU retirement.
    void DiscardAfterMainRead(Slot* slot, const DlssNrGpuLifetime::Use& consumeUse) noexcept
    {
        if (!slot)
            return;
        if (!consumeUse)
        {
            QuarantineSlot(*slot, "async discard-after-read missing main recording token");
            return;
        }
        if (!consumeUse->Retain(slot->asyncOutput) || !consumeUse->Retain(slot->snapProxy))
        {
            QuarantineSlot(*slot, "async discard-after-read failed to retain main recording");
            return;
        }
        slot->mainConsumeUse = consumeUse;
        slot->state = Slot::State::Idle;
        ++stats_.discarded;
    }

    bool CanLaunch() const noexcept
    {
        if (!asyncQueue_ || !inputReadyFence_ || !asyncDoneFence_ || failed_ || quarantined_ || IsAsyncFenceDeviceLost())
            return false;
        if (HasInFlight())
            return false;
        const uint64_t doneVal = EffectiveCompletedFence();
        for (const auto& s : slots_)
        {
            if (SlotReadyForReuse(s, doneVal))
                return true;
        }
        return false;
    }

    bool SafeToRelease() const noexcept
    {
        if (quarantined_ || IsAsyncFenceDeviceLost())
            return false;
        const uint64_t doneVal = EffectiveCompletedFence();
        if (asyncDoneFence_ && nextDoneFenceValue_ > 0 && doneVal < nextDoneFenceValue_)
            return false;
        for (const auto& s : slots_)
        {
            if (s.state == Slot::State::PendingMainSubmit ||
                s.state == Slot::State::InFlight ||
                s.state == Slot::State::Quarantined)
                return false;
            if (s.doneFenceValue > doneVal)
                return false;
            if (s.mainCopyUse && !s.mainCopyUse->Complete())
                return false;
            if (s.mainConsumeUse && !s.mainConsumeUse->Complete())
                return false;
        }
        return true;
    }

    // Records:
    //  1) Async command list evaluation FIRST into slot.cmdList (leaving mainCmdList untouched if this fails)
    //  2) Retains slot snapshot resources on p.mainRecording BEFORE touching p.mainCmdList
    //  3) Records snapshot copy barriers/regions onto mainCmdList
    template <class ParkFn, class EvalFn>
    bool RecordLaunch(const LaunchParams& p, const ParkFn& park, EvalFn&& evalFn)
    {
        if (!p.device || !p.mainCmdList || !p.srcProxy || !p.srcMotion || !p.mainRecording ||
            p.modelWidth == 0 || p.modelHeight == 0)
            return false;
        if (!EnsureDevice(p.device, park) || HasInFlight())
            return false;

        Slot* chosen = AcquireIdleSlot();
        if (!chosen)
            return false;

        if (!EnsureSlotResources(*chosen, p, park))
            return false;

        // Record & validate async list BEFORE mutating mainCmdList.
        if (hooks_.onAllocatorReset)
            hooks_.onAllocatorReset(chosen->allocator.Get(), hooks_.ctx);
        if (FAILED(chosen->allocator->Reset()) ||
            FAILED(chosen->cmdList->Reset(chosen->allocator.Get(), nullptr)))
            return false;

        ID3D12GraphicsCommandList* const aCmd = chosen->cmdList.Get();
        TransitionBatch(aCmd, { chosen->snapProxy, chosen->snapMotion, chosen->snapDepth },
                        D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        TransitionOne(aCmd, chosen->asyncOutput,
                      D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

        const bool evalOk = evalFn(aCmd, chosen->snapProxy, chosen->snapDepth, chosen->snapMotion, chosen->asyncOutput);

        TransitionBatch(aCmd, { chosen->snapProxy, chosen->snapMotion, chosen->snapDepth },
                        D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COMMON);
        TransitionOne(aCmd, chosen->asyncOutput,
                      D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON);

        const HRESULT closeHr = aCmd->Close();
        if (!evalOk || FAILED(closeHr))
        {
            chosen->state = Slot::State::Idle;
            return false;
        }

        // Bind real main-list ownership BEFORE writing any copy commands onto mainCmdList.
        if (!p.mainRecording->Retain(chosen->snapProxy) ||
            !p.mainRecording->Retain(chosen->snapMotion) ||
            (chosen->snapDepth && !p.mainRecording->Retain(chosen->snapDepth)))
        {
            chosen->state = Slot::State::Idle;
            return false;
        }
        chosen->mainCopyUse = p.mainRecording;

        const auto srcProxyDesc = p.srcProxy->GetDesc();
        const auto srcMotionDesc = p.srcMotion->GetDesc();
        const uint32_t copyProxyW = (std::min)(p.modelWidth, static_cast<uint32_t>(srcProxyDesc.Width));
        const uint32_t copyProxyH = (std::min)(p.modelHeight, srcProxyDesc.Height);

        TransitionBatch(p.mainCmdList,
                        { chosen->snapProxy, chosen->snapMotion, chosen->snapDepth },
                        D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);

        TransitionOne(p.mainCmdList, p.srcProxy, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                      D3D12_RESOURCE_STATE_COPY_SOURCE);
        CopySubresource0Region(p.mainCmdList, chosen->snapProxy, p.srcProxy, copyProxyW, copyProxyH);
        TransitionOne(p.mainCmdList, p.srcProxy, D3D12_RESOURCE_STATE_COPY_SOURCE,
                      D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

        TransitionOne(p.mainCmdList, p.srcMotion, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                      D3D12_RESOURCE_STATE_COPY_SOURCE);
        CopySubresource0Region(p.mainCmdList, chosen->snapMotion, p.srcMotion,
                               static_cast<uint32_t>(srcMotionDesc.Width), srcMotionDesc.Height);
        TransitionOne(p.mainCmdList, p.srcMotion, D3D12_RESOURCE_STATE_COPY_SOURCE,
                      D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

        if (p.srcDepth && chosen->snapDepth)
        {
            const auto srcDepthDesc = p.srcDepth->GetDesc();
            TransitionOne(p.mainCmdList, p.srcDepth, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                          D3D12_RESOURCE_STATE_COPY_SOURCE);
            CopySubresource0Region(p.mainCmdList, chosen->snapDepth, p.srcDepth,
                                   static_cast<uint32_t>(srcDepthDesc.Width), srcDepthDesc.Height);
            TransitionOne(p.mainCmdList, p.srcDepth, D3D12_RESOURCE_STATE_COPY_SOURCE,
                          D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        }

        TransitionBatch(p.mainCmdList,
                        { chosen->snapProxy, chosen->snapMotion, chosen->snapDepth },
                        D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON);

        chosen->pendingMainCmdList = p.realMainCmdList ? p.realMainCmdList : static_cast<ID3D12CommandList*>(p.mainCmdList);
        chosen->expectedMainQueue = p.expectedMainQueue;
        chosen->generation = ++generation_;
        chosen->contractHash = p.contractHash;
        chosen->inputReadyValue = ++nextInputReadyValue_;
        chosen->stepsElapsed = 0;
        chosen->modelWidth = p.modelWidth;
        chosen->modelHeight = p.modelHeight;
        chosen->jitterX = p.jitterX;
        chosen->jitterY = p.jitterY;
        chosen->subRes = p.subRes;
        chosen->state = Slot::State::PendingMainSubmit;

        stepsSinceLastLaunch_ = 0;
        hasLaunchedOnce_ = true;
        return true;
    }

    // Called from FinishedPictureSubmittedReal AFTER realQueue->ExecuteCommandLists(count, lists).
    void OnMainSubmitted(ID3D12CommandQueue* realQueue, UINT count, ID3D12CommandList* const* realLists) noexcept
    {
        if (!realQueue || !realLists || !asyncQueue_ || !inputReadyFence_ || !asyncDoneFence_)
            return;

        for (auto& s : slots_)
        {
            if (s.state != Slot::State::PendingMainSubmit || !s.pendingMainCmdList)
                continue;
            bool matched = false;
            for (UINT i = 0; i < count; ++i)
            {
                if (realLists[i] == s.pendingMainCmdList)
                {
                    matched = true;
                    break;
                }
            }
            if (!matched)
                continue;

            // Even if pre-async submit checks fail, mainCopyUse stays bound on realLists until its fence retires!
            if (s.expectedMainQueue != nullptr && realQueue != s.expectedMainQueue)
            {
                s.pendingMainCmdList = nullptr;
                s.state = Slot::State::Idle;
                continue;
            }

            const HRESULT mainSigHr = hooks_.overrideMainSignal
                ? hooks_.overrideMainSignal(realQueue, inputReadyFence_.Get(), s.inputReadyValue, hooks_.ctx)
                : realQueue->Signal(inputReadyFence_.Get(), s.inputReadyValue);
            if (FAILED(mainSigHr))
            {
                s.pendingMainCmdList = nullptr;
                s.state = Slot::State::Idle;
                continue;
            }

            PrivateGraphics::Scope privateScope;
            if (FAILED(asyncQueue_->Wait(inputReadyFence_.Get(), s.inputReadyValue)))
            {
                s.pendingMainCmdList = nullptr;
                s.state = Slot::State::Idle;
                continue;
            }

            ID3D12CommandList* lists[] = { s.cmdList.Get() };
            asyncQueue_->ExecuteCommandLists(1, lists);
            const uint64_t doneVal = ++nextDoneFenceValue_;
            const HRESULT asyncSigHr = hooks_.overrideAsyncSignal
                ? hooks_.overrideAsyncSignal(asyncQueue_.Get(), asyncDoneFence_.Get(), doneVal, hooks_.ctx)
                : asyncQueue_->Signal(asyncDoneFence_.Get(), doneVal);
            if (FAILED(asyncSigHr))
            {
                // ExecuteCommandLists ALREADY ran on asyncQueue_: never treat the slot as Idle!
                QuarantineSlot(s, "asyncQueue_->Signal failed after ExecuteCommandLists");
                continue;
            }
            s.doneFenceValue = doneVal;
            s.pendingMainCmdList = nullptr;
            s.state = Slot::State::InFlight;
            ++stats_.launched;
        }
    }

    void OnMainReset(ID3D12CommandList* realList) noexcept
    {
        if (!realList)
            return;
        for (auto& s : slots_)
        {
            if (s.state == Slot::State::PendingMainSubmit && s.pendingMainCmdList == realList)
            {
                s.pendingMainCmdList = nullptr;
                // Keep s.mainCopyUse intact: DlssNrGpuLifetime::Token::Complete() alone settles on ResetRecording.
                s.state = Slot::State::Idle;
            }
        }
    }

    static void PrepareSlotForMainRead(ID3D12GraphicsCommandList* cmdList, Slot& slot) noexcept
    {
        TransitionBatch(cmdList, { slot.asyncOutput, slot.snapProxy },
                        D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    }

    static void FinishSlotMainRead(ID3D12GraphicsCommandList* cmdList, Slot& slot) noexcept
    {
        TransitionBatch(cmdList, { slot.asyncOutput, slot.snapProxy },
                        D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COMMON);
    }

    void MarkConsumed(Slot* slot, const DlssNrGpuLifetime::Use& consumeUse) noexcept
    {
        if (!slot)
            return;
        if (!consumeUse)
        {
            QuarantineSlot(*slot, "async MarkConsumed missing main recording token");
            return;
        }
        if (!consumeUse->Retain(slot->asyncOutput) || !consumeUse->Retain(slot->snapProxy))
        {
            QuarantineSlot(*slot, "async MarkConsumed failed to retain main recording");
            return;
        }
        slot->mainConsumeUse = consumeUse;
        slot->state = Slot::State::Idle;
        ++stats_.injected;
        const double stride = static_cast<double>(slot->stepsElapsed);
        stats_.avgStride = (stats_.injected == 1) ? stride : (stats_.avgStride * 0.85 + stride * 0.15);
    }

    void NoteReprojected() noexcept
    {
        ++stats_.reprojected;
    }

    void ResetCadenceOrigin() noexcept
    {
        hasLaunchedOnce_ = false;
        stepsSinceLastLaunch_ = 0;
    }

    template <class ParkFn>
    void Invalidate(const ParkFn& park) noexcept
    {
        minValidGeneration_ = generation_ + 1u;
        hasLaunchedOnce_ = false;
        stepsSinceLastLaunch_ = 0;
        const uint64_t completedVal = EffectiveCompletedFence();
        for (auto& s : slots_)
        {
            if (s.state == Slot::State::Completed || s.state == Slot::State::PendingMainSubmit)
            {
                s.pendingMainCmdList = nullptr;
                s.state = Slot::State::Idle;
            }
            if (SlotReadyForReuse(s, completedVal))
            {
                if constexpr (!std::is_null_pointer_v<std::decay_t<ParkFn>>)
                {
                    if (park)
                    {
                        park(s.snapProxy);
                        park(s.snapMotion);
                        park(s.snapDepth);
                        park(s.asyncOutput);
                        s.proxyW = s.proxyH = 0;
                        s.motionW = s.motionH = 0;
                        s.depthW = s.depthH = 0;
                        s.outputW = s.outputH = 0;
                    }
                }
            }
        }
    }

    // Returns true ONLY when every GPU use and fence has provably retired and resources were released.
    bool Shutdown(uint32_t waitMs = 2000) noexcept
    {
        PollFenceOnly();
        if (!quarantined_ && asyncDoneFence_ && nextDoneFenceValue_ > 0 &&
            EffectiveCompletedFence() < nextDoneFenceValue_ && waitMs > 0)
        {
            HANDLE evt = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            if (evt)
            {
                if (SUCCEEDED(asyncDoneFence_->SetEventOnCompletion(nextDoneFenceValue_, evt)))
                    WaitForSingleObject(evt, waitMs);
                CloseHandle(evt);
            }
            PollFenceOnly();
        }
        if (!SafeToRelease())
        {
            LOG_WARN("DLSS-NR Async: shutdown deferred; GPU completion not proven (quarantined={})", quarantined_);
            return false;
        }
        ReleaseAllInternal([](ID3D12Resource*& r) {
            if (r) { r->Release(); r = nullptr; }
        });
        failed_ = false;
        quarantined_ = false;
        return true;
    }

    StatsSnapshot Stats() const noexcept
    {
        StatsSnapshot s = stats_;
        s.available = (asyncQueue_ != nullptr && !failed_ && !quarantined_);
        s.inFlight = HasInFlight();
        s.quarantined = quarantined_;
        for (const auto& slot : slots_)
            if (slot.state == Slot::State::Completed) s.hasCompleted = true;
        return s;
    }

    Slot::State SlotStateForTest(uint32_t idx) const noexcept
    {
        return idx < kSlotCount ? slots_[idx].state : Slot::State::Idle;
    }

    bool SlotHasResourcesForTest(uint32_t idx) const noexcept
    {
        if (idx >= kSlotCount) return false;
        const auto& s = slots_[idx];
        return s.snapProxy != nullptr || s.snapMotion != nullptr ||
               s.asyncOutput != nullptr || s.allocator != nullptr;
    }

    ID3D12CommandAllocator* SlotAllocatorForTest(uint32_t idx) const noexcept
    {
        return idx < kSlotCount ? slots_[idx].allocator.Get() : nullptr;
    }

  private:
    uint64_t ReadRawAsyncFenceValue() const noexcept
    {
        if (!asyncDoneFence_)
            return 0u;
        uint64_t v = 0u;
        if (hooks_.overrideFenceValue && hooks_.overrideFenceValue(asyncDoneFence_.Get(), v, hooks_.ctx))
            return v;
        return asyncDoneFence_->GetCompletedValue();
    }

    bool IsAsyncFenceDeviceLost() const noexcept
    {
        return asyncDoneFence_ && ReadRawAsyncFenceValue() == UINT64_MAX;
    }

    uint64_t EffectiveCompletedFence() const noexcept
    {
        const uint64_t v = ReadRawAsyncFenceValue();
        return (v == UINT64_MAX) ? 0u : v;
    }

    void PollFenceOnly() noexcept
    {
        if (!asyncDoneFence_)
            return;
        const uint64_t completed = EffectiveCompletedFence();
        for (auto& s : slots_)
        {
            if (s.state == Slot::State::InFlight && completed >= s.doneFenceValue)
            {
                if (s.generation < minValidGeneration_)
                {
                    s.state = Slot::State::Idle;
                    ++stats_.discarded;
                }
                else
                {
                    s.state = Slot::State::Completed;
                }
            }
        }
    }

    static bool SlotReadyForReuse(const Slot& s, uint64_t doneVal) noexcept
    {
        if (s.state != Slot::State::Idle)
            return false;
        if (s.doneFenceValue > doneVal)
            return false;
        if (s.mainCopyUse && !s.mainCopyUse->Complete())
            return false;
        if (s.mainConsumeUse && !s.mainConsumeUse->Complete())
            return false;
        return true;
    }

    void QuarantineSlot(Slot& s, const char* why) noexcept
    {
        (void)why;
        s.pendingMainCmdList = nullptr;
        s.state = Slot::State::Quarantined;
        quarantined_ = true;
        failed_ = true;
        LOG_WARN("DLSS-NR Async: quarantining slot without retirement proof ({})", why);
    }

    void DetachUnprovenObjects() noexcept
    {
        for (auto& s : slots_)
        {
            s.cmdList.Detach();
            s.allocator.Detach();
            s.snapProxy = nullptr;
            s.snapMotion = nullptr;
            s.snapDepth = nullptr;
            s.asyncOutput = nullptr;
            s.pendingMainCmdList = nullptr;
            s.expectedMainQueue = nullptr;
        }
        asyncDoneFence_.Detach();
        inputReadyFence_.Detach();
        asyncQueue_.Detach();
        device_ = nullptr;
    }

    Slot* AcquireIdleSlot() noexcept
    {
        if (quarantined_)
            return nullptr;
        const uint64_t doneVal = EffectiveCompletedFence();
        for (uint32_t n = 0; n < kSlotCount; ++n)
        {
            Slot& s = slots_[(slotCursor_ + n) % kSlotCount];
            if (!SlotReadyForReuse(s, doneVal))
                continue;
            slotCursor_ = (slotCursor_ + n + 1u) % kSlotCount;
            return &s;
        }
        return nullptr;
    }

    static DXGI_FORMAT SafeCopyFormat(DXGI_FORMAT fmt, bool isDepth, D3D12_RESOURCE_FLAGS& outFlags) noexcept
    {
        outFlags = D3D12_RESOURCE_FLAG_NONE;
        if (isDepth)
        {
            switch (fmt)
            {
            case DXGI_FORMAT_D32_FLOAT:
            case DXGI_FORMAT_D16_UNORM:
            case DXGI_FORMAT_D24_UNORM_S8_UINT:
            case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
                outFlags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
                return fmt;
            case DXGI_FORMAT_R32_TYPELESS: return DXGI_FORMAT_R32_FLOAT;
            case DXGI_FORMAT_R16_TYPELESS: return DXGI_FORMAT_R16_UNORM;
            case DXGI_FORMAT_R24G8_TYPELESS: return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
            case DXGI_FORMAT_R32G8X24_TYPELESS: return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
            default: return fmt;
            }
        }
        switch (fmt)
        {
        case DXGI_FORMAT_R32G32_TYPELESS: return DXGI_FORMAT_R32G32_FLOAT;
        case DXGI_FORMAT_R16G16_TYPELESS: return DXGI_FORMAT_R16G16_FLOAT;
        case DXGI_FORMAT_R16G16B16A16_TYPELESS: return DXGI_FORMAT_R16G16B16A16_FLOAT;
        case DXGI_FORMAT_R8G8B8A8_TYPELESS: return DXGI_FORMAT_R8G8B8A8_UNORM;
        default: return fmt;
        }
    }

    template <class ParkFn>
    bool EnsureSlotResources(Slot& s, const LaunchParams& p, const ParkFn& park)
    {
        if (!s.allocator)
        {
            if (FAILED(p.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&s.allocator))) ||
                FAILED(p.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, s.allocator.Get(), nullptr,
                                                   IID_PPV_ARGS(&s.cmdList))))
            {
                s.allocator.Reset();
                s.cmdList.Reset();
                return false;
            }
            s.cmdList->Close();
        }

        auto ensureTex = [&](ID3D12Resource*& res, uint32_t& haveW, uint32_t& haveH, DXGI_FORMAT& haveFmt,
                             uint32_t wantW, uint32_t wantH, DXGI_FORMAT wantFmt, D3D12_RESOURCE_FLAGS flags) -> bool
        {
            if (res && haveW == wantW && haveH == wantH && haveFmt == wantFmt)
                return true;
            if (res)
            {
                if (park) park(res);
                else { res->Release(); res = nullptr; }
            }
            D3D12_HEAP_PROPERTIES heap {};
            heap.Type = D3D12_HEAP_TYPE_DEFAULT;
            D3D12_RESOURCE_DESC desc {};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            desc.Width = wantW;
            desc.Height = wantH;
            desc.DepthOrArraySize = 1;
            desc.MipLevels = 1;
            desc.Format = wantFmt;
            desc.SampleDesc = { 1, 0 };
            desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
            desc.Flags = flags;
            if (FAILED(p.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                         D3D12_RESOURCE_STATE_COMMON, nullptr,
                                                         IID_PPV_ARGS(&res))))
            {
                haveW = haveH = 0;
                haveFmt = DXGI_FORMAT_UNKNOWN;
                return false;
            }
            haveW = wantW;
            haveH = wantH;
            haveFmt = wantFmt;
            return true;
        };

        D3D12_RESOURCE_FLAGS dummyFlags = D3D12_RESOURCE_FLAG_NONE;
        const DXGI_FORMAT proxyFmt = SafeCopyFormat(p.srcProxy->GetDesc().Format, false, dummyFlags);
        const auto mDesc = p.srcMotion->GetDesc();
        const DXGI_FORMAT motionFmt = SafeCopyFormat(mDesc.Format, false, dummyFlags);

        if (!ensureTex(s.snapProxy, s.proxyW, s.proxyH, s.proxyFormat, p.modelWidth, p.modelHeight, proxyFmt,
                       D3D12_RESOURCE_FLAG_NONE) ||
            !ensureTex(s.snapMotion, s.motionW, s.motionH, s.motionFormat, static_cast<uint32_t>(mDesc.Width),
                       mDesc.Height, motionFmt, D3D12_RESOURCE_FLAG_NONE) ||
            !ensureTex(s.asyncOutput, s.outputW, s.outputH, s.outputFormat, p.modelWidth, p.modelHeight, p.modelFormat,
                       D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS))
            return false;

        if (p.srcDepth)
        {
            const auto dDesc = p.srcDepth->GetDesc();
            D3D12_RESOURCE_FLAGS dFlags = D3D12_RESOURCE_FLAG_NONE;
            const DXGI_FORMAT depthFmt = SafeCopyFormat(dDesc.Format, true, dFlags);
            if (!ensureTex(s.snapDepth, s.depthW, s.depthH, s.depthFormat, static_cast<uint32_t>(dDesc.Width),
                           dDesc.Height, depthFmt, dFlags))
                return false;
        }
        else if (s.snapDepth)
        {
            if (park) park(s.snapDepth);
            else { s.snapDepth->Release(); s.snapDepth = nullptr; }
            s.depthW = s.depthH = 0;
            s.depthFormat = DXGI_FORMAT_UNKNOWN;
        }

        return true;
    }

    template <class ParkFn>
    void ReleaseAllInternal(const ParkFn& park) noexcept
    {
        for (auto& s : slots_)
        {
            auto releaseOne = [&](ID3D12Resource*& res)
            {
                if (!res) return;
                if (hooks_.onResourceRelease)
                    hooks_.onResourceRelease(res, hooks_.ctx);
                if (park) park(res);
                else { res->Release(); res = nullptr; }
            };
            releaseOne(s.snapProxy);
            releaseOne(s.snapMotion);
            releaseOne(s.snapDepth);
            releaseOne(s.asyncOutput);
            s.cmdList.Reset();
            s.allocator.Reset();
            s.mainCopyUse.reset();
            s.mainConsumeUse.reset();
            s = {};
        }
        asyncDoneFence_.Reset();
        inputReadyFence_.Reset();
        asyncQueue_.Reset();
        device_ = nullptr;
    }

    static void TransitionOne(ID3D12GraphicsCommandList* cmd, ID3D12Resource* res,
                              D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) noexcept
    {
        if (!res || before == after) return;
        D3D12_RESOURCE_BARRIER b {};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition = { res, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after };
        cmd->ResourceBarrier(1, &b);
    }

    static void TransitionBatch(ID3D12GraphicsCommandList* cmd, std::initializer_list<ID3D12Resource*> list,
                                D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) noexcept
    {
        D3D12_RESOURCE_BARRIER barriers[6] {};
        UINT count = 0;
        for (ID3D12Resource* res : list)
        {
            if (!res || count >= std::size(barriers)) continue;
            barriers[count].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barriers[count].Transition = { res, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after };
            ++count;
        }
        if (count > 0)
            cmd->ResourceBarrier(count, barriers);
    }

    static void CopySubresource0Region(ID3D12GraphicsCommandList* cmd, ID3D12Resource* dst, ID3D12Resource* src,
                                       uint32_t w, uint32_t h) noexcept
    {
        D3D12_TEXTURE_COPY_LOCATION dstLoc {};
        dstLoc.pResource = dst;
        dstLoc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dstLoc.SubresourceIndex = 0;

        D3D12_TEXTURE_COPY_LOCATION srcLoc {};
        srcLoc.pResource = src;
        srcLoc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        srcLoc.SubresourceIndex = 0;

        const D3D12_BOX box { 0, 0, 0, w, h, 1 };
        cmd->CopyTextureRegion(&dstLoc, 0, 0, 0, &srcLoc, &box);
    }

    ID3D12Device* device_ = nullptr;
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> asyncQueue_;
    Microsoft::WRL::ComPtr<ID3D12Fence> inputReadyFence_;
    Microsoft::WRL::ComPtr<ID3D12Fence> asyncDoneFence_;

    std::array<Slot, kSlotCount> slots_ {};
    uint32_t slotCursor_ = 0;
    uint64_t nextInputReadyValue_ = 0;
    uint64_t nextDoneFenceValue_ = 0;
    uint64_t generation_ = 0;
    uint64_t minValidGeneration_ = 1;
    uint32_t stepsSinceLastLaunch_ = 0;
    bool hasLaunchedOnce_ = false;
    bool failed_ = false;
    bool quarantined_ = false;

    StatsSnapshot stats_ {};
    TestHooks hooks_ {};
};

} // namespace DlssNr::AsyncNr
