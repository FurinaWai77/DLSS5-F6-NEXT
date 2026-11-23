#pragma once

#include <Windows.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <type_traits>
#include <utility>

namespace mi
{
class WorkLane final
{
    std::mutex mutex_;
    std::condition_variable wake_;
    std::function<void()> pending_;
    bool running_ = false;

    struct Start { WorkLane* lane; HMODULE module; };

    static DWORD WINAPI Run(void* value) noexcept
    {
        const auto start = *static_cast<Start*>(value);
        delete static_cast<Start*>(value);
        auto& lane = *start.lane;
        for (;;)
        {
            std::function<void()> job;
            {
                std::unique_lock lock(lane.mutex_);
                if (!lane.wake_.wait_for(lock, std::chrono::seconds(3), [&] { return bool(lane.pending_); }))
                {
                    lane.running_ = false;
                    break;
                }
                job.swap(lane.pending_);
            }
            job();
        }
        FreeLibraryAndExitThread(start.module, 0);
    }

public:
    template<class Result> struct Task
    {
        Result value{};
        std::exception_ptr failure;
        std::atomic_bool ready{false};
        bool Ready() const noexcept { return ready.load(std::memory_order_acquire); }
        Result Take()
        {
            if (failure) std::rethrow_exception(failure);
            return std::move(value);
        }
    };

    template<class Fn, class Result = std::invoke_result_t<Fn>>
    std::shared_ptr<Task<Result>> Submit(Fn&& compute)
    {
        std::unique_lock lock(mutex_, std::try_to_lock);
        if (!lock || pending_) return {};
        auto task = std::make_shared<Task<Result>>();
        auto job = [task, fn = std::forward<Fn>(compute)]() mutable noexcept {
            try { task->value = fn(); }
            catch (...) { task->failure = std::current_exception(); }
            task->ready.store(true, std::memory_order_release);
        };
        std::function<void()> pending(std::move(job));
        if (!running_)
        {
            auto start = std::make_unique<Start>();
            start->lane = this;
            if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                reinterpret_cast<LPCWSTR>(&Run), &start->module))
            { return {}; }
            const auto module = start->module;
            auto* argument = start.release();
            const auto worker = CreateThread(nullptr, 0, Run, argument, 0, nullptr);
            if (!worker)
            { delete argument; FreeLibrary(module); return {}; }
            CloseHandle(worker);
            running_ = true;
        }
        pending_ = std::move(pending);
        lock.unlock();
        wake_.notify_one();
        return task;
    }
};
}
