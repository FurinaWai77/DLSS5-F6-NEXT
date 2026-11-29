#define NOMINMAX
#include <d3d12.h>
#include <dxgi1_4.h>
#include <DirectXPackedVector.h>
#include <wrl/client.h>
#pragma warning(push)
#pragma warning(disable : 4324)
#include <shaders/dlssnr/DlssNr_DetailReuseConstants.h>
#pragma warning(pop)
#include <shaders/dlssnr/DlssNr_ZzzFinishedResidual.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace
{
using Microsoft::WRL::ComPtr;
using DirectX::PackedVector::XMConvertFloatToHalf;
using DirectX::PackedVector::XMConvertHalfToFloat;
constexpr UINT width = 30, height = 10, srvCount = 9, uavCount = 5;
constexpr auto rgba8 = DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr auto rgba16 = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr auto r8 = DXGI_FORMAT_R8_UNORM;
constexpr auto readState = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
constexpr auto writeState = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
using Pixel = std::array<uint8_t, 4>;
using Picture = std::array<Pixel, width * height>;
using History = std::array<std::array<uint16_t, 4>, width * height>;
using Flow = std::array<std::array<uint16_t, 4>, width * height>;
using HalfFlow = std::array<Flow::value_type, width * height / 4>;
using Mask = std::array<uint8_t, width * height / 4>;

enum class HalfFlowBinding { HalfSize, Missing, FullSize };

struct Guides
{
    const Flow* full = nullptr;
    const HalfFlow* half = nullptr;
    HalfFlowBinding binding = HalfFlowBinding::HalfSize;
};

void Check(bool ok, const char* detail)
{
    if (!ok) throw std::runtime_error(detail);
}

void Hr(HRESULT result, const char* operation)
{
    if (FAILED(result))
    {
        std::fprintf(stderr, "%s: 0x%08lx\n", operation, static_cast<unsigned long>(result));
        throw std::runtime_error(operation);
    }
}

struct Output
{
    Picture picture{};
    History history{};
};

constexpr std::array<UINT, 3> inspectViews{1, 6, 7};
using Inspection = std::array<History, inspectViews.size()>;

struct Texture
{
    ComPtr<ID3D12Resource> resource, transfer;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    D3D12_RESOURCE_STATES state{};
};

class Fixture
{
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipeline, inspector;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12DescriptorHeap> heap;
    ComPtr<ID3D12Resource> constants;
    Texture fresh, motion, distrust, halfFlow, corrected, scratch;
    std::array<Texture, 2> raw, edit;
    UINT64 submission = 0;
    unsigned index = 0;

    ComPtr<ID3D12Resource> Resource(const D3D12_RESOURCE_DESC& desc, D3D12_HEAP_TYPE type,
                                    D3D12_RESOURCE_STATES state)
    {
        D3D12_HEAP_PROPERTIES properties{};
        properties.Type = type;
        properties.CreationNodeMask = properties.VisibleNodeMask = 1;
        ComPtr<ID3D12Resource> resource;
        Hr(device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state,
                                           nullptr, IID_PPV_ARGS(&resource)), "create fixture resource");
        return resource;
    }

    ComPtr<ID3D12Resource> Buffer(UINT64 bytes, bool readback)
    {
        const D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_BUFFER, 0, bytes, 1, 1, 1,
            DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
        return Resource(desc, readback ? D3D12_HEAP_TYPE_READBACK : D3D12_HEAP_TYPE_UPLOAD,
                        readback ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_GENERIC_READ);
    }

    Texture MakeTexture(DXGI_FORMAT format, bool writable, bool halfSize = false)
    {
        const D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, halfSize ? width / 2 : width,
            halfSize ? height / 2 : height, 1, 1, format, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN,
            writable ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE};
        Texture texture;
        texture.state = writable ? writeState : D3D12_RESOURCE_STATE_COPY_DEST;
        texture.resource = Resource(desc, D3D12_HEAP_TYPE_DEFAULT, texture.state);
        UINT64 bytes = 0;
        device->GetCopyableFootprints(&desc, 0, 1, 0, &texture.footprint, nullptr, nullptr, &bytes);
        texture.transfer = Buffer(bytes, writable);
        return texture;
    }

    void Transition(Texture& texture, D3D12_RESOURCE_STATES state)
    {
        if (texture.state == state) return;
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition = {texture.resource.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, texture.state, state};
        list->ResourceBarrier(1, &barrier);
        texture.state = state;
    }

    void Transfer(Texture& texture, bool readback)
    {
        D3D12_TEXTURE_COPY_LOCATION gpu{texture.resource.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        gpu.SubresourceIndex = 0;
        D3D12_TEXTURE_COPY_LOCATION cpu{texture.transfer.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        cpu.PlacedFootprint = texture.footprint;
        list->CopyTextureRegion(readback ? &cpu : &gpu, 0, 0, 0, readback ? &gpu : &cpu, nullptr);
    }

    template<class Image>
    void Upload(Texture& texture, const Image& picture)
    {
        const auto& layout = texture.footprint.Footprint;
        const size_t rowBytes = layout.Width * sizeof(typename Image::value_type);
        void* mapped = nullptr;
        const D3D12_RANGE noRead{0, 0};
        Hr(texture.transfer->Map(0, &noRead, &mapped), "map texture upload");
        for (UINT row = 0; row < layout.Height; ++row)
            std::memcpy(static_cast<uint8_t*>(mapped) + row * layout.RowPitch, picture.data() + row * layout.Width, rowBytes);
        texture.transfer->Unmap(0, nullptr);
        Transition(texture, D3D12_RESOURCE_STATE_COPY_DEST);
        Transfer(texture, false);
        Transition(texture, readState);
    }

    template<class Image>
    void Read(const Texture& texture, Image& picture)
    {
        const auto& layout = texture.footprint.Footprint;
        const size_t rowBytes = layout.Width * sizeof(typename Image::value_type);
        const D3D12_RANGE readRange{0, (layout.Height - 1) * layout.RowPitch + rowBytes};
        void* mapped = nullptr;
        Hr(texture.transfer->Map(0, &readRange, &mapped), "map completed texture readback");
        for (UINT row = 0; row < layout.Height; ++row)
            std::memcpy(picture.data() + row * layout.Width, static_cast<const uint8_t*>(mapped) + row * layout.RowPitch, rowBytes);
        const D3D12_RANGE noWrite{0, 0};
        texture.transfer->Unmap(0, &noWrite);
    }

    void Support(DXGI_FORMAT format, bool writable)
    {
        D3D12_FEATURE_DATA_FORMAT_SUPPORT support{format};
        Hr(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support)), "WARP texture format query");
        Check((support.Support1 & D3D12_FORMAT_SUPPORT1_SHADER_LOAD) != 0, "WARP cannot load a required texture format");
        Check(!writable || (support.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE) != 0,
              "WARP cannot store a required typed UAV format");
    }

    void Submit()
    {
        Hr(list->Close(), "close command list");
        const HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        Check(event != nullptr, "create queue completion event");
        ID3D12CommandList* batch[]{list.Get()};
        queue->ExecuteCommandLists(1, batch);
        const auto signal = queue->Signal(fence.Get(), ++submission);
        const auto registered = SUCCEEDED(signal) ? fence->SetEventOnCompletion(submission, event) : signal;
        const auto waited = SUCCEEDED(registered) ? WaitForSingleObject(event, 5000) : WAIT_FAILED;
        CloseHandle(event);
        if (FAILED(registered) || waited != WAIT_OBJECT_0 || fence->GetCompletedValue() != submission)
        {
            std::fprintf(stderr, "WARP submission %llu did not retire: signal=0x%08lx, event=0x%08lx, wait=%lu\n",
                         submission, static_cast<unsigned long>(signal), static_cast<unsigned long>(registered), waited);
            std::fflush(stderr);
            std::_Exit(1);
        }
        Hr(device->GetDeviceRemovedReason(), "WARP device status after queue completion");
    }

    void Reset()
    {
        Hr(allocator->Reset(), "reset retired allocator");
        Hr(list->Reset(allocator.Get(), nullptr), "reset retired command list");
    }

    void CopyForReadback(Texture& texture)
    {
        Transition(texture, D3D12_RESOURCE_STATE_COPY_SOURCE);
        Transfer(texture, true);
    }

    void Dispatch(const DlssNrDetailReuseConstants& params, bool inspect, ID3D12Resource* halfGuide)
    {
        auto& currentRaw = raw[index];
        auto& previousEdit = edit[index ^ 1u];
        auto handle = heap->GetCPUDescriptorHandleForHeapStart();
        const auto stride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        ID3D12Resource* inputs[srvCount]{currentRaw.resource.Get(), fresh.resource.Get(), previousEdit.resource.Get(),
            motion.resource.Get(), distrust.resource.Get(), raw[index ^ 1u].resource.Get(),
            halfGuide, currentRaw.resource.Get(), currentRaw.resource.Get()};
        D3D12_SHADER_RESOURCE_VIEW_DESC nullSrv{};
        nullSrv.Format = rgba16;
        nullSrv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        nullSrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        nullSrv.Texture2D.MipLevels = 1;
        for (auto* resource : inputs)
        {
            device->CreateShaderResourceView(resource, resource ? nullptr : &nullSrv, handle);
            handle.ptr += stride;
        }
        ID3D12Resource* outputs[uavCount]{inspect ? scratch.resource.Get() : corrected.resource.Get(),
            inspect ? nullptr : edit[index].resource.Get(), inspect ? nullptr : corrected.resource.Get(),
            inspect ? nullptr : corrected.resource.Get(), inspect ? nullptr : corrected.resource.Get()};
        D3D12_UNORDERED_ACCESS_VIEW_DESC nullUav{};
        nullUav.Format = rgba16;
        nullUav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
        for (auto* resource : outputs)
        {
            device->CreateUnorderedAccessView(resource, nullptr, resource ? nullptr : &nullUav, handle);
            handle.ptr += stride;
        }
        void* mapped = nullptr;
        const D3D12_RANGE noRead{0, 0};
        Hr(constants->Map(0, &noRead, &mapped), "map production-layout constants");
        std::memcpy(mapped, &params, sizeof(params));
        constants->Unmap(0, nullptr);
        const D3D12_CONSTANT_BUFFER_VIEW_DESC view{constants->GetGPUVirtualAddress(), sizeof(params)};
        device->CreateConstantBufferView(&view, handle);

        ID3D12DescriptorHeap* heaps[]{heap.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetComputeRootSignature(root.Get());
        list->SetPipelineState(inspect ? inspector.Get() : pipeline.Get());
        list->SetComputeRootDescriptorTable(0, heap->GetGPUDescriptorHandleForHeapStart());
        list->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    }

  public:
    explicit Fixture(const std::vector<unsigned char>& dxil, const std::vector<unsigned char>& inspectDxil)
    {
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter1> warp;
        Hr(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "create DXGI factory");
        Hr(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)), "enumerate WARP adapter");
        DXGI_ADAPTER_DESC1 adapter{};
        Hr(warp->GetDesc1(&adapter), "read WARP adapter flags");
        Check((adapter.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0, "refusing a non-software adapter");
        std::printf("WARP adapter: %ls (flags=0x%x)\n", adapter.Description, adapter.Flags);
        Hr(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)), "create software D3D12 device");
        D3D12_FEATURE_DATA_SHADER_MODEL model{D3D_SHADER_MODEL_6_0};
        Hr(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &model, sizeof(model)), "query WARP shader model");
        Check(model.HighestShaderModel >= D3D_SHADER_MODEL_6_0, "WARP does not support production shader model 6.0");
        Support(rgba8, true);
        Support(rgba16, true);
        Support(r8, false);

        constexpr D3D12_DESCRIPTOR_RANGE1 ranges[]{
            {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, srvCount, 0, 0, D3D12_DESCRIPTOR_RANGE_FLAG_NONE, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND},
            {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, uavCount, 0, 0, D3D12_DESCRIPTOR_RANGE_FLAG_NONE, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND},
            {D3D12_DESCRIPTOR_RANGE_TYPE_CBV, 1, 0, 0, D3D12_DESCRIPTOR_RANGE_FLAG_NONE, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND}};
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.MaxLOD = D3D12_FLOAT32_MAX;
        const D3D12_ROOT_PARAMETER1 parameter{D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
                                               {static_cast<UINT>(std::size(ranges)), ranges}, D3D12_SHADER_VISIBILITY_ALL};
        D3D12_VERSIONED_ROOT_SIGNATURE_DESC signature{};
        signature.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
        signature.Desc_1_1 = {1, &parameter, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        ComPtr<ID3DBlob> serialized, errors;
        const auto status = D3D12SerializeVersionedRootSignature(&signature, &serialized, &errors);
        if (errors) std::fwrite(errors->GetBufferPointer(), 1, errors->GetBufferSize(), stderr);
        Hr(status, "serialize production-layout root signature");
        Hr(device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&root)),
           "create root signature");
        D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = root.Get();
        desc.CS = {dxil.data(), dxil.size()};
        std::puts("Creating production DXIL pipeline on D3D12 WARP");
        std::fflush(stdout);
        Hr(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&pipeline)), "create production DXIL pipeline");
        if (!inspectDxil.empty())
        {
            desc.CS = {inspectDxil.data(), inspectDxil.size()};
            Hr(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&inspector)), "create inspector DXIL pipeline");
            scratch = MakeTexture(rgba16, true);
        }

        D3D12_COMMAND_QUEUE_DESC queueDesc{D3D12_COMMAND_LIST_TYPE_DIRECT};
        Hr(device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&queue)), "create WARP queue");
        Hr(device->CreateCommandAllocator(queueDesc.Type, IID_PPV_ARGS(&allocator)), "create allocator");
        Hr(device->CreateCommandList(0, queueDesc.Type, allocator.Get(), nullptr, IID_PPV_ARGS(&list)), "create command list");
        Hr(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "create completion fence");
        const D3D12_DESCRIPTOR_HEAP_DESC heapDesc{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, srvCount + uavCount + 1,
                                                D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
        Hr(device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&heap)), "create production-layout table");
        constants = Buffer(sizeof(DlssNrDetailReuseConstants), false);
        fresh = MakeTexture(rgba8, false);
        motion = MakeTexture(rgba16, false);
        distrust = MakeTexture(r8, false, true);
        halfFlow = MakeTexture(rgba16, false, true);
        corrected = MakeTexture(rgba8, true);
        for (auto& texture : raw) texture = MakeTexture(rgba8, false);
        for (auto& texture : edit) texture = MakeTexture(rgba16, true);
        Upload(raw[1], Picture{});
    }

    Output Run(const Picture& rawFrame, const Picture& freshFrame, float offset, bool hasHistory, bool reject = false,
               Inspection* inspection = nullptr, float deltaSeconds = .048f, const Guides& guides = {})
    {
        return RunTyped<Picture, Output>(rawFrame, freshFrame, offset, hasHistory, reject, inspection, deltaSeconds, 0, guides);
    }

    template<class Display>
    void SetDisplayFormat(DXGI_FORMAT format)
    {
        Support(format, true);
        fresh = MakeTexture(format, false);
        corrected = MakeTexture(format, true);
        for (auto& texture : raw) texture = MakeTexture(format, false);
        Upload(raw[index ^ 1u], Display{});
    }

    template<class Display, class Result>
    Result RunTyped(const Display& rawFrame, const Display& freshFrame, float offset, bool hasHistory, bool reject,
                    Inspection* inspection, float deltaSeconds, uint32_t colourContract = 0, const Guides& guides = {})
    {
        const Flow::value_type vector{XMConvertFloatToHalf(offset), 0, 0, 0};
        Flow flows;
        flows.fill(vector);
        Mask mask;
        mask.fill(reject ? 255 : 0);
        auto& currentRaw = raw[index];
        auto& currentEdit = edit[index];
        auto& previousEdit = edit[index ^ 1u];
        Upload(currentRaw, rawFrame);
        Upload(fresh, freshFrame);
        Upload(motion, guides.full ? *guides.full : flows);
        Upload(distrust, mask);
        ID3D12Resource* halfGuide = nullptr;
        if (guides.binding == HalfFlowBinding::HalfSize)
        {
            HalfFlow samples;
            samples.fill(vector);
            Upload(halfFlow, guides.half ? *guides.half : samples);
            halfGuide = halfFlow.resource.Get();
        }
        else if (guides.binding == HalfFlowBinding::FullSize)
            halfGuide = motion.resource.Get();
        Transition(previousEdit, readState);
        Transition(currentEdit, writeState);
        Transition(corrected, writeState);

        DlssNrDetailReuseConstants params{};
        params.Mode = DlssNr::ZzzFinishedResidual::Mode;
        params.WorkWidth = width;
        params.WorkHeight = height;
        params.SceneColourContract = colourContract;
        params.ClipGamma = .12f;
        params.FeedbackDeltaSeconds = deltaSeconds;
        params.FeedbackHistoryValid = hasHistory ? 1u : 0u;
        params.FeedbackStabilitySeconds = .1f;
        params.ReconstructionStrength = .85f;
        params.ReconstructionSpatial = .45f;
        params.ReconstructionResponse = .75f;
        Dispatch(params, false, halfGuide);
        CopyForReadback(corrected);
        CopyForReadback(currentEdit);
        if (inspection) CopyForReadback(previousEdit);
        Submit();
        Result output;
        Read(corrected, output.picture);
        Read(currentEdit, output.history);
        Reset();
        if (inspection)
        {
            Check(inspector.Get() != nullptr, "inspection requested without inspector DXIL");
            History previousHistory;
            Read(previousEdit, previousHistory);
            for (size_t view = 0; view < inspectViews.size(); ++view)
            {
                Transition(previousEdit, readState);
                Transition(scratch, writeState);
                params.DebugView = inspectViews[view];
                Dispatch(params, true, halfGuide);
                CopyForReadback(scratch);
                CopyForReadback(corrected);
                CopyForReadback(currentEdit);
                CopyForReadback(previousEdit);
                Submit();
                Read(scratch, (*inspection)[view]);
                Result after;
                Read(corrected, after.picture);
                Read(currentEdit, after.history);
                Check(after.picture == output.picture, "inspector changed the production picture");
                Check(after.history == output.history, "inspector changed the current edit history");
                History previousAfter;
                Read(previousEdit, previousAfter);
                Check(previousAfter == previousHistory, "inspector changed the previous edit history");
                Reset();
            }
        }
        index ^= 1u;
        return output;
    }
};

