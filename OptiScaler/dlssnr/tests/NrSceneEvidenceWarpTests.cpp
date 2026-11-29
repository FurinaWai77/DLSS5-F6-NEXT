#define NOMINMAX
#include <dlssnr/NrSceneEvidence.h>
#include <dxgi1_4.h>
#include <cstdio>
#include <iterator>
#include <string>

namespace
{
using DlssNrCurrentOutput::Mode101Evidence;
using Microsoft::WRL::ComPtr;
constexpr unsigned Width = 514, Height = 518;

void Check(bool result, const char* failure)
{
    if (!result) throw std::runtime_error(failure);
}

void Require(HRESULT result)
{
    if (FAILED(result))
    {
        std::fprintf(stderr, "D3D12 failure %08lx\n", static_cast<unsigned long>(result));
        throw std::runtime_error("WARP setup or submission failed");
    }
}

struct Commands
{
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;

    explicit Commands(ID3D12Device* device)
    {
        Require(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)));
        Require(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list)));
    }

    void Submit(ID3D12CommandQueue* queue)
    {
        Require(list->Close());
        ID3D12CommandList* lists[]{list.Get()};
        queue->ExecuteCommandLists(1, lists);
    }
};

constexpr std::array<D3D12_RESOURCE_STATES, Mode101Evidence::names.size()> States{
    D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
    D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
    D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
    D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};

unsigned char PixelByte(size_t index, unsigned column, unsigned row, unsigned channel)
{
    return static_cast<unsigned char>(3 * index + 5 * column + 7 * row + 11 * channel);
}

template <typename T> uintptr_t Identity(const ComPtr<T>& object)
{
    return reinterpret_cast<uintptr_t>(object.Get());
}

void VerifyPixels(const Mode101Evidence& evidence, const std::filesystem::path& directory)
{
    for (size_t index = 0; index < evidence.planes.size(); ++index)
    {
        const auto& plane = evidence.planes[index];
        const auto path = directory / (std::string(Mode101Evidence::names[index]) + ".raw");
        if (!plane.identity)
        {
            Check(!std::filesystem::exists(path), "missing plane serialized");
            continue;
        }
        const auto& layout = plane.layout.Footprint;
        std::ifstream image(path, std::ios::binary);
        const unsigned pixelBytes = index == 4 ? 1 : 8;
        Check(plane.rowBytes == UINT64(layout.Width) * pixelBytes &&
              std::filesystem::file_size(path) == plane.rowBytes * layout.Height, "rows are not tight");
        for (unsigned row = 0; row < layout.Height; ++row)
            for (unsigned column = 0; column < layout.Width; ++column)
                for (unsigned channel = 0; channel < pixelBytes; ++channel)
                    Check(image.get() == PixelByte(index, plane.x + column, plane.y + row, channel), "wrong source pixel");
    }
}

