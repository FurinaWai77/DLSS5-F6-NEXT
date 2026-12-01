// SPDX-License-Identifier: GPL-3.0-or-later
// Quantitative D3D12 GPU verification & hardware timing benchmark for ReconstructV2.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <dlssnr/NrCpuJob.h>
#include <dlssnr/NrMultiFramePolicy.h>

#include <shaders/dlssnr/DlssNr_Reconstruct.h>

using Microsoft::WRL::ComPtr;

namespace
{

uint16_t FloatToHalf(float v)
{
    uint32_t f;
    std::memcpy(&f, &v, sizeof(f));
    const uint32_t sign = (f >> 16) & 0x8000u;
    const int32_t exp = static_cast<int32_t>((f >> 23) & 0xFFu) - 127 + 15;
    uint32_t mant = f & 0x7FFFFFu;
    if (exp <= 0) return static_cast<uint16_t>(sign);
    if (exp >= 31) return static_cast<uint16_t>(sign | 0x7C00u);
    return static_cast<uint16_t>(sign | (static_cast<uint32_t>(exp) << 10) | (mant >> 13));
}

float HalfToFloat(uint16_t h)
{
    const uint32_t sign = (static_cast<uint32_t>(h & 0x8000u)) << 16;
    const uint32_t exp = (h >> 10) & 0x1Fu;
    const uint32_t mant = h & 0x3FFu;
    uint32_t f = 0;
    if (exp == 0)
    {
        if (mant != 0)
        {
            float val = static_cast<float>(mant) / 1024.0f * std::ldexp(1.0f, -14);
            return (h & 0x8000u) ? -val : val;
        }
        f = sign;
    }
    else if (exp == 31)
    {
        f = sign | 0x7F800000u | (mant << 13);
    }
    else
    {
        f = sign | ((exp + 127 - 15) << 23) | (mant << 13);
    }
    float out;
    std::memcpy(&out, &f, sizeof(out));
    return out;
}

struct Float4 { float r, g, b, a; };

struct TestDevice
{
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12GraphicsCommandList> cmd;
    ComPtr<ID3D12Fence> fence;
    HANDLE fenceEvent = nullptr;
    UINT64 fenceVal = 0;
    std::wstring adapterName;

