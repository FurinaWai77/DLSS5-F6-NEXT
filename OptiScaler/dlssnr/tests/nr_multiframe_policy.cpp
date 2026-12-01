// SPDX-License-Identifier: GPL-3.0-or-later
#include <dlssnr/NrJitterSchedule.h>
#include <dlssnr/NrMultiFramePolicy.h>

#include <cmath>
#include <cstdio>
#include <limits>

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

bool Near(double a, double b, double eps = 1e-5)
{
    return std::abs(a - b) <= eps;
}

void TestModelExtentAlignment()
{
    using namespace DlssNr::MultiFrame;

    const auto off = ComputeModelExtent(2560, 1600, Mode::Off);
    Check(off.width == 2560 && off.height == 1600, "Off mode preserves 1:1 reconstruction extent");

    const auto b2 = ComputeModelExtent(2560, 1600, Mode::Balanced2x);
    Check(b2.width % 16 == 0 && b2.height % 16 == 0, "Balanced2x aligns both axes to 16px Swin window");
    const double ratio2 = (double(b2.width) * b2.height) / (2560.0 * 1600.0);
    Check(ratio2 > 0.47 && ratio2 < 0.53, "Balanced2x targets ~50% model pixel count");

    const auto p3 = ComputeModelExtent(2560, 1600, Mode::Performance3x);
    Check(p3.width % 16 == 0 && p3.height % 16 == 0, "Performance3x aligns both axes to 16px Swin window");
    const double ratio3 = (double(p3.width) * p3.height) / (2560.0 * 1600.0);
    Check(ratio3 > 0.30 && ratio3 < 0.37, "Performance3x targets ~33% model pixel count");

    const auto u4 = ComputeModelExtent(2560, 1600, Mode::Ultra4x);
    Check(u4.width == 1280 && u4.height == 800, "Ultra4x maps 2560x1600 cleanly to 1280x800 (25% pixels)");

    const auto tiny = ComputeModelExtent(96, 96, Mode::Ultra4x);
    Check(tiny.width == 96 && tiny.height == 96, "Tiny reconstruction extent refuses degenerate downscale");
}

void TestZeroCentroidJitterAndMvDelta()
{
    using namespace DlssNr::MultiFrame;

    // Every consecutive pair (0+1, 2+3) and full 4-frame cycle must have zero centroid drift.
    const auto j0 = JitterForPhase(0, true);
    const auto j1 = JitterForPhase(1, true);
    const auto j2 = JitterForPhase(2, true);
    const auto j3 = JitterForPhase(3, true);
    Check(Near(j0.x + j1.x, 0.0) && Near(j0.y + j1.y, 0.0), "Phase pair (0,1) has zero centroid drift");
    Check(Near(j2.x + j3.x, 0.0) && Near(j2.y + j3.y, 0.0), "Phase pair (2,3) has zero centroid drift");
    Check(Near(j0.x + j1.x + j2.x + j3.x, 0.0) && Near(j0.y + j1.y + j2.y + j3.y, 0.0),
          "Full 4-phase cycle has zero centroid drift");

    // Verify exact MV delta sign: static object at u_world = 1.5 / 2000 (modelSize = 1000):
    //   q_prev = 0.75 - 0.5 - j0 = 0.50; q_curr = 0.75 - 0.5 - j1 = 0.00
    //   => mv_model = q_prev - q_curr = +0.50 = j1 - j0.
    const auto mvDelta = ModelMvDeltaPixels(j1, j0, true);
    Check(Near(mvDelta.x, 0.50) && Near(mvDelta.y, 0.50),
          "Model MV jitter delta matches exact prev_q - curr_q = j_curr - j_prev sign");

    const auto mvReset = ModelMvDeltaPixels(j1, j0, false);
    Check(Near(mvReset.x, 0.0) && Near(mvReset.y, 0.0), "Discontinuous/reset frame emits zero MV jitter delta");
}

