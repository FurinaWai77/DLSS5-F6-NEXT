#include "../../shaders/dlssnr/DlssNr_FinishedReady.h"
#include "../../shaders/dlssnr/DlssNr_ZzzFinishedResidual.h"
#include <cstdio>

int main()
{
    using namespace DlssNr;
    using ZzzFinishedResidual::Source;
    using ZzzFinishedResidual::WantsFilter;
    const Source older { 7, 9, 21, 31, 3, 1'000'000 };
    Source next { 7, 9, 22, 31, 3, 1'004'000 };
    if (!next.AdjacentTo(older)) return 1;
    next.microseconds = 1'008'000;
    if (!next.AdjacentTo(older)) return 2;
    if (Source { 7, 9, 23, 31, 3, 1'008'000 }.AdjacentTo(older) ||
        Source { 7, 8, 22, 31, 3, 1'008'000 }.AdjacentTo(older) ||
        Source { 8, 9, 22, 31, 3, 1'008'000 }.AdjacentTo(older) ||
        Source { 7, 9, 22, 32, 3, 1'008'000 }.AdjacentTo(older) ||
        Source { 7, 9, 22, 31, 4, 1'008'000 }.AdjacentTo(older) ||
        Source { 7, 9, 22, 31, 3, 1'000'000 }.AdjacentTo(older)) return 3;
    if (!WantsFilter(true, true, false, 1.f, 250) || WantsFilter(false, true, false, 1.f, 250) ||
        WantsFilter(true, true, false, 0.f, 250) || WantsFilter(true, false, false, 1.f, 250) ||
        WantsFilter(true, true, true, 1.f, 250) || WantsFilter(true, true, false, 1.f, 0)) return 4;
    if (!FreshSuccessfulSource(4, 4, 3, true) || FreshSuccessfulSource(4, 4, 4, true) ||
        FreshSuccessfulSource(5, 4, 3, true) || FreshSuccessfulSource(4, 4, 3, false)) return 5;
    if (!ZzzUsesOwnedSourcePresent(false, true, true) || ZzzUsesOwnedSourcePresent(true, true, true) ||
        ZzzUsesOwnedSourcePresent(false, true, false)) return 6;
    using ZzzFinishedResidual::AdmitsSource;
    using ZzzFinishedResidual::Route;
    if (!AdmitsSource(Route::NativeDx12, Route::NativeDx12, true, true) ||
        !AdmitsSource(Route::Dx11Bridge, Route::Dx11Bridge, true, true) ||
        AdmitsSource(Route::Dx11Bridge, Route::NativeDx12, true, true) ||
        AdmitsSource(Route::NativeDx12, Route::Dx11Bridge, true, true) ||
        AdmitsSource(Route::None, Route::None, true, true) ||
        AdmitsSource(Route::Dx11Bridge, Route::Dx11Bridge, false, true) ||
        AdmitsSource(Route::NativeDx12, Route::NativeDx12, true, false)) return 7;
    using ZzzFinishedResidual::HasFinalWrite;
    if (!HasFinalWrite(true, false, false) || !HasFinalWrite(true, true, true) ||
        HasFinalWrite(true, true, false) || HasFinalWrite(false, true, true)) return 8;
    if (FreshSuccessfulSource(11, 10, 9, true) || FreshSuccessfulSource(11, 11, 10, false) ||
        !FreshSuccessfulSource(12, 12, 10, true) || FreshSuccessfulSource(12, 12, 12, true)) return 9;
    using ZzzFinishedResidual::FullCurrentAnswer;
    if (!FullCurrentAnswer(true, true, false, true, 1, false, false) ||
        !FullCurrentAnswer(true, true, false, true, 2, true, true) ||
        FullCurrentAnswer(false, true, false, true, 1, false, false) ||
        FullCurrentAnswer(true, false, false, true, 1, false, false) ||
        FullCurrentAnswer(true, true, true, true, 1, false, false) ||
        FullCurrentAnswer(true, true, false, false, 1, false, false) ||
        FullCurrentAnswer(true, true, false, true, 0, false, false) ||
        FullCurrentAnswer(true, true, false, true, 1, true, false)) return 10;
    using ZzzFinishedResidual::ConflictingBridgeSource;
    if (ConflictingBridgeSource(nullptr, nullptr) || ConflictingBridgeSource(&older, nullptr) ||
        ConflictingBridgeSource(nullptr, &next) || ConflictingBridgeSource(&older, &older) ||
        !ConflictingBridgeSource(&older, &next)) return 11;
    using ZzzFinishedResidual::HistoryConfiguration;
    auto previous = older;
    previous.configuration = HistoryConfiguration(12, 1, .03f, 1.f, .8f, .2f, .25f);
    next.configuration = previous.configuration;
    if (!next.AdjacentTo(previous)) return 12;
    for (const auto changed : {HistoryConfiguration(13, 1, .03f, 1.f, .8f, .2f, .25f),
            HistoryConfiguration(12, 2, .03f, 1.f, .8f, .2f, .25f), HistoryConfiguration(12, 1, .04f, 1.f, .8f, .2f, .25f),
            HistoryConfiguration(12, 1, .03f, .9f, .8f, .2f, .25f), HistoryConfiguration(12, 1, .03f, 1.f, .7f, .2f, .25f),
            HistoryConfiguration(12, 1, .03f, 1.f, .8f, .3f, .25f), HistoryConfiguration(12, 1, .03f, 1.f, .8f, .2f, .3f)}) {
        next.configuration = changed;
        if (next.AdjacentTo(previous)) return 13;
    }
    next.configuration = previous.configuration;
    next.microseconds = previous.microseconds + 33'333;
    if (next.SecondsSinceAdjacent(previous) != .033333f) return 14;
    next.microseconds = previous.microseconds + 100'000;
    if (next.SecondsSinceAdjacent(previous) < .1f) return 15;
    next.microseconds = previous.microseconds;
    if (next.SecondsSinceAdjacent(previous) != 0.0f) return 16;
    ++next.ordinal;
    next.microseconds = previous.microseconds + 33'333;
    if (next.SecondsSinceAdjacent(previous) != 0.0f) return 17;
    std::puts("PASS finished residual policy: full current model required, exact native/bridge source, direct queue, endpoint time, continuity, owner/Look/filter/epoch reset, switch neutral, FG ownership");
}
