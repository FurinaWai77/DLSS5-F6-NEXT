#pragma once

#include <hooks/Reflex_Hooks.h>

namespace ReflexMonitor
{
inline const char* LatencyLabel(const ReflexHooks::TimingReportSnapshot& sample, bool english)
{
    if (sample.markerOnly)
        return english ? "Simulation to Present (marker estimate)" : "模拟至呈现（标记估算）";
    if (sample.simulation != ReflexMarkerTiming::Source::Application)
        return english ? "Simulation to GPU end (estimated start)" : "模拟至 GPU 完成（起点估算）";
    return english ? "Simulation to GPU end (game marker)" : "模拟至 GPU 完成（游戏标记）";
}

inline const ReflexHooks::TimingReportSnapshot& Read()
{
    static ReflexHooks::TimingReportSnapshot sample {};
    static ULONGLONG polled = 0;
    const auto now = GetTickCount64();
    if (!polled || now - polled >= 100)
    {
        if (!ReflexHooks::updateTimingData(sample)) sample = {};
        polled = now;
    }
    return sample;
}
}
