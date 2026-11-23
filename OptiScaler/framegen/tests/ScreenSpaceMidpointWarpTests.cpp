// SPDX-License-Identifier: GPL-3.0-or-later
#include <framegen/ScreenSpaceMidpoint.h>
#include <motion/OpticalFlow_Dx12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_6.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <vector>

using Microsoft::WRL::ComPtr;
namespace
{
constexpr UINT Width = 128, Height = 96;
constexpr auto Color = DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr auto Guide = DXGI_FORMAT_R16G16B16A16_FLOAT;

void Require(bool ok, const char* reason) { if (!ok) throw std::runtime_error(reason); }
void Hr(HRESULT result) { if (FAILED(result)) throw std::runtime_error("D3D HRESULT " + std::to_string(unsigned(result))); }

struct Fixture
{
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12InfoQueue> diagnostics;
    std::vector<ComPtr<ID3D12Resource>> uploads;
    framegen::ScreenSpaceMidpoint synthesis;
    OpticalFlowDx12 optical;
    UINT64 value = 0;

    explicit Fixture(bool hardware)
    {
        ComPtr<ID3D12Debug> debug;
        if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) debug->EnableDebugLayer();
        ComPtr<IDXGIFactory6> factory;
        ComPtr<IDXGIAdapter1> adapter;
        Hr(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
        if (!hardware) {
            Hr(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)));
            Hr(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)));
        } else for (UINT i = 0; SUCCEEDED(factory->EnumAdapterByGpuPreference(i,
            DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(adapter.ReleaseAndGetAddressOf()))); ++i) {
            DXGI_ADAPTER_DESC1 desc{};
            if (FAILED(adapter->GetDesc1(&desc)) || (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) continue;
            if (SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)))) {
                std::printf("Adapter: %ls\n", desc.Description); std::fflush(stdout);
                break;
            }
        }
        Require(device != nullptr, "no physical D3D12 adapter available");
        device.As(&diagnostics);
        D3D12_COMMAND_QUEUE_DESC q{};
        Hr(device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue)));
        Hr(device->CreateCommandAllocator(q.Type, IID_PPV_ARGS(&allocator)));
        Hr(device->CreateCommandList(0, q.Type, allocator.Get(), nullptr, IID_PPV_ARGS(&list)));
        Hr(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
        Require(synthesis.Init(device.Get()), "compile production midpoint shader");
        Require(optical.Init(device.Get()), "initialize production optical flow");
    }

    void Transition(ID3D12Resource* tex, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
    {
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition = {tex, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after};
        list->ResourceBarrier(1, &b);
    }

    ComPtr<ID3D12Resource> Texture(UINT w, UINT h, DXGI_FORMAT format, bool output = false)
    {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC d{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, w, h, 1, 1, format, {1, 0},
            D3D12_TEXTURE_LAYOUT_UNKNOWN, output ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE};
        ComPtr<ID3D12Resource> result;
        Hr(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, output ?
            D3D12_RESOURCE_STATE_UNORDERED_ACCESS : D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&result)));
        return result;
    }

    ComPtr<ID3D12Resource> Buffer(UINT64 bytes, D3D12_HEAP_TYPE type)
    {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = type;
        D3D12_RESOURCE_DESC d{D3D12_RESOURCE_DIMENSION_BUFFER, 0, bytes, 1, 1, 1, DXGI_FORMAT_UNKNOWN,
            {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
        ComPtr<ID3D12Resource> result;
        Hr(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, type == D3D12_HEAP_TYPE_UPLOAD ?
            D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&result)));
        return result;
    }

    void Upload(ID3D12Resource* tex, const void* pixels)
    {
        auto d = tex->GetDesc();
        UINT64 bytes = 0, rowBytes = 0;
        D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
        src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        device->GetCopyableFootprints(&d, 0, 1, 0, &src.PlacedFootprint, nullptr, &rowBytes, &bytes);
        auto upload = Buffer(bytes, D3D12_HEAP_TYPE_UPLOAD);
        void* mapped = nullptr;
        const D3D12_RANGE none{0, 0};
        Hr(upload->Map(0, &none, &mapped));
        for (UINT y = 0; y < d.Height; ++y)
            std::memcpy(static_cast<char*>(mapped) + y * src.PlacedFootprint.Footprint.RowPitch,
                static_cast<const char*>(pixels) + y * rowBytes, static_cast<size_t>(rowBytes));
        upload->Unmap(0, nullptr);
        src.pResource = upload.Get();
        dst.pResource = tex;
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        Transition(tex, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        uploads.push_back(std::move(upload));
    }

    void Submit()
    {
        Hr(list->Close());
        if (diagnostics) {
            for (UINT64 i = 0; i < diagnostics->GetNumStoredMessages(); ++i) {
                SIZE_T bytes = 0;
                if (FAILED(diagnostics->GetMessage(i, nullptr, &bytes))) continue;
                std::vector<char> message(bytes);
                auto* entry = reinterpret_cast<D3D12_MESSAGE*>(message.data());
                if (SUCCEEDED(diagnostics->GetMessage(i, entry, &bytes)) &&
                    entry->Severity <= D3D12_MESSAGE_SEVERITY_ERROR) throw std::runtime_error(entry->pDescription);
            }
            diagnostics->ClearStoredMessages();
        }
        ID3D12CommandList* execute[] = {list.Get()};
        queue->ExecuteCommandLists(1, execute);
        Hr(queue->Signal(fence.Get(), ++value));
        HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        Require(event != nullptr, "completion event");
        auto hr = fence->SetEventOnCompletion(value, event);
        auto wait = SUCCEEDED(hr) ? WaitForSingleObject(event, 10000) : WAIT_FAILED;
        CloseHandle(event);
        Require(wait == WAIT_OBJECT_0 && fence->GetCompletedValue() == value, "GPU fence completion");
        Hr(device->GetDeviceRemovedReason());
        uploads.clear();
        Hr(allocator->Reset());
        Hr(list->Reset(allocator.Get(), nullptr));
    }

    std::vector<uint32_t> Draw(ID3D12Resource* now, ID3D12Resource* old, ID3D12Resource* flow, ID3D12Resource* cut)
    {
        auto out = Texture(Width, Height, Color, true);
        Require(!synthesis.Record(list.Get(), now, old, flow, nullptr, out.Get()), "missing cut flag refuses record");
        Require(synthesis.Record(list.Get(), now, old, flow, cut, out.Get()), "record production midpoint");
        Transition(out.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        const auto d = out->GetDesc();
        D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
        UINT64 bytes = 0;
        dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        device->GetCopyableFootprints(&d, 0, 1, 0, &dst.PlacedFootprint, nullptr, nullptr, &bytes);
        auto readback = Buffer(bytes, D3D12_HEAP_TYPE_READBACK);
        dst.pResource = readback.Get();
        src.pResource = out.Get();
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        Submit();
        std::vector<uint32_t> pixels(Width * Height);
        void* mapped = nullptr;
        Hr(readback->Map(0, nullptr, &mapped));
        for (UINT y = 0; y < Height; ++y)
            std::memcpy(pixels.data() + y * Width, static_cast<char*>(mapped) + y * dst.PlacedFootprint.Footprint.RowPitch, Width * 4);
        readback->Unmap(0, nullptr);
        return pixels;
    }
};

constexpr uint32_t Gray(unsigned byte) { return 0xff000000u | byte * 0x010101u; }

std::vector<uint32_t> Picture(int shift)
{
    std::vector<uint32_t> pixels(Width * Height);
    for (int y = 0; y < Height; ++y) for (int x = 0; x < Width; ++x) {
        unsigned v = 36 + unsigned((x + Width - shift) * 7 + y * 11) % 53;
        // Stationary one-pixel glyph strokes over an opaque UI surface.
        if (y < 15) v = ((x % 11 == 2 && y >= 3 && y <= 11) || (y == 7 && x % 11 < 5)) ? 232 : 19;
        pixels[y * Width + x] = Gray(v);
    }
    return pixels;
}
}

