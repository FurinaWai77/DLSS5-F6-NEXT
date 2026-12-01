#include <runtime/PrivateGraphicsScope.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <type_traits>

bool PrivateGraphicsScopeActiveFromOtherTranslationUnit();
void ObserveDescriptorMirrorBypassFromOtherTranslationUnit(const void* description);

namespace
{
unsigned checks = 0;
void Check(bool ok, const char* what)
{
    ++checks;
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", what); std::exit(1); }
}
}

int main()
{
    using namespace PrivateGraphics;
    static_assert(!std::is_copy_constructible_v<Scope> && !std::is_move_constructible_v<Scope>);
    Check(!Active() && !PrivateGraphicsScopeActiveFromOtherTranslationUnit(), "initial state");
    {
        Scope outer;
        Check(Active() && PrivateGraphicsScopeActiveFromOtherTranslationUnit(), "cross-unit scope");
        { Scope inner; Check(Active(), "nested scope active"); }
        Check(Active(), "outer scope survives nested scope");
        Check(Invoke([] { return Active() ? 37 : 0; }) == 37 && Active(), "invoke returns value");
        try { Invoke([] { throw 1; }); } catch (int) {}
        Check(Active(), "throw restores outer scope");

        std::atomic<bool> workerReady = false, releaseWorker = false;
        std::atomic<bool> workerOk = false;
        std::thread worker([&] {
            bool ok = !Active() && !PrivateGraphicsScopeActiveFromOtherTranslationUnit();
            { Scope nested; ok = ok && Active() && PrivateGraphicsScopeActiveFromOtherTranslationUnit(); }
            ok = ok && !Active();
            workerOk.store(ok, std::memory_order_release);
            workerReady.store(true, std::memory_order_release);
            while (!releaseWorker.load(std::memory_order_acquire)) std::this_thread::yield();
        });
        while (!workerReady.load(std::memory_order_acquire)) std::this_thread::yield();
        Check(workerOk.load(std::memory_order_acquire) && Active(), "other thread isolated");
        releaseWorker.store(true, std::memory_order_release);
        worker.join();
    }
    Check(!Active() && !PrivateGraphicsScopeActiveFromOtherTranslationUnit(), "scope exited");
    try { Scope outer; throw 1; } catch (int) {}
    Check(!Active(), "exception restores public context");
    int description = 0, otherDescription = 0;
    {
        DescriptorMirror mirror;
        Check(Active() && DescriptorMirror::Active(), "mirror writes are private");
        mirror.BeginHeapCreation(&description);
        ObserveDescriptorMirrorBypassFromOtherTranslationUnit(&otherDescription);
        std::thread worker([&] { ObserveDescriptorMirrorBypassFromOtherTranslationUnit(&description); });
        worker.join();
        Check(!mirror.EndHeapCreation(), "a different request or thread must not acknowledge the mirror");
        mirror.BeginHeapCreation(&description);
        {
            DescriptorMirror inner;
            inner.BeginHeapCreation(&otherDescription);
            ObserveDescriptorMirrorBypassFromOtherTranslationUnit(&otherDescription);
            Check(inner.EndHeapCreation(), "inner mirror observed independently");
        }
        ObserveDescriptorMirrorBypassFromOtherTranslationUnit(&description);
        Check(mirror.EndHeapCreation(), "outer mirror restored, cross-unit bypass observed");
    }
    Check(!Active() && !DescriptorMirror::Active(), "mirror scope left subsequent game work public");
    std::printf("PASS %u private graphics scope checks\n", checks);
}