void TestPhaseTrackerHoldFreezeAndAsyncPolicy()
{
    using namespace DlssNr::MultiFrame;

    // 1. Multi-frame supersedes edge compression when requested under <= 1.0x workScale.
    Check(ShouldSupersedeSpatialCompression(true, Mode::Ultra4x, false, 0.85f, true, false),
          "4x MultiFrame supersedes SpatialCompression when workScale <= 1.0");
    Check(!ShouldSupersedeSpatialCompression(true, Mode::Off, false, 0.85f, true, false),
          "Off mode leaves SpatialCompression untouched");
    Check(!ShouldSupersedeSpatialCompression(true, Mode::Ultra4x, false, 1.25f, true, false),
          "Supersampling does not supersede SpatialCompression");

    // 2. PlanExtent does not mutate PhaseTracker; freezeJitter emits (0,0) and exact resume delta.
    PhaseTracker tracker;
    PolicyInputs in {};
    in.reconstructionEnabled = true;
    in.requestedMode = Mode::Balanced2x;
    in.reconWidth = 1920;
    in.reconHeight = 1200;
    in.contractHash = 0xCAFE1234ull;

    const auto probe = PlanExtent(in);
    const auto f0 = tracker.Step(in, false);
    Check(probe.active && f0.phaseIndex == 0 && Near(f0.jitter.x, -0.25),
          "Stateless PlanExtent query does not advance PhaseTracker before real evaluation");

    // Freeze jitter on frame 1 -> emits (0,0), delta = 0 - (-0.25) = +0.25.
    const auto fFrozen = tracker.Step(in, true);
    Check(Near(fFrozen.jitter.x, 0.0) && Near(fFrozen.jitter.y, 0.0) &&
          Near(fFrozen.modelMvDelta.x, 0.25) && Near(fFrozen.modelMvDelta.y, 0.25),
          "Frozen frame (calibration/hold) zeroes jitter and compensates prev phase cleanly");

    // Resume on next frame -> emits phase 1 (+0.25, +0.25), delta = (+0.25 - 0.0) = +0.25 (NOT +0.50!).
    const auto fResume = tracker.Step(in, false);
    Check(fResume.phaseIndex == 1 && Near(fResume.jitter.x, 0.25) &&
          Near(fResume.modelMvDelta.x, 0.25) && Near(fResume.modelMvDelta.y, 0.25),
          "Resuming after frozen frame computes exact MV delta from actual zero jitter");

    // 3. Phase 3 Async NR Decision Policy
    AsyncPolicyInputs a {};
    a.asyncRequested = true;
    a.asyncAvailable = true;
    a.canLaunchSlot = true;

    a.historyValid = false;
    const auto dBoot = DecideAsyncFrame(a);
    Check(dBoot.action == AsyncAction::SyncBootstrap && !dBoot.launchNewAsync,
          "Cold start uses SyncBootstrap before async cadence");

    a.historyValid = true;
    const auto dLaunch = DecideAsyncFrame(a);
    Check(dLaunch.action == AsyncAction::ReprojectOnly && dLaunch.launchNewAsync,
          "Steady frame launches async job and reprojects without blocking");

    a.hasInFlightSlot = true;
    a.canLaunchSlot = false;
    const auto dFlight = DecideAsyncFrame(a);
    Check(dFlight.action == AsyncAction::ReprojectOnly && !dFlight.launchNewAsync,
          "In-flight async job triggers ReprojectOnly without launching second overlapping job");

    a.hasInFlightSlot = false;
    a.hasCompletedSlot = true;
    a.completedMatchesContract = true;
    a.completedSteps = 2;
    a.canLaunchSlot = true;
    const auto dInject = DecideAsyncFrame(a);
    Check(dInject.action == AsyncAction::AsyncInject && dInject.launchNewAsync && !dInject.discardCompleted,
          "Completed matching async job triggers AsyncInject + chains next async launch");

    // Reset while in flight must drain safely on ReprojectOnly and never evaluate sync concurrently!
    a.reset = true;
    a.hasInFlightSlot = true;
    a.hasCompletedSlot = true;
    const auto dResetFlight = DecideAsyncFrame(a);
    Check(dResetFlight.action == AsyncAction::ReprojectOnly && !dResetFlight.launchNewAsync && dResetFlight.discardCompleted,
          "Reset during in-flight async drains safely without concurrent feature evaluation");
}

