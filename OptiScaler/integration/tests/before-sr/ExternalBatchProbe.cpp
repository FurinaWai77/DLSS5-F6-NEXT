#include <windows.h>
#include <dxgi1_4.h>
#include <integration/HoYoShadeExternalBatch.h>
#include <cstdio>
#include <stdexcept>
#include <string_view>

using Microsoft::WRL::ComPtr;
using namespace HoYoShade::ExternalBatch;

namespace {
void Check(bool ok, const char *message)
{
    if (!ok) throw std::runtime_error(message);
}

void Hr(HRESULT result, const char *message)
{
    if (FAILED(result)) std::fprintf(stderr, "%s: HRESULT %08lx\n", message, result);
    Check(SUCCEEDED(result), message);
}

bool Reached(ID3D12Fence *fence, UINT64 value, DWORD timeout = 5000)
{
    const auto start = GetTickCount64();
    do {
        const auto completed = fence->GetCompletedValue();
        if (completed == UINT64_MAX) return false;
        if (completed >= value) return true;
        if (GetTickCount64() - start >= timeout) return false;
        Sleep(1);
    } while (true);
}

struct Commands
{
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
};

struct Warp
{
    ComPtr<ID3D12Device> device;

    Warp()
    {
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter> adapter;
        Hr(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "create factory");
        Hr(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)), "select WARP");
        Hr(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)), "create WARP device");
    }

    Commands List() const
    {
        Commands commands;
        Hr(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&commands.allocator)), "create allocator");
        Hr(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, commands.allocator.Get(), nullptr,
                                     IID_PPV_ARGS(&commands.list)), "create list");
        Hr(commands.list->Close(), "close list");
        return commands;
    }

    ComPtr<ID3D12CommandQueue> Queue() const
    {
        ComPtr<ID3D12CommandQueue> queue;
        const D3D12_COMMAND_QUEUE_DESC desc{};
        Hr(device->CreateCommandQueue(&desc, IID_PPV_ARGS(&queue)), "create direct queue");
        return queue;
    }

    ComPtr<ID3D12Fence> Fence() const
    {
        ComPtr<ID3D12Fence> fence;
        Hr(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "create fence");
        return fence;
    }
};

void Admission(const Warp &warp)
{
    const int domain = 0;
    const auto queue = warp.Queue();
    const auto marker = warp.Fence();
    const auto first = warp.List();
    const auto second = warp.List();
    const auto older = std::make_shared<Recording>(first.list.Get(), &domain);
    const auto newer = std::make_shared<Recording>(second.list.Get(), &domain);
    Monitor monitor;
    older->Prepared(marker.Get(), 0);
    Check(monitor.Arm(older), "admit first recording");
    Check(!monitor.Arm(newer), "unsubmitted recording still excludes a same-domain successor");

    ID3D12CommandList *batch[]{first.list.Get()};
    auto submission = monitor.Begin(queue.Get(), 1, batch);
    Check(submission.Count() == 1 && submission.Contains(older), "reserve the first recording");
    queue->ExecuteCommandLists(1, batch);
    submission.Submitted(queue.Get());
    Hr(queue->Signal(marker.Get(), 1), "mark first retirement");
    Check(Reached(marker.Get(), 1), "first queue reaches its marker");
    Check(submission.GpuIdle() && !submission.Complete(), "GPU idle does not seal a replayable recording");
    Check(!monitor.Arm(newer), "GPU-idle replayable recording must still exclude a same-domain successor");

    Hr(first.list->Reset(first.allocator.Get(), nullptr), "reset executed list");
    monitor.Reset(first.list.Get());
    Hr(first.list->Close(), "close reset list");
    Check(submission.Complete(), "executed and reset recording is retired");
    Check(monitor.Arm(newer), "same-domain successor admitted after replay closes and GPU retires");
    monitor.Reset(second.list.Get());
}

