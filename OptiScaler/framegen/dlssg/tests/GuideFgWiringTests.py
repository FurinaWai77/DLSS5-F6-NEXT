"""Lead-owned static regression: real FG observation seams, no SDK/game execution."""
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[3]
source = (ROOT / "framegen/dlssg/DLSSG_Dx12.cpp").read_text(encoding="utf-8-sig")
source += "\n" + "\n".join(p.read_text(encoding="utf-8-sig") for p in sorted(
    next(a / "OptiScaler/framegen/dlssg" for a in Path(__file__).resolve().parents
         if (a / "OptiScaler/framegen/dlssg").is_dir()).glob("DLSSG_Dx12_*.cpp")))
dx11 = (ROOT / "inputs/FG/Upscaler_Inputs_Dx11wDx12.cpp").read_text(encoding="utf-8-sig")
dx12 = (ROOT / "inputs/FG/Upscaler_Inputs_Dx12.cpp").read_text(encoding="utf-8-sig")
ngx = (ROOT / "inputs/NVNGX_DLSS_Dx12.cpp").read_text(encoding="utf-8-sig")
ngx11 = (ROOT / "inputs/NVNGX_DLSS_Dx11.cpp").read_text(encoding="utf-8-sig")
present_hook = (ROOT / "hooks/FG_Hooks.cpp").read_text(encoding="utf-8-sig")
bridge = (ROOT / "with_dx12/dx11_with_dx12_sc.cpp").read_text(encoding="utf-8-sig")
header = (ROOT / "framegen/dlssg/DLSSG_Dx12.h").read_text(encoding="utf-8-sig")


def body(signature):
    start = source.index("{", source.index(signature))
    depth = 1
    for end in range(start + 1, len(source)):
        depth += (source[end] == "{") - (source[end] == "}")
        if depth == 0:
            return source[start:end + 1]
    raise AssertionError(f"unterminated function: {signature}")


observe = body("void DLSSG_Dx12::ObserveUpscalerGuideSource(")
capture = body("void DLSSG_Dx12::CaptureAcceptedGuides(")
query = body("sl::Result DLSSG_Dx12::QueryProviderState(")
poll = body("void DLSSG_Dx12::PollGuideObservations(")
submit = body("void DLSSG_Dx12::ObserveGuideSubmission(")
dispatch = body("bool DLSSG_Dx12::Dispatch(")
pair = body("bool DLSSG_Dx12::SetUpscalerGuidePair(")
publish = body("void DLSSG_Dx12::PublishGuideObservation(")

# Distinct source and provider clocks: never promote SDK/Reflex to source.
assert "snapshot.source=sourceFrame" in observe
assert "snapshot.source=_frameCount" not in source
assert "nativeSource.sdkFrame : static_cast<uint32_t>(sourceFrame)" in source
assert "GetLastPreparedUpscalerFrameId(),colour" in dx11
assert "UpscaleStart(InCmdList, InParameters, feature, feature->FrameCount())" in ngx
assert re.search(r"ObserveUpscalerGuideSource\([^;]*sourceFrame>0\?static_cast<UINT64>\(sourceFrame\):0\)", dx12)
assert "snapshot.configuration=_guideObservationConfiguration" in observe
assert "owner==_guideObservationOwner" in observe
assert "featureId!=_guideObservationFeature" in observe

# Missing scalar metadata stays unknown and is individually named; fallback
# values used by the existing FG path must not become observed Evaluate facts.
for field in ("RenderWidth", "RenderHeight", "DepthX", "DepthY", "MotionX", "MotionY",
              "ScaleX", "ScaleY", "JitterX", "JitterY"):
    assert f"scalar(Field::{field}," in observe
assert "GetFeatureFlagsKnown()" in observe
assert "GuideDiagnostics::FieldNames[field]" in publish
assert "Origin::ApiDefault" not in observe

# Sampler can only mutate the exact independent provider recording. Sample the
# accepted transformed resources, real rects/states and the SDK's UV scales.
assert "depth.input.cmdList==_uiCommandList[slot]" in capture
assert "motion.input.cmdList==_uiCommandList[slot]" in capture
assert "if (!colourOnly || (offline && ownedGuides))" in capture
assert "if (!ownedGuides)" in capture
assert "if (offline && ownedGuides)" in capture
assert "inputs.independentRecording=true" in capture
for field in ("depthState", "motionState", "depthRect", "motionRect", "motionToUvX", "motionToUvY"):
    assert f"inputs.{field}=" in capture
