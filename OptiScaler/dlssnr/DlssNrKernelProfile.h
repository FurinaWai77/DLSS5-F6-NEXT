#pragma once

// Kernel-variant census and per-group GPU timing of NVIDIA's DLSS-NR model, taken from the NvAPI launches.
//
// The DLL launches every kernel of one evaluation through NvAPI_D3D12_LaunchCuKernelChain on the game's command list, and the wrapper
// in DlssNrNative.cpp sees each call. A timestamp is recorded before the first launch of an evaluation and after every launch call,
// the pairs are resolved into a readback buffer, and the deltas are attributed to the kernel group of the call that ended them.
// Readback is gated by the owning recording's closure and actual submission fence.
//
// What it answers, on any GPU: which kernel set runs (fp8-named or the plain fp16 ones, and how many of each), and where the GPU time
// of one evaluation goes. Approximate on purpose: kernels of a chain wait on counters and can overlap, so a timestamp between two calls
// marks when the earlier work reached it, not an isolated kernel time. Read the percentages as a ranking, not as exact milliseconds.
//
// Off unless asked for (ini [DlssNr] KernelProfile). It samples 3 consecutive evaluations out of every 240, a few dozen timestamps
// per launch and one small readback each, and changes nothing that is launched.

#include <d3d12.h>
#include <wrl/client.h>
#include <shaders/dlssnr/DlssNr_RecordingLifetime.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <span>
#include <string>
#include <vector>

namespace DlssNrKernelProfile
{
constexpr const char* kGroups[] = { "pre_block", "post_block", "swin_1h_32", "swin_2h_64", "swin_4h_128", "swin_8h_256",
                                    "split_swin_16h", "vit_1d", "cg2r_post_process", "cg2r_copy", "dec_input_upsample",
                                    "cb_clear", "other" };
constexpr unsigned kGroupCount = (unsigned) (sizeof(kGroups) / sizeof(kGroups[0]));

struct Info
{
    unsigned char group = kGroupCount - 1;
    bool fp8 = false; // the name carries the _fp8 suffix (the RTX 50 fp8 kernels); the plain ones are the fp16 kernels
    std::string name;
};

inline Info Classify(const char* name)
{
    Info info;
    info.name = name != nullptr ? name : "";
    info.fp8 = strstr(info.name.c_str(), "_fp8") != nullptr;

    struct Rule { const char* part; unsigned char group; };
    // pre/post block names also contain swin_1h_32, and split_swin names contain swin, so the order matters
    static const Rule rules[] = { { "pre_block", 0 },   { "post_block", 1 },         { "split_swin", 6 },
                                  { "cc_vit_1d", 7 },   { "cg2r_post_process", 8 }, { "cg2r_copy", 9 },
                                  { "dec_input_upsample", 10 }, { "cc_cb_clear", 11 }, { "swin_1h_32", 2 },
                                  { "swin_2h_64", 3 },  { "swin_4h_128", 4 },      { "swin_8h_256", 5 } };

    for (const Rule& r : rules)
    {
        if (strstr(info.name.c_str(), r.part) != nullptr)
        {
            info.group = r.group;
            break;
        }
    }

    return info;
}

class Profiler
{
  public:
#if defined(DLSSNR_LIFETIME_TEST_SEAM)
    using FrequencyQuery = HRESULT (*)(ID3D12CommandQueue*, UINT64*);
    explicit Profiler(FrequencyQuery query = nullptr) : frequencyQuery_(query) {}
#endif
    bool Recording(const ID3D12GraphicsCommandList* cmd) const
    {
        if (recording_ < 0 || !cmd) return false;
        const auto& sample = slots_[recording_];
        return cmd == sample.cmd || cmd == sample.identity;
    }

