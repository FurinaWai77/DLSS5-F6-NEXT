#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d12.h>
#include <dxgi1_4.h>
#include <DirectXPackedVector.h>
#include <wrl/client.h>
#include <motion/OpticalFlow_Dx12.h>
#include <motion/TrustMask_Dx12.h>
#include <runtime/NrPresentationOutput.h>
#include <shaders/dlssnr/DlssNr_ColourEncoding.h>
#include <shaders/dlssnr/DlssNr_PresentFb16.h>
#include <shaders/dlssnr/DlssNr_ZzzFinishedResidual.h>
#include <upscalers/GameRoutePolicy.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace
{
using Microsoft::WRL::ComPtr;
using DirectX::PackedVector::XMConvertFloatToHalf;
using DirectX::PackedVector::XMConvertHalfToFloat;
using Pixel = std::array<float, 4>;
using Packed = std::vector<unsigned char>;
constexpr UINT width = 35, height = 21;
using Picture = std::array<Pixel, width * height>;

void Check(bool valid, const char* message)
{
    if (!valid) throw std::runtime_error(message);
}

void Hr(HRESULT result, const char* operation)
{
    if (SUCCEEDED(result)) return;
    std::fprintf(stderr, "%s: 0x%08lx\n", operation, static_cast<unsigned long>(result));
    throw std::runtime_error(operation);
}

struct Format
{
    DXGI_FORMAT id;
    UINT pixelBytes;
    uint32_t colourContract;
    const char* name;

    Packed Encode(std::span<const Pixel> picture) const
    {
        Packed result(picture.size() * pixelBytes);
        for (size_t index = 0; index < picture.size(); ++index)
        {
            const auto& pixel = picture[index];
            auto* dest = result.data() + index * pixelBytes;
            if (id == DXGI_FORMAT_R16G16B16A16_FLOAT)
            {
                std::array<uint16_t, 4> halves;
                for (size_t channel = 0; channel < halves.size(); ++channel)
                    halves[channel] = XMConvertFloatToHalf(pixel[channel]);
                std::memcpy(dest, halves.data(), pixelBytes);
            }
            else if (id == DXGI_FORMAT_R10G10B10A2_UNORM)
            {
                uint32_t bits = static_cast<uint32_t>(std::lround(pixel[3] * 3.0f)) << 30u;
                for (size_t channel = 0; channel < 3; ++channel)
                    bits |= static_cast<uint32_t>(std::lround(pixel[channel] * 1023.0f)) << (10u * channel);
                std::memcpy(dest, &bits, pixelBytes);
            }
            else
            {
                for (size_t channel = 0; channel < pixel.size(); ++channel)
                    dest[channel] = static_cast<unsigned char>(std::lround(pixel[channel] * 255.0f));
            }
        }
        return result;
    }

    float Red(const Packed& picture, size_t index) const
    {
        const auto* source = picture.data() + index * pixelBytes;
        if (id == DXGI_FORMAT_R16G16B16A16_FLOAT)
        {
            uint16_t value;
            std::memcpy(&value, source, sizeof(value));
            return XMConvertHalfToFloat(value);
        }
        if (id == DXGI_FORMAT_R10G10B10A2_UNORM)
        {
            uint32_t value;
            std::memcpy(&value, source, sizeof(value));
            return static_cast<float>(value & 1023u) / 1023.0f;
        }
        return static_cast<float>(*source) / 255.0f;
    }

    bool SamePixel(const Packed& lhs, const Packed& rhs, size_t index) const
    {
        return std::memcmp(lhs.data() + index * pixelBytes, rhs.data() + index * pixelBytes, pixelBytes) == 0;
    }

    bool SameAlpha(const Packed& lhs, const Packed& rhs, size_t index) const
    {
        const size_t end = (index + 1) * pixelBytes;
        if (id == DXGI_FORMAT_R10G10B10A2_UNORM) return ((lhs[end - 1] ^ rhs[end - 1]) & 0xc0u) == 0;
        if (id == DXGI_FORMAT_R16G16B16A16_FLOAT && lhs[end - 2] != rhs[end - 2]) return false;
        return lhs[end - 1] == rhs[end - 1];
    }
};

constexpr Format fp16{DXGI_FORMAT_R16G16B16A16_FLOAT, 8, 2, "RGBA16F"};
constexpr std::array formats{
    Format{DXGI_FORMAT_R8G8B8A8_UNORM, 4, 0, "RGBA8"},
    Format{DXGI_FORMAT_R10G10B10A2_UNORM, 4, 0, "RGB10A2"},
    fp16,
};

struct MeasuredGuide
{
    struct Plane
    {
        ComPtr<ID3D12Resource> buffer;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
        Packed pixels;
    };

    OpticalFlowDx12 flow;
    TrustMaskDx12 trust;
    ComPtr<ID3D12Resource> guideReadback, reasonReadback;
    Packed guide, reason;
    std::array<Plane, 2> motion;

    explicit MeasuredGuide(ID3D12Device* device)
    {
        Check(flow.InitForFinishedPicture(device, true), "initialize production bidirectional flow");
        Check(trust.Init(device), "initialize production distrust mask");
    }

    ID3D12Resource* Record(ID3D12GraphicsCommandList* list, ID3D12Resource* input, const NrRejection::Snapshot& profile)
    {
        Check(flow.Dispatch(list, input, input->GetDesc().Format, nullptr, DXGI_FORMAT_UNKNOWN, true,
                            OpticalFlowDx12::Encoding::Srgb), "dispatch production bidirectional flow");
        ID3D12Resource* mask = nullptr;
        if (flow.FlowValid())
        {
            TrustMaskDx12::Inputs in{};
            in.flow = flow.Flow();
            in.flowWidth = flow.FlowWidth();
            in.flowHeight = flow.FlowHeight();
            in.fullPerFlow = 2.f;
            in.lumaNow = flow.LumaOfLastFrame();
            in.lumaBefore = flow.LumaOfFrameBefore();
            in.sceneCut = flow.SceneCutFlag();
            Check(flow.ReverseFlowValid() && in.sceneCut, "paired source has no reverse flow or cut flag");
            Check(trust.Dispatch(list, in), "dispatch production distrust mask");
            mask = trust.Mask();
            Check(mask != nullptr, "production distrust mask unavailable");
        }
        Check(flow.BuildFinishedPictureGuide(list, mask, nullptr, DXGI_FORMAT_R8_UNORM, profile.values.data(), true),
              "production finished-picture guide declined the measured source pair");
        return flow.FinishedPictureGuide();
    }
};

class Fixture
{
    struct Upload
    {
        ComPtr<ID3D12Resource> texture, transfer;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
        bool initialized = false;
    };

    ID3D12Device* device;
    Format format;
    UINT frameWidth, frameHeight;
    DlssNr::PresentFb16::Pass pass;
    NrRejection::Snapshot* profile;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12Resource> readback, presentedReadback;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT resultFootprint{};
    Upload raw, fresh, guide;
    UINT64 submission = 0, fenceValue = 0;

    ComPtr<ID3D12Resource> Resource(const D3D12_RESOURCE_DESC& desc, D3D12_HEAP_TYPE type,
                                   D3D12_RESOURCE_STATES state) const
    {
        D3D12_HEAP_PROPERTIES properties{};
        properties.Type = type;
        properties.CreationNodeMask = properties.VisibleNodeMask = 1;
        ComPtr<ID3D12Resource> result;
        Hr(device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr,
                                           IID_PPV_ARGS(&result)), "create fixture resource");
        return result;
    }

    ComPtr<ID3D12Resource> Buffer(UINT64 bytes, bool cpuRead) const
    {
        const D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_BUFFER, 0, bytes, 1, 1, 1,
            DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
        return Resource(desc, cpuRead ? D3D12_HEAP_TYPE_READBACK : D3D12_HEAP_TYPE_UPLOAD,
                        cpuRead ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_GENERIC_READ);
    }

    Upload Input(DXGI_FORMAT inputFormat) const
    {
        const D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, frameWidth, frameHeight, 1, 1,
            inputFormat, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_NONE};
        Upload input;
        input.texture = Resource(desc, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST);
        UINT64 bytes = 0;
        device->GetCopyableFootprints(&desc, 0, 1, 0, &input.footprint, nullptr, nullptr, &bytes);
        input.transfer = Buffer(bytes, false);
        return input;
    }

    void Transition(ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) const
    {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after};
        list->ResourceBarrier(1, &barrier);
    }

    void Copy(ID3D12Resource* texture, ID3D12Resource* buffer,
              const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& footprint, bool cpuRead) const
    {
        D3D12_TEXTURE_COPY_LOCATION gpu{};
        gpu.pResource = texture;
        gpu.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        D3D12_TEXTURE_COPY_LOCATION cpu{};
        cpu.pResource = buffer;
        cpu.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        cpu.PlacedFootprint = footprint;
        list->CopyTextureRegion(cpuRead ? &cpu : &gpu, 0, 0, 0, cpuRead ? &gpu : &cpu, nullptr);
    }

    void Set(Upload& input, const Packed& bytes, D3D12_RESOURCE_STATES initialState) const
    {
        Check(bytes.size() == size_t(frameWidth) * frameHeight * (input.footprint.Footprint.Format == fp16.id ? 8u : 4u),
              "upload does not cover the entire fixture picture");
        const size_t rowBytes = bytes.size() / frameHeight;
        void* memory = nullptr;
        const D3D12_RANGE noRead{0, 0};
        Hr(input.transfer->Map(0, &noRead, &memory), "map input upload");
        for (UINT row = 0; row < frameHeight; ++row)
            std::memcpy(static_cast<unsigned char*>(memory) + row * input.footprint.Footprint.RowPitch,
                        bytes.data() + row * rowBytes, rowBytes);
        input.transfer->Unmap(0, nullptr);
        if (input.initialized)
            Transition(input.texture.Get(), initialState, D3D12_RESOURCE_STATE_COPY_DEST);
        Copy(input.texture.Get(), input.transfer.Get(), input.footprint, false);
        Transition(input.texture.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        input.initialized = true;
    }

    void Begin() const
    {
        Hr(allocator->Reset(), "reset retired allocator");
        Hr(list->Reset(allocator.Get(), nullptr), "reset command list");
    }

    void Retire()
    {
        Hr(list->Close(), "close fixture frame");
        ID3D12CommandList* commands[]{list.Get()};
        queue->ExecuteCommandLists(1, commands);
        Hr(queue->Signal(fence.Get(), ++fenceValue), "signal fixture queue");
        const HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        Check(event != nullptr, "create fixture event");
        const HRESULT registration = fence->SetEventOnCompletion(fenceValue, event);
        const DWORD wait = SUCCEEDED(registration) ? WaitForSingleObject(event, 10000) : WAIT_FAILED;
        CloseHandle(event);
        Hr(registration, "register fixture fence event");
        Check(wait == WAIT_OBJECT_0 && fence->GetCompletedValue() >= fenceValue, "fixture queue did not retire");
        Hr(device->GetDeviceRemovedReason(), "device removed");
    }

    void RecordReadback(ID3D12Resource* output, D3D12_RESOURCE_STATES state, ID3D12Resource* buffer) const
    {
        RecordReadback(output, state, buffer, resultFootprint);
    }

    void RecordReadback(ID3D12Resource* output, D3D12_RESOURCE_STATES state, ID3D12Resource* buffer,
                        const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& footprint) const
    {
        Transition(output, state, D3D12_RESOURCE_STATE_COPY_SOURCE);
        Copy(output, buffer, footprint, true);
        Transition(output, D3D12_RESOURCE_STATE_COPY_SOURCE, state);
    }

    Packed Readback(ID3D12Resource* buffer) const
    {
        return Readback(buffer, resultFootprint, format.pixelBytes);
    }

    Packed Readback(ID3D12Resource* buffer, const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& placed, UINT pixelBytes) const
    {
        const auto& footprint = placed.Footprint;
        const size_t rowBytes = size_t(footprint.Width) * pixelBytes;
        Packed result(rowBytes * footprint.Height);
        void* memory = nullptr;
        const D3D12_RANGE read{0, (footprint.Height - 1) * footprint.RowPitch + rowBytes};
        Hr(buffer->Map(0, &read, &memory), "map retired readback");
        for (UINT row = 0; row < footprint.Height; ++row)
            std::memcpy(result.data() + row * rowBytes,
                        static_cast<const unsigned char*>(memory) + row * footprint.RowPitch, rowBytes);
        const D3D12_RANGE noWrite{0, 0};
        buffer->Unmap(0, &noWrite);
        return result;
    }

public:
    using Variant = DlssNr::PresentFb16::Pass::Variant;

    Fixture(ID3D12Device* gpu, Format pictureFormat, NrRejection::Snapshot* tuning=nullptr, Variant variant=Variant::Tuned,
            UINT imageWidth=width, UINT imageHeight=height, bool testWriteback=false)
        : device(gpu), format(pictureFormat), frameWidth(imageWidth), frameHeight(imageHeight), profile(tuning)
    {
        D3D12_COMMAND_QUEUE_DESC desc{};
        Hr(device->CreateCommandQueue(&desc, IID_PPV_ARGS(&queue)), "fixture direct queue");
        Hr(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)), "fixture allocator");
        Hr(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr,
                                     IID_PPV_ARGS(&list)), "fixture command list");
        Hr(list->Close(), "close initial list");
        Hr(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "fixture fence");
        Check(pass.Prepare(device, frameWidth, frameHeight, format.id, profile ? variant : Variant::Legacy),
              "production fb16 Prepare rejected the test format");
        raw = Input(format.id);
        fresh = Input(format.id);
        guide = Input(fp16.id);
        const auto output = pass.Corrected()->GetDesc();
        Check(output.Width == frameWidth && output.Height == frameHeight && output.Format == format.id, "wrong corrected geometry/format");
        UINT64 bytes = 0;
        device->GetCopyableFootprints(&output, 0, 1, 0, &resultFootprint, nullptr, nullptr, &bytes);
        readback = Buffer(bytes, true);
        if (testWriteback) presentedReadback = Buffer(bytes, true);
    }

    Packed Frame(const Picture& rawPicture, const Picture& freshPicture, const Picture& guides, bool historyValid,
                 float elapsed = 1.0f / 60.0f, float reconstructionStrength = 1.0f,bool readReason=false)
    {
        return Frame(format.Encode(rawPicture), format.Encode(freshPicture), fp16.Encode(guides), historyValid,
                     elapsed, reconstructionStrength, readReason);
    }

    Packed Frame(const Packed& rawPicture, const Packed& freshPicture, const Packed& guides, bool historyValid,
                 float elapsed, float reconstructionStrength = 1.0f, bool readReason = false,
                 const DlssNrDetailReuseConstants& settings = {}, MeasuredGuide* measured = nullptr)
    {
        constexpr auto srv = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        constexpr auto uav = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        constexpr auto present = D3D12_RESOURCE_STATE_PRESENT;
        Begin();
        Set(raw, rawPicture, srv);
        Set(fresh, freshPicture, presentedReadback ? present : srv);
        ID3D12Resource* guideTexture = guide.texture.Get();
        if (measured)
        {
            Check(profile && profile->mode && format.id == fp16.id && guides.empty(), "invalid measured-guide case");
            guideTexture = measured->Record(list.Get(), raw.texture.Get(), *profile);
            Check(!historyValid || measured->flow.ReverseFlowValid(), "history requested without measured guide pair");
        }
        else Set(guide, guides, srv);
        auto constants = settings;
        constants.WorkWidth = frameWidth;
        constants.WorkHeight = frameHeight;
        constants.SceneColourContract = format.colourContract;
        constants.FeedbackDeltaSeconds = elapsed;
        constants.FeedbackHistoryValid = historyValid ? 1u : 0u;
        constants.ReconstructionStrength = reconstructionStrength;
        const auto slot = static_cast<unsigned>(submission % DlssNr::PresentFb16::Pass::RecordingCount);
        const auto previous = static_cast<unsigned>(submission & 1u);
        Check(pass.Record(list.Get(), slot, previous, constants, raw.texture.Get(), fresh.texture.Get(), guideTexture, profile),
              "production fb16 Record refused valid inputs");
        Check(bool(pass.Explanation())==bool(profile && profile->mode),"unexpected reason resource");
        auto* output=readReason ? pass.Explanation() : pass.Corrected();
        Check(output!=nullptr,"missing expected readback");
        RecordReadback(output, uav, readback.Get());
        if (measured)
        {
            if (!measured->guideReadback)
            {
                const auto bytes = readback->GetDesc().Width;
                measured->guideReadback = Buffer(bytes, true);
                measured->reasonReadback = Buffer(bytes, true);
            }
            RecordReadback(guideTexture, srv, measured->guideReadback.Get());
            RecordReadback(pass.Explanation(), uav, measured->reasonReadback.Get());
            if (measured->flow.ReverseFlowValid())
            {
                const std::array textures{measured->flow.Flow(), measured->flow.ReverseFlow()};
                for (size_t direction = 0; direction < textures.size(); ++direction)
                {
                    auto& plane = measured->motion[direction];
                    auto* texture = textures[direction];
                    if (!plane.buffer)
                    {
                        const auto desc = texture->GetDesc();
                        Check(desc.Format == fp16.id && desc.Width == frameWidth / 2 && desc.Height == frameHeight / 2,
                              "unexpected bidirectional motion geometry or format");
                        UINT64 bytes = 0;
                        device->GetCopyableFootprints(&desc, 0, 1, 0, &plane.footprint, nullptr, nullptr, &bytes);
                        plane.buffer = Buffer(bytes, true);
                    }
                    RecordReadback(texture, srv | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, plane.buffer.Get(), plane.footprint);
                }
            }
        }
        if (presentedReadback)
        {
            Transition(fresh.texture.Get(), srv, present);
            if (historyValid)
                Check(NrPresentation::RecordCopy(list.Get(), pass.Corrected(), uav, fresh.texture.Get(), present),
                      "production FB16 writeback declined the corrected picture");
            RecordReadback(fresh.texture.Get(), present, presentedReadback.Get());
        }
        Retire();
        ++submission;
        if (measured)
        {
            measured->guide = Readback(measured->guideReadback.Get());
            measured->reason = Readback(measured->reasonReadback.Get());
            for (auto& plane : measured->motion)
                plane.pixels = measured->flow.ReverseFlowValid() ? Readback(plane.buffer.Get(), plane.footprint, fp16.pixelBytes) : Packed{};
        }
        return Readback(readback.Get());
    }

    Packed Presented(bool repeat = false)
    {
        Check(presentedReadback && submission, "no source has reached the presentation texture");
        if (repeat)
        {
            Begin();
            RecordReadback(fresh.texture.Get(), D3D12_RESOURCE_STATE_PRESENT, presentedReadback.Get());
            Retire();
        }
        return Readback(presentedReadback.Get());
    }

    void RejectHdr()
    {
        Hr(allocator->Reset(), "reset allocator for negative control");
        Hr(list->Reset(allocator.Get(), nullptr), "reset list for negative control");
        DlssNrDetailReuseConstants constants{};
        constants.WorkWidth = frameWidth;
        constants.WorkHeight = frameHeight;
        constants.SceneColourContract = format.colourContract | 1u;
        constants.FeedbackDeltaSeconds = 1.0f / 60.0f;
        constants.FeedbackHistoryValid = 1u;
        const auto slot = static_cast<unsigned>(submission % DlssNr::PresentFb16::Pass::RecordingCount);
        const auto previous = static_cast<unsigned>(submission & 1u);
        Check(!pass.Record(list.Get(), slot, previous, constants, raw.texture.Get(), fresh.texture.Get(), guide.texture.Get(), profile),
              "non-SDR contract must decline production fb16 recording");
        Hr(list->Close(), "close declined HDR frame");
    }
};

