#define NOMINMAX
#include <with_dx12/BridgeOutputCopy.h>
#include <d3d11sdklayers.h>
#include <array>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>

using Microsoft::WRL::ComPtr;
using namespace BridgeOutputCopy;

namespace
{
constexpr unsigned Width = 9, Height = 7;
using Pixels = std::array<uint32_t, Width * Height>;
unsigned checks = 0;

void Check(bool condition, const char* label)
{
    ++checks;
    if (!condition) throw std::runtime_error(label);
}

D3D11_TEXTURE2D_DESC Description()
{
    D3D11_TEXTURE2D_DESC desc {};
    desc.Width = Width;
    desc.Height = Height;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    return desc;
}

ComPtr<ID3D11Texture2D> Texture(ID3D11Device* device, const Pixels& pixels)
{
    const auto desc = Description();
    const D3D11_SUBRESOURCE_DATA initial {pixels.data(), Width * sizeof(uint32_t), 0};
    ComPtr<ID3D11Texture2D> texture;
    Check(SUCCEEDED(device->CreateTexture2D(&desc, &initial, &texture)), "create WARP texture");
    return texture;
}

Pixels Read(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11Resource* output)
{
    auto desc = Description();
    desc.Usage = D3D11_USAGE_STAGING;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    Check(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging)), "create readback texture");
    context->CopyResource(staging.Get(), output);
    D3D11_MAPPED_SUBRESOURCE mapping {};
    Check(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapping)), "read real WARP GPU output");
    Pixels pixels {};
    for (unsigned row = 0; row < Height; ++row)
        std::memcpy(pixels.data() + row * Width, static_cast<const std::byte*>(mapping.pData) + row * mapping.RowPitch,
            Width * sizeof(uint32_t));
    context->Unmap(staging.Get(), 0);
    return pixels;
}

void PolicyCases()
{
    const auto source = Description();
    const BridgeOutputRegion proper {2,1,3,2,1,3};
    const auto eligible = Inspect(source, source, true, proper);
    Check(eligible.eligibility == Eligibility::Eligible && eligible.fullBytes == Width * Height * 4 &&
          eligible.regionBytes == 3 * 2 * 4, "actual RGBA8 command byte counts");
    auto hdr = source;
    hdr.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    Check(Inspect(hdr, hdr, true, proper).regionBytes == 3 * 2 * 8, "float16 command counts use actual format");
    Check(Inspect(source, source, true, std::nullopt).eligibility == Eligibility::NoFinalRegion, "unknown final writer falls back");
    Check(Inspect(source, source, true, BridgeOutputRegion {0,0,Width,Height,0,0}).eligibility == Eligibility::FullSize,
          "full-area contract uses original copy");
    for (const auto& rect : {BridgeOutputRegion {2,1,0,2,1,3}, BridgeOutputRegion {2,1,3,2,Width - 1,3},
                             BridgeOutputRegion {Width,1,3,2,1,3}, BridgeOutputRegion {2,1,UINT32_MAX,2,1,3}})
        Check(Inspect(source, source, true, rect).eligibility == Eligibility::InvalidRegion, "empty/out-of-bounds/overflow rejected");
    Check(Inspect(source, source, false, proper).eligibility == Eligibility::UnsupportedLayout, "no subrect copy on shared alias");
    auto unsupported = source;
    unsupported.SampleDesc.Count = 2;
    Check(Inspect(unsupported, unsupported, true, proper).fullBytes == 0, "unsupported MSAA has no byte claim");
    unsupported = source;
    unsupported.MipLevels = 2;
    Check(Inspect(unsupported, unsupported, true, proper).eligibility == Eligibility::UnsupportedLayout, "multi-mip stays on full copy");
    unsupported = source;
    unsupported.ArraySize = 2;
    Check(Inspect(unsupported, unsupported, true, proper).eligibility == Eligibility::UnsupportedLayout, "arrays stay on full copy");
    Check(Inspect(source, hdr, true, proper).eligibility == Eligibility::UnsupportedLayout, "mismatched format stays on full copy");
}

