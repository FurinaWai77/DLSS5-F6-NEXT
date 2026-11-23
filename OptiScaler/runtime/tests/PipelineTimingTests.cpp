#include <runtime/PipelineTiming.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace
{
void Check(bool cond, const char* msg)
{
    if (!cond)
    {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        std::exit(1);
    }
}
} // namespace

int main()
{
    PipelineTiming::ResetForTest();

    // Unpopulated stages are not fresh.
    Check(!PipelineTiming::ReadStage(PipelineTiming::Stage::SrGpu).fresh, "unpopulated stage should not be fresh");
    Check(!PipelineTiming::ReadBlock(PipelineTiming::BlockSource::BeforeSrWait).fresh, "unpopulated block should not be fresh");

    // Reject NaN, negative, and out-of-range values.
    PipelineTiming::PublishStage(PipelineTiming::Stage::SrGpu, std::numeric_limits<double>::quiet_NaN());
    PipelineTiming::PublishStage(PipelineTiming::Stage::SrGpu, -1.0);
    PipelineTiming::PublishStage(PipelineTiming::Stage::SrGpu, 9999.0);
    Check(!PipelineTiming::ReadStage(PipelineTiming::Stage::SrGpu).fresh, "invalid stage values must be ignored");

    // Publish valid stage samples and verify EMA + freshness.
    PipelineTiming::PublishStage(PipelineTiming::Stage::SrGpu, 2.0);
    auto s1 = PipelineTiming::ReadStage(PipelineTiming::Stage::SrGpu);
    Check(s1.fresh && s1.samples == 1, "first valid stage sample");
    Check(std::fabs(s1.lastMs - 2.0) < 0.01 && std::fabs(s1.emaMs - 2.0) < 0.01, "first EMA equals sample");

    PipelineTiming::PublishStage(PipelineTiming::Stage::SrGpu, 10.0);
    auto s2 = PipelineTiming::ReadStage(PipelineTiming::Stage::SrGpu);
    Check(s2.fresh && s2.samples == 2, "second valid stage sample");
    Check(std::fabs(s2.lastMs - 10.0) < 0.01 && std::fabs(s2.emaMs - 3.0) < 0.05, "EMA smooths step");

    // Record CPU blocking events and verify peak retention.
    PipelineTiming::RecordCpuBlock(PipelineTiming::BlockSource::BeforeSrWait, 12.5);
    PipelineTiming::RecordCpuBlock(PipelineTiming::BlockSource::BeforeSrWait, 3.2);
    auto b = PipelineTiming::ReadBlock(PipelineTiming::BlockSource::BeforeSrWait);
    Check(b.fresh && b.count == 2, "block count");
    Check(std::fabs(b.lastMs - 3.2) < 0.01, "block lastMs tracks latest");
    Check(std::fabs(b.peakMs - 12.5) < 0.01, "block peakMs retains max");

    // QPC monotonicity sanity check.
    const auto t0 = PipelineTiming::QpcNow();
    const auto t1 = PipelineTiming::QpcNow();
    Check(t0 > 0 && t1 >= t0, "QPC monotonic");
    Check(PipelineTiming::QpcDeltaMs(t0, t1) >= 0.0, "QPC delta non-negative");
    Check(PipelineTiming::QpcDeltaMs(100, 50) == 0.0, "QPC backward delta clamped");

    std::printf("PipelineTimingTests PASSED\n");
    return 0;
}
