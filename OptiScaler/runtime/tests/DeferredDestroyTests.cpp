#include <runtime/DeferredDestroy.h>
#include <cstdio>
#include <cstdlib>

namespace
{
void Check(bool ok, const char* msg)
{
    if (!ok)
    {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        std::exit(1);
    }
}

struct Counter
{
    int* destroyed = nullptr;
    bool enqueueAnother = false;
    Counter(int* d, bool e) noexcept : destroyed(d), enqueueAnother(e) {}
    Counter(const Counter&) = delete;
    Counter& operator=(const Counter&) = delete;
    ~Counter()
    {
        if (destroyed)
            ++(*destroyed);
        if (enqueueAnother)
            DeferredDestroy::Enqueue(std::make_unique<Counter>(destroyed, false), 5000);
    }
};
} // namespace

int main()
{
    int count = 0;
    const uint64_t now = GetTickCount64();

    // Before context probe init (unknown loader context), Enqueue must queue safely
    // and Collect must refuse to run destructors.
    DeferredDestroy::Enqueue(std::make_unique<Counter>(&count, false), 0);
    Check(DeferredDestroy::PendingCount() == 1, "entry queued before context probe init");
    Check(DeferredDestroy::Collect(now + 1000) == 0 && count == 0, "collect refuses unknown loader context");

    ModuleLifetime::InitializeContextProbe();
    Check(DeferredDestroy::Collect(now + 1000) == 1 && count == 1 && DeferredDestroy::PendingCount() == 0,
          "collect retires expired entry once loader context is ready");
    count = 0;

    // Enqueue with a 500ms delay; immediate collect must retain it.
    DeferredDestroy::Enqueue(std::make_unique<Counter>(&count, false), 500);
    Check(DeferredDestroy::PendingCount() == 1, "entry queued");
    Check(DeferredDestroy::Collect(now + 100) == 0 && count == 0, "entry must not retire before deadline");

    // Re-entrant enqueue from inside destructor must not deadlock.
    DeferredDestroy::Enqueue(std::make_unique<Counter>(&count, true), 100);
    Check(DeferredDestroy::PendingCount() == 2, "two entries queued");
    const size_t retired1 = DeferredDestroy::Collect(now + 200);
    Check(retired1 == 1 && count == 1, "only expired entry retired");
    Check(DeferredDestroy::PendingCount() == 2, "re-entrant child queued without deadlock");

    // Expire remaining entries.
    const size_t retired2 = DeferredDestroy::Collect(now + 10000);
    Check(retired2 == 2 && count == 3 && DeferredDestroy::PendingCount() == 0, "all remaining entries retired");

    // Process exit / detach gate must refuse destruction without crashing.
    ModuleLifetime::detaching.store(true, std::memory_order_release);
    DeferredDestroy::Enqueue(std::make_unique<Counter>(&count, false), 0);
    Check(DeferredDestroy::Collect(now + 20000) == 0 && count == 3, "no destruction while detaching");
    ModuleLifetime::detaching.store(false, std::memory_order_release);

    std::printf("DeferredDestroyTests PASSED\n");
    return 0;
}