    // DX12 caller holds the NR mutex and has matched `cmd` to this generation's real list.
    void Begin(ID3D12GraphicsCommandList* cmd, bool want, const DlssNrGpuLifetime::Use& lifetime)
    {
        ++evaluation_;
        Collect();
        recording_ = -1;

        if (!want || !cmd || (evaluation_ % 240) >= 3 || !lifetime || !lifetime->listOwner ||
            lifetime->closed || lifetime->submitted || lifetime->quarantined ||
            lifetime->owners.size() + 2 > DlssNrGpuLifetime::Token::OwnerCapacity)
            return;

        const auto type = lifetime->listOwner->GetType();
        if (type != D3D12_COMMAND_LIST_TYPE_DIRECT && type != D3D12_COMMAND_LIST_TYPE_COMPUTE)
            return;

        for (unsigned index = 0; index < kSlots; ++index)
        {
            auto& sample = slots_[index];
            if (sample.lifetime) continue;
            if (!Init(sample, lifetime->listOwner.Get()) ||
                !DlssNrGpuLifetime::Retain(lifetime, {sample.heap.Get(), sample.readback.Get()}))
                return;

            sample.lifetime = lifetime;
            sample.cmd = cmd;
            sample.identity = lifetime->listOwner.Get();
            sample.evaluation = evaluation_;
            sample.queries = 1;
            sample.fp8Kernels = sample.plainKernels = 0;
            sample.resolved = sample.truncated = sample.executeAnnounced = false;
            sample.recs.clear();
            sample.fp8Example.clear();
            sample.plainExample.clear();
            cmd->EndQuery(sample.heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
            recording_ = static_cast<int>(index);
            return;
        }
    }

    // A launch call was recorded on `cmd`: `infos` are its kernels.
    void Launched(ID3D12GraphicsCommandList* cmd, const std::vector<Info>& infos)
    {
        if (!Recording(cmd) || infos.empty())
            return;

        auto& sample = slots_[recording_];

        if (sample.queries >= kCap)
        {
            sample.truncated = true;
            return;
        }

        Rec rec;
        rec.timeGroup = infos.front().group;

        for (const Info& info : infos)
        {
            ++rec.kernels[info.group];
            sample.fp8Kernels += info.fp8;
            sample.plainKernels += !info.fp8;

            if (info.fp8 && sample.fp8Example.empty())
                sample.fp8Example = info.name;
            else if (!info.fp8 && sample.plainExample.empty())
                sample.plainExample = info.name;
        }

        sample.recs.push_back(std::move(rec));
        cmd->EndQuery(sample.heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, sample.queries++);
    }

    // End of the evaluation on `cmd`: resolve what was recorded.
    void End(ID3D12GraphicsCommandList* cmd)
    {
        if (!Recording(cmd))
            return;

        auto& sample = slots_[recording_];
        if (sample.queries > 1)
        {
            cmd->ResolveQueryData(sample.heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, sample.queries, sample.readback.Get(), 0);
            sample.resolved = true;
        }
        recording_ = -1;
    }

    std::vector<std::string> TakeReports()
    {
        std::vector<std::string> out;
        out.swap(reports_);
        return out;
    }

    void ExecutingOwned(ID3D12CommandList* identity)
    {
        for (auto& sample : slots_)
            if (sample.lifetime && !sample.lifetime->closed && sample.identity == identity)
                sample.executeAnnounced = true;
    }

  private:
    static constexpr unsigned kSlots = 6;
    static constexpr unsigned kCap = 1024;

    struct Rec
    {
        unsigned char timeGroup = 0;
        unsigned kernels[kGroupCount] = {};
    };

    struct Slot
    {
        Microsoft::WRL::ComPtr<ID3D12Device> device;
        Microsoft::WRL::ComPtr<ID3D12QueryHeap> heap;
        Microsoft::WRL::ComPtr<ID3D12Resource> readback;
        DlssNrGpuLifetime::Use lifetime;
        ID3D12GraphicsCommandList* cmd = nullptr;
        ID3D12CommandList* identity = nullptr;
        std::vector<Rec> recs;
        unsigned queries = 0;
        unsigned fp8Kernels = 0;
        unsigned plainKernels = 0;
        bool resolved = false;
        bool truncated = false;
        bool executeAnnounced = false;
        unsigned long long evaluation = 0;
        std::string fp8Example;
        std::string plainExample;
    };

    static bool Init(Slot& sample, ID3D12CommandList* cmd)
    {
        Microsoft::WRL::ComPtr<ID3D12Device> device;
        if (FAILED(cmd->GetDevice(IID_PPV_ARGS(&device))) || !device) return false;
        if (sample.device.Get() == device.Get()) return true;

        D3D12_HEAP_PROPERTIES heap {};
        heap.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC buffer {};
        buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buffer.Width = (UINT64) kCap * sizeof(UINT64);
        buffer.Height = 1;
        buffer.DepthOrArraySize = 1;
        buffer.MipLevels = 1;
        buffer.SampleDesc.Count = 1;
        buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        D3D12_QUERY_HEAP_DESC queryDesc { D3D12_QUERY_HEAP_TYPE_TIMESTAMP, kCap, 0 };

        Microsoft::WRL::ComPtr<ID3D12QueryHeap> queries;
        Microsoft::WRL::ComPtr<ID3D12Resource> readback;
        if (FAILED(device->CreateQueryHeap(&queryDesc, IID_PPV_ARGS(&queries))) ||
            FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_COPY_DEST,
                                                    nullptr, IID_PPV_ARGS(&readback))))
            return false;

        sample.device = std::move(device);
        sample.heap = std::move(queries);
        sample.readback = std::move(readback);
        return true;
    }