    bool Init(bool hardware)
    {
        ComPtr<IDXGIFactory4> factory;
        if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return false;
        ComPtr<IDXGIAdapter1> adapter;
        if (hardware)
        {
            for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i)
            {
                DXGI_ADAPTER_DESC1 desc {};
                adapter->GetDesc1(&desc);
                if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) { adapter.Reset(); continue; }
                if (SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device))))
                {
                    adapterName = desc.Description;
                    break;
                }
                adapter.Reset();
            }
        }
        else
        {
            if (FAILED(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)))) return false;
            if (FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device)))) return false;
            adapterName = L"WARP";
        }
        if (!device) return false;

        D3D12_COMMAND_QUEUE_DESC qd {};
        qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        if (FAILED(device->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue)))) return false;
        if (FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc)))) return false;
        if (FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc.Get(), nullptr, IID_PPV_ARGS(&cmd)))) return false;
        cmd->Close();
        if (FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)))) return false;
        fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        return fenceEvent != nullptr;
    }

    ~TestDevice()
    {
        if (fenceEvent) CloseHandle(fenceEvent);
    }

    void Begin()
    {
        alloc->Reset();
        cmd->Reset(alloc.Get(), nullptr);
    }

    void Flush()
    {
        cmd->Close();
        ID3D12CommandList* lists[] = { cmd.Get() };
        queue->ExecuteCommandLists(1, lists);
        ++fenceVal;
        queue->Signal(fence.Get(), fenceVal);
        if (fence->GetCompletedValue() < fenceVal)
        {
            fence->SetEventOnCompletion(fenceVal, fenceEvent);
            WaitForSingleObject(fenceEvent, INFINITE);
        }
    }

    ComPtr<ID3D12Resource> CreateTex2D(uint32_t w, uint32_t h, DXGI_FORMAT fmt,
                                       D3D12_RESOURCE_STATES initState = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE)
    {
        D3D12_HEAP_PROPERTIES hp {}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC d {};
        d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        d.Width = w; d.Height = h; d.DepthOrArraySize = 1; d.MipLevels = 1;
        d.Format = fmt; d.SampleDesc = { 1, 0 };
        ComPtr<ID3D12Resource> res;
        device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, initState, nullptr, IID_PPV_ARGS(&res));
        return res;
    }

    ComPtr<ID3D12Resource> CreateBuffer(UINT64 bytes, D3D12_HEAP_TYPE heapType, D3D12_RESOURCE_STATES state)
    {
        D3D12_HEAP_PROPERTIES hp {}; hp.Type = heapType;
        D3D12_RESOURCE_DESC d {};
        d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width = bytes; d.Height = 1; d.DepthOrArraySize = 1; d.MipLevels = 1;
        d.Format = DXGI_FORMAT_UNKNOWN; d.SampleDesc = { 1, 0 };
        d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> res;
        device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, state, nullptr, IID_PPV_ARGS(&res));
        return res;
    }

    void UploadTexture(ID3D12Resource* tex, const void* srcData, uint32_t bytesPerPixel, uint32_t w, uint32_t h)
    {
        const auto desc = tex->GetDesc();
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp {};
        UINT numRows = 0;
        UINT64 rowSize = 0, totalBytes = 0;
        device->GetCopyableFootprints(&desc, 0, 1, 0, &fp, &numRows, &rowSize, &totalBytes);

        auto up = CreateBuffer(totalBytes, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
        uint8_t* dst = nullptr;
        D3D12_RANGE noRead {};
        up->Map(0, &noRead, reinterpret_cast<void**>(&dst));
        const auto* src = static_cast<const uint8_t*>(srcData);
        for (uint32_t y = 0; y < h; ++y)
            std::memcpy(dst + fp.Offset + y * fp.Footprint.RowPitch, src + y * w * bytesPerPixel, w * bytesPerPixel);
        up->Unmap(0, nullptr);

        Begin();
        D3D12_RESOURCE_BARRIER b1 {};
        b1.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b1.Transition = { tex, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                          D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST };
        cmd->ResourceBarrier(1, &b1);

        D3D12_TEXTURE_COPY_LOCATION dstLoc {}; dstLoc.pResource = tex; dstLoc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        D3D12_TEXTURE_COPY_LOCATION srcLoc {}; srcLoc.pResource = up.Get(); srcLoc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; srcLoc.PlacedFootprint = fp;
        cmd->CopyTextureRegion(&dstLoc, 0, 0, 0, &srcLoc, nullptr);

        D3D12_RESOURCE_BARRIER b2 = b1;
        b2.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        b2.Transition.StateAfter = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        cmd->ResourceBarrier(1, &b2);
        Flush();
    }

    std::vector<Float4> ReadbackHalf4(ID3D12Resource* tex, uint32_t w, uint32_t h)
    {
        const auto desc = tex->GetDesc();
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp {};
        UINT numRows = 0;
        UINT64 rowSize = 0, totalBytes = 0;
        device->GetCopyableFootprints(&desc, 0, 1, 0, &fp, &numRows, &rowSize, &totalBytes);

        auto rb = CreateBuffer(totalBytes, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
        Begin();
        D3D12_RESOURCE_BARRIER b1 {};
        b1.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b1.Transition = { tex, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                          D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE };
        cmd->ResourceBarrier(1, &b1);

        D3D12_TEXTURE_COPY_LOCATION dstLoc {}; dstLoc.pResource = rb.Get(); dstLoc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; dstLoc.PlacedFootprint = fp;
        D3D12_TEXTURE_COPY_LOCATION srcLoc {}; srcLoc.pResource = tex; srcLoc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        cmd->CopyTextureRegion(&dstLoc, 0, 0, 0, &srcLoc, nullptr);

        D3D12_RESOURCE_BARRIER b2 = b1;
        b2.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
        b2.Transition.StateAfter = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        cmd->ResourceBarrier(1, &b2);
        Flush();

        uint8_t* mapped = nullptr;
        D3D12_RANGE full { 0, totalBytes };
        rb->Map(0, &full, reinterpret_cast<void**>(&mapped));
        std::vector<Float4> out(w * h);
        for (uint32_t y = 0; y < h; ++y)
        {
            const auto* row = reinterpret_cast<const uint16_t*>(mapped + fp.Offset + y * fp.Footprint.RowPitch);
            for (uint32_t x = 0; x < w; ++x)
            {
                out[y * w + x] = { HalfToFloat(row[x * 4 + 0]), HalfToFloat(row[x * 4 + 1]),
                                   HalfToFloat(row[x * 4 + 2]), HalfToFloat(row[x * 4 + 3]) };
            }
        }
        D3D12_RANGE noWrite {};
        rb->Unmap(0, &noWrite);
        return out;
    }

    struct Float2 { float x, y; };
    std::vector<Float2> ReadbackHalf2(ID3D12Resource* tex, uint32_t w, uint32_t h)
    {
        const auto desc = tex->GetDesc();
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp {};
        UINT numRows = 0;
        UINT64 rowSize = 0, totalBytes = 0;
        device->GetCopyableFootprints(&desc, 0, 1, 0, &fp, &numRows, &rowSize, &totalBytes);

        auto rb = CreateBuffer(totalBytes, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
        Begin();
        D3D12_RESOURCE_BARRIER b1 {};
        b1.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b1.Transition = { tex, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                          D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE };
        cmd->ResourceBarrier(1, &b1);

        D3D12_TEXTURE_COPY_LOCATION dstLoc {}; dstLoc.pResource = rb.Get(); dstLoc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; dstLoc.PlacedFootprint = fp;
        D3D12_TEXTURE_COPY_LOCATION srcLoc {}; srcLoc.pResource = tex; srcLoc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        cmd->CopyTextureRegion(&dstLoc, 0, 0, 0, &srcLoc, nullptr);

        D3D12_RESOURCE_BARRIER b2 = b1;
        b2.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
        b2.Transition.StateAfter = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        cmd->ResourceBarrier(1, &b2);
        Flush();

        uint8_t* mapped = nullptr;
        D3D12_RANGE full { 0, totalBytes };
        rb->Map(0, &full, reinterpret_cast<void**>(&mapped));
        std::vector<Float2> out(w * h);
        for (uint32_t y = 0; y < h; ++y)
        {
            const auto* row = reinterpret_cast<const uint16_t*>(mapped + fp.Offset + y * fp.Footprint.RowPitch);
            for (uint32_t x = 0; x < w; ++x)
                out[y * w + x] = { HalfToFloat(row[x * 2 + 0]), HalfToFloat(row[x * 2 + 1]) };
        }
        D3D12_RANGE noWrite {};
        rb->Unmap(0, &noWrite);
        return out;
    }
};

std::vector<uint16_t> PackHalf4(const std::vector<Float4>& src)
{
    std::vector<uint16_t> out(src.size() * 4);
    for (size_t i = 0; i < src.size(); ++i)
    {
        out[i * 4 + 0] = FloatToHalf(src[i].r);
        out[i * 4 + 1] = FloatToHalf(src[i].g);
        out[i * 4 + 2] = FloatToHalf(src[i].b);
        out[i * 4 + 3] = FloatToHalf(src[i].a);
    }
    return out;
}

float HashNoise(uint32_t x, uint32_t y, uint32_t f, uint32_t c)
{
    uint32_t h = x * 374761393u + y * 668265263u + f * 1442695041u + c * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h = h ^ (h >> 16);
    return (static_cast<float>(h & 0xFFFFu) / 32767.5f) - 1.0f; // [-1, 1]
}

int gFailures = 0;
void Check(bool ok, const char* msg)
{
    if (!ok)
    {
        std::printf("  [FAIL] %s\n", msg);
        ++gFailures;
    }
    else
    {
        std::printf("  [PASS] %s\n", msg);
    }
}

void RunQualitySuite(TestDevice& dev, ID3D12Device* otherDevice)
{
    constexpr uint32_t W = 64, H = 64;
    auto rawTex   = dev.CreateTex2D(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT);
    auto freshTex = dev.CreateTex2D(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT);
    auto depthTex = dev.CreateTex2D(W, H, DXGI_FORMAT_R32_FLOAT);
    auto mvTex    = dev.CreateTex2D(W, H, DXGI_FORMAT_R32G32_FLOAT);

    auto makeBaseInputs = [&](double t, bool reset = false)
    {
        DlssNr::ReconstructV2::Inputs in {};
        in.device = dev.device.Get();
        in.cmdList = dev.cmd.Get();
        in.realCmdList = dev.cmd.Get();
        in.expectedQueue = dev.queue.Get();
        in.rawProxy = rawTex.Get();
        in.freshAnswer = freshTex.Get();
        in.depth = depthTex.Get();
        in.motion = mvTex.Get();
        in.workWidth = W; in.workHeight = H;
        in.depthWidth = W; in.depthHeight = H;
        in.motionWidth = W; in.motionHeight = H;
        in.mvToUvX = 1.0f / W; in.mvToUvY = 1.0f / H;
        in.depthInverted = true;
        in.contractHash = 0x123456789ABCDEF0ull;
        in.timestampSeconds = t;
        in.reset = reset;
        in.strength = 1.0f;
        in.historySeconds = 0.16f;
        in.spatialStrength = 0.50f;
        in.response = 0.65f;
        in.depthTolerance = 0.035f;
        in.colorTolerance = 0.10f;
        in.motionTolerance = 4.0f;
        in.noiseFloor = 0.01f;
        return in;
    };

    // --- Test 1: NR Boiling Generative Noise Reduction + Edge Preservation ---
    {
        std::printf("\n[Test 1] NR Boiling Noise Reduction & Raw Edge Preservation\n");
        DlssNr::ReconstructV2::Engine engine;
        std::vector<Float4> raw(W * H), fresh(W * H);
        std::vector<float> depth(W * H, 0.5f);
        std::vector<float> mv(W * H * 2, 0.0f);
        for (uint32_t y = 0; y < H; ++y)
            for (uint32_t x = 0; x < W; ++x)
            {
                float base = (x < W / 2) ? 0.25f : 0.75f; // sharp vertical edge at W/2
                raw[y * W + x] = { base, base * 0.9f, base * 0.8f, 1.0f };
            }
        dev.UploadTexture(rawTex.Get(), PackHalf4(raw).data(), 8, W, H);
        dev.UploadTexture(depthTex.Get(), depth.data(), 4, W, H);
        dev.UploadTexture(mvTex.Get(), mv.data(), 8, W, H);

        ID3D12Resource* outTex = nullptr;
        double freshErrSq = 0.0, reconErrSq = 0.0;
        for (uint32_t f = 0; f < 16; ++f)
        {
            for (uint32_t y = 0; y < H; ++y)
                for (uint32_t x = 0; x < W; ++x)
                {
                    float trueEdit = (x < W / 2) ? 0.08f : -0.06f;
                    float nr = 0.10f * HashNoise(x, y, f, 0);
                    float ng = 0.10f * HashNoise(x, y, f, 1);
                    float nb = 0.10f * HashNoise(x, y, f, 2);
                    const auto& b = raw[y * W + x];
                    fresh[y * W + x] = { b.r + trueEdit + nr, b.g + trueEdit + ng, b.b + trueEdit + nb, 1.0f };
                }
            dev.UploadTexture(freshTex.Get(), PackHalf4(fresh).data(), 8, W, H);
            dev.Begin();
            auto in = makeBaseInputs(1.0 + f * (1.0 / 60.0), f == 0);
            outTex = engine.Execute(in);
            dev.Flush();
            engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
        }
        Check(outTex != nullptr, "ReconstructV2 executed cleanly");
        auto rb = dev.ReadbackHalf4(outTex, W, H);
        int count = 0;
        for (uint32_t y = 6; y < H - 6; ++y)
            for (uint32_t x = 6; x < W - 6; ++x)
            {
                if (x == W / 2 - 1 || x == W / 2) continue;
                float trueEdit = (x < W / 2) ? 0.08f : -0.06f;
                const auto& b = raw[y * W + x];
                const auto& fr = fresh[y * W + x];
                const auto& rc = rb[y * W + x];
                float fe = ((fr.r - (b.r + trueEdit)) * (fr.r - (b.r + trueEdit)) +
                            (fr.g - (b.g + trueEdit)) * (fr.g - (b.g + trueEdit)) +
                            (fr.b - (b.b + trueEdit)) * (fr.b - (b.b + trueEdit))) / 3.0f;
                float re = ((rc.r - (b.r + trueEdit)) * (rc.r - (b.r + trueEdit)) +
                            (rc.g - (b.g + trueEdit)) * (rc.g - (b.g + trueEdit)) +
                            (rc.b - (b.b + trueEdit)) * (rc.b - (b.b + trueEdit))) / 3.0f;
                freshErrSq += fe; reconErrSq += re; ++count;
            }
        double freshRms = std::sqrt(freshErrSq / count);
        double reconRms = std::sqrt(reconErrSq / count);
        double ratio = reconRms / freshRms;
        // Check sharp edge preservation at x = W/2 - 1 vs x = W/2
        float leftY = rb[32 * W + (W / 2 - 1)].r;
        float rightY = rb[32 * W + (W / 2)].r;
        float edgeGap = rightY - leftY; // expected ~ (0.75 - 0.06) - (0.25 + 0.08) = 0.36
        std::printf("  Fresh noise RMS=%.5f -> Recon RMS=%.5f (%.1f%% reduction), edgeGap=%.4f (expected ~0.36)\n",
                    freshRms, reconRms, (1.0 - ratio) * 100.0, edgeGap);
        Check(ratio < 0.22, "Generative boiling noise reduced by >78%");
        Check(edgeGap > 0.31f && edgeGap < 0.41f, "Sharp raw edge + edit boundary preserved with zero cross-edge bleed");
    }

    // --- Test 2: NR Detail-Jumping Suppression (1-Frame Glitch Drop) ---
    {
        std::printf("\n[Test 2] NR Detail-Jumping Suppression (1-frame Glitch)\n");
        DlssNr::ReconstructV2::Engine engine;
        std::vector<Float4> raw(W * H, { 0.4f, 0.4f, 0.4f, 1.0f }), fresh(W * H);
        std::vector<float> depth(W * H, 0.5f), mv(W * H * 2, 0.0f);
        dev.UploadTexture(rawTex.Get(), PackHalf4(raw).data(), 8, W, H);
        dev.UploadTexture(depthTex.Get(), depth.data(), 4, W, H);
        dev.UploadTexture(mvTex.Get(), mv.data(), 8, W, H);

        ID3D12Resource* outTex = nullptr;
        for (uint32_t f = 0; f < 10; ++f)
        {
            bool glitchFrame = (f == 9);
            float edit = glitchFrame ? 0.0f : 0.16f;
            for (auto& px : fresh) px = { 0.4f + edit, 0.4f + edit, 0.4f + edit, 1.0f };
            dev.UploadTexture(freshTex.Get(), PackHalf4(fresh).data(), 8, W, H);
            dev.Begin();
            auto in = makeBaseInputs(10.0 + f * (1.0 / 60.0), f == 0);
            in.spatialStrength = 0.0f;
            outTex = engine.Execute(in);
            dev.Flush();
            engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
        }
        auto rb = dev.ReadbackHalf4(outTex, W, H);
        float retainedEdit = rb[32 * W + 32].r - 0.4f;
        std::printf("  Glitch frame freshEdit=0.000 -> reconEdit=%.4f (retained %.1f%% of stable +0.160 detail)\n",
                    retainedEdit, (retainedEdit / 0.16f) * 100.0f);
        Check(retainedEdit > 0.12f, "Single-frame NR detail drop retains >75% of stable detail");
    }

    // --- Test 3: Dual-History Anti-Lag on Genuine Lighting Shift ---
    {
        std::printf("\n[Test 3] Dual-History Anti-Lag on Genuine Sustained Lighting Change\n");
        DlssNr::ReconstructV2::Engine engine;
        std::vector<Float4> raw(W * H, { 0.45f, 0.45f, 0.45f, 1.0f }), fresh(W * H);
        std::vector<float> depth(W * H, 0.5f), mv(W * H * 2, 0.0f);
        dev.UploadTexture(rawTex.Get(), PackHalf4(raw).data(), 8, W, H);
        dev.UploadTexture(depthTex.Get(), depth.data(), 4, W, H);
        dev.UploadTexture(mvTex.Get(), mv.data(), 8, W, H);

        ID3D12Resource* outTex = nullptr;
        for (uint32_t f = 0; f < 18; ++f)
        {
            float edit = (f < 10) ? 0.18f : -0.12f;
            for (auto& px : fresh) px = { 0.45f + edit, 0.45f + edit, 0.45f + edit, 1.0f };
            dev.UploadTexture(freshTex.Get(), PackHalf4(fresh).data(), 8, W, H);
            dev.Begin();
            auto in = makeBaseInputs(20.0 + f * (1.0 / 60.0), f == 0);
            in.spatialStrength = 0.0f;
            in.response = 0.85f;
            outTex = engine.Execute(in);
            dev.Flush();
            engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
        }
        auto rb = dev.ReadbackHalf4(outTex, W, H);
        float adaptedEdit = rb[32 * W + 32].r - 0.45f;
        std::printf("  8 frames after genuine shift (+0.18 -> -0.12): reconEdit=%.4f\n", adaptedEdit);
        Check(std::fabs(adaptedEdit - (-0.12f)) < 0.035f, "Anti-lag converges rapidly on genuine sustained change");
    }

    // --- Test 4: Disocclusion Zero-Ghosting (Foreground Moves Away) ---
    {
        std::printf("\n[Test 4] Disocclusion Zero-Ghosting\n");
        DlssNr::ReconstructV2::Engine engine;
        std::vector<Float4> raw(W * H), fresh(W * H);
        std::vector<float> depth(W * H), mv(W * H * 2, 0.0f);
        ID3D12Resource* outTex = nullptr;
        for (uint32_t f = 0; f < 6; ++f)
        {
            bool fgPresent = (f < 5);
            for (uint32_t y = 0; y < H; ++y)
                for (uint32_t x = 0; x < W; ++x)
                {
                    bool inBox = fgPresent && x >= 20 && x < 44 && y >= 20 && y < 44;
                    depth[y * W + x] = inBox ? 0.90f : 0.20f;
                    raw[y * W + x] = inBox ? Float4{ 0.8f, 0.2f, 0.2f, 1.0f } : Float4{ 0.3f, 0.5f, 0.3f, 1.0f };
                    float edit = inBox ? 0.25f : -0.05f;
                    fresh[y * W + x] = { raw[y * W + x].r + edit, raw[y * W + x].g + edit, raw[y * W + x].b + edit, 1.0f };
                }
            dev.UploadTexture(rawTex.Get(), PackHalf4(raw).data(), 8, W, H);
            dev.UploadTexture(freshTex.Get(), PackHalf4(fresh).data(), 8, W, H);
            dev.UploadTexture(depthTex.Get(), depth.data(), 4, W, H);
            dev.UploadTexture(mvTex.Get(), mv.data(), 8, W, H);
            dev.Begin();
            auto in = makeBaseInputs(30.0 + f * (1.0 / 60.0), f == 0);
            outTex = engine.Execute(in);
            dev.Flush();
            engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
        }
        auto rb = dev.ReadbackHalf4(outTex, W, H);
        float disoccErr = std::fabs(rb[32 * W + 32].r - (0.3f - 0.05f));
        std::printf("  Disoccluded background pixel error=%.5f (expected < 0.01)\n", disoccErr);
        Check(disoccErr < 0.01f, "Zero foreground ghosting on disoccluded background");
    }

    // --- Test 5: Sloped Depth Plane Moving Camera + Noise Reduction ---
    {
        std::printf("\n[Test 5] Sloped Depth Plane Under Panning Motion\n");
        DlssNr::ReconstructV2::Engine engine;
        std::vector<Float4> raw(W * H), fresh(W * H);
        std::vector<float> depth(W * H), mv(W * H * 2);
        ID3D12Resource* outTex = nullptr;
        const float shiftPerFrame = 1.5f; // subpixel panning!
        for (uint32_t f = 0; f < 12; ++f)
        {
            for (uint32_t y = 0; y < H; ++y)
                for (uint32_t x = 0; x < W; ++x)
                {
                    float worldX = static_cast<float>(x) + f * shiftPerFrame;
                    float z = 0.25f + 0.35f * (static_cast<float>(x) / W); // sloped plane
                    depth[y * W + x] = z;
                    // Moving world texture
                    float tex = 0.45f + 0.12f * std::sin(worldX * 0.35f);
                    raw[y * W + x] = { tex, tex, tex, 1.0f };
                    float trueEdit = 0.07f * std::cos(worldX * 0.35f);
                    float noise = 0.09f * HashNoise(x, y, f, 0);
                    fresh[y * W + x] = { tex + trueEdit + noise, tex + trueEdit + noise, tex + trueEdit + noise, 1.0f };
                    // prev = curr + mv => prevX = x + shiftPerFrame? Wait: at frame f, worldX = x + f*shift.
                    // At frame f-1, same worldX was at x_prev = worldX - (f-1)*shift = x + shiftPerFrame!
                    mv[(y * W + x) * 2 + 0] = shiftPerFrame;
                    mv[(y * W + x) * 2 + 1] = 0.0f;
                }
            dev.UploadTexture(rawTex.Get(), PackHalf4(raw).data(), 8, W, H);
            dev.UploadTexture(freshTex.Get(), PackHalf4(fresh).data(), 8, W, H);
            dev.UploadTexture(depthTex.Get(), depth.data(), 4, W, H);
            dev.UploadTexture(mvTex.Get(), mv.data(), 8, W, H);
            dev.Begin();
            auto in = makeBaseInputs(40.0 + f * (1.0 / 60.0), f == 0);
            outTex = engine.Execute(in);
            dev.Flush();
            engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
        }
        auto rb = dev.ReadbackHalf4(outTex, W, H);
        double freshSq = 0.0, reconSq = 0.0;
        int cnt = 0;
        for (uint32_t y = 10; y < H - 10; ++y)
            for (uint32_t x = 10; x < W - 24; ++x)
            {
                float worldX = static_cast<float>(x) + 11.0f * shiftPerFrame;
                float tex = 0.45f + 0.12f * std::sin(worldX * 0.35f);
                float trueVal = tex + 0.07f * std::cos(worldX * 0.35f);
                float fe = fresh[y * W + x].r - trueVal;
                float re = rb[y * W + x].r - trueVal;
                freshSq += fe * fe; reconSq += re * re; ++cnt;
            }
        double fRms = std::sqrt(freshSq / cnt), rRms = std::sqrt(reconSq / cnt);
        std::printf("  Moving sloped plane: freshRMS=%.5f -> reconRMS=%.5f (%.1f%% reduction)\n",
                    fRms, rRms, (1.0 - rRms / fRms) * 100.0);
        Check(rRms / fRms < 0.38, "Moving sloped depth plane maintains temporal lock & reduces noise >62%");
    }

    // --- Test 6: FinishedPicture Static 2D HUD Over Fast-Moving 3D Scene ---
    {
        std::printf("\n[Test 6] FinishedPicture Static HUD Protection Over Moving 3D Scene\n");
        DlssNr::ReconstructV2::Engine engine;
        std::vector<Float4> raw(W * H), fresh(W * H);
        std::vector<float> depth(W * H, 0.5f), mv(W * H * 2);
        ID3D12Resource* outTex = nullptr;
        for (uint32_t f = 0; f < 8; ++f)
        {
            for (uint32_t y = 0; y < H; ++y)
                for (uint32_t x = 0; x < W; ++x)
                {
                    bool hud = (x >= 24 && x < 40 && y >= 24 && y < 40);
                    float bg = 0.25f;
                    raw[y * W + x] = hud ? Float4{ 0.95f, 0.90f, 0.15f, 1.0f } : Float4{ bg, bg, bg, 1.0f };
                    float edit = hud ? 0.0f : 0.20f; // NR edits background heavily, doesn't edit HUD
                    fresh[y * W + x] = { raw[y * W + x].r + edit, raw[y * W + x].g + edit, raw[y * W + x].b + edit, 1.0f };
                    // 3D scene motion moves 10 px/frame right underneath the static HUD!
                    mv[(y * W + x) * 2 + 0] = 10.0f;
                    mv[(y * W + x) * 2 + 1] = 0.0f;
                }
            dev.UploadTexture(rawTex.Get(), PackHalf4(raw).data(), 8, W, H);
            dev.UploadTexture(freshTex.Get(), PackHalf4(fresh).data(), 8, W, H);
            dev.UploadTexture(depthTex.Get(), depth.data(), 4, W, H);
            dev.UploadTexture(mvTex.Get(), mv.data(), 8, W, H);
            dev.Begin();
            auto in = makeBaseInputs(50.0 + f * (1.0 / 60.0), f == 0);
            in.isFinishedPicture = true;
            outTex = engine.Execute(in);
            dev.Flush();
            engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
        }
        auto rb = dev.ReadbackHalf4(outTex, W, H);
        float maxHudErr = 0.0f;
        for (uint32_t y = 25; y < 39; ++y)
            for (uint32_t x = 25; x < 39; ++x)
                maxHudErr = std::max(maxHudErr, std::fabs(rb[y * W + x].r - 0.95f));
        std::printf("  Max static HUD error under 10px/frame 3D motion=%.5f\n", maxHudErr);
        Check(maxHudErr < 0.01f, "Zero HUD ghosting on FinishedPicture under rapid 3D motion");
    }

    {
        constexpr float edit = .0625f;
        std::vector<Float4> proxy(W * H), answer(W * H);
        std::vector<float> depth(W * H, .5f), motion(W * H * 2, 0.f);
        dev.UploadTexture(depthTex.Get(), depth.data(), 4, W, H);
        dev.UploadTexture(mvTex.Get(), motion.data(), 8, W, H);
        for (const float correction : {0.f, edit})
        {
            DlssNr::ReconstructV2::Engine engine;
            DlssNr::ReconstructV2::Engine alternatives[4];
            std::function<void()> late, stale;
            unsigned scheduled = 0;
            alternatives[0].RequestPrewarm(dev.device.Get(), [&](auto job) { stale = job; return true; });
            alternatives[0].CancelPrewarm();
            stale();
            const auto complete = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            auto prewarm = [&](auto job) {
                ++scheduled;
                return DlssNr::CpuJobs::Submit([job, complete]() noexcept { job(); SetEvent(complete); });
            };
            if (!complete) { Check(false, "prewarm test event creation"); return; }
            alternatives[0].RequestPrewarm(dev.device.Get(), prewarm);
            alternatives[0].RequestPrewarm(dev.device.Get(), prewarm);
            if (WaitForSingleObject(complete, 10000) != WAIT_OBJECT_0)
            { Check(false, "prewarm worker did not finish"); return; }
            CloseHandle(complete);
            Check(scheduled == 1 && !alternatives[0].HasAllocatedTextures(), "one pipeline warmup without frame textures");
            alternatives[1].RequestPrewarm(dev.device.Get(), [&](auto job) { late = job; return true; });
            alternatives[2].RequestPrewarm(dev.device.Get(), [](auto) { return false; });
            if (otherDevice)
                alternatives[3].RequestPrewarm(otherDevice, [](auto job) { job(); return true; });
            for (unsigned frame = 0; frame < 2; ++frame)
            {
                for (unsigned row = 0; row < H; ++row)
                    for (unsigned col = 0; col < W; ++col)
                    {
                        const auto index = row * W + col;
                        const float texture = (col + row + frame) % 2 ? .375f : .3125f;
                        proxy[index] = {texture, texture - .0625f, texture + .0625f, .75f};
                        answer[index] = {texture + correction, texture - .0625f + correction,
                            texture + .0625f + correction, .75f};
                    }
                dev.UploadTexture(rawTex.Get(), PackHalf4(proxy).data(), 8, W, H);
                dev.UploadTexture(freshTex.Get(), PackHalf4(answer).data(), 8, W, H);
                dev.Begin();
                auto in = makeBaseInputs(51.0 + frame / 60.0, frame == 0);
                in.isFinishedPicture = true;
                in.spatialStrength = 1.f;
                in.colorTolerance = .5f;
                auto* reconstructed = engine.Execute(in);
                const auto status = engine.Status();
                dev.Flush();
                engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
                Check(reconstructed && status.active && status.historyValid == (frame != 0),
                    "FinishedPicture V2 records both fresh and submitted-history paths");
                if (!reconstructed) continue;
                const auto pixels = dev.ReadbackHalf4(reconstructed, W, H);
                const char* paths[] = {"prewarmed", "sync-not-ready", "sync-after-failure", "cold"};
                for (unsigned variant = 0; variant < (otherDevice ? 4u : 3u); ++variant)
                {
                    auto& alternate = alternatives[variant];
                    dev.Begin();
                    auto* other = alternate.Execute(in);
                    const auto otherStatus = alternate.Status();
                    dev.Flush();
                    alternate.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
                    Check(other && otherStatus.active && otherStatus.spatialPasses == status.spatialPasses &&
                          otherStatus.historyValid == status.historyValid, "prewarm preserves first frame and submitted history");
                    Check(alternate.Startup().ordinal == 1 && std::strcmp(alternate.Startup().path, paths[variant]) == 0,
                          "first-use pipeline path matches actual adoption or fallback");
                    if (other)
                    {
                        const auto comparison = dev.ReadbackHalf4(other, W, H);
                        Check(comparison.size() == W * H && comparison.size() == pixels.size() &&
                              std::equal(comparison.begin(), comparison.end(), pixels.begin(), [](const auto& lhs, const auto& rhs) {
                                  return lhs.r == rhs.r && lhs.g == rhs.g && lhs.b == rhs.b && lhs.a == rhs.a;
                              }), "prewarm and synchronous paths have identical RGBA pixels");
                    }
                }
                if (frame == 0 && late) late();
                float maxError = 0;
                bool alpha = true;
                for (size_t index = 0; index < pixels.size(); ++index)
                {
                    const auto& actual = pixels[index];
                    const auto& expected = answer[index];
                    if (!std::isfinite(actual.r) || !std::isfinite(actual.g) || !std::isfinite(actual.b))
                    {
                        maxError = 1.f;
                        break;
                    }
                    maxError = std::max({maxError, std::abs(actual.r - expected.r),
                        std::abs(actual.g - expected.g), std::abs(actual.b - expected.b)});
                    alpha &= actual.a == expected.a;
                }
                Check(maxError <= .0005f && alpha, correction == 0.f
                    ? "V2 zero NR edit preserves the current proxy, not the inverted prior pixels"
                    : "V2 retains the same-frame proxy and a stable nonzero NR residual");
            }
        }
    }

    // --- Test 7: Broad Illumination Flicker + No-Depth Fallback + Reset ---
    {
        std::printf("\n[Test 7] Broad Illumination Flicker Suppression & No-Depth / Reset\n");
        DlssNr::ReconstructV2::Engine engine;
        std::vector<Float4> raw(W * H, { 0.5f, 0.5f, 0.5f, 1.0f }), fresh(W * H);
        std::vector<float> mv(W * H * 2, 0.0f);
        dev.UploadTexture(rawTex.Get(), PackHalf4(raw).data(), 8, W, H);
        dev.UploadTexture(mvTex.Get(), mv.data(), 8, W, H);

        ID3D12Resource* outTex = nullptr;
        float prevVal = 0.0f;
        double deltaSqSum = 0.0;
        int samples = 0;
        for (uint32_t f = 0; f < 20; ++f)
        {
            float pulse = (f & 1u) ? 0.08f : -0.08f; // 0.16 peak-to-peak alternating lighting flicker!
            for (auto& px : fresh) px = { 0.5f + pulse, 0.5f + pulse, 0.5f + pulse, 1.0f };
            dev.UploadTexture(freshTex.Get(), PackHalf4(fresh).data(), 8, W, H);
            dev.Begin();
            auto in = makeBaseInputs(60.0 + f * (1.0 / 60.0), f == 0);
            in.depth = nullptr; // also exercises no-depth fallback!
            in.depthWidth = in.depthHeight = 0;
            outTex = engine.Execute(in);
            dev.Flush();
            engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
            if (f >= 12)
            {
                auto rb = dev.ReadbackHalf4(outTex, W, H);
                float cur = rb[32 * W + 32].r;
                if (f > 12) { double d = cur - prevVal; deltaSqSum += d * d; ++samples; }
                prevVal = cur;
            }
        }
        double flickerRms = std::sqrt(deltaSqSum / samples);
        std::printf("  Alternating 0.160 flicker -> recon frame-to-frame RMS=%.5f (%.1f%% reduction)\n",
                    flickerRms, (1.0 - flickerRms / 0.16) * 100.0);
        Check(flickerRms < 0.025, "Broad alternating illumination flicker reduced by >84% (with no-depth fallback)");

        // Verify Reset immediately drops history
        for (auto& px : fresh) px = { 0.5f + 0.25f, 0.5f + 0.25f, 0.5f + 0.25f, 1.0f };
        dev.UploadTexture(freshTex.Get(), PackHalf4(fresh).data(), 8, W, H);
        dev.Begin();
        auto in = makeBaseInputs(61.0, true);
        in.depth = nullptr; in.depthWidth = in.depthHeight = 0;
        outTex = engine.Execute(in);
        dev.Flush();
        engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
        auto rb = dev.ReadbackHalf4(outTex, W, H);
        Check(std::fabs(rb[32 * W + 32].r - 0.75f) < 0.005f, "Reset flag cleanly discards stale history");
    }

    // ------------------------------------------------------------------------
    // Test 8: Recorded-but-discarded command list (OnReset) never becomes history
    // ------------------------------------------------------------------------
    {
        DlssNr::ReconstructV2::Engine engine;
        std::vector<Float4> steady(W * H, { 0.20f, 0.20f, 0.20f, 1.0f });
        std::vector<Float4> bright(W * H, { 0.95f, 0.95f, 0.95f, 1.0f });
        std::vector<float> d(W * H, 0.5f);
        std::vector<float> mv(W * H * 2, 0.0f);
        dev.UploadTexture(depthTex.Get(), d.data(), 4, W, H);
        dev.UploadTexture(mvTex.Get(), mv.data(), 8, W, H);

        // Publish frame 0 with 0.20
        dev.UploadTexture(rawTex.Get(), PackHalf4(steady).data(), 8, W, H);
        dev.UploadTexture(freshTex.Get(), PackHalf4(steady).data(), 8, W, H);
        dev.Begin();
        auto in0 = makeBaseInputs(70.0, true);
        in0.spatialStrength = 0.0f;
        in0.historySeconds = 0.5f;
        in0.response = 0.2f;
        ID3D12Resource* out0 = engine.Execute(in0);
        dev.Flush();
        engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
        Check(out0 != nullptr, "Test 8 initial frame executes and publishes");

        // Record frame 1 with 0.95f, then discard the command list via OnReset WITHOUT queue submission
        dev.UploadTexture(rawTex.Get(), PackHalf4(bright).data(), 8, W, H);
        dev.UploadTexture(freshTex.Get(), PackHalf4(bright).data(), 8, W, H);
        dev.Begin();
        auto inDiscard = makeBaseInputs(70.0 + (1.0 / 60.0), false);
        inDiscard.spatialStrength = 0.0f;
        inDiscard.historySeconds = 0.5f;
        inDiscard.response = 0.2f;
        ID3D12Resource* outDiscard = engine.Execute(inDiscard);
        dev.cmd->Close();
        engine.OnReset(dev.cmd.Get());
        Check(outDiscard != nullptr, "Discarded frame recorded before OnReset (not submitted)");

        // Render frame 2 with 0.20f; if discarded 0.95f had leaked into history, output would lift far above 0.20f
        dev.UploadTexture(rawTex.Get(), PackHalf4(steady).data(), 8, W, H);
        dev.UploadTexture(freshTex.Get(), PackHalf4(steady).data(), 8, W, H);
        dev.Begin();
        auto in2 = makeBaseInputs(70.0 + (2.0 / 60.0), false);
        in2.spatialStrength = 0.0f;
        in2.historySeconds = 0.5f;
        in2.response = 0.2f;
        ID3D12Resource* out2 = engine.Execute(in2);
        dev.Flush();
        engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
        auto rb2 = dev.ReadbackHalf4(out2, W, H);
        Check(std::fabs(rb2[32 * W + 32].r - 0.20f) < 0.005f,
              "Discarded command list via OnReset never pollutes published history");
    }

    // ------------------------------------------------------------------------
    // Test 9: Submitting on wrong command queue never publishes history
    // ------------------------------------------------------------------------
    {
        DlssNr::ReconstructV2::Engine engine;
        Microsoft::WRL::ComPtr<ID3D12CommandQueue> wrongQueue;
        D3D12_COMMAND_QUEUE_DESC qd {};
        qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        if (FAILED(dev.device->CreateCommandQueue(&qd, IID_PPV_ARGS(&wrongQueue))))
        {
            Check(false, "Create secondary command queue for Test 9");
        }
        else
        {
            std::vector<Float4> steady(W * H, { 0.25f, 0.25f, 0.25f, 1.0f });
            std::vector<Float4> spike(W * H, { 0.90f, 0.90f, 0.90f, 1.0f });
            std::vector<float> d(W * H, 0.5f);
            std::vector<float> mv(W * H * 2, 0.0f);
            dev.UploadTexture(depthTex.Get(), d.data(), 4, W, H);
            dev.UploadTexture(mvTex.Get(), mv.data(), 8, W, H);

            dev.UploadTexture(rawTex.Get(), PackHalf4(steady).data(), 8, W, H);
            dev.UploadTexture(freshTex.Get(), PackHalf4(steady).data(), 8, W, H);
            dev.Begin();
            auto in0 = makeBaseInputs(80.0, true);
            in0.spatialStrength = 0.0f;
            in0.historySeconds = 0.5f;
            in0.response = 0.2f;
            engine.Execute(in0);
            dev.Flush();
            engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());

            // Execute spike with expectedQueue = dev.queue, but report OnSubmitted on wrongQueue
            dev.UploadTexture(rawTex.Get(), PackHalf4(spike).data(), 8, W, H);
            dev.UploadTexture(freshTex.Get(), PackHalf4(spike).data(), 8, W, H);
            dev.Begin();
            auto inWrong = makeBaseInputs(80.0 + (1.0 / 60.0), false);
            inWrong.spatialStrength = 0.0f;
            inWrong.historySeconds = 0.5f;
            inWrong.response = 0.2f;
            engine.Execute(inWrong);
            dev.Flush();
            engine.OnSubmitted(wrongQueue.Get(), dev.cmd.Get());
            engine.OnReset(dev.cmd.Get());

            // Next frame with 0.25 must not contain 0.90
            dev.UploadTexture(rawTex.Get(), PackHalf4(steady).data(), 8, W, H);
            dev.UploadTexture(freshTex.Get(), PackHalf4(steady).data(), 8, W, H);
            dev.Begin();
            auto in2 = makeBaseInputs(80.0 + (2.0 / 60.0), false);
            in2.spatialStrength = 0.0f;
            in2.historySeconds = 0.5f;
            in2.response = 0.2f;
            ID3D12Resource* out2 = engine.Execute(in2);
            dev.Flush();
            engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
            auto rb2 = dev.ReadbackHalf4(out2, W, H);
            Check(std::fabs(rb2[32 * W + 32].r - 0.25f) < 0.005f,
                  "Wrong-queue OnSubmitted does not publish pending history");
        }
    }

    // ------------------------------------------------------------------------
    // Test 10: Real V2 rejection reason map, live hudThreshold slider & focus
    // ------------------------------------------------------------------------
    {
        DlssNr::ReconstructV2::Engine engine;
        auto makeHudScene = [&](float hudVal)
        {
            std::vector<Float4> img(W * H, { 0.20f, 0.20f, 0.20f, 1.0f });
            for (uint32_t y = 28; y <= 36; ++y)
                for (uint32_t x = 28; x <= 36; ++x)
                    img[y * W + x] = { hudVal, hudVal, hudVal, 1.0f };
            return img;
        };

        std::vector<float> d(W * H, 0.5f);
        std::vector<float> mv(W * H * 2, 0.0f);
        for (uint32_t i = 0; i < W * H; ++i)
            mv[i * 2 + 0] = -6.0f;

        auto scene0 = PackHalf4(makeHudScene(0.85f));
        dev.UploadTexture(rawTex.Get(), scene0.data(), 8, W, H);
        dev.UploadTexture(freshTex.Get(), scene0.data(), 8, W, H);
        dev.UploadTexture(depthTex.Get(), d.data(), 4, W, H);
        dev.UploadTexture(mvTex.Get(), mv.data(), 8, W, H);

        for (int f = 0; f < 3; ++f)
        {
            dev.Begin();
            auto in = makeBaseInputs(90.0 + f * (1.0 / 60.0), f == 0);
            in.isFinishedPicture = true;
            engine.Execute(in);
            dev.Flush();
            engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
        }

        // Frame 3: reasonMode = 2, hudThreshold = 0.025 -> HUD at (30,32) = WhyHud, bg at (16,32) = WhyCatmullRom/Accepted
        dev.Begin();
        auto inF3 = makeBaseInputs(90.0 + 3.0 / 60.0, false);
        inF3.isFinishedPicture = true;
        inF3.reasonMode = 2u;
        inF3.reasonOpacity = 1.0f;
        inF3.hudThreshold = 0.025f;
        ID3D12Resource* outF3 = engine.Execute(inF3);
        dev.Flush();
        engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
        auto rbF3 = dev.ReadbackHalf4(outF3, W, H);
        Float4 hudF3 = rbF3[32 * W + 30];
        Float4 bgF3  = rbF3[32 * W + 16];
        Check(hudF3.r > 0.90f && hudF3.g > 0.70f && hudF3.b < 0.25f && bgF3.r < 0.20f && bgF3.g > 0.85f,
              "V2 reason map classifies static HUD as WhyHud and moving bg as CatmullRom/Accepted");

        // Frame 4: HUD raw shifts by 0.015 with hudThreshold = 0.005 -> switches to WhyRawColor
        auto scene4 = PackHalf4(makeHudScene(0.865f));
        dev.UploadTexture(rawTex.Get(), scene4.data(), 8, W, H);
        dev.UploadTexture(freshTex.Get(), scene4.data(), 8, W, H);
        dev.Begin();
        auto inF4 = makeBaseInputs(90.0 + 4.0 / 60.0, false);
        inF4.isFinishedPicture = true;
        inF4.reasonMode = 2u;
        inF4.reasonOpacity = 1.0f;
        inF4.hudThreshold = 0.005f;
        ID3D12Resource* outF4 = engine.Execute(inF4);
        dev.Flush();
        engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
        auto rbF4 = dev.ReadbackHalf4(outF4, W, H);
        Float4 hudF4 = rbF4[32 * W + 30];
        Check(hudF4.r < 0.10f && hudF4.g > 0.80f && hudF4.b > 0.80f,
              "Lowering live hudThreshold below raw delta switches HUD pixel to WhyRawColor");

        // Frame 5: HUD raw shifts by 0.015 again with hudThreshold = 0.050 -> switches back to WhyHud
        auto scene5 = PackHalf4(makeHudScene(0.880f));
        dev.UploadTexture(rawTex.Get(), scene5.data(), 8, W, H);
        dev.UploadTexture(freshTex.Get(), scene5.data(), 8, W, H);
        dev.Begin();
        auto inF5 = makeBaseInputs(90.0 + 5.0 / 60.0, false);
        inF5.isFinishedPicture = true;
        inF5.reasonMode = 2u;
        inF5.reasonOpacity = 1.0f;
        inF5.hudThreshold = 0.050f;
        ID3D12Resource* outF5 = engine.Execute(inF5);
        dev.Flush();
        engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
        auto rbF5 = dev.ReadbackHalf4(outF5, W, H);
        Float4 hudF5 = rbF5[32 * W + 30];
        Check(hudF5.r > 0.90f && hudF5.g > 0.70f && hudF5.b < 0.25f,
              "Raising live hudThreshold slider restores WhyHud classification");

        // Frame 6: reasonFocus = 6 isolates WhyHud and masks background to black
        dev.Begin();
        auto inF6 = makeBaseInputs(90.0 + 6.0 / 60.0, false);
        inF6.isFinishedPicture = true;
        inF6.reasonMode = 2u;
        inF6.reasonFocus = 6u;
        inF6.reasonOpacity = 1.0f;
        inF6.hudThreshold = 0.050f;
        ID3D12Resource* outF6 = engine.Execute(inF6);
        dev.Flush();
        engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
        auto rbF6 = dev.ReadbackHalf4(outF6, W, H);
        Float4 hudF6 = rbF6[32 * W + 30];
        Float4 bgF6  = rbF6[32 * W + 16];
        Check(hudF6.r > 0.90f && bgF6.r < 0.02f && bgF6.g < 0.02f && bgF6.b < 0.02f,
              "reasonFocus isolates WhyHud and masks non-matching pixels");

        // Frame 7: reasonMode = 0 returns normal scene radiance
        dev.Begin();
        auto inNormal = makeBaseInputs(90.0 + 7.0 / 60.0, false);
        inNormal.isFinishedPicture = true;
        inNormal.reasonMode = 0u;
        ID3D12Resource* outNormal = engine.Execute(inNormal);
        dev.Flush();
        engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
        auto rbNormal = dev.ReadbackHalf4(outNormal, W, H);
        Check(std::fabs(rbNormal[32 * W + 16].r - 0.20f) < 0.01f && std::fabs(rbNormal[32 * W + 16].g - 0.20f) < 0.01f,
              "Disabling reasonMode restores normal reconstructed color");
    }

    // ------------------------------------------------------------------------
    // Test 11: ReleaseTextures frees working VRAM on disable and lazy reasonMap
    // ------------------------------------------------------------------------
    {
        DlssNr::ReconstructV2::Engine engine;
        int parkCount = 0;
        auto parkFn = [&](ID3D12Resource*& res)
        {
            if (res) { ++parkCount; res->Release(); res = nullptr; }
        };

        std::vector<Float4> steady(W * H, { 0.30f, 0.30f, 0.30f, 1.0f });
        std::vector<float> d(W * H, 0.5f);
        std::vector<float> mv(W * H * 2, 0.0f);
        dev.UploadTexture(rawTex.Get(), PackHalf4(steady).data(), 8, W, H);
        dev.UploadTexture(freshTex.Get(), PackHalf4(steady).data(), 8, W, H);
        dev.UploadTexture(depthTex.Get(), d.data(), 4, W, H);
        dev.UploadTexture(mvTex.Get(), mv.data(), 8, W, H);

        // Run normally (reasonMode = 0)
        dev.Begin();
        auto in0 = makeBaseInputs(100.0, true);
        engine.Execute(in0, nullptr, parkFn);
        dev.Flush();
        engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
        Check(engine.HasAllocatedTextures(), "Working textures allocated after active Execute");

        // Enable reason overlay for 1 frame (allocates lazy reasonMap_), then turn off (lazy free)
        dev.Begin();
        auto inReason = makeBaseInputs(100.0 + 1.0 / 60.0, false);
        inReason.reasonMode = 1u;
        engine.Execute(inReason, nullptr, parkFn);
        dev.Flush();
        engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());

        int parksBeforeLazyFree = parkCount;
        dev.Begin();
        auto inReasonOff = makeBaseInputs(100.0 + 2.0 / 60.0, false);
        inReasonOff.reasonMode = 0u;
        engine.Execute(inReasonOff, nullptr, parkFn);
        dev.Flush();
        engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
        Check(parkCount > parksBeforeLazyFree, "Disabling reasonMode lazily frees reasonMap_");

        // Disable V2 -> ReleaseTextures frees all working textures via ParkFn
        int parksBeforeDisable = parkCount;
        engine.ReleaseTextures(parkFn);
        Check(!engine.HasAllocatedTextures() && !engine.Status().historyValid && parkCount >= parksBeforeDisable + 5,
              "ReleaseTextures frees working textures and clears historyValid");

        // Re-enable cleanly works
        dev.Begin();
        auto inReenable = makeBaseInputs(101.0, false);
        ID3D12Resource* outRe = engine.Execute(inReenable, nullptr, parkFn);
        dev.Flush();
        engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
        auto rbRe = dev.ReadbackHalf4(outRe, W, H);
        Check(engine.HasAllocatedTextures() && std::fabs(rbRe[32 * W + 32].r - 0.30f) < 0.01f,
              "Re-enabling after ReleaseTextures allocates cleanly and outputs expected color");

        engine.ReleaseTextures(parkFn);
    }

    // ------------------------------------------------------------------------
    // Test 12: Overlapping unsubmitted command lists A & B (B-then-A & B-then-Reset-A)
    // ------------------------------------------------------------------------
    {
        DlssNr::ReconstructV2::Engine engine;
        Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocA, allocB;
        Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> cmdA, cmdB;
        const bool okCmds =
            SUCCEEDED(dev.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocA))) &&
            SUCCEEDED(dev.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocB))) &&
            SUCCEEDED(dev.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocA.Get(), nullptr, IID_PPV_ARGS(&cmdA))) &&
            SUCCEEDED(dev.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocB.Get(), nullptr, IID_PPV_ARGS(&cmdB)));
        if (!okCmds)
        {
            Check(false, "Create secondary command lists A/B for Test 12");
        }
        else
        {
            cmdA->Close();
            cmdB->Close();

            auto submitAndWait = [&](ID3D12GraphicsCommandList* list)
            {
                ID3D12CommandList* lists[] = { list };
                dev.queue->ExecuteCommandLists(1, lists);
                ++dev.fenceVal;
                dev.queue->Signal(dev.fence.Get(), dev.fenceVal);
                if (dev.fence->GetCompletedValue() < dev.fenceVal)
                {
                    dev.fence->SetEventOnCompletion(dev.fenceVal, dev.fenceEvent);
                    WaitForSingleObject(dev.fenceEvent, INFINITE);
                }
            };

            auto freshTexA = dev.CreateTex2D(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT);
            auto freshTexB = dev.CreateTex2D(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT);
            std::vector<Float4> steady(W * H, { 0.20f, 0.20f, 0.20f, 1.0f });
            std::vector<Float4> brightA(W * H, { 0.90f, 0.90f, 0.90f, 1.0f });
            std::vector<Float4> midB(W * H, { 0.50f, 0.50f, 0.50f, 1.0f });
            std::vector<float> d(W * H, 0.5f);
            std::vector<float> mv(W * H * 2, 0.0f);
            dev.UploadTexture(rawTex.Get(), PackHalf4(steady).data(), 8, W, H);
            dev.UploadTexture(freshTex.Get(), PackHalf4(steady).data(), 8, W, H);
            dev.UploadTexture(freshTexA.Get(), PackHalf4(brightA).data(), 8, W, H);
            dev.UploadTexture(freshTexB.Get(), PackHalf4(midB).data(), 8, W, H);
            dev.UploadTexture(depthTex.Get(), d.data(), 4, W, H);
            dev.UploadTexture(mvTex.Get(), mv.data(), 8, W, H);

            // Subcase A: Seed 0.20, record A (0.90), record B (blocked), submit B then A
            allocA->Reset();
            cmdA->Reset(allocA.Get(), nullptr);
            auto inSeed = makeBaseInputs(110.0, true);
            inSeed.cmdList = cmdA.Get();
            inSeed.realCmdList = cmdA.Get();
            inSeed.spatialStrength = 0.0f;
            inSeed.historySeconds = 0.5f;
            inSeed.response = 0.0f;
            engine.Execute(inSeed);
            cmdA->Close();
            submitAndWait(cmdA.Get());
            engine.OnSubmitted(dev.queue.Get(), cmdA.Get());

            allocA->Reset();
            cmdA->Reset(allocA.Get(), nullptr);
            auto inA = makeBaseInputs(110.0 + 1.0 / 60.0, true);
            inA.cmdList = cmdA.Get();
            inA.realCmdList = cmdA.Get();
            inA.freshAnswer = freshTexA.Get();
            inA.spatialStrength = 0.0f;
            inA.historySeconds = 0.5f;
            inA.response = 0.0f;
            ID3D12Resource* outA = engine.Execute(inA);
            cmdA->Close();

            allocB->Reset();
            cmdB->Reset(allocB.Get(), nullptr);
            auto inB = makeBaseInputs(110.0 + 2.0 / 60.0, true);
            inB.cmdList = cmdB.Get();
            inB.realCmdList = cmdB.Get();
            inB.freshAnswer = freshTexB.Get();
            inB.spatialStrength = 0.0f;
            ID3D12Resource* outB = engine.Execute(inB);
            const auto statusB = engine.Status();
            cmdB->Close();
            Check(outA != nullptr && outB == nullptr && std::string(statusB.reason) == "pending-submission-active",
                  "Second overlapping unsubmitted command list B preserves raw NR and leaves A pending");

            // Submit B first (must not overwrite A), then submit A
            submitAndWait(cmdB.Get());
            engine.OnSubmitted(dev.queue.Get(), cmdB.Get());
            submitAndWait(cmdA.Get());
            engine.OnSubmitted(dev.queue.Get(), cmdA.Get());

            allocA->Reset();
            cmdA->Reset(allocA.Get(), nullptr);
            auto inCheckA = makeBaseInputs(110.0 + 3.0 / 60.0, false);
            inCheckA.cmdList = cmdA.Get();
            inCheckA.realCmdList = cmdA.Get();
            inCheckA.spatialStrength = 0.0f;
            inCheckA.historySeconds = 0.5f;
            inCheckA.response = 0.0f;
            ID3D12Resource* outAfterBA = engine.Execute(inCheckA);
            cmdA->Close();
            submitAndWait(cmdA.Get());
            engine.OnSubmitted(dev.queue.Get(), cmdA.Get());
            auto rbBA = dev.ReadbackHalf4(outAfterBA, W, H);
            Check(rbBA[32 * W + 32].r > 0.45f,
                  "Submitting B then A still publishes A's intact 0.90 history without B contamination");

            // Subcase B: Re-seed 0.20, record A (0.90), block B, submit B then OnReset(A)
            allocA->Reset();
            cmdA->Reset(allocA.Get(), nullptr);
            auto inSeed2 = makeBaseInputs(111.0, true);
            inSeed2.cmdList = cmdA.Get();
            inSeed2.realCmdList = cmdA.Get();
            inSeed2.spatialStrength = 0.0f;
            inSeed2.historySeconds = 0.5f;
            inSeed2.response = 0.0f;
            engine.Execute(inSeed2);
            cmdA->Close();
            submitAndWait(cmdA.Get());
            engine.OnSubmitted(dev.queue.Get(), cmdA.Get());

            allocA->Reset();
            cmdA->Reset(allocA.Get(), nullptr);
            auto inA2 = makeBaseInputs(111.0 + 1.0 / 60.0, true);
            inA2.cmdList = cmdA.Get();
            inA2.realCmdList = cmdA.Get();
            inA2.freshAnswer = freshTexA.Get();
            inA2.spatialStrength = 0.0f;
            ID3D12Resource* outA2 = engine.Execute(inA2);
            cmdA->Close();

            allocB->Reset();
            cmdB->Reset(allocB.Get(), nullptr);
            auto inB2 = makeBaseInputs(111.0 + 2.0 / 60.0, true);
            inB2.cmdList = cmdB.Get();
            inB2.realCmdList = cmdB.Get();
            inB2.freshAnswer = freshTexB.Get();
            ID3D12Resource* outB2 = engine.Execute(inB2);
            cmdB->Close();
            Check(outA2 != nullptr && outB2 == nullptr,
                  "Subcase B holds A pending and refuses overlapping B");

            submitAndWait(cmdB.Get());
            engine.OnSubmitted(dev.queue.Get(), cmdB.Get());
            engine.OnReset(cmdA.Get()); // A discarded without submission

            allocA->Reset();
            cmdA->Reset(allocA.Get(), nullptr);
            auto inCheckClean = makeBaseInputs(111.0 + 3.0 / 60.0, false);
            inCheckClean.cmdList = cmdA.Get();
            inCheckClean.realCmdList = cmdA.Get();
            inCheckClean.spatialStrength = 0.0f;
            inCheckClean.historySeconds = 0.5f;
            inCheckClean.response = 0.0f;
            ID3D12Resource* outClean = engine.Execute(inCheckClean);
            cmdA->Close();
            submitAndWait(cmdA.Get());
            engine.OnSubmitted(dev.queue.Get(), cmdA.Get());
            auto rbClean = dev.ReadbackHalf4(outClean, W, H);
            Check(std::fabs(rbClean[32 * W + 32].r - 0.20f) < 0.005f,
                  "Submitting B then discarding A via OnReset leaks neither A nor B into history");

            for (bool submitInvalidated : {false, true})
            {
                allocA->Reset();
                cmdA->Reset(allocA.Get(), nullptr);
                inA.timestampSeconds = submitInvalidated ? 113.0 : 112.0;
                Check(engine.Execute(inA) != nullptr, "A records before an incomplete model frame");
                cmdA->Close();
                engine.ResetHistory();
                allocB->Reset();
                cmdB->Reset(allocB.Get(), nullptr);
                inB.reset = false;
                inB.timestampSeconds = inA.timestampSeconds + 1.0 / 60.0;
                Check(!engine.Execute(inB) && std::string(engine.Status().reason) == "pending-submission-active",
                      "invalidation preserves the pending writer's slot");
                cmdB->Close();
                submitAndWait(cmdB.Get());
                engine.OnSubmitted(dev.queue.Get(), cmdB.Get());
                if (submitInvalidated) {
                    submitAndWait(cmdA.Get());
                    engine.OnSubmitted(dev.queue.Get(), cmdA.Get());
                } else {
                    cmdA->Reset(allocA.Get(), nullptr);
                    engine.OnReset(cmdA.Get());
                    cmdA->Close();
                }
                allocB->Reset();
                cmdB->Reset(allocB.Get(), nullptr);
                Check(engine.Execute(inB) && !engine.Status().historyValid,
                      "late submit or reset of invalidated A permits a fresh seed only");
                cmdB->Close();
                submitAndWait(cmdB.Get());
                engine.OnSubmitted(dev.queue.Get(), cmdB.Get());
            }
        }
    }

    // ------------------------------------------------------------------------
    // Test 13: All remaining V2 threshold sliders measurably alter GPU behavior
    // ------------------------------------------------------------------------
    {
        auto isDepthReason  = [](const Float4& c) { return c.r > 0.90f && c.g > 0.40f && c.g < 0.62f && c.b < 0.10f; };
        auto isRawReason    = [](const Float4& c) { return c.r < 0.10f && c.g > 0.80f && c.b > 0.80f; };
        auto isMotionJump   = [](const Float4& c) { return c.r > 0.85f && c.g < 0.10f && c.b > 0.65f; };
        auto isAntiLag      = [](const Float4& c) { return c.r > 0.90f && c.g > 0.85f && c.b < 0.10f; };
        auto isCatmullRom   = [](const Float4& c) { return c.r < 0.05f && c.g > 0.95f && c.b > 0.65f; };
        auto isAccepted     = [](const Float4& c) { return c.r > 0.08f && c.r < 0.20f && c.g > 0.85f && c.b < 0.45f; };
        auto isSettled      = [&](const Float4& c) { return isCatmullRom(c) || isAccepted(c); };

        // 13a. depthSlopeScale: sloped depth plane triggers WhyDepth at 0.0, unlocks at 6.0
        {
            DlssNr::ReconstructV2::Engine engine;
            std::vector<Float4> img(W * H, { 0.25f, 0.25f, 0.25f, 1.0f });
            std::vector<float> d(W * H);
            std::vector<float> mv(W * H * 2, 0.0f);
            for (uint32_t y = 0; y < H; ++y)
                for (uint32_t x = 0; x < W; ++x)
                {
                    d[y * W + x] = 0.30f + static_cast<float>(x) * 0.006f;
                    mv[(y * W + x) * 2 + 0] = -2.0f;
                }
            dev.UploadTexture(rawTex.Get(), PackHalf4(img).data(), 8, W, H);
            dev.UploadTexture(freshTex.Get(), PackHalf4(img).data(), 8, W, H);
            dev.UploadTexture(depthTex.Get(), d.data(), 4, W, H);
            dev.UploadTexture(mvTex.Get(), mv.data(), 8, W, H);

            dev.Begin();
            auto in0 = makeBaseInputs(120.0, true);
            engine.Execute(in0);
            dev.Flush();
            engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());

            dev.Begin();
            auto inStrict = makeBaseInputs(120.0 + 1.0 / 60.0, false);
            inStrict.depthTolerance = 0.006f;
            inStrict.depthSlopeScale = 0.0f;
            inStrict.reasonMode = 2u;
            inStrict.reasonOpacity = 1.0f;
            ID3D12Resource* outStrict = engine.Execute(inStrict);
            dev.Flush();
            engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
            auto rbStrict = dev.ReadbackHalf4(outStrict, W, H);

            dev.Begin();
            auto inRelax = makeBaseInputs(120.0 + 2.0 / 60.0, false);
            inRelax.depthTolerance = 0.006f;
            inRelax.depthSlopeScale = 6.0f;
            inRelax.reasonMode = 2u;
            inRelax.reasonOpacity = 1.0f;
            ID3D12Resource* outRelax = engine.Execute(inRelax);
            dev.Flush();
            engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
            auto rbRelax = dev.ReadbackHalf4(outRelax, W, H);

            Check(isDepthReason(rbStrict[32 * W + 32]) && isSettled(rbRelax[32 * W + 32]),
                  "depthSlopeScale slider toggles sloped-plane WhyDepth vs settled lock");
        }

        // 13b. contrastScale: high-contrast raw edge accepts moderate shift when allowance is raised
        {
            DlssNr::ReconstructV2::Engine engine;
            auto makeEdge = [&](float rightVal)
            {
                std::vector<Float4> img(W * H, { 0.10f, 0.10f, 0.10f, 1.0f });
                for (uint32_t y = 0; y < H; ++y)
                    for (uint32_t x = 32; x < W; ++x)
                        img[y * W + x] = { rightVal, rightVal, rightVal, 1.0f };
                return img;
            };
            std::vector<float> d(W * H, 0.5f);
            std::vector<float> mv(W * H * 2, 0.0f);
            dev.UploadTexture(depthTex.Get(), d.data(), 4, W, H);
            dev.UploadTexture(mvTex.Get(), mv.data(), 8, W, H);

            auto img0 = PackHalf4(makeEdge(0.60f));
            dev.UploadTexture(rawTex.Get(), img0.data(), 8, W, H);
            dev.UploadTexture(freshTex.Get(), img0.data(), 8, W, H);
            dev.Begin();
            auto in0 = makeBaseInputs(130.0, true);
            engine.Execute(in0);
            dev.Flush();
            engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());

            auto img1 = PackHalf4(makeEdge(0.69f));
            dev.UploadTexture(rawTex.Get(), img1.data(), 8, W, H);
            dev.UploadTexture(freshTex.Get(), img1.data(), 8, W, H);
            dev.Begin();
            auto inLow = makeBaseInputs(130.0 + 1.0 / 60.0, false);
            inLow.colorTolerance = 0.05f;
            inLow.contrastScale = 0.0f;
            inLow.reasonMode = 2u;
            inLow.reasonOpacity = 1.0f;
            ID3D12Resource* outLow = engine.Execute(inLow);
            dev.Flush();
            engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
            auto rbLow = dev.ReadbackHalf4(outLow, W, H);

            // Restore img1 so frame 2 sees raw shift relative to published img0? No, publish img0 again first
            dev.UploadTexture(rawTex.Get(), img0.data(), 8, W, H);
            dev.UploadTexture(freshTex.Get(), img0.data(), 8, W, H);
            dev.Begin();
            auto inReset = makeBaseInputs(130.0 + 2.0 / 60.0, true);
            engine.Execute(inReset);
            dev.Flush();
            engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());

            dev.UploadTexture(rawTex.Get(), img1.data(), 8, W, H);
            dev.UploadTexture(freshTex.Get(), img1.data(), 8, W, H);
            dev.Begin();
            auto inHigh = makeBaseInputs(130.0 + 3.0 / 60.0, false);
            inHigh.colorTolerance = 0.05f;
            inHigh.contrastScale = 3.5f;
            inHigh.reasonMode = 2u;
            inHigh.reasonOpacity = 1.0f;
            ID3D12Resource* outHigh = engine.Execute(inHigh);
            dev.Flush();
            engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
            auto rbHigh = dev.ReadbackHalf4(outHigh, W, H);

            Check(isRawReason(rbLow[32 * W + 32]) && isAccepted(rbHigh[32 * W + 32]),
                  "contrastScale slider toggles edge-adjacent WhyRawColor vs WhyAccepted");
        }

        // 13c. motionJumpScale & depthEdgeFloor
        {
            DlssNr::ReconstructV2::Engine engine;
            std::vector<Float4> img(W * H, { 0.30f, 0.30f, 0.30f, 1.0f });
            std::vector<float> d(W * H, 0.50f);
            std::vector<float> mvStatic(W * H * 2, 0.0f);
            std::vector<float> mvJump(W * H * 2, 0.0f);
            for (uint32_t i = 0; i < W * H; ++i)
                mvJump[i * 2 + 0] = -8.0f;

            dev.UploadTexture(rawTex.Get(), PackHalf4(img).data(), 8, W, H);
            dev.UploadTexture(freshTex.Get(), PackHalf4(img).data(), 8, W, H);
            dev.UploadTexture(depthTex.Get(), d.data(), 4, W, H);
            dev.UploadTexture(mvTex.Get(), mvStatic.data(), 8, W, H);
            dev.Begin();
            auto in0 = makeBaseInputs(140.0, true);
            engine.Execute(in0);
            dev.Flush();
            engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());

            dev.UploadTexture(mvTex.Get(), mvJump.data(), 8, W, H);
            dev.Begin();
            auto inJumpLow = makeBaseInputs(140.0 + 1.0 / 60.0, false);
            inJumpLow.motionTolerance = 4.0f;
            inJumpLow.motionJumpScale = 0.0f;
            inJumpLow.reasonMode = 2u;
            inJumpLow.reasonOpacity = 1.0f;
            ID3D12Resource* outJumpLow = engine.Execute(inJumpLow);
            dev.Flush();
            auto rbJumpLow = dev.ReadbackHalf4(outJumpLow, W, H);
            // Do NOT submit inJumpLow so next frame still reads static prevMv = 0 cleanly!
            engine.OnReset(dev.cmd.Get());

            dev.Begin();
            auto inJumpHigh = makeBaseInputs(140.0 + 1.0 / 60.0, false);
            inJumpHigh.motionTolerance = 4.0f;
            inJumpHigh.motionJumpScale = 1.0f;
            inJumpHigh.reasonMode = 2u;
            inJumpHigh.reasonOpacity = 1.0f;
            ID3D12Resource* outJumpHigh = engine.Execute(inJumpHigh);
            dev.Flush();
            engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
            auto rbJumpHigh = dev.ReadbackHalf4(outJumpHigh, W, H);
            Check(isMotionJump(rbJumpLow[32 * W + 32]) && isSettled(rbJumpHigh[32 * W + 32]),
                  "motionJumpScale slider toggles WhyMotionJump vs settled lock");

            // depthEdgeFloor: seed steady mv=(-2,0), place foreground step at x=33 with z=0.52 (relDiff=0.0385) and mv=-8
            std::vector<float> mvBg(W * H * 2, 0.0f);
            for (uint32_t i = 0; i < W * H; ++i)
                mvBg[i * 2 + 0] = -2.0f;
            dev.UploadTexture(depthTex.Get(), d.data(), 4, W, H);
            dev.UploadTexture(mvTex.Get(), mvBg.data(), 8, W, H);
            dev.Begin();
            auto inSeedFg = makeBaseInputs(141.0, true);
            engine.Execute(inSeedFg);
            dev.Flush();
            engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());

            std::vector<float> dFg = d;
            std::vector<float> mvFg = mvBg;
            for (uint32_t y = 0; y < H; ++y)
                for (uint32_t x = 33; x < W; ++x)
                {
                    dFg[y * W + x] = 0.52f;
                    mvFg[(y * W + x) * 2 + 0] = -8.0f;
                }
            dev.UploadTexture(depthTex.Get(), dFg.data(), 4, W, H);
            dev.UploadTexture(mvTex.Get(), mvFg.data(), 8, W, H);

            dev.Begin();
            auto inDilate = makeBaseInputs(141.0 + 1.0 / 60.0, false);
            inDilate.motionTolerance = 2.0f;
            inDilate.motionJumpScale = 0.0f;
            inDilate.depthEdgeFloor = 0.010f;
            inDilate.reasonMode = 2u;
            inDilate.reasonOpacity = 1.0f;
            ID3D12Resource* outDilate = engine.Execute(inDilate);
            dev.Flush();
            auto rbDilate = dev.ReadbackHalf4(outDilate, W, H);
            engine.OnReset(dev.cmd.Get());

            dev.Begin();
            auto inNoDilate = makeBaseInputs(141.0 + 1.0 / 60.0, false);
            inNoDilate.motionTolerance = 2.0f;
            inNoDilate.motionJumpScale = 0.0f;
            inNoDilate.depthEdgeFloor = 0.10f;
            inNoDilate.reasonMode = 2u;
            inNoDilate.reasonOpacity = 1.0f;
            ID3D12Resource* outNoDilate = engine.Execute(inNoDilate);
            dev.Flush();
            engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
            auto rbNoDilate = dev.ReadbackHalf4(outNoDilate, W, H);
            Check(isMotionJump(rbDilate[32 * W + 32]) && isSettled(rbNoDilate[32 * W + 32]),
                  "depthEdgeFloor slider controls foreground MV dilation across silhouette boundary");
        }

        // 13d. catmullTrust, antiLagGain, and fireflyClamp
        {
            DlssNr::ReconstructV2::Engine engine;
            std::vector<Float4> img(W * H, { 0.30f, 0.30f, 0.30f, 1.0f });
            std::vector<float> d(W * H, 0.50f);
            std::vector<float> mv(W * H * 2, 0.0f);
            // Subpixel motion ensures 4 bilinear taps -> triggers 5-tap Catmull-Rom upgrade when crTrust < 1.0
            for (uint32_t i = 0; i < W * H; ++i)
            {
                mv[i * 2 + 0] = -2.3f;
                mv[i * 2 + 1] = -0.3f;
            }
            dev.UploadTexture(rawTex.Get(), PackHalf4(img).data(), 8, W, H);
            dev.UploadTexture(freshTex.Get(), PackHalf4(img).data(), 8, W, H);
            dev.UploadTexture(depthTex.Get(), d.data(), 4, W, H);
            dev.UploadTexture(mvTex.Get(), mv.data(), 8, W, H);

            for (int f = 0; f < 4; ++f)
            {
                dev.Begin();
                auto in = makeBaseInputs(150.0 + f * (1.0 / 60.0), f == 0);
                engine.Execute(in);
                dev.Flush();
                engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
            }

            dev.Begin();
            auto inCrOn = makeBaseInputs(150.0 + 4.0 / 60.0, false);
            inCrOn.catmullTrust = 0.75f;
            inCrOn.reasonMode = 2u;
            inCrOn.reasonOpacity = 1.0f;
            ID3D12Resource* outCrOn = engine.Execute(inCrOn);
            dev.Flush();
            auto rbCrOn = dev.ReadbackHalf4(outCrOn, W, H);
            engine.OnReset(dev.cmd.Get());

            dev.Begin();
            auto inCrOff = makeBaseInputs(150.0 + 4.0 / 60.0, false);
            inCrOff.catmullTrust = 1.00f;
            inCrOff.reasonMode = 2u;
            inCrOff.reasonOpacity = 1.0f;
            ID3D12Resource* outCrOff = engine.Execute(inCrOff);
            dev.Flush();
            engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
            auto rbCrOff = dev.ReadbackHalf4(outCrOff, W, H);
            Check(isCatmullRom(rbCrOn[32 * W + 32]) && isAccepted(rbCrOff[32 * W + 32]),
                  "catmullTrust slider toggles WhyCatmullRom vs WhyAccepted");

            // antiLagGain: 2 frames of +0.25 residual shift under response=0.80, noiseFloor=0.05 (continuous timestamps!)
            std::vector<Float4> shifted(W * H, { 0.55f, 0.55f, 0.55f, 1.0f });
            dev.UploadTexture(freshTex.Get(), PackHalf4(shifted).data(), 8, W, H);
            dev.Begin();
            auto inShift1 = makeBaseInputs(150.0 + 5.0 / 60.0, false);
            inShift1.spatialStrength = 0.0f;
            inShift1.response = 0.80f;
            inShift1.noiseFloor = 0.05f;
            engine.Execute(inShift1);
            dev.Flush();
            engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());

            dev.Begin();
            auto inLagTight = makeBaseInputs(150.0 + 6.0 / 60.0, false);
            inLagTight.spatialStrength = 0.0f;
            inLagTight.response = 0.80f;
            inLagTight.noiseFloor = 0.05f;
            inLagTight.antiLagGain = 0.25f;
            inLagTight.reasonMode = 2u;
            inLagTight.reasonOpacity = 1.0f;
            ID3D12Resource* outLagTight = engine.Execute(inLagTight);
            dev.Flush();
            auto rbLagTight = dev.ReadbackHalf4(outLagTight, W, H);
            engine.OnReset(dev.cmd.Get());

            dev.Begin();
            auto inLagWide = makeBaseInputs(150.0 + 6.0 / 60.0, false);
            inLagWide.spatialStrength = 0.0f;
            inLagWide.response = 0.80f;
            inLagWide.noiseFloor = 0.05f;
            inLagWide.antiLagGain = 3.00f;
            inLagWide.reasonMode = 2u;
            inLagWide.reasonOpacity = 1.0f;
            ID3D12Resource* outLagWide = engine.Execute(inLagWide);
            dev.Flush();
            engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
            auto rbLagWide = dev.ReadbackHalf4(outLagWide, W, H);
            Check(isAntiLag(rbLagTight[32 * W + 32]) && isSettled(rbLagWide[32 * W + 32]),
                  "antiLagGain slider toggles WhyAntiLag vs settled history");

            // fireflyClamp: isolated +2.00 spike on single frame with 1 light spatial pass (spatialStrength=0.35)
            std::vector<Float4> rawBase(W * H, { 0.20f, 0.20f, 0.20f, 1.0f });
            std::vector<Float4> freshSpike(W * H, { 0.20f, 0.20f, 0.20f, 1.0f });
            freshSpike[32 * W + 32] = { 2.20f, 2.20f, 2.20f, 1.0f };
            std::vector<float> mvZero(W * H * 2, 0.0f);
            dev.UploadTexture(rawTex.Get(), PackHalf4(rawBase).data(), 8, W, H);
            dev.UploadTexture(freshTex.Get(), PackHalf4(freshSpike).data(), 8, W, H);
            dev.UploadTexture(mvTex.Get(), mvZero.data(), 8, W, H);

            dev.Begin();
            auto inFfTight = makeBaseInputs(152.0, true);
            inFfTight.spatialStrength = 0.35f;
            inFfTight.fireflyClamp = 1.0f;
            ID3D12Resource* outFfTight = engine.Execute(inFfTight);
            dev.Flush();
            auto rbFfTight = dev.ReadbackHalf4(outFfTight, W, H);
            engine.OnReset(dev.cmd.Get());

            dev.Begin();
            auto inFfLoose = makeBaseInputs(152.0, true);
            inFfLoose.spatialStrength = 0.35f;
            inFfLoose.fireflyClamp = 8.0f;
            ID3D12Resource* outFfLoose = engine.Execute(inFfLoose);
            dev.Flush();
            engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
            auto rbFfLoose = dev.ReadbackHalf4(outFfLoose, W, H);
            Check(rbFfLoose[32 * W + 32].r - rbFfTight[32 * W + 32].r > 0.05f,
                  "fireflyClamp slider controls isolated spike suppression magnitude");

            // sourceSerial continuity: consecutive sourceSerial=100->101 reuses history;
            // skipped sourceSerial=103 MUST reset history even within temporal maxGap.
            {
                dev.Begin();
                auto inS1 = makeBaseInputs(200.0, true);
                inS1.sourceSerial = 100;
                Check(engine.Execute(inS1) != nullptr, "serial 100 seed executes");
                Check(!engine.Status().historyValid, "serial 100 initial seed has historyValid=false");
                dev.Flush();
                engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());

                dev.Begin();
                auto inS2 = makeBaseInputs(200.0 + 1.0 / 60.0, false);
                inS2.sourceSerial = 101;
                Check(engine.Execute(inS2) != nullptr, "serial 101 consecutive frame executes");
                Check(engine.Status().historyValid, "serial 100->101 consecutive frame locks V2 history");
                dev.Flush();
                engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());

                dev.Begin();
                auto inGap = makeBaseInputs(200.0 + 2.0 / 60.0, false);
                inGap.sourceSerial = 103; // skipped 102
                Check(engine.Execute(inGap) != nullptr, "serial 103 skipped frame executes");
                Check(!engine.Status().historyValid, "skipped sourceSerial (101->103) rejects stale V2 history");
                dev.Flush();
                engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());

                dev.Begin();
                auto inS4 = makeBaseInputs(200.0 + 3.0 / 60.0, false);
                inS4.sourceSerial = 104;
                Check(engine.Execute(inS4) != nullptr, "serial 104 consecutive frame executes");
                Check(engine.Status().historyValid, "consecutive sourceSerial after gap (103->104) re-establishes V2 history");
                dev.Flush();
                engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
            }

            // Smooth flat background with disappearing residual halo under motion vs static:
            // static still boosts tauSlow cleanly, whereas active motion sheds the halo much faster.
            {
                auto measureSmoothHaloShed = [&](float mvXpx) -> float
                {
                    DlssNr::ReconstructV2::Engine haloEngine;
                    std::vector<Float4> flatRaw(W * H, { 0.40f, 0.40f, 0.40f, 1.0f });
                    std::vector<Float4> flatHalo(W * H, { 0.425f, 0.425f, 0.425f, 1.0f }); // +0.025 halo on smooth wall
                    std::vector<float> flatZ(W * H, 0.5f);
                    std::vector<float> flatMv(W * H * 2, 0.0f);
                    for (uint32_t i = 0; i < W * H; ++i)
                        flatMv[i * 2 + 0] = mvXpx;
                    dev.UploadTexture(rawTex.Get(), PackHalf4(flatRaw).data(), 8, W, H);
                    dev.UploadTexture(depthTex.Get(), flatZ.data(), 4, W, H);
                    dev.UploadTexture(mvTex.Get(), flatMv.data(), 8, W, H);

                    // Build up 16 frames of settled +0.025 halo on smooth flat background
                    dev.UploadTexture(freshTex.Get(), PackHalf4(flatHalo).data(), 8, W, H);
                    for (uint32_t f = 0; f < 16; ++f)
                    {
                        dev.Begin();
                        auto in = makeBaseInputs(300.0 + f * (1.0 / 24.0), f == 0); // ~42 ms like 24->144 FG
                        in.isFinishedPicture = true;
                        in.strength = 1.0f;
                        in.historySeconds = 0.25f;
                        in.depthTolerance = 0.247f;
                        in.colorTolerance = 0.228f;
                        in.motionTolerance = 35.32f;
                        haloEngine.Execute(in);
                        dev.Flush();
                        haloEngine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
                    }

                    // Drop fresh NR halo back to 0.0 (hair moved away from this smooth wall pixel)
                    dev.UploadTexture(freshTex.Get(), PackHalf4(flatRaw).data(), 8, W, H);
                    ID3D12Resource* out = nullptr;
                    for (uint32_t f = 16; f < 22; ++f)
                    {
                        dev.Begin();
                        auto in = makeBaseInputs(300.0 + f * (1.0 / 24.0), false);
                        in.isFinishedPicture = true;
                        in.strength = 1.0f;
                        in.historySeconds = 0.25f;
                        in.depthTolerance = 0.247f;
                        in.colorTolerance = 0.228f;
                        in.motionTolerance = 35.32f;
                        out = haloEngine.Execute(in);
                        dev.Flush();
                        haloEngine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
                    }
                    auto rb = dev.ReadbackHalf4(out, W, H);
                    return rb[32 * W + 32].r - 0.40f;
                };

                const float staticLeftover = measureSmoothHaloShed(0.0f);
                const float movingLeftover = measureSmoothHaloShed(4.0f);
                std::printf("  Smooth halo leftover after 6 frames: static=%.5f moving=%.5f\n",
                            staticLeftover, movingLeftover);
                Check(movingLeftover < staticLeftover * 0.65f && movingLeftover < 0.008f,
                      "Active motion sheds smooth-wall residual halos noticeably faster than static flat surfaces");
            }

            // -----------------------------------------------------------------
            // Test 9: Multi-Frame Jittered Sub-Resolution JBU Reconstruction
            // Verifies Pass 0 (CSDownsampleJittered + canonical jitter MV delta)
            // and full-resolution JBU sub-pixel residual accumulation at 50% (25% pixels)
            // preserving sharp edges without cross-edge bleed and suppressing boiling noise.
            // -----------------------------------------------------------------
            std::printf("\n[Test 9] Multi-Frame Jittered Sub-Res (50%% / 25%% px) JBU Reconstruction\n");
            {
                constexpr uint32_t kReconW = 128, kReconH = 128;
                constexpr uint32_t kModelW = 64,  kModelH = 64; // Ultra4x (25% model pixels)
                DlssNr::ReconstructV2::Engine mfEngine;
                DlssNr::MultiFrame::PhaseTracker mfTracker;

                auto mfRawTex   = dev.CreateTex2D(kReconW, kReconH, DXGI_FORMAT_R16G16B16A16_FLOAT);
                auto mfAnsTex   = dev.CreateTex2D(kModelW, kModelH, DXGI_FORMAT_R16G16B16A16_FLOAT);
                auto mfDepthTex = dev.CreateTex2D(kReconW, kReconH, DXGI_FORMAT_R32_FLOAT);
                auto mfMvTex    = dev.CreateTex2D(kReconW, kReconH, DXGI_FORMAT_R16G16_FLOAT);

                std::vector<Float4> reconRaw(kReconW * kReconH);
                std::vector<float> reconDepth(kReconW * kReconH, 0.5f);
                std::vector<uint16_t> reconMv(kReconW * kReconH * 2, FloatToHalf(0.0f));
                for (uint32_t y = 0; y < kReconH; ++y)
                {
                    for (uint32_t x = 0; x < kReconW; ++x)
                    {
                        // Sharp vertical edge at x = 64: dark left (0.20), bright right (0.70)
                        const float v = (x < 64) ? 0.20f : 0.70f;
                        reconRaw[y * kReconW + x] = { v, v, v, 1.0f };
                        reconDepth[y * kReconW + x] = (x < 64) ? 0.30f : 0.80f;
                    }
                }
                const auto packedRaw = PackHalf4(reconRaw);
                dev.UploadTexture(mfRawTex.Get(), packedRaw.data(), 8, kReconW, kReconH);
                dev.UploadTexture(mfDepthTex.Get(), reconDepth.data(), 4, kReconW, kReconH);
                dev.UploadTexture(mfMvTex.Get(), reconMv.data(), 4, kReconW, kReconH);

                ID3D12Resource* lastOut = nullptr;
                float lastFreshRms = 0.0f;
                bool mvDeltaVerified = false;

                for (uint32_t f = 0; f < 16; ++f)
                {
                    DlssNr::MultiFrame::PolicyInputs pin {};
                    pin.reconstructionEnabled = true;
                    pin.requestedMode = DlssNr::MultiFrame::Mode::Ultra4x;
                    pin.reconWidth = kReconW;
                    pin.reconHeight = kReconH;
                    pin.contractHash = 0x55AA1234ull;
                    const auto plan = mfTracker.Plan(pin);

                    DlssNr::ReconstructV2::DownsampleInputs din {};
                    din.device = dev.device.Get();
                    din.cmdList = dev.cmd.Get();
                    din.reconRawProxy = mfRawTex.Get();
                    din.motion = mfMvTex.Get();
                    din.modelProxyFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
                    din.workWidth = kReconW;
                    din.workHeight = kReconH;
                    din.modelWidth = plan.modelWidth;
                    din.modelHeight = plan.modelHeight;
                    din.motionWidth = kReconW;
                    din.motionHeight = kReconH;
                    din.mvToUvX = 1.0f / static_cast<float>(kReconW);
                    din.mvToUvY = 1.0f / static_cast<float>(kReconH);
                    din.modelJitterX = plan.jitter.x;
                    din.modelJitterY = plan.jitter.y;
                    din.modelMvDeltaX = plan.modelMvDelta.x;
                    din.modelMvDeltaY = plan.modelMvDelta.y;
                    din.passthroughColor = true;

                    dev.Begin();
                    const auto down = mfEngine.PrepareJitteredModelInput(din);
                    dev.Flush();
                    Check(down.modelProxy != nullptr && down.modelMotion != nullptr,
                          "PrepareJitteredModelInput succeeds for sub-res multi-frame");
                    if (!down.modelProxy || !down.modelMotion) break;

                    // Verify Pass 0's jitter-compensated model motion on frame 1 (j1 - j0 = +0.50, +0.50).
                    if (f == 1)
                    {
                        // Readback RG16F via scratch buffer:
                        const UINT rowPitch = ((kModelW * 4u) + 255u) & ~255u;
                        auto rbBuf = dev.CreateBuffer(static_cast<UINT64>(rowPitch) * kModelH,
                                                      D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
                        dev.Begin();
                        D3D12_RESOURCE_BARRIER b {};
                        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                        b.Transition = { down.modelMotion, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                         D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                                         D3D12_RESOURCE_STATE_COPY_SOURCE };
                        dev.cmd->ResourceBarrier(1, &b);
                        D3D12_TEXTURE_COPY_LOCATION srcLoc { down.modelMotion, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, { 0 } };
                        D3D12_TEXTURE_COPY_LOCATION dstLoc { rbBuf.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {} };
                        dstLoc.PlacedFootprint.Footprint = { DXGI_FORMAT_R16G16_FLOAT, kModelW, kModelH, 1, rowPitch };
                        dev.cmd->CopyTextureRegion(&dstLoc, 0, 0, 0, &srcLoc, nullptr);
                        std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
                        dev.cmd->ResourceBarrier(1, &b);
                        dev.Flush();

                        uint8_t* mapped = nullptr;
                        D3D12_RANGE range { 0, static_cast<SIZE_T>(rowPitch) * kModelH };
                        rbBuf->Map(0, &range, reinterpret_cast<void**>(&mapped));
                        const uint16_t* row = reinterpret_cast<const uint16_t*>(mapped + 32u * rowPitch);
                        const float mvX = HalfToFloat(row[32 * 2 + 0]);
                        const float mvY = HalfToFloat(row[32 * 2 + 1]);
                        D3D12_RANGE noWrite {};
                        rbBuf->Unmap(0, &noWrite);
                        mvDeltaVerified = std::abs(mvX - 0.50f) < 0.01f && std::abs(mvY - 0.50f) < 0.01f;
                    }

                    // Synthesize low-res NR model answer from down.modelProxy:
                    // Left half (raw < 0.45): stable +0.12 edit + boiling noise; Right half: 0.0 edit.
                    auto modelRaw = dev.ReadbackHalf4(down.modelProxy, kModelW, kModelH);
                    std::vector<Float4> modelAns(kModelW * kModelH);
                    double sqNoise = 0.0;
                    int noiseCnt = 0;
                    for (uint32_t y = 0; y < kModelH; ++y)
                    {
                        for (uint32_t x = 0; x < kModelW; ++x)
                        {
                            const Float4& mr = modelRaw[y * kModelW + x];
                            float edit = 0.0f;
                            if (mr.r < 0.45f)
                            {
                                const float n = 0.08f * HashNoise(x, y, f, 0);
                                edit = 0.12f + n;
                                if (x >= 6 && x < 26 && y >= 6 && y < 58)
                                {
                                    sqNoise += n * n;
                                    ++noiseCnt;
                                }
                            }
                            modelAns[y * kModelW + x] = { mr.r + edit, mr.g + edit, mr.b + edit, 1.0f };
                        }
                    }
                    lastFreshRms = noiseCnt > 0 ? static_cast<float>(std::sqrt(sqNoise / noiseCnt)) : 0.0f;
                    const auto packedAns = PackHalf4(modelAns);
                    dev.UploadTexture(mfAnsTex.Get(), packedAns.data(), 8, kModelW, kModelH);

                    DlssNr::ReconstructV2::Inputs rin {};
                    rin.device = dev.device.Get();
                    rin.cmdList = dev.cmd.Get();
                    rin.realCmdList = dev.cmd.Get();
                    rin.expectedQueue = dev.queue.Get();
                    rin.rawProxy = mfRawTex.Get();
                    rin.freshAnswer = mfAnsTex.Get();
                    rin.modelRawProxy = down.modelProxy;
                    rin.depth = mfDepthTex.Get();
                    rin.motion = mfMvTex.Get();
                    rin.workWidth = kReconW;
                    rin.workHeight = kReconH;
                    rin.modelWidth = kModelW;
                    rin.modelHeight = kModelH;
                    rin.modelJitterX = plan.jitter.x;
                    rin.modelJitterY = plan.jitter.y;
                    rin.depthWidth = kReconW;
                    rin.depthHeight = kReconH;
                    rin.motionWidth = kReconW;
                    rin.motionHeight = kReconH;
                    rin.mvToUvX = 1.0f / static_cast<float>(kReconW);
                    rin.mvToUvY = 1.0f / static_cast<float>(kReconH);
                    rin.depthInverted = true;
                    rin.isFinishedPicture = true;
                    rin.sourceSerial = 500 + f;
                    rin.contractHash = 0x55AA1234ull;
                    rin.timestampSeconds = 10.0 + f * (1.0 / 60.0);
                    rin.strength = 1.0f;
                    rin.historySeconds = 0.14f;
                    rin.spatialStrength = 0.45f;
                    rin.response = 0.65f;

                    dev.Begin();
                    lastOut = mfEngine.Execute(rin);
                    dev.Flush();
                    mfEngine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
                }

                Check(mvDeltaVerified, "CSDownsampleJittered outputs exact canonical jitter MV delta (+0.50, +0.50)");
                Check(lastOut != nullptr && mfEngine.Status().subResActive &&
                          mfEngine.Status().modelWidth == kModelW && mfEngine.Status().workWidth == kReconW,
                      "ReconstructV2 publishes active subRes multi-frame status");

                if (lastOut)
                {
                    auto out = dev.ReadbackHalf4(lastOut, kReconW, kReconH);
                    // Check noise reduction in left interior (x in 16..48, y in 16..112):
                    double sqErr = 0.0;
                    int cnt = 0;
                    for (uint32_t y = 16; y < 112; ++y)
                        for (uint32_t x = 16; x < 48; ++x)
                        {
                            const float err = out[y * kReconW + x].r - 0.32f; // 0.20 raw + 0.12 edit
                            sqErr += err * err;
                            ++cnt;
                        }
                    const float reconRms = static_cast<float>(std::sqrt(sqErr / std::max(cnt, 1)));
                    // Check sharp edge preservation right across x=63 (0.32) vs x=64 (0.70):
                    const float leftEdge  = out[64 * kReconW + 63].r;
                    const float rightEdge = out[64 * kReconW + 64].r;
                    const float rightBleed = std::abs(rightEdge - 0.70f);
                    std::printf("  Sub-res 50%% JBU: freshRMS=%.5f -> reconRMS=%.5f (%.1f%% reduction), edge L=%.4f R=%.4f (rightBleed=%.5f)\n",
                                lastFreshRms, reconRms, (1.0f - reconRms / std::max(lastFreshRms, 1e-6f)) * 100.0f,
                                leftEdge, rightEdge, rightBleed);
                    Check(reconRms < lastFreshRms * 0.35f,
                          "Sub-res multi-frame JBU reduces boiling noise by >65% over 4-phase accumulation");
                    Check(rightBleed < 0.015f && (rightEdge - leftEdge) > 0.34f,
                          "Sub-res JBU preserves razor-sharp full-res edge with near-zero cross-edge bleed");
                }
            }

            // ----------------------------------------------------------------
            // Test 10: Phase 3 Multi-Step ChainMotion + ReprojectOnly + AsyncInject
            // ----------------------------------------------------------------
            {
                DlssNr::ReconstructV2::Engine asyncEng;
                constexpr uint32_t kAW = 128, kAH = 128;
                auto aRawTex   = dev.CreateTex2D(kAW, kAH, DXGI_FORMAT_R16G16B16A16_FLOAT);
                auto snapRaw   = dev.CreateTex2D(kAW, kAH, DXGI_FORMAT_R16G16B16A16_FLOAT);
                auto snapAns   = dev.CreateTex2D(kAW, kAH, DXGI_FORMAT_R16G16B16A16_FLOAT);
                auto aDepthTex = dev.CreateTex2D(kAW, kAH, DXGI_FORMAT_R32_FLOAT);
                auto aMvTex    = dev.CreateTex2D(kAW, kAH, DXGI_FORMAT_R32G32_FLOAT);

                // Frame moves right (+2, 0) each frame => backward MV is (-2, 0) px/frame.
                // After 3 chained steps, backward cumulative MV M(t0+3 -> t0) must equal -6.0 / 128 UV.
                std::vector<float> mvData(kAW * kAH * 2);
                for (uint32_t i = 0; i < kAW * kAH; ++i)
                {
                    mvData[i * 2 + 0] = -2.0f;
                    mvData[i * 2 + 1] = 0.0f;
                }
                dev.UploadTexture(aMvTex.Get(), mvData.data(), 8, kAW, kAH);
                std::vector<float> dData(kAW * kAH, 0.5f);
                dev.UploadTexture(aDepthTex.Get(), dData.data(), 4, kAW, kAH);

                auto makeMovingScene = [&](int shiftX, float resAdd)
                {
                    std::vector<Float4> raw(kAW * kAH, { 0.15f, 0.15f, 0.15f, 1.0f });
                    std::vector<Float4> ans(kAW * kAH, { 0.15f, 0.15f, 0.15f, 1.0f });
                    for (uint32_t y = 20; y < 108; ++y)
                        for (uint32_t x = static_cast<uint32_t>(30 + shiftX); x < static_cast<uint32_t>(70 + shiftX); ++x)
                        {
                            raw[y * kAW + x] = { 0.30f, 0.30f, 0.30f, 1.0f };
                            ans[y * kAW + x] = { 0.30f + resAdd, 0.30f + resAdd, 0.30f + resAdd, 1.0f };
                        }
                    return std::pair { PackHalf4(raw), PackHalf4(ans) };
                };

                // Frame t0: seed sync bootstrap with resAdd = +0.20 (snapRaw/snapAns captured at t0)
                auto [t0Raw, t0Ans] = makeMovingScene(0, 0.20f);
                dev.UploadTexture(aRawTex.Get(), t0Raw.data(), 8, kAW, kAH);
                dev.UploadTexture(snapRaw.Get(), t0Raw.data(), 8, kAW, kAH);
                dev.UploadTexture(snapAns.Get(), t0Ans.data(), 8, kAW, kAH);

                auto fillBase = [&](DlssNr::ReconstructV2::Inputs& rin, int fIdx)
                {
                    rin.device = dev.device.Get();
                    rin.cmdList = dev.cmd.Get();
                    rin.realCmdList = dev.cmd.Get();
                    rin.expectedQueue = dev.queue.Get();
                    rin.rawProxy = aRawTex.Get();
                    rin.depth = aDepthTex.Get();
                    rin.motion = aMvTex.Get();
                    rin.workWidth = kAW; rin.workHeight = kAH;
                    rin.depthWidth = kAW; rin.depthHeight = kAH;
                    rin.motionWidth = kAW; rin.motionHeight = kAH;
                    rin.mvToUvX = 1.0f / static_cast<float>(kAW);
                    rin.mvToUvY = 1.0f / static_cast<float>(kAH);
                    rin.depthInverted = true;
                    rin.isFinishedPicture = true;
                    rin.sourceSerial = static_cast<uint64_t>(800 + fIdx);
                    rin.contractHash = 0xABCD1000ull;
                    rin.timestampSeconds = 20.0 + fIdx * (1.0 / 60.0);
                    rin.strength = 1.0f;
                    rin.historySeconds = 0.25f;
                    rin.spatialStrength = 0.30f;
                    rin.response = 0.65f;
                };

                dev.Begin();
                DlssNr::ReconstructV2::Inputs r0 {};
                fillBase(r0, 0);
                r0.freshAnswer = snapAns.Get();
                r0.reset = true;
                ID3D12Resource* out0 = asyncEng.Execute(r0);
                dev.Flush();
                asyncEng.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
                Check(out0 != nullptr, "Test 10 bootstrap frame seeds history");

                // Frames t0+1, t0+2: ChainMotion + ReprojectOnly (null freshAnswer)
                // Also capture keyframe snap at t0 with resAdd = +0.40 (new lighting answer finishing async!)
                auto [k0Raw, k0Ans] = makeMovingScene(0, 0.40f);
                dev.UploadTexture(snapRaw.Get(), k0Raw.data(), 8, kAW, kAH);
                dev.UploadTexture(snapAns.Get(), k0Ans.data(), 8, kAW, kAH);

                ID3D12Resource* chainedTex = nullptr;
                ID3D12Resource* reprojOut = nullptr;
                for (int step = 1; step <= 2; ++step)
                {
                    auto [sRaw, sUnused] = makeMovingScene(step * 2, 0.20f);
                    dev.UploadTexture(aRawTex.Get(), sRaw.data(), 8, kAW, kAH);
                    dev.Begin();
                    DlssNr::ReconstructV2::ChainMotionInputs cm {};
                    cm.device = dev.device.Get();
                    cm.cmdList = dev.cmd.Get();
                    cm.realCmdList = dev.cmd.Get();
                    cm.expectedQueue = dev.queue.Get();
                    cm.motion = aMvTex.Get();
                    cm.workWidth = kAW; cm.workHeight = kAH;
                    cm.motionWidth = kAW; cm.motionHeight = kAH;
                    cm.mvToUvX = 1.0f / kAW; cm.mvToUvY = 1.0f / kAH;
                    cm.resetChain = (step == 1);
                    chainedTex = asyncEng.ChainMotion(cm);

                    DlssNr::ReconstructV2::Inputs rRej {};
                    fillBase(rRej, step);
                    rRej.reprojectOnly = true;
                    rRej.freshAnswer = nullptr;
                    reprojOut = asyncEng.Execute(rRej);
                    dev.Flush();
                    asyncEng.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
                }
                Check(reprojOut != nullptr, "Phase 3 ReprojectOnly executes cleanly with null freshAnswer");
                if (reprojOut)
                {
                    auto rb = dev.ReadbackHalf4(reprojOut, kAW, kAH);
                    // Shifted bar now at x=34..74; interior pixel (54, 64) should carry 0.30 + 0.20 = 0.50!
                    // Background at (20, 64) stays 0.15!
                    Check(std::abs(rb[64 * kAW + 54].r - 0.50f) < 0.02f &&
                          std::abs(rb[64 * kAW + 20].r - 0.15f) < 0.02f,
                          "ReprojectOnly accurately carries residual with zero bleed");
                }

                // Frame t0+3: 3rd chain step -> M(t0+3 -> t0) = (-6, 0) px; AsyncInject absorbs keyframe +0.40 res!
                auto [t3Raw, t3Unused] = makeMovingScene(6, 0.20f);
                dev.UploadTexture(aRawTex.Get(), t3Raw.data(), 8, kAW, kAH);
                dev.Begin();
                DlssNr::ReconstructV2::ChainMotionInputs cm3 {};
                cm3.device = dev.device.Get();
                cm3.cmdList = dev.cmd.Get();
                cm3.realCmdList = dev.cmd.Get();
                cm3.expectedQueue = dev.queue.Get();
                cm3.motion = aMvTex.Get();
                cm3.workWidth = kAW; cm3.workHeight = kAH;
                cm3.motionWidth = kAW; cm3.motionHeight = kAH;
                cm3.mvToUvX = 1.0f / kAW; cm3.mvToUvY = 1.0f / kAH;
                cm3.resetChain = false;
                chainedTex = asyncEng.ChainMotion(cm3);

                DlssNr::ReconstructV2::Inputs rInj {};
                fillBase(rInj, 3);
                rInj.asyncInject = true;
                rInj.freshAnswer = snapAns.Get();
                rInj.modelRawProxy = snapRaw.Get();
                rInj.chainedMotion = chainedTex;
                rInj.modelWidth = kAW;
                rInj.modelHeight = kAH;
                ID3D12Resource* injOut = asyncEng.Execute(rInj);
                dev.Flush();
                asyncEng.OnSubmitted(dev.queue.Get(), dev.cmd.Get());

                Check(chainedTex != nullptr && injOut != nullptr, "Phase 3 ChainMotion + AsyncInject succeed");
                if (chainedTex && injOut)
                {
                    auto mvRb = dev.ReadbackHalf2(chainedTex, kAW, kAH);
                    // Interior (64, 64): cumulative UV displacement = -6 / 128 = -0.046875
                    Check(std::abs(mvRb[64 * kAW + 64].x * kAW + 6.0f) < 0.05f &&
                          std::abs(mvRb[64 * kAW + 64].y) < 0.01f,
                          "CSChainMotion accumulates exact 3-step displacement (-6.0 px)");
                    // Left edge x=2 goes off-screen (x - 6 < 0) -> sentinel -4.0!
                    Check(mvRb[64 * kAW + 2].x < -2.5f,
                          "CSChainMotion marks out-of-bounds pixels with finite sentinel");

                    auto outRb = dev.ReadbackHalf4(injOut, kAW, kAH);
                    // Moved bar at x=36..76: absorbed +0.40 keyframe residual smoothly above seeded +0.20 (r > 0.56)!
                    const float barVal = outRb[64 * kAW + 56].r;
                    const float bgVal = outRb[64 * kAW + 20].r;
                    std::printf("  AsyncInject 3-step: bar=%.4f (expected >0.56 towards 0.70), bg=%.4f (expected 0.15)\n",
                                barVal, bgVal);
                    Check(barVal > 0.56f && barVal <= 0.72f && std::abs(bgVal - 0.15f) < 0.02f,
                          "AsyncInject warps keyframe residual cleanly along 3-step chain with zero bg ghosting");
                }
            }
        }
    }
}