Picture Solid(float rgb)
{
    Picture result{};
    for (size_t index = 0; index < result.size(); ++index)
        result[index] = {rgb, rgb, rgb, static_cast<float>(index % 4u) / 3.0f};
    return result;
}

void VerifyGenshinRouteAndSettings()
{
    using enum GameRouting::Identity;
    using Variant = NrRejection::EndpointVariant;
    using Placement = GameRouting::NrPlacement;
    constexpr auto finished = GameRouting::ResolveNrPlacement(Genshin, false, false, true, false, false);
    constexpr auto scene = GameRouting::ResolveNrPlacement(Genshin, false, true, true, false, false);
    static_assert(finished == Placement::FinishedPicture && scene == Placement::SourceOutput);
    static_assert(NrRejection::SelectEndpoint(Genshin, finished == Placement::FinishedPicture, true) == Variant::Genshin);
    static_assert(NrRejection::SelectEndpoint(Genshin, scene == Placement::FinishedPicture, true) == Variant::Legacy);
    static_assert(NrRejection::SelectEndpoint(Genshin, true, false) == Variant::Legacy);
    static_assert(NrRejection::SelectEndpoint(StarRail, true, true) == Variant::Tuned);
    static_assert(NrRejection::SelectEndpoint(ZenlessZoneZero, true, false) == Variant::Tuned);
    static_assert(NrRejection::SelectEndpoint(Other, true, true) == Variant::Legacy);

    NrRejection::Update(StarRail, [](auto& profile) { profile.Set(0, .25f); profile.mode = 1; });
    NrRejection::Update(ZenlessZoneZero, [](auto& profile) { profile.Set(0, 4.0f); profile.focus = 9; });
    const auto baseline = NrRejection::Read(Genshin);
    Check(!NrRejection::Section(Genshin) && baseline.mode == 0 && baseline.focus == 0 &&
          baseline.values == NrRejection::Snapshot{}.values, "Genshin must start with session-only default controls");
    NrRejection::Update(Genshin, [](auto& profile) { profile.mode = 2; profile.focus = 15; profile.opacity = .75f; });
    const auto changed = NrRejection::Read(Genshin);
    Check(changed.mode == 2 && changed.focus == 15 && changed.opacity == .75f && changed.values == baseline.values &&
          changed.HistoryKey(123) == baseline.HistoryKey(123), "Genshin diagnostic controls changed thresholds/history");
    Check(NrRejection::Read(StarRail).mode == 1 && NrRejection::Read(StarRail).values[0] == .25f &&
          NrRejection::Read(ZenlessZoneZero).focus == 9 && NrRejection::Read(ZenlessZoneZero).values[0] == 4.0f,
          "Genshin diagnostic settings leaked between games");
}

