#include <d3d12.h>
#include <dxgi1_4.h>
#include <DirectXPackedVector.h>
#include <wrl/client.h>
#include <motion/OpticalFlow_Dx12.h>
#include <motion/TrustMask_Dx12.h>
#include <shaders/dlssnr/DlssNr_DetailReuseConstants.h>
#include <shaders/dlssnr/DlssNr_ZzzFinishedResidual.h>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace
{
using Microsoft::WRL::ComPtr;
using DirectX::PackedVector::XMConvertFloatToHalf;
using DirectX::PackedVector::XMConvertHalfToFloat;
constexpr UINT Width = 640, Height = 360, Pixels = Width * Height, Frames = 90;
constexpr UINT SrvCount = 9, UavCount = 5;
constexpr auto Float4 = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr auto MaskFormat = DXGI_FORMAT_R8_UNORM;
constexpr auto ReadState = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
constexpr auto ReadBoth = ReadState | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
constexpr auto WriteState = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
using Pixel = std::array<uint16_t, 4>;
using Picture = std::vector<Pixel>;
using Mask = std::vector<uint8_t>;

void Check(bool passed, const char* action)
{
    if (!passed) throw std::runtime_error(action);
}

void Hr(HRESULT status, const char* action)
{
    if (FAILED(status))
    {
        std::fprintf(stderr, "%s: 0x%08lx\n", action, static_cast<unsigned long>(status));
        throw std::runtime_error(action);
    }
}

struct Texture
{
    ComPtr<ID3D12Resource> resource, buffer;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
    D3D12_RESOURCE_STATES state{};
};

struct GuideDump
{
    Picture motion = Picture(Pixels), half = Picture(Pixels / 4);
    Mask distrust = Mask(Pixels / 4, 255);
};

struct FrameReceipt
{
    bool guidesReady, mode101Recorded;
    std::optional<unsigned> historyFrame;
};

Picture ApproximateIdealHalfFlow(const Picture& full)
{
    Picture half(Pixels / 4);
    for (UINT row = 0; row < Height; row += 2)
        for (UINT column = 0; column < Width; column += 2)
        {
            const auto top = row * Width + column;
            const auto bottom = top + Width;
            const auto center = [&](UINT channel) {
                return XMConvertFloatToHalf(.25f * (XMConvertHalfToFloat(full[top][channel]) +
                    XMConvertHalfToFloat(full[top + 1][channel]) + XMConvertHalfToFloat(full[bottom][channel]) +
                    XMConvertHalfToFloat(full[bottom + 1][channel])));
            };
            half[(row / 2) * (Width / 2) + column / 2] = {center(0), center(1), 0, 0};
        }
    return half;
}

class Fixture
{
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> shader;
    ComPtr<ID3D12DescriptorHeap> heap;
    ComPtr<ID3D12Resource> constants;
    std::array<Texture, 2> raw, edit;
    Texture fresh, final, defaultMotion, defaultHalfFlow, defaultMask;
    OpticalFlowDx12 flow;
    TrustMaskDx12 trust;
    const bool runtimeWarmup;
    UINT64 submission = 0;
    unsigned index = 0;
    std::optional<unsigned> publishedFrame;

    ComPtr<ID3D12Resource> Resource(const D3D12_RESOURCE_DESC& desc, D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state)
    {
        D3D12_HEAP_PROPERTIES properties{};
        properties.Type = type;
        properties.CreationNodeMask = properties.VisibleNodeMask = 1;
        ComPtr<ID3D12Resource> resource;
        Hr(device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr,
                                           IID_PPV_ARGS(&resource)), "create WARP resource");
        return resource;
    }

    ComPtr<ID3D12Resource> Buffer(UINT64 bytes, bool readback)
    {
        const D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_BUFFER, 0, bytes, 1, 1, 1,
            DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
        return Resource(desc, readback ? D3D12_HEAP_TYPE_READBACK : D3D12_HEAP_TYPE_UPLOAD,
                        readback ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_GENERIC_READ);
    }

    Texture TransferView(ID3D12Resource* resource, D3D12_RESOURCE_STATES state, bool readback)
    {
        Texture texture;
        texture.resource = resource;
        texture.state = state;
        const auto desc = resource->GetDesc();
        UINT64 bytes = 0;
        device->GetCopyableFootprints(&desc, 0, 1, 0, &texture.layout, nullptr, nullptr, &bytes);
        texture.buffer = Buffer(bytes, readback);
        return texture;
    }

    Texture MakeTexture(DXGI_FORMAT format, bool writable, bool half = false)
    {
        const D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0,
            half ? Width / 2 : Width, half ? Height / 2 : Height, 1, 1, format, {1, 0},
            D3D12_TEXTURE_LAYOUT_UNKNOWN,
            writable ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE};
        const auto state = writable ? WriteState : D3D12_RESOURCE_STATE_COPY_DEST;
        const auto resource = Resource(desc, D3D12_HEAP_TYPE_DEFAULT, state);
        return TransferView(resource.Get(), state, writable);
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

    void Copy(Texture& texture, bool readback)
    {
        const D3D12_TEXTURE_COPY_LOCATION gpu{texture.resource.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        D3D12_TEXTURE_COPY_LOCATION cpu{texture.buffer.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        cpu.PlacedFootprint = texture.layout;
        list->CopyTextureRegion(readback ? &cpu : &gpu, 0, 0, 0, readback ? &gpu : &cpu, nullptr);
    }

    template<typename Value>
    void Upload(Texture& texture, const std::vector<Value>& image)
    {
        const auto& shape = texture.layout.Footprint;
        const size_t rowBytes = shape.Width * sizeof(Value);
        const D3D12_RANGE noRead{0, 0};
        void* mapped = nullptr;
        Hr(texture.buffer->Map(0, &noRead, &mapped), "map upload buffer");
        for (UINT row = 0; row < shape.Height; ++row)
            std::memcpy(static_cast<uint8_t*>(mapped) + row * shape.RowPitch,
                        image.data() + row * shape.Width, rowBytes);
        texture.buffer->Unmap(0, nullptr);
        Transition(texture, D3D12_RESOURCE_STATE_COPY_DEST);
        Copy(texture, false);
        Transition(texture, ReadState);
    }

    template<typename Value>
    void Read(const Texture& texture, std::vector<Value>& image)
    {
        const auto& shape = texture.layout.Footprint;
        const size_t rowBytes = shape.Width * sizeof(Value);
        const D3D12_RANGE range{0, (shape.Height - 1) * shape.RowPitch + rowBytes};
        const D3D12_RANGE noWrite{0, 0};
        void* mapped = nullptr;
        Hr(texture.buffer->Map(0, &range, &mapped), "map retired readback buffer");
        for (UINT row = 0; row < shape.Height; ++row)
            std::memcpy(image.data() + row * shape.Width,
                        static_cast<const uint8_t*>(mapped) + row * shape.RowPitch, rowBytes);
        texture.buffer->Unmap(0, &noWrite);
    }

    Texture Dump(ID3D12Resource* resource, D3D12_RESOURCE_STATES state)
    {
        auto result = TransferView(resource, state, true);
        Transition(result, D3D12_RESOURCE_STATE_COPY_SOURCE);
        Copy(result, true);
        Transition(result, state);
        return result;
    }

    void Submit()
    {
        Hr(list->Close(), "close WARP command list");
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
            std::fprintf(stderr, "WARP submission %llu did not retire, HRESULT=0x%08lx, wait=%lu\n", submission,
                         static_cast<unsigned long>(registered), waited);
            std::_Exit(1);
        }
        Hr(device->GetDeviceRemovedReason(), "WARP device after queue retirement");
    }

    void InitShader(const std::vector<uint8_t>& dxil)
    {
        constexpr D3D12_DESCRIPTOR_RANGE1 ranges[]{
            {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, SrvCount, 0, 0, D3D12_DESCRIPTOR_RANGE_FLAG_NONE, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND},
            {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, UavCount, 0, 0, D3D12_DESCRIPTOR_RANGE_FLAG_NONE, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND},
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
        ComPtr<ID3DBlob> serialized;
        Hr(D3D12SerializeVersionedRootSignature(&signature, &serialized, nullptr), "serialize mode 101 root signature");
        Hr(device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&root)),
           "create mode 101 root signature");
        D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = root.Get();
        desc.CS = {dxil.data(), dxil.size()};
        Hr(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&shader)), "create mode 101 pipeline");
    }

    void Dispatch(ID3D12Resource* motion, ID3D12Resource* mask, ID3D12Resource* halfFlow, bool history)
    {
        auto handle = heap->GetCPUDescriptorHandleForHeapStart();
        const auto stride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        auto* current = raw[index].resource.Get();
        const bool bindPrevious = history || !runtimeWarmup;
        ID3D12Resource* inputs[SrvCount]{current, fresh.resource.Get(),
                                         bindPrevious ? edit[index ^ 1u].resource.Get() : nullptr, motion, mask,
                                         bindPrevious ? raw[index ^ 1u].resource.Get() : nullptr, halfFlow, current, current};
        D3D12_SHADER_RESOURCE_VIEW_DESC nullHistory{};
        nullHistory.Format = Float4;
        nullHistory.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        nullHistory.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        nullHistory.Texture2D.MipLevels = 1;
        for (auto* resource : inputs)
        {
            device->CreateShaderResourceView(resource, resource ? nullptr : &nullHistory, handle);
            handle.ptr += stride;
        }
        ID3D12Resource* outputs[UavCount]{final.resource.Get(), edit[index].resource.Get(),
                                          final.resource.Get(), final.resource.Get(), final.resource.Get()};
        for (auto* resource : outputs)
        {
            device->CreateUnorderedAccessView(resource, nullptr, nullptr, handle);
            handle.ptr += stride;
        }
        DlssNrDetailReuseConstants params{};
        params.Mode = DlssNr::ZzzFinishedResidual::Mode;
        params.WorkWidth = Width;
        params.WorkHeight = Height;
        params.SceneColourContract = 2u;
        params.ClipGamma = .12f;
        params.FeedbackDeltaSeconds = bindPrevious ? 1.0f / 30.0f : 0.f;
        params.FeedbackHistoryValid = history ? 1u : 0u;
        params.FeedbackStabilitySeconds = .1f;
        params.ReconstructionStrength = .85f;
        params.ReconstructionSpatial = .45f;
        params.ReconstructionResponse = .75f;
        void* mapped = nullptr;
        const D3D12_RANGE noRead{0, 0};
        Hr(constants->Map(0, &noRead, &mapped), "map mode 101 constants");
        std::memcpy(mapped, &params, sizeof(params));
        constants->Unmap(0, nullptr);
        const D3D12_CONSTANT_BUFFER_VIEW_DESC view{constants->GetGPUVirtualAddress(), sizeof(params)};
        device->CreateConstantBufferView(&view, handle);
        ID3D12DescriptorHeap* heaps[]{heap.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetComputeRootSignature(root.Get());
        list->SetPipelineState(shader.Get());
        list->SetComputeRootDescriptorTable(0, heap->GetGPUDescriptorHandleForHeapStart());
        list->Dispatch((Width + 7) / 8, (Height + 7) / 8, 1);
    }

  public:
    Fixture(const std::vector<uint8_t>& dxil, bool ideal, bool runtimeWarmup) : runtimeWarmup(runtimeWarmup)
    {
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter1> warp;
        Hr(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "create DXGI factory");
        Hr(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)), "enumerate software adapter");
        DXGI_ADAPTER_DESC1 adapter{};
        Hr(warp->GetDesc1(&adapter), "read WARP adapter flags");
        Check((adapter.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0, "refusing a non-software adapter");
        std::printf("WARP adapter: %ls\n", adapter.Description);
        Hr(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)), "create WARP device");
        InitShader(dxil);
        const D3D12_COMMAND_QUEUE_DESC queueDesc{D3D12_COMMAND_LIST_TYPE_DIRECT};
        Hr(device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&queue)), "create WARP queue");
        Hr(device->CreateCommandAllocator(queueDesc.Type, IID_PPV_ARGS(&allocator)), "create allocator");
        Hr(device->CreateCommandList(0, queueDesc.Type, allocator.Get(), nullptr, IID_PPV_ARGS(&list)), "create command list");
        Hr(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "create completion fence");
        const D3D12_DESCRIPTOR_HEAP_DESC heapDesc{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, SrvCount + UavCount + 1,
                                                D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0};
        Hr(device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&heap)), "create mode 101 table");
        constants = Buffer(sizeof(DlssNrDetailReuseConstants), false);
        fresh = MakeTexture(Float4, false);
        defaultMotion = MakeTexture(Float4, false);
        defaultHalfFlow = MakeTexture(Float4, false, true);
        defaultMask = MakeTexture(MaskFormat, false, true);
        final = MakeTexture(Float4, true);
        for (auto& texture : raw) texture = MakeTexture(Float4, false);
        for (auto& texture : edit) texture = MakeTexture(Float4, true);
        if (!runtimeWarmup) Upload(raw[1], Picture(Pixels));
        Upload(defaultMotion, Picture(Pixels));
        Upload(defaultHalfFlow, Picture(Pixels / 4));
        Upload(defaultMask, Mask(Pixels / 4, ideal ? 0 : 255));
        if (!ideal)
        {
            if (!flow.InitForFinishedPicture(device.Get())) throw std::runtime_error(flow.Error());
            if (!trust.Init(device.Get())) throw std::runtime_error(trust.Error());
        }
    }

    FrameReceipt Frame(const Picture& original, const Picture& unfiltered, unsigned frame,
                       const GuideDump* ideal, Picture& result, GuideDump* dump)
    {
        Upload(raw[index], original);
        Upload(fresh, unfiltered);
        auto* motion = defaultMotion.resource.Get();
        auto* halfFlow = defaultHalfFlow.resource.Get();
        auto* distrust = defaultMask.resource.Get();
        bool guidesReady = false;
        if (ideal)
        {
            Upload(defaultMotion, ideal->motion);
            Upload(defaultHalfFlow, ideal->half);
        }
        else
        {
            if (!flow.Dispatch(list.Get(), raw[index].resource.Get(), Float4, nullptr, DXGI_FORMAT_UNKNOWN, true,
                               OpticalFlowDx12::Encoding::Srgb)) throw std::runtime_error(flow.Error());
            Check(flow.FlowValid() == (frame != 0), "unexpected optical flow warm-up or gap");
            if (flow.FlowValid())
            {
                TrustMaskDx12::Inputs inputs{};
                inputs.flow = flow.Flow();
                inputs.flowWidth = flow.FlowWidth();
                inputs.flowHeight = flow.FlowHeight();
                inputs.fullPerFlow = 2.f;
                inputs.lumaNow = flow.LumaOfLastFrame();
                inputs.lumaBefore = flow.LumaOfFrameBefore();
                inputs.sceneCut = flow.SceneCutFlag();
                Check(inputs.sceneCut != nullptr, "production cut flag absent");
                if (!trust.Dispatch(list.Get(), inputs)) throw std::runtime_error(trust.Error());
                if (!trust.BuildGuides(list.Get(), inputs, Width, Height)) throw std::runtime_error(trust.Error());
                motion = trust.GuideMotion();
                halfFlow = inputs.flow;
                distrust = trust.Mask();
                Check(motion && halfFlow && distrust && !trust.GuideDepth() && inputs.flowWidth == Width / 2 &&
                      inputs.flowHeight == Height / 2, "unexpected production guide set");
                const auto motionDesc = motion->GetDesc();
                const auto halfFlowDesc = halfFlow->GetDesc();
                const auto maskDesc = distrust->GetDesc();
                Check(motionDesc.Format == Float4 && motionDesc.Width == Width && motionDesc.Height == Height &&
                      halfFlowDesc.Format == Float4 && halfFlowDesc.Width == Width / 2 && halfFlowDesc.Height == Height / 2 &&
                      maskDesc.Format == MaskFormat && maskDesc.Width == Width / 2 && maskDesc.Height == Height / 2,
                      "unexpected production guide formats and extents");
                guidesReady = true;
            }
        }
        const bool record = !runtimeWarmup || guidesReady;
        const bool history = record && publishedFrame && *publishedFrame + 1 == frame;
        const FrameReceipt receipt{guidesReady, record, history ? publishedFrame : std::nullopt};
        Texture freshOutput;
        if (record)
        {
            if (history || !runtimeWarmup) Transition(edit[index ^ 1u], ReadState);
            Transition(edit[index], WriteState);
            Transition(final, WriteState);
            Dispatch(motion, distrust, halfFlow, history);
            if (history || !runtimeWarmup) Transition(edit[index ^ 1u], WriteState);
            Transition(final, D3D12_RESOURCE_STATE_COPY_SOURCE);
            Copy(final, true);
        }
        else
            freshOutput = Dump(fresh.resource.Get(), ReadState);
        std::array<Texture, 3> views;
        if (dump && guidesReady)
            views = {Dump(motion, ReadState), Dump(halfFlow, ReadBoth), Dump(distrust, ReadBoth)};
        Submit();
        Read(record ? final : freshOutput, result);
        if (dump && guidesReady)
        {
            Read(views[0], dump->motion);
            Read(views[1], dump->half);
            Read(views[2], dump->distrust);
        }
        Hr(allocator->Reset(), "reset retired allocator");
        Hr(list->Reset(allocator.Get(), nullptr), "reset retired command list");
        if (record)
        {
            index ^= 1u;
            publishedFrame = frame;
        }
        std::printf("frame=%u history=%d productionGuideAndHalfFlowBound=%d distrustedShareDelayed=%g\n", frame, history,
                    guidesReady && record, trust.DistrustedShare());
        std::fflush(stdout);
        return receipt;
    }
};