void Replay(const Warp &warp)
{
    const int domain = 0;
    const auto primary = warp.Queue();
    const auto replay = warp.Queue();
    const auto firstExecuted = warp.Fence();
    const auto applicationEdge = warp.Fence();
    const auto retireGate = warp.Fence();
    const auto primaryDone = warp.Fence();
    const auto replayDone = warp.Fence();
    const auto commands = warp.List();
    const auto unrelated = warp.List();
    const auto recording = std::make_shared<Recording>(commands.list.Get(), &domain);
    const auto successor = std::make_shared<Recording>(unrelated.list.Get(), &domain);
    Monitor monitor;
    recording->Prepared(firstExecuted.Get(), 0);
    Check(monitor.Arm(recording), "arm the recording to replay");
    ID3D12CommandList *first[]{commands.list.Get()};
    auto initial = monitor.Begin(primary.Get(), 1, first);
    Check(initial.Contains(recording), "reserve initial submission");
    primary->ExecuteCommandLists(1, first);
    Hr(primary->Signal(firstExecuted.Get(), 1), "prove first list execution");
    Check(Reached(firstExecuted.Get(), 1), "previous execution of the list has actually finished");

    Hr(primary->Wait(applicationEdge.Get(), 1), "primary waits for an application signal from replay queue");
    Hr(primary->Wait(retireGate.Get(), 1), "hold primary observer tail independently");
    initial.Submitted(primary.Get());
    Hr(primary->Signal(primaryDone.Get(), 1), "mark primary tail retirement");
    Check(!initial.GpuIdle(), "the first observer tail is still pending, despite completed execution");

    ID3D12CommandList *second[]{unrelated.list.Get(), commands.list.Get()};
    auto repeated = monitor.Begin(replay.Get(), 2, second);
    const bool matched = repeated.Count() == 1 && repeated.Contains(recording);
    replay->ExecuteCommandLists(2, second);
    repeated.Submitted(replay.Get());
    Hr(replay->Signal(replayDone.Get(), 1), "mark replay tail retirement");
    Hr(replay->Signal(applicationEdge.Get(), 1), "replay queue releases the application edge");

    const bool unchained = Reached(applicationEdge.Get(), 1, 2000);
    const bool primaryStillPending = !Reached(primaryDone.Get(), 1, 0);
    if (!unchained) Hr(applicationEdge->Signal(1), "break a regressed wait cycle for teardown");
    if (unchained) Hr(commands.list->Reset(commands.allocator.Get(), nullptr), "reset after both executions");
    monitor.Reset(commands.list.Get());
    if (unchained) Hr(commands.list->Close(), "close reset list");
    const bool needsPrimary = !repeated.Complete() && !monitor.Arm(successor);
    Hr(retireGate->Signal(1), "release the primary retirement gate");
    Check(Reached(primaryDone.Get(), 1) && Reached(replayDone.Get(), 1), "drain both actual queue tails");

    Check(matched, "multi-list replay tracks just the matching recording");
    Check(unchained, "replay must not inherit a cross-queue tail wait and form a cycle");
    Check(primaryStillPending && needsPrimary, "replay queue completion alone cannot retire the reset recording");
    Check(initial.Complete() && repeated.Complete(), "reset and actual completion of both tails retire the recording");
    Check(monitor.Arm(successor), "retirement unblocks the shared domain");
    monitor.Reset(unrelated.list.Get());
}

