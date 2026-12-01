#include <algorithm>
#include <format>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
std::vector<std::string> messages;

template<class... Args> void CaptureLog(std::format_string<Args...> format, Args&&... args)
{
    messages.push_back(std::format(format, std::forward<Args>(args)...));
}
}

#define CALLER_CPU_TRACE_LOG(...) CaptureLog(__VA_ARGS__)
#include <upscalers/CallerCpuTrace.h>

namespace
{
void Require(bool condition, const char* reason)
{
    if (!condition) throw std::runtime_error(reason);
}

bool Recorded(std::string_view prefix, std::string_view data)
{
    return std::any_of(messages.begin(), messages.end(), [&](const auto& message) {
        return message.starts_with(prefix) && message.find(data) != std::string::npos;
    });
}
}

int main()
{
    using namespace CallerCpuTrace;
    try
    {
        threadState.hz = 1000;
        threadState.window = 100;
        Observe(Op::Evaluate, {}, 100, 106);
        Observe(Op::Evaluate, {}, 110, 124);
        Observe(Op::SrVendorEvaluate, {}, 110, 113);
        Observe(Op::FgReflexSleep, {}, 112, 121);
        Observe(Op::Signal, {}, 125, 126);
        RollWindow(5100);
        Require(Recorded("CallerCPU window op=srEvaluate kind=inclusive_call", "calls=2 wallMs=20.000 meanMs=10.000"),
            "weighted mean includes ordinary spans below the long-stall threshold");
        Require(Recorded("CallerCPU window op=srVendorEvaluate kind=inclusive_call", "calls=1 wallMs=3.000"),
            "exact vendor scope stays separate from its containing call");
        Require(Recorded("CallerCPU window op=fgReflexSleep kind=cpu_wait", "calls=1 wallMs=9.000"),
            "explicit wait is not reported as CPU work");
        Require(Recorded("CallerCPU window op=srSignalSubmit kind=driver_or_sdk_call", "calls=1 wallMs=1.000"),
            "driver submit is not reported as an explicit wait");
        Require(!Recorded("CallerCPU span", "op=srEvaluate"), "short observations do not spam stall logs");
        messages.clear();
        Observe(Op::Evaluate, {}, 5094, 5096);
        Require(messages.empty() && threadState.window == 5100, "late finishing outer scopes cannot roll the window clock back");
        RollWindow(10100);
        Require(Recorded("CallerCPU window op=srEvaluate kind=inclusive_call", "calls=1 wallMs=2.000 meanMs=2.000"),
            "rolled counts only contain the new observation window");
        Require(!Recorded("CallerCPU window op=fgReflexSleep", "calls="), "empty stages are not filled with zeros");
        std::cout << "PASS Caller CPU steady windows and latency categories\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL Caller CPU windows: " << error.what() << '\n';
        return 1;
    }
}
