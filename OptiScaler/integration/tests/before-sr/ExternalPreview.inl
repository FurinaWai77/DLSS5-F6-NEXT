void CheckIndirectSignatures(Host &host, bool zenless)
{
    namespace Signatures = HoYoShade::IndirectSignature;
    namespace State = HoYoShade::ExternalState;
    Downstream downstream(host);
    D3D12_INDIRECT_ARGUMENT_DESC draw{D3D12_INDIRECT_ARGUMENT_TYPE_DRAW};
    D3D12_INDIRECT_ARGUMENT_DESC stateful[]{ {D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT}, draw };
    stateful[0].Constant = {0, 0, 1};
    const auto signature = [&](bool withBindings) {
        const D3D12_COMMAND_SIGNATURE_DESC desc{static_cast<UINT>(sizeof(D3D12_DRAW_ARGUMENTS) +
                                              (withBindings ? sizeof(UINT) : 0)),
                                              withBindings ? 2u : 1u, withBindings ? stateful : &draw};
        ComPtr<ID3D12CommandSignature> result;
        Hr(host.device->CreateCommandSignature(&desc, withBindings ? downstream.gfx.Get() : nullptr,
                                                IID_PPV_ARGS(&result)));
        return result;
    };
    const auto unmarked = signature(false);
    Check(Signatures::Install(host.device.Get()) == zenless, "only the Zenless executable attaches slot 41");
    const auto action = signature(false);
    const auto binding = signature(true);
    Check(Signatures::Get(action.Get()) == (zenless ? Signatures::Kind::ActionOnly : Signatures::Kind::Unknown),
          "actual CreateCommandSignature marks a pure draw only in Zenless");
    Check(State::Blocked(host.list.Get()) == HoYoShade::Reason::ExternalResetPending, "indirect still requires Reset");
    const auto execute = [&](ID3D12CommandSignature *sig, bool withBindings, bool allowed) {
        const D3D12_DRAW_ARGUMENTS args{3, 1, 0, 0};
        void *memory = nullptr;
        Hr(host.upload->Map(0, nullptr, &memory));
        const std::array<UINT, 2> constants{23, 0};
        std::memcpy(memory, constants.data(), sizeof(constants));
        const auto offset = withBindings ? sizeof(UINT) : 0;
        std::memcpy(static_cast<unsigned char *>(memory) + offset, &args, sizeof(args));
        host.upload->Unmap(0, nullptr);
        host.Begin();
        downstream.Bind(host, 0);
        Check(!State::Blocked(host.list.Get()), "observed Reset clears prior slot 59 rejection");
        host.list->ExecuteIndirect(sig, 1, host.upload.Get(), 0, nullptr, 0);
        unsigned slot = 0;
        const auto blocked = State::Blocked(host.list.Get(), &slot);
        Check(allowed ? !blocked : blocked == HoYoShade::Reason::ExternalBindingsUnknown && slot == Signatures::ExecuteSlot,
              "actual ExecuteIndirect slot 59 preserves only positively marked action-only snapshots");
        host.Submit();
    };
    execute(action.Get(), false, zenless);
    execute(unmarked.Get(), false, false);
    Check(Signatures::Get(binding.Get()) == (zenless ? Signatures::Kind::ChangesBindings : Signatures::Kind::Unknown),
          "root-constant draw is not action-only");
    execute(binding.Get(), true, false);
    Check(Signatures::Uninstall(), "detach slot 41");
    const auto detached = signature(false);
    Check(Signatures::Get(detached.Get()) == Signatures::Kind::Unknown, "post-detach creations are unmarked");
    if (zenless)
    {
        Check(Signatures::Install(host.device.Get()), "reattach slot 41");
        Check(Signatures::Get(signature(false).Get()) == Signatures::Kind::ActionOnly, "reattached slot 41 emits tags");
        Check(Signatures::Uninstall(), "detach again");
    }
    State::Unhook();
    Check(State::Blocked(host.list.Get()) == HoYoShade::Reason::ExternalResetPending, "reattached slot 59 requires fresh Reset");
    std::printf("PASS native signature attach/execute/detach zenless=%d\n", zenless);
}

