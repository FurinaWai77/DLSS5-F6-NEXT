#include <proxies/StreamlineDeviceStartup.h>
#include <cstdlib>
#include <cstdio>
#include <thread>

static void Check(bool condition) { if (!condition) std::abort(); }

int main()
{
    int first{}, second{}, unknown{}, inits{}, binds{};
    auto init = [&] { ++inits; return true; };
    auto bind = [&] { ++binds; return true; };
    StreamlineDeviceStartup startup;
    Check(!startup.Ensure(nullptr, false, init, bind));
    startup.ObserveDevice(&first);
    startup.ObserveDevice(&first);
    Check(!startup.Ensure(&first, true, init, bind));
    Check(!startup.Ensure(&unknown, true, init, bind));
    Check(inits == 1 && binds == 0 && !startup.Ready());
    startup.ObserveDevice(&second);
    Check(!startup.Ensure(&second, true, init, [&] { ++binds; return false; }));
    Check(startup.Ensure(&second, true, init, [&] {
        Check(!startup.Ready() && !startup.Ensure(&second, true, init, bind));
        return bind();
    }));
    Check(startup.Ensure(&second, true, init, bind) && startup.Ready() && inits == 1 && binds == 2);

    StreamlineDeviceStartup concurrent;
    std::atomic<bool> entered{}, released{};
    std::thread worker([&] { Check(concurrent.Ensure(&first, false, [&] {
        Check(!concurrent.Ensure(&first, false, init, bind));
        entered.store(true); entered.notify_one(); released.wait(false);
        return init();
    }, [&] { ++binds; return false; }) == false); });
    entered.wait(false);
    Check(!concurrent.Ensure(&second, false, init, bind));
    released.store(true); released.notify_one(); worker.join();
    Check(concurrent.Ensure(&second, false, init, bind) && inits == 2 && binds == 4);

    StreamlineDeviceStartup failure;
    Check(!failure.Ensure(&first, false, [&] { ++inits; return false; }, bind));
    Check(!failure.Ensure(&second, false, init, bind) && inits == 3 && binds == 4);
    std::puts("PASS Streamline init, retry, deferred device and reentry");
}