void IndependentDomains(const Warp &warp)
{
    const int primaryDomain = 0, secondaryDomain = 0;
    const auto primary = warp.Queue();
    const auto secondary = warp.Queue();
    const auto gate = warp.Fence();
    const auto batchGate = warp.Fence();
    const auto primaryDone = warp.Fence();
    const auto secondaryDone = warp.Fence();
    const auto first = warp.List();
    const auto second = warp.List();
    const auto nextFirst = warp.List();
    const auto nextSecond = warp.List();
    const auto unrelated = warp.List();
    const auto resetStorage = warp.List();
    const auto firstUse = std::make_shared<Recording>(first.list.Get(), &primaryDomain);
    const auto secondUse = std::make_shared<Recording>(second.list.Get(), &secondaryDomain);
    const auto firstSuccessor = std::make_shared<Recording>(nextFirst.list.Get(), &primaryDomain);
    const auto secondSuccessor = std::make_shared<Recording>(nextSecond.list.Get(), &secondaryDomain);
    Monitor monitor;
    firstUse->Prepared(primaryDone.Get(), 0);
    secondUse->Prepared(secondaryDone.Get(), 0);
    Check(monitor.Arm(firstUse) && monitor.Arm(secondUse), "unsubmitted recordings in different domains coexist");
    Check(!monitor.Arm(firstSuccessor) && !monitor.Arm(secondSuccessor), "each domain independently excludes its successor");

    Hr(primary->Wait(gate.Get(), 1), "pause the first domain's queue");
    ID3D12CommandList *firstBatch[]{first.list.Get()};
    auto firstSubmission = monitor.Begin(primary.Get(), 1, firstBatch);
    primary->ExecuteCommandLists(1, firstBatch);
    firstSubmission.Submitted(primary.Get());
    Hr(primary->Signal(primaryDone.Get(), 1), "mark first domain retirement");
    ID3D12CommandList *secondBatch[]{second.list.Get()};
    auto secondSubmission = monitor.Begin(secondary.Get(), 1, secondBatch);
    secondary->ExecuteCommandLists(1, secondBatch);
    secondSubmission.Submitted(secondary.Get());
    Hr(secondary->Signal(secondaryDone.Get(), 1), "mark second domain retirement");
    const bool independent = Reached(secondaryDone.Get(), 1, 2000) && !Reached(primaryDone.Get(), 1, 0);
    Hr(gate->Signal(1), "release the first domain");
    Check(Reached(primaryDone.Get(), 1) && Reached(secondaryDone.Get(), 1), "drain both independent submissions");
    Check(firstSubmission.Count() == 1 && firstSubmission.Contains(firstUse) &&
          secondSubmission.Count() == 1 && secondSubmission.Contains(secondUse), "submissions associate each recording with its own queue");
    Check(independent, "pending work in one domain cannot delay submission in another domain");

    Hr(primary->Wait(batchGate.Get(), 1), "pause the combined batch");
    ID3D12CommandList *combined[]{first.list.Get(), unrelated.list.Get(), second.list.Get()};
    auto batch = monitor.Begin(primary.Get(), 3, combined);
    primary->ExecuteCommandLists(3, combined);
    Hr(second.list->Reset(resetStorage.allocator.Get(), nullptr), "reset second list using idle allocator");
    monitor.Reset(second.list.Get());
    Hr(second.list->Close(), "close reset second list");
    bool sealed = true;
    const auto reserved = secondUse->State(&sealed);
    const bool keptReservation = reserved == Progress::Pending && !sealed;
    batch.Submitted(primary.Get());
    Hr(primary->Signal(primaryDone.Get(), 2), "mark retirement of combined batch");
    const bool keptUntilFence = secondUse->State() == Progress::Pending && !monitor.Arm(secondSuccessor);
    Hr(batchGate->Signal(1), "release combined batch");
    Check(Reached(primaryDone.Get(), 2), "drain combined batch");
    Check(batch.Count() == 2 && batch.Contains(firstUse) && batch.Contains(secondUse), "one execute tracks both domains and ignores unrelated lists");
    Check(keptReservation && keptUntilFence, "Reset before Submitted preserves the reservation until the batch's actual fence");
    Check(secondSubmission.Complete() && !firstSubmission.Complete() && batch.GpuIdle() && !batch.Complete(),
          "GPU-idle batch remains replayable only in the domain whose list was not reset");
    Check(monitor.Arm(secondSuccessor) && !monitor.Arm(firstSuccessor), "only the retired domain is available");
    Hr(first.list->Reset(first.allocator.Get(), nullptr), "reset first list after actual queue completion");
    monitor.Reset(first.list.Get());
    Hr(first.list->Close(), "close reset first list");
    Check(batch.Complete() && monitor.Arm(firstSuccessor), "both original recordings retire after their final Reset");
    monitor.Reset(nextFirst.list.Get());
    monitor.Reset(nextSecond.list.Get());
}

