#include <integration/HoYoShadeFilterTiming.h>
#include <integration/HoYoShadeGpuTiming.h>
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

void TestQueries()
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
    GpuTiming queries;
    Check(queries.Init(*device.Get(), *queue.Get()), "production query heap and queue frequency");
    queries.Stamp(*list.Get(), GpuTiming::Input);
    queries.Stamp(*list.Get(), GpuTiming::Effects);
    queries.Stamp(*list.Get(), GpuTiming::Output);
    queries.Stamp(*list.Get(), GpuTiming::End);
    queries.Resolve(*list.Get());
    Check(SUCCEEDED(list->Close()), "record exact four timestamps");
    ID3D12CommandList* batch[] = {list.Get()};
    queue->ExecuteCommandLists(1, batch);
    Check(fence->GetCompletedValue() == 0, "Execute CPU return is not a fence witness");
    Check(SUCCEEDED(queue->Signal(fence.Get(), 1)), "signal the same effect queue");
    const HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    Check(event && SUCCEEDED(fence->SetEventOnCompletion(1, event)), "test-only fence wait setup");
    Check(WaitForSingleObject(event, 10000) == WAIT_OBJECT_0 && fence->GetCompletedValue() == 1, "GPU completes exact timestamp batch");
    CloseHandle(event);
    std::array<double, 3> intervals{};
    Check(queries.Read(intervals), "production timestamp readback after actual WARP fence");
    for (const double interval : intervals)
        Check(std::isfinite(interval) && interval >= 0.0, "hardware API intervals are finite and monotone");
}
}

int main()
{
    TestCadence(7);
    TestCadence(67);
    TestRetention();
    TestQueries();
    std::printf("HoYoShadeFilterTimingWarp: %u checks (policy and fenced D3D12 WARP; not game timings)\n", checks);
}
