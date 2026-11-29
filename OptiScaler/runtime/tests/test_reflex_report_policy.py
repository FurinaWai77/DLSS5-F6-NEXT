#!/usr/bin/env python3
"""Run CPU tests of production Reflex report parsing and source Sleep ownership with mock APIs."""
import argparse
import os
from pathlib import Path
import subprocess


PRELUDE = r'''
#include <Windows.h>
#include <unknwn.h>
#include <nvapi.h>
#include <array>
#include <atomic>
#include <cmath>
#include <mutex>
#include <optional>
#include <string>
#include <cstdio>
#include <cstdlib>
#include <utility>
#include <wrl/client.h>
#define FMT_HEADER_ONLY
#include <spdlog/spdlog.h>
#include <runtime/PipelineTiming.h>
#include <runtime/ReflexReportPolicy.h>
#include <runtime/ReflexQueueTiming.h>
#include <native/NativeLowLatencyRule.h>
namespace native::lowlatency {
// INSERT_CPU_TIMING
static SourceCpuTiming sourceCpu;
static SourceCpuTiming ReadSourceCpuTiming();
}
static ULONGLONG tick = 1000;
static ULONGLONG TestTick() { return tick; }
#define GetTickCount64 TestTick
static std::string raw;
template<class... Args>
void Log(fmt::format_string<Args...> format, Args&&... args)
{ raw = fmt::format(format, std::forward<Args>(args)...); }
#define LOG_INFO(...) Log(__VA_ARGS__)
#define LOG_WARN(...) Log(__VA_ARGS__)
namespace magic_enum { template<class T> const char* enum_name(T) { return "mock_status"; } }
struct TimingEntry { double position, length; };
struct State {
    uint64_t reflexFrameId = 0;
    static State& Instance() { static State state; return state; }
};
static bool estimated = false;
namespace Timing = ReflexMarkerTiming;
static Timing::Ledger markerTiming;
static std::mutex markerTimingMutex;
static uintptr_t vkBridgeReportDevice;
static Timing::Device ReportDevice(Timing::Api api, const void* device, bool) {
    std::lock_guard lock(markerTimingMutex);
    return markerTiming.Get(api, reinterpret_cast<uintptr_t>(device));
}
namespace GpuTimeline {
    enum class Stream : unsigned { Bridge, Nr };
    struct Reading { uint64_t frame = 0, device = 0; double beginUs = 0, endUs = 0; };
    static Reading anchor;
    static std::array<Reading, 2> spans;
    static unsigned reads = 0;
    inline bool Enabled() { return true; }
    inline Reading Anchor(uint64_t frame, IUnknown* device) {
        ++reads;
        return anchor.frame == frame && anchor.device == reinterpret_cast<uintptr_t>(device) ? anchor : Reading{};
    }
    inline Reading Read(Stream stream, uint64_t frame) {
        ++reads;
        const auto& r = spans[unsigned(stream)]; return r.frame == frame ? r : Reading{};
    }
}
static NV_LATENCY_RESULT_PARAMS d3d {};
static NV_VULKAN_LATENCY_RESULT_PARAMS vk {};
static NvAPI_Status fixtureApiStatus = NVAPI_OK;
static bool gameOwnsDuringReport = false, gameOwnsAfterQuery = false;
static native::lowlatency::SourceCpuTiming native::lowlatency::ReadSourceCpuTiming() {
    return gameOwnsDuringReport ? SourceCpuTiming{} : sourceCpu;
}
struct DeviceStub : IUnknown {
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void**) override { return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { return --refs; }
    ULONG refs = 1;
};
static DeviceStub d3dDevice;
static const auto d3dAddress = reinterpret_cast<uintptr_t>(&d3dDevice);
static std::atomic<uint64_t> _lastFrameId[20] {};
static std::atomic<IUnknown*> _lastDev[20] {};
'''

CLASS_BODY = r'''
    inline static bool _inited = true;
    inline static IUnknown* _lastSleepDev = &d3dDevice;
    inline static IUnknown* _ownSleepDev = nullptr;
    inline static IUnknown* _observedSleepDev = nullptr;
    inline static HANDLE _lastVkSleepDev = nullptr;
    inline static std::atomic<HANDLE> _vkTimingMarkerDevice = nullptr;
    inline static IUnknown* _sourceReportD3D = nullptr;
    inline static HANDLE _sourceReportVulkan = nullptr;
    inline static uint64_t _sourceReportD3DFirstFrame = 0, _sourceReportVulkanFirstFrame = 0;
    inline static bool sourceApiAvailable = true;
    inline static auto o_NvAPI_D3D_GetLatency = +[](IUnknown*, NV_LATENCY_RESULT_PARAMS* out) {
        *out = d3d; gameOwnsDuringReport |= gameOwnsAfterQuery; return fixtureApiStatus;
    };
    inline static auto o_NvAPI_Vulkan_GetLatency = +[](HANDLE, NV_VULKAN_LATENCY_RESULT_PARAMS* out) {
        *out = vk; gameOwnsDuringReport |= gameOwnsAfterQuery; return fixtureApiStatus;
    };
    static bool gameCalledReflex() { return gameOwnsDuringReport; }
    static bool hasSourceReflex(Timing::Api) { return sourceApiAvailable; }
    inline static std::recursive_mutex _sleepModeMutex;
    inline static std::mutex _sleepObservationMutex;
    struct ReportRoute { Timing::Device device; bool markerOnly = false; bool sourcePresentOnly = false; };
    static NvAPI_Status readD3DLatency(IUnknown* dev, NV_LATENCY_RESULT_PARAMS* out, ReportRoute* route) {
        *out = d3d; *route = {markerTiming.Get(Timing::Api::D3D, reinterpret_cast<uintptr_t>(dev)), estimated};
        return fixtureApiStatus;
    }
    static NvAPI_Status readVulkanLatency(HANDLE dev, NV_VULKAN_LATENCY_RESULT_PARAMS* out, ReportRoute* route) {
        *out = vk;
        *route = vkBridgeReportDevice ? ReportRoute{markerTiming.Get(Timing::Api::D3D, vkBridgeReportDevice), true} :
            ReportRoute{markerTiming.Get(Timing::Api::Vulkan, reinterpret_cast<uintptr_t>(dev)), estimated};
        return fixtureApiStatus;
    }
    static bool updateTimingData(TimingReportSnapshot& snapshot);
};
'''