assert "depth.input.copy?depth.input.copy:depth.input.resource" in capture
assert "motion.input.copy?motion.input.copy:motion.input.resource" in capture
assert "GuideCapture::Stream::Fg,_uiCommandList[slot],inputs,snapshot" in capture
assert "CaptureAcceptedGuides(" not in pair # wait until final colour is joined
assert "std::try_to_lock" in capture
assert "final->source==_upscalerColourSources[slot]" in capture
assert "ComIdentity::Get(colour)==final->endpoint.colour" in capture
assert "ready!=_resourceReady[slot].end() && ready->second" in capture
assert "inputs.colour=colour;inputs.colourState=actual.state" in capture

# Fresh FG-only preview cannot depend on NR or native ZZZ having installed the
# actual Execute/Reset hooks. Request once on the source/Present thread before
# recording, outside the per-slot resource lock; a request is not readiness.
assert "RequestGuideHooks();" in capture, "FG-only sampling must request the real late hooks"
request_hooks = body("void DLSSG_Dx12::RequestGuideHooks(")
request = capture.index("RequestGuideHooks();")
assert capture.index("GuideCapture::TryBeginSample(GuideCapture::Stream::Fg,sample)") < request
assert capture.index("GuideCapture::TryBeginSample(") < capture.index("const auto& depth=")
assert "GuideCapture::OfflineWanted(GuideCapture::Stream::Fg)" in capture
assert "GuideCapture::CancelSample(token)" in capture
assert capture.index("snapshot.epoch!=_inputContinuity.SourceGeneration()") < request
assert capture.index("!std::isfinite(inputs.motionToUvY)") < request
assert request < capture.index("std::shared_lock resources(") < capture.index("GuideCapture::TryRecord(")
assert "void RequestGuideHooks();" in header
assert "bool _guideHooksRequested=false;" in header
guard = request_hooks.index("if (_guideHooksRequested) return;")
install = request_hooks.index("ResTrack_Dx12::HookLateNrQueue(_device);")
latched = request_hooks.index("_guideHooksRequested=true;")
assert guard < install < latched
assert source.count("ResTrack_Dx12::HookLateNrQueue(") == 1
assert source.count("_guideHooksRequested") == 2  # no per-frame latch reset
assert "_nativeGuideHooksRequested" not in source + header
assert "RequestGuideHooks();" in pair  # retain the existing native entry too
assert pair.index("std::lock_guard continuityLock(_inputContinuityMutex)") < pair.index("RequestGuideHooks();")
for forbidden in ("GuideCapture::", "std::thread", "std::async", "detach(", "IsNr", "OwnsNativeZzzSource"):
    assert forbidden not in request_hooks
# Bind the request semantics to the actual existing void installer, including
# its serialized Detours current-thread update; do not invent a bool/HRESULT.
tracking_header = (ROOT / "resource_tracking/ResTrack_dx12.h").read_text(encoding="utf-8-sig")
tracking_source = (ROOT / "resource_tracking/ResTrack_dx12.cpp").read_text(encoding="utf-8-sig")
assert "static bool HookLateNrQueue(ID3D12Device* device);" in tracking_header
installer = tracking_source[tracking_source.index("bool ResTrack_Dx12::HookLateNrQueue("):
                            tracking_source.index("void ResTrack_Dx12::HookDevice(")]
assert "std::lock_guard<std::mutex> lock(hookMutex);" in installer
assert "HookToQueue(device);" in installer
assert installer.count("DetourUpdateThread(GetCurrentThread());") == 2
assert "o_LateReset = nullptr;" in installer and "o_ExecuteCommandLists = nullptr;" in installer

# The common hook owns exactly-once sampler notifications. Telemetry neither
# submits nor resets anything, and a completed producer is not SDK/scanout proof.
assert "GuideCapture::Submitted(" not in source
assert "GuideCapture::Reset(" not in source
for forbidden in ("->Signal(", "->Wait(", "ExecuteCommandLists(", "WaitForSingleObject(", "->Reset("):
    assert forbidden not in observe + capture + poll + submit + publish
