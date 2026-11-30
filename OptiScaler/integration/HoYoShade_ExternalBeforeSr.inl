// Included inside HoYoShade, next to the other owned BeforeSR adapters.
namespace
{
using NativeList = ID3D12GraphicsCommandList;
namespace api = reshade::api;
struct ExternalInputs
{
    Microsoft::WRL::ComPtr<ID3D12Resource> color, depth;
};
bool ExternalRect(ID3D12Resource *resource, ID3D12Device *device, UINT x, UINT y, UINT w, UINT h)
{
    if (!resource || !w || !h)
        return false;
    const auto d = resource->GetDesc();
    Microsoft::WRL::ComPtr<ID3D12Device> owner;
    return d.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && d.MipLevels == 1 && d.DepthOrArraySize == 1 &&
           d.SampleDesc.Count == 1 && !d.SampleDesc.Quality && UINT64(x) + w <= d.Width && UINT64(y) + h <= d.Height &&
           SUCCEEDED(resource->GetDevice(IID_PPV_ARGS(&owner))) && owner.Get() == device;
}
void ExternalTransition(NativeList *list, ID3D12Resource *r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to)
{
    if (from == to) return;
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition = {r, 0, from, to};
    list->ResourceBarrier(1, &b);
}
void ExternalCopy(NativeList *list, ID3D12Resource *src, UINT sx, UINT sy, ID3D12Resource *dst, UINT dx, UINT dy,
                  UINT w, UINT h)
{
    D3D12_TEXTURE_COPY_LOCATION source{src, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    D3D12_TEXTURE_COPY_LOCATION dest{dst, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    const D3D12_BOX box{sx, sy, 0, sx + w, sy + h, 1};
    const auto desc = src->GetDesc();
    const bool entire = !sx && !sy && w == desc.Width && h == desc.Height;
    list->CopyTextureRegion(&dest, dx, dy, 0, &source, entire ? nullptr : &box);
}
struct ExternalEffects
{
    const ExternalSrInput &input;
    NativeList *native;
    api::effect_runtime *runtime;
    OwnedRtvBundle &target;
    Depth::Cache *depthCache;
    Selection::Source &selection;
    uint64_t generation;
    Depth::Transform transform;
    D3D12_RESOURCE_STATES colorState, depthState;
    bool depth, warmup;
    uint64_t techniques = 0;
    bool previewProbe = false;
    bool sampleTiming = false;
    static bool Record(api::command_list *list, void *data)
    {
        auto &e = *static_cast<ExternalEffects *>(data);
        const auto &f = e.input;
        if (!list || list->get_native() != Key(e.native))
            return false;
        Selection::RenderScope selected(e.selection, e.runtime, e.generation, list, e.target.linear, e.target.srgb);
        if (!selected.Ready())
            return false;
        auto *work = reinterpret_cast<ID3D12Resource *>(e.target.color.handle);
        constexpr auto src = D3D12_RESOURCE_STATE_COPY_SOURCE, dst = D3D12_RESOURCE_STATE_COPY_DEST;
        constexpr auto rtv = D3D12_RESOURCE_STATE_RENDER_TARGET;
        auto &timing = e.target.gpuTiming;
        if (e.sampleTiming) timing.Stamp(*e.native, Diagnostics::GpuTiming::Input);
        if (e.depth && e.depthCache)
        {
            auto &cache = *e.depthCache;
            auto *copy = reinterpret_cast<ID3D12Resource *>(cache.copy.handle);
            if (!(e.depthState & src)) ExternalTransition(e.native, f.depth, e.depthState, src);
            ExternalTransition(e.native, copy, Depth::ShaderRead, dst);
            ExternalCopy(e.native, f.depth, f.depthX, f.depthY, copy, 0, 0, f.width, f.height);
            ExternalTransition(e.native, copy, dst, Depth::ShaderRead);
            if (!(e.depthState & src)) ExternalTransition(e.native, f.depth, src, e.depthState);
            if (e.transform != Depth::Transform::None)
                cache.RecordTransform(list, cache.srv, e.transform);
        }
        if (!(e.colorState & src)) ExternalTransition(e.native, f.color, e.colorState, src);
        ExternalCopy(e.native, f.color, f.colorX, f.colorY, work, 0, 0, f.width, f.height);
        if (!(e.colorState & src)) ExternalTransition(e.native, f.color, src, e.colorState);
        ExternalTransition(e.native, work, dst, rtv);
        if (e.sampleTiming) timing.Stamp(*e.native, Diagnostics::GpuTiming::Effects);
        try
        {
            e.runtime->render_effects(list, e.target.linear, e.target.srgb);
        }
        catch (...)
        {
            ExternalTransition(e.native, work, rtv, dst);
            throw;
        }
        e.techniques = selected.RecordedTechniques();
        if (!e.techniques || e.warmup || e.previewProbe)
        {
            ExternalTransition(e.native, work, rtv, dst);
            return e.techniques && !e.warmup;
        }
        if (e.sampleTiming) timing.Stamp(*e.native, Diagnostics::GpuTiming::Output);
        ExternalTransition(e.native, work, rtv, src);
        ExternalTransition(e.native, f.color, e.colorState, dst);
        ExternalCopy(e.native, work, 0, 0, f.color, f.colorX, f.colorY, f.width, f.height);
        ExternalTransition(e.native, f.color, dst, e.colorState);
        ExternalTransition(e.native, work, src, dst);
        if (e.sampleTiming) {
            timing.Stamp(*e.native, Diagnostics::GpuTiming::End);
            timing.Resolve(*e.native);
        }
        return true;
    }
};
} // namespace
bool RecordExternalBeforeSr(ID3D12CommandList *source, const ExternalSrInput &f) noexcept
{
    if (!source || !f.stream || !Selected(Stage::BeforeSr))
        return false;
    try
    {
        const auto canonical = ExternalIdentity::Resolve<NativeList>(source);
        auto *list = canonical.Get();
        if (!list || list->GetType() != D3D12_COMMAND_LIST_TYPE_DIRECT)
            return false;
        Microsoft::WRL::ComPtr<ID3D12Device> device;
        if (FAILED(list->GetDevice(IID_PPV_ARGS(&device))) || !device)
            return false;
#ifndef HOYOSHADE_STAGE_TEST
        if (!ResTrack_Dx12::HookLateNrQueue(device.Get()))
            return false;
#endif
        auto &state = Get();
        std::unique_lock lock(state.executionMutex);
        if (stageActive || inCallback || ownedOperation)
            return false;
        PrivateGraphics::Scope privateGraphics;
        OwnedOperation owned;
        struct StageGuard
        {
            StageGuard()
            {
                stageActive = true;
            }
            ~StageGuard()
            {
                stageActive = false;
            }
        } stage;
        auto &status = state.latestStage;
        const bool continuous = status.filterTimingTracked;
        const auto now = GetTickCount64();
        CollectExternalFilterTiming(state, now);
        state.latestExternalFilterUse.reset();
        status = {};
        status.known = true;
        status.stage = Stage::BeforeSr;
        status.stream = f.stream;
        status.observedAt = now;
        struct Report
        {
            const LatestStageStatus &status;
            const ExternalSrInput &input;
            unsigned blockingBindingSlot = 0;
            ~Report()
            {
                try
                {
                    static Diagnostics::ChangeReports<std::pair<Reason, unsigned>> changes;
                    const auto report = changes.Next({status.reason, blockingBindingSlot}, GetTickCount64());
                    if (report.emit)
                        LOG_INFO("HoYoShade external BeforeSR status={} observation={} stream={} depth_bound={} "
                                 "techniques={} color_format={} depth_format={} blocking_binding_slot={}",
                                 Text(status.reason), report.count, status.stream, status.depthBound,
                                 status.techniques, input.color ? unsigned(input.color->GetDesc().Format) : 0,
                                 input.depth ? unsigned(input.depth->GetDesc().Format) : 0, blockingBindingSlot);
                }
                catch (...)
                {
                }
            }
        } report{status, f};
        if (!state.accepted.load(std::memory_order_acquire) || !state.soleRuntime.load() || !state.api.recordExternalList)
        {
            status.reason = Reason::NoRuntime;
            return false;
        }
        status.reason = Reason::DeviceMismatch;
        if (!ExternalRect(f.color, device.Get(), f.colorX, f.colorY, f.width, f.height))
            return false;
        const auto d = f.color->GetDesc();
        const auto formats = ColorContract::ExternalNgxSource(d.Format);
        if (!formats)
        {
            status.reason = Reason::UnsupportedFormat;
            return false;
        }
        ColorEndpoint extent;
        extent.width = f.width;
        extent.height = f.height;
        extent.stage = Stage::BeforeSr;
        status.reason = Reason::NoRuntime;
        if (!EnsureNativeBinding(f.stream, device.Get(), nullptr, d, {}, extent, {}, nullptr, true, &formats))
            return false;
        status.generation = state.ownedBinding.generation;
        state.filterTiming.BeginSource({f.stream, status.generation, 0, state.appliedSettings.load(std::memory_order_acquire)}, continuous);
        status.filterTimingTracked = true;
        unsigned blockingBindingSlot = 0;
        const auto blocked = ExternalState::Blocked(list, &blockingBindingSlot);
        if (blocked)
            state.ResetExternalPreview();
        const auto noteBackpressure = [&](OwnedRuntime::Status result) {
            if (result == OwnedRuntime::Status::Busy || result == OwnedRuntime::Status::GpuPending)
                status.reason = Reason::EffectBatchPending;
            else
                state.ResetExternalPreview();
        };
        OwnedRuntime::Lease lease;
        OwnedRuntime::TryCollect();
        auto acquired = OwnedRuntime::AcquireForRender(state.ownedBinding, state.coreModule, state.api, lease);
        if (acquired == OwnedRuntime::Status::GpuPending)
        {
            const auto bindingCopy = state.ownedBinding;
            const auto waitStart = std::chrono::steady_clock::now();
            lock.unlock();
            const auto waited = OwnedRuntime::WaitForExternalGpuIdle(bindingCopy, 16);
            const auto waitMs = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - waitStart).count();
            if (waited != OwnedRuntime::ExternalWaitResult::NoPending)
                PipelineTiming::RecordCpuBlock(PipelineTiming::BlockSource::BeforeSrWait, waitMs);
            lock.lock();
            if (!state.accepted.load(std::memory_order_acquire) || !state.soleRuntime.load() ||
                !state.api.recordExternalList || !Selected(Stage::BeforeSr) ||
                state.ownedBinding.owner != bindingCopy.owner ||
                state.ownedBinding.generation != bindingCopy.generation ||
                state.ownedBinding.device != bindingCopy.device ||
                state.ownedBinding.width != bindingCopy.width ||
                state.ownedBinding.height != bindingCopy.height ||
                state.ownedBinding.format != bindingCopy.format ||
                !ExternalRect(f.color, device.Get(), f.colorX, f.colorY, f.width, f.height))
            {
                status.reason = Reason::NoRuntime;
                return false;
            }
            status.known = true;
            status.stage = Stage::BeforeSr;
            status.stream = f.stream;
            status.generation = state.ownedBinding.generation;
            status.observedAt = GetTickCount64();
            status.reason = Reason::NoRuntime;
            OwnedRuntime::TryCollect();
            acquired = OwnedRuntime::AcquireForRender(state.ownedBinding, state.coreModule, state.api, lease);
        }
        if (acquired != OwnedRuntime::Status::Ready)
        {
            noteBackpressure(acquired);
            return false;
        }
        CollectExternalFilterTiming(state, GetTickCount64());
        struct Submit
        {
            OwnedRuntime::Lease &lease;
            ~Submit()
            {
                OwnedRuntime::Completion privateTail;
                lease.Submit(privateTail);
            }
        } submit{lease};
        if (const auto begun = lease.BeginFrame(); begun != OwnedRuntime::Status::Ready)
        {
            noteBackpressure(begun);
            return false;
        }
        auto *runtime = lease.Runtime();
        auto *sdk = lease.Device();
        const auto gen = lease.Generation();
        auto &selection = state.soleSelection;
        status.reason = Reason::SelectionPending;
        const auto edit = state.editor.OnRender(runtime, state.api, gen);
        if (edit != Editor::RenderChange::None)
        {
            state.ResetExternalPreview();
            Selection::InvalidateNatural(selection, false);
        }
        if (edit == Editor::RenderChange::Reloading)
            return false;
        Selection::Capture(runtime, state.api, selection, false, gen, Selection::CaptureAccess::SoleRuntime);
        if (selection.capture.reason == Selection::CaptureReason::GlobalDisabled ||
            selection.capture.reason == Selection::CaptureReason::NoEnabledTechniques)
        {
            state.ResetExternalPreview();
            status.reason = Reason::EffectsInactive;
            return false;
        }
        if (!Selection::HasEnabledTechniques(selection) || selection.mappingDirty ||
            selection.boundRuntime != runtime || selection.boundGeneration != gen)
            return false;
        if (blocked)
        {
            status.reason = *blocked;
            report.blockingBindingSlot = blockingBindingSlot;
            return false;
        }
        const auto needs = EffectRequirements::Inspect(selection);
        const auto colorState = ExternalState::InputReadState(list, f.color);
        if (!colorState) { status.reason = Reason::StateUnknown; return false; }
        const auto depthState = ExternalState::InputReadState(list, f.depth);
        if (needs.status != EffectRequirements::Status::Ready)
        {
            status.reason = Reason::EffectOrderInvalid;
            return false;
        }
        const bool hasUnreset = lease.HasUnresetExternals();
        if (state.scratchGeneration != gen || state.scratchRuntime != runtime ||
            state.scratchFormat != formats.working || state.scratchSrgb != formats.srgb ||
            !state.scratch)
        {
            if (hasUnreset)
            {
                status.reason = Reason::EffectBatchPending;
                return false;
            }
            if (state.scratch && state.scratchGeneration == gen && state.scratchRuntime == runtime)
                Depth::Clear(runtime);
            state.scratch.reset();
            state.ResetExternalDepth();
            state.scratchGeneration = gen;
            state.scratchRuntime = runtime;
            state.scratchFormat = formats.working;
            state.scratchSrgb = formats.srgb;
        }
        if (!state.scratch)
        {
            auto target = std::make_unique<OwnedRtvBundle>();
            const auto usage = api::resource_usage::render_target | api::resource_usage::shader_resource |
                               api::resource_usage::copy_source | api::resource_usage::copy_dest;
            if (!sdk->create_resource(
                    api::resource_desc(f.width, f.height, 1, 1, formats.working, 1, api::memory_heap::gpu_only, usage),
                    nullptr, api::resource_usage::copy_dest, &target->color) ||
                !sdk->create_resource_view(target->color, api::resource_usage::render_target,
                                           api::resource_view_desc(formats.linear, 0, 1, 0, 1), &target->linear) ||
                !sdk->create_resource_view(target->color, api::resource_usage::render_target,
                                           api::resource_view_desc(formats.srgb, 0, 1, 0, 1), &target->srgb))
            {
                target->DestroyGpuObjects(sdk);
                return false;
            }
            std::unique_ptr<OwnedRuntime::Resource> resource(std::move(target));
            if (!lease.AdoptResource(resource, state.scratch))
            {
                resource->DestroyGpuObjects(sdk);
                return false;
            }
        }
        auto &target = *static_cast<OwnedRtvBundle *>(state.scratch.get());
        const bool flip = FilterDepthFlipY();
        Depth::Transform transform = Depth::Transform::None;
        std::shared_ptr<OwnedRuntime::Resource> depthOwner;
        Depth::Cache *depthCache = nullptr;
        bool depth = false;
        if (depthState && f.depthDirectionKnown && f.depth != f.color &&
            ExternalRect(f.depth, device.Get(), f.depthX, f.depthY, f.width, f.height))
        {
            const auto desc = f.depth->GetDesc();
            const auto df = desc.Format;
            const auto semantics = Depth::Semantics::InspectDirections(state.soleCompiledDepth, runtime, selection,
                                                                       f.reversed, flip, true, OwnedDepthReloadSerial);
            transform = semantics.transform;
            DXGI_FORMAT storage = df, view = df;
            if (df == DXGI_FORMAT_R32_TYPELESS || df == DXGI_FORMAT_D32_FLOAT)
                storage = view = DXGI_FORMAT_R32_FLOAT;
            else if (df == DXGI_FORMAT_R32G8X24_TYPELESS || df == DXGI_FORMAT_D32_FLOAT_S8X24_UINT || df == DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS)
            {
                storage = DXGI_FORMAT_R32G8X24_TYPELESS;
                view = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
            }
            else if (df == DXGI_FORMAT_R24G8_TYPELESS || df == DXGI_FORMAT_D24_UNORM_S8_UINT || df == DXGI_FORMAT_R24_UNORM_X8_TYPELESS)
            {
                storage = DXGI_FORMAT_R24G8_TYPELESS;
                view = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
            }
            const bool wholeDepth = !f.depthX && !f.depthY && f.width == desc.Width && f.height == desc.Height;
            if (semantics.outcome == Depth::Semantics::Outcome::Ready &&
                (wholeDepth || !(desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)) &&
                Depth::ScalarDepthView(view))
            {
                const bool desiredReversed = f.reversed != Depth::ReversesZ(transform);
                const bool desiredFlipped = flip != Depth::FlipsY(transform);
                bool existingMatches = false;
                api::resource_view existingView{ 0 };
                if (state.externalDepth && state.externalDepthGeneration == gen &&
                    state.externalDepthRuntime == runtime)
                {
                    auto &existing = static_cast<OwnedDepthCacheBundle *>(state.externalDepth.get())->depth;
                    if (!existing.quarantined && existing.device == sdk && existing.srv.handle &&
                        existing.width == f.width && existing.height == f.height &&
                        existing.sourceFormat == storage && existing.typedFormat == view &&
                        (transform == Depth::Transform::None || existing.transformedSrv.handle))
                    {
                        existingMatches = true;
                        existingView = transform == Depth::Transform::None ? existing.srv : existing.transformedSrv;
                        depthOwner = state.externalDepth;
                        depthCache = &existing;
                    }
                }
                if (hasUnreset)
                {
                    // ReShade D3D12 updates DEPTH in a runtime-global GPU descriptor table.
                    // Never change the bound view, cache format, or clear DEPTH while un-reset
                    // replayable recordings still reference the previous descriptor binding.
                    if (!existingMatches || !state.boundExternalDepthActive ||
                        existingView.handle != state.boundExternalDepthView.handle ||
                        desiredReversed != state.boundExternalDepthReversed ||
                        desiredFlipped != state.boundExternalDepthFlipped)
                    {
                        status.reason = Reason::EffectBatchPending;
                        return false;
                    }
                    depth = true;
                }
                else
                {
                    if (!depthOwner)
                    {
                        auto fresh = std::make_unique<OwnedDepthCacheBundle>();
                        if (Depth::PrepareCopy(sdk, runtime, fresh->depth, f.width, f.height, storage, view, transform))
                        {
                            std::unique_ptr<OwnedRuntime::Resource> depthResource(std::move(fresh));
                            std::shared_ptr<OwnedRuntime::Resource> adoptedDepth;
                            if (!lease.AdoptResource(depthResource, adoptedDepth))
                            {
                                depthResource->DestroyGpuObjects(sdk);
                                return false;
                            }
                            state.externalDepth = adoptedDepth;
                            state.externalDepthGeneration = gen;
                            state.externalDepthRuntime = runtime;
                            depthOwner = adoptedDepth;
                            depthCache = &static_cast<OwnedDepthCacheBundle *>(depthOwner.get())->depth;
                        }
                        else
                        {
                            fresh->DestroyGpuObjects(sdk);
                        }
                    }
                    if (depthCache)
                    {
                        const auto boundView = transform == Depth::Transform::None ? depthCache->srv : depthCache->transformedSrv;
                        depth = Depth::BindTexture(runtime, boundView, desiredReversed, desiredFlipped);
                        if (depth)
                        {
                            state.boundExternalDepthActive = true;
                            state.boundExternalDepthView = boundView;
                            state.boundExternalDepthReversed = desiredReversed;
                            state.boundExternalDepthFlipped = desiredFlipped;
                        }
                    }
                }
            }
        }
        if (!depth)
        {
            if (hasUnreset && state.boundExternalDepthActive)
            {
                status.reason = Reason::EffectBatchPending;
                return false;
            }
            if (!hasUnreset)
            {
                Depth::Clear(runtime);
                state.boundExternalDepthActive = false;
                state.boundExternalDepthView = { 0 };
                state.boundExternalDepthReversed = false;
                state.boundExternalDepthFlipped = false;
            }
            depthOwner.reset();
            depthCache = nullptr;
        }
        status.depthBound = depth;
        if (needs.depth && !depth)
        {
            status.reason = Reason::RequiredDepthUnavailable;
            return false;
        }
        auto inputs = std::make_shared<ExternalInputs>();
        inputs->color = f.color;
        if (depth)
            inputs->depth = f.depth;
        const EffectPreparation::Key key{gen,
                                         f.stream,
                                         state.ownedBinding.generation,
                                         selection.snapshots,
                                         needs.launchpadNormals ? OwnedDepthReloadSerial(runtime) : 0,
                                         needs.normalsMode};
        const bool warmup =
            needs.launchpadNormals && !(state.externalWarmup == key && state.externalWarmupUse &&
                                        state.externalWarmupUse->GpuIdle() && state.externalWarmupUse->Executed());
        ExternalEffects effects{f, list, runtime, target, depthCache, selection, gen, transform, *colorState,
                                depthState.value_or(D3D12_RESOURCE_STATE_COMMON), depth, warmup};
        const bool preview = ExternalIdentity::IsZenlessProcess() &&
            std::any_of(selection.techniques.begin(), selection.techniques.end(), [](const auto &technique) {
                return technique.enabled && EffectRequirements::Effect(technique.effect, "MartysMods_MXAO.fx");
            }) && std::any_of(selection.uniforms.begin(), selection.uniforms.end(), [](const auto &uniform) {
                return uniform.name == "MXAO_DEBUG_VIEW_ENABLE" &&
                       EffectRequirements::Effect(uniform.effect, "MartysMods_MXAO.fx") &&
                       uniform.count == 1 && uniform.bools && uniform.bools[0];
            });
        const PreviewCadence::Key previewKey{f.stream, gen, state.appliedSettings.load(std::memory_order_acquire),
                                             preview ? OwnedDepthReloadSerial(runtime) : 0};
        if (preview)
        {
            const auto prior = std::move(state.externalPreviewProbe);
            if (prior && state.externalProbeKey == previewKey && prior->GpuIdle() && prior->Executed())
                state.externalPreviewCadence.Recorded(previewKey);
            effects.previewProbe = state.externalPreviewCadence.ProbeOnly(previewKey);
        }
        else
            state.ResetExternalPreview();
        std::optional<Diagnostics::FilterProbe> probe;
        if (!warmup && !effects.previewProbe) {
            state.filterTiming.BindRuntime({Key(runtime), gen, 0, Selection::Watch(runtime).Read().revision});
            if (!state.externalFilterSample)
                probe = state.filterTiming.Probe(GetTickCount64(), state.externalSourceSequence + 1,
                    Diagnostics::FilterTiming::QueueBinding::CallerAtSubmit);
            effects.sampleTiming = probe && target.gpuTiming.Init(*device.Get());
        }
        struct Call
        {
            CoreApi &api;
            OwnedRuntime::Lease &lease;
            ExternalEffects &effects;
            std::shared_ptr<OwnedRuntime::Resource> scratch;
            std::shared_ptr<OwnedRuntime::Resource> depth;
            std::shared_ptr<ExternalInputs> inputs;
            ExternalBatch::Use use;
        } call{state.api, lease, effects, state.scratch, depthOwner, inputs};
        const bool recorded = ExternalState::WithRestoredState(
            list,
            [](NativeList *native, void *data) {
                auto &c = *static_cast<Call *>(data);
                c.use = c.lease.BeginExternal(native);
                if (!c.use)
                    return false;
                if (!c.use->KeepAlive(c.scratch) || (c.depth && !c.use->KeepAlive(c.depth)) || !c.use->KeepAlive(c.inputs))
                {
                    c.use->Quarantine();
                    return false;
                }
                try
                {
                    return c.api.recordExternalList(c.effects.runtime, native, ExternalEffects::Record, &c.effects);
                }
                catch (...)
                {
                    c.use->Quarantine();
                    return false;
                }
            },
            &call);
        if (call.use && warmup && effects.techniques)
        {
            state.externalWarmupUse = call.use;
            state.externalWarmup = key;
        }
        if (recorded && effects.previewProbe)
        {
            state.externalProbeKey = previewKey;
            state.externalPreviewProbe = call.use;
        }
        else if (preview && !call.use)
            state.ResetExternalPreview();
        const bool applied = recorded && !effects.previewProbe;
        status.reason = warmup ? Reason::EffectInputsPending
                        : !recorded ? Reason::SelectionPending
                        : effects.previewProbe ? Reason::ExternalPreviewProbe
                                               : Reason::ExecutionUnverified;
        status.techniques = recorded ? effects.techniques : 0;
        if (call.use)
            status.submission = SubmissionState::RecordedOrUncertain;
        if (applied)
        {
            status.frame = ++state.externalSourceSequence;
            state.latestExternalFilterUse = call.use;
            if (effects.sampleTiming)
                state.externalFilterSample = State::ExternalFilterSample{*probe, call.use, state.scratch};
            static std::atomic<uint64_t> count{};
            const auto n = ++count;
            if (OwnedRuntime::ShouldReportDiagnosticCount(n))
                LOG_INFO("HoYoShade external BeforeSR recorded count={} stream={} extent={}x{} color_format={} "
                         "depth_bound={} depth_transform={} techniques={}",
                         n, f.stream, f.width, f.height, unsigned(d.Format), depth, unsigned(transform),
                         effects.techniques);
        }
        return applied;
    }
    catch (...)
    {
        return false;
    }
}
