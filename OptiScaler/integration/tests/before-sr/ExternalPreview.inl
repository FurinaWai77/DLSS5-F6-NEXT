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
        // Re-assert MXAO_DEBUG_VIEW_ENABLE = false on the active stream-20 runtime so PreviewProbe
        // writes R=64 and the depth channel (G=64 for depthA, G=191 for depthB) on both zenless=0/1.
        const auto activeUniform = managedRuntime->find_uniform_variable("MartysMods_MXAO.fx", "MXAO_DEBUG_VIEW_ENABLE");
        Check(activeUniform.handle != 0, "active runtime exposes preview switch");
        const bool previewOff = false;
        managedRuntime->set_uniform_value_bool(activeUniform, &previewOff, 1);
    }
    {
        ComPtr<ID3D12CommandAllocator> setupAlloc, ringAlloc, idleResetAlloc;
        ComPtr<ID3D12GraphicsCommandList> setupList, ringList;
        Hr(host.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&setupAlloc)));
        Hr(host.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, setupAlloc.Get(), nullptr,
                                          IID_PPV_ARGS(&setupList)));
        Hr(setupList->Close());
        Hr(host.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&ringAlloc)));
        Hr(host.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, ringAlloc.Get(), nullptr,
                                          IID_PPV_ARGS(&ringList)));
        Hr(ringList->Close());
        Hr(host.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&idleResetAlloc)));
        (void)State::Blocked(ringList.Get()); // enroll list before first Reset, matching HookLateNrQueue

        const auto makeTex = [&](DXGI_FORMAT fmt) {
            D3D12_HEAP_PROPERTIES heap{}; heap.Type = D3D12_HEAP_TYPE_DEFAULT;
            D3D12_RESOURCE_DESC d{}; d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            d.Width = Width; d.Height = Height; d.DepthOrArraySize = d.MipLevels = d.SampleDesc.Count = 1;
            d.Format = fmt; d.Flags = D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS;
            ComPtr<ID3D12Resource> res;
            Hr(host.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COMMON,
                                                    nullptr, IID_PPV_ARGS(&res)));
            return res;
        };
        const auto colorA = makeTex(DXGI_FORMAT_R8G8B8A8_UNORM);
        const auto colorB = makeTex(DXGI_FORMAT_R8G8B8A8_UNORM);
        const auto depthA = makeTex(DXGI_FORMAT_R32_FLOAT);
        const auto depthB = makeTex(DXGI_FORMAT_R32_FLOAT);
        const auto depthR16 = makeTex(DXGI_FORMAT_R16_UNORM);

        const auto makeUpload = [&](UINT64 bytes) {
            D3D12_HEAP_PROPERTIES heap{}; heap.Type = D3D12_HEAP_TYPE_UPLOAD;
            D3D12_RESOURCE_DESC bd{}; bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            bd.Width = bytes; bd.Height = bd.DepthOrArraySize = bd.MipLevels = bd.SampleDesc.Count = 1;
            bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            ComPtr<ID3D12Resource> buf;
            Hr(host.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ,
                                                    nullptr, IID_PPV_ARGS(&buf)));
            return buf;
        };
        const auto dR16Desc = depthR16->GetDesc();
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT fpR16{};
        UINT64 bytesR16 = 0;
        host.device->GetCopyableFootprints(&dR16Desc, 0, 1, 0, &fpR16, nullptr, nullptr, &bytesR16);
        const auto depthUploadB = makeUpload(UINT64(Height) * host.footprint.Footprint.RowPitch);
        const auto depthUploadR16 = makeUpload(bytesR16);
        {
            unsigned char *mapped = nullptr;
            Hr(host.upload->Map(0, nullptr, reinterpret_cast<void **>(&mapped)));
            for (unsigned y = 0; y < Height; ++y)
                for (unsigned x = 0; x < Width; ++x)
                {
                    auto *p = mapped + y * host.footprint.Footprint.RowPitch + x * 4;
                    p[0] = 128; p[1] = 32; p[2] = 32; p[3] = 255;
                }
            host.upload->Unmap(0, nullptr);

            Hr(host.depthUpload->Map(0, nullptr, reinterpret_cast<void **>(&mapped)));
            const float valA = 0.25f;
            for (unsigned y = 0; y < Height; ++y)
                for (unsigned x = 0; x < Width; ++x)
                    std::memcpy(mapped + y * host.footprint.Footprint.RowPitch + x * 4, &valA, 4);
            host.depthUpload->Unmap(0, nullptr);

            Hr(depthUploadB->Map(0, nullptr, reinterpret_cast<void **>(&mapped)));
            const float valB = 0.75f;
            for (unsigned y = 0; y < Height; ++y)
                for (unsigned x = 0; x < Width; ++x)
                    std::memcpy(mapped + y * host.footprint.Footprint.RowPitch + x * 4, &valB, 4);
            depthUploadB->Unmap(0, nullptr);

            Hr(depthUploadR16->Map(0, nullptr, reinterpret_cast<void **>(&mapped)));
            const uint16_t valR16 = 49151u; // ~0.75 * 65535 -> G = 191
            for (unsigned y = 0; y < Height; ++y)
                for (unsigned x = 0; x < Width; ++x)
                    std::memcpy(mapped + y * fpR16.Footprint.RowPitch + x * 2, &valR16, 2);
            depthUploadR16->Unmap(0, nullptr);
        }

        const auto resetColorsTo128 = [&](bool firstTime) {
            Hr(setupAlloc->Reset());
            Hr(setupList->Reset(setupAlloc.Get(), nullptr));
            D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
            src.pResource = host.upload.Get(); src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            src.PlacedFootprint = host.footprint;
            dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            dst.pResource = colorA.Get(); setupList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
            dst.pResource = colorB.Get(); setupList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
            if (firstTime)
            {
                src.pResource = host.depthUpload.Get();
                src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R32_FLOAT;
                dst.pResource = depthA.Get();
                setupList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);

                src.pResource = depthUploadB.Get();
                dst.pResource = depthB.Get();
                setupList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);

                src.pResource = depthUploadR16.Get();
                src.PlacedFootprint = fpR16;
                dst.pResource = depthR16.Get();
                setupList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);

                Downstream::Transition(setupList.Get(), depthA.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                                       D3D12_RESOURCE_STATE_COMMON);
                Downstream::Transition(setupList.Get(), depthB.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                                       D3D12_RESOURCE_STATE_COMMON);
                Downstream::Transition(setupList.Get(), depthR16.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                                       D3D12_RESOURCE_STATE_COMMON);
            }
            Downstream::Transition(setupList.Get(), colorA.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                                   D3D12_RESOURCE_STATE_COMMON);
            Downstream::Transition(setupList.Get(), colorB.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                                   D3D12_RESOURCE_STATE_COMMON);
            Hr(setupList->Close());
            ID3D12CommandList *sl[]{setupList.Get()};
            host.queue->ExecuteCommandLists(1, sl);
            Hr(host.queue->Signal(host.done.Get(), ++host.serial));
            Wait(host.done.Get(), host.serial);
        };
        const auto checkRg = [&](ID3D12Resource *tex, unsigned expectedR, unsigned expectedG, const char *msg) {
            Hr(setupAlloc->Reset());
            Hr(setupList->Reset(setupAlloc.Get(), nullptr));
            D3D12_TEXTURE_COPY_LOCATION src{tex, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
            D3D12_TEXTURE_COPY_LOCATION dst{};
            dst.pResource = host.readback.Get(); dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            dst.PlacedFootprint = host.footprint;
            setupList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
            Downstream::Transition(setupList.Get(), tex, D3D12_RESOURCE_STATE_COPY_SOURCE,
                                   D3D12_RESOURCE_STATE_COMMON);
            Hr(setupList->Close());
            ID3D12CommandList *sl[]{setupList.Get()};
            host.queue->ExecuteCommandLists(1, sl);
            Hr(host.queue->Signal(host.done.Get(), ++host.serial));
            Wait(host.done.Get(), host.serial);
            unsigned char *mapped = nullptr;
            Hr(host.readback->Map(0, nullptr, reinterpret_cast<void **>(&mapped)));
            bool ok = true;
            unsigned badR = 0, badG = 0, badB = 0, badA = 0;
            for (unsigned y = 0; y < Height && ok; ++y)
                for (unsigned x = 0; x < Width && ok; ++x)
                {
                    const auto *p = mapped + y * host.footprint.Footprint.RowPitch + x * 4;
                    if (p[0] != expectedR || p[1] != expectedG)
                    {
                        ok = false;
                        badR = p[0]; badG = p[1]; badB = p[2]; badA = p[3];
                    }
                }
            host.readback->Unmap(0, nullptr);
            if (!ok)
                std::printf("checkRg mismatch: got=(%u,%u,%u,%u) expected=(%u,%u) [%s]\n",
                            badR, badG, badB, badA, expectedR, expectedG, msg);
            Check(ok, msg);
        };

        resetColorsTo128(true);

        // Record A (colorA + R32_FLOAT depthA) on host.list, submit, and leave host.list un-reset.
        host.Begin();
        Downstream::Transition(host.list.Get(), colorA.Get(), D3D12_RESOURCE_STATE_COMMON,
                               D3D12_RESOURCE_STATE_COPY_SOURCE);
        Downstream::Transition(host.list.Get(), depthA.Get(), D3D12_RESOURCE_STATE_COMMON,
                               D3D12_RESOURCE_STATE_COPY_SOURCE);
        const HoYoShade::ExternalSrInput ringInputA{colorA.Get(), depthA.Get(), 0, 0, 0, 0, Width, Height, true, false, 20};
        const bool wroteRingA = HoYoShade::RecordExternalBeforeSr(host.list.Get(), ringInputA);
        const auto ringStatusA = HoYoShade::ReadStatus().latest;
        Downstream::Transition(host.list.Get(), colorA.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE,
                               D3D12_RESOURCE_STATE_COMMON);
        Downstream::Transition(host.list.Get(), depthA.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE,
                               D3D12_RESOURCE_STATE_COMMON);
        host.Submit();
        if (!wroteRingA || ringStatusA.techniques != 1 || !ringStatusA.depthBound)
            std::printf("ringA wrote=%d reason=%s tech=%llu depth=%d\n",
                        wroteRingA, HoYoShade::Text(ringStatusA.reason), ringStatusA.techniques, ringStatusA.depthBound);
        Check(wroteRingA && ringStatusA.techniques == 1 && ringStatusA.depthBound,
              "first ring list records and submits external effects with R32_FLOAT depth");
        checkRg(colorA.Get(), 64, 64, "initial list A execution writes depthA (G=64) to colorA");

        const HoYoShade::ExternalSrInput ringInputR16{colorB.Get(), depthR16.Get(), 0, 0, 0, 0, Width, Height, true, false, 20};
        const HoYoShade::ExternalSrInput ringInputB{colorB.Get(), depthB.Get(), 0, 0, 0, 0, Width, Height, true, false, 20};
        const auto recordB = [&](const HoYoShade::ExternalSrInput &input) {
            Hr(ringAlloc->Reset());
            Hr(ringList->Reset(ringAlloc.Get(), nullptr));
            State::ResetNative(ringList.Get(), nullptr);
            Downstream::Transition(ringList.Get(), input.color, D3D12_RESOURCE_STATE_COMMON,
                                   D3D12_RESOURCE_STATE_COPY_SOURCE);
            Downstream::Transition(ringList.Get(), input.depth, D3D12_RESOURCE_STATE_COMMON,
                                   D3D12_RESOURCE_STATE_COPY_SOURCE);
            const bool wrote = HoYoShade::RecordExternalBeforeSr(ringList.Get(), input);
            const auto status = HoYoShade::ReadStatus().latest;
            Downstream::Transition(ringList.Get(), input.color, D3D12_RESOURCE_STATE_COPY_SOURCE,
                                   D3D12_RESOURCE_STATE_COMMON);
            Downstream::Transition(ringList.Get(), input.depth, D3D12_RESOURCE_STATE_COPY_SOURCE,
                                   D3D12_RESOURCE_STATE_COMMON);
            Hr(ringList->Close());
            return std::pair{wrote, status};
        };
        const auto submitB = [&](bool recorded) {
            ID3D12CommandList *lists[]{ringList.Get()};
            auto sub = HoYoShade::ExternalBatch::Submissions().Begin(host.queue.Get(), 1, lists);
            Check(bool(sub) == recorded, "B is tracked only if effects were recorded");
            host.queue->ExecuteCommandLists(1, lists);
            if (sub) sub.Submitted(host.queue.Get());
            Hr(host.queue->Signal(host.done.Get(), ++host.serial));
            Wait(host.done.Get(), host.serial);
        };
        const auto refused = [](const auto &result) {
            return !result.first && result.second.reason == Reason::EffectBatchPending;
        };
        const auto verifyB = [&](const auto &result, const char *message) {
            const auto &[wrote, status] = result;
            if (!wrote || status.techniques != 1 || !status.depthBound)
                std::printf("ringB wrote=%d reason=%s tech=%llu depth=%d\n",
                            wrote, HoYoShade::Text(status.reason), status.techniques, status.depthBound);
            Check(wrote && status.techniques == 1 && status.depthBound, message);
        };
        Check(refused(recordB(ringInputR16)), "changing depth format cannot replace a GPU-idle replayable recording");
        Check(refused(recordB(ringInputB)), "matching depth format cannot replace a GPU-idle replayable recording");
        submitB(false);
        checkRg(colorB.Get(), 128, 32, "host submission proceeds without rejected B effects");

        resetColorsTo128(false);
        ComPtr<ID3D12CommandQueue> queue2;
        const D3D12_COMMAND_QUEUE_DESC q2Desc{};
        Hr(host.device->CreateCommandQueue(&q2Desc, IID_PPV_ARGS(&queue2)));
        ComPtr<ID3D12Fence> done2, replayGate;
        Hr(host.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&done2)));
        Hr(host.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&replayGate)));
        ID3D12CommandList *listsA[]{host.list.Get()};
        auto replay = HoYoShade::ExternalBatch::Submissions().Begin(queue2.Get(), 1, listsA);
        Check(replay.Count() == 1, "second queue observes a legal replay of A");
        Hr(queue2->Wait(replayGate.Get(), 1));
        queue2->ExecuteCommandLists(1, listsA);
        replay.Submitted(queue2.Get());
        Hr(queue2->Signal(done2.Get(), 1));
        Hr(host.list->Reset(idleResetAlloc.Get(), nullptr));
        State::ResetNative(host.list.Get(), nullptr);
        Hr(host.list->Close());
        const bool pending = !replay.Complete();
        const auto whilePending = recordB(ringInputB);
        Hr(replayGate->Signal(1));
        Wait(done2.Get(), 1);
        Check(pending && refused(whilePending) && replay.Complete(),
              "Reset cannot admit B before the replay queue completes");
        checkRg(colorA.Get(), 64, 64, "cross-queue replay preserves the original A depth and output");
        checkRg(colorB.Get(), 128, 32, "pending replay leaves B input unfiltered");
        verifyB(recordB(ringInputB), "matching format succeeds after A fully retires");
        submitB(true);
        checkRg(colorB.Get(), 64, 191, "post-retirement B uses its own depth and output");

        resetColorsTo128(false);
        verifyB(recordB(ringInputR16), "R16_UNORM depth format switch succeeds once B resets and retires");
        submitB(true);
        checkRg(colorB.Get(), 64, 191, "post-reset R16_UNORM execution writes depthR16 (G=191) to colorB");

        Hr(ringAlloc->Reset());
        Hr(ringList->Reset(ringAlloc.Get(), nullptr));
        State::ResetNative(ringList.Get(), nullptr);
        Hr(ringList->Close());
    }
    std::printf("PASS real-core preview zenless=%d alternating_pending=%u recovery_scratch=%u writes=%u checks=%u\n",
                zenless, alternating, probes, writes, checks);
}

