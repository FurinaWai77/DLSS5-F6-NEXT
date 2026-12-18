// SPDX-License-Identifier: GPL-3.0-or-later
// Offscreen production pass, R10 pixel readback. No game, display or DXGI swap chain required.
#define NOMINMAX
#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <SimpleIni.h>
#include "../F6HdrPass.h"

namespace
{
using Microsoft::WRL::ComPtr;
constexpr UINT Width = 257, Height = 2; // Non-aligned pitch and a partial last tile.
constexpr DXGI_FORMAT R10 = DXGI_FORMAT_R10G10B10A2_UNORM;
struct RGB { int r, g, b; };
constexpr RGB Colors[] = {{255,0,0}, {0,255,0}, {0,0,255}, {0,255,255}, {255,0,255}, {255,255,0}};

// Independent ST 2084 full-range 10-bit anchors. The last row is the shipped
// profile with exposure and contrast enabled (128 -> 119.571 cd/m²).
// For instance, input 128 at gamma 2.2 gives 110.921 and 66.553 cd/m², respectively.
constexpr int GrayCodes[][9] = {{0,256,381,466,530,586,639,700,769},
                                {0,221,336,416,479,532,584,644,712},
                                {0,285,402,479,538,590,642,700,769}};
// 300-nit paper white at gamma 2.2, without scene grading or a LUT.
constexpr int UiCodes[] = {0,221,336,416,478,527,569,605,636};
// BT.709 primaries and secondaries expressed in BT.2020, then encoded per component.
constexpr RGB ColorCodes[][6] = {
    {{717,482,348}, {646,760,507}, {437,317,757}, {660,761,767}, {725,498,759}, {764,768,524}},
    {{661,432,305}, {591,703,456}, {389,277,700}, {604,704,710}, {668,447,702}, {707,711,473}}};

void Require(bool ok, const char* what)
{
    if (!ok) throw std::runtime_error(what);
}
void Hr(HRESULT hr)
{
    if (FAILED(hr))
    {
        std::fprintf(stderr, "HRESULT 0x%08X\n", unsigned(hr));
        throw std::runtime_error("Direct3D operation failed");
    }
}

ComPtr<IDXGIAdapter1> SelectAdapter(int argc, char** argv)
{
    ComPtr<IDXGIFactory4> factory;
    Hr(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    ComPtr<IDXGIAdapter1> adapter;
    if (argc == 2 && std::string_view(argv[1]) == "--warp")
        Hr(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)));
    else
    {
        constexpr auto usage = "usage: F6HdrGpuTests [--warp | --adapter DXGI_INDEX]";
        UINT index = 0;
        if (argc != 1)
        {
            Require(argc == 3 && std::string_view(argv[1]) == "--adapter", usage);
            const std::string_view arg(argv[2]);
            auto result = std::from_chars(arg.data(), arg.data() + arg.size(), index);
            Require(result.ec == std::errc{} && result.ptr == arg.data() + arg.size(), usage);
        }
        Hr(factory->EnumAdapters1(index, &adapter));
    }
    DXGI_ADAPTER_DESC1 desc {};
    Hr(adapter->GetDesc1(&desc));
    Require(argc == 2 || !(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE), "software adapter requires --warp");
    std::printf("Adapter: %ls (vendor=%04X device=%04X)\n", desc.Description, desc.VendorId, desc.DeviceId);
    return adapter;
}