enum class Reason : unsigned
{
#define NR_REASON(id,name,r,g,b,cn,en) name = id,
#include <dlssnr/NrRejectionReasons.inc>
#undef NR_REASON
};

Pixel ReasonPixel(Reason reason, float alpha)
{
    switch (reason)
    {
#define NR_REASON(id,name,r,g,b,cn,en) case Reason::name: return {r / 255.0f, g / 255.0f, b / 255.0f, alpha};
#include <dlssnr/NrRejectionReasons.inc>
#undef NR_REASON
    }
    throw std::runtime_error("unknown fixture reason");
}

void VerifyGenshinReasons(ID3D12Device* device)
{
    const auto format = formats[0];
    constexpr size_t center = width * 8 + 15;
    const auto edge = [](unsigned column, float dark, float bright) {
        auto picture = Solid(dark);
        for (size_t index = 0; index < picture.size(); ++index)
            if (index % width >= column) picture[index][0] = picture[index][1] = picture[index][2] = bright;
        return picture;
    };
    const auto rawBefore = edge(16, .42f, .65f);
    const auto rawNow = edge(15, .42f, .65f);
    const auto editBefore = edge(16, .61f, .85f);
    const auto editNow = edge(15, .52f, .73f);
    Picture stationary, moving;
    stationary.fill({0, 0, 1, 1});
    moving.fill({1, 0, 1, 1});
    NrRejection::Snapshot normal, diagnostic;
    Fixture baseline(device, format, &normal, Fixture::Variant::Genshin);
    Fixture inspected(device, format, &diagnostic, Fixture::Variant::Genshin);
    const auto fresh = format.Encode(editNow);
    const auto expect = [&](const Packed& pixels, Reason reason, const char* message) {
        Picture expected{};
        expected[center] = ReasonPixel(reason, editNow[center][3]);
        Check(format.SamePixel(pixels, format.Encode(expected), center), message);
    };

    baseline.Frame(rawBefore, editBefore, stationary, false);
    const auto corrected = baseline.Frame(rawNow, editNow, moving, true);
    Check(!format.SamePixel(corrected, fresh, center), "matched moving building edge must actually receive correction");
    diagnostic.mode = 2;
    expect(inspected.Frame(rawNow, editNow, moving, false, 1.0f / 60.0f, 1.0f, true), Reason::History,
           "seed frame must report no valid history");
    Check(inspected.Frame(rawBefore, editBefore, stationary, false) == format.Encode(editBefore), "explain changed seed RGB");
    Check(inspected.Frame(rawNow, editNow, moving, true) == corrected, "explain changed corrected RGB");
    diagnostic.mode = 0;
    Check(inspected.Frame(rawNow, editNow, stationary, true) == baseline.Frame(rawNow, editNow, stationary, true),
          "toggling explain polluted the next temporal frame");

    diagnostic.mode = 2;
    const auto render = [&](const Picture& previous, const Picture& guides, const Picture& currentEdit) {
        inspected.Frame(previous, editBefore, stationary, false);
        return inspected.Frame(rawNow, currentEdit, guides, true, 1.0f / 60.0f, 1.0f, true);
    };
    expect(render(rawBefore, moving, editNow), Reason::Changed, "accepted moving edge did not report stored correction");
    inspected.Frame(rawBefore, rawBefore, stationary, false);
    expect(inspected.Frame(rawNow, editNow, moving, true, 1.0f / 60.0f, 1.0f, true), Reason::History,
           "invalid previous payload did not report rejected history");
    auto guide = moving;
    guide[center][2] = .5f;
    expect(render(rawBefore, guide, editNow), Reason::Confidence, "weak moving edge confidence mislabelled");
    guide = moving;
    guide[center + 1][0] = 2.0f;
    expect(render(rawBefore, guide, editNow), Reason::Halo, "adjacent flow discontinuity mislabelled");
    guide = moving;
    guide[center][0] = 40.0f;
    expect(render(rawBefore, guide, editNow), Reason::Bounds, "out-of-range endpoint mislabelled");
    expect(render(rawNow, moving, editNow), Reason::CrossMatch, "cross-support slope mismatch mislabelled");
    auto tinted = rawBefore;
    tinted[center + 1] = {.80f, .58f, .65f, rawBefore[center + 1][3]};
    expect(render(tinted, moving, editNow), Reason::Center, "transported centre/chroma mismatch mislabelled");
    auto unchanged = editNow;
    unchanged[center] = rawNow[center];
    expect(render(rawBefore, moving, unchanged), Reason::NoEdit, "no current edit mislabelled");

    guide = moving;
    guide[center] = {0, 0, -static_cast<float>(Reason::Cut), 0};
    expect(render(rawBefore, guide, editNow), Reason::Cut, "guide cut reason was not propagated");
    auto untaggedCut = guide;
    untaggedCut[center][2] = 0;
    baseline.Frame(rawBefore, editBefore, stationary, false);
    inspected.Frame(rawBefore, editBefore, stationary, false);
    Check(inspected.Frame(rawNow, editNow, guide, true) == baseline.Frame(rawNow, editNow, untaggedCut, true),
          "reason tag on invalid guide changed the production correction");
    diagnostic.focus = static_cast<unsigned>(Reason::Confidence);
    const auto filtered = render(rawBefore, moving, editNow);
    Picture black{};
    black[center][3] = editNow[center][3];
    Check(format.SamePixel(filtered, format.Encode(black), center), "non-matching focus did not hide the colour");
    guide = moving;
    guide[center][2] = .5f;
    expect(render(rawBefore, guide, editNow), Reason::Confidence, "matching focus hid the colour");
    diagnostic.mode = 1;
    diagnostic.focus = 0;
    diagnostic.opacity = 0.0f;
    Check(render(rawBefore, moving, editNow) == corrected, "transparent Genshin reason overlay changed picture");
    diagnostic.opacity = 1.0f;
    expect(render(rawBefore, moving, editNow), Reason::Changed, "opaque overlay disagreed with colours-only mode");
    inspected.RejectHdr();
    std::puts("Genshin FB16 PASS: isolated route/settings, moving-edge predicates, colours/focus/opacity, corrected/history unchanged");
}

