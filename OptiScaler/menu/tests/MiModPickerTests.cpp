#include <menu/MiModPicker.h>
#include <mods/gimi/GimiConfig.h>

#include <chrono>
#include <future>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace
{
using namespace std::chrono_literals;
using gimi::HostGraphicsApi;
using gimi::runtime::Selection;

void Check(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

template<class Pick>
void Queue(MiModPicker& picker, std::uint64_t revision, HostGraphicsApi api, const Pick& pick)
{
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (picker.Start(revision, api, pick)) return;
        std::this_thread::sleep_for(1ms);
    }
    throw std::runtime_error("could not queue the dialog");
}

auto Finish(MiModPicker& picker, std::uint64_t revision, HostGraphicsApi api, bool conflict = false)
{
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (std::chrono::steady_clock::now() < deadline)
    {
        auto picked = picker.Poll(revision, api, conflict);
        if (!picker.Pending()) return picked;
        std::this_thread::sleep_for(1ms);
    }
    throw std::runtime_error("picker did not complete");
}
}

int main()
{
    try
    {
        static MiModPicker picker;
        std::promise<void> release;
        std::shared_ptr<mi::WorkLane::Task<int>> detached;
        {
            mi::WorkLane temporary;
            detached = temporary.Submit([gate = release.get_future().share()] { gate.wait(); return 17; });
        }
        Check(bool(detached), "worker was not queued");
        release.set_value();
        const auto deadline = std::chrono::steady_clock::now() + 5s;
        while (!detached->Ready() && std::chrono::steady_clock::now() < deadline) std::this_thread::sleep_for(1ms);
        Check(detached->Ready() && detached->Take() == 17, "worker failed after its owner was destroyed");
        const auto api = HostGraphicsApi::Dx12;
        constexpr std::uint64_t revision = 1;
        std::promise<void> dismiss;
        auto dialog = dismiss.get_future().share();
        const auto caller = GetCurrentThreadId();
        const auto select = []() -> std::optional<Selection> {
            Selection draft;
            draft.ini = "C:/Mods/Outfit.ini";
            return draft;
        };
        Queue(picker, revision, api, [caller, dialog, select] {
            Check(GetCurrentThreadId() != caller, "dialog ran on the menu thread");
            Check(dialog.wait_for(5s) == std::future_status::ready, "menu waited for the dialog");
            dialog.get();
            return select();
        });
        Check(!picker.Poll(revision, api, false) && picker.Pending(), "poll consumed an open dialog");
        Check(!picker.Start(revision, api, select), "a repeated click queued another dialog");
        dismiss.set_value();
        Check(Finish(picker, revision, api) == select(), "selected draft was lost or modified");

        Queue(picker, revision, api, [] { return std::optional<Selection>{}; });
        Check(!Finish(picker, revision, api), "Cancel changed the draft");
        Queue(picker, revision, api, select);
        Check(!Finish(picker, revision + 1, api), "stale selection overwrote a new draft");
        Queue(picker, revision, api, select);
        Check(!Finish(picker, revision, HostGraphicsApi::Dx11), "selection survived a backend change");
        Queue(picker, revision, api, select);
        Check(!Finish(picker, revision, api, true), "selection overwrote a config conflict");
        std::cout << "PASS MI picker worker, pending dialog, repeated click, cancel and stale result\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