void RunHardwareBenchmark(TestDevice& dev)
{
    std::printf("\n=== Hardware GPU Timing Benchmark (%ls) ===\n", dev.adapterName.c_str());
    UINT64 freq = 0;
    if (FAILED(dev.queue->GetTimestampFrequency(&freq)) || freq == 0)
    {
        std::printf("  Timestamp frequency unavailable\n");
        return;
    }

    D3D12_QUERY_HEAP_DESC qhd {};
    qhd.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    qhd.Count = 2;
    ComPtr<ID3D12QueryHeap> queryHeap;
    dev.device->CreateQueryHeap(&qhd, IID_PPV_ARGS(&queryHeap));
    auto tsBuf = dev.CreateBuffer(16, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);

    struct BenchCase { uint32_t w, h, mw, mh; float spatial; bool reprojectOnly; const char* label; };
    const BenchCase cases[] = {
        { 1280,  800, 1280,  800, 0.30f, false, "1280x800  (1:1) 1-pass spatial" },
        { 1280,  800, 1280,  800, 0.65f, false, "1280x800  (1:1) 2-pass spatial" },
        { 1920, 1200, 1920, 1200, 0.30f, false, "1920x1200 (1:1) 1-pass spatial" },
        { 1920, 1200, 1920, 1200, 0.65f, false, "1920x1200 (1:1) 2-pass spatial" },
        { 1920, 1200, 1360,  848, 0.65f, false, "1920x1200 <- 1360x848 (2x MF JBU) 2-pass" },
        { 1920, 1200, 1920, 1200, 0.45f, true,  "1920x1200 Async ReprojectOnly (+ChainMV)" },
        { 2560, 1600, 2560, 1600, 0.30f, false, "2560x1600 (1:1) 1-pass spatial" },
        { 2560, 1600, 2560, 1600, 0.65f, false, "2560x1600 (1:1) 2-pass spatial" },
        { 2560, 1600, 1808, 1136, 0.65f, false, "2560x1600 <- 1808x1136 (2x MF JBU) 2-pass" },
        { 2560, 1600, 2560, 1600, 0.45f, true,  "2560x1600 Async ReprojectOnly (+ChainMV)" },
    };

    for (const auto& c : cases)
    {
        DlssNr::ReconstructV2::Engine engine;
        const bool subRes = !c.reprojectOnly && (c.mw != c.w || c.mh != c.h);
        auto rawTex   = dev.CreateTex2D(c.w, c.h, DXGI_FORMAT_R16G16B16A16_FLOAT);
        auto freshTex = dev.CreateTex2D(c.mw, c.mh, DXGI_FORMAT_R16G16B16A16_FLOAT);
        auto depthTex = dev.CreateTex2D(c.w, c.h, DXGI_FORMAT_R32_FLOAT);
        auto mvTex    = dev.CreateTex2D(c.w, c.h, DXGI_FORMAT_R16G16_FLOAT);

        std::vector<double> samples;
        constexpr int kWarmup = 10, kMeasure = 40;
        for (int i = 0; i < kWarmup + kMeasure; ++i)
        {
            const auto j = DlssNr::MultiFrame::JitterForPhase(static_cast<uint32_t>(i), subRes);
            dev.Begin();
            dev.cmd->EndQuery(queryHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);

            if (c.reprojectOnly && i > 0)
            {
                DlssNr::ReconstructV2::ChainMotionInputs cm {};
                cm.device = dev.device.Get();
                cm.cmdList = dev.cmd.Get();
                cm.realCmdList = dev.cmd.Get();
                cm.expectedQueue = dev.queue.Get();
                cm.motion = mvTex.Get();
                cm.workWidth = c.w; cm.workHeight = c.h;
                cm.motionWidth = c.w; cm.motionHeight = c.h;
                cm.mvToUvX = 1.0f / c.w; cm.mvToUvY = 1.0f / c.h;
                cm.resetChain = (i % 3 == 1);
                engine.ChainMotion(cm);
            }

            DlssNr::ReconstructV2::DownsampleOutputs down {};
            if (subRes)
            {
                DlssNr::ReconstructV2::DownsampleInputs din {};
                din.device = dev.device.Get();
                din.cmdList = dev.cmd.Get();
                din.reconRawProxy = rawTex.Get();
                din.motion = mvTex.Get();
                din.modelProxyFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
                din.workWidth = c.w; din.workHeight = c.h;
                din.modelWidth = c.mw; din.modelHeight = c.mh;
                din.motionWidth = c.w; din.motionHeight = c.h;
                din.mvToUvX = 1.0f / c.w; din.mvToUvY = 1.0f / c.h;
                din.modelJitterX = j.x; din.modelJitterY = j.y;
                din.passthroughColor = true;
                down = engine.PrepareJitteredModelInput(din);
            }

            DlssNr::ReconstructV2::Inputs in {};
            in.device = dev.device.Get();
            in.cmdList = dev.cmd.Get();
            in.realCmdList = dev.cmd.Get();
            in.expectedQueue = dev.queue.Get();
            in.rawProxy = rawTex.Get();
            in.freshAnswer = (c.reprojectOnly && i > 0) ? nullptr : freshTex.Get();
            in.reprojectOnly = (c.reprojectOnly && i > 0);
            in.modelRawProxy = down.modelProxy;
            in.depth = depthTex.Get();
            in.motion = mvTex.Get();
            in.workWidth = c.w; in.workHeight = c.h;
            in.modelWidth = c.mw; in.modelHeight = c.mh;
            in.modelJitterX = j.x; in.modelJitterY = j.y;
            in.depthWidth = c.w; in.depthHeight = c.h;
            in.motionWidth = c.w; in.motionHeight = c.h;
            in.mvToUvX = 1.0f / c.w; in.mvToUvY = 1.0f / c.h;
            in.depthInverted = true;
            in.isFinishedPicture = true;
            in.contractHash = 0xCAFEBABE00000001ull;
            in.timestampSeconds = 1.0 + i * (1.0 / 60.0);
            in.strength = 0.85f;
            in.historySeconds = 0.12f;
            in.spatialStrength = c.spatial;
            in.response = 0.65f;

            ID3D12Resource* out = engine.Execute(in);
            dev.cmd->EndQuery(queryHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 1);
            dev.cmd->ResolveQueryData(queryHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, 2, tsBuf.Get(), 0);
            dev.Flush();
            engine.OnSubmitted(dev.queue.Get(), dev.cmd.Get());
            if (!out) { std::printf("  [FAIL] Benchmark dispatch failed for %s\n", c.label); ++gFailures; break; }

            if (i >= kWarmup)
            {
                UINT64* ptr = nullptr;
                D3D12_RANGE range { 0, 16 };
                tsBuf->Map(0, &range, reinterpret_cast<void**>(&ptr));
                double ms = static_cast<double>(ptr[1] - ptr[0]) * 1000.0 / static_cast<double>(freq);
                D3D12_RANGE noWrite {};
                tsBuf->Unmap(0, &noWrite);
                samples.push_back(ms);
            }
        }
        if (!samples.empty())
        {
            std::sort(samples.begin(), samples.end());
            double sum = 0.0;
            for (double v : samples) sum += v;
            double mean = sum / samples.size();
            double med = samples[samples.size() / 2];
            double p95 = samples[(samples.size() * 95) / 100];
            std::printf("  %-42s : median = %.3f ms, mean = %.3f ms, P95 = %.3f ms\n", c.label, med, mean, p95);
        }
    }
}

} // namespace

