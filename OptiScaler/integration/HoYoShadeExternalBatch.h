#pragma once
#include "HoYoShadeExternalIdentity.h"
#include <d3d12.h>
#include <wrl/client.h>
#include <array>
#include <atomic>
#include <memory>
#include <mutex>

namespace HoYoShade::ExternalBatch
{
enum class Progress { Pending, Complete, Lost };
// A Reset closes the executable generation. Execute can return on another
// thread after Reset, so reserve the generation before entering the driver.
class Recording final
{
    using Fence = Microsoft::WRL::ComPtr<ID3D12Fence>;
    struct Tail
    {
        Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue;
        Fence fence;
        UINT64 value = 0;
    };
    std::array<Tail, 4> tails_{};
    std::array<std::shared_ptr<void>, 4> keepAlives_{};
    mutable std::mutex mutex_;
    // Serialize only submissions containing this executable generation. Different
    // direct queues can legally replay it and must order its shared FX scratch.
    std::mutex submitOrder_;
    Fence prepared_;
    UINT64 preparedValue_ = 0;
    unsigned submitting_ = 0;
    std::atomic<bool> closed_{};
    bool lost_ = false;
    bool timingAmbiguous_ = false;
    ID3D12CommandList *const list_; // The list-owned state observer closes this generation on destruction.
  public:
    explicit Recording(ID3D12CommandList *list) : list_(list)
    {
    }
    void Quarantine() noexcept
    {
        std::lock_guard lock(mutex_);
        lost_ = true;
    }
    void Prepared(ID3D12Fence *fence, UINT64 value) noexcept
    {
        std::lock_guard lock(mutex_);
        prepared_ = fence;
        preparedValue_ = value;
    }
    bool Begin(ID3D12CommandQueue *queue, UINT count, ID3D12CommandList *const *lists) noexcept
    {
        if (!lists || closed_.load(std::memory_order_acquire))
            return false;
        unsigned matches = 0;
        for (UINT i = 0; i < count; ++i)
            if ((lists[i] == list_ || ExternalIdentity::Resolve<ID3D12GraphicsCommandList>(lists[i]).Get() == list_) &&
                ++matches == 2)
                break;
        if (!matches) return false;
        submitOrder_.lock();
        std::lock_guard lock(mutex_);
        if (closed_.load(std::memory_order_relaxed))
        {
            submitOrder_.unlock();
            return false;
        }
        timingAmbiguous_ |= matches > 1 || bool(tails_.front().queue);
        for (const auto &tail : tails_)
            if (tail.queue && tail.fence)
            {
                const auto done = tail.fence->GetCompletedValue();
                if (done == UINT64_MAX || (tail.queue.Get() != queue && done < tail.value &&
                    (!queue || FAILED(queue->Wait(tail.fence.Get(), tail.value))))) lost_ = true;
            }
        if (!prepared_ || prepared_->GetCompletedValue() == UINT64_MAX)
            lost_ = true;
        if (prepared_ && prepared_->GetCompletedValue() < preparedValue_ &&
            (!queue || FAILED(queue->Wait(prepared_.Get(), preparedValue_))))
            lost_ = true;
        ++submitting_;
        return true;
    }
    void Submitted(ID3D12CommandQueue *queue) noexcept
    {
        std::lock_guard lock(mutex_);
        if (!submitting_)
        {
            lost_ = true;
            return;
        }
        std::lock_guard order(submitOrder_, std::adopt_lock);
        --submitting_;
        if (!queue || queue->GetDesc().Type != D3D12_COMMAND_LIST_TYPE_DIRECT)
        {
            lost_ = true;
            return;
        }
        Tail *tail = nullptr;
        for (auto &entry : tails_)
        {
            if (entry.queue.Get() == queue)
            {
                tail = &entry;
                break;
            }
            if (!entry.queue && !tail)
                tail = &entry;
        }
        if (!tail)
        {
            lost_ = true;
            return;
        }
        if (!tail->queue)
        {
            Microsoft::WRL::ComPtr<ID3D12Device> device;
            if (FAILED(queue->GetDevice(IID_PPV_ARGS(&device))) ||
                FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&tail->fence))))
            {
                lost_ = true;
                return;
            }
            tail->queue = queue;
        }
        if (tail->value == UINT64_MAX - 1 || FAILED(queue->Signal(tail->fence.Get(), ++tail->value)))
            lost_ = true;
    }
    void Reset(ID3D12CommandList *list) noexcept
    {
        if (list != list_)
            return;
        std::lock_guard lock(mutex_);
        closed_.store(true, std::memory_order_release);
    }
    bool Executed() const noexcept
    {
        std::lock_guard lock(mutex_);
        return !lost_ && bool(tails_[0].queue);
    }
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> TimingQueue(bool requireRetired, bool *pending = nullptr) const noexcept
    {
        if (pending) *pending = false;
        std::unique_lock lock(mutex_, std::try_to_lock);
        if (!lock.owns_lock() || submitting_) {
            if (pending) *pending = true;
            return {};
        }
        const auto &tail = tails_.front();
        if (lost_ || timingAmbiguous_) return {};
        if (requireRetired && !closed_.load(std::memory_order_relaxed)) {
            if (pending) *pending = true;
            return {};
        }
        if (!tail.queue) return {};
        const auto completed = tail.fence->GetCompletedValue();
        if (completed == UINT64_MAX) return {};
        if (requireRetired && completed < tail.value) {
            if (pending) *pending = true;
            return {};
        }
        return tail.queue;
    }
    bool KeepAlive(const std::shared_ptr<void> &owner) noexcept
    {
        if (!owner) return false;
        try
        {
            std::lock_guard lock(mutex_);
            for (auto &slot : keepAlives_)
                if (!slot)
                {
                    slot = owner;
                    return true;
                }
            return false;
        }
        catch (...)
        {
            return false;
        }
    }
    Progress GpuState() const noexcept
    {
        std::lock_guard lock(mutex_);
        if (lost_) return Progress::Lost;
        if (submitting_) return Progress::Pending;
        if (!closed_.load(std::memory_order_relaxed) && !tails_.front().queue)
            return Progress::Pending;
        if (prepared_)
        {
            const auto done = prepared_->GetCompletedValue();
            if (done == UINT64_MAX) return Progress::Lost;
            if (done < preparedValue_) return Progress::Pending;
        }
        for (const auto &tail : tails_)
            if (tail.queue)
            {
                const auto done = tail.fence ? tail.fence->GetCompletedValue() : UINT64_MAX;
                if (done == UINT64_MAX) return Progress::Lost;
                if (done < tail.value) return Progress::Pending;
            }
        return Progress::Complete;
    }
    bool GpuIdle() const noexcept { return GpuState() == Progress::Complete; }
    bool WaitForGpuIdle(DWORD timeoutMs) noexcept
    {
        struct WaitTarget { Fence fence; UINT64 value = 0; };
        std::array<WaitTarget, 5> pending{};
        size_t count = 0;
        {
            std::lock_guard lock(mutex_);
            if (lost_ || submitting_ || !tails_.front().queue)
                return false;
            if (prepared_)
            {
                const auto done = prepared_->GetCompletedValue();
                if (done == UINT64_MAX) return false;
                if (done < preparedValue_) pending[count++] = {prepared_, preparedValue_};
            }
            for (const auto &tail : tails_)
                if (tail.queue)
                {
                    const auto done = tail.fence ? tail.fence->GetCompletedValue() : UINT64_MAX;
                    if (done == UINT64_MAX) return false;
                    if (done < tail.value && count < pending.size()) pending[count++] = {tail.fence, tail.value};
                }
        }
        if (!count) return true;
        HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!ev) return false;
        const auto start = GetTickCount64();
        bool ok = true;
        for (size_t i = 0; i < count; ++i)
        {
            const auto elapsed = GetTickCount64() - start;
            const DWORD remain = elapsed >= timeoutMs ? 0 : static_cast<DWORD>(timeoutMs - elapsed);
            ResetEvent(ev);
            if (FAILED(pending[i].fence->SetEventOnCompletion(pending[i].value, ev)) ||
                WaitForSingleObject(ev, remain) != WAIT_OBJECT_0)
            {
                ok = false;
                break;
            }
        }
        CloseHandle(ev);
        return ok && GpuIdle();
    }
    Progress State(bool *noMoreSubmissions = nullptr) const noexcept
    {
        std::lock_guard lock(mutex_);
        const bool sealed = closed_.load(std::memory_order_relaxed) && !submitting_;
        if (noMoreSubmissions) *noMoreSubmissions = sealed;
        if (lost_) return Progress::Lost;
        bool pending = !sealed;
        for (const auto &tail : tails_)
            if (tail.queue)
            {
                const auto done = tail.fence->GetCompletedValue();
                if (done == UINT64_MAX) return Progress::Lost;
                pending |= done < tail.value;
            }
        return pending ? Progress::Pending : Progress::Complete;
    }
    bool Complete() const noexcept { return State() == Progress::Complete; }
    bool Closed() const noexcept { return closed_.load(std::memory_order_acquire); }
};