Pixel Codes(int red, int green, int blue, int alpha)
{
    return {static_cast<uint8_t>(red), static_cast<uint8_t>(green), static_cast<uint8_t>(blue), static_cast<uint8_t>(alpha)};
}

void Verify(Fixture& fixture, int shift, bool reject)
{
    constexpr std::array offsets{0, 1, 2, 1, 0, -1, -2, -1};
    constexpr unsigned frames = 16, warmup = 4;
    double freshSquared = 0, correctedSquared = 0;
    std::array<double, 3> signedError{};
    unsigned samples = 0, alphaErrors = 0, invalidHistory = 0, rejectErrors = 0;
    int previousOffset = 0;
    for (unsigned frame = 0; frame < frames; ++frame)
    {
        const int offset = shift * offsets[frame % offsets.size()];
        const int wave = frame % 2 ? 4 : -4;
        Picture raw, fresh, ideal;
        for (unsigned row = 0; row < height; ++row)
            for (unsigned column = 0; column < width; ++column)
            {
                const int world = static_cast<int>(column) - offset;
                const int stripe = (3 * (world + 64) + 2 * static_cast<int>(row)) % 7;
                const int red = 65 + 23 * stripe, green = 157 - 12 * stripe, blue = 51 + 9 * stripe;
                const int alpha = 21 + 9 * stripe + 3 * static_cast<int>(frame);
                const size_t pixel = row * width + column;
                raw[pixel] = Codes(red, green, blue, 255);
                ideal[pixel] = Codes(red + 7 + 2 * stripe, green - 8 - 3 * stripe, blue + 7 + 3 * stripe, alpha);
                fresh[pixel] = Codes(ideal[pixel][0] + wave, ideal[pixel][1] - wave, ideal[pixel][2] + wave, alpha);
            }
        const auto answer = fixture.Run(raw, fresh, static_cast<float>(previousOffset - offset), frame != 0, reject);
        previousOffset = offset;
        for (size_t pixel = 0; pixel < fresh.size(); ++pixel)
        {
            alphaErrors += answer.picture[pixel][3] != fresh[pixel][3];
            invalidHistory += XMConvertHalfToFloat(answer.history[pixel][3]) != 1.f;
            if (reject || frame == 0) rejectErrors += answer.picture[pixel] != fresh[pixel];
        }
        for (unsigned row = 2; frame >= warmup && row < height - 2; ++row)
            for (int world = 10; world < 20; ++world)
                for (unsigned channel = 0; channel < 3; ++channel)
                {
                    const size_t pixel = row * width + world + offset;
                    const int freshError = fresh[pixel][channel] - ideal[pixel][channel];
                    const int correctedError = answer.picture[pixel][channel] - ideal[pixel][channel];
                    freshSquared += freshError * freshError;
                    correctedSquared += correctedError * correctedError;
                    signedError[channel] += correctedError;
                    ++samples;
                }
    }
    const double freshRms = std::sqrt(freshSquared / samples);
    const double correctedRms = std::sqrt(correctedSquared / samples);
    const double maxDC = (std::max)({std::abs(signedError[0]), std::abs(signedError[1]), std::abs(signedError[2])}) /
        (samples / 3);
    std::printf("RGBA8 48ms +/-4 LSB, %dpx/frame, distrust=%d: frames=%u samples=%u RMS=%.3f -> %.3f LSB, "
                "max |DC|=%.3f LSB, alpha errors=%u, invalid history=%u, fallback errors=%u\n", shift, reject,
                frames, samples, freshRms, correctedRms, maxDC, alphaErrors, invalidHistory, rejectErrors);
    Check(alphaErrors == 0 && invalidHistory == 0 && rejectErrors == 0, "alpha, history validity, or fresh fallback changed");
    Check(reject ? correctedRms == freshRms : correctedRms <= .65 * freshRms, "unexpected 48ms temporal residual RMS");
    Check(maxDC <= 1., "temporal residual has a DC shift");
}