template<typename Value>
void ReadFrame(std::ifstream& stream, std::vector<Value>& values)
{
    stream.read(reinterpret_cast<char*>(values.data()), values.size() * sizeof(Value));
    Check(stream.good(), "read complete input frame");
}

template<typename Value>
void WriteFrame(std::ofstream& stream, const std::vector<Value>& values)
{
    stream.write(reinterpret_cast<const char*>(values.data()), values.size() * sizeof(Value));
    Check(stream.good(), "write complete output frame");
}
}

int wmain(int argc, wchar_t** argv)
try
{
    Check(argc == 5 || argc == 6, "shader capture output-dir production|production-dump|ideal [runtime-warmup]");
    const std::wstring_view mode(argv[4]);
    const bool ideal = mode == L"ideal", dump = mode == L"production-dump";
    Check(ideal || dump || mode == L"production", "invalid guide mode");
    const bool runtimeWarmup = argc == 6;
    Check(!runtimeWarmup || (!ideal && std::wstring_view(argv[5]) == L"runtime-warmup"),
          "runtime-warmup requires production guides");
    std::ifstream shader(std::filesystem::path(argv[1]), std::ios::binary);
    const std::vector<uint8_t> dxil((std::istreambuf_iterator<char>(shader)), {});
    Check(dxil.size() > 4 && std::memcmp(dxil.data(), "DXBC", 4) == 0, "invalid mode 101 shader");
    const std::filesystem::path source(argv[2]), output(argv[3]);
    std::ifstream original(source / "stage-original.rgba16f", std::ios::binary);
    std::ifstream fresh(source / "stage-fresh.rgba16f", std::ios::binary);
    std::ofstream final(output / "stage-final.rgba16f", std::ios::binary);
    Check(original.good() && fresh.good() && final.good(), "open captured colour inputs and replay output");
    std::ifstream idealInput;
    if (ideal) idealInput.open(source / "grass-input.bin", std::ios::binary);
    std::ofstream fullGuide, halfGuide, maskGuide;
    if (dump || ideal)
    {
        fullGuide.open(output / "guide-motion.rgba16f", std::ios::binary);
        halfGuide.open(output / "guide-flow-half.rgba16f", std::ios::binary);
        maskGuide.open(output / "guide-distrust.r8", std::ios::binary);
    }
    std::ofstream historyTrace;
    if (runtimeWarmup)
    {
        historyTrace.open(output / "history-start.csv");
        historyTrace << "frame,production_guides_ready,mode101_recorded,history_frame,output_equals_fresh\n";
        Check(historyTrace.good(), "open runtime warm-up receipt");
    }

    Fixture fixture(dxil, ideal, runtimeWarmup);
    Picture raw(Pixels), unfiltered(Pixels), result(Pixels);
    std::vector<std::array<uint16_t, 2>> vectors(Pixels);
    GuideDump guides;
    if (ideal) guides.distrust = Mask(Pixels / 4, 0);
    for (unsigned frame = 0; frame < Frames; ++frame)
    {
        ReadFrame(original, raw);
        ReadFrame(fresh, unfiltered);
        if (ideal)
        {
            idealInput.seekg(Pixels * (sizeof(Pixel) + sizeof(float)), std::ios::cur);
            ReadFrame(idealInput, vectors);
            for (size_t pixel = 0; pixel < Pixels; ++pixel)
                guides.motion[pixel] = {vectors[pixel][0], vectors[pixel][1], 0, 0};
            guides.half = ApproximateIdealHalfFlow(guides.motion);
        }
        const auto receipt = fixture.Frame(raw, unfiltered, frame, ideal ? &guides : nullptr, result, dump ? &guides : nullptr);
        if (!receipt.historyFrame) Check(result == unfiltered, "frame without prior history did not match fresh");
        if (runtimeWarmup)
        {
            historyTrace << frame << ',' << receipt.guidesReady << ',' << receipt.mode101Recorded << ',';
            if (receipt.historyFrame) historyTrace << *receipt.historyFrame;
            historyTrace << ',' << (result == unfiltered) << '\n';
            Check(historyTrace.good(), "write runtime warm-up receipt");
        }
        WriteFrame(final, result);
        if (dump || ideal)
        {
            WriteFrame(fullGuide, guides.motion);
            WriteFrame(halfGuide, guides.half);
            WriteFrame(maskGuide, guides.distrust);
        }
    }
    Check(original.peek() == EOF && fresh.peek() == EOF && (!ideal || idealInput.peek() == EOF),
          "unexpected trailing input frames");
    std::printf("PASS: %u WARP frames; guide source=%s\n", Frames,
                ideal ? "ideal full motion + approximated half-flow support" : "production SM6 finished-picture flow");
    return 0;
}
catch (const std::exception& error)
{
    std::fprintf(stderr, "FAIL: %s\n", error.what());
    return 1;
}