void WarpCases()
{
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    auto result = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_DEBUG, nullptr, 0,
        D3D11_SDK_VERSION, &device, nullptr, &context);
    if (result == DXGI_ERROR_SDK_COMPONENT_MISSING)
        result = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
            D3D11_SDK_VERSION, &device, nullptr, &context);
    Check(SUCCEEDED(result), "create D3D11 WARP");

    Pixels pattern {}, sentinel {};
    for (unsigned index = 0; index < pattern.size(); ++index)
    {
        pattern[index] = 0xff123400u + index;
        sentinel[index] = 0xff567800u + index;
    }
    const auto source = Texture(device.Get(), pattern);
    const auto fullTarget = Texture(device.Get(), sentinel);
    Issue(context.Get(), fullTarget.Get(), source.Get(), nullptr);
    const auto fullPixels = Read(device.Get(), context.Get(), fullTarget.Get());
    Check(fullPixels == pattern, "A is an exact whole output copy");

    const auto desc = Description();
    GpuTimer timer;
    std::array<BridgeOutputRegion, 2> regions {{{2,1,3,2,2,1}, {2,1,3,2,1,3}}};
    unsigned issued = 0;
    for (const auto& rect : regions)
    {
        const auto target = Texture(device.Get(), sentinel);
        const auto plan = Inspect(desc, desc, true, rect);
        const auto slot = timer.Begin(context.Get(), {++issued, plan.regionBytes, plan.eligibility, true});
        Check(slot >= 0 && plan.eligibility == Eligibility::Eligible, "B records its real GPU timing pair");
        Issue(context.Get(), target.Get(), source.Get(), &rect);
        timer.End(slot);
        const auto actual = Read(device.Get(), context.Get(), target.Get());
        for (unsigned row = 0; row < Height; ++row)
        {
            for (unsigned col = 0; col < Width; ++col)
            {
                const bool inside = col >= rect.targetX && col < rect.targetX + rect.width &&
                                    row >= rect.targetY && row < rect.targetY + rect.height;
                const auto expected = inside ? fullPixels[(row - rect.targetY + rect.sourceY) * Width + col - rect.targetX + rect.sourceX]
                    : sentinel[row * Width + col];
                Check(actual[row * Width + col] == expected, "B copies A's source pixels and preserves target exterior");
            }
        }
    }
    ComPtr<ID3D11DeviceContext> other;
    Check(SUCCEEDED(device->CreateDeferredContext(0, &other)), "prepare unrelated context identity");
    timer.Collect(other.Get(), [](const Stamp&, std::optional<double>) { Check(false, "another context cannot yield timings"); });
    unsigned measured = 0;
    timer.Collect(context.Get(), [&](const Stamp& stamp, std::optional<double> milliseconds) {
        ++measured;
        Check(stamp.subrect && stamp.frame && stamp.frame <= issued && stamp.bytes == 24 && milliseconds && *milliseconds >= 0,
              "actual WARP samples match the timed copy route and bytes");
    });
    Check(measured == issued, "both submissions yield completed GPU timestamps after test readback");

    for (unsigned index = 0; index < 6; ++index)
    {
        const int slot = timer.Begin(context.Get(), {});
        Check(slot >= 0, "reserve a free timing slot");
        Issue(context.Get(), fullTarget.Get(), source.Get(), nullptr);
        timer.End(slot);
    }
    Check(timer.Begin(context.Get(), {}) < 0, "timing saturation cannot overwrite pending queries");
    Read(device.Get(), context.Get(), fullTarget.Get());
    measured = 0;
    timer.Collect(context.Get(), [&](const Stamp&, std::optional<double>) { ++measured; });
    Check(measured == 6, "retire all timing query triplets once");
    ComPtr<ID3D11InfoQueue> messages;
    if (SUCCEEDED(device.As(&messages)))
    {
        for (UINT64 index = 0; index < messages->GetNumStoredMessagesAllowedByRetrievalFilter(); ++index)
        {
            size_t size = 0;
            messages->GetMessage(index, nullptr, &size);
            auto storage = std::make_unique<std::byte[]>(size);
            auto* message = reinterpret_cast<D3D11_MESSAGE*>(storage.get());
            if (SUCCEEDED(messages->GetMessage(index, message, &size)))
                Check(message->Severity > D3D11_MESSAGE_SEVERITY_ERROR, message->pDescription);
        }
    }
}
}

int main()
{
    try
    {
        PolicyCases();
        WarpCases();
        std::printf("PASS DX11 output copy region, pixels and GPU queries: %u checks\n", checks);
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "FAIL DX11 output copy WARP: %s (%u checks)\n", error.what(), checks);
        return 1;
    }
}