void Run(const std::filesystem::path& root)
{
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> warp;
    ComPtr<ID3D12Device> device;
    Require(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    Require(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
    Require(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)));
    ComPtr<ID3D12CommandQueue> queue;
    D3D12_COMMAND_QUEUE_DESC queueDesc{};
    Require(device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&queue)));
    ComPtr<ID3D12Fence> producerFence, consumerFence;
    Require(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&producerFence)));
    Require(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&consumerFence)));
    Commands producer(device.Get()), consumer(device.Get());
    Mode101Evidence::Sources sources{};
    std::array<ComPtr<ID3D12Resource>, Mode101Evidence::names.size()> textures, upload;
    for (size_t index = 0; index < sources.size(); ++index)
    {
        const unsigned divisor = index == 4 ? 2 : 1;
        const unsigned pixelBytes = index == 4 ? 1 : 8;
        D3D12_RESOURCE_DESC texture{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, Width / divisor, Height / divisor, 1, 1,
            index == 4 ? DXGI_FORMAT_R8_UNORM : DXGI_FORMAT_R16G16B16A16_FLOAT, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN,
            index == 2 ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE};
        D3D12_HEAP_PROPERTIES gpu{D3D12_HEAP_TYPE_DEFAULT, {}, {}, 1, 1};
        Require(device->CreateCommittedResource(&gpu, D3D12_HEAP_FLAG_NONE, &texture, D3D12_RESOURCE_STATE_COPY_DEST,
                                               nullptr, IID_PPV_ARGS(&textures[index])));
        sources[index] = textures[index].Get();
        UINT64 bytes{};
        D3D12_TEXTURE_COPY_LOCATION from{}, to{};
        device->GetCopyableFootprints(&texture, 0, 1, 0, &from.PlacedFootprint, nullptr, nullptr, &bytes);
        D3D12_HEAP_PROPERTIES cpu{D3D12_HEAP_TYPE_UPLOAD, {}, {}, 1, 1};
        D3D12_RESOURCE_DESC buffer{D3D12_RESOURCE_DIMENSION_BUFFER, 0, bytes, 1, 1, 1, DXGI_FORMAT_UNKNOWN,
            {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
        Require(device->CreateCommittedResource(&cpu, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_GENERIC_READ,
                                               nullptr, IID_PPV_ARGS(&upload[index])));
        D3D12_RANGE noRead{};
        void* mapped{};
        Require(upload[index]->Map(0, &noRead, &mapped));
        const auto& layout = from.PlacedFootprint.Footprint;
        auto* data = static_cast<unsigned char*>(mapped);
        for (unsigned row = 0; row < layout.Height; ++row)
            for (unsigned column = 0; column < layout.Width; ++column)
                for (unsigned channel = 0; channel < pixelBytes; ++channel)
                    data[UINT64(row) * layout.RowPitch + UINT64(column) * pixelBytes + channel] = PixelByte(index, column, row, channel);
        upload[index]->Unmap(0, nullptr);
        from.pResource = upload[index].Get(); from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        to.pResource = sources[index]; to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        producer.list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition = {sources[index], 0, D3D12_RESOURCE_STATE_COPY_DEST, States[index]};
        producer.list->ResourceBarrier(1, &barrier);
    }
    producer.Submit(queue.Get());
    Require(queue->Signal(producerFence.Get(), 1));
    Require(queue->Wait(producerFence.Get(), 1));

    Mode101Evidence full, roi, noPrevious;
    Check(full.Prepare(device.Get(), sources), "default v2 layout rejected");
    Check(roi.Prepare(device.Get(), sources, true), "ROI layout rejected");
    Check(roi.size == Mode101Evidence::RoiReadbackLimit, "ROI size limit mismatch");
    auto optional = sources;
    optional.back() = nullptr;
    Check(!Mode101Evidence{}.Prepare(device.Get(), optional), "v2 accepted absent previous raw");
    Check(noPrevious.Prepare(device.Get(), optional, true), "ROI rejected absent previous raw");
    optional[4] = nullptr;
    Check(!Mode101Evidence{}.Prepare(device.Get(), optional, true), "ROI accepted absent distrust");
    optional[4] = sources[5]; optional[5] = nullptr;
    Check(!Mode101Evidence{}.Prepare(device.Get(), optional, true), "ROI accepted mis-sized distrust");
    optional[4] = sources[4]; optional[5] = sources[0];
    Check(!Mode101Evidence{}.Prepare(device.Get(), optional, true), "ROI accepted alias previous raw");
    const std::array frames{&full, &roi, &noPrevious};
    for (auto* evidence : frames)
    {
        auto& stamp = evidence->stamp;
        stamp.ordinal = 2; stamp.previousOrdinal = 1;
        stamp.attempt = stamp.generation = stamp.feature = stamp.context = stamp.guideEpoch = stamp.captureSerial = 1;
        stamp.swapchain = stamp.backbuffer = stamp.producerTarget = 1;
        stamp.backbufferFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
        stamp.workingEncoding = stamp.sourceEncoding = 1;
        stamp.producerQueue = Identity(queue); stamp.producerList = Identity(producer.list); stamp.producerFence = Identity(producerFence);
        for (size_t index = 0; index < sources.size(); ++index) evidence->Copy(consumer.list.Get(), index);
        evidence->recorded = true;
    }
    consumer.Submit(queue.Get());
    Require(queue->Signal(consumerFence.Get(), 1));
    const auto event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    Check(event != nullptr, "cannot create fence event");
    Require(consumerFence->SetEventOnCompletion(1, event));
    const auto waited = WaitForSingleObject(event, 10000);
    CloseHandle(event);
    Check(waited == WAIT_OBJECT_0, "timed out waiting for capture copy");
    const auto completed = consumerFence->GetCompletedValue();
    const auto rejected = root / "unretired";
    try { roi.Write(rejected, Identity(queue), Identity(consumer.list), Identity(consumerFence), 2, completed); }
    catch (const std::runtime_error&) {}
    Check(!std::filesystem::exists(rejected), "incomplete receipt wrote evidence");
    const std::array directories{"full", "roi", "roi-no-previous"};
    for (size_t frame = 0; frame < frames.size(); ++frame)
    {
        const auto directory = root / directories[frame];
        auto& evidence = *frames[frame];
        evidence.ReleaseSources();
        evidence.Write(directory, Identity(queue), Identity(consumer.list), Identity(consumerFence), 1, completed);
        VerifyPixels(evidence, directory);
        std::ifstream meta(directory / "metadata.json");
        const std::string manifest{std::istreambuf_iterator<char>{meta}, {}};
        const auto contains = [&](const std::string& text) { return manifest.find(text) != std::string::npos; };
        Check(contains("\"target\":1,\"completed\":1"), "missing consumer receipt");
        if (!frame)
            Check(contains("f6.nr-mode101-stages.v2") && contains("\"copyRect\":[0,0,514,518]") &&
                  contains("\"copyRect\":[1,3,512,512]") && !contains("\"sourceExtent\""), "v2 layout changed");
        else
        {
            for (size_t index = 0; index < evidence.planes.size(); ++index)
            {
                const auto& plane = evidence.planes[index];
                if (!plane.identity) continue;
                const unsigned divisor = index == 4 ? 2 : 1;
                Check(plane.x == 128 / divisor && plane.y == 130 / divisor &&
                      plane.layout.Footprint.Width == 256 / divisor && plane.layout.Footprint.Height == 256 / divisor,
                      "plane not aligned to the shared ROI");
            }
            Check(contains("f6.nr-mode101-roi.v1") && contains("\"sourceExtent\":[514,518],\"copyRect\":[128,130,256,256]") &&
                  contains("\"allocationExtent\":[257,259],\"copyRect\":[64,65,128,128]") &&
                  (contains("\"previousRawRegionCaptured\":true") == (frame == 1)) &&
                  (contains("\"name\":\"previousRaw\"") == (frame == 1)), "ROI metadata mismatch");
        }
    }
}
}

int wmain(int count, wchar_t** arguments)
{
    if (count != 2) return 2;
    try { Run(arguments[1]); }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