    void Collect()
    {
        for (auto& sample : slots_)
        {
            const auto& lifetime = sample.lifetime;
            if (!lifetime || !lifetime->closed || lifetime->quarantined) continue;
            if (lifetime->discarded)
            {
                if (!sample.executeAnnounced) sample.lifetime.reset();
                continue;
            }
            if (!sample.executeAnnounced) continue;

            const DlssNrGpuLifetime::Token::Submission* receipt = nullptr;
            bool ambiguous = false;
            for (const auto& execution : lifetime->executions)
            {
                if (!execution.queue) continue;
                if (!execution.fence || !execution.target || execution.target == UINT64_MAX)
                {
                    receipt = nullptr;
                    break;
                }
                ambiguous |= receipt != nullptr;
                receipt = &execution;
            }
            if (!receipt || !lifetime->Complete()) continue;
            if (!ambiguous && sample.resolved) Read(sample, *receipt);
            sample.lifetime.reset();
        }
    }

    void Read(const Slot& sample, const DlssNrGpuLifetime::Token::Submission& receipt)
    {
        UINT64 frequency = 0;
#if defined(DLSSNR_LIFETIME_TEST_SEAM)
        const auto result = frequencyQuery_ ? frequencyQuery_(receipt.queue.Get(), &frequency) :
            receipt.queue->GetTimestampFrequency(&frequency);
#else
        const auto result = receipt.queue->GetTimestampFrequency(&frequency);
#endif
        if (FAILED(result) || !frequency) return;
        void* data = nullptr;
        const D3D12_RANGE range { 0, sample.queries * sizeof(UINT64) };
        if (FAILED(sample.readback->Map(0, &range, &data))) return;

        std::array<UINT64, kCap> ticks;
        if (data) std::copy_n(static_cast<const UINT64*>(data), sample.queries, ticks.begin());
        const D3D12_RANGE none { 0, 0 };
        sample.readback->Unmap(0, &none);
        if (data) Report(sample, {ticks.data(), sample.queries}, frequency, receipt);
    }

    void Report(const Slot& s, std::span<const UINT64> ticks, UINT64 frequency,
                const DlssNrGpuLifetime::Token::Submission& receipt)
    {
        if (ticks.size() < 2 || s.recs.size() + 1 != ticks.size() || !std::is_sorted(ticks.begin(), ticks.end()))
            return;

        double groupMs[kGroupCount] = {};
        unsigned groupKernels[kGroupCount] = {};

        for (size_t i = 0; i < s.recs.size(); ++i)
        {
            const double ms = (double) (ticks[i + 1] - ticks[i]) * 1000.0 / (double) frequency;
            groupMs[s.recs[i].timeGroup] += ms;

            for (unsigned g = 0; g < kGroupCount; ++g)
                groupKernels[g] += s.recs[i].kernels[g];
        }

        const double totalMs = (double) (ticks.back() - ticks.front()) * 1000.0 / (double) frequency;
        std::vector<unsigned> order(kGroupCount);

        for (unsigned g = 0; g < kGroupCount; ++g)
            order[g] = g;

        std::sort(order.begin(), order.end(), [&](unsigned a, unsigned b) { return groupMs[a] > groupMs[b]; });

        char head[512];
        snprintf(head, sizeof head,
                 "DLSS-NR kernel profile #%llu (evaluation %llu): %.2f ms GPU over %zu launch calls, %u kernels: %u fp8-named, "
                 "%u plain (fp16)%s. e.g. fp8: %s | plain: %s | ",
                 (unsigned long long) ++reportId_, s.evaluation, totalMs, s.recs.size(), s.fp8Kernels + s.plainKernels, s.fp8Kernels,
                 s.plainKernels, s.truncated ? ", TRUNCATED" : "", s.fp8Example.empty() ? "none" : s.fp8Example.c_str(),
                 s.plainExample.empty() ? "none" : s.plainExample.c_str());

        std::string line = head;

        for (unsigned g : order)
        {
            if (groupKernels[g] == 0)
                continue;

            char part[96];
            snprintf(part, sizeof part, "%s %.2f ms (%.0f%%, x%u)  ", kGroups[g], groupMs[g],
                     totalMs > 0.0 ? 100.0 * groupMs[g] / totalMs : 0.0, groupKernels[g]);
            line += part;
        }

        snprintf(head, sizeof head, "(approximate: chained kernels overlap) generation=%llu queue=%p queue_hz=%llu fence_target=%llu",
                 static_cast<unsigned long long>(s.lifetime->generation), static_cast<void*>(receipt.queue.Get()), frequency,
                 receipt.target);
        line += head;
        reports_.push_back(std::move(line));
    }

    Slot slots_[kSlots];
    int recording_ = -1;
    unsigned long long evaluation_ = 0;
    unsigned long long reportId_ = 0;
    std::vector<std::string> reports_;
#if defined(DLSSNR_LIFETIME_TEST_SEAM)
    FrequencyQuery frequencyQuery_;
#endif
};
} // namespace DlssNrKernelProfile