void CheckZenlessExternalRing(Host &host, unsigned slots, bool realMxao)
{
    using HoYoShade::Reason;
    namespace State = HoYoShade::ExternalState;
    Check(HoYoShade::ExternalIdentity::IsZenlessProcess() && (slots == 2 || slots == 3),
          "ring fixture requires Zenless and an explicit two- or three-slot capacity");
    struct Lane
    {
        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<ID3D12GraphicsCommandList> list;
        ComPtr<ID3D12Resource> color, depth;
        float value;
        unsigned green;
        unsigned char sourceRed;
        bool zeroAmount = false;
    };
    std::array<Lane, 4> lanes{{{ {}, {}, {}, {}, 0.25f, 64, 80 }, { {}, {}, {}, {}, 0.75f, 191, 112 },
                               { {}, {}, {}, {}, 0.50f, 128, 144 }, { {}, {}, {}, {}, 1.00f, 255, 176 }}};
    if (realMxao) lanes[3].value = 0.625f;
    const auto makeTexture = [&](DXGI_FORMAT format) {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        auto desc = host.color->GetDesc();
        desc.Format = format;
        ComPtr<ID3D12Resource> result;
        Hr(host.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&result)));
        return result;
    };
    for (auto &lane : lanes)
    {
        lane.color = makeTexture(DXGI_FORMAT_R8G8B8A8_UNORM);
        lane.depth = makeTexture(DXGI_FORMAT_R32_FLOAT);
        Hr(host.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&lane.allocator)));
        Hr(host.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, lane.allocator.Get(), nullptr,
                                          IID_PPV_ARGS(&lane.list)));
        Hr(lane.list->Close());
        Check(State::Blocked(lane.list.Get()) == Reason::ExternalResetPending, "enroll the real caller list before Reset");
    }
    const auto fill = [&](ID3D12Resource *destination, ID3D12Resource *upload, DXGI_FORMAT format, const void *pixel) {
        unsigned char *mapped = nullptr;
        const D3D12_RANGE noCpuRead{0, 0};
        Hr(upload->Map(0, &noCpuRead, reinterpret_cast<void **>(&mapped)));
        for (unsigned row = 0; row < Height; ++row)
            for (unsigned column = 0; column < Width; ++column)
            {
                const float contrast = 0.125f;
                const bool opposite = realMxao && format == DXGI_FORMAT_R32_FLOAT && ((column < Width/3) != (row < Height/2));
                std::memcpy(mapped + row * host.footprint.Footprint.RowPitch + column * 4, opposite ? &contrast : pixel, 4);
            }
        upload->Unmap(0, nullptr);
        host.Begin();
        D3D12_TEXTURE_COPY_LOCATION source{upload, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        source.PlacedFootprint = host.footprint;
        source.PlacedFootprint.Footprint.Format = format;
        D3D12_TEXTURE_COPY_LOCATION dest{destination, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        host.list->CopyTextureRegion(&dest, 0, 0, 0, &source, nullptr);
        host.Submit();
    };
    const auto seedColor = [&](const Lane &lane) {
        const std::array<unsigned char, 4> color{lane.sourceRed, 32, 32, 255};
        fill(lane.color.Get(), host.upload.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, color.data());
    };
    for (const auto &lane : lanes)
    {
        seedColor(lane);
        fill(lane.depth.Get(), host.depthUpload.Get(), DXGI_FORMAT_R32_FLOAT, &lane.value);
    }
    const auto pixels = [&](const Lane &lane, bool filtered, const char *message) {
        host.Begin();
        D3D12_TEXTURE_COPY_LOCATION source{lane.color.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        D3D12_TEXTURE_COPY_LOCATION dest{host.readback.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        dest.PlacedFootprint = host.footprint;
        host.list->CopyTextureRegion(&dest, 0, 0, 0, &source, nullptr);
        host.Submit();
        if (filtered && realMxao)
        {
            const auto count = host.MxaoDarkenedPixels(lane.sourceRed);
            Check(lane.zeroAmount ? count == 0 : count > 0, message);
            return;
        }
        unsigned char *mapped = nullptr;
        Hr(host.readback->Map(0, nullptr, reinterpret_cast<void **>(&mapped)));
        const std::array<unsigned char, 4> expected{filtered ? static_cast<unsigned char>(64) : lane.sourceRed,
            static_cast<unsigned char>(filtered ? lane.green : 32), filtered ? lane.sourceRed : static_cast<unsigned char>(32), 255};
        bool matches = true;
        for (unsigned row = 0; row < Height && matches; ++row)
            for (unsigned column = 0; column < Width && matches; ++column)
            {
                const auto *pixel = mapped + row * host.footprint.Footprint.RowPitch + column * 4;
                if (!(matches = std::memcmp(pixel, expected.data(), expected.size()) == 0))
                    std::printf("%s: (%u,%u,%u,%u) != (%u,%u,%u,%u)\n", message, pixel[0], pixel[1], pixel[2],
                                pixel[3], expected[0], expected[1], expected[2], expected[3]);
            }
        host.readback->Unmap(0, nullptr);
        Check(matches, message);
    };
    const auto record = [&](Lane &lane) {
        if (realMxao) (void)HoYoShade::Editor::Read();
        Hr(lane.allocator->Reset());
        Hr(lane.list->Reset(lane.allocator.Get(), nullptr));
        State::ResetNative(lane.list.Get(), nullptr);
        for (auto *input : {lane.color.Get(), lane.depth.Get()})
            Downstream::Transition(lane.list.Get(), input, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
        Check(!State::Blocked(lane.list.Get()) && State::InputReadState(lane.list.Get(), lane.color.Get()) &&
                  State::InputReadState(lane.list.Get(), lane.depth.Get()), "ring list supplies valid input and binding state");
        const bool wrote = HoYoShade::RecordExternalBeforeSr(lane.list.Get(),
            {lane.color.Get(), lane.depth.Get(), 0, 0, 0, 0, Width, Height, true, false, 31});
        const auto status = HoYoShade::ReadStatus().latest;
        for (auto *input : {lane.color.Get(), lane.depth.Get()})
            Downstream::Transition(lane.list.Get(), input, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
        Hr(lane.list->Close());
        return std::pair{wrote, status};
    };
    const auto submit = [&](Lane &lane, ID3D12CommandQueue *queue, ID3D12Fence *done, UINT64 value, bool tracked) {
        ID3D12CommandList *commands[]{lane.list.Get()};
        auto submission = HoYoShade::ExternalBatch::Submissions().Begin(queue, 1, commands);
        Check(submission.Count() == (tracked ? 1u : 0u), "only recorded effects have a submission receipt");
        queue->ExecuteCommandLists(1, commands);
        if (submission) submission.Submitted(queue);
        Hr(queue->Signal(done, value));
        return submission;
    };
    const auto execute = [&](Lane &lane, bool tracked) {
        submit(lane, host.queue.Get(), host.done.Get(), ++host.serial, tracked);
        Wait(host.done.Get(), host.serial);
    };
    const auto write = [&](Lane &lane, const char *message, bool allowWarmup) {
        const auto deadline = GetTickCount64() + 30000;
        do
        {
            const auto [wrote, status] = record(lane);
            if (wrote)
            {
                Check(status.techniques == (realMxao ? 2 : 1) && status.depthBound &&
                          status.submission == HoYoShade::SubmissionState::RecordedOrUncertain, message);
                execute(lane, true);
                pixels(lane, true, message);
                return;
            }
            if (allowWarmup && realMxao && status.reason == Reason::EffectInputsPending &&
                status.submission == HoYoShade::SubmissionState::RecordedOrUncertain)
            {
                execute(lane, true);
                continue;
            }
            if (!allowWarmup || (status.reason != Reason::SelectionPending && status.reason != Reason::NoRuntime) ||
                status.submission != HoYoShade::SubmissionState::Untouched)
            {
                std::printf("%s: reason=%s techniques=%llu depth=%d\n", message, HoYoShade::Text(status.reason),
                            status.techniques, status.depthBound);
                Check(false, message);
            }
            execute(lane, false);
            Sleep(5);
        } while (GetTickCount64() < deadline);
        Check(false, message);
    };
    const auto refused = [](const auto &result) {
        return !result.first && result.second.reason == Reason::EffectBatchPending && !result.second.techniques &&
               result.second.submission == HoYoShade::SubmissionState::Untouched;
    };

    write(lanes[0], "A produces current-frame pixels", true);
    if (realMxao) {
        const auto deadline = GetTickCount64() + 30000;
        do {
            seedColor(lanes[0]);
            write(lanes[0], "primary keeps writing while the two private catalogs initialize", false);
            Sleep(5);
        } while (dx12Inits < slots && GetTickCount64() < deadline);
        Check(dx12Inits == slots, "private runtimes start before the first contended input");
    }
    write(lanes[1], "B produces current-frame pixels while A remains replayable", true);
    if (slots == 3)
        write(lanes[2], "C produces current-frame pixels while A and B remain replayable", true);
    Check(dx12Inits == slots && liveRuntimes == slots, "all requested D3D12 runtimes coexist in the pinned core");
    auto &fallback = lanes[slots];
    Check(refused(record(fallback)), "all slots replayable: filter declines without recording even after GPU completion");
    execute(fallback, false);
    pixels(fallback, false, "full ring leaves all caller input pixels intact");
    for (unsigned index = 0; index < slots; ++index)
        seedColor(lanes[index]);
    for (unsigned index = slots; index-- > 0;)
    {
        execute(lanes[index], true);
        pixels(lanes[index], true, "replay after later recordings reads its original depth, not another slot's pixels");
    }

    ComPtr<ID3D12CommandQueue> replayQueue;
    ComPtr<ID3D12Fence> replayGate, replayDone;
    ComPtr<ID3D12CommandAllocator> freshAllocator;
    const D3D12_COMMAND_QUEUE_DESC queueDesc{};
    Hr(host.device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&replayQueue)));
    Hr(host.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&replayGate)));
    Hr(host.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&replayDone)));
    Hr(host.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&freshAllocator)));
    seedColor(lanes[0]);
    Hr(replayQueue->Wait(replayGate.Get(), 1));
    try
    {
        auto replay = submit(lanes[0], replayQueue.Get(), replayDone.Get(), 1, true);
        Hr(lanes[0].list->Reset(freshAllocator.Get(), nullptr));
        State::ResetNative(lanes[0].list.Get(), nullptr);
        Hr(lanes[0].list->Close());
        Check(refused(record(fallback)) && !replay.Complete(),
              "Reset does not free a ring slot while its replay on another queue is still in flight");
        execute(fallback, false);
        pixels(fallback, false, "fallback caller queue makes independent progress while the replay queue is gated");
        Check(replayDone->GetCompletedValue() == 0, "fallback progress does not depend on opening the replay gate");
        Hr(replayGate->Signal(1));
        Wait(replayDone.Get(), 1);
        Check(replay.Complete(), "Reset plus actual replay-queue tail retires exactly that recording");
    }
    catch (...)
    {
        replayGate->Signal(1);
        throw;
    }
    pixels(lanes[0], true, "gated cross-queue replay still writes A's original pixels");
    write(fallback, "first retired slot is recovered while the other recordings remain replayable", false);
    for (unsigned index = 1; index < slots; ++index)
    {
        seedColor(lanes[index]);
        execute(lanes[index], true);
        pixels(lanes[index], true, "reusing A's slot did not overwrite a still replayable recording");
    }
    constexpr unsigned rounds = 3;
    for (unsigned frame = 0; frame < rounds * slots; ++frame)
    {
        auto &lane = lanes[1 + frame % slots];
        lane.value = lane.value <= 0.5f ? 0.75f : 0.25f;
        lane.green = lane.value <= 0.5f ? 64 : 191;
        ++lane.sourceRed;
        seedColor(lane);
        fill(lane.depth.Get(), host.depthUpload.Get(), DXGI_FORMAT_R32_FLOAT, &lane.value);
        write(lane, "each alternating frame writes its new color and depth while the other lists remain replayable", false);
    }
    Check(dx12Inits == slots && liveRuntimes == slots, "steady-state rotation reuses the original runtime set");
    if (realMxao)
    {
        namespace Editor = HoYoShade::Editor;
        const auto edit = [&](const char* name, Editor::Value value) {
            const auto status = Editor::Read();
            Check(status.view && Editor::Request({Editor::Action::Set, status.view->lifetime, status.view->topology,
                "MartysMods_MXAO.fx", name, {}, std::move(value)}), "queue a real primary editor change");
        };
        const auto reloads = allRuntimeReloads;
        edit("SHADING_RATE", std::vector<int32_t>{1});
        seedColor(fallback);
        write(fallback, "half-rate remains available on primary", true);
        Check(Editor::Read().result == Editor::Result::Applied && refused(record(lanes[1])), "half-rate history never rotates onto a sibling");
        execute(lanes[1], false);
        edit("SHADING_RATE", std::vector<int32_t>{0});
        seedColor(fallback);
        write(fallback, "resume spatial MXAO on primary", true);
        edit("MXAO_SSAO_AMOUNT", std::vector<float>{0.0f});
        fallback.zeroAmount = true;
        seedColor(fallback);
        write(fallback, "confirmed zero AO on primary", true);
        if (slots == 3) {
            seedColor(lanes[2]);
            execute(lanes[2], true);
            pixels(lanes[2], true, "still-executable pre-edit sibling retains its old AO amount");
        }
        lanes[1].zeroAmount = true;
        seedColor(lanes[1]);
        write(lanes[1], "retired sibling renders confirmed editor revision with zero AO on first use", false);
        edit("MXAO_DEBUG_VIEW_ENABLE", std::vector<uint8_t>{1});
        for (unsigned frame = 0; frame <= 7; ++frame) {
            seedColor(fallback);
            const auto [wrote, status] = record(fallback);
            Check(status.techniques == 2 && status.depthBound && (frame == 7 ? wrote :
                !wrote && status.reason == Reason::ExternalPreviewProbe), "debug activation requires seven executed probes");
            execute(fallback, true);
        }
        edit("MXAO_SSAO_AMOUNT", std::vector<float>{1.0f});
        seedColor(fallback);
        const auto [wrote, preview] = record(fallback);
        Check(wrote && preview.techniques == 2 && preview.depthBound, "editing a slider keeps qualified preview writing on the first frame");
        execute(fallback, true);
        Check(allRuntimeReloads == reloads, "confirmed uniform edits do not recompile any runtime");
    }
    for (unsigned index = 1; index <= slots; ++index)
    {
        auto &lane = lanes[index];
        Hr(lane.allocator->Reset());
        Hr(lane.list->Reset(lane.allocator.Get(), nullptr));
        State::ResetNative(lane.list.Get(), nullptr);
        Hr(lane.list->Close());
    }
    HoYoShade::RetirePhysicalOutput(31);
    Hr(host.device->GetDeviceRemovedReason());
    if (host.info) {
        host.info->ClearRetrievalFilter();
        const auto messages = host.info->GetNumStoredMessagesAllowedByRetrievalFilter();
        for (UINT64 index = 0; index < messages; ++index)
        {
            SIZE_T bytes = 0;
            Hr(host.info->GetMessage(index, nullptr, &bytes));
            std::vector<unsigned char> data(bytes);
            auto *message = reinterpret_cast<D3D12_MESSAGE *>(data.data());
            Hr(host.info->GetMessage(index, message, &bytes));
            if (message->Severity <= D3D12_MESSAGE_SEVERITY_ERROR)
                std::fprintf(stderr, "D3D12 validation: %s\n", message->pDescription);
            Check(message->Severity > D3D12_MESSAGE_SEVERITY_ERROR, "no D3D12 validation error during ring execution");
        }
    }
    std::printf("PASS Zenless real-core ring slots=%u consecutive=%u checks=%u\n", slots, rounds * slots, checks);
}
