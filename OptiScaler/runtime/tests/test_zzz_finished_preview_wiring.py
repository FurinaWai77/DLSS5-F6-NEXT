import re
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]


def source(relative):
    return re.sub(r"/\*.*?\*/|//[^\n]*", "", (ROOT / relative).read_text(encoding="utf-8-sig"), flags=re.S)


def body(text, name):
    start = re.search(rf"\b{re.escape(name)}\s*\([^;{{}}]*\)[^;{{}}]*{{", text)
    if not start:
        raise AssertionError(f"missing definition: {name}")
    depth = 1
    for bracket in re.finditer(r"[{}]", text[start.end():]):
        depth += 1 if bracket.group() == "{" else -1
        if depth == 0:
            return text[start.end():start.end() + bracket.start()]
    raise AssertionError(f"unterminated definition: {name}")


class FinishedPreviewWiring(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.menu = source("menu/GuideDiagnosticsMenu.cpp")
        cls.preview = source("runtime/GuidePreview.inl")
        cls.capture = source("runtime/GuideCapture.cpp")
        cls.late = source("shaders/dlssnr/DlssNr_Late.inl")
        cls.dx12 = source("shaders/dlssnr/DlssNr_Dx12.cpp")
        cls.reuse = source("shaders/dlssnr/DlssNr_DetailReuse.inl")
        cls.bridge = source("with_dx12/dx11_with_dx12_sc.cpp")
        cls.bridge_feature = source("upscalers/IFeature_Dx11wDx12.cpp")
        cls.dlssg = source("framegen/dlssg/DLSSG_Dx12_Inputs.cpp")
        cls.fg = source("hooks/FG_Hooks.cpp")
        cls.wrapped = source("wrapped/wrapped_swapchain.cpp")

    def test_menu_previews_do_not_select_or_disable_fb16_recording(self):
        selector = body(self.menu, "RenderHistoryPreviewSelector")
        app = body(self.late, "ApplyToFinishedPictureInternal")
        self.assertIn("finished ? FinishedPreviewChoices : nullptr", selector)
        self.assertIn("FinishedPreviewChoices = DlssNr::PresentFb16::PreviewChoices", self.menu)
        self.assertRegex(selector, r"DlssNrGuidePreview\s*=\s*image\s*\?\s*8u\s*:\s*0u")
        self.assertRegex(selector, r"historyView\s*=\s*image\s*\?\s*unsigned\(image\s*-\s*1\)")
        self.assertIn("SyncDemand(&config)", selector)
        self.assertRegex(body(self.menu, "SyncDemand"), r"\.historyView\s*=\s*HistoryViewFor\(mode==8 && FinishedHistoryPreview")
        gate = re.search(r"const bool zzzReconstruction\s*=\s*([^;]+);", app)
        self.assertIsNotNone(gate)
        self.assertIn("ZzzFinishedResidual::WantsFilter", gate[1])
        self.assertNotRegex(gate[1], r"GuidePreview|HistoryInspector|historyView|PreviewWanted")
        self.assertIn("display.bucket.Record(", app)

    def test_ordinary_bridge_capture_keeps_the_selected_transfer(self):
        app = body(self.late, "ApplyToFinishedPictureInternal")
        self.assertRegex(app, r"(?s)Capture::Instance\(\).Requested\(\)\)\s*\{\s*DlssNrCurrentOutput::Metadata metadata;"
                              r"[^{}]*metadata.encoding = static_cast<unsigned>\(screenChoice.choice.encoding\);"
                              r'[^{}]*metadata.stage = "finished-picture-after-PQ-and-final-writeback-before-Opt-UI";')

    def test_fb16_preview_distinguishes_difference_from_images_and_readback(self):
        selector = body(self.menu, "RenderHistoryPreviewSelector")
        strip = body(self.menu, "RenderPreviewStrip")
        window = body(self.menu, "RenderHistoryWindow")
        self.assertIn("RGB difference###Fb16Diff", selector)
        self.assertRegex(selector, r"if \(finished && image == 1\)\s*MenuText::TextWrapped\(.*DifferenceText\(english\)")
        self.assertIn('"FB16 preview"', strip)
        self.assertNotIn('"历史贡献"', strip)
        self.assertRegex(strip, r"if\(mode==4\|\|mode==7\|\|\(mode==8&&HistoryViewFor\(finished\)==0\)\)\{\s*float gain")
        self.assertIn("GuideCapture::ContributionThreshold", window)
        self.assertRegex(self.capture, r"if\(delta>ContributionThreshold\)\+\+changed;")
        shader = source("shaders/preview/GuidePreviewShader.h")
        self.assertIn("max(max(abs(v.r-fresh.r),abs(v.g-fresh.g)),abs(v.b-fresh.b))", shader)
        self.assertIn("saturate(delta*gain).xxx", shader)

    def test_preview_uses_the_reserved_token_and_actual_source_recording(self):
        producer = body(self.late, "CaptureZzzFinishedHistory")
        app = body(self.late, "ApplyToFinishedPictureInternal")
        begin_sample = body(self.preview, "TryBeginSample")
        record = body(self.preview, "TryRecord")
        self.assertRegex(begin_sample, r"token\s*=\s*{[^}]*s\.revision[^}]*s\.demand\.historyView\s*}")
        self.assertRegex(producer, r"TryBeginSample\(\s*GuideCapture::Stream::History\b")
        self.assertIn("token.historyView", producer)
        self.assertIn("TryRecord(", producer)
        self.assertRegex(producer, r"Real(?:Submitted|Temporal)Commands\(cmd\)")
        self.assertIn("CaptureZzzFinishedHistory(", app)
        self.assertRegex(record, r"in\.historyView\s*!=\s*token\.historyView")

    def test_history_preview_publishes_only_after_real_queue_completion_and_reset(self):
        submit = body(self.late, "FinishedPictureSubmitting")
        submitted = body(self.late, "FinishedPictureSubmitted")
        reset = body(self.late, "FinishedPictureResetCommandList")
        app = body(self.late, "ApplyToFinishedPictureInternal")
        self.assertIn("GuideCapture::Executing(queue", submit)
        self.assertIn("GuideCapture::Submitted(queue", submitted)
        self.assertIn("GuideCapture::Reset(", reset)
        self.assertRegex(app, r"(?s)previewReceipt\s*=\s*FinishedPictureSubmitting\(queue,\s*1,\s*lists\)"
                              r"\s*;\s*queue->ExecuteCommandLists\(1,\s*lists\).*?"
                              r"FinishedPictureSubmitted\(queue,\s*1,\s*lists,\s*previewReceipt\)")
        for name in ("Executing", "Submitted", "Reset"):
            self.assertIn(f"PreviewDetail::{name}(", body(self.capture, name))
        self.assertRegex(body(self.preview, "Executing"), r"u\.queue\s*=\s*queue")
        self.assertRegex(body(self.preview, "Submitted"), r"u\.queue\.Get\(\)\s*!=\s*queue")
        self.assertRegex(body(self.preview, "Reset"), r"u\.reset\s*=\s*true")
        self.assertRegex(body(self.preview, "Poll"), r"(?s)queue->Signal\(fence\.Get\(\),\s*value\).*?"
                         r"fence->GetCompletedValue\(\).*?if\(complete<use\.value\).*?use\.done\s*=\s*true.*?"
                         r"if\(!use\.done\|\|!use\.reset\)return;.*?slot\.published\s*=\s*true")

    def test_hold_frame_refuses_and_invalidates_display_history(self):
        app = body(self.late, "ApplyToFinishedPictureInternal")
        gate = re.search(r"const bool zzzReconstruction\s*=\s*([^;]+);", app)
        self.assertIsNotNone(gate)
        self.assertIn("DlssNrHoldFrame", gate[1])
        self.assertRegex(app, r"if\s*\(!zzzReconstruction\)\s*{\s*Late::zzzDisplay\.published\s*=\s*{}")

    def test_only_the_real_presentation_route_can_record_display_history(self):
        selected = body(self.dx12, "SelectedRoute")
        app = body(self.late, "ApplyToFinishedPictureInternal")
        menu = body(self.menu, "FinishedRoute")
        for gate in ("Identity::Other", "externalFrameGeneration", "OpticalFgNrEnabled()",
                     "SelectedPlacement() != GameRouting::NrPlacement::FinishedPicture", "SwapchainInteropApi::Dx11wDx12",
                     "SwapchainInteropApi::None"):
            self.assertIn(gate, selected)
        self.assertIn("SelectedRoute() != Route::None", menu)
        self.assertIn("ApplyToFinishedPictureInternal(swapchain, queue, true, orderedProducerQueue, unmodifiedCopySource, selectedSource)",
                      body(self.late, "ApplyToFinishedPictureDx11Bridge"))
        self.assertRegex(app, r"exactBridgePicture\s*=\s*currentBridgeCapture && unmodifiedCopySource && slot\.zzzSource\.ngxHandle")
        self.assertRegex(app, r"(?s)exactDisplayPicture\s*=\s*ZzzFinishedResidual::AdmitsSource\(residualRoute, endpointRoute,"
                              r"\s*dx11Bridge \? exactBridgePicture : zzzExactPicture,.*?D3D12_COMMAND_LIST_TYPE_DIRECT")
        self.assertRegex(app, r"zzzDisplayRequest\s*=\s*zzzReconstruction && exactDisplayPicture")
        self.assertRegex(app, r"(?s)sourceAuthenticated=\{\}.*?exactDisplayPicture")
        self.assertRegex(app, r"(?s)HistoryConfiguration\(zzzFinishedLookRevision, frame\.ColourEncoding,\s*constants\.ClipGamma, "
                              r"constants\.ReconstructionStrength, constants\.ReconstructionSpatial,\s*constants\.ReconstructionResponse, "
                              r"constants\.FeedbackStabilitySeconds\).*?displaySource\.SecondsSinceAdjacent\(display\.published\)")
        self.assertEqual(app.count("ZzzFinishedResidual::TickMicroseconds()"), 1)
        self.assertRegex(app, r"(?s)endpointMicroseconds = ZzzFinishedResidual::TickMicroseconds\(\);.*?lock\(g_nrMutex\).*?"
                              r"g_compose->Dispatch\(cmd, nrColor,.*?configuration, endpointMicroseconds\}")
        self.assertRegex(app, r"(?s)g_compose->Dispatch\(cmd, nrColor,.*?\(displayRaw \|\| fb16Observation\.publish\) \? &currentModel : nullptr\).*?"
                              r"if \(displayRaw && fullCurrentAnswer\).*?Late::pictureFlow->FinishedPictureGuide\(\);.*?"
                              r"display\.bucket\.Record\(cmd, recordingSlot, display\.index, constants, currentRaw\.Get\(\), nrColor,\s*pictureGuide\)")
        self.assertNotIn("DispatchDetailReuse(cmd, constants", app)
        self.assertRegex(app, r"(?s)queue->Signal\(slot\.fence\.Get\(\), slot\.done\).*?zzzDisplay\.published = displaySource")

    def test_native_observation_marks_only_owned_source_scope_and_successful_submission(self):
        app = body(self.late, 'ApplyToFinishedPictureInternal')
        self.assertRegex(app, r'!dx11Bridge && Late::IsZzzProcess\(\) && SourcePresent::Scope::Active\(\)')
        self.assertRegex(app, r'(?s)ownsNativeFb16Observation = Late::zzzPreparation\.endpointKnown.*?zzzPreparation\.queue')
        self.assertRegex(app, r'(?s)ObserveNativeEndpoint\(observeNativeFb16,\s*ownsNativeFb16Observation, sourceClock\.attempt, sourceClock\.claimedAttempt\)')
        self.assertIn('endpoint == lastEndpoint && queue == lastQueue', self.late)
        self.assertIn('fb16Observation.packed = currentModel.packed;', app)
        self.assertRegex(app, r'(?s)queue->Signal\(slot\.fence\.Get\(\), slot\.done\).*?fb16Observation.reason = displayHistoryUsed \? Fb16Reason::HistorySubmitted : Fb16Reason::SeedOnly')
        self.assertRegex(self.bridge, r"(?s)_CopyDx11SharedToDx12FGBackBuffer\(.*?_WaitForInteropCopyOnPresentQueue\(\).*?ApplyToFinishedPictureDx11Bridge\(")
        self.assertRegex(self.bridge_feature, r"(?s)CopyBackOutput\(outputCopy, canDeliver\).*?if \(!canDeliver\) break;\s*"
                                             r"DlssNr::FinishedPictureDx11BridgeOutputHandoff\(Dx12CommandQueue, cmdList\)")

    def test_bridge_source_conflict_refuses_all_nr_work_and_only_proven_writes_publish_source(self):
        app = body(self.late, "ApplyToFinishedPictureInternal")
        capture = body(self.late.replace("UpscaleSource source = {}", "UpscaleSource source"), "Capture")
        join = body(self.dlssg, "JoinUpscalerFinalColour")
        self.assertRegex(app, r"(?s)currentBridgeCapture\s*=\s*dx11Bridge && bridgeScene && !freshColorFallback &&"
                              r"\s*Late::NativeCaptureIdentityMatches\(slot, captureEpoch,\s*BridgeProducerOrdered\("
                              r"slot\.dx11Bridge, slot\.bridgeOutputHandoff, orderedProducer != nullptr,\s*"
                              r"slot\.producerQueue\.Get\(\) == orderedProducer\)\);")
        self.assertRegex(app, r"slotBridgeSource\s*=\s*dx11Bridge && !freshColorFallback \? slot\.frame\.RawSourceMetadata : GuideSourceMetadata::Ptr\{\}")
        self.assertRegex(app, r"capturedBridgeSource\s*=\s*currentBridgeCapture \? slotBridgeSource : GuideSourceMetadata::Ptr\{\}")
        conflict = "if (ZzzFinishedResidual::ConflictingBridgeSource(selectedSource.get(), slotBridgeSource.get()))"
        self.assertRegex(app, re.escape(conflict) + r"\s*\{[^}]*Late::reset = true;[^}]*return;\s*\}")
        self.assertLess(app.index(conflict), app.index("queue->Wait(slot.fence.Get(), slot.ready)"))
        self.assertLess(app.index(conflict), app.index("slot.nrFilter.BeforeNr"))
        self.assertRegex(capture, r"if\(rawBoundary\)frame\.RawSourceMetadata=source\.rawMetadata")
        self.assertEqual(app.count("finishedPictureOutcome.source ="), 1)
        self.assertRegex(app, r"(?s)queue->Signal\(slot\.fence\.Get\(\), slot\.done\).*?bridgeSubmission\.Commit\(modelEpoch\).*?"
                              r"if \(ran\)\s*\{[^}]*FinishedPictureResult::WrittenOrdered;[^}]*"
                              r"if \(unmodifiedCopySource\) Late::finishedPictureOutcome\.source = capturedBridgeSource;")
        self.assertIn("if (outcome.source && outcome.source != source->snapshot.rawSource) return;", join)

    def test_private_queue_and_variant_lifetime_is_not_bridge_continuity(self):
        ready = body(self.late, "PictureHistoryReady")
        app = body(self.late, "ApplyToFinishedPictureInternal")
        self.assertIn("pictureFlowFinishedVariant != finishedVariant", ready)
        self.assertRegex(ready, r"(?s)for \(const auto& c : pictureCompletion\).*?if \(!PictureComplete\(c\)\) return false;"
                               r".*?pictureFlow\.reset\(\);.*?pictureFlowQueue = queue;.*?pictureFlowFinishedVariant = finishedVariant;")
        self.assertRegex(ready, r"finishedVariant \? flow->InitForFinishedPicture\(device\.Get\(\)(?:, true)?\) : flow->Init\(device\.Get\(\)\)")
        self.assertIn("PictureHistoryReady(presentQueue, desc, zzzDisplayRequest)", app)
        self.assertRegex(app, r"(?s)zzzHistoryChanged =.*?pictureFlowQueue.*?pictureFlowDesc.*?pictureFlowFinishedVariant")
        self.assertRegex(app, r"(?s)zzzGap =.*?zzzPicture\.owner.*?ordinal \+ 1 != captureEpoch.*?slot\.frame\.Reset")

    def test_generated_present_does_not_claim_the_current_source_again(self):
        app = body(self.late, "ApplyToFinishedPictureInternal")
        self.assertRegex(self.wrapped, r"(?s)sourcePresent = willPresent && !providerOutput;.*?if \(sourcePresent\)\s*{"
                                       r".*?fg == nullptr \|\| !fg->IsActive\(\) \|\| fg->IsPaused\(\).*?ApplyToFinishedPicture\(")
        self.assertRegex(self.fg, r"(?s)if \(fgPresentAdmitted \|\| zzzNrSourcePresent\).*?ApplyToFinishedPicture\(This, gameQueue\)"
                                  r".*?if \(fgPresentAdmitted && !starRailSourceFallback\).*?fg->Present\(\)")
        self.assertRegex(app, r"(?s)FreshSuccessfulSource\(Late::zzzSource\.attempt,\s*Late::zzzSource\.completedAttempt,"
                              r"\s*Late::zzzSource\.claimedAttempt, Late::zzzSource\.succeeded\).*?"
                              r"zzzSource\.claimedAttempt = Late::zzzSource\.completedAttempt;.*?slot\.commands->Reset\(")

    def test_pq_does_not_report_write_after_failed_final_encode(self):
        app = body(self.late, "ApplyToFinishedPictureInternal")
        self.assertRegex(app, r"(?s)if \(pq && colorReady .*?conversion\.Mode = 1;.*?if \(g_compose->DispatchResidualPass"
                              r".*?CopyResource\(color\.Get\(\), slot\.encoded\.Get\(\)\);.*?pqOutputWritten = true;\s*}"
                              r"\s*else if \(displayRecorded\)\s*{\s*displayRecorded = displayHistoryUsed = false;")
        self.assertRegex(app, r"(?s)HasFinalWrite\(\s*g_nr\.successfulDispatches > before, pq, pqOutputWritten\);"
                              r".*?if \(ran\).*?FinishedPictureResult::WrittenOrdered.*?else.*?FinishedPictureResult::NoWrite")

    def test_finished_inspector_uses_actual_bucket_output_without_generic_history_inputs(self):
        producer = body(self.late, "CaptureZzzFinishedHistory")
        self.assertIn("compare.colour = zzzDisplay.bucket.Corrected()", producer)
        self.assertIn("compare.contribution = fresh", producer)
        self.assertIn("compare.compareFreshAnswer = true", producer)
        self.assertRegex(producer, r"(?s)if \(token\.historyView == 0\).*?if \(token\.historyView == 4 \|\| token\.historyView == 5\).*?"
                                   r"image\.colour = token\.historyView == 4 \? fresh : zzzDisplay\.bucket\.Corrected\(\).*?"
                                   r"else\s*\{\s*GuideCapture::PreviewUnavailable\(")
        self.assertNotIn("DispatchDetailReuse(", producer)
        self.assertRegex(body(self.reuse, "CaptureContribution"), r"^\s*if\s*\(zzzFinishedHistoryPreview\)\s*return\s*;")


if __name__ == "__main__":
    unittest.main(verbosity=2)