void VerifyFractionalVisibility(Fixture& fixture)
{
    constexpr size_t revealed = 4 * width + 10;
    constexpr size_t continuous = revealed - 1;
    Picture raw, previousRaw, fresh, seed;
    raw.fill(Codes(80, 90, 100, 255));
    previousRaw = raw;
    previousRaw[revealed] = Codes(104, 90, 100, 255);
    seed.fill(Codes(110, 95, 104, 255));
    seed[revealed] = Codes(134, 95, 104, 255);
    fresh.fill(Codes(95, 95, 104, 211));

    fixture.Run(previousRaw, seed, 0, false);
    const auto output = fixture.Run(raw, fresh, .25f, true);
    Check(output.picture[revealed] == fresh[revealed],
          "a colour-matching minor tap must not admit history across a dominant-tap surface change");
    Check(output.picture[continuous][0] > fresh[continuous][0] && output.picture[continuous][3] == fresh[continuous][3],
          "a mismatching minor tap must not disable valid motion-aligned history on the unchanged surface");
    std::puts("PASS: fractional reprojection rejects the revealed surface without bypassing adjacent valid history");
}

template<class PackedPixel, class Channel>
void VerifyDisplayStorage(Fixture& fixture, DXGI_FORMAT format, uint32_t colourContract, bool inspect,
                          PackedPixel original, PackedPixel seed, PackedPixel fresh, Channel channel)
{
    using Display = std::array<PackedPixel, width * height>;
    struct Result
    {
        Display picture;
        History history;
    };
    fixture.SetDisplayFormat<Display>(format);
    Display rawFrame, firstLook, freshLook;
    rawFrame.fill(original);
    firstLook.fill(seed);
    freshLook.fill(fresh);
    const auto seeded = fixture.RunTyped<Display, Result>(rawFrame, firstLook, 0, false, false, nullptr, .048f, colourContract);
    Check(seeded.picture == firstLook, "typed display seed is not a bit-exact fresh copy");

    Inspection inspection;
    const auto stabilized = fixture.RunTyped<Display, Result>(rawFrame, freshLook, 0, true, false,
                                                              inspect ? &inspection : nullptr, .048f, colourContract);
    for (size_t pixel = 0; pixel < stabilized.picture.size(); ++pixel)
    {
        const auto actual = stabilized.picture[pixel];
        Check(channel(actual, 0) > channel(seed, 0) && channel(actual, 0) < channel(fresh, 0),
              "typed display feedback must contribute after actual output quantization");
        Check(channel(actual, 3) == channel(fresh, 3), "typed display feedback changed alpha");
        if (!inspect) continue;
        float peak = 0.f;
        for (unsigned component = 0; component < 3; ++component)
            peak = (std::max)(peak, std::abs(channel(actual, component) - channel(fresh, component)));
        const auto expected = XMConvertFloatToHalf((std::min)(peak * 16.f, 1.f));
        for (unsigned component = 0; component < 3; ++component)
            Check(std::abs(inspection[1][pixel][component] - expected) <= 1,
                  "typed inspector contribution must match actual post-quantization RGB delta");
        Check(inspection[2][pixel][1] == XMConvertFloatToHalf(.86f),
              "typed inspector participation must report the stored contribution");
    }
    std::printf("PASS: display format=%u contract=%u uses typed GPU quantization and preserves alpha%s\n",
                static_cast<unsigned>(format), colourContract, inspect ? " with exact inspector parity" : "");
}