assert "done==UINT64_MAX || done<observation.value" in poll
assert "observation.submitted" in poll and "observation.fence->GetCompletedValue()" in poll
assert "depth.frame!=observation.frame" in submit and "motion.frame!=observation.frame" in submit
assert "depth.generation!=observation.snapshot.epoch" in submit
assert "observation.frame!=_frameCount" not in submit
assert "snapshot.sdkStateKnown=false" in publish
assert "snapshot.generatedIdentityKnown=false" in publish
# Source freshness is independent of when a deferred completion is polled.
assert "GuideDiagnostics::Now()" not in poll
assert "snapshot.tick=observation.sourceTick" in poll
assert "snapshot.tick=observation.sourceTick" in publish

# Only a deliberate atomic change adds the SDK's supported debug option. It
# remains in the normal acknowledgement path and never persists to Config.
assert "GuideDiagnostics::OnlyGenerated().load(std::memory_order_acquire)" in dispatch
assert "options.flags |= sl::DLSSGFlags::eShowOnlyInterpolatedFrame" in dispatch
assert "SetDispatchOptions(_dlssgOptionsAck" in dispatch
assert not re.search(r"Config::Instance\(\)->[^;\n]*OnlyGenerated", source)
assert re.search(r"_guideUiTagGeneration\[fIndex\]\s*==\s*sourceGeneration", dispatch)
assert "snapshot.uiProtected=options.enableUserInterfaceRecomposition==sl::eTrue" in dispatch
assert "tagAccepted(FG_ResourceType::HudlessColor), tagAccepted(FG_ResourceType::UIColor), currentColourPair" in dispatch
assert not re.search(r"if\s*\([^\n]*(?:uiProtected|sdkEnabled)[^\n]*\)[^\n]*return false", dispatch)

# Actual non-StarRail submit reserves its target immediately before the real
# Execute, so out-of-order ring recording cannot certify unsubmitted commands.
present = body("bool DLSSG_Dx12::Present(")
ui_submit = body("bool DLSSG_Dx12::SubmitUICommandList(")
reservation = ui_submit.index("_uiAllocatorFenceValues[index]=++_uiFenceValue")
execute = ui_submit.index("_gameCommandQueue->ExecuteCommandLists(1,(ID3D12CommandList**)&_uiCommandList[index])")
signal = ui_submit.index("_gameCommandQueue->Signal(_uiFence,_uiAllocatorFenceValues[index])")
receipt = ui_submit.index("ObserveGuideSubmission(index,_uiFence")
assert present.index("CaptureAcceptedGuides(static_cast<UINT>(fIndex))") < present.index("SubmitUICommandList(")
assert "if (!SubmitUICommandList(static_cast<UINT>(fIndex))) return failSubmission();" in present
assert present.index("std::lock_guard continuityLock(_inputContinuityMutex)") < present.index("CaptureAcceptedGuides(static_cast<UINT>(fIndex))")
assert reservation < execute < signal < receipt
prehook = ui_submit.index("DlssNr::FinishedPictureSubmitting(_gameCommandQueue,1,")
assert reservation < prehook < execute
assert "if (FAILED(" in ui_submit[execute:signal]
assert "return false;" in ui_submit[signal:receipt]
assert "ObserveRetiredCopySubmission(index,_uiAllocatorFenceValues[index])" in ui_submit[signal:receipt]
assert execute < ui_submit.index("_uiCommandListResetted[index]=false") < signal

# Real successful Evaluate precedes every explicit HUDless capture. The same
# immutable source is held across Evaluate, and failure leaves no candidate.
evaluate = ngx.index("evalSuccess = feature->Evaluate(InCmdList, InParameters, &recordedOutput)")
end = ngx.index("UpscalerInputsDx12::UpscaleEnd(InCmdList, InParameters, feature, recordedOutput, fgInputs)")
assert ngx.index("const auto fgInputs = UpscalerInputsDx12::UpscaleStart") < evaluate < ngx.index("if (!evalSuccess) recordedOutput = nullptr;", evaluate) < end
complete = dx12.index("own->CompleteNativeGuideSource(InCmdList, inputs.nativeSource, recordedOutput, recordedOutput != nullptr)")
assert dx12.index("fg != inputs.owner") < complete < dx12.index("if (!recordedOutput", complete)
assert "Hudfix_Dx12::UpscaleEnd();" in dx12
assert "own->CaptureUpscalerHudless(inputs.colourSource,InCmdList,recordedOutput" in dx12
assert "uintptr_t evaluatedOutput=0" in dx11
assert "const dlssg::colour::Source key" in header
assert "const GuideDiagnostics::Snapshot snapshot" in header
assert "const dlssg::colour::Endpoint endpoint" in header
assert "const dlssg::colour::Mutation mutation" in header