void TestPhaseTrackerGatingAndContinuity()
{
    using namespace DlssNr::MultiFrame;

    PhaseTracker tracker;
    PolicyInputs in {};
    in.reconstructionEnabled = true;
    in.requestedMode = Mode::Balanced2x;
    in.reconWidth = 1968;
    in.reconHeight = 1232;
    in.contractHash = 0x12345678ull;

    const auto f0 = tracker.Plan(in);
    Check(f0.active && f0.phaseIndex == 0 && Near(f0.modelMvDelta.x, 0.0) && Near(f0.modelMvDelta.y, 0.0),
          "First active frame starts at phase 0 with zero MV delta");
    Check(f0.modelWidth < f0.reconWidth && f0.modelHeight < f0.reconHeight,
          "Active multi-frame plan reduces model grid below reconstruction grid");

    const auto f1 = tracker.Plan(in);
    Check(f1.active && f1.phaseIndex == 1 && Near(f1.modelMvDelta.x, 0.50) && Near(f1.modelMvDelta.y, 0.50),
          "Second consecutive frame advances to phase 1 with exact MV delta");

    // Reset restarts phase to 0 and clears MV delta.
    auto resetIn = in;
    resetIn.reset = true;
    const auto fReset = tracker.Plan(resetIn);
    Check(fReset.active && fReset.phaseIndex == 0 && Near(fReset.modelMvDelta.x, 0.0),
          "Reset restarts phase to 0 and zeroes MV delta");

    // Spatial compression, Vulkan, and supersampling cleanly gate multi-frame off.
    auto spIn = in; spIn.spatialCompression = true;
    Check(!tracker.Plan(spIn).active, "Edge compression cleanly disables sub-res multi-frame");
    auto vkIn = in; vkIn.vulkanGame = true;
    Check(!tracker.Plan(vkIn).active, "Vulkan deferred gate keeps multi-frame inactive");
    auto ssIn = in; ssIn.workScale = 1.25f;
    Check(!tracker.Plan(ssIn).active, "Supersampling (>1.0x) cleanly disables sub-res multi-frame");
}

void TestLatencyWindowNearestRank()
{
    using namespace DlssNr::MultiFrame;

    LatencyWindow<32> win;
    for (int i = 1; i <= 20; ++i)
        win.Push(static_cast<double>(i));
    // Non-finite and negative values must be ignored.
    win.Push(-5.0);
    win.Push(std::numeric_limits<double>::quiet_NaN());
    win.Push(std::numeric_limits<double>::infinity());

    const auto s = win.Summarize();
    Check(s.samples == 20, "LatencyWindow ignores negative/non-finite readings");
    Check(Near(s.meanMs, 10.5), "LatencyWindow computes exact mean");
    Check(Near(s.p50Ms, 10.0), "LatencyWindow computes nearest-rank P50 (ceil(0.5*20)=10th -> 10.0)");
    Check(Near(s.p95Ms, 19.0), "LatencyWindow computes nearest-rank P95 (ceil(0.95*20)=19th -> 19.0)");

    // Verify bimodal sawtooth (10x 10ms + 10x 25ms) has P95=25ms while uniform 16ms has P95=16ms.
    LatencyWindow<32> sawtooth, uniform;
    for (int i = 0; i < 20; ++i)
    {
        sawtooth.Push((i % 2 == 0) ? 25.0 : 10.0);
        uniform.Push(16.0);
    }
    Check(Near(sawtooth.Summarize().p95Ms, 25.0) && Near(uniform.Summarize().p95Ms, 16.0),
          "Nearest-rank P95 proves uniform per-frame amortization beats bimodal sawtooth skipping");
}

} // namespace

int main()
{
    std::printf("=== Multi-Frame NR Policy & Jitter Schedule Suite ===\n");
    TestModelExtentAlignment();
    TestZeroCentroidJitterAndMvDelta();
    TestPhaseTrackerGatingAndContinuity();
    TestPhaseTrackerHoldFreezeAndAsyncPolicy();
    TestLatencyWindowNearestRank();
    if (gFailures > 0)
    {
        std::printf("FAILED: %d check(s) failed.\n", gFailures);
        return 1;
    }
    std::printf("ALL CHECKS PASSED!\n");
    return 0;
}