void VerifyDisplayFormats(Fixture& fixture, bool inspect)
{
    const auto packed10 = [](uint32_t red, uint32_t green, uint32_t blue, uint32_t alpha)
    {
        return red | green << 10u | blue << 20u | alpha << 30u;
    };
    const auto channel10 = [](uint32_t pixel, unsigned component)
    {
        const auto mask = component == 3 ? 3u : 1023u;
        return static_cast<float>((pixel >> (10u * component)) & mask) / static_cast<float>(mask);
    };
    VerifyDisplayStorage(fixture, DXGI_FORMAT_R10G10B10A2_UNORM, 4u, inspect,
                         packed10(300, 410, 470, 3), packed10(350, 430, 490, 2), packed10(367, 430, 490, 1), channel10);

    const auto packed16 = [](float red, float green, float blue, float alpha) -> History::value_type
    {
        return {XMConvertFloatToHalf(red), XMConvertFloatToHalf(green), XMConvertFloatToHalf(blue), XMConvertFloatToHalf(alpha)};
    };
    const auto channel16 = [](const History::value_type& pixel, unsigned component)
    {
        return XMConvertHalfToFloat(pixel[component]);
    };
    VerifyDisplayStorage(fixture, DXGI_FORMAT_R16G16B16A16_FLOAT, 2u, inspect,
                         packed16(.3f, .4f, .45f, 1.f), packed16(.35f, .42f, .47f, .75f), packed16(.367f, .42f, .47f, .25f), channel16);

    struct HalfOutput
    {
        History picture, history;
    };
    History oldRaw, oldLook, raw, fresh;
    oldRaw.fill(packed16(0.f, 0.f, 1.25f, 1.f));
    oldLook.fill(packed16(65504.f, -65504.f, 1.75f, .25f));
    raw.fill(packed16(.0625f, -.0625f, 1.25f, 1.f));
    fresh.fill(packed16(65504.f, -65504.f, 2.f, .625f));
    const auto freshOnly = fixture.RunTyped<History, HalfOutput>(raw, fresh, 0, false, false, nullptr, .008f, 2u);
    fixture.RunTyped<History, HalfOutput>(oldRaw, oldLook, 0, false, false, nullptr, .008f, 2u);
    const auto endpoint = fixture.RunTyped<History, HalfOutput>(raw, fresh, 0, true, false, nullptr, .008f, 2u);
    Check(endpoint.picture == fresh && endpoint.history == freshOnly.history,
          "outward correction below the float32 ULP at an FP16 endpoint must not leak into another channel");
    std::puts("PASS: signed FP16 headroom fallback occurs before display rounding");
}

