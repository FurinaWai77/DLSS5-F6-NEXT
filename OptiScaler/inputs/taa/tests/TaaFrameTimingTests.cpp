// SPDX-License-Identifier: GPL-3.0-or-later
#include "../TaaFrameTiming.h"
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace {
unsigned checks = 0;
void Check(bool value, const char* label) {
    ++checks;
    if (!value) throw std::runtime_error(label);
}
bool Near(float value, float expected) { return std::abs(value - expected) < .001f; }
}

int main() {
    try {
        using namespace std::chrono;
        taa::FrameTiming history;
        taa::Profile profile;
        profile.shaderHash = 1;
        const auto start = taa::FrameTiming::Clock::time_point{};
        auto frame = history.Measure(10, profile, start);
        Check(frame.reset && frame.deltaMs == 0, "first input has no invented elapsed interval");
        history.Accept(frame);
        frame = history.Measure(11, profile, start + microseconds(625));
        Check(!frame.reset && Near(frame.deltaMs, .625f), "high-rate interval is not clamped to one millisecond");
        history.Accept(frame);
        frame = history.Measure(12, profile, start + microseconds(16750));
        Check(!frame.reset && Near(frame.deltaMs, 16.125f), "interval follows accepted input cadence");
        // Leave this failed/unproven attempt unaccepted.
        frame = history.Measure(13, profile, start + microseconds(33375));
        Check(frame.reset && Near(frame.deltaMs, 32.75f), "failed output cannot advance source history");
        history.Accept(frame);
        frame = history.Measure(14, profile, start + microseconds(233375));
        Check(!frame.reset && Near(frame.deltaMs, 200.f), "slow cadence is not capped at one hundred milliseconds");
        history.Accept(frame);
        frame = history.Measure(15, profile, start + microseconds(733375));
        Check(!frame.reset && Near(frame.deltaMs, 500.f), "half-second boundary preserves continuous history");
        history.Accept(frame);
        frame = history.Measure(16, profile, start + microseconds(1233376));
        Check(frame.reset && Near(frame.deltaMs, 500.001f), "pause resets consecutive source ordinals");
        history.Accept(frame);
        frame = history.Measure(17, profile, start + microseconds(1250000));
        Check(!frame.reset, "accepted post-pause input resumes normal history");
        history.Accept(frame);
        frame = history.Measure(17, profile, start + microseconds(1260000));
        Check(frame.reset, "duplicate source cannot retain temporal continuity");
        frame = history.Measure(8, profile, start + microseconds(1260000));
        Check(frame.reset, "source ordinal restart resets history");
        frame = history.Measure(18, profile, start + microseconds(1240000));
        Check(frame.reset && frame.deltaMs == 0, "nonpositive interval never becomes negative backend delta");
        taa::FrameTiming other;
        Check(other.Measure(18, profile, start + seconds(2)).reset, "new session cannot borrow another source history");

        auto next = profile;
        next.shaderHash = 2;
        frame = history.Measure(18, next, start + milliseconds(1260));
        Check(frame.reset && Near(frame.deltaMs, 10.0f), "consecutive frame with a different input adapter resets history");
        Check(!history.Measure(18, profile, start + milliseconds(1260)).reset,
              "an unaccepted adapter change does not revoke the accepted history");
        history.Accept(frame);
        Check(!history.Measure(19, next, start + milliseconds(1270)).reset, "accepted adapter establishes new history");
        ++next.jitterOffsetY;
        Check(history.Measure(19, next, start + milliseconds(1270)).reset, "guide contract change on the same shader resets history");
        std::printf("TaaFrameTiming: %u checks passed\n", checks);
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
