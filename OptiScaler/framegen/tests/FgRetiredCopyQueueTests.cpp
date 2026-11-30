// SPDX-License-Identifier: GPL-3.0-or-later
#include <d3d12.h>

#include "../FgRetiredCopyQueue.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>

namespace
{
unsigned g_checks = 0;

void Require(bool cond, const char* msg)
{
    ++g_checks;
    if (!cond)
    {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        std::exit(1);
    }
}

class MockResource final : public IUnknown
{
  public:
    MockResource() = default;
    ~MockResource()
    {
        if (destroyedFlag)
            *destroyedFlag = true;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void**) override { return E_NOINTERFACE; }

    ULONG STDMETHODCALLTYPE AddRef() override { return ++refCount; }

    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG next = --refCount;
        if (next == 0)
            delete this;
        return next;
    }

    std::atomic<ULONG> refCount { 1 };
    bool* destroyedFlag = nullptr;
};

template <typename T>
struct ThrowingAllocator
{
    using value_type = T;

    bool* shouldThrow = nullptr;

    ThrowingAllocator() = default;
    explicit ThrowingAllocator(bool* flag) noexcept : shouldThrow(flag) {}

    template <typename U>
    ThrowingAllocator(const ThrowingAllocator<U>& other) noexcept : shouldThrow(other.shouldThrow) {}

    T* allocate(size_t n)
    {
        if (shouldThrow && *shouldThrow)
            throw std::bad_alloc();
        return static_cast<T*>(::operator new(n * sizeof(T)));
    }

    void deallocate(T* p, size_t) noexcept { ::operator delete(p); }

    template <typename U>
    bool operator==(const ThrowingAllocator<U>& other) const noexcept
    {
        return shouldThrow == other.shouldThrow;
    }

    template <typename U>
    bool operator!=(const ThrowingAllocator<U>& other) const noexcept
    {
        return !(*this == other);
    }
};
} // namespace

int main()
{
    // 1. Astra P1 out-of-order submission test:
    // Slot A (0) records & retires texA while open; Slot B (1) submits first and completes fence 10.
    // texB must be released, while texA MUST remain retained because Slot A has not submitted yet.
    {
        framegen::RetiredCopyQueue<MockResource, 4> queue;
        bool texADestroyed = false;
        bool texBDestroyed = false;

        auto* texA = new MockResource();
        texA->destroyedFlag = &texADestroyed;
        auto* texB = new MockResource();
        texB->destroyedFlag = &texBDestroyed;

        // Slot A is currently open (slotOpen=true); old texA belongs to Slot A.
        queue.Retire(texA, 0, true, 5, 6);
        // Slot B is open (slotOpen=true); old texB belongs to Slot B.
        queue.Retire(texB, 1, true, 4, 7);
        Require(queue.Size() == 2, "both retired copies enter queue");

        // Slot B executes and signals fence 10 BEFORE Slot A submits!
        queue.ObserveSlotSubmitted(1, 10);
        queue.Collect(10);

        Require(texBDestroyed, "Slot B submitted & completed copy is released");
        Require(!texADestroyed && texA->refCount.load() == 1,
                "Slot A open-list copy MUST stay retained when Slot B advances shared fence");
        Require(queue.Size() == 1, "only Slot A retired copy remains pending");

        // Even higher unrelated fence completions cannot release unsubmitted Slot A.
        queue.Collect(999);
        Require(!texADestroyed && texA->refCount.load() == 1,
                "higher unrelated fence cannot release unsubmitted Slot A copy");

        // Slot A finally executes and signals fence 15.
        queue.ObserveSlotSubmitted(0, 15);
        queue.Collect(14);
        Require(!texADestroyed && texA->refCount.load() == 1,
                "Slot A copy remains retained while fence < 15");

        // Device removal (UINT64_MAX) is NEVER completion.
        queue.Collect(UINT64_MAX);
        Require(!texADestroyed && texA->refCount.load() == 1,
                "device removal UINT64_MAX must never release retired copy");

        queue.Collect(15);
        Require(texADestroyed && queue.Empty(),
                "Slot A copy is released once Slot A reaches fence 15");
    }

    // 2. Closed slot with failed Signal (lastSignaledFence != slotFence) stays retained indefinitely.
    {
        framegen::RetiredCopyQueue<MockResource, 4> queue;
        bool destroyed = false;
        auto* tex = new MockResource();
        tex->destroyedFlag = &destroyed;

        queue.Retire(tex, 2, false, 6, 7);
        queue.Collect(100);
        Require(!destroyed && tex->refCount.load() == 1,
                "closed slot with unsignaled fence is never prematurely released");
        queue.Clear();
        Require(destroyed, "Clear on full teardown releases retained entry");
    }

    // 3. Closed slot already submitted with matching signaled fence retires cleanly at that fence.
    {
        framegen::RetiredCopyQueue<MockResource, 4> queue;
        bool destroyed = false;
        auto* tex = new MockResource();
        tex->destroyedFlag = &destroyed;

        queue.Retire(tex, 3, false, 22, 22);
        queue.Collect(21);
        Require(!destroyed && tex->refCount.load() == 1,
                "already-signaled closed slot waits for its exact fence 22");
        queue.Collect(22);
        Require(destroyed && queue.Empty(),
                "already-signaled closed slot releases cleanly at fence 22");
    }

    // 4. Unknown / external slot (UINT_MAX) ignores slot submissions and survives until Clear/Quarantine.
    {
        framegen::RetiredCopyQueue<MockResource, 4> queue;
        bool destroyed = false;
        auto* tex = new MockResource();
        tex->destroyedFlag = &destroyed;

        queue.Retire(tex, UINT_MAX, true, 5, 5);
        queue.ObserveSlotSubmitted(0, 50);
        queue.Collect(1000);
        Require(!destroyed && tex->refCount.load() == 1,
                "external/unknown owner slot stays retained until explicit teardown");
        queue.QuarantineDetachAll();
        Require(!destroyed && tex->refCount.load() == 1 && queue.Empty(),
                "QuarantineDetachAll leaks safely instead of freeing uncertain GPU resource");
        tex->Release();
        Require(destroyed, "explicit cleanup destroys leaked test resource");
    }

    // 5. Astra P2 OOM safety: allocation failure in reserve() must NEVER release raw COM pointer.
    {
        bool failAlloc = false;
        using Entry = framegen::RetiredCopyEntry<MockResource>;
        ThrowingAllocator<Entry> alloc(&failAlloc);
        framegen::RetiredCopyQueue<MockResource, 4, ThrowingAllocator<Entry>> queue(alloc);

        bool destroyed = false;
        auto* rawTex = new MockResource();
        rawTex->destroyedFlag = &destroyed;

        failAlloc = true;
        queue.Retire(rawTex, 0, true, 0, 1);
        failAlloc = false;

        Require(!destroyed && rawTex->refCount.load() == 1 && queue.Empty(),
                "OOM during reserve() must keep raw COM refcount untouched instead of releasing early");
        rawTex->Release();
        Require(destroyed, "manual cleanup after OOM test frees mock resource");
    }

    std::printf("FG retired copy queue PASS checks=%u\n", g_checks);
    return 0;
}