void VerifyInspector(Fixture& fixture)
{
    using Colour = History::value_type;
    const auto colour = [](float red, float green, float blue) -> Colour
    {
        return {XMConvertFloatToHalf(red), XMConvertFloatToHalf(green), XMConvertFloatToHalf(blue), XMConvertFloatToHalf(1.f)};
    };
    const auto accepted = colour(.10f, .86f, .23f);
    const auto base = colour(.16f, .16f, .16f);
    const auto outside = colour(.0f, .72f, 1.f);
    const auto matches = [](const Colour& actual, const Colour& expected)
    {
        constexpr uint16_t one = 0x3c00;
        for (size_t channel = 0; channel < expected.size(); ++channel)
        {
            const auto code = expected[channel];
            const int tolerance = code == 0 || code == one ? 0 : 1;
            if (std::abs(actual[channel] - code) > tolerance) return false;
        }
        return true;
    };
    Picture raw, seed, changed, mismatch;
    raw.fill(Codes(80, 90, 100, 97));
    seed.fill(Codes(95, 100, 105, 128));
    changed.fill(Codes(110, 110, 110, 211));
    mismatch.fill(Codes(220, 190, 160, 144));

    const auto verifyFrame = [&](const char* name, const Picture& rawFrame, const Picture& freshFrame,
                                 bool hasHistory, int offset, bool reject, float elapsed, const Colour& expected,
                                 unsigned outsideColumns = 0)
    {
        fixture.Run(raw, seed, 0, false);
        Inspection inspect;
        const auto output = fixture.Run(rawFrame, freshFrame, static_cast<float>(offset), hasHistory, reject, &inspect, elapsed);
        unsigned changedPixels = 0;
        std::printf("Inspector verifying %s\n", name);
        for (size_t pixel = 0; pixel < freshFrame.size(); ++pixel)
        {
            const auto& reason = pixel % width < outsideColumns ? outside : expected;
            const bool reasonMatches = matches(inspect[0][pixel], reason);
            if (!reasonMatches)
                std::fprintf(stderr, "%s pixel %zu: reason {%04x,%04x,%04x,%04x}, expected {%04x,%04x,%04x,%04x}\n",
                             name, pixel, inspect[0][pixel][0], inspect[0][pixel][1], inspect[0][pixel][2], inspect[0][pixel][3],
                             reason[0], reason[1], reason[2], reason[3]);
            Check(reasonMatches, "unexpected inspector reason colour");
            Check(matches(inspect[2][pixel], reason == accepted ? accepted : base), "unexpected fresh/stabilized inspector result");
            int maxChange = 0;
            for (size_t channel = 0; channel < 3; ++channel)
                maxChange = (std::max)(maxChange, std::abs(output.picture[pixel][channel] - freshFrame[pixel][channel]));
            const auto contribution = static_cast<float>(maxChange) * (16.f / 255.f);
            const auto shown = (std::min)(contribution, 1.f);
            Check(matches(inspect[1][pixel], colour(shown, shown, shown)), "contribution differs from quantized production output");
            Check((maxChange != 0) == (reason == accepted), "inspector disagrees with actual stored contribution");
            Check(output.picture[pixel][3] == freshFrame[pixel][3], "inspected output moved alpha");
            changedPixels += maxChange != 0;
        }
        std::printf("Inspector %s: %zu pixels, %u changed, production picture/history unchanged by all three views\n",
                    name, freshFrame.size(), changedPixels);
    };

    verifyFrame("no previous", raw, changed, false, 0, false, .048f, base);
    verifyFrame("accepted with out-of-bounds edge", raw, changed, true, -2, false, .048f, accepted, 2);
    verifyFrame("expired", raw, changed, false, 0, false, .100f, colour(.48f, .48f, .48f));
    verifyFrame("no edit", raw, raw, true, 0, false, .048f, colour(.0f, .06f, .24f));
    verifyFrame("distrust mask", raw, changed, true, 0, true, .048f, colour(1.f, .08f, .08f));
    verifyFrame("previous raw colour mismatch", mismatch, changed, true, 0, false, .048f, colour(1.f, .08f, .78f));
    verifyFrame("accepted below quantization", raw, seed, true, 0, false, .048f, colour(1.f, 1.f, 1.f));
}