int main(int argc, char** argv)
{
    try {
        const bool hardware = argc == 2 && std::strcmp(argv[1], "--hardware") == 0;
        Fixture f(hardware);
        auto old = f.Texture(Width, Height, Color), now = f.Texture(Width, Height, Color);
        auto guide = f.Texture(Width / 2, Height / 2, Guide), untrusted = f.Texture(Width / 2, Height / 2, Guide);
        auto same = f.Texture(2, 1, DXGI_FORMAT_R32_UINT), cut = f.Texture(2, 1, DXGI_FORMAT_R32_UINT);
        const auto oldPixels = Picture(0), expected = Picture(2), nowPixels = Picture(4);
        const uint32_t noCut[] = {0, 0}, hasCut[] = {1, 0};
        // Half precision RGBA16F: offset (-4, 0), confidence 1 or 0.
        const std::vector<uint64_t> vectors(Width * Height / 4, 0x00003c000000c400ull);
        const std::vector<uint64_t> uncertain(vectors.size(), 0x000000000000c400ull);
        f.Upload(old.Get(), oldPixels.data()); f.Upload(now.Get(), nowPixels.data());
        f.Upload(guide.Get(), vectors.data()); f.Upload(untrusted.Get(), uncertain.data());
        f.Upload(same.Get(), noCut); f.Upload(cut.Get(), hasCut);
        const auto actual = f.Draw(now.Get(), old.Get(), guide.Get(), same.Get());
        for (UINT y = 20; y < Height - 5; ++y) for (UINT x = 8; x < Width - 8; ++x)
            Require(actual[y * Width + x] == expected[y * Width + x], "moving UI lands at the exact midpoint");
        for (UINT i = 0; i < Width * 15; ++i)
            Require(actual[i] == nowPixels[i], "unchanged UI glyphs are exact");
        Require(f.Draw(now.Get(), old.Get(), guide.Get(), cut.Get()) == nowPixels, "scene transition holds current frame");
        Require(f.Draw(now.Get(), old.Get(), untrusted.Get(), same.Get()) == nowPixels, "untrusted flow holds current frame");
        std::printf("PASS screen-space midpoint: %s fixed motion, static glyphs, cut, confidence\n",
            hardware ? "hardware" : "WARP");
        std::fflush(stdout);
        // The precompiled shared flow's second CPU-WARP dispatch faults in
        // d3d10warp.dll on this host. Validate its real path on a physical GPU.
        if (hardware) {
            Require(f.optical.Dispatch(f.list.Get(), old.Get(), Color) && !f.optical.FlowValid(), "first source cannot interpolate");
            f.Submit();
            Require(f.optical.Dispatch(f.list.Get(), now.Get(), Color) && f.optical.FlowValid(), "second source has live flow");
            const auto reconstructed = f.Draw(now.Get(), old.Get(), f.optical.Flow(), f.optical.SceneCutFlag());
            size_t changed = 0;
            for (UINT i = 0; i < Width * Height; ++i) {
                if (i < Width * 15) Require(reconstructed[i] == nowPixels[i], "live flow preserves static glyphs");
                if (reconstructed[i] != nowPixels[i]) ++changed;
            }
            Require(changed > 0, "live flow must actually change moving pixels");
            f.optical.Reset();
            Require(f.optical.Dispatch(f.list.Get(), now.Get(), Color) && !f.optical.FlowValid(), "reset revokes previous source");
            f.Submit();
            std::printf("PASS hardware optical-flow history: %zu pixels changed, first/reset unavailable\n", changed);
        }
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FAIL screen-space midpoint: %s\n", e.what());
        return 1;
    }
}
