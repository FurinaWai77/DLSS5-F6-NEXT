#define NOMINMAX
#include <d3d12.h>
#include <dxgi1_4.h>
#include <DirectXPackedVector.h>
#include <wrl/client.h>
#pragma warning(push)
#pragma warning(disable : 4324)
#include <shaders/dlssnr/DlssNr_DetailReuseConstants.h>
#pragma warning(pop)
#include <shaders/dlssnr/DlssNr_Common.h>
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
UINT width = 64, height = 32;
constexpr UINT srvCount = 9, uavCount = 5;
constexpr auto rgba16 = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr auto readState = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
constexpr auto writeState = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
using Pixel = std::array<uint16_t, 4>;
using Picture = std::vector<Pixel>;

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
    ComPtr<ID3D12PipelineState> reconstruction, compose, composeInPlace;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12DescriptorHeap> heap;
    ComPtr<ID3D12Resource> constants;
    UINT64 submission = 0;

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

    Texture MakeTexture(DXGI_FORMAT format, bool writable, bool halfSize = false, bool upload = false)
    {
        const D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, halfSize ? width / 2 : width,
            halfSize ? height / 2 : height, 1, 1, format, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN,
            writable ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE};
        Texture texture;
        texture.state = writable ? writeState : D3D12_RESOURCE_STATE_COPY_DEST;
        texture.resource = Resource(desc, D3D12_HEAP_TYPE_DEFAULT, texture.state);
        UINT64 bytes = 0;
        device->GetCopyableFootprints(&desc, 0, 1, 0, &texture.footprint, nullptr, nullptr, &bytes);
        texture.transfer = Buffer(bytes, writable && !upload);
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
        const auto waited = SUCCEEDED(registered) ? WaitForSingleObject(event, 60000) : WAIT_FAILED;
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

