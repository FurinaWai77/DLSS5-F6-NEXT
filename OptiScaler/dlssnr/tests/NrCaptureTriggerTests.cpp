#include "../NrCaptureTrigger.h"
#include "../NrCpuJob.h"
#include <functional>
#include <cstdio>

int main()
{
    DlssNr::CaptureTrigger trigger;
    std::function<void()> deferred;
    unsigned submissions = 0, probes = 0;
    bool present = true;
    auto schedule = [&](auto run) {
        ++submissions;
        deferred = [&, run] { run([&] { ++probes; return std::exchange(present, false); }); };
        return true;
    };
    for (unsigned dispatch = 1; dispatch <= 180; ++dispatch)
        if (trigger.Tick(dispatch, schedule)) return 1;
    if (submissions != 1 || probes != 0 || !deferred) return 2;
    deferred();
    if (!trigger.Tick(181, schedule) || trigger.Tick(182, schedule) || probes != 1) return 3;
    trigger.Tick(240, schedule);
    deferred();
    if (trigger.Tick(241, schedule) || probes != 2) return 4;
    trigger.Tick(300, schedule);
    trigger.Reset();
    if (trigger.Tick(360, schedule) || submissions != 3) return 11;
    present = true;
    deferred();
    if (!present || trigger.Tick(361, schedule) || probes != 2) return 5;
    if (trigger.Tick(420, [](auto) { return false; }) || trigger.Tick(480, schedule)) return 6;
    deferred();
    if (!trigger.Tick(481, schedule)) return 7;

    const auto done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!done) return 8;
    auto queued = false;
    trigger.Tick(540, [&](auto run) {
        queued = DlssNr::CpuJobs::Submit([run, done]() noexcept { run([] { return true; }); SetEvent(done); });
        return queued;
    });
    if (!queued || WaitForSingleObject(done, 5000) != WAIT_OBJECT_0) return 9;
    CloseHandle(done);
    if (!trigger.Tick(541, schedule)) return 10;
    std::puts("NR capture trigger: cadence, single flight, cancellation, retry and worker passed");
    return 0;
}
