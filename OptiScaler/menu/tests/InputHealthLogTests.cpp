#include <menu/input/input_health_log.h>
#include <cassert>
#include <cstdio>

int main()
{
    OptiInput::HealthLogLimiter health;
    assert(!health.Observe(false, 0, true, true, true).emit);
    assert(health.Observe(true, 0, false, false, false).emit);

    unsigned summaries = 0;
    std::uint64_t folded = 0;
    for (unsigned elapsed = 4; elapsed <= 3000; elapsed += 4)
    {
        const auto decision = health.Observe(true, elapsed, false, true, false);
        summaries += decision.emit;
        folded += decision.foldedModePollChanges;
    }
    assert(summaries == 3 && folded == 747);
    assert(!health.Observe(true, 3004, false, true, false).emit);
    const auto focusChange = health.Observe(true, 3008, true, false, false);
    assert(focusChange.emit && focusChange.foldedModePollChanges == 1);
    assert(health.Observe(true, 3012, true, false, false).emit);
    assert(health.Observe(true, 3016, true, false, false).emit);
    assert(!health.Observe(true, 3020, false, true, false).emit);
    const auto heartbeat = health.Observe(true, 3024, false, false, true);
    assert(heartbeat.emit && heartbeat.foldedModePollChanges == 1);

    assert(!health.Observe(true, 3028, false, true, false).emit);
    const auto pending = health.Observe(true, 4024, false, false, false);
    assert(pending.emit && pending.foldedModePollChanges == 1);
    assert(!health.Observe(true, 5024, false, false, false).emit);
    assert(health.Observe(true, 5030, false, true, false).emit);
    assert(!health.Observe(true, 5040, false, true, false).emit);
    assert(!health.Observe(false, 5050, true, true, true).emit);
    const auto resumed = health.Observe(true, 5052, false, false, false);
    assert(resumed.emit && resumed.foldedModePollChanges == 0);
    std::puts("PASS input health replay, critical transitions, heartbeat and debug disable/re-enable");
}
