#include <integration/HoYoShadeFilterTiming.h>
#include <integration/HoYoShadeGpuTiming.h>
#include <integration/HoYoShadeExternalBatch.h>
#include <dxgi1_4.h>
#include <cstdio>
#include <cstdlib>

using namespace HoYoShade::Diagnostics;
using Microsoft::WRL::ComPtr;

namespace
{
unsigned checks = 0;
void Check(bool condition, const char* message)
{
    ++checks;
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

constexpr FilterSource source{12, 8, 42, 7};
constexpr FilterRuntime runtime{23, 5, 92, 4};

void TestCadence(uint64_t frameInterval)
{
    FilterTiming timing;
    timing.BeginSource(source, true);
    timing.BindRuntime(runtime);
    std::optional<FilterProbe> inFlight;
    std::optional<uint64_t> lastProbeAt;
    unsigned probes = 0;
    for (uint64_t frame = 1; frame <= 605; ++frame) {
        const auto now = frame * frameInterval;
        timing.BeginSource(source, true);
        timing.BindRuntime(runtime);
        if (inFlight) {
            Check(timing.Complete(*inFlight, 2.7, now), "completed previous source frame");
            ++probes;
        }
        const auto view = timing.Read(FilterAttempt::EffectsSubmitted, now, now, true);
        Check(view.sample.has_value() == (frame > 1), "no sampling hole at normal or slow frame rate");
        if (view.sample)
            Check(view.sample->milliseconds == 2.7 && view.sample->frame < frame &&
                view.sample->ageMs == now - view.sample->frame * frameInterval, "exact sample age and source frame, not the current frame");
        inFlight = timing.Probe(now, frame);
        Check(inFlight.has_value() == (!lastProbeAt || now - *lastProbeAt >= FilterSampleIntervalMs), "probes bounded by elapsed time");
        if (inFlight) lastProbeAt = now;
    }
    Check(probes > 3 && probes < 600, "probes independent of first-three/every-600 logging");
}

void TestRetention()
{
    FilterTiming timing;
    timing.BeginSource(source, true);
    Check(!timing.Probe(0, 1), "no identity, no query");
    timing.BindRuntime(runtime);
    const auto first = timing.Probe(0, 1);
    Check(first.has_value() && !timing.Probe(FilterSampleIntervalMs - 1, 2), "first and interval boundary");
    Check(!timing.Read(FilterAttempt::EffectsSubmitted, 1, 1, true).sample, "submission alone is not a duration");
    Check(!timing.Complete(*first, -1.0, 3) && !timing.Complete(*first, INFINITY, 3) &&
          !timing.Complete(*first, NAN, 3), "reject invalid readings");
    Check(timing.Complete(*first, 0.0, 3), "zero hardware duration is a valid sample");
    const auto measured = timing.Read(FilterAttempt::EffectsSubmitted, 3, FilterSampleMaxAgeMs, true);
    Check(measured.sample && measured.sample->milliseconds == 0.0 && measured.sample->ageMs == FilterSampleMaxAgeMs &&
        measured.sample->source == source && measured.sample->runtime == runtime, "bounded last measurement preserves source, including zero");
    Check(!timing.Read(FilterAttempt::EffectsSubmitted, 4, FilterSampleMaxAgeMs + 1, true).sample, "expires by recording time, not readback time");
    Check(!timing.Read(FilterAttempt::EffectsSubmitted, 4, 4, false).sample, "cannot display on unmeasured or replaced runtime");
    const auto skipped = timing.Read(FilterAttempt::NotExecuted, 4, 4, true);
    Check(!skipped.sample && skipped.attempt == FilterAttempt::NotExecuted, "known skipped attempt is not a missing sample or a zero");
    const auto uncertain = timing.Read(FilterAttempt::Unknown, 4, 4, true);
    Check(!uncertain.sample && uncertain.attempt == FilterAttempt::Unknown, "uncertain recording cannot prove a skipped attempt");
    Check(timing.Read(FilterAttempt::NotExecuted, 4, FilterSampleMaxAgeMs + 5, true).attempt == FilterAttempt::Unknown,
        "expired skip is not current evidence");
    Check(ClassifyFilterAttempt(true, false, 2) == FilterAttempt::EffectsSubmitted &&
        ClassifyFilterAttempt(true, false, 0) == FilterAttempt::NotExecuted &&
        ClassifyFilterAttempt(false, true, 0) == FilterAttempt::NotExecuted &&
        ClassifyFilterAttempt(false, true, 2) == FilterAttempt::Unknown &&
        ClassifyFilterAttempt(false, false, 2) == FilterAttempt::Unknown, "submission witness separates skipped and unknown");

    const auto pending = timing.Probe(FilterSampleIntervalMs, 2);
    Check(pending.has_value(), "wall-clock deadline permits next query");
    Check(!timing.Complete(*pending, 2.7, pending->recordedAt + FilterSampleMaxAgeMs + 1), "late completion does not revive stale sample");
    timing.BeginSource({source.stream, source.generation + 1, source.consumerQueue, source.settings}, true);
    timing.BindRuntime(runtime);
    timing.BeginSource(source, true);
    timing.BindRuntime(runtime);
    Check(!timing.Complete(*pending, 2.7, 300), "source A-B-A cannot publish old in-flight A");
    const auto newSource = timing.Probe(301, 3);
    Check(newSource.has_value() && timing.Complete(*newSource, 2.7, 302), "new source acquires immediately");
    timing.BindRuntime({runtime.identity, runtime.generation + 1, runtime.effectsQueue, runtime.selectionRevision});
    Check(!timing.Read(FilterAttempt::EffectsSubmitted, 303, 303, true).sample && !timing.Complete(*newSource, 2.7, 303),
        "same runtime pointer with new generation cannot inherit duration");
    const auto reloaded = timing.Probe(303, 4);
    Check(reloaded.has_value(), "runtime replacement requests its own query");
    timing.BindRuntime({runtime.identity, runtime.generation + 1, runtime.effectsQueue, runtime.selectionRevision + 1});
    Check(!timing.Complete(*reloaded, 2.7, 304), "selection reload revokes delayed readings");
    const auto afterReload = timing.Probe(304, 5);
    Check(afterReload.has_value(), "new selection requests its own query");
    timing.BeginSource(source, false);
    Check(!timing.Complete(*afterReload, 2.7, 305), "untimed path interrupts timing continuity even with the same source ID");
    timing.BindRuntime(runtime);
    const auto beforeSettings = timing.Probe(305, 6);
    Check(beforeSettings.has_value(), "reacquire timing after the untimed path");
    timing.BeginSource({source.stream, source.generation, source.consumerQueue, source.settings + 1}, true);
    Check(!timing.Complete(*beforeSettings, 2.7, 306), "settings generation change revokes delayed readings");
    timing.BindRuntime(runtime);
    const auto older = timing.Probe(306, 7);
    const auto newer = timing.Probe(306 + FilterSampleIntervalMs, 8);
    Check(older && newer && timing.Complete(*newer, 3.1, 307 + FilterSampleIntervalMs) &&
        !timing.Complete(*older, 2.7, 308 + FilterSampleIntervalMs), "out-of-order retirement does not rewind the display");
    timing.BindRuntime({runtime.identity, runtime.generation, runtime.effectsQueue + 1, runtime.selectionRevision});
    Check(!timing.Read(FilterAttempt::EffectsSubmitted, 310, 310, true).sample && !timing.Complete(*newer, 3.1, 600),
        "a different effect queue cannot inherit the sample");
}

enum class Replay { None, SameQueue, OtherQueue, DuplicateBatch };

void TestQueries(bool external, bool sealBeforeCompletion = false, Replay replay = Replay::None)
{
    ComPtr<IDXGIFactory4> factory;
    Check(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))), "DXGI factory");
    ComPtr<IDXGIAdapter> adapter;
    Check(SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter))), "WARP adapter");
    ComPtr<ID3D12Device> device;
    Check(SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))), "WARP device");
    D3D12_COMMAND_QUEUE_DESC queueDesc{};
    queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    ComPtr<ID3D12CommandQueue> queue;
    Check(SUCCEEDED(device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&queue))), "effect queue");
    ComPtr<ID3D12Fence> fence;
    Check(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))), "effect fence");
    ComPtr<ID3D12CommandAllocator> allocator;
    Check(SUCCEEDED(device->CreateCommandAllocator(queueDesc.Type, IID_PPV_ARGS(&allocator))), "allocator");
    ComPtr<ID3D12GraphicsCommandList> list;
    Check(SUCCEEDED(device->CreateCommandList(0, queueDesc.Type, allocator.Get(), nullptr, IID_PPV_ARGS(&list))), "list");
    auto sourceKey = source;
    auto runtimeKey = runtime;
    HoYoShade::ExternalBatch::Recording recording(list.Get());
    ComPtr<ID3D12Fence> gate;
    if (external) {
        sourceKey.consumerQueue = runtimeKey.effectsQueue = 0;
        Check(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate))), "caller test gate");
        recording.Prepared(gate.Get(), 0);
        Check(!recording.TimingQueue(false), "recording has no caller queue before Execute");
    }
    FilterTiming timing;
    timing.BeginSource(sourceKey, true);
    timing.BindRuntime(runtimeKey);
    if (external) Check(!timing.Probe(50, 7), "owned queue mode cannot use an unbound caller list");
    const auto probe = timing.Probe(50, 7, external ? FilterTiming::QueueBinding::CallerAtSubmit : FilterTiming::QueueBinding::Known);
    Check(probe.has_value(), "probe before the list is submitted");
    GpuTiming queries;
    Check(external ? queries.Init(*device.Get()) : queries.Init(*device.Get(), *queue.Get()), "production query heap");
    queries.Stamp(*list.Get(), GpuTiming::Input);
    queries.Stamp(*list.Get(), GpuTiming::Effects);
    queries.Stamp(*list.Get(), GpuTiming::Output);
    queries.Stamp(*list.Get(), GpuTiming::End);
    queries.Resolve(*list.Get());
    Check(SUCCEEDED(list->Close()), "record exact four timestamps");
    ID3D12CommandList* batch[] = {list.Get(), list.Get()};
    if (external) {
        Check(SUCCEEDED(queue->Wait(gate.Get(), 1)), "hold caller GPU execution");
        Check(recording.Begin(queue.Get(), replay == Replay::DuplicateBatch ? 2 : 1, batch), "recognize exact caller list");
        Check(!recording.TimingQueue(false), "in-flight Execute is not a submission receipt");
    }
    queue->ExecuteCommandLists(1, batch);
    Check(fence->GetCompletedValue() == 0, "Execute CPU return is not a fence witness");
    if (external) {
        recording.Submitted(queue.Get());
        Check((recording.TimingQueue(false).Get() == queue.Get()) == (replay != Replay::DuplicateBatch) && !recording.TimingQueue(true),
              "submission identifies caller queue but cannot expose readback");
        if (sealBeforeCompletion) {
            recording.Reset(list.Get());
            bool pending = false;
            Check(!recording.TimingQueue(true, &pending) && pending, "closing replay cannot replace the caller GPU fence");
        }
        Check(SUCCEEDED(gate->Signal(1)), "release caller GPU execution");
    }
    Check(SUCCEEDED(queue->Signal(fence.Get(), 1)), "signal the same effect queue");
    const HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    Check(event && SUCCEEDED(fence->SetEventOnCompletion(1, event)), "test-only fence wait setup");
    Check(WaitForSingleObject(event, 10000) == WAIT_OBJECT_0 && fence->GetCompletedValue() == 1, "GPU completes exact timestamp batch");
    CloseHandle(event);
    if (replay != Replay::None) {
        if (replay != Replay::DuplicateBatch) {
            auto replayQueue = queue;
            if (replay == Replay::OtherQueue)
                Check(SUCCEEDED(device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(replayQueue.ReleaseAndGetAddressOf()))), "alternate replay queue");
            Check(recording.Begin(replayQueue.Get(), 1, batch), "the lifetime monitor admits replay");
            replayQueue->ExecuteCommandLists(1, batch);
            recording.Submitted(replayQueue.Get());
            Check(SUCCEEDED(replayQueue->Signal(fence.Get(), 2)), "replay has its own actual tail");
            const auto replayEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            Check(replayEvent && SUCCEEDED(fence->SetEventOnCompletion(2, replayEvent)) &&
                WaitForSingleObject(replayEvent, 10000) == WAIT_OBJECT_0, "replay GPU execution completes");
            CloseHandle(replayEvent);
        }
        recording.Reset(list.Get());
        Check(recording.Complete() && !recording.TimingQueue(false) && !recording.TimingQueue(true),
              "an ambiguous list retires safely but supplies no single-frame timing");
        return;
    }
    if (external && !sealBeforeCompletion) {
        bool pending = false;
        Check(!recording.TimingQueue(true, &pending) && pending, "a completed batch remains executable until Reset");
        recording.Reset(list.Get());
    }
    std::array<double, 3> intervals{};
    const auto actualQueue = recording.TimingQueue(true);
    Check(!external || actualQueue.Get() == queue.Get(), "retired timestamps belong to the caller queue");
    Check(external ? queries.Read(intervals, *actualQueue.Get()) : queries.Read(intervals),
          "production timestamp readback after actual WARP fence");
    for (const double interval : intervals)
        Check(std::isfinite(interval) && interval >= 0.0, "hardware API intervals are finite and monotone");
    if (external) {
        const auto queueKey = reinterpret_cast<uintptr_t>(actualQueue.Get());
        Check(!timing.Complete(*probe, 1.0, 51), "external timing cannot publish without a caller queue");
        const auto total = intervals[0] + intervals[1] + intervals[2];
        Check(timing.Complete(*probe, total, 51, queueKey), "publish externally witnessed hardware duration");
        const auto view = timing.Read(FilterAttempt::EffectsSubmitted, 52, 52, true, queueKey);
        Check(view.sample && view.sample->frame == 7 && view.sample->milliseconds == total &&
              view.sample->source.consumerQueue == queueKey && view.sample->runtime.effectsQueue == queueKey,
              "HUD receives original source sequence and actual timing queue");
        Check(!timing.Read(FilterAttempt::EffectsSubmitted, 52, 52, true, queueKey + 1).sample &&
              !timing.Read(FilterAttempt::NotExecuted, 52, 52, true, queueKey).sample,
              "different caller queue and skipped effects hide the prior measurement");
    }
}
}

int main()
{
    TestCadence(7);
    TestCadence(67);
    TestRetention();
    TestQueries(false);
    TestQueries(true);
    TestQueries(true, true);
    TestQueries(true, false, Replay::SameQueue);
    TestQueries(true, false, Replay::OtherQueue);
    TestQueries(true, false, Replay::DuplicateBatch);
    std::printf("HoYoShadeFilterTimingWarp: %u checks (policy and fenced D3D12 WARP; not game timings)\n", checks);
}