using Use = std::shared_ptr<Recording>;
class Monitor final
{
    static constexpr size_t Capacity = 8;
    std::mutex mutex_;
    std::array<Use, Capacity> active_{};
    std::atomic<bool> watching_{};
    bool poisoned_ = false;

    void Refresh()
    {
        bool any = false;
        for (auto &slot : active_)
        {
            if (!slot) continue;
            if (slot->Closed())
            {
                bool sealed = false;
                const auto progress = slot->State(&sealed);
                if (sealed && progress != Progress::Pending)
                {
                    poisoned_ |= progress == Progress::Lost;
                    slot.reset();
                    continue;
                }
            }
            any = true;
        }
        watching_.store(any, std::memory_order_release);
    }

  public:
    bool Arm(const Use &use)
    {
        std::lock_guard lock(mutex_);
        Refresh();
        if (poisoned_ || !use)
            return false;
        Use *empty = nullptr;
        for (auto &slot : active_)
        {
            if (!slot)
            {
                if (!empty) empty = &slot;
                continue;
            }
            if (slot->GpuState() != Progress::Complete)
                return false;
        }
        if (!empty)
            return false;
        *empty = use;
        watching_.store(true, std::memory_order_release);
        return true;
    }
    Use Begin(ID3D12CommandQueue *queue, UINT count, ID3D12CommandList *const *lists)
    {
        if (!watching_.load(std::memory_order_acquire))
            return {};
        std::array<Use, Capacity> snapshot{};
        size_t n = 0;
        {
            std::lock_guard lock(mutex_);
            Refresh();
            if (!watching_.load(std::memory_order_relaxed)) return {};
            for (const auto &slot : active_)
                if (slot) snapshot[n++] = slot;
        }
        for (size_t i = 0; i < n; ++i)
            if (snapshot[i]->Begin(queue, count, lists))
                return snapshot[i];
        return {};
    }
    void Reset(ID3D12CommandList *list)
    {
        if (!watching_.load(std::memory_order_acquire))
            return;
        std::lock_guard lock(mutex_);
        for (auto &slot : active_)
            if (slot) slot->Reset(list);
        Refresh();
    }
};
inline Monitor &Submissions()
{
    static auto *monitor = new Monitor;
    return *monitor;
}
} // namespace HoYoShade::ExternalBatch