void VerifyThresholds(ID3D12Device* device)
{
    const auto encoded=[](float linear){return 1.055f*std::pow(linear,1.f/2.4f)-.055f;};
    Picture guide;guide.fill({0,0,1,1});
    constexpr size_t center=width*8+8;
    for(unsigned index=3;index<13;++index) {
        NrRejection::Snapshot profile;
        profile.mode=2;
        profile.focus=index==3?13:index==4?14:index<9?12:index<11?15:16;
        Fixture fixture(device,formats[0],&profile);
        auto oldRaw=Solid(encoded(.2f)), nowRaw=oldRaw;
        float oldEdit=.10f,newEdit=.04f;
        if(index<5 || index>=11) {
            auto& target=index==4?oldRaw:nowRaw;
            for(unsigned channel=0;channel<3;++channel) target[center+1][channel]=encoded(.235f);
        } else nowRaw=Solid(encoded(.22f));
        if(index>=5 && index<=8) { oldEdit=.03f; newEdit=index<=6?.03f:.041f; }
        auto before=Solid(encoded(.2f+oldEdit)), after=Solid(encoded((index<5 || index>=11?.2f:.22f)+newEdit));
        profile.Set(5,.001f);profile.Set(6,.02f);profile.Set(7,.0001f);profile.Set(8,0.f);
        if(index==5 || index==6) profile.Set(7,.02f);
        profile.Set(9,.002f);profile.Set(10,.02f);profile.Set(11,.002f);profile.Set(12,.02f);
        const auto observed=[&](float setting){
            profile.Set(index,setting);
            fixture.Frame(oldRaw,before,guide,false);
            const auto pixels=fixture.Frame(nowRaw,after,guide,true,1.f/60.f,1,true);
            return pixels[4*center] || pixels[4*center+1] || pixels[4*center+2];
        };
        const bool low=observed(NrRejection::controls[index].low), high=observed(NrRejection::controls[index].high);
        if(low==high) std::fprintf(stderr,"threshold did not cross: %s, reason %u, low/high %d/%d\n",NrRejection::controls[index].key,profile.focus,low,high);
        Check(low!=high,"threshold must cross its actual rejection branch");
    }
}

