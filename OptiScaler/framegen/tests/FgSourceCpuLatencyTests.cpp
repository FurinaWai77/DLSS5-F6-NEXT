#include <framegen/FgSourceCpuLatency.h>

#include <cstdio>

using namespace framegen::sourcecpu;

constexpr Present Source {
    .sequence = 7, .capturedMs = 123, .thread = 8, .result = 0,
    .sdkCalled = true, .markerCalled = true, .reflexCalled = true, .limiterCalled = true,
    .simulation = {20, 30}, .sdk = {40, 50}, .marker = {54, 56}, .reflex = {81, 89}, .limiter = {91, 94},
    .markerEnd = 60, .cleanupEnd = 70, .unlockEnd = 80, .tailEnd = 100
};

constexpr auto SampleForSource = Build(Source);
static_assert(SampleForSource.sequence == 7 && SampleForSource.thread == 8 && SampleForSource.capturedMs == 123);
static_assert(SampleForSource.At(Stage::Simulation).interval.end == 30);
static_assert(SampleForSource.At(Stage::SdkPresent).interval.begin == 40);
static_assert(SampleForSource.At(Stage::PostSdk).interval.Contains(SampleForSource.At(Stage::PresentEndMarker).interval));
static_assert(SampleForSource.At(Stage::Cleanup).interval.begin == 60);
static_assert(SampleForSource.At(Stage::Unlock).interval.end == 80);
static_assert(SampleForSource.At(Stage::ReflexSleep).interval.begin == 81);
static_assert(SampleForSource.At(Stage::FrameLimiter).interval.end == 94);
static_assert(!Build({}).sequence);
static_assert(!Fresh(900, 0) && !Fresh(100, 101) && Fresh(1600, 100) && !Fresh(1601, 100));
static_assert(Due(100, 0) && !Due(349, 100) && Due(350, 100));

constexpr bool RenderJoin()
{
    int source = 0, other = 0;
    RenderTracker tracker;
    tracker.Reset(&source, 10);
    tracker.AddEvaluate({20, 40}, {25, 30}, true);
    const auto frame = tracker.Complete(&source, {50, 60}, 100, 42);
    const auto otherSource = tracker.Complete(&other, {50, 60}, 100, 42);
    tracker.AddEvaluate({41, 45}, {}, true);
    const auto ambiguous = tracker.Complete(&source, {50, 60}, 100, 42);
    tracker.Reset(&source, 60);
    tracker.AddEvaluate({65, 70}, {}, true);
    const auto unfiltered = tracker.Complete(&source, {75, 80}, 101, 42);
    tracker.Reset(&source, 80);
    tracker.AddEvaluate({85, 90}, {}, false);
    const auto failed = tracker.Complete(&source, {95, 100}, 102, 42);
    return frame.At(RenderStage::ReturnToEvaluate).interval.begin == 10 &&
        frame.At(RenderStage::EvaluateToBeforeSr).interval.end == 25 &&
        frame.At(RenderStage::BeforeSr).interval.end == 30 &&
        frame.At(RenderStage::EvaluateTail).interval.end == 40 &&
        frame.At(RenderStage::EvaluateToPresent).interval.end == 50 &&
        frame.At(RenderStage::ReturnToReturn).interval.end == 60 &&
        otherSource.At(RenderStage::ReturnToReturn).observation == Observation::Unknown &&
        ambiguous.At(RenderStage::BeforeSr).observation == Observation::Unknown &&
        unfiltered.At(RenderStage::BeforeSr).observation == Observation::NotCalled &&
        unfiltered.At(RenderStage::EvaluateTail).interval.begin == 65 &&
        failed.At(RenderStage::ReturnToEvaluate).observation == Observation::Unknown;
}
static_assert(RenderJoin());

int main()
{
    auto present = Source;
    present.simulation = {20, 55};
    present.marker = {49, 55};
    present.reflex = {79, 85};
    present.limiter = {82, 85};
    const auto inconsistent = Build(present);
    if (inconsistent.At(Stage::Simulation).observation != Observation::Unknown ||
        inconsistent.At(Stage::PresentEndMarker).observation != Observation::Unknown ||
        inconsistent.At(Stage::ReflexSleep).observation != Observation::Unknown ||
        inconsistent.At(Stage::FrameLimiter).observation != Observation::Unknown)
        return 1;

    present = Source;
    present.markerCalled = present.reflexCalled = false;
    present.limiter = {91, 91};
    const auto skipped = Build(present);
    if (skipped.At(Stage::PresentEndMarker).observation != Observation::NotCalled ||
        skipped.At(Stage::ReflexSleep).observation != Observation::NotCalled ||
        skipped.At(Stage::FrameLimiter).observation != Observation::Measured ||
        skipped.At(Stage::FrameLimiter).interval.begin != skipped.At(Stage::FrameLimiter).interval.end)
        return 2;

    present = Source;
    present.sdkCalled = present.markerCalled = present.reflexCalled = present.limiterCalled = false;
    const auto noForward = Build(present);
    if (noForward.At(Stage::SdkPresent).observation != Observation::NotCalled ||
        noForward.At(Stage::PostSdk).observation != Observation::Unknown ||
        noForward.At(Stage::Cleanup).observation != Observation::Measured)
        return 3;

    std::puts("FgSourceCpuLatencyTests PASSED");
    return 0;
}