join = body("void DLSSG_Dx12::JoinUpscalerFinalColour(")
assert join.index("FrameTrace::Kind::NrOutcome") < join.index(
    "if (outcome.result==DlssNr::FinishedPictureResult::FailedUncertain) return;")
assert "facts.nrReason=static_cast<int>(outcome.reason)" in join
assert "FrameTrace::Kind::FinalColourJoined" in join
assert "facts.colour=endpoint.colour" in join
assert "FrameTrace::Kind::ConstantsAccepted" in dispatch
assert "facts.token=static_cast<uint64_t>(*frameToken);facts.tokenKnown=true" in dispatch
assert "facts.constantsKnown=true" in dispatch
assert "pixelPhaseVerified=true" not in join + dispatch
assert "generatedIdentityKnown=true" not in source
assert "StreamlineHooks::QueryDlssgState(" in query
assert "sample.counterIntervalKnown" in query and "sample.previousQueryEndNs" in query
assert "const auto done=observation.fence->GetCompletedValue()" in poll
assert "done==UINT64_MAX || done<observation.value" in poll
assert "GuideDiagnostics::Stage::Completed" in poll
assert "observation.fence=fence;observation.value=value;observation.submitted=true" in submit
assert "FrameTrace::Api::D3D12, handleId" in ngx and "InCmdList), nrUpscale)" in ngx
assert "evaluateObservation.Result(optiResult)" in ngx and "evaluateObservation.Result(result)" in ngx
assert ngx11.index("GuideDiagnostics::EvaluationScope evaluateObservation(") > ngx11.index(
    "if (handleId < DLSS_MOD_ID_OFFSET)", ngx11.index("static NVSDK_NGX_Result EvaluateDx11("))
assert "evaluateObservation.Result(NVSDK_NGX_Result_Success)" in ngx11
set_resource = body("bool DLSSG_Dx12::SetResource(")
current = body("bool DLSSG_Dx12::UpscalerColourCurrent(")
hudless_capture = body("void DLSSG_Dx12::CaptureUpscalerHudless(")
assert "source==_upscalerColourSources[slot]" in current
assert "_inputContinuity.Current(slot,source->key.frame,source->owner)" in current
assert "!_upscalerColourSucceeded[GetIndex()]" in hudless_capture
assert "source->key.output!=reinterpret_cast<uintptr_t>(output)" in hudless_capture
assert "output->GetDesc()" not in hudless_capture
assert "source->outputDescription" in hudless_capture
# Ambient captures never publish a colour tag. Only final NR outcome + exact
# endpoint may promote a staged current-source candidate to the SDK.
staging = set_resource.index("_upscalerPendingHudless[captureSlot]={source,*inputResource}")
assert staging < set_resource.index("StreamlineProxy::SetTagForFrame()")
assert "return true; // No SDK colour tag" in set_resource[staging:]
assert "FailedUncertain" in join and "SameEndpoint(endpoint,observed)" in join
assert "copyFence->GetCompletedValue()==UINT64_MAX" in join
assert "copiedColour,colour.Get()" in join
assert "!outcome.fence" in join and "!outcome.submissionSerial" in join
assert "dlssg::colour::CanUseHudless(source->key,candidate.source->key,mutation)" in join
assert "snapshot.fields=source->snapshot.fields" in join
assert "snapshot.picture=endpoint.present" in join
assert "candidate.input.cmdList=nullptr" in join
# A joined UntilPresent HUDless candidate must reach the real SDK call now;
# the legacy Dispatch retag is deliberately bypassed for direct inputs.
assert "if (joinedColour || (type == FG_ResourceType::Depth" in set_resource
assert "if (!joinedColour && _inputContinuity.Held())" in set_resource
failure = set_resource[set_resource.index("if (result != sl::Result::eOk)"):]
assert failure.index("if (!joinedColour)") < failure.index("Deactivate();")
assert "!_noHudless[fIndex] && !OwnsUpscalerDepthContract()" in dispatch
assert "Deactivate(" not in join  # Optional-colour refusal never disables FG.
# The bridge's nested generic Present cannot erase its outer route receipt.
assert join.index("outcome.bridgeEndpoint!=source->bridge") < join.index("new UpscalerFinalColour")
assert "_upscalerFinalColours[slot].reset()" not in join