void Verify(ID3D12Device* device, Format format)
{
    const auto raw = Solid(.50f);
    auto seed = Solid(.55f);
    for (size_t index = 0; index < seed.size(); ++index)
        if (index % width >= 16u) seed[index][0] = seed[index][1] = seed[index][2] = .65f;
    auto fresh = Solid(.61f);
    Picture stationary, moving;
    stationary.fill({0.0f, 0.0f, 1.0f, 1.0f});
    moving.fill({-16.0f, 0.0f, 1.0f, 1.0f});
    constexpr size_t protectedPixel = 9 * width + 23;
    constexpr size_t distrustPixel = 10 * width + 23;
    constexpr size_t noEditPixel = 11 * width + 23;
    constexpr size_t transportedPixel = 8 * width + 24;
    constexpr size_t outOfBoundsPixel = 8 * width + 8;
    moving[protectedPixel][3] = 0.0f;
    moving[distrustPixel][2] = 0.0f;
    fresh[noEditPixel] = raw[noEditPixel];

    Fixture fixture(device, format);
    const auto packedSeed = format.Encode(seed);
    const auto packedFresh = format.Encode(fresh);
    Check(fixture.Frame(raw, seed, stationary, false) == packedSeed, "first history seed must equal fresh byte-for-byte");
    const auto moved = fixture.Frame(raw, fresh, moving, true);
    NrRejection::Snapshot profile;
    Fixture tuned(device,format,&profile);
    Check(tuned.Frame(raw,seed,stationary,false)==packedSeed,"tuned seed baseline");
    Check(tuned.Frame(raw,fresh,moving,true)==moved,"tuned baseline differs from legacy");
    profile.mode=2;
    Check(tuned.Frame(raw,seed,stationary,false)==packedSeed,"diagnostic seed changed");
    Check(tuned.Frame(raw,fresh,moving,true)==moved,"diagnostic changed normal RGB");
    tuned.Frame(raw,seed,stationary,false);
    const auto colours=tuned.Frame(raw,fresh,moving,true,1.f/60.f,1,true);
    Picture expectedColours=raw;
    expectedColours[outOfBoundsPixel]={1,30/255.f,30/255.f,fresh[outOfBoundsPixel][3]};
    expectedColours[noEditPixel]={35/255.f,45/255.f,65/255.f,fresh[noEditPixel][3]};
    expectedColours[transportedPixel]={30/255.f,230/255.f,85/255.f,fresh[transportedPixel][3]};
    const auto legend=format.Encode(expectedColours);
    for(auto pixel:{outOfBoundsPixel,noEditPixel,transportedPixel}) {
        if (format.id==DXGI_FORMAT_R16G16B16A16_FLOAT) {
            for(size_t channel=0;channel<4;++channel) {
                uint16_t actual; std::memcpy(&actual,colours.data()+pixel*8+channel*2,2);
                Check(std::abs(XMConvertHalfToFloat(actual)-expectedColours[pixel][channel])<.0006f,"incorrect FP16 rejection colour");
            }
        } else Check(format.SamePixel(colours,legend,pixel),"incorrect rejection colour");
    }
    profile.mode=1;profile.opacity=0;
    tuned.Frame(raw,seed,stationary,false);
    Check(tuned.Frame(raw,fresh,moving,true,1.f/60.f,1,true)==moved,"transparent overlay changed picture");
    const float freshRed = format.Red(packedFresh, transportedPixel);
    const float movedRed = format.Red(moved, transportedPixel);
    Check(movedRed < freshRed - .008f && movedRed > .50f, "moving history must boundedly pull toward the transported left tile");
    for (const auto pixel : {protectedPixel, distrustPixel, noEditPixel, outOfBoundsPixel})
        Check(format.SamePixel(moved, packedFresh, pixel), "forbidden/HUD/no-edit/disoccluded pixel changed");
    for (size_t index = 0; index < fresh.size(); ++index)
        Check(format.SameAlpha(moved, packedFresh, index), "temporal correction changed fresh alpha");
    const auto repooled = fixture.Frame(raw, fresh, stationary, true);
    const float repooledRed = format.Red(repooled, transportedPixel);
    Check(repooledRed < freshRed - .008f && repooledRed > movedRed,
          "next frame must reuse the emitted correction, not repool uncorrected fresh");

    Check(fixture.Frame(raw, seed, stationary, false) == packedSeed, "route switch must start from fresh, not stale correction");
    const auto still = fixture.Frame(raw, fresh, stationary, true);
    const float stillRed = format.Red(still, transportedPixel);
    Check(stillRed > freshRed + .008f && stillRed > movedRed + .02f,
          "stationary endpoint must use the right tile history rather than the transported left tile");

    const auto lightRaw0 = Solid(.40f);
    const auto lightFresh0 = Solid(.45f);
    const auto lightRaw1 = Solid(.58f);
    const auto lightFresh1 = Solid(.617f);
    const auto packedLight1 = format.Encode(lightFresh1);
    Check(fixture.Frame(lightRaw0, lightFresh0, stationary, false) == format.Encode(lightFresh0), "light seed changed");
    Check(fixture.Frame(lightRaw1, lightFresh1, stationary, true) == packedLight1, "coherent raw/fresh lighting change was damped");

    auto edgeRaw = Solid(.40f), edgeSeed = Solid(.45f), edgeFresh = Solid(.52f);
    for (unsigned row = 0; row < height; ++row)
        for (unsigned column = 16; column < width; ++column)
        {
            const size_t pixel = row * width + column;
            edgeRaw[pixel] = {.62f, .62f, .62f, edgeRaw[pixel][3]};
            edgeSeed[pixel] = {.71f, .71f, .71f, edgeSeed[pixel][3]};
            edgeFresh[pixel] = {.66f, .66f, .66f, edgeFresh[pixel][3]};
        }
    const auto packedEdge = format.Encode(edgeFresh);
    Check(fixture.Frame(edgeRaw, edgeSeed, stationary, false) == format.Encode(edgeSeed), "strong-edge seed changed");
    const auto edge = fixture.Frame(edgeRaw, edgeFresh, stationary, true);
    for (const auto pixel : {8 * width + 15, 8 * width + 16})
        Check(format.SamePixel(edge, packedEdge, pixel), "strong raw edge lost current NR edit");
    for (const auto pixel : {8 * width + 14, 8 * width + 17})
        Check(!format.SamePixel(edge, packedEdge, pixel), "strong raw edge veto erased eligible flat support");

    Check(fixture.Frame(raw, fresh, stationary, true, 1.0f) == packedFresh, "expired history still contributed");
    fixture.RejectHdr();
    Check(fixture.Frame(raw, seed, stationary, false) == packedSeed, "return to SDR must reset to fresh");

    constexpr float elapsed = 1.0f / 60.0f;
    Check(fixture.Frame(raw, seed, stationary, false, elapsed, 0.0f) == packedSeed, "zero-strength seed changed");
    const auto zero = fixture.Frame(raw, fresh, moving, true, elapsed, 0.0f);
    Check(zero == packedFresh, "zero reconstruction strength must deliver fresh byte-for-byte");
    Check(fixture.Frame(raw, seed, stationary, false, elapsed, .5f) == packedSeed, "half-strength seed changed");
    const auto half = fixture.Frame(raw, fresh, moving, true, elapsed, .5f);
    const float halfRed = format.Red(half, transportedPixel);
    Check(movedRed < halfRed && halfRed < freshRed, "half reconstruction strength must partially correct fresh");
    const auto linear = [](float srgb) { return std::pow((srgb + .055f) / 1.055f, 2.4f); };
    const float expected = .5f * (linear(freshRed) + linear(movedRed));
    const float step = format.id == DXGI_FORMAT_R8G8B8A8_UNORM ? 1.0f / 255.0f : 1.0f / 1023.0f;
    Check(std::abs(linear(halfRed) - expected) <= linear(halfRed + step) - linear(halfRed),
          "half reconstruction strength must halve the bounded linear-light correction");
    for (const auto pixel : {protectedPixel, distrustPixel, noEditPixel, outOfBoundsPixel})
        Check(format.SamePixel(half, packedFresh, pixel), "half strength changed a forbidden/HUD/no-edit/disoccluded pixel");
    for (size_t index = 0; index < fresh.size(); ++index)
        Check(format.SameAlpha(half, packedFresh, index), "half reconstruction strength changed fresh alpha");
    std::printf("%s PASS: strength 0=%.5f 0.5=%.5f 1=%.5f; repooled=%.5f stationary=%.5f; alpha/HUD/lighting/reset bit-exact\n",
                format.name, freshRed, halfRed, movedRed, repooledRed, stillRed);
}