ComPtr<ID3D12Resource> MakeResource(ID3D12Device* device, D3D12_HEAP_TYPE heapType, UINT64 bytes,
                                     DXGI_FORMAT format, D3D12_RESOURCE_STATES state)
{
    const bool buffer = format == DXGI_FORMAT_UNKNOWN;
    D3D12_HEAP_PROPERTIES heap {};
    heap.Type = heapType;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC desc {};
    desc.Dimension = buffer ? D3D12_RESOURCE_DIMENSION_BUFFER : D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = buffer ? bytes : Width;
    desc.Height = buffer ? 1 : Height;
    desc.DepthOrArraySize = desc.MipLevels = 1; desc.SampleDesc.Count = 1;
    desc.Format = format;
    desc.Layout = buffer ? D3D12_TEXTURE_LAYOUT_ROW_MAJOR : D3D12_TEXTURE_LAYOUT_UNKNOWN;
    if (format == R10) desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    ComPtr<ID3D12Resource> result;
    Hr(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&result)));
    return result;
}

void Transition(ID3D12GraphicsCommandList* list, ID3D12Resource* resource,
                D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to)
{
    D3D12_RESOURCE_BARRIER barrier {};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
    list->ResourceBarrier(1, &barrier);
}

struct Frame
{
    bool bgra;
    ComPtr<ID3D12Resource> src, dst, upload, readback;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT input {}, output {};

    // Keep the two patterns spatially distinct to expose overwritten descriptors.
    int Index(UINT x) const { return int(bgra ? Width - 1 - x : x); }
    RGB Sample(UINT x, UINT y) const
    {
        const int i = Index(x);
        if (y == 1) return Colors[i % 6];
        return {i & 255, i & 255, i & 255};
    }