nr = present_hook.index("const auto finishedPicture = DlssNr::ApplyToFinishedPicture(This, gameQueue)")
assert present_hook.index("const auto colourSource=colourOwner") < nr
assert nr < present_hook.index("colourOwner->JoinUpscalerFinalColour(colourSource,This,gameQueue,finishedPicture)")
assert "native::nrfilter::FinalCopyReceiptValid(copiedValue, _lastInteropCopyFenceValue)" in bridge
copy = bridge.index("bool Dx11wDx12SC::_CopyDx11SharedToDx12FGBackBuffer(")
copy_body = bridge[copy:bridge.index("void Dx11wDx12SC::_ApplyNativeInputToFGBackBuffer",copy)]
assert copy_body.index("colorQueue->Signal(_copyFence, signalValue)") < copy_body.index("*copiedColour=fgBackBuffer.Get()")

# Generic DX11-w-DX12 -> DLSSG passive diagnostics: demand-gated, never touches
# _guideTags or FG admission, merges exact dual-side tokens, and binds submission.
dx11_upscale_start = dx11[dx11.index("void UpscalerInputsDx11wDx12::UpscaleStart("):
                          dx11.index("void UpscalerInputsDx11wDx12::UpscaleEnd(")]
assert dx11_upscale_start.index("if (directInputs) return;") < dx11_upscale_start.index("BeginPassiveUpscalerGuideObservation(")
assert "EndPassiveUpscalerGuideObservation(" in dx11_upscale_start
assert "GetLastPreparedUpscalerFrameId(), cmdList)" in dx11_upscale_start

passive_begin = body("uint64_t DLSSG_Dx12::BeginPassiveUpscalerGuideObservation(")
passive_record = body("void DLSSG_Dx12::RecordPassiveGuideTag(")
passive_end = body("void DLSSG_Dx12::EndPassiveUpscalerGuideObservation(")
passive_consts = body("void DLSSG_Dx12::ObservePassiveGuideConstantsAccepted(")
passive_submit = body("void DLSSG_Dx12::ObservePassiveGuideSubmission(")
passive_teardown = body("void DLSSG_Dx12::ObservePassiveGuideTeardownSubmission(")
passive_capture = body("void DLSSG_Dx12::CapturePassiveAcceptedGuides(")
passive_colour = body("void DLSSG_Dx12::CapturePassivePresentColour(")
passive_owner = body("dlssg::passive_guide::OwnerKey DLSSG_Dx12::CurrentPassiveGuideOwner(")
passive_wants = body("bool DLSSG_Dx12::WantsPassiveGuideToken(")
for fn in (passive_begin, passive_record, passive_end, passive_consts, passive_submit, passive_teardown, passive_capture, passive_colour):
    assert "_guideTags" not in fn
    assert "!OwnsDepthContract()" in fn or "OwnsDepthContract()" in fn
    for forbidden in ("->Signal(", "->Wait(", "ExecuteCommandLists(", "WaitForSingleObject(", "->Reset("):
        assert forbidden not in fn
assert "CurrentInputOwner()" in passive_owner
assert "GuideDiagnostics::ConsumerObservationDemand().load(std::memory_order_acquire)" in passive_wants
assert "_passiveGuideReceipts[slot].open" in passive_wants
assert "GuideDiagnostics::ConsumerObservationDemand().load(std::memory_order_acquire)" in passive_begin
assert "GuideDiagnostics::ConsumerObservationDemand().load(std::memory_order_acquire)" in passive_end
assert "receipt.Invalidate();" in passive_end[passive_end.index("!GuideDiagnostics::ConsumerObservationDemand()"):]
for required in ("receipt.DepthFlipRecorded()", "receipt.MotionFlipRecorded()",
                 "receipt.MotionYNegatedRecorded()", "receipt.DepthBoundsValid()",
                 "receipt.MotionBoundsValid()", "receipt.MarkRecordedPublished()",
                 "CapturePassiveAcceptedGuides("):
    assert required in passive_end