public:
    Fixture(const std::vector<unsigned char>& reconstructDxil, const std::vector<unsigned char>& composeDxil,
            const std::vector<unsigned char>& inPlaceDxil)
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
        Support(rgba16, true);
        Support(DXGI_FORMAT_R32_FLOAT, false);
        Support(DXGI_FORMAT_R16G16_FLOAT, false);
        Support(DXGI_FORMAT_R32G32_FLOAT, false);
        D3D12_FEATURE_DATA_FORMAT_SUPPORT typedLoad{rgba16};
        Hr(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &typedLoad, sizeof(typedLoad)), "typed load support");
        Check((typedLoad.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_LOAD) != 0, "FP16 typed UAV load unsupported");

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
        std::puts("Creating three archived production DXIL pipelines on D3D12 WARP");
        std::fflush(stdout);
        desc.CS = {reconstructDxil.data(), reconstructDxil.size()};
        Hr(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&reconstruction)), "create compact reconstruction DXIL pipeline");
        desc.CS = {composeDxil.data(), composeDxil.size()};
        Hr(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&compose)), "create ordinary scene DXIL pipeline");
        desc.CS = {inPlaceDxil.data(), inPlaceDxil.size()};
        Hr(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&composeInPlace)), "create in-place scene DXIL pipeline");

        D3D12_COMMAND_QUEUE_DESC queueDesc{D3D12_COMMAND_LIST_TYPE_DIRECT};
        Hr(device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&queue)), "create WARP queue");
        Hr(device->CreateCommandAllocator(queueDesc.Type, IID_PPV_ARGS(&allocator)), "create allocator");
        Hr(device->CreateCommandList(0, queueDesc.Type, allocator.Get(), nullptr, IID_PPV_ARGS(&list)), "create command list");
        Hr(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "create completion fence");
        const D3D12_DESCRIPTOR_HEAP_DESC heapDesc{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, srvCount + uavCount + 1,
                                                D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
        Hr(device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&heap)), "create production-layout table");
        constants = Buffer(std::max(sizeof(DlssNrDetailReuseConstants), sizeof(DlssNrConstants)), false);
    }

    template<class Params>
    void Dispatch(ID3D12PipelineState* shader, const Params& params, UINT w, UINT h,
                  const std::array<Texture*, srvCount>& inputs, const std::array<Texture*, uavCount>& targets)
    {
        auto handle = heap->GetCPUDescriptorHandleForHeapStart();
        const auto stride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        D3D12_SHADER_RESOURCE_VIEW_DESC nullSrv{};
        nullSrv.Format = rgba16;
        nullSrv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        nullSrv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        nullSrv.Texture2D.MipLevels = 1;
        for (auto* input : inputs)
        {
            if (input) Transition(*input, readState);
            device->CreateShaderResourceView(input ? input->resource.Get() : nullptr, input ? nullptr : &nullSrv, handle);
            handle.ptr += stride;
        }
        D3D12_UNORDERED_ACCESS_VIEW_DESC nullUav{};
        nullUav.Format = rgba16;
        nullUav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
        for (auto* target : targets)
        {
            if (target) Transition(*target, writeState);
            device->CreateUnorderedAccessView(target ? target->resource.Get() : nullptr, nullptr, target ? nullptr : &nullUav, handle);
            handle.ptr += stride;
        }
        void* mapped = nullptr;
        const D3D12_RANGE noRead{0, 0};
        Hr(constants->Map(0, &noRead, &mapped), "map archived-layout constants");
        std::memcpy(mapped, &params, sizeof(params));
        constants->Unmap(0, nullptr);
        const D3D12_CONSTANT_BUFFER_VIEW_DESC view{constants->GetGPUVirtualAddress(), static_cast<UINT>(sizeof(params))};
        device->CreateConstantBufferView(&view, handle);
        ID3D12DescriptorHeap* heaps[]{heap.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetComputeRootSignature(root.Get());
        list->SetPipelineState(shader);
        list->SetComputeRootDescriptorTable(0, heap->GetGPUDescriptorHandleForHeapStart());
        list->Dispatch((w + 7) / 8, (h + 7) / 8, 1);
    }

    void Retire()
    {
        Submit();
        Reset();
    }

    std::vector<Picture> Run(bool useInPlace, bool disableHistory, const char* name,
                             const std::filesystem::path& capture = {}, const std::filesystem::path& destination = {})
    {
        const bool grass = !capture.empty();
        std::ifstream rawFile, freshFile, nativeFile;
        std::ofstream outputFile;
        if (grass)
        {
            rawFile.open(capture / "stage-original.rgba16f", std::ios::binary);
            freshFile.open(capture / "stage-fresh.rgba16f", std::ios::binary);
            nativeFile.open(capture / "grass-input.bin", std::ios::binary);
            outputFile.open(destination, std::ios::binary);
            Check(rawFile && freshFile && nativeFile && outputFile, "open pinned grass source stage streams");
        }
        auto raw = MakeTexture(rgba16, false);
        auto fresh = MakeTexture(rgba16, false);
        auto depth = MakeTexture(DXGI_FORMAT_R32_FLOAT, false, !grass);
        auto nativeMotion = MakeTexture(grass ? DXGI_FORMAT_R32G32_FLOAT : DXGI_FORMAT_R16G16_FLOAT, false, !grass);
        auto compact = MakeTexture(rgba16, true, true);
        auto motionChange = MakeTexture(rgba16, true, true);
        std::array<Texture, 2> history, context, visibility;
        for (unsigned slot = 0; slot < 2; ++slot)
        {
            history[slot] = MakeTexture(rgba16, true, true);
            context[slot] = MakeTexture(rgba16, true, true);
            visibility[slot] = MakeTexture(rgba16, true);
        }
        auto picture = MakeTexture(rgba16, true, false, true);
        auto output = MakeTexture(rgba16, true);
        if (useInPlace) picture.transfer.Swap(output.transfer);
        auto pictureUpload = MakeTexture(rgba16, false);
        auto& corrected = useInPlace ? picture : output;
        Picture rawPixels(width * height), freshPixels(width * height), results(width * height);
        std::vector<float> depthPixels(width * height / (grass ? 1 : 4));
        std::vector<std::array<uint16_t, 2>> nativeMv(depthPixels.size());
        std::vector<std::array<float, 2>> decodedMv(grass ? depthPixels.size() : 0);
        const auto read = [](std::ifstream& stream, auto& plane) {
            Check(bool(stream.read(reinterpret_cast<char*>(plane.data()), plane.size() * sizeof(plane[0]))), "read complete grass plane");
        };
        std::vector<Picture> controls;
        size_t changed = 0, alphaChanged = 0;
        for (unsigned frame = 0; frame < (grass ? 90u : 3u); ++frame)
        {
            const bool prior = frame > 0 && !disableHistory;
            const unsigned current = frame % 2, previous = 1 - current;
            if (grass)
            {
                read(rawFile, rawPixels);
                read(freshFile, freshPixels);
                nativeFile.seekg(rawPixels.size() * sizeof(Pixel), std::ios::cur);
                read(nativeFile, depthPixels);
                read(nativeFile, nativeMv);
                if (frame == 0) std::fill(nativeMv.begin(), nativeMv.end(), std::array<uint16_t, 2>{});
            }
            else
            {
                const unsigned actorStart = frame < 2 ? 24 : 40;
                const unsigned actorEnd = actorStart + 16;
                const auto isActor = [&](unsigned xpos) { return xpos >= actorStart && xpos < actorEnd; };
                for (unsigned row = 0; row < height; ++row)
                    for (unsigned col = 0; col < width; ++col)
                    {
                        const size_t addr = row * width + col;
                        const float rawValue = isActor(col) ? .32f : .3f;
                        const float freshValue = isActor(col) ? .56f : frame ? .33f : .45f;
                        const auto pixel = [](float value) {
                            return Pixel{XMConvertFloatToHalf(value * .8f), XMConvertFloatToHalf(value),
                                         XMConvertFloatToHalf(value * .7f), XMConvertFloatToHalf(.875f)};
                        };
                        rawPixels[addr] = pixel(rawValue);
                        freshPixels[addr] = pixel(freshValue);
                    }
                for (unsigned row = 0; row < height / 2; ++row)
                    for (unsigned col = 0; col < width / 2; ++col)
                    {
                        const size_t addr = row * (width / 2) + col;
                        const bool actor = isActor(col * 2 + 1);
                        depthPixels[addr] = actor ? .8f : .4f;
                        nativeMv[addr] = {XMConvertFloatToHalf(frame == 2 && actor ? -8.0f : 0.0f), 0};
                    }
            }
            Upload(raw, rawPixels);
            Upload(fresh, freshPixels);
            Upload(depth, depthPixels);
            if (grass)
            {
                std::transform(nativeMv.begin(), nativeMv.end(), decodedMv.begin(), [](const auto& vector) {
                    return std::array<float, 2>{XMConvertHalfToFloat(vector[0]), XMConvertHalfToFloat(vector[1])};
                });
                Upload(nativeMotion, decodedMv);
            }
            else Upload(nativeMotion, nativeMv);
            if (useInPlace)
            {
                Upload(pictureUpload, freshPixels);
                Transition(pictureUpload, D3D12_RESOURCE_STATE_COPY_SOURCE);
                Transition(picture, D3D12_RESOURCE_STATE_COPY_DEST);
                list->CopyResource(picture.resource.Get(), pictureUpload.resource.Get());
            }
            DlssNrDetailReuseConstants detail{};
            detail.Mode = DlssNrDetailReuse_FeedbackResolve;
            detail.WorkWidth = width / 2;
            detail.WorkHeight = height / 2;
            detail.MotionWidth = detail.DepthWidth = grass ? width : width / 2;
            detail.MotionHeight = detail.DepthHeight = grass ? height : height / 2;
            detail.DepthInverted = 1;
            detail.MvScaleX = detail.MvScaleY = grass ? 1.0f : .5f;
            detail.DepthTolerance = .4f;
            detail.ClipGamma = .19f;
            detail.MotionReject = 34.17f;
            detail.SceneColourContract = grass ? 0u : 256u;
            detail.ScenePictureWidth = width;
            detail.ScenePictureHeight = height;
            detail.TemporalMode = 2;
            detail.Reconstruction = 3;
            detail.ReconstructionStrength = grass ? 1.0f : .85f;
            detail.ReconstructionSpatial = grass ? 1.0f : .45f;
            detail.ReconstructionResponse = grass ? .57f : .75f;
            detail.ReconstructionFinalStabilityMix = grass ? 0.0f : .5f;
            detail.FeedbackDeltaSeconds = 1.f / 30.f;
            detail.FeedbackStabilitySeconds = grass ? .25f : .1f;
            detail.FeedbackHistoryValid = prior;
            detail.SigmaFloor = .01f;
            detail.FeedbackDurationSeconds = .556f;
            detail.FeedbackMaxAgeSeconds = 5.f;
            detail.FeedbackStrength = .94f;
            Dispatch(reconstruction.Get(), detail, width / 2, height / 2,
                     {&raw, &fresh, &history[previous], &context[previous], &nativeMotion, &depth, &raw},
                     {&compact, &history[current], &context[current], &motionChange});
            Retire();

            DlssNrConstants scene{};
            scene.Width = width;
            scene.Height = height;
            scene.GuideWidth = detail.MotionWidth;
            scene.GuideHeight = detail.MotionHeight;
            scene.MvScaleX = scene.MvScaleY = detail.MvScaleX;
            scene.sceneDepth = {0, 0, detail.DepthWidth, detail.DepthHeight, 0, 0, 1, detail.DepthTolerance};
            scene.OriginalIsGameColour = grass ? 0u : 1u;
            scene.ColourStrength = detail.ClipGamma;
            scene.SceneMotionTolerance = detail.MotionReject;
            scene.MaxRatio = 8.0f;
            scene.Mode = prior ? (useInPlace ? DlssNrMode_LightComposeInPlace : DlssNrMode_LightCompose) : DlssNrMode_LightVisibilitySeed;
            if (prior)
            {
                Dispatch(useInPlace ? composeInPlace.Get() : compose.Get(), scene, width, height,
                         {&context[current], &compact, useInPlace ? nullptr : &fresh, &depth,
                          &raw, &visibility[previous], &nativeMotion, &motionChange}, {&corrected, &visibility[current]});
                CopyForReadback(corrected);
                Retire();
                Read(corrected, results);
            }
            else
            {
                Dispatch(compose.Get(), scene, width, height, {&raw, nullptr, nullptr, &depth, &raw, nullptr, &nativeMotion},
                         {&visibility[current]});
                Retire();
                results = freshPixels;
            }
            for (size_t pixel = 0; pixel < results.size(); ++pixel)
            {
                changed += results[pixel] != freshPixels[pixel];
                alphaChanged += results[pixel][3] != freshPixels[pixel][3];
            }
            if (grass)
            {
                outputFile.write(reinterpret_cast<const char*>(results.data()), results.size() * sizeof(Pixel));
                Check(bool(outputFile), "write grass output");
                continue;
            }
            controls.push_back(results);
            const auto sample = [&](unsigned xpos) {
                const auto addr = (height / 2) * width + xpos;
                const auto result = results[addr];
                Check(result[3] == freshPixels[addr][3], "scene alpha changed");
                return XMConvertHalfToFloat(result[1]) - XMConvertHalfToFloat(freshPixels[addr][1]);
            };
            const auto unchanged = sample(12), reveal = sample(32);
            std::printf("%s frame=%u scene_delta=%+.8f actor_probe_delta=%+.8f\n", name, frame, unchanged, reveal);
            if (prior && frame == 1) Check(unchanged > .01f, "stationary positive control did not reuse lighting");
            if (prior && frame == 2)
            {
                const auto revealAddress = (height / 2) * width + 32;
                Check(unchanged > .01f && results[revealAddress] == freshPixels[revealAddress],
                      "actor reveal failed RGBA fresh fallback");
            }
            if (!prior) Check(unchanged == 0.0f && reveal == 0.0f, "seed/history-disabled result was not fresh");
        }
        Check(alphaChanged == 0, "alpha changed in the output sequence");
        if (grass)
        {
            Check(rawFile.peek() == EOF && freshFile.peek() == EOF && nativeFile.peek() == EOF, "extra grass input frames");
            Check(changed > 0, "grass history did not change any pixel");
        }
        std::printf("%s changed_pixels=%zu changed_alpha=%zu\n", name, changed, alphaChanged);
        return controls;
    }
};

std::vector<unsigned char> Blob(const wchar_t* path)
{
    std::ifstream file(std::filesystem::path(path), std::ios::binary);
    std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(file)), {});
    Check(bytes.size() > 4 && std::memcmp(bytes.data(), "DXBC", 4) == 0, "invalid archived blob");
    return bytes;
}
}

int wmain(int argc, wchar_t** argv)
try
{
    Check(argc == 4 || argc == 6, "usage: fixture reconstruction.cso scene.cso scene-in-place.cso [capture output]");
    if (argc == 6) { width = 640; height = 360; }
    Fixture fixture(Blob(argv[1]), Blob(argv[2]), Blob(argv[3]));
    if (argc == 6) fixture.Run(false, false, "grass", argv[4], argv[5]);
    else
    {
        const auto ordinary = fixture.Run(false, false, "ordinary");
        const auto inPlace = fixture.Run(true, false, "in-place");
        Check(ordinary == inPlace, "ordinary and in-place differ across control frames");
        fixture.Run(false, true, "history-off");
        std::puts("ordinary/in-place bit-identical across all control pixels");
    }
    return 0;
}
catch (const std::exception& failure)
{
    std::fprintf(stderr, "%s\n", failure.what());
    return 1;
}
