#pragma once

#include "ZzmiSkinBindings.h"
#include <cstddef>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <variant>

namespace zzmi
{
struct SkinDispatch
{
    std::weak_ptr<SkinDescriptorHeap> heap;
    UINT64 inputs, output;
    UINT groups;
};

struct SkinWrite
{
    // Zero also covers an operation whose affected buffers cannot be identified.
    UINT64 serial = 0;
};

struct SkinStream
{
    Microsoft::WRL::ComPtr<ID3D12Resource> buffer;
    D3D12_VERTEX_BUFFER_VIEW view{};
};

struct SkinPreparation
{
    Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator;
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list;
    std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> buffers;
};

struct SkinMaterial
{
    std::shared_ptr<const VolatileMaterialLayout> layout;
    std::weak_ptr<SkinDescriptorHeap> source;
    std::array<D3D12_GPU_DESCRIPTOR_HANDLE, 64> originalTables{};
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> descriptors;
    UINT increment = 0;
    struct Binding
    {
        UINT offset;
        std::array<ID3D12Resource*, PixelSlots> textures;
    };
    std::map<gimi::Id, Binding> palettes;

    bool Refresh(ID3D12Device* device, SkinDescriptors& tracker) const
    {
        const auto heap = source.lock();
        if (!heap) return false;
        for (const auto& [id, palette] : palettes)
            if (!tracker.CopyMaterial(device, *heap, descriptors.Get(), *layout, originalTables, palette.offset, palette.textures))
                return false;
        return true;
    }
};

struct SkinPacket
{
    struct Header { UINT original = 1, replacement = 0; D3D12_DRAW_INDEXED_ARGUMENTS args{}; };
    const MeshPart* part;
    std::pair<std::uint32_t, std::uint32_t> shaders;
    UINT64 sourceSerial;
    std::weak_ptr<BufferSource> source, previous, index;
    D3D12_VERTEX_BUFFER_VIEW originalVertex, previousVertex;
    D3D12_INDEX_BUFFER_VIEW originalIndex;
    struct Streams { std::shared_ptr<SkinStream> current, previous; };
    bool motion = false;
    std::unique_ptr<SkinMaterial> material;
    Microsoft::WRL::ComPtr<ID3D12Resource> indirect;
    UINT indirectBase = 0;
    unsigned char* mapped = nullptr;
    std::vector<Streams> streams;
    std::shared_ptr<SkinPreparation> preparation;

    template<class T> void Store(UINT offset, const T& value) noexcept { std::memcpy(mapped + offset, &value, sizeof(value)); }
    UINT ViewBytes() const noexcept { return (motion ? 2u : 1u) * sizeof(D3D12_VERTEX_BUFFER_VIEW); }
    UINT Offset(UINT draw) const noexcept { return sizeof(Header) + draw * (ViewBytes() + sizeof(D3D12_DRAW_INDEXED_ARGUMENTS)); }
    void Fallback() noexcept
    {
        const std::array<UINT, 2> counts{1, 0};
        Store(0, counts);
        streams.clear();
        preparation.reset();
    }
    void Activate(std::vector<Streams> ready) noexcept
    {
        streams = std::move(ready);
        for (UINT draw = 0; draw < streams.size(); ++draw)
        {
            Store(Offset(draw), streams[draw].current->view);
            if (motion) Store(Offset(draw) + sizeof(D3D12_VERTEX_BUFFER_VIEW), streams[draw].previous->view);
        }
        const std::array<UINT, 2> counts{0, streams.empty() ? 0u : 1u};
        Store(0, counts);
    }
};

using SkinEvent = std::variant<SkinDispatch, SkinWrite, std::weak_ptr<SkinPacket>>;

class SkinPlayback
{
    std::mutex boundaryMutex_;
    ID3D12CommandQueue* boundaryQueue_ = nullptr;
    UINT64 boundaryFrame_ = 0;

public:
    struct Pose
    {
        std::weak_ptr<BufferSource> output, palette;
        UINT64 producerList, frame;
        UINT matrixCount;
        Microsoft::WRL::ComPtr<ID3D12Resource> snapshot;
        using MeshStreams = std::pair<gimi::Id, gimi::Id>;
        std::map<MeshStreams, std::shared_ptr<SkinStream>> streams;
    };
    std::mutex mutex;
    ID3D12CommandQueue* queue = nullptr;
    UINT64 listSerial = 0, frame = 0;
    std::weak_ptr<const MeshPackage> package;
    std::unordered_map<UINT64, Pose> poses;

    void Present(ID3D12CommandQueue* next)
    {
        std::lock_guard lock(boundaryMutex_);
        boundaryQueue_ = next;
        ++boundaryFrame_;
    }
    void Begin(const std::shared_ptr<const MeshPackage>& mesh)
    {
        ID3D12CommandQueue* next;
        UINT64 nextFrame;
        {
            std::lock_guard lock(boundaryMutex_);
            next = boundaryQueue_;
            nextFrame = boundaryFrame_;
        }
        if (frame == nextFrame && package.lock() == mesh) return;
        if (queue != next || package.lock() != mesh) poses.clear();
        queue = next;
        package = mesh;
        frame = nextFrame;
        std::erase_if(poses, [this](const auto& entry) {
            const auto& pose = entry.second;
            return !pose.snapshot || pose.frame + 1 < frame || pose.output.expired();
        });
    }
    void Write(UINT64 serial)
    {
        if (!serial) { poses.clear(); return; }
        poses.erase(serial);
        for (auto& [id, pose] : poses)
        {
            const auto palette = pose.palette.lock();
            if (palette && palette->serial == serial) pose.palette.reset();
        }
    }
};

inline Microsoft::WRL::ComPtr<ID3D12Resource> SkinBuffer(ID3D12Device* device, UINT bytes,
    D3D12_HEAP_TYPE memory, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state)
{
    const D3D12_HEAP_PROPERTIES heap{memory, D3D12_CPU_PAGE_PROPERTY_UNKNOWN, D3D12_MEMORY_POOL_UNKNOWN, 1, 1};
    const D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_BUFFER, 0, bytes, 1, 1, 1,
        DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, flags};
    Microsoft::WRL::ComPtr<ID3D12Resource> buffer;
    device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&buffer));
    return buffer;
}
}