# Do not publish prepared Evaluate scalars as SDK-accepted constants during tag recording.
assert "snapshot.scaleX" not in passive_end and "snapshot.jitterX" not in passive_end
assert "snapshot.scaleX = constData.mvecScale.x" in passive_consts
assert "snapshot.jitterX = constData.jitterOffset.x" in passive_consts
assert "snapshot.sdkConstantsKnown = true" in passive_consts
assert "GuideDiagnostics::UpdateAcceptedConstants(GuideDiagnostics::Consumer::Fg, snapshot)" in passive_consts
dispatch = body("bool DLSSG_Dx12::Dispatch(")
assert dispatch.index("StreamlineProxy::SetConstants()") < dispatch.index("ObservePassiveGuideConstantsAccepted(")
assert "GuideDiagnostics::ConsumerObservationDemand().load(std::memory_order_acquire)" in set_resource
token_gate = set_resource.index("if (!checkedGuide && WantsPassiveGuideToken(fIndex, type))")
token_read = set_resource.index("acceptedToken = static_cast<uint32_t>(*frameToken);")
assert set_resource.index("StreamlineProxy::SetTagForFrame()") < token_gate < token_read
assert set_resource.index("passiveTokenCaptured = true;") < set_resource.index("RecordPassiveGuideTag(")
assert "passiveTokenCaptured &&" in set_resource
assert "dlssg::depth_contract::Region(" in set_resource
assert "taggedResource->GetDesc()" in set_resource
assert "passivePublicationOwner == CurrentPassiveGuideOwner()" in set_resource
assert receipt < ui_submit.index("ObservePassiveGuideSubmission(index,_uiFence")
assert "fence != _uiFence" in passive_submit and "receipt.CanSubmit(" in passive_submit
assert "_teardownFence" in passive_teardown and "receipt.CanSubmitForTeardownDrain(" in passive_teardown
assert "RequestGuideHooks();" in passive_capture and "GuideCapture::TryRecord(" in passive_capture
assert "CapturePassivePresentColour(" in present and present.index("CapturePassivePresentColour(") < present.index("SubmitUICommandList(")
assert "TryOpenGuidePreviewRecording(slot)" in passive_colour and "GuideCapture::TryRecord(" in passive_colour
assert "HudlessColor" not in passive_colour
assert passive_colour.index("FG_ResourceType::PresentColor") < passive_colour.index("TryOpenGuidePreviewRecording(slot)")
assert "SealPassiveDx11GuideInputs(" in present
dx11_cache = (ROOT / "with_dx12/dx11_with_dx12.cpp").read_text(encoding="utf-8-sig")
assert "SealPassiveDx11GuideInputs(" in dx11_cache
assert "RetireAllocationLocked(" in dx11_cache
passive_seal = body("bool DLSSG_Dx12::SealPassiveDx11GuideInputs(")
assert "SubmitUICommandList(" in passive_seal and "Dx11WithDx12::SyncDx12ToDx11(_gameCommandQueue)" in passive_seal
assert "MarkPassiveDx11GuideBorrow(" in dx11_upscale_start
lifetime = (ROOT / "framegen/dlssg/DLSSG_Dx12_Lifetime.cpp").read_text(encoding="utf-8-sig")
drain_fn = lifetime[lifetime.index("bool DLSSG_Dx12::CompletePendingTeardown("):lifetime.index("bool DLSSG_Dx12::WaitForTeardownTarget(")]
drain_signal = drain_fn.index("drain.queue->Signal(drain.fence.Get(), drain.value)")
drain_submit = drain_fn.index("ObservePassiveGuideTeardownSubmission(i, drain.queue.Get(), drain.fence.Get(), drain.value)")
drain_poll = drain_fn.index("PollGuideObservations();")
drain_reset = drain_fn.index("drain.fence.Reset();")
assert drain_signal < drain_submit < drain_poll < drain_reset
print("FG guide diagnostic wiring verified; no compiler/SDK/game was invoked")