    Frame(ID3D12Device* device, ID3D12GraphicsCommandList* list, bool blueFirst) : bgra(blueFirst)
    {
        src = MakeResource(device, D3D12_HEAP_TYPE_DEFAULT, 0,
                           bgra ? DXGI_FORMAT_B8G8R8A8_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM,
                           D3D12_RESOURCE_STATE_COPY_DEST);
        dst = MakeResource(device, D3D12_HEAP_TYPE_DEFAULT, 0, R10, D3D12_RESOURCE_STATE_PRESENT);
        const auto srcDesc = src->GetDesc(), dstDesc = dst->GetDesc();
        UINT64 size = 0;
        device->GetCopyableFootprints(&srcDesc, 0, 1, 0, &input, nullptr, nullptr, &size);
        upload = MakeResource(device, D3D12_HEAP_TYPE_UPLOAD, size, DXGI_FORMAT_UNKNOWN, D3D12_RESOURCE_STATE_GENERIC_READ);
        device->GetCopyableFootprints(&dstDesc, 0, 1, 0, &output, nullptr, nullptr, &size);
        readback = MakeResource(device, D3D12_HEAP_TYPE_READBACK, size, DXGI_FORMAT_UNKNOWN, D3D12_RESOURCE_STATE_COPY_DEST);

        void* data = nullptr;
        const D3D12_RANGE empty {};
        Hr(upload->Map(0, &empty, &data));
        for (UINT y = 0; y < Height; ++y)
        {
            auto row = reinterpret_cast<UINT*>(static_cast<BYTE*>(data) + y * input.Footprint.RowPitch);
            for (UINT x = 0; x < Width; ++x)
            {
                RGB p = Sample(x, y);
                row[x] = 0xff000000u | (bgra ? p.b : p.r) | (p.g << 8) | ((bgra ? p.r : p.b) << 16);
            }
        }
        upload->Unmap(0, nullptr);
        D3D12_TEXTURE_COPY_LOCATION from {upload.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        from.PlacedFootprint = input;
        D3D12_TEXTURE_COPY_LOCATION to {src.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        Transition(list, src.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON);
    }

    void CopyResult(ID3D12GraphicsCommandList* list)
    {
        D3D12_TEXTURE_COPY_LOCATION from {dst.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        D3D12_TEXTURE_COPY_LOCATION to {readback.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        to.PlacedFootprint = output;
        Transition(list, dst.Get(), D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        Transition(list, dst.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PRESENT);
    }

    void Verify(bool pq, int profile, bool redLut, bool uiMask) const
    {
        void* data = nullptr;
        Hr(readback->Map(0, nullptr, &data));
        int prev = -1;
        for (UINT y = 0; y < Height; ++y)
        {
            auto row = reinterpret_cast<const UINT*>(static_cast<BYTE*>(data) + y * output.Footprint.RowPitch);
            for (UINT i = 0; i < Width; ++i)
            {
                const UINT x = Index(i);
                UINT packed = row[x];
                RGB got {int(packed & 1023), int((packed >> 10) & 1023), int((packed >> 20) & 1023)};
                RGB want {};
                if (!pq)
                {
                    RGB p = Sample(x, y);
                    auto expand = [](int v) { return (v * 1023 + 127) / 255; };
                    want = {expand(p.r), expand(p.g), expand(p.b)};
                }
                else if (redLut && !(uiMask && y == 0))
                    want = ColorCodes[profile][0];
                else if (y == 1)
                    want = ColorCodes[profile == 2 ? 0 : profile][i % 6];
                else
                {
                    const UINT gray = i & 255;
                    Require(gray == 0 || got.r >= prev, "PQ gray ramp is not monotonic");
                    prev = got.r;
                    const auto* codes = uiMask ? UiCodes : GrayCodes[profile];
                    const int code = gray == 255 ? codes[8] : gray % 32 == 0 ? codes[gray / 32] : got.r;
                    want = {code, code, code};
                }
                const int tolerance = pq ? 2 : 1;
                if (std::abs(got.r - want.r) > tolerance || std::abs(got.g - want.g) > tolerance ||
                    std::abs(got.b - want.b) > tolerance)
                {
                    std::fprintf(stderr, "%s %s profile=%d (%u,%u) got %d,%d,%d expected %d,%d,%d\n",
                                 bgra ? "BGRA" : "RGBA", pq ? "PQ" : "SDR", profile, x, y,
                                 got.r, got.g, got.b, want.r, want.g, want.b);
                    throw std::runtime_error("unexpected R10 pixel");
                }
            }
        }
        const D3D12_RANGE empty {};
        readback->Unmap(0, &empty);
    }
};
}

int main(int argc, char** argv)
try
{
    auto adapter = SelectAdapter(argc, argv);
    ComPtr<ID3D12Device> device;
    Hr(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)));
    ComPtr<ID3D12CommandQueue> queue;
    D3D12_COMMAND_QUEUE_DESC q {};
    Hr(device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue)));
    ComPtr<ID3D12CommandAllocator> allocator;
    Hr(device->CreateCommandAllocator(q.Type, IID_PPV_ARGS(&allocator)));
    ComPtr<ID3D12GraphicsCommandList> list;
    Hr(device->CreateCommandList(0, q.Type, allocator.Get(), nullptr, IID_PPV_ARGS(&list)));
    ComPtr<ID3D12Fence> fence;
    Hr(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
    f6hdr::Pass pass;
    Require(pass.Init(device.Get(), 2), "HDR pass initialization failed");
    Frame frames[] = {{device.Get(), list.Get(), false}, {device.Get(), list.Get(), true}};

    std::istringstream cube("LUT_3D_SIZE 2\n1 0 0\n1 0 0\n1 0 0\n1 0 0\n1 0 0\n1 0 0\n1 0 0\n1 0 0\n");
    f6hdr::Lut lut;
    f6hdr::Pass graded;
    Require(f6hdr::ReadCube(cube, lut) && graded.Init(device.Get(), 2, &lut), "red LUT initialization failed");

    // Cover the gray ramp with UI, leaving the color patches in the scene.
    auto mask = MakeResource(device.Get(), D3D12_HEAP_TYPE_DEFAULT, 0, DXGI_FORMAT_R8_UNORM,
                             D3D12_RESOURCE_STATE_COPY_DEST);
    const auto desc = mask->GetDesc();
    UINT64 bytes = 0;
    D3D12_TEXTURE_COPY_LOCATION from {nullptr, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    device->GetCopyableFootprints(&desc, 0, 1, 0, &from.PlacedFootprint, nullptr, nullptr, &bytes);
    auto upload = MakeResource(device.Get(), D3D12_HEAP_TYPE_UPLOAD, bytes, DXGI_FORMAT_UNKNOWN,
                               D3D12_RESOURCE_STATE_GENERIC_READ);
    from.pResource = upload.Get();
    void* ptr = nullptr;
    const D3D12_RANGE empty {};
    Hr(upload->Map(0, &empty, &ptr));
    std::memset(ptr, 255, Width);
    std::memset(static_cast<BYTE*>(ptr) + from.PlacedFootprint.Footprint.RowPitch, 0, Width);
    upload->Unmap(0, nullptr);
    D3D12_TEXTURE_COPY_LOCATION to {mask.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    Transition(list.Get(), mask.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON);

    CSimpleIniA ini;
    ini.SetUnicode();
    Require(ini.LoadFile("F6-HDR.ini") == SI_OK, "missing release profile");
    f6hdr::Settings release {};
    Require(f6hdr::ParseSettings([&](const char* key) {
        return ini.GetValue("F6HDR", key, nullptr);
    }, release) == f6hdr::Request::Enabled, "invalid release profile");

    for (UINT round = 0; round < 6; ++round)
    {
        if (round)
        {
            Hr(allocator->Reset());
            Hr(list->Reset(allocator.Get(), nullptr));
        }
        const int profile = round == 5 ? 2 : round == 2 ? 1 : 0;
        f6hdr::Settings s {};
        if (profile == 1) { s.peakNits = 600.f; s.gameNits = 300.f; }
        if (profile == 2) s = release;
        const bool pq[] = {round != 1, round != 0};
        const bool redLut[] = {round == 3, round == 4};
        auto* ui = round == 4 ? mask.Get() : nullptr;
        for (UINT i = 0; i < 2; ++i)
        {
            Frame& frame = frames[i];
            // Upload the LUT just once in its first submission. The next
            // round exercises strength=0 with the uploaded texture bound.
            auto& active = (round == 4 || redLut[i]) ? graded : pass;
            if (round == 3 || round == 4) s.lutStrength = redLut[i] ? 1.f : 0.f;
            Require(active.Draw(list.Get(), (i + round) % 2, frame.src.Get(), frame.dst.Get(), s, pq[i], ui), "Draw failed");
            frame.CopyResult(list.Get());
        }
        Hr(list->Close());
        ID3D12CommandList* commands[] = {list.Get()};
        queue->ExecuteCommandLists(1, commands);
        Hr(queue->Signal(fence.Get(), round + 1));
        if (round != 4) pass.Submitted();
        if (round == 3 || round == 4) graded.Submitted();
        HANDLE done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        Require(done != nullptr, "CreateEvent failed");
        HRESULT hr = fence->SetEventOnCompletion(round + 1, done);
        DWORD wait = SUCCEEDED(hr) ? WaitForSingleObject(done, 15000) : WAIT_FAILED;
        CloseHandle(done);
        Hr(hr);
        Hr(device->GetDeviceRemovedReason());
        Require(wait == WAIT_OBJECT_0, "GPU completion timed out");
        for (UINT i = 0; i < 2; ++i) frames[i].Verify(pq[i], profile, redLut[i], ui != nullptr);
    }
    std::printf("PASS %u offscreen R10 pixels, RGBA/BGRA, PQ 1000/600 nits, SDR fallback, two reused slots\n",
                Width * Height * 6);
    std::printf("PASS %u additional R10 pixels, 3D LUT on/off, UI mask, 300-nit paper white\n", Width * Height * 4);
    std::printf("PASS %u release profile pixels, graded gray ramp and BT.2020 color patches\n", Width * Height * 2);
    return 0;
}
catch (const std::exception& error)
{
    std::fprintf(stderr, "FAIL: %s\n", error.what());
    return 1;
}
