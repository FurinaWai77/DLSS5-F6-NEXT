#pragma once

#include <d3d11.h>
#include <wrl/client.h>
#include <array>
#include <iterator>
#include <optional>
#include <utility>
#include <upscalers/FeatureEvaluation.h>

namespace BridgeOutputCopy
{
enum class Eligibility : unsigned { Eligible, NoFinalRegion, UnsupportedLayout, InvalidRegion, FullSize, Count };

inline const char* Name(Eligibility eligibility)
{
    constexpr const char* names[] {"eligible", "no_final_region", "unsupported_layout", "invalid_region", "full_size"};
    static_assert(std::size(names) == static_cast<unsigned>(Eligibility::Count));
    return names[static_cast<unsigned>(eligibility)];
}

struct Plan
{
    Eligibility eligibility = Eligibility::UnsupportedLayout;
    uint64_t fullBytes = 0;
    uint64_t regionBytes = 0;
};

inline unsigned ColorBytesPerTexel(DXGI_FORMAT format)
{
    switch (format)
    {
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8X8_UNORM:
    case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
    case DXGI_FORMAT_R10G10B10A2_UNORM:
    case DXGI_FORMAT_R11G11B10_FLOAT: return 4;
    case DXGI_FORMAT_R16G16B16A16_FLOAT: return 8;
    case DXGI_FORMAT_R32G32B32A32_FLOAT: return 16;
    default: return 0;
    }
}

template<class Desc>
Plan Inspect(const Desc& source, const Desc& target, bool privateSource, const std::optional<BridgeOutputRegion>& region)
{
    const auto supported = [](const Desc& desc) {
        return desc.Width && desc.Height && desc.MipLevels == 1 && desc.ArraySize == 1 &&
            desc.SampleDesc.Count == 1 && desc.SampleDesc.Quality == 0 && !(desc.BindFlags & D3D11_BIND_DEPTH_STENCIL);
    };
    const auto bytesPerTexel = ColorBytesPerTexel(source.Format);
    if (!privateSource || !bytesPerTexel || !supported(source) || !supported(target) ||
        source.Format != target.Format || source.Width != target.Width || source.Height != target.Height ||
        target.Usage != D3D11_USAGE_DEFAULT)
        return {};

    const auto fullBytes = uint64_t(source.Width) * source.Height * bytesPerTexel;
    if (!region) return {Eligibility::NoFinalRegion, fullBytes};
    const auto [sourceX, sourceY, width, height, targetX, targetY] = *region;
    if (!width || !height || sourceX >= source.Width || sourceY >= source.Height ||
        targetX >= target.Width || targetY >= target.Height ||
        width > source.Width - sourceX || height > source.Height - sourceY ||
        width > target.Width - targetX || height > target.Height - targetY)
        return {Eligibility::InvalidRegion, fullBytes};
    const auto regionBytes = uint64_t(width) * height * bytesPerTexel;
    return {regionBytes == fullBytes ? Eligibility::FullSize : Eligibility::Eligible, fullBytes, regionBytes};
}

inline void Issue(ID3D11DeviceContext* context, ID3D11Resource* target, ID3D11Resource* source,
                  const BridgeOutputRegion* region) noexcept
{
    if (!region)
    {
        context->CopyResource(target, source);
        return;
    }
    const D3D11_BOX box {region->sourceX, region->sourceY, 0,
                         region->sourceX + region->width, region->sourceY + region->height, 1};
    context->CopySubresourceRegion(target, 0, region->targetX, region->targetY, 0, source, 0, &box);
}

struct Stamp
{
    uint64_t frame = 0, bytes = 0;
    Eligibility eligibility = Eligibility::UnsupportedLayout;
    bool subrect = false;
};

class GpuTimer
{
    enum class State { Free, Recording, Pending, Unavailable };
    struct Slot
    {
        Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
        Microsoft::WRL::ComPtr<ID3D11Query> disjoint, begin, end;
        State state = State::Free;
        Stamp stamp;
    };
    std::array<Slot, 6> _slots;

  public:
    template<class Report>
    void Collect(ID3D11DeviceContext* context, Report&& report)
    {
        constexpr UINT noFlush = D3D11_ASYNC_GETDATA_DONOTFLUSH;
        for (auto& slot : _slots)
        {
            if (slot.state != State::Pending || slot.context.Get() != context) continue;
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock {};
            const auto clockResult = context->GetData(slot.disjoint.Get(), &clock, sizeof(clock), noFlush);
            if (clockResult == S_FALSE) continue;
            if (clockResult != S_OK) { slot.state = State::Unavailable; report(slot.stamp, std::nullopt); continue; }
            if (clock.Disjoint || !clock.Frequency)
            {
                slot.state = State::Free;
                report(slot.stamp, std::nullopt);
                continue;
            }

            UINT64 first = 0, last = 0;
            const auto firstResult = context->GetData(slot.begin.Get(), &first, sizeof(first), noFlush);
            const auto lastResult = context->GetData(slot.end.Get(), &last, sizeof(last), noFlush);
            if (FAILED(firstResult) || FAILED(lastResult))
            { slot.state = State::Unavailable; report(slot.stamp, std::nullopt); continue; }
            if (firstResult != S_OK || lastResult != S_OK) continue;
            slot.state = State::Free;
            const auto milliseconds = last >= first ? std::optional<double>(double(last - first) * 1000.0 / clock.Frequency)
                : std::nullopt;
            report(slot.stamp, milliseconds);
        }
    }

    int Begin(ID3D11DeviceContext* context, Stamp stamp)
    {
        for (unsigned index = 0; index < _slots.size(); ++index)
        {
            auto& slot = _slots[index];
            if (slot.state != State::Free) continue;
            if (slot.context.Get() != context)
            {
                Microsoft::WRL::ComPtr<ID3D11Device> device;
                context->GetDevice(&device);
                Slot next;
                const D3D11_QUERY_DESC disjoint {D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
                const D3D11_QUERY_DESC timestamp {D3D11_QUERY_TIMESTAMP, 0};
                if (!device || FAILED(device->CreateQuery(&disjoint, &next.disjoint)) ||
                    FAILED(device->CreateQuery(&timestamp, &next.begin)) || FAILED(device->CreateQuery(&timestamp, &next.end)))
                    return -1;
                next.context = context;
                slot = std::move(next);
            }
            slot.state = State::Recording;
            slot.stamp = stamp;
            context->Begin(slot.disjoint.Get());
            context->End(slot.begin.Get());
            return static_cast<int>(index);
        }
        return -1;
    }

    void End(int index)
    {
        if (index < 0) return;
        auto& slot = _slots[index];
        slot.context->End(slot.end.Get());
        slot.context->End(slot.disjoint.Get());
        slot.state = State::Pending;
    }
};
}