void VerifyHalfFlowCoherence(Fixture& fixture, bool inspect)
{
    constexpr unsigned probeColumn = 12;
    constexpr unsigned boundaryRow = 4;
    constexpr auto upperEdge = (boundaryRow - 1) * width + probeColumn;
    constexpr auto lowerEdge = boundaryRow * width + probeColumn;
    Picture raw, seed, fresh;
    raw.fill(Codes(80, 90, 100, 97));
    fresh.fill(Codes(120, 100, 110, 211));
    seed.fill(Codes(145, 100, 110, 128));
    seed[upperEdge - 2] = Codes(180, 100, 110, 128);
    seed[lowerEdge - 6] = Codes(180, 100, 110, 128);

    const auto vector = [](float offset) -> Flow::value_type
    {
        return {XMConvertFloatToHalf(offset), 0, XMConvertFloatToHalf(.9f), XMConvertFloatToHalf(1.f)};
    };
    Flow expanded;
    for (unsigned row = 0; row < height; ++row)
    {
        const float offset = row < boundaryRow - 1 ? 0.f : row == boundaryRow - 1 ? -2.f : row == boundaryRow ? -6.f : -8.f;
        std::fill_n(expanded.begin() + row * width, width, vector(offset));
    }
    HalfFlow layers;
    for (unsigned row = 0; row < height / 2; ++row)
        std::fill_n(layers.begin() + row * (width / 2), width / 2, vector(row < boundaryRow / 2 ? 0.f : -8.f));

    Inspection views;
    const auto run = [&](float offset, const Guides& guides)
    {
        fixture.Run(raw, seed, 0, false);
        return fixture.Run(raw, fresh, offset, true, false, inspect ? &views : nullptr, .048f, guides);
    };
    const auto check = [&](const Output& output, unsigned pixel, bool accepted, const char* error)
    {
        const int change = output.picture[pixel][0] - fresh[pixel][0];
        Check(accepted ? change > 0 : output.picture[pixel] == fresh[pixel], error);
        Check(output.picture[pixel][3] == fresh[pixel][3], "half-flow guard changed alpha");
        if (!accepted)
        {
            const auto freshEdit = XMConvertFloatToHalf(static_cast<float>(fresh[pixel][0] - raw[pixel][0]) / 255.f);
            Check(std::abs(output.history[pixel][0] - freshEdit) <= 1 && output.history[pixel][3] == XMConvertFloatToHalf(1.f),
                  "half-flow rejection did not store fresh edit only");
        }
        if (!inspect) return;
        const auto expected = accepted ? std::array{.1f, .86f, .23f, 1.f} : std::array{1.f, .08f, .08f, 1.f};
        const auto contribution = XMConvertFloatToHalf((std::min)(static_cast<float>(change) * (16.f / 255.f), 1.f));
        const auto participation = XMConvertFloatToHalf(accepted ? .86f : .16f);
        for (size_t channel = 0; channel < expected.size(); ++channel)
            Check(std::abs(views[0][pixel][channel] - XMConvertFloatToHalf(expected[channel])) <= 1,
                  "half-flow inspector did not report accepted or mask-rejected reason");
        Check(std::abs(views[1][pixel][0] - contribution) <= 1 && std::abs(views[2][pixel][1] - participation) <= 1,
              "half-flow inspector disagrees with stored contribution or participation");
    };

    const auto mixed = run(0, {&expanded, &layers});
    check(mixed, upperEdge, false, "interpolated −2 px vector leaked history across a motion boundary");
    check(mixed, lowerEdge, false, "interpolated −6 px vector leaked history across a motion boundary");
    check(mixed, upperEdge - width, true, "mixed field rejected coherent stationary neighbor");
    check(mixed, lowerEdge + width, true, "mixed field rejected coherent translating neighbor");
    for (auto& value : layers) value = vector(XMConvertHalfToFloat(value[0]) * .1875f);
    for (auto& value : expanded) value = vector(XMConvertHalfToFloat(value[0]) * .1875f);
    const auto supported = run(0, {&expanded, &layers});
    check(supported, upperEdge, true, "supported subpixel motion rejected because of the other layer");
    check(supported, lowerEdge, true, "supported subpixel motion rejected on translating layer");
    for (const float offset : {-2.f, -6.f, -8.f})
    {
        const auto coherent = run(offset, {});
        check(coherent, upperEdge, true, "coherent translation rejected beside synthetic occlusion");
        check(coherent, lowerEdge, true, "coherent translation rejected on synthetic occlusion row");
    }

    const auto missing = run(-8.f, {nullptr, nullptr, HalfFlowBinding::Missing});
    check(missing, lowerEdge, false, "absent half-flow SRV must fail closed");
    const auto wrongExtent = run(-8.f, {nullptr, nullptr, HalfFlowBinding::FullSize});
    check(wrongExtent, lowerEdge, false, "wrong-extent half-flow SRV must fail closed");
    HalfFlow nonfinite;
    nonfinite.fill(vector(-8.f));
    nonfinite[(boundaryRow / 2) * (width / 2) + probeColumn / 2][0] = 0x7e00;
    const auto invalid = run(-8.f, {nullptr, &nonfinite});
    check(invalid, lowerEdge, false, "non-finite contributing half-flow must fail closed");
    check(invalid, lowerEdge + 4, true, "invalid half-flow must not suppress unrelated surface history");
    std::puts("PASS: coherent translation, mixed-layer reveal, and absent/wrong-extent/non-finite half-flow guards");
}