#include "NrGenshinStaticFb16WarpCases.inl"
}

int main(int argc, char** argv)
{
    try
    {
        const bool hardware = argc == 2 && std::string_view(argv[1]) == "--hardware";
        Check(argc == 1 || hardware, "usage: NrPresentFb16WarpTests [--hardware]");
        ComPtr<IDXGIFactory4> factory;
        Hr(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "create DXGI factory");
        ComPtr<ID3D12Device> device;
        if (hardware)
        {
            for (UINT index = 0; ; ++index)
            {
                ComPtr<IDXGIAdapter1> adapter;
                const HRESULT result = factory->EnumAdapters1(index, &adapter);
                if (result == DXGI_ERROR_NOT_FOUND) break;
                Hr(result, "enumerate hardware adapter");
                DXGI_ADAPTER_DESC1 desc{};
                Hr(adapter->GetDesc1(&desc), "read adapter description");
                if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0) continue;
                if (SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))))
                {
                    std::printf("Hardware adapter vendor=%04x device=%04x\n", desc.VendorId, desc.DeviceId);
                    break;
                }
            }
            Check(device.Get() != nullptr, "no hardware D3D12 device");
        }
        else
        {
            ComPtr<IDXGIAdapter> adapter;
            Hr(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)), "enumerate WARP adapter");
            Hr(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)), "create WARP device");
            std::puts("WARP adapter");
        }
        DlssNr::PresentFb16::Pass invalidExtent;
        Check(!invalidExtent.Prepare(device.Get(), 0, height, fp16.id), "zero-width endpoint accepted");
        Check(!invalidExtent.Prepare(device.Get(), 16385, 1, fp16.id), "endpoint beyond the texture dimension accepted");
        Check(!invalidExtent.Prepare(device.Get(), 8192, 1025, fp16.id), "endpoint beyond the pixel budget accepted");
        for (const auto format : formats) Verify(device.Get(), format);
        VerifyThresholds(device.Get());
        VerifyGenshinRouteAndSettings();
        VerifyGenshinReasons(device.Get());
        VerifyGenshinMeasuredGuide(device.Get());
        const bool fp16Stable = VerifyGenshinStaticFb16(device.Get(), fp16);
        const bool rgba8Stable = VerifyGenshinStaticFb16(device.Get(), formats[0]);
        Check(fp16Stable && rgba8Stable, "Genshin static FB16 regression failed; see per-stage results");
        return 0;
    }
    catch (const std::exception& failure)
    {
        std::fprintf(stderr, "NR Present fb16 production dispatch: %s\n", failure.what());
        return 1;
    }
}
