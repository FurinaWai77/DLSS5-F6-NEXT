#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#pragma warning(push)
#pragma warning(disable : 4244)
#include <optional>
#pragma warning(pop)

#include "UeInputResultProduction.inl"

namespace
{
unsigned errors = 0;
unsigned checks = 0;

void Check(bool condition, const char* label)
{
    if (!condition) { std::fprintf(stderr, "%s\n", label); std::exit(1); }
    ++checks;
}
}

#define LOG_ERROR(...) (++errors)
#define LOG_DEBUG(...) ((void)0)

struct State
{
    int* currentD3D12Device = nullptr;
    static State& Instance() { static State state; return state; }
};

struct SleepMode { bool low_latency_enabled; unsigned minimum_interval_us; };
enum class MarkerType { SIMULATION_START, SIMULATION_END };
struct MarkerParams { uint64_t frame_id; MarkerType marker_type; };

struct InputCommon
{
    inline static InputResult modeResult = InputResult::Ok;
    inline static InputResult sleepResult = InputResult::Ok;
    inline static InputResult markerResult = InputResult::Ok;
    inline static unsigned markerCalls = 0;
    inline static std::optional<uint32_t> sleepFrame;
    inline static MarkerParams lastMarker {};

    static InputResult set_sleep_mode(int, int*, SleepMode*) { return modeResult; }
    static InputResult sleep(int, int*, std::optional<uint32_t> frame)
    {
        sleepFrame = frame;
        return sleepResult;
    }
    static InputResult set_marker(int, int*, MarkerParams marker)
    {
        ++markerCalls;
        lastMarker = marker;
        return markerResult;
    }
};

struct InputUeLowLatency
{
    inline static bool inited = false;
    inline static int* device = nullptr;
    inline static int inputContext = 0;

    static void init();
    static void tickStart(int64_t, float, bool);
    static void tickEnd(int64_t, float, bool);
};

#include "UeLowLatencyTickProduction.inl"

int main()
{
    struct Case { InputResult result; bool error; };
    constexpr std::array cases {
        Case { InputResult::Ok, false },
        Case { InputResult::UsingDifferentInput, false },
        Case { InputResult::NoReadyOutput, false },
        Case { InputResult::NotEnoughReports, true },
        Case { InputResult::InputNotSupported, true },
        Case { InputResult::InvalidParameter, true },
        Case { InputResult::LowLatencyUpdateFail, true },
        Case { InputResult::GenericError, true },
    };

    int device = 0;
    constexpr int64_t wideFrameId = 0x10000002a;
    State::Instance().currentD3D12Device = &device;
    for (const auto& sample : cases)
    {
        InputUeLowLatency::inited = false;
        InputCommon::modeResult = sample.result;
        errors = 0;
        InputUeLowLatency::init();
        Check(errors == unsigned(sample.error), "Wrong UE sleep-mode error classification");

        InputCommon::sleepResult = sample.result;
        InputCommon::markerResult = InputResult::Ok;
        InputCommon::markerCalls = errors = 0;
        InputUeLowLatency::tickStart(41, 0.0f, false);
        Check(errors == unsigned(sample.error), "Wrong UE sleep error classification");
        Check(InputCommon::markerCalls == unsigned(sample.result == InputResult::Ok),
              "TickStart must still stop before marker after unsuccessful sleep");

        InputCommon::sleepResult = InputResult::Ok;
        InputCommon::markerResult = sample.result;
        InputCommon::markerCalls = errors = 0;
        InputUeLowLatency::tickStart(wideFrameId, 0.0f, false);
        Check(InputCommon::sleepFrame == 42u, "UE sleep still passes the low 32 bits to the backend");
        Check(errors == unsigned(sample.error) && InputCommon::markerCalls == 1 &&
              InputCommon::lastMarker.marker_type == MarkerType::SIMULATION_START &&
              InputCommon::lastMarker.frame_id == uint64_t(wideFrameId), "Wrong UE start marker or error classification");

        InputCommon::markerCalls = errors = 0;
        InputUeLowLatency::tickEnd(43, 0.0f, false);
        Check(errors == unsigned(sample.error) && InputCommon::markerCalls == 1 &&
              InputCommon::lastMarker.marker_type == MarkerType::SIMULATION_END &&
              InputCommon::lastMarker.frame_id == 43, "Wrong UE end marker or error classification");
    }
    std::printf("UeLowLatencyTick: %u checks passed\n", checks);
}