void VerifyCoherentFlicker(Fixture& fixture, float delta, bool rawFlicker)
{
    constexpr float waveSeconds = .384f;
    constexpr unsigned measureCycles = 3;
    const auto framesPerCycle = static_cast<unsigned>(std::lround(waveSeconds / delta));
    double freshSquared = 0, correctedSquared = 0, correctedSum = 0;
    unsigned samples = 0, changed = 0;
    for (unsigned frame = 0; frame < (measureCycles + 3) * framesPerCycle; ++frame)
    {
        const auto angle = (6.283185307179586 * frame) / framesPerCycle;
        const int wave = static_cast<int>(std::lround(16 * std::sin(angle)));
        const int rawWave = rawFlicker ? wave : 0;
        const int editWave = rawFlicker ? 0 : wave;
        const int alpha = 80 + static_cast<int>(frame % 100);
        Picture raw, fresh;
        raw.fill(Codes(97 + rawWave, 139 + rawWave, 106 + rawWave, 255));
        fresh.fill(Codes(119 + rawWave + editWave, 111 + rawWave - editWave, 127 + rawWave + editWave, alpha));
        const auto output = fixture.Run(raw, fresh, 0, frame != 0, false, nullptr, delta);
        for (size_t pixel = 0; pixel < fresh.size(); ++pixel)
        {
            Check(output.picture[pixel][3] == fresh[pixel][3], "coherent sequence changed alpha");
            if (rawFlicker) Check(output.picture[pixel] == fresh[pixel], "mode 101 must not filter raw-picture changes");
            if (frame < 3 * framesPerCycle) continue;
            const int freshError = fresh[pixel][0] - 119;
            const int correctedError = output.picture[pixel][0] - 119;
            freshSquared += freshError * freshError;
            correctedSquared += correctedError * correctedError;
            correctedSum += correctedError;
            changed += output.picture[pixel] != fresh[pixel];
            ++samples;
        }
    }
    const double freshRms = std::sqrt(freshSquared / samples);
    const double correctedRms = std::sqrt(correctedSquared / samples);
    std::printf("RGBA8 coherent %s oscillation, %.0fms samples, %.0fms period: RMS=%.3f -> %.3f LSB, "
                "DC=%+.3f LSB, RGB changed=%.1f%%\n", rawFlicker ? "raw" : "NR edit", delta * 1000,
                waveSeconds * 1000, freshRms, correctedRms, correctedSum / samples, 100.0 * changed / samples);
    if (!rawFlicker)
    {
        Check(correctedRms <= .55 * freshRms, "green-compatible full-frame edits still exceed the temporal RMS budget");
        Check(std::abs(correctedSum / samples) <= .5, "coherent oscillation introduced a DC shift");
    }
}