int main(int argc, char** argv)
{
    bool runHardware = false;
    bool checkDeviceSwitch = false;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--hardware") == 0) runHardware = true;
        if (std::strcmp(argv[i], "--device-switch") == 0) checkDeviceSwitch = true;
    }

    TestDevice warp;
    if (!warp.Init(false))
    {
        std::printf("Failed to initialize D3D12 WARP device\n");
        return 1;
    }
    std::printf("=== ReconstructV2 Quality Suite (D3D12 WARP) ===\n");
    std::function<void()> afterShutdown;
    {
        DlssNr::ReconstructV2::Engine retiring;
        retiring.RequestPrewarm(warp.device.Get(), [&](auto job) { afterShutdown = job; return true; });
    }
    if (!afterShutdown) return 1;
    afterShutdown();
    TestDevice other;
    if (checkDeviceSwitch && (!other.Init(true) || other.device.Get() == warp.device.Get()))
    { std::puts("Two distinct D3D12 devices required for --device-switch"); return 1; }
    RunQualitySuite(warp, other.device.Get());

    if (runHardware)
    {
        TestDevice hw;
        if (hw.Init(true))
            RunHardwareBenchmark(hw);
        else
            std::printf("Hardware D3D12 adapter unavailable; skipping hardware benchmark.\n");
    }

    if (gFailures > 0)
    {
        std::printf("\nFAILED: %d check(s) failed.\n", gFailures);
        return 1;
    }
    std::printf("\nALL CHECKS PASSED!\n");
    return 0;
}