CASES = r'''
static unsigned checks = 0;
static void Check(bool ok, const char* message) {
    ++checks;
    if (!ok) { std::fprintf(stderr, "FAIL %u: %s\n", checks, message); std::exit(1); }
}
template<class Report> static void Fill(Report& report, uint64_t frame, uint64_t begin) {
    report = {}; report.frameID = frame;
    report.simStartTime = begin; report.simEndTime = begin + 100;
    report.renderSubmitStartTime = begin + 100; report.renderSubmitEndTime = begin + 200;
    report.osRenderQueueStartTime = begin + 300; report.osRenderQueueEndTime = begin + 1000;
    report.gpuRenderStartTime = begin + 600; report.gpuRenderEndTime = begin + 1000;
}
int main() {
    using enum Timing::Point;
    using enum Timing::Source;
    ReflexHooks::TimingReportSnapshot snapshot;
    Fill(d3d.frameReport[62], 10, 10000); Fill(d3d.frameReport[63], 11, 12000);
    d3d.frameReport[63].gpuActiveRenderTimeUs = 325;
    const auto device = markerTiming.Begin(Timing::Api::D3D, d3dAddress);
    markerTiming.Accept(device, 11, SimStart, NativeBoundary);
    markerTiming.Accept(device, 11, SimEnd, PresentFallback);
    markerTiming.Accept(device, 11, SubmitStart, PresentFallback);
    markerTiming.Accept(device, 11, SubmitEnd, NativeBoundary);
    markerTiming.Accept(device, 12, SimStart, Application);
    markerTiming.Accept(device, 12, SimEnd, FirstSubmit);
    State::Instance().reflexFrameId = 12; // live, later than the report
    _lastFrameId[SIMULATION_START] = 12;
    _lastDev[SIMULATION_START] = &d3dDevice;
    GpuTimeline::anchor = {10, 7, 5000, 5002};
    GpuTimeline::spans = {{{10, 7, 5101, 5301}, {10, 7, 5301, 5401}}};
    Check(ReflexHooks::updateTimingData(snapshot), "latest report accepted");
    Check(snapshot.frameId == 11 && State::Instance().reflexFrameId == 12,
          "monitor uses the completed report without writing the live marker ID");
    Check(snapshot.simulation == PresentFallback && snapshot.renderSubmit == PresentFallback,
          "delayed report keeps its fallback instead of using the current frame's first submit");
    Check(snapshot.timingData[Simulation] && snapshot.timingData[Simulation]->length == .1,
          "completed source frame has its own positive simulation span while the live frame is ahead");
    Check(snapshot.simulationLatencyMs && *snapshot.simulationLatencyMs == 1.0,
          "valid input latency uses the same completed report's simulation start and GPU end");
    Check(d3dDevice.refs == 1, "D3D query pins and releases only its own reference");
    Check(!snapshot.markerOnly && snapshot.gpuActiveRenderTimeUs == 325u &&
          snapshot.timingData[GpuRender] && snapshot.timingData[BeforeGpu],
          "native CPU estimates never hide measured GPU data");
    Check(snapshot.timingData[BeforeGpu]->length == .3 && snapshot.timingData[OsRenderQueue]->length == .7,
          "graph's GPU-start prefix does not include GPU execution or replace the raw OS interval");
    Check(raw.find("simulation_source=present-fallback") != std::string::npos &&
          raw.find("before_gpu_ms=0.3000") != std::string::npos,
          "raw receipt retains marker provenance and the split before GPU");
    Check(!snapshot.nrGpuMs && !snapshot.bridgeGpuMs, "old enrichment absent on latest snapshot");
    Check(snapshot.timingData[TimeRange]->length == 1000, "raw baseline range selected");
    Check(raw.find("report_index=63 newest_index=63") != std::string::npos, "selection metadata logged");
    Check(raw.find("physical_queue=UNKNOWN display_owner=UNKNOWN") != std::string::npos,
          "raw metadata does not infer physical queue or display owner");

    tick = 1600;
    GpuTimeline::anchor = {11, 7, 5000, 5002};
    GpuTimeline::spans = {{{11, 7, 5101, 5301}, {11, 7, 5301, 7301}}};
    Check(ReflexHooks::updateTimingData(snapshot), "report remains available with unproven matching metadata");
    Check(snapshot.timingData[TimeRange]->length == 1000, "enrichment cannot extend actual Reflex baseline");
    Check(!snapshot.bridgeGpu && !snapshot.bridgeGpuMs && !snapshot.nrGpuMs && !snapshot.nrGpu,
          "same ID/device without report-instance receipt stays unknown");
    Check(raw.find("range_ms=1.0000") != std::string::npos &&
          raw.find("report_begin_us=12000 report_end_us=13000") != std::string::npos,
          "raw range remains driver-only after enrichment");
    Check(raw.find("report_unchanged_ms=600") != std::string::npos,
          "enrichment arrival did not refresh report age");

    d3d.frameReport[62] = d3d.frameReport[63];
    Fill(d3d.frameReport[63], 11, 14000); tick = 2200;
    Check(ReflexHooks::updateTimingData(snapshot) && snapshot.frameId == 11,
          "same ID with different submit/endpoints selects newest valid completion");
    Check(!snapshot.bridgeGpuMs && !snapshot.nrGpuMs && !snapshot.bridgeGpu && !snapshot.nrGpu,
          "same device/ID new report cannot reuse old anchor/span within buffer or across polls");
    Check(raw.find("report_begin_us=14000 report_end_us=15000") != std::string::npos &&
          raw.find("enrichment=unknown_report_instance") != std::string::npos,
          "new report endpoints and absent instance evidence logged");
    d3d.frameReport[63].renderSubmitStartTime += 10;
    d3d.frameReport[63].renderSubmitEndTime += 10; tick = 2600;
    Check(ReflexHooks::updateTimingData(snapshot) && !snapshot.nrGpuMs && !snapshot.bridgeGpuMs,
          "same ID and same outer range with changed submit cannot revive old GPU cache");
    Check(GpuTimeline::reads == 0, "unproven GPU caches are never read for report enrichment");

    tick = 4201;
    Check(!ReflexHooks::updateTimingData(snapshot), "unchanged report expires in actual hook");
    Check(snapshot.frameId == 0 && !snapshot.timingData[TimeRange] && !snapshot.timingData[Simulation] &&
          snapshot.simulation == Unknown && !snapshot.nrGpuMs,
          "stale result clears entire published snapshot without retrying older report");
    d3d.frameReport[63] = {}; tick = 4300;
    Check(ReflexHooks::updateTimingData(snapshot) && snapshot.frameId == 11,
          "invalid newest slot allows next latest valid completion");
    Check(raw.find("skipped_invalid_slots=1") != std::string::npos, "invalid-slot fallback explained");

    d3d.frameReport[63] = {}; d3d.frameReport[63].frameID = 12;
    d3d.frameReport[63].simStartTime = 20000; d3d.frameReport[63].simEndTime = 20100;
    Check(ReflexHooks::updateTimingData(snapshot) && snapshot.frameId == 12, "marker-only latest report kept");
    Check(!snapshot.beforeGpuQueueMs && !snapshot.timingData[OsRenderQueue] && !snapshot.timingData[GpuRender],
          "missing endpoints stay unknown in published snapshot");
    Fill(d3d.frameReport[63], 13, 22000);
    d3d.frameReport[63].gpuRenderStartTime = d3d.frameReport[63].osRenderQueueStartTime - 1;
    Check(ReflexHooks::updateTimingData(snapshot), "non-nested report retains independent intervals");
    Check(!snapshot.beforeGpuQueueMs && snapshot.timingData[OsRenderQueue] && snapshot.timingData[GpuRender],
          "non-nested queue wait remains unknown, not clamped to zero");
    Fill(d3d.frameReport[63], 14, 24000);
    d3d.frameReport[63].osRenderQueueEndTime = UINT64_MAX;
    d3d.frameReport[63].gpuRenderEndTime = UINT64_MAX;
    Check(ReflexHooks::updateTimingData(snapshot), "valid marker pairs survive invalid GPU endpoints");
    Check(!snapshot.beforeGpuQueueMs && !snapshot.timingData[OsRenderQueue] && !snapshot.timingData[GpuRender],
          "sentinel endpoints cannot leak into queue split or timing bars");

    Fill(d3d.frameReport[62], 15, 25000);
    Fill(d3d.frameReport[63], 16, 26000);
    markerTiming.Accept(device, 15, SimStart, Application);
    markerTiming.Accept(device, 16, SimEnd, FirstSubmit);
    d3d.frameReport[62].simEndTime = 0;
    d3d.frameReport[63].simStartTime = 0;
    for (const auto invalid : {uint64_t{0}, UINT64_MAX, uint64_t{26101}}) {
        d3d.frameReport[63].simStartTime = invalid;
        Check(ReflexHooks::updateTimingData(snapshot) && snapshot.frameId == 16 &&
              !snapshot.timingData[Simulation] && snapshot.timingData[RenderSubmit],
              "invalid simulation endpoints stay absent; no borrowing from another frame or hiding valid submit");
        Check(snapshot.simulationLatencyMs.has_value() == (invalid == 26101),
              "zero and sentinel starts cannot become input latency; a valid independent same-row interval can");
    }
    d3d.frameReport[63] = {};
    d3d.frameReport[63].frameID = 17;
    d3d.frameReport[63].presentStartTime = 30000;
    d3d.frameReport[63].presentEndTime = 30100;
    Check(ReflexHooks::updateTimingData(snapshot) && snapshot.frameId == 17 && snapshot.timingData[Present] &&
          !snapshot.timingData[Simulation] && !snapshot.timingData[RenderSubmit],
          "present-only source has a Present span, never a fabricated simulation or submit span");
    fixtureApiStatus = NVAPI_ERROR;
    Check(!ReflexHooks::updateTimingData(snapshot) && snapshot.frameId == 0, "API failure clears prior snapshot");
    fixtureApiStatus = NVAPI_OK; d3d = {};
    Check(!ReflexHooks::updateTimingData(snapshot) && !snapshot.timingData[TimeRange], "empty API response stays unknown");

    markerTiming.Forget(Timing::Api::D3D, d3dAddress);
    const auto replacement = markerTiming.Begin(Timing::Api::D3D, d3dAddress);
    Check(device != replacement, "destroyed and reused pointer has a new generation");
    markerTiming.Accept(device, 11, SimStart, NativeBoundary); // old async acceptance
    markerTiming.Accept(device, 11, SimEnd, PresentFallback);
    Fill(d3d.frameReport[63], 11, 26000);
    Check(ReflexHooks::updateTimingData(snapshot) && snapshot.simulation == Unknown,
          "a new device at the same address cannot inherit marker provenance");
    markerTiming.Accept(replacement, 2, SimStart, NativeBoundary);
    markerTiming.Accept(replacement, 2, SimEnd, PresentFallback);
    ReflexHooks::_lastSleepDev = nullptr; _lastDev[SIMULATION_START] = nullptr;
    ReflexHooks::_vkTimingMarkerDevice = reinterpret_cast<HANDLE>(d3dAddress);
    Fill(vk.frameReport[62], 1, 30000); Fill(vk.frameReport[63], 2, 32000);
    Check(ReflexHooks::updateTimingData(snapshot) && snapshot.frameId == 2 && snapshot.simulation == Unknown,
          "native Vulkan cannot take D3D provenance from an equal address and frame ID");
    const auto vkDevice = markerTiming.Begin(Timing::Api::Vulkan, d3dAddress);
    markerTiming.Accept(vkDevice, 2, SimStart, Application);
    markerTiming.Accept(vkDevice, 2, SimEnd, Application);
    Check(ReflexHooks::updateTimingData(snapshot) && snapshot.simulation == Application,
          "native Vulkan receives only its own marker provenance");
    vkBridgeReportDevice = d3dAddress;
    Check(ReflexHooks::updateTimingData(snapshot) && snapshot.markerOnly && snapshot.simulation == Unknown &&
          !snapshot.beforeGpuQueueMs && !snapshot.timingData[GpuRender] && !snapshot.timingData[OsRenderQueue] &&
          !snapshot.nrGpuMs && !snapshot.gpuActiveRenderTimeUs && snapshot.timingData[TimeRange]->length == 200,
          "Vulkan bridge can return shared emulated rows: never borrow query-device markers or fake GPU");

    for (const auto reportDevice : {replacement, vkDevice}) {
        const bool vulkan = reportDevice.api == Timing::Api::Vulkan;
        ReflexHooks::_sourceReportD3D = vulkan ? nullptr : &d3dDevice;
        ReflexHooks::_sourceReportVulkan = vulkan ? reinterpret_cast<HANDLE>(d3dAddress) : nullptr;
        auto& sourceFirstFrame = vulkan ? ReflexHooks::_sourceReportVulkanFirstFrame : ReflexHooks::_sourceReportD3DFirstFrame;
        sourceFirstFrame = 41;
        const auto checkSourceReports = [&](auto& reports) {
            reports = {};
            auto& rows = reports.frameReport;
            Fill(rows[62], 41, 40000); Fill(rows[63], 42, 42000);
            rows[62].presentStartTime = 40201; rows[62].presentEndTime = 40250;
            rows[63].presentStartTime = 42201; rows[63].presentEndTime = 42250;
            markerTiming.Accept(reportDevice, 41, PresentStart, NativeBoundary);
            markerTiming.Accept(reportDevice, 42, PresentEnd, NativeBoundary);
            tick += 100;
            Check(!ReflexHooks::updateTimingData(snapshot) && !snapshot.timingData[Present],
                  "source report cannot join Present markers from two different frames");
            markerTiming.Accept(reportDevice, 42, PresentStart, NativeBoundary);
            rows[63].presentEndTime = UINT64_MAX;
            Check(!ReflexHooks::updateTimingData(snapshot), "source report rejects an invalid Present endpoint");
            rows[63].presentEndTime = 42250;
            Check(ReflexHooks::updateTimingData(snapshot) && snapshot.frameId == 42 &&
                  snapshot.timingData[Present] && !snapshot.timingData[Simulation] &&
                  !snapshot.timingData[RenderSubmit] && !snapshot.simulationLatencyMs,
                  "a bare Present pair cannot certify simulated or submit spans even if driver fields look valid");
            const auto otherOwner = markerTiming.Begin(reportDevice.api, reportDevice.address + 1);
            markerTiming.Accept(otherOwner, 42, SimStart, NativeBoundary);
            markerTiming.Accept(reportDevice, 41, SimStart, NativeBoundary);
            markerTiming.Accept(reportDevice, 42, SimEnd, FirstSubmit);
            Check(ReflexHooks::updateTimingData(snapshot) && snapshot.frameId == 42 &&
                  !snapshot.timingData[Simulation] && !snapshot.simulationLatencyMs,
                  "an estimated Sim end cannot borrow its start from another owner or frame");
            markerTiming.Accept(reportDevice, 42, SimStart, NativeBoundary);
            rows[63].simEndTime = UINT64_MAX;
            Check(ReflexHooks::updateTimingData(snapshot) && snapshot.timingData[Present] &&
                  !snapshot.timingData[Simulation] && !snapshot.simulationLatencyMs,
                  "invalid estimated Sim timestamps suppress Sim without removing valid Present");
            rows[63].simEndTime = 42100;
            Check(ReflexHooks::updateTimingData(snapshot) && snapshot.frameId == 42 &&
                  snapshot.timingData[Simulation] && snapshot.simulation == FirstSubmit &&
                  std::abs(snapshot.timingData[Simulation]->length * snapshot.timingData[TimeRange]->length - 100.0) < 1e-9,
                  "same owner and same report ID with a trusted first-submit pair expose a 100 us estimated Sim");
            sourceFirstFrame = 43;
            Check(!ReflexHooks::updateTimingData(snapshot) && !snapshot.timingData[Simulation],
                  "owner restart prevents a still-fresh pre-restart estimate from resurfacing");
            sourceFirstFrame = 41;
            tick += 2001;
            Check(!ReflexHooks::updateTimingData(snapshot) && snapshot.frameId == 0 &&
                  !snapshot.timingData[Simulation] && !snapshot.simulationLatencyMs,
                  "expired source report drops estimated simulation instead of caching it");
            sourceFirstFrame = 43;
            Fill(rows[63], 43, 44000);
            rows[63].presentStartTime = 44201; rows[63].presentEndTime = 44250;
            markerTiming.Accept(reportDevice, 43, PresentStart, NativeBoundary);
            markerTiming.Accept(reportDevice, 43, PresentEnd, NativeBoundary);
            gameOwnsAfterQuery = true;
            Check(!ReflexHooks::updateTimingData(snapshot), "a game takeover during query revokes the source report");
            gameOwnsAfterQuery = gameOwnsDuringReport = false;
        };
        if (vulkan) checkSourceReports(vk); else checkSourceReports(d3d);
    }
    using namespace native::lowlatency;
    const auto nativeFrame = (uint64_t{1} << 63) | 71;
    ReflexHooks::_sourceReportD3D = &d3dDevice;
    ReflexHooks::_sourceReportVulkan = nullptr;
    ReflexHooks::_sourceReportD3DFirstFrame = nativeFrame;
    LARGE_INTEGER frequency;
    Check(QueryPerformanceFrequency(&frequency) && frequency.QuadPart > 0, "QPC test clock available");
    const auto ms = static_cast<uint64_t>(frequency.QuadPart) / 1000;
    const auto now = PipelineTiming::QpcNow();
    sourceCpu = {nativeFrame, &d3dDevice, Api::D3D, false, now - 10 * ms, now - 7 * ms, now - 2 * ms, now - ms};
    d3d = {};
    Fill(d3d.frameReport[63], 15865, 50000);
    tick += 500;
    Check(ReflexHooks::updateTimingData(snapshot) && snapshot.frameId == nativeFrame && snapshot.markerOnly &&
          snapshot.simulation == FirstSubmit && snapshot.present == NativeBoundary &&
          std::abs(snapshot.timingData[Simulation]->length * snapshot.timingData[TimeRange]->length - 3000.0) < 4.0 &&
          !snapshot.simulationLatencyMs && !snapshot.timingData[GpuRender] &&
          raw.find("driver_newest_frame=15865 driver_source_frame=0 selected=source_cpu") != std::string::npos,
          "ordinary driver ID cannot be joined with the independent high-bit QPC sample");
    markerTiming.Accept(replacement, nativeFrame, PresentStart, NativeBoundary);
    markerTiming.Accept(replacement, nativeFrame, PresentEnd, NativeBoundary);
    d3d.frameReport[63] = {};
    auto& presentOnly = d3d.frameReport[63];
    presentOnly.frameID = nativeFrame;
    presentOnly.presentStartTime = 52000;
    presentOnly.presentEndTime = 52550;
    tick += 500;
    Check(ReflexHooks::updateTimingData(snapshot) && snapshot.markerOnly && snapshot.timingData[Simulation] &&
          std::abs(snapshot.timingData[Present]->length * snapshot.timingData[TimeRange]->length - 1000.0) < 4.0 &&
          raw.find("driver_source_frame=" + std::to_string(nativeFrame) + " selected=source_cpu") != std::string::npos,
          "exact high-bit driver ID with Present only does not splice driver and QPC clocks");
    presentOnly.simStartTime = 51000;
    presentOnly.simEndTime = 51500;
    markerTiming.Accept(replacement, nativeFrame, SimStart, NativeBoundary);
    markerTiming.Accept(replacement, nativeFrame, SimEnd, FirstSubmit);
    Check(ReflexHooks::updateTimingData(snapshot) && !snapshot.markerOnly && snapshot.timingData[Simulation],
          "complete exact driver sample retains its own timing domain");
    d3d = {};
    sourceCpu.simulationEnd = 0;
    fixtureApiStatus = NVAPI_ERROR;
    Check(ReflexHooks::updateTimingData(snapshot) && snapshot.timingData[Present] && !snapshot.timingData[Simulation],
          "query failure preserves only measured CPU boundaries; missing first submit never becomes simulation");
    fixtureApiStatus = NVAPI_OK;
    sourceCpu.presentEnd -= 3000 * ms;
    sourceCpu.presentStart -= 3000 * ms;
    Check(!ReflexHooks::updateTimingData(snapshot), "expired CPU sample cannot refresh on repeated polls");
    sourceCpu.presentEnd = now - ms;
    sourceCpu.presentStart = now - 2 * ms;
    gameOwnsAfterQuery = true;
    Check(!ReflexHooks::updateTimingData(snapshot), "game takeover during driver query also revokes the CPU fallback");
    gameOwnsAfterQuery = gameOwnsDuringReport = false;
    sourceCpu = {};
    ReflexHooks::_inited = false;
    ReflexHooks::sourceApiAvailable = false;
    Check(!ReflexHooks::updateTimingData(snapshot) && snapshot.frameId == 0, "uninitialized hook clears snapshot");
    std::printf("Reflex production monitor: %u checks passed; extracted method, mocked APIs/clock/GPU metadata, CPU only\n", checks);
}
'''


