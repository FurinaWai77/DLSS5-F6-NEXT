#pragma once

#include <runtime/HookCpuTiming.h>
#include <mutex>

namespace zzmi
{
enum class CpuStage { Recording, Descriptors, PrepareSubmit, PlaybackLock, Execute, Retirement, SourcePresent, Overlay, Count };

struct CpuTimingReport
{
    std::uint64_t frame = 0, observedAt = 0, scopes = 0;
    std::array<double, static_cast<std::size_t>(CpuStage::Count)> milliseconds{};

    double At(CpuStage stage) const noexcept { return milliseconds[static_cast<std::size_t>(stage)]; }
    double ModMilliseconds() const noexcept
    {
        return At(CpuStage::Recording) + At(CpuStage::Descriptors) + At(CpuStage::PrepareSubmit) +
            At(CpuStage::PlaybackLock) + At(CpuStage::Retirement) + At(CpuStage::SourcePresent) + At(CpuStage::Overlay);
    }
};

class CpuTiming
{
    static constexpr std::uint64_t Writers = UINT32_MAX;
    static constexpr unsigned SamplePeriod = 32;
    // The high word identifies the armed source interval. Closing the gate
    // stops new contributions while any in-progress atomic writes finish.
    std::atomic<std::uint64_t> gate_{0};
    std::array<std::atomic<std::uint64_t>, static_cast<std::size_t>(CpuStage::Count)> ticks_{};
    std::atomic<std::uint64_t> scopes_{0};
    std::mutex boundary_;
    const void* source_ = nullptr;
    std::uint32_t generation_ = 0;
    std::uint64_t frame_ = 0, sampling_ = 0;
    CpuTimingReport report_;

    void Add(std::uint64_t generation, CpuStage stage, std::uint64_t ticks) noexcept
    {
        auto gate = gate_.load(std::memory_order_relaxed);
        while (gate >> 32 == generation)
        {
            if (!gate_.compare_exchange_weak(gate, gate + 1, std::memory_order_acquire, std::memory_order_relaxed)) continue;
            ticks_[static_cast<std::size_t>(stage)].fetch_add(ticks, std::memory_order_relaxed);
            scopes_.fetch_add(1, std::memory_order_relaxed);
            gate_.fetch_sub(1, std::memory_order_acq_rel);
            return;
        }
    }

public:
    class Scope
    {
        inline static thread_local bool inside_ = false;
        CpuTiming& owner_;
        CpuStage stage_;
        std::uint64_t generation_ = 0;
        std::int64_t start_ = 0;

    public:
        Scope(CpuTiming& owner, CpuStage stage) noexcept : owner_(owner), stage_(stage)
        {
            if (inside_) return;
            generation_ = owner_.gate_.load(std::memory_order_relaxed) >> 32;
            if (generation_)
            {
                inside_ = true;
                start_ = HookCpuTiming::Tick();
            }
        }
        ~Scope() { Finish(); }
        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;
        void Finish() noexcept
        {
            if (!generation_) return;
            const auto end = HookCpuTiming::Tick();
            if (start_ > 0 && end >= start_) owner_.Add(generation_, stage_, static_cast<std::uint64_t>(end - start_));
            generation_ = 0;
            inside_ = false;
        }
    };

    CpuTimingReport Advance(const void* source, bool enabled) noexcept
    {
        std::lock_guard lock(boundary_);
        gate_.fetch_and(Writers, std::memory_order_acq_rel);
        if (!enabled || source_ != source)
        {
            source_ = enabled ? source : nullptr;
            frame_ = sampling_ = 0;
            report_ = {};
        }
        if (!enabled) return {};
        ++frame_;
        if (gate_.load(std::memory_order_acquire)) return {};

        CpuTimingReport sample;
        if (sampling_)
        {
            static const double millisecondsPerTick = [] {
                LARGE_INTEGER frequency{};
                return QueryPerformanceFrequency(&frequency) && frequency.QuadPart > 0 ? 1000.0 / double(frequency.QuadPart) : 0.0;
            }();
            sample.scopes = scopes_.load(std::memory_order_relaxed);
            if (sample.scopes && millisecondsPerTick > 0.0)
            {
                sample.frame = sampling_;
                sample.observedAt = GetTickCount64();
                for (std::size_t i = 0; i < ticks_.size(); ++i)
                    sample.milliseconds[i] = double(ticks_[i].load(std::memory_order_relaxed)) * millisecondsPerTick;
                report_ = sample;
            }
            sampling_ = 0;
        }
        if ((frame_ - 1) % SamplePeriod == 0)
        {
            for (auto& total : ticks_) total.store(0, std::memory_order_relaxed);
            scopes_.store(0, std::memory_order_relaxed);
            sampling_ = frame_ + 1;
            if (!++generation_) ++generation_;
            gate_.store(std::uint64_t(generation_) << 32, std::memory_order_release);
        }
        return sample;
    }

    CpuTimingReport Latest() noexcept
    {
        std::lock_guard lock(boundary_);
        return GetTickCount64() - report_.observedAt < 5000 ? report_ : CpuTimingReport{};
    }
};
}