void Preparation(const Warp &warp)
{
    const int domain = 0;
    const auto producer = warp.Queue();
    const auto consumer = warp.Queue();
    const auto release = warp.Fence();
    const auto prepared = warp.Fence();
    const auto done = warp.Fence();
    const auto commands = warp.List();
    const auto recording = std::make_shared<Recording>(commands.list.Get(), &domain);
    Monitor monitor;
    recording->Prepared(prepared.Get(), 1);
    Check(monitor.Arm(recording), "arm a recording with incomplete preparation");
    Hr(producer->Wait(release.Get(), 1), "block preparation queue");
    Hr(producer->Signal(prepared.Get(), 1), "produce preparation fence");
    ID3D12CommandList *batch[]{commands.list.Get()};
    auto submission = monitor.Begin(consumer.Get(), 1, batch);
    consumer->ExecuteCommandLists(1, batch);
    submission.Submitted(consumer.Get());
    Hr(consumer->Signal(done.Get(), 1), "mark consumer completion");
    const bool respectsPreparation = !Reached(done.Get(), 1, 250);
    Hr(release->Signal(1), "release the real preparation producer");
    Check(Reached(done.Get(), 1), "submission completes after preparation");
    Check(submission.Contains(recording) && respectsPreparation, "submission must still wait for preparation");
    Hr(commands.list->Reset(commands.allocator.Get(), nullptr), "reset after consumer execution");
    monitor.Reset(commands.list.Get());
    Hr(commands.list->Close(), "close preparation list");
    Check(submission.Complete(), "prepared recording retires normally");

    const auto abandoned = std::make_shared<Recording>(commands.list.Get(), &domain);
    const auto otherCommands = warp.List();
    const auto successor = std::make_shared<Recording>(otherCommands.list.Get(), &domain);
    const auto abandonGate = warp.Fence();
    abandoned->Prepared(prepared.Get(), 2);
    Check(monitor.Arm(abandoned), "arm a recording that will be reset without execution");
    Hr(producer->Wait(abandonGate.Get(), 1), "pause private preparation for an abandoned list");
    Hr(producer->Signal(prepared.Get(), 2), "mark retirement of abandoned preparation");
    Hr(commands.list->Reset(commands.allocator.Get(), nullptr), "discard before any execution");
    monitor.Reset(commands.list.Get());
    Hr(commands.list->Close(), "close discarded list");
    const bool protectedPreparation = abandoned->State() == Progress::Pending && !monitor.Arm(successor);
    Hr(abandonGate->Signal(1), "allow abandoned preparation to retire");
    Check(Reached(prepared.Get(), 2), "drain private queue even without a host submission");
    Check(protectedPreparation, "Reset alone must not retire still-pending private preparation");
    Check(abandoned->Complete() && !abandoned->Executed() && monitor.Arm(successor),
          "abandoned recording frees the domain after actual preparation completion");
    monitor.Reset(otherCommands.list.Get());
}
}

int main(int argc, char **argv)
{
    try {
        Check(argc == 2, "expected admission, replay, independent-domains or preparation");
        const std::string_view scenario = argv[1];
        const Warp warp;
        if (scenario == "admission") Admission(warp);
        else if (scenario == "replay") Replay(warp);
        else if (scenario == "independent-domains") IndependentDomains(warp);
        else if (scenario == "preparation") Preparation(warp);
        else throw std::runtime_error("unknown scenario");
        Hr(warp.device->GetDeviceRemovedReason(), "WARP device still valid");
        std::printf("PASS BeforeSR external batch %s (D3D12 WARP)\n", argv[1]);
        return 0;
    } catch (const std::exception &error) {
        std::fprintf(stderr, "FAIL BeforeSR external batch: %s\n", error.what());
        return 1;
    }
}