NATIVE_PRELUDE = r'''
#include <Windows.h>
#include <nvapi.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>
#include <native/NativeLowLatencyRule.h>
#include <runtime/ReflexReportPolicy.h>
#include <runtime/ReflexMarkerTiming.h>
using namespace native::lowlatency;
using MarkerSource = ReflexMarkerTiming::Source;
// INSERT_CPU_TIMING
namespace PipelineTiming {
    static uint64_t now = 100;
    static uint64_t QpcNow() { return ++now; }
}
enum class FGOutput { NoFG, DLSSG, XeFG };
enum class FGInput { Upscaler, ForceXeLL };
enum class LowLatencyMode { Auto, Reflex, Other };
enum class VendorId { Nvidia };
struct IdentifyGpu {
    struct Adapter { VendorId vendorId; };
    static const std::vector<Adapter>* getLoaderRoutingSnapshot() { return nullptr; }
};
struct Feature {
    virtual ~Feature() = default;
    bool active = true, paused = false;
    bool IsActive() const { return active; }
    bool IsPaused() const { return paused; }
    const void* SwapchainContext() const { return this; }
};
struct DLSSG_Dx12 : Feature {
    bool released = false;
    bool ReflexReleasedForNativePacing() const { return released; }
};
struct State {
    FGOutput activeFgOutput = FGOutput::NoFG;
    FGInput activeFgInput = FGInput::Upscaler;
    Feature* currentFG = nullptr;
    bool externalFrameGeneration = false, isShuttingDown = false;
    static State& Instance() { static State state; return state; }
};
template<class Value> struct Option {
    Value value {};
    Value value_or_default() const { return value; }
};
struct Config {
    Option<Setting> DlssNrNativeLowLatency {Setting::On};
    Option<LowLatencyMode> LowLatencyOutput {LowLatencyMode::Other};
    Option<bool> FGEnabled, ForceXeLL, DlssNrNativeLowLatencyBoost, FN_ForceLatencyFlex;
    Option<bool> DlssNrNativeDepthFinder, DlssNrNativeMotion, DlssNrNativeInput, DlssNrNativeUpscaler;
    Option<bool> DlssNrNativeFrameGenerationOnly;
    Setting NativeLatencySetting() const { return DlssNrNativeLowLatency.value_or_default(); }
    static Config* Instance() { static Config config; return &config; }
};
namespace DlssNrNativeMode {
    enum class Shown { Off };
    static Shown FromKeys(const std::array<bool, 5>&) { return Shown::Off; }
}
static bool GameUpscalerCalledRecently() { return false; }
struct XellHooks { static bool canLimit() { return false; } };
static bool ForceReflexDisabled() { return false; }
static double tick = 1000.0;
static int gameCallerStorage, wrongCallerStorage;
namespace Util {
    static double MillisecondsNow() { return tick; }
    static HMODULE GetCallerModule(void* caller) { return caller == &gameCallerStorage ? GetModuleHandleW(nullptr) : nullptr; }
    static bool IsSubpath(const std::filesystem::path&, const std::filesystem::path&) { return false; }
    static std::filesystem::path ExePath() { return L"YuanShen.exe"; }
}
namespace PrivateGraphics { static bool active = false; static bool Active() { return active; } }
struct FakeVkDevice;
using VkDevice = FakeVkDevice*;
enum class Table { Unknown, Found, Missing };
static Table g_table = Table::Found;
static bool FindTable() { return true; }
static bool VulkanDeviceReady(VkDevice) { return true; }
template<class... Values> static void Log(const Values&...) {}
#define LOG_INFO(...) Log(__VA_ARGS__)
#define LOG_WARN(...) Log(__VA_ARGS__)
namespace magic_enum { template<class Value> const char* enum_name(Value) { return "mock_status"; } }
static const char* LogName() { return "Native latency"; }
static const char* CapText(float) { return "Controlled cap"; }
static std::atomic<bool> g_running{false}, g_submitSent{false}, g_forXefgOnly{false}, g_xellIdle{false};
static std::atomic<Decision> g_decision{Decision::NoF5Low};
static std::atomic<CapOwner> g_capOwner{CapOwner::NotOurs};
static std::atomic<uint32_t> g_xellFrameIdForFrameGeneration{};
static std::atomic<IUnknown*> g_device{};
static std::atomic<IUnknown*> g_sleepModeDevice{};
static std::atomic<Api> g_deviceApi{Api::D3D}, g_sleepModeApi{Api::D3D};
static std::atomic<const void*> g_gameQueue{};
static std::atomic<double> g_frameGenerationPresentAt{};
static bool g_presentStarted = false, g_sleepModeSent = false, g_sentRefused = false;
static double g_sentAt = 0.0;
static std::optional<SleepModeCall> g_sent;
static CapSettle g_capSettle;
static uint64_t g_frameId = 0;
// INSERT_SOURCE_STATE
static int gameQueueStorage;
static const void* GameQueue() { return &gameQueueStorage; }
static CapInputs FrameCapInputs(Api) { return {}; }
static unsigned sourceModeWrites = 0;
static uint32_t sourceModeInterval = UINT32_MAX;
static bool sleepSucceeds = true, gameTakesOverDuringSleep = false;
static bool sourceMarkersAccepted = true;
static NvAPI_Status SetSleepMode(Api, IUnknown*, bool on, uint32_t interval = 0, bool = false,
                                 bool sourceOnly = false) {
    if (sourceOnly && on) { ++sourceModeWrites; sourceModeInterval = interval; }
    return NVAPI_OK;
}
namespace fakenvapi { static uint32_t forcedModeGeneration() { return 0; } }
struct Note { Api api; const void* device; uint64_t frame; int type; MarkerSource source; };
static std::vector<Note> notes;
static void Marker(Api api, IUnknown* device, NV_LATENCY_MARKER_TYPE type,
                   MarkerSource source = MarkerSource::NativeBoundary) {
    notes.push_back({api, device, g_frameId, type, source});
}
static constexpr int NativeSleepCall = -1, GameSleepCall = -2;
static bool VulkanSleep(VkDevice device, bool sourceOnly = false) {
    notes.push_back({Api::Vulkan, device, sourceOnly ? g_sourceFrame : g_frameId, NativeSleepCall, {}});
    return true;
}
struct ReflexHooks {
    inline static bool game = false;
    static bool gameCalledReflex() { return game; }
    static bool gameCalledSetSleepMode() { return game; }
    static bool gameReflexFeedsXell() { return false; }
    static bool hasSourceReflex(ReflexMarkerTiming::Api) { return true; }
    static void forgetSourceReport(ReflexMarkerTiming::Api, const void*) {}
    static NvAPI_Status sourceMarker(ReflexMarkerTiming::Api api, const void* device, uint64_t frame,
                                     ReflexMarkerTiming::Point point) {
        using enum ReflexMarkerTiming::Point;
        const int type = point == SimStart ? SIMULATION_START : point == SimEnd ? SIMULATION_END :
                         point == PresentStart ? PRESENT_START : PRESENT_END;
        notes.push_back({api == ReflexMarkerTiming::Api::Vulkan ? Api::Vulkan : Api::D3D, device, frame, type,
                         point == SimEnd ? MarkerSource::FirstSubmit : MarkerSource::NativeBoundary});
        return sourceMarkersAccepted ? NVAPI_OK : NVAPI_ERROR;
    }
    static NvAPI_Status sourceSleep(IUnknown* device) {
        notes.push_back({Api::D3D, device, g_sourceFrame, NativeSleepCall, {}});
        game |= gameTakesOverDuringSleep;
        return sleepSucceeds ? NVAPI_OK : NVAPI_ERROR;
    }
    static void ownSleep(IUnknown* device) { notes.push_back({Api::D3D, device, g_frameId, NativeSleepCall, {}}); }
};
static const char* PathText(Api) { return "Controlled latency provider"; }
'''

