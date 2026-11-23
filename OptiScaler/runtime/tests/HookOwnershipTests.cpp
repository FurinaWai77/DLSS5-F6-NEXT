// SPDX-License-Identifier: GPL-3.0-or-later
#include <hooks/HookOwnership.h>
#include <unknwn.h>
#include <hooks/HookTransaction.h>
#include <cassert>
#include <cstdio>

namespace
{
__declspec(noinline) int __cdecl Target(int input)
{
    volatile int value = input;
    return value * 3 + 7;
}
using Function = int(__cdecl*)(int);
Function original = nullptr;
Function mirrored = nullptr;
unsigned forwards = 0;
__declspec(noinline) int __cdecl Hook(int input)
{
    ++forwards;
    return original(input) + 100;
}
__declspec(noinline) int __cdecl OuterTarget(int input)
{
    volatile int value = input;
    return value * 5 + 3;
}
Function outerOriginal = &OuterTarget;
__declspec(noinline) int __cdecl OuterHook(int input) { return outerOriginal(input) + 200; }
}

int main()
{
    using namespace HookOwnership;
    Own::Slot slot;
    const auto entry = reinterpret_cast<PVOID>(&Target);
    const auto hook = reinterpret_cast<PVOID>(&Hook);
    const auto add = [&](Own::Batch& batch) {
        return batch.Add(slot, reinterpret_cast<PVOID*>(&original), reinterpret_cast<PVOID*>(&mirrored), entry, hook);
    };
    using Phase = Own::Batch::Phase;
    const auto diagnostics = [](const Own::Batch& batch, LONG error, Phase phase, LONG aborted, const char* name) {
        assert(batch.Error() == error && batch.FailurePhase() == phase);
        assert(batch.AbortResult() == aborted && std::strcmp(batch.PhaseName(), name) == 0);
    };
    // A rejected nested Begin owns nothing. Both explicit Commit and destructor
    // cleanup must leave the real outer Detours transaction and fresh B intact.
    for (bool explicitCommit : {false, true})
    {
        {
            HookTransactions::Transaction outer;
            assert(outer.Attach(reinterpret_cast<PVOID*>(&outerOriginal), &OuterHook) == NO_ERROR);
            {
                Own::Batch rejected;
                diagnostics(rejected, ERROR_INVALID_OPERATION, Phase::Begin, ERROR_IO_PENDING, "begin");
                assert(add(rejected) == ERROR_INVALID_OPERATION);
                assert(rejected.Fail(ERROR_INVALID_PARAMETER) == ERROR_INVALID_OPERATION);
                if (explicitCommit) assert(rejected.Commit() == ERROR_INVALID_OPERATION);
                diagnostics(rejected, ERROR_INVALID_OPERATION, Phase::Begin, ERROR_IO_PENDING, "begin");
                assert(!slot.live && !slot.executed && !slot.mirror && original == nullptr);
            }
            assert(outer.Commit() == NO_ERROR && OuterTarget(4) == 223 && Target(4) == 19);
        }
        HookTransactions::Transaction cleanup;
        assert(cleanup.Detach(reinterpret_cast<PVOID*>(&outerOriginal), &OuterHook) == NO_ERROR);
        assert(cleanup.Commit() == NO_ERROR && OuterTarget(4) == 23);
    }
    for (unsigned install = 0; install < 2; ++install)
    {
        Own::Batch batch;
        assert(add(batch) == NO_ERROR && batch.Commit() == NO_ERROR);
        diagnostics(batch, NO_ERROR, Phase::Complete, ERROR_IO_PENDING, "complete");
        assert(slot.live && slot.detachReady && slot.transaction == reinterpret_cast<PVOID>(original));
        assert(mirrored == original && Target(4) == 119 && forwards == install + 1);
        {
            Own::Batch duplicate;
            assert(add(duplicate) == NO_ERROR && duplicate.Commit() == NO_ERROR);
            assert(original(4) == 19 && mirrored(4) == 19);
        }
        const auto trampoline = original;
        original = &Target;
        assert(Own::Detach(slot) == ERROR_INVALID_OPERATION && slot.live);
        original = trampoline;
        assert(Own::DetachAll({&slot}) == NO_ERROR);
        assert(!slot.live && !slot.executed && !slot.mirror && Target(4) == 19);
        assert(original == &Target && mirrored == original && slot.transaction == entry);
    }
    {
        Own::Batch rollback;
        assert(add(rollback) == NO_ERROR);
        assert(rollback.Add(slot, nullptr, nullptr, entry, hook) == ERROR_INVALID_PARAMETER);
        diagnostics(rollback, ERROR_INVALID_PARAMETER, Phase::Validate, ERROR_IO_PENDING, "validate");
        assert(rollback.Fail(ERROR_ACCESS_DENIED) == ERROR_INVALID_PARAMETER);
        assert(rollback.Commit() == ERROR_INVALID_PARAMETER);
        diagnostics(rollback, ERROR_INVALID_PARAMETER, Phase::Validate, NO_ERROR, "validate");
        assert(!slot.live && Target(4) == 19 && original == &Target);
    }
    {
        // Real Attach failure: RET with no patchable padding. An earlier valid
        // attach in this same transaction must roll back, retaining its error.
        auto* code = static_cast<unsigned char*>(VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
        assert(code); code[0] = 0xc3;
        const BOOL previousIgnore = DetourSetIgnoreTooSmall(FALSE);
        Own::Slot bad; PVOID badOriginal = nullptr;
        {
            Own::Batch rollback;
            assert(add(rollback) == NO_ERROR);
            assert(rollback.Add(bad, &badOriginal, nullptr, code, hook) == ERROR_INVALID_BLOCK);
            diagnostics(rollback, ERROR_INVALID_BLOCK, Phase::Attach, ERROR_IO_PENDING, "attach");
            assert(rollback.Fail(ERROR_INVALID_PARAMETER) == ERROR_INVALID_BLOCK);
            assert(rollback.Commit() == ERROR_INVALID_BLOCK);
            diagnostics(rollback, ERROR_INVALID_BLOCK, Phase::Attach, NO_ERROR, "attach");
            assert(!slot.live && !slot.executed && !slot.mirror && !bad.live && !bad.executed);
            assert(badOriginal == nullptr && Target(4) == 19 && original == &Target && mirrored == original);
        }
        DetourSetIgnoreTooSmall(previousIgnore);
        assert(VirtualFree(code, 0, MEM_RELEASE));
    }
    Own::Slot internal;
    assert(Own::Install(internal, reinterpret_cast<PVOID*>(&original), entry, hook) == NO_ERROR);
    assert(internal.transaction == reinterpret_cast<PVOID>(original) && Target(4) == 119);
    assert(Own::Detach(internal) == NO_ERROR && !internal.live && Target(4) == 19);
    std::puts("PASS production Detours originals, coverage, detach/reinstall, nested transaction ownership, Validate/Attach diagnostics and rollback");
}