void CheckExternalPreview(Host &host, bool zenless)
{
    CheckIndirectSignatures(host, zenless);
    using HoYoShade::Reason;
    namespace State = HoYoShade::ExternalState;
    enum class Interrupt { None, Pending, Binding, Abandon };
    ComPtr<ID3D12CommandAllocator> pendingAllocator;
    ComPtr<ID3D12GraphicsCommandList> pendingList;
    ComPtr<ID3D12Fence> pendingGate;
    UINT64 gateValue = 0;
    if (zenless)
    {
        Hr(host.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&pendingAllocator)));
        Hr(host.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, pendingAllocator.Get(), nullptr,
                                           IID_PPV_ARGS(&pendingList)));
        Hr(pendingList->Close());
        Check(State::Blocked(pendingList.Get()) == Reason::ExternalResetPending, "enroll the second real list");
        Hr(host.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&pendingGate)));
    }
    const auto step = [&](bool knownColor, Interrupt interrupt = Interrupt::None, uint64_t stream = 19) {
        host.Upload(true, true);
        auto *depth = host.depth[0].Get();
        const auto colorState = knownColor ? D3D12_RESOURCE_STATE_COPY_SOURCE : D3D12_RESOURCE_STATE_COPY_DEST;
        if (knownColor)
            Downstream::Transition(host.list.Get(), host.color.Get(), D3D12_RESOURCE_STATE_COPY_DEST, colorState);
        Downstream::Transition(host.list.Get(), depth, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
        const HoYoShade::ExternalSrInput input{host.color.Get(), depth, 0, 0, 0, 0, Width, Height, true, false, stream};
        if (interrupt == Interrupt::Binding)
        {
            host.list->SetPredication(host.upload.Get(), 0, D3D12_PREDICATION_OP_EQUAL_ZERO);
            unsigned slot = 0;
            Check(State::Blocked(host.list.Get(), &slot) == Reason::ExternalBindingsUnknown && slot == 55,
                  "a real predicated binding blocks restoration");
        }
        const bool wroteBack = HoYoShade::RecordExternalBeforeSr(host.list.Get(), input);
        const auto status = HoYoShade::ReadStatus().latest;
        if (interrupt == Interrupt::Abandon)
        {
            Hr(host.list->Close());
            host.Begin();
            Hr(host.list->Close());
            return std::tuple{wroteBack, status};
        }
        if (interrupt == Interrupt::Binding)
            host.list->SetPredication(nullptr, 0, D3D12_PREDICATION_OP_EQUAL_ZERO);
        if (!knownColor)
            Downstream::Transition(host.list.Get(), host.color.Get(), colorState, D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION src{host.color.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        D3D12_TEXTURE_COPY_LOCATION dst{host.readback.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        dst.PlacedFootprint = host.footprint;
        host.list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        if (interrupt == Interrupt::Pending && (wroteBack || status.reason == Reason::ExternalPreviewProbe))
        {
            Hr(pendingAllocator->Reset());
            Hr(pendingList->Reset(pendingAllocator.Get(), nullptr));
            State::ResetNative(pendingList.Get(), nullptr);
            Downstream::Transition(pendingList.Get(), input.color, D3D12_RESOURCE_STATE_COMMON,
                                   D3D12_RESOURCE_STATE_COPY_SOURCE);
            Downstream::Transition(pendingList.Get(), input.depth, D3D12_RESOURCE_STATE_COMMON,
                                   D3D12_RESOURCE_STATE_COPY_SOURCE);
            Check(!State::Blocked(pendingList.Get()) && State::InputReadState(pendingList.Get(), input.color) &&
                      State::InputReadState(pendingList.Get(), input.depth),
                  "pending attempt supplies a restorable second list and valid color/depth evidence");
            Hr(host.queue->Wait(pendingGate.Get(), ++gateValue));
            host.Submit(false);
            const auto completion = host.done->GetCompletedValue();
            const bool changed = HoYoShade::RecordExternalBeforeSr(pendingList.Get(), input);
            const auto pending = HoYoShade::ReadStatus().latest;
            Hr(pendingGate->Signal(gateValue));
            Wait(host.done.Get(), host.serial);
            Hr(pendingList->Close());
            Check(completion != UINT64_MAX && completion < host.serial && !changed &&
                      pending.reason == Reason::EffectBatchPending && !pending.techniques &&
                      pending.submission == HoYoShade::SubmissionState::Untouched,
                  "real caller queue fence blocks the otherwise valid alternating attempt");
        }
        else
            host.Submit();
        return std::tuple{wroteBack, status};
    };
    const auto readStep = [&](bool knownColor, Interrupt interrupt = Interrupt::None, uint64_t stream = 19) {
        const auto [wroteBack, status] = step(knownColor, interrupt, stream);
        return std::tuple{wroteBack, status, host.ReadPixels()};
    };
    const auto checkProbe = [&](const auto &result) {
        const auto &[wroteBack, status, red] = result;
        Check(zenless && !wroteBack && status.reason == Reason::ExternalPreviewProbe && status.techniques == 1 &&
                  status.depthBound && status.submission == HoYoShade::SubmissionState::RecordedOrUncertain &&
                  red == host.red, "a witnessed preview recording leaves caller input intact");
    };
    unsigned alternating = 0;
    if (zenless)
    {
        const auto pendingDeadline = GetTickCount64() + 15000;
        unsigned abandoned = 0;
        while (abandoned < 8 && GetTickCount64() < pendingDeadline)
        {
            const auto [wroteBack, status] = step(true, Interrupt::Abandon);
            Check(!wroteBack, "an unsubmitted preview recording cannot earn writeback");
            if (status.reason == Reason::ExternalPreviewProbe)
                ++abandoned;
            Sleep(5);
        }
        Check(abandoned == 8, "eight scratch recordings discarded before Execute");
        while (alternating < 7 && GetTickCount64() < pendingDeadline)
        {
            const auto result = readStep(true, Interrupt::Pending);
            const auto &[wroteBack, status, red] = result;
            if (wroteBack || status.reason == Reason::ExternalPreviewProbe)
            {
                checkProbe(result);
                ++alternating;
            }
            else
                Check(red == host.red, "unready effects do not write back");
            Sleep(5);
        }
        Check(alternating == 7, "seven executed scratch probes interleaved with real pending attempts");
    }
    unsigned probes = alternating, writes = 0;
    bool sawRetiredTiming = false;
    auto previousReason = Reason::Count;
    const auto deadline = GetTickCount64() + 15000;
    while (writes < 3 && GetTickCount64() < deadline)
    {
        const auto [wroteBack, status, red] = readStep(true);
        if (status.reason != previousReason)
        {
            std::printf("preview state=%s depth=%d techniques=%llu red=%u\n", HoYoShade::Text(status.reason),
                        status.depthBound, status.techniques, red);
            previousReason = status.reason;
        }
        if (status.reason == Reason::ExternalPreviewProbe)
        {
            checkProbe(std::tuple{wroteBack, status, red});
            Check(!HoYoShade::Diagnostics::ReadFilterTiming().sample, "scratch-only preview does not publish a duration");
            ++probes;
        }
        else if (wroteBack)
        {
            Check(probes == (zenless ? 7u : 0u) && red == 191 && status.techniques == 1,
                  "writeback starts after seven retired Zenless probes, even with alternating pending, or immediately elsewhere");
            const auto timing = HoYoShade::Diagnostics::ReadFilterTiming();
            Check(timing.attempt == HoYoShade::Diagnostics::FilterAttempt::EffectsSubmitted,
                  "actual queue submission identifies external effects to the HUD");
            if (!writes)
                Check(!timing.sample, "first external writeback cannot expose a sample while its list remains executable");
            if (timing.sample) {
                Check(timing.sample->frame < status.frame && timing.sample->source.stream == status.stream &&
                      timing.sample->source.consumerQueue == reinterpret_cast<uintptr_t>(host.queue.Get()) &&
                      timing.sample->milliseconds >= 0.0,
                      "HUD gets the retired external frame from the actual caller queue");
                sawRetiredTiming = true;
            }
            ++writes;
        }
        else
            Check(!zenless && red == host.red, "Zenless must recover on consecutive valid attempts after real pending");
        Sleep(5);
    }
    Check(writes == 3, "preview does not stay suppressed after successful recordings");
    Check(sawRetiredTiming, "successive external writebacks publish recent GPU timing");
    if (zenless)
    {
        const auto [wrotePending, pendingStatus, pendingRed] = readStep(true, Interrupt::Pending);
        const auto [wroteNext, nextStatus, nextRed] = readStep(true);
        Check(wrotePending && pendingStatus.techniques == 1 && pendingRed == 191 &&
              wroteNext && nextStatus.techniques == 1 && nextRed == 191,
              "a later pending attempt neither rewrites the blocked frame nor restarts the preview warmup");
    }
    const auto [wroteInvalid, invalid, invalidRed] = readStep(false);
    Check(!wroteInvalid && invalid.reason == Reason::StateUnknown && !invalid.techniques && invalidRed == host.red,
          "ordinary missing color evidence never records or writes back");
    Check(!HoYoShade::Diagnostics::ReadFilterTiming().sample, "skipped external frame does not draw the prior sample");
    const auto [resumed, resumedStatus, resumedRed] = readStep(true);
    Check(resumed && resumedStatus.techniques == 1 && resumedRed == 191, "ordinary invalid input does not reset preview");
    if (zenless)
    {
        const auto [blockedWrite, blocked, blockedRed] = readStep(true, Interrupt::Binding);
        Check(!blockedWrite && blocked.reason == Reason::ExternalBindingsUnknown && !blocked.techniques &&
                  blockedRed == host.red, "a real unrestorable binding interrupts the preview streak");
        for (unsigned afterBlocked = 0; afterBlocked < 7; ++afterBlocked)
            checkProbe(readStep(true));
        const auto [bindingRecovery, bindingStatus, bindingRed] = readStep(true);
        Check(bindingRecovery && bindingStatus.techniques == 1 && bindingRed == 191,
              "writeback recovers after eight consecutive recordings following a blocked binding");
    }
    const auto uniform = managedRuntime->find_uniform_variable("MartysMods_MXAO.fx", "MXAO_DEBUG_VIEW_ENABLE");
    Check(uniform.handle != 0, "preview switch is reflected by the real ReShade core");
    const bool disabled = false;
    managedRuntime->set_uniform_value_bool(uniform, &disabled, 1);
    bool mixedWrite = false;
    const auto toggleDeadline = GetTickCount64() + 5000;
    while (!mixedWrite && GetTickCount64() < toggleDeadline)
    {
        const auto [wroteBack, status, red] = readStep(true);
        Check(status.reason != Reason::ExternalPreviewProbe, "ordinary effects are not delayed by the preview policy");
        if (wroteBack) mixedWrite = red == 64;
        Sleep(5);
    }
    Check(mixedWrite, "normal writeback resumes with the debug switch off");
    Sleep(static_cast<DWORD>(HoYoShade::Diagnostics::FilterSampleIntervalMs));
    const auto [lastWrite, lastStatus, lastRed] = readStep(true);
    Check(lastWrite && lastStatus.techniques == 1 && lastRed == 64, "record a final measured frame before disable");
    HoYoShade::Testing::EnableHost(false);
    Check(!HoYoShade::Diagnostics::ReadFilterTiming().sample, "disable does not publish the pending executable sample");
    HoYoShade::RetirePhysicalOutput(lastStatus.stream);
    HoYoShade::Testing::EnableHost(true);
    unsigned replacementWrites = 0;
    const auto replacementDeadline = GetTickCount64() + 5000;
    while (replacementWrites < 2 && GetTickCount64() < replacementDeadline) {
        const auto [wroteBack, status, red] = readStep(true, Interrupt::None, 20);
        if (wroteBack) {
            const auto view = HoYoShade::Diagnostics::ReadFilterTiming();
            Check(!replacementWrites ? !view.sample : view.sample && view.sample->source.stream == status.stream &&
                  view.sample->source.generation == status.generation, "replacement stream cannot inherit the retired timing");
            ++replacementWrites;
        } else {
            Check(red == host.red, "replacement warmup leaves startup color intact");
        }
        Sleep(5);
    }
    Check(replacementWrites == 2, "disable and retirement do not keep a diagnostic owner on the old runtime");
    {
        ComPtr<ID3D12CommandAllocator> ringAlloc;
        ComPtr<ID3D12GraphicsCommandList> ringList;
        Hr(host.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&ringAlloc)));
        Hr(host.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, ringAlloc.Get(), nullptr,
                                          IID_PPV_ARGS(&ringList)));
        Hr(ringList->Close());
        (void)State::Blocked(ringList.Get()); // enroll list before first Reset, matching HookLateNrQueue

        host.Upload(true, true);
        auto *ringDepth = host.depth[0].Get();
        Downstream::Transition(host.list.Get(), host.color.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                               D3D12_RESOURCE_STATE_COPY_SOURCE);
        Downstream::Transition(host.list.Get(), ringDepth, D3D12_RESOURCE_STATE_COPY_DEST,
                               D3D12_RESOURCE_STATE_COPY_SOURCE);
        const HoYoShade::ExternalSrInput ringInput1{host.color.Get(), ringDepth, 0, 0, 0, 0, Width, Height, true, false, 20};
        const bool wroteRing1 = HoYoShade::RecordExternalBeforeSr(host.list.Get(), ringInput1);
        const auto ringStatus1 = HoYoShade::ReadStatus().latest;
        host.Submit(); // Submitted & GPU-complete, but host.list is NOT Reset() yet!
        Check(wroteRing1 && ringStatus1.techniques == 1, "first ring list records and submits external effects");

        Hr(ringAlloc->Reset());
        Hr(ringList->Reset(ringAlloc.Get(), nullptr));
        State::ResetNative(ringList.Get(), nullptr);
        Downstream::Transition(ringList.Get(), host.color.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE,
                               D3D12_RESOURCE_STATE_COMMON);
        Downstream::Transition(ringList.Get(), host.color.Get(), D3D12_RESOURCE_STATE_COMMON,
                               D3D12_RESOURCE_STATE_COPY_SOURCE);
        Downstream::Transition(ringList.Get(), ringDepth, D3D12_RESOURCE_STATE_COPY_SOURCE,
                               D3D12_RESOURCE_STATE_COMMON);
        Downstream::Transition(ringList.Get(), ringDepth, D3D12_RESOURCE_STATE_COMMON,
                               D3D12_RESOURCE_STATE_COPY_SOURCE);
        const bool wroteRing2 = HoYoShade::RecordExternalBeforeSr(ringList.Get(), ringInput1);
        const auto ringStatus2 = HoYoShade::ReadStatus().latest;
        Hr(ringList->Close());
        ID3D12CommandList *ringLists[] = {ringList.Get()};
        host.queue->ExecuteCommandLists(1, ringLists);
        Hr(host.queue->Signal(host.done.Get(), ++host.serial));
        Wait(host.done.Get(), host.serial);
        if (!wroteRing2 || ringStatus2.techniques != 1)
            std::printf("ring2 wrote=%d reason=%s tech=%llu depth=%d blocked=%d\n",
                        wroteRing2, HoYoShade::Text(ringStatus2.reason), ringStatus2.techniques,
                        ringStatus2.depthBound,
                        HoYoShade::ExternalState::Blocked(ringList.Get()) ? 1 : 0);
        Check(wroteRing2 && ringStatus2.techniques == 1,
              "second command list records immediately after GPU completion without waiting for prior list Reset");

        host.Begin();
        Hr(host.list->Close());
        Hr(ringAlloc->Reset());
        Hr(ringList->Reset(ringAlloc.Get(), nullptr));
        State::ResetNative(ringList.Get(), nullptr);
        Hr(ringList->Close());
    }
    std::printf("PASS real-core preview zenless=%d alternating_pending=%u recovery_scratch=%u writes=%u checks=%u\n",
                zenless, alternating, probes, writes, checks);
}