NATIVE_CASES = r'''
static unsigned checks = 0, failures = 0;
static void Check(bool ok, const char* message) {
    ++checks;
    if (!ok) { ++failures; std::fprintf(stderr, "FAIL: %s\n", message); }
}
static int gameDeviceStorage, bridgeDeviceStorage;
static int sourceStorage, wrongSourceStorage;
static auto* const gameDevice = reinterpret_cast<IUnknown*>(&gameDeviceStorage);
static auto* const bridgeDevice = reinterpret_cast<IUnknown*>(&bridgeDeviceStorage);
static void Reset() {
    notes.clear();
    g_running = false; g_submitSent = false; g_presentStarted = false;
    g_frameId = 0; g_frameGenerationPresentAt = 0.0;
    g_sent.reset(); g_sleepModeSent = false; g_capSettle = {};
    ResetSourceMode();
    g_sourceFrame = 0; sourceModeWrites = 0; sourceModeInterval = UINT32_MAX;
    sleepSucceeds = true; gameTakesOverDuringSleep = false;
    g_sourceDecision = Decision::NoF5Low;
    PrivateGraphics::active = false;
    ReflexHooks::game = false;
    State::Instance() = {};
}
static void Present(Target target, PresentSource source = PresentSource::SwapChain) {
    auto* device = static_cast<IUnknown*>(const_cast<void*>(target.device));
    PresentBegin(target.api, device, source);
    PresentEnd(target.api, device, source);
}
static size_t Count(int type) {
    return static_cast<size_t>(std::count_if(notes.begin(), notes.end(), [type](const Note& note) {
        return note.type == type;
    }));
}
static void LegacyMarkerCases() {
    for (const bool vulkan : {false, true}) {
        for (const bool bridged : {false, true}) {
            Reset();
            const auto target = PresentTarget(vulkan, bridged, gameDevice, bridgeDevice);
            Present(target);
            Check(notes.size() == 2 && notes.front().type == NativeSleepCall && notes.back().type == SIMULATION_START,
                  "the source goes through one Sleep before its first simulation marker");
            Check(!notes.empty() && notes.front().api == target.api && notes.front().device == target.device,
                  "Sleep uses the source route's exact API and device");
            int unrelatedQueue;
            OnFirstSubmit(&unrelatedQueue);
            Check(Count(SIMULATION_END) == 0, "an unrelated submit never claims the source simulation end");
            OnFirstSubmit(&gameQueueStorage);
            OnFirstSubmit(&gameQueueStorage);
            Present(target);
            Check(Count(NativeSleepCall) == 2 && Count(SIMULATION_END) == 1 && Count(PRESENT_END) == 1,
                  "a second source present sleeps once and closes the previous token exactly once");
            const auto end = std::find_if(notes.begin(), notes.end(), [](const Note& note) {
                return note.type == SIMULATION_END;
            });
            Check(end != notes.end() && end->frame == 1 &&
                  end->source == (target.api == Api::D3D ? MarkerSource::FirstSubmit : MarkerSource::PresentFallback),
                  "simulation end belongs to the previous source frame, with first-submit or fallback provenance");

            ReflexHooks::game = true;
            notes.clear();
            notes.push_back({target.api, target.device, g_frameId, GameSleepCall, {}});
            Present(target);
            Check(Count(NativeSleepCall) == 0 && Count(GameSleepCall) == 1 && Count(SIMULATION_START) == 0,
                  "an arriving game owner does not get a second injected Sleep or simulation start");
        }
    }

}

static void Begin(SourceReflexPresent& present, Target target, bool released = true) {
    auto* device = const_cast<void*>(target.device);
    if (target.api == Api::Vulkan) present.BeginVulkan(static_cast<VkDevice>(device), released);
    else present.Begin(static_cast<IUnknown*>(device), released);
}

static void SourceSleepCases() {
    Config::Instance()->LowLatencyOutput.value = LowLatencyMode::Reflex;
    for (const auto target : {Target{Api::D3D, gameDevice}, Target{Api::D3D, bridgeDevice},
                              Target{Api::Vulkan, gameDevice}}) {
        Reset();
        auto& state = State::Instance();
        DLSSG_Dx12 dlssg;
        state.currentFG = &dlssg;
        state.activeFgOutput = FGOutput::DLSSG;
        Config::Instance()->FGEnabled.value = true;
        {
            SourceReflexPresent active;
            Begin(active, target);
            active.Complete(true);
            active.Pace();
        }
        Check(notes.empty(), "active DLSSG remains the owner; native latency adds no marker or Sleep");
        Config::Instance()->FGEnabled.value = false;
        dlssg.paused = true;
        Check(!SourceProviderReleased(), "paused DLSSG is not proof its Reflex owner detached");
        {
            SourceReflexPresent retainedProvider;
            Begin(retainedProvider, target, SourceProviderReleased());
            retainedProvider.Complete(true);
            retainedProvider.Pace();
        }
        Check(notes.empty(), "FG off cannot overtake an unreleased provider");
        dlssg.released = true;
        {
            SourceReflexPresent source, reentrant;
            Begin(source, target, SourceProviderReleased());
            Begin(reentrant, target, SourceProviderReleased());
            reentrant.Complete(true);
            reentrant.Pace();
            source.Pace();
            Check(notes.size() == 1 && notes.front().type == PRESENT_START,
                  "only the admitted source starts a marker; no Sleep before completion");
            source.Complete(true);
            source.Complete(true);
            source.Pace();
            source.Pace();
        }
        Check(notes.size() >= 3 && notes[1].type == PRESENT_END && notes[2].type == NativeSleepCall &&
              Count(PRESENT_END) == 1 && Count(NativeSleepCall) == 1,
              "one successful source pairs Present and calls Sleep exactly once");
        Check(notes.size() >= 3 && std::all_of(notes.begin(), notes.begin() + 3, [&](const Note& note) {
            return note.api == target.api && note.device == target.device && note.frame == notes.front().frame &&
                   note.frame != 0;
        }), "source markers and Sleep stay on the admitted API, device and frame");
        Check(sourceModeWrites == 1 && sourceModeInterval == 0, "the new Reflex mode does not take the cap");
        const auto status = GetStatus();
        Check(status.sourcePresentOnly && status.decision == Decision::Run && !status.hasLatency,
              "present-only source ownership does not claim measured simulation or input latency");
        notes.clear();
        {
            SourceReflexPresent failed;
            Begin(failed, target);
            failed.Complete(false);
            failed.Pace();
        }
        Check(Count(PRESENT_END) == 0 && Count(NativeSleepCall) == 0, "failed Present does not complete or Sleep");
        notes.clear();
        {
            SourceReflexPresent takeover;
            Begin(takeover, target);
            takeover.Complete(true);
            ReflexHooks::game = true;
            takeover.Pace();
        }
        Check(Count(NativeSleepCall) == 0, "a game owner arriving after completion wins before Sleep");
        ReflexHooks::game = false;
        notes.clear();
        {
            SourceReflexPresent duplicateCompletion;
            Begin(duplicateCompletion, target);
            duplicateCompletion.Complete(true);
            duplicateCompletion.Pace();
            duplicateCompletion.Complete(true);
            duplicateCompletion.Pace();
        }
        Check(Count(PRESENT_END) == 1 && Count(NativeSleepCall) == 1,
              "a consumed source token cannot be completed or paced again");
        notes.clear();
        {
            SourceReflexPresent changingOwner;
            Begin(changingOwner, target);
            changingOwner.Complete(true);
            state.externalFrameGeneration = true;
            changingOwner.Pace();
        }
        Check(Count(NativeSleepCall) == 0, "external FG arriving after completion still suppresses native Sleep");
        notes.clear();
        {
            SourceReflexPresent external;
            Begin(external, target);
            external.Complete(true);
            external.Pace();
        }
        Check(notes.empty(), "external FG ownership prevents the native wait");
        ForgetSourceDevice(target.api, const_cast<void*>(target.device));
    }
}

static void SourceSimulationCases() {
    Config::Instance()->LowLatencyOutput.value = LowLatencyMode::Reflex;
    for (const bool nativeDx12 : {false, true}) {
        Reset();
        const void* queue = nativeDx12 ? &gameQueueStorage : nullptr;
        const auto runPresent = [&](const void* source) {
            SourceReflexPresent present;
            present.Begin(gameDevice, true, source, queue);
            present.Complete(true);
            present.Pace();
        };
        const auto submit = [&](void* caller) {
            OnFirstSubmit(queue, caller, nativeDx12 ? nullptr : gameDevice, nullptr);
        };
        runPresent(&sourceStorage);
        const auto start = std::find_if(notes.begin(), notes.end(), [](const Note& note) {
            return note.type == SIMULATION_START;
        });
        const auto sourceFrame = start != notes.end() ? start->frame : 0;
        Check(sourceFrame && start != notes.begin() && (start - 1)->type == NativeSleepCall &&
              start->api == Api::D3D && start->device == gameDevice && start->source == MarkerSource::NativeBoundary,
              "successful FG-off Sleep opens a new nonzero simulation ID after the wait");
        submit(&wrongCallerStorage);
        if (nativeDx12) OnFirstSubmit(&wrongSourceStorage, &gameCallerStorage, nullptr, nullptr);
        else OnFirstSubmit(nullptr, &gameCallerStorage, bridgeDevice, nullptr);
        PrivateGraphics::active = true;
        submit(&gameCallerStorage);
        PrivateGraphics::active = false;
        Check(Count(SIMULATION_END) == 0,
              "untrusted caller, wrong queue/device and private graphics cannot close a source estimate");
        submit(&gameCallerStorage);
        submit(&gameCallerStorage);
        Check(Count(SIMULATION_END) == 1 && notes.end() != std::find_if(notes.begin(), notes.end(),
              [&](const Note& note) { return note.type == SIMULATION_END && note.frame == sourceFrame &&
                                         note.source == MarkerSource::FirstSubmit && note.device == gameDevice; }),
              "trusted first draw/submit closes the Sleep token once with estimated provenance");
        notes.clear();
        runPresent(&sourceStorage);
        Check(notes.size() >= 2 && notes[0].type == PRESENT_START && notes[0].frame == sourceFrame &&
              notes[1].type == PRESENT_END && notes[1].frame == sourceFrame,
              "the next trusted source publishes Present under the exact completed simulation ID");
        const auto pending = g_sourceFrame;
        notes.clear();
        runPresent(&wrongSourceStorage);
        Check(std::none_of(notes.begin(), notes.end(), [&](const Note& note) {
            return note.type == PRESENT_END && note.frame == pending;
        }), "a different source identity cannot publish the previous source's simulation frame");

        Reset();
        sleepSucceeds = false;
        runPresent(&sourceStorage);
        submit(&gameCallerStorage);
        Check(Count(NativeSleepCall) == 1 && Count(SIMULATION_START) == 0 && Count(SIMULATION_END) == 0,
              "failed driver Sleep creates no simulation estimate");

        Reset();
        runPresent(&sourceStorage);
        runPresent(&sourceStorage);
        Check(Count(PRESENT_END) == 2 && Count(SIMULATION_END) == 0,
              "without a trusted boundary, successive Present calls do not fabricate SimEnd");

        Reset();
        gameTakesOverDuringSleep = true;
        runPresent(&sourceStorage);
        Check(Count(NativeSleepCall) == 1 && Count(SIMULATION_START) == 0,
              "game takeover inside Sleep prevents publication of a new synthetic start");

        Reset();
        runPresent(&sourceStorage);
        State::Instance().externalFrameGeneration = true;
        submit(&gameCallerStorage);
        State::Instance().externalFrameGeneration = false;
        submit(&gameCallerStorage);
        Check(Count(SIMULATION_START) == 1 && Count(SIMULATION_END) == 0,
              "a transient competing FG owner invalidates the pending estimate");

        Reset();
        runPresent(&sourceStorage);
        ForgetSourceDevice(Api::D3D, gameDevice);
        submit(&gameCallerStorage);
        Check(Count(SIMULATION_START) == 1 && Count(SIMULATION_END) == 0,
              "device retirement prevents completion of the old estimate independently of FG");
    }
}

int main() {
    LegacyMarkerCases();
    SourceSleepCases();
    SourceSimulationCases();
    for (const bool bridge : {false, true}) {
        Reset();
        sourceMarkersAccepted = false;
        const auto runPresent = [&](bool presented) {
            SourceReflexPresent present;
            if (bridge) present.BeginDx11Bridge(gameDevice, &sourceStorage);
            else present.Begin(gameDevice, true, &sourceStorage);
            present.Complete(presented);
            present.Pace();
        };
        runPresent(true);
        const auto first = ReadSourceCpuTiming();
        Check(first.frame != 0 && first.presentEnd > first.presentStart && first.bridge == bridge &&
              first.simulationEnd == 0 && first.device == gameDevice,
              "initial successful source publishes CPU Present even when driver markers are absent");
        OnFirstSourceDraw(&wrongCallerStorage, gameDevice, nullptr);
        OnFirstSourceDraw(&gameCallerStorage, bridgeDevice, nullptr);
        const auto simEnd = PipelineTiming::now + 1;
        OnFirstSourceDraw(&gameCallerStorage, gameDevice, nullptr);
        OnFirstSourceDraw(&gameCallerStorage, gameDevice, nullptr);
        runPresent(true);
        const auto second = ReadSourceCpuTiming();
        Check(second.frame > first.frame && second.simulationStart > first.presentEnd &&
              second.simulationEnd == simEnd && simEnd < second.presentStart && second.presentStart < second.presentEnd,
              "CPU sample uses same-frame post-Sleep/first-draw and Present, independently of NVAPI acceptance");
        Check(Count(NativeSleepCall) == 2 && (!bridge || notes.size() == 2),
              "one Sleep per accepted frame; bridge sends no cross-device driver markers");
        runPresent(false);
        Check(!ReadSourceCpuTiming().frame && Count(NativeSleepCall) == 2, "failed source invalidates CPU data without pacing");
        sourceMarkersAccepted = true;
    }
    std::printf("Native FG-off Reflex: %u/%u checks passed (production control flow, mocked providers)\n",
                checks - failures, checks);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, required=True, help='Isolated test output directory')
    parser.add_argument('--devcmd', type=Path, default=Path('D:/VS2022BuildTools/Common7/Tools/VsDevCmd.bat'))
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[3]
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    source = (root / 'OptiScaler/hooks/Reflex_Hooks.cpp').read_text(encoding='utf-8-sig')
    header = (root / 'OptiScaler/hooks/Reflex_Hooks.h').read_text(encoding='utf-8-sig')
    enum_start = header.index('enum TimingType')
    enum_end = header.index('\n};', enum_start) + len('\n};')
    snapshot_start = header.index('    struct TimingReportSnapshot')
    snapshot_end = header.index('\n    };', snapshot_start) + len('\n    };')
    method_start = source.index('#define UPDATE_TIMING_ENTRY')
    method_end = source.index('\n}\n', source.index('bool ReflexHooks::updateTimingData(', method_start)) + len('\n}\n')
    native_header = (root / 'OptiScaler/native/NativeLowLatency.h').read_text(encoding='utf-8-sig')
    cpu_start = native_header.index('struct SourceCpuTiming')
    cpu_end = native_header.index('\n};', cpu_start) + len('\n};')
    cpu_type = native_header[cpu_start:cpu_end]
    fixture = out / 'ReflexReportHookExtracted.cpp'
    fixture.write_text(PRELUDE.replace('// INSERT_CPU_TIMING', cpu_type) + header[enum_start:enum_end] + '\nclass ReflexHooks { public:\n' +
                       header[snapshot_start:snapshot_end] + CLASS_BODY +
                       source[method_start:method_end] + CASES, encoding='utf-8')
    native_source = (root / 'OptiScaler/native/NativeLowLatency.cpp').read_text(encoding='utf-8-sig')
    def between(start, end):
        offset = native_source.index(start)
        return native_source[offset:native_source.index(end, offset)]
    native_fixture = out / 'ReflexNativeMarkerExtracted.cpp'
    source_class_start = native_header.index('class SourceReflexPresent final')
    source_class_end = native_header.index('\n};', source_class_start) + len('\n};')
    status_start = native_header.index('struct Status\n')
    status_end = native_header.index('\n};', status_start) + len('\n};')
    submit_start = native_header.index('void OnFirstSubmit(')
    submit_end = native_header.index(';', submit_start) + 1
    native_fixture.write_text(NATIVE_PRELUDE.replace('// INSERT_SOURCE_STATE',
                                 between('std::atomic_flag g_sourceInFlight', '// NV_LATENCY_MARKER_TYPE')).replace(
                                     '// INSERT_CPU_TIMING', cpu_type) +
                              native_header[status_start:status_end] + '\n' +
                              native_header[submit_start:submit_end] + '\n' +
                              native_header[source_class_start:source_class_end] + '\n' +
                              between('Inputs GatherInputs(', 'const void* GameQueue()') +
                              between('bool SourceReflexRequested()', 'void PresentBegin(Api api,') +
                              between('void PresentBegin(Api api,', '} // namespace\n\nvoid SourceReflexPresent::Begin') +
                              between('void SourceReflexPresent::Begin(Api api,', 'void OnPresentBegin(IUnknown*') +
                              between('void OnFirstSubmit(const void* queue,', 'void OnDeviceReleased(IUnknown* device)') +
                              between('Status GetStatus()', '} // namespace native::lowlatency') +
                              NATIVE_CASES, encoding='utf-8')
    suites = [root / 'OptiScaler/runtime/tests/ReflexReportPolicyTests.cpp',
              root / 'OptiScaler/runtime/tests/ReflexQueueTimingTests.cpp', fixture, native_fixture]
    failed = False
    for test in suites:
        exe = out / (test.stem + '.exe')
        includes = [root / 'OptiScaler', root / 'external/nvapi', root / 'external/spdlog/include']
        command = f'call "{args.devcmd}" -no_logo -arch=x64 -host_arch=x64 && cl /nologo /utf-8 /std:c++20 /EHsc /W4 /WX /Od '
        command += ' '.join(f'/I"{path}"' for path in includes)
        command += f' /Fe:"{exe}" /Fo:"{out / (test.stem + ".obj")}" "{test}"'
        # cmd.exe consumes its own quote grammar; list2cmdline would insert
        # backslash-escaped quotes into the batch invocation on Windows.
        for name, invocation in [('compile', f'cmd.exe /d /s /c "{command}"'), ('result', [str(exe)])]:
            completed = subprocess.run(invocation, cwd=out, capture_output=True, text=True,
                                       encoding='utf-8', errors='backslashreplace',
                                       env={**os.environ, 'VSLANG': '1033'}, timeout=60)
            log = completed.stdout + completed.stderr
            (out / f'{test.stem}-{name}.log').write_text(log, encoding='utf-8')
            print(log, end='', flush=True)
            if completed.returncode:
                failed = True
                break
    print(f'Isolated CPU evidence: {out}')
    if failed:
        raise SystemExit(1)


if __name__ == '__main__':
    main()
