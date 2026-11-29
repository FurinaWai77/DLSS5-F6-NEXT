#include <native/DepthFinderCore.h>

#include <cstdio>
#include <cstdlib>

namespace
{
constexpr uint64_t Context = 17;
constexpr native::DepthBuffer Depth { 23, 1920, 1080, 40, false };

void Check(bool condition, const char* message)
{
    if (!condition)
    {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

bool Present(native::DepthFinderCore& finder, uint32_t warmupFrames = 0)
{
    finder.BeginPresent(Depth.width, Depth.height);
    return finder.EndPresent(Depth.width, Depth.height, warmupFrames);
}

void Raster(native::DepthFinderCore& finder)
{
    finder.OnDepthBound(Context, true, &Depth);
    finder.OnViewport(Context, float(Depth.width));
    for (unsigned draw = 0; draw < 20; ++draw)
        finder.OnDraw(Context, 1500, 1);
    finder.OnIndirect(Context, 1);
}
} // namespace

int main()
{
    native::DepthFinderCore finder;
    for (unsigned frame = 0; frame < 3; ++frame)
    {
        Present(finder);
        Raster(finder);
    }
    Check(!finder.Started() && !finder.Active() && !finder.Armed() && finder.Presents() == 0,
          "shared Presents must not start an unconfigured finder");
    Check(finder.Counters().draws == 0 && finder.Counters().indirect == 0 && !finder.Diagnose(Context).hasContext,
          "draws, indirect draws and bindings must not be tracked before start");

    finder.Start({});
    finder.SetSnapshotsWanted(true);
    for (unsigned frame = 0; frame < 20; ++frame)
    {
        Raster(finder);
        Present(finder);
    }
    Check(finder.Started() && finder.Active() && finder.Armed() && finder.CurrentPick().id == Depth.id,
          "explicit start must count draws and select depth");
    Raster(finder);
    Check(finder.FlushForPresent(Context).take, "enabled finder can request a snapshot");
    const auto beforeStop = finder.Presents();
    const auto direct = finder.Counters().draws.load();
    const auto indirect = finder.Counters().indirect.load();
    finder.Stop();
    finder.Stop();
    for (unsigned frame = 0; frame < 3; ++frame)
    {
        Present(finder);
        Raster(finder);
    }
    const auto stopped = finder.Diagnose(Context);
    Check(!finder.Started() && !finder.Active() && !finder.Armed() && finder.Presents() == beforeStop,
          "explicit stop must survive shared Presents");
    Check(finder.Counters().draws == direct && finder.Counters().indirect == indirect,
          "disabled finder must not count either raster path");
    Check(!finder.CurrentPick().valid && !finder.FlushForPresent(Context).take && !stopped.hasContext && !stopped.wanted,
          "explicit stop must invalidate depth, bindings and snapshot demand");

    finder.Start({});
    finder.SetSnapshotsWanted(true);
    Raster(finder);
    Present(finder, 2);
    finder.Start({});
    Check(finder.Active() && !finder.Armed() && !finder.CurrentPick().valid && finder.WarmupStart() == beforeStop,
          "restart has a fresh warm-up; repeated start is not a new epoch");
    Check(finder.Counters().draws == direct + 20 && finder.Counters().indirect == indirect + 1,
          "restart resumes direct and indirect counting");

    finder.NoteUpscalerCall();
    Check(Present(finder) && finder.Started() && !finder.Active() && finder.GameCallsUpscaler(),
          "upscaler stand-down pauses counting without stopping the finder");
    finder.Start({});
    Check(!finder.Active(), "repeated start must not override upscaler stand-down");
    for (unsigned frame = 0; frame < 120; ++frame)
        Present(finder);
    Check(finder.Active() && !finder.GameCallsUpscaler(), "quiet Presents must resume an enabled finder");

    finder.NoteUpscalerCall();
    Check(Present(finder), "stand down before explicitly disabling");
    finder.Stop();
    finder.Start({});
    Check(!Present(finder) && finder.Active() && !finder.GameCallsUpscaler(),
          "explicit restart must not reuse a previous session's stand-down");
    std::puts("PASS depth finder lifecycle");
}