void VerifyStepCadence(Fixture& fixture)
{
    Picture raw, before, after;
    raw.fill(Codes(97, 139, 106, 255));
    before.fill(Codes(119, 111, 127, 80));
    after.fill(Codes(143, 87, 151, 180));
    std::array<int, 3> errors{};
    constexpr std::array stepsPerInterval{8u, 4u, 2u};
    for (size_t cadence = 0; cadence < stepsPerInterval.size(); ++cadence)
    {
        const auto frames = stepsPerInterval[cadence];
        const float delta = .192f / frames;
        fixture.Run(raw, before, 0, false);
        int previous = before.front()[0];
        for (unsigned frame = 1; frame <= 2 * frames; ++frame)
        {
            const auto output = fixture.Run(raw, after, 0, true, false, nullptr, delta);
            const int red = output.picture.front()[0];
            Check(red >= previous && red <= after.front()[0], "persistent edit must converge without reversal or overshoot");
            previous = red;
            if (frame == frames) errors[cadence] = after.front()[0] - red;
        }
        Check(after.front()[0] - previous <= 2, "persistent edit must settle within 2 LSB after 384ms");
    }
    const auto [minimum, maximum] = std::minmax_element(errors.begin(), errors.end());
    std::printf("RGBA8 persistent 24 LSB edit step: 192ms remaining at 24/48/96ms samples = %d/%d/%d LSB\n",
                errors[0], errors[1], errors[2]);
    Check(*maximum - *minimum <= 1, "persistent edit response must depend on elapsed time, not source packet count");
}

std::vector<unsigned char> Load(const wchar_t* file)
{
    std::ifstream input(std::filesystem::path(file), std::ios::binary | std::ios::ate);
    Check(input.good(), "could not open production CSO");
    const auto length = input.tellg();
    Check(length >= 32 && length <= 1024 * 1024, "unexpected production CSO file size");
    std::vector<unsigned char> dxil(static_cast<size_t>(length));
    input.seekg(0);
    input.read(reinterpret_cast<char*>(dxil.data()), length);
    Check(input.good() && std::memcmp(dxil.data(), "DXBC", 4) == 0, "invalid production CSO container");
    return dxil;
}
}

int wmain(int argc, wchar_t** argv)
try
{
    Check(argc == 2 || argc == 3, "usage: NrFinishedResidualDxilWarpTests <production.cso> [inspector.cso]");
    const auto dxil = Load(argv[1]);
    std::printf("Input: %ls (%zu bytes)\n", argv[1], dxil.size());
    const auto inspectDxil = argc == 3 ? Load(argv[2]) : std::vector<unsigned char>{};
    if (argc == 3) std::printf("Inspector: %ls (%zu bytes)\n", argv[2], inspectDxil.size());
    Fixture fixture(dxil, inspectDxil);
    Verify(fixture, 0, false);
    Verify(fixture, 4, false);
    Verify(fixture, 4, true);
    VerifyFractionalVisibility(fixture);
    VerifyHalfFlowCoherence(fixture, argc == 3);
    VerifyCoherentFlicker(fixture, .048f, false);
    VerifyCoherentFlicker(fixture, .024f, false);
    VerifyCoherentFlicker(fixture, .048f, true);
    VerifyStepCadence(fixture);
    if (argc == 3)
    {
        VerifyInspector(fixture);
        std::puts("PASS: finished residual inspector DXIL executed on D3D12 WARP with scratch-only writes");
    }
    VerifyDisplayFormats(fixture, argc == 3);
    std::puts("PASS: finished residual production DXIL executed on D3D12 WARP");
    return 0;
}
catch (const std::exception& error)
{
    std::fprintf(stderr, "NOT PASSED: %s\n", error.what());
    return 1;
}
