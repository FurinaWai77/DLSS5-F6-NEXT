#include <array>
#include <cstdio>
#include <optional>

using UINT = unsigned;

#define RCAS_AUDIT_DECLARE_COUNTS
#include "RCASDispatchProduction.inl"
#undef RCAS_AUDIT_DECLARE_COUNTS

#define LOG_DEBUG(...) ((void)0)

struct ID3D12Resource { float upload = 0.0f; };
struct ID3D12PipelineState {};
struct ID3D12Device {};
struct RcasConstants { float Sharpness; };

struct FrameDescriptorHeap
{
    const ID3D12Resource* source = nullptr;
    const ID3D12Resource* motion = nullptr;
    const ID3D12Resource* output = nullptr;
    const ID3D12Resource* bufferView = nullptr;
    FrameDescriptorHeap* GetHeapCSU() { return this; }
};

struct ID3D12GraphicsCommandList
{
    const FrameDescriptorHeap* recordedHeap = nullptr;
    const ID3D12Resource* recordedUpload = nullptr;
};

struct ScopedGpuTime_Dx12
{
    ScopedGpuTime_Dx12(int*, ID3D12GraphicsCommandList*, std::optional<UINT>) {}
};

enum class SharpenShader { RCAS, DepthAware, LocalContrastDepthAware };
struct Config
{
    struct { SharpenShader value_or_default() const { return SharpenShader::RCAS; } } SharpnessShader;
    static Config* Instance() { static Config config; return &config; }
};

class RCAS_Dx12
{
    bool _init = true;
    UINT _counter = 0;
    ID3D12Device device;
    ID3D12Device* _device = &device;
    ID3D12Resource legacyUpload;
    ID3D12Resource* _constantBuffer = &legacyUpload;
    FrameDescriptorHeap _frameHeaps[RCAS_NUM_OF_HEAPS];
    std::array<ID3D12Resource, RecordingSlotCount> slotUploads;
    struct Slot { FrameDescriptorHeap heap; ID3D12Resource* constantBuffer; };
    std::array<Slot, RecordingSlotCount> _recordingSlots {};
    ID3D12PipelineState* _pipelineStateDA = nullptr;
    ID3D12PipelineState* _pipelineStateDASDA = nullptr;
    struct { int* get() const { return nullptr; } } GpuTime;

    bool DispatchRCAS(ID3D12GraphicsCommandList* list, ID3D12Resource* source, ID3D12Resource* motion,
                      RcasConstants constants, ID3D12Resource* output, FrameDescriptorHeap& heap,
                      ID3D12Resource* upload)
    {
        heap = {source, motion, output, upload};
        upload->upload = constants.Sharpness;
        *list = {&heap, upload};
        return true;
    }

    bool DispatchDepthAdaptive(ID3D12PipelineState*, ID3D12GraphicsCommandList*, ID3D12Resource*, ID3D12Resource*,
                               ID3D12Resource*, RcasConstants, ID3D12Resource*, FrameDescriptorHeap&, ID3D12Resource*)
    {
        return false;
    }

public:
    RCAS_Dx12()
    {
        for (UINT index = 0; index < RecordingSlotCount; ++index)
            _recordingSlots[index].constantBuffer = &slotUploads[index];
    }

    bool Dispatch(ID3D12GraphicsCommandList*, ID3D12Resource*, ID3D12Resource*, RcasConstants,
                  ID3D12Resource*, ID3D12Resource* = nullptr, std::optional<UINT> = std::nullopt);
};

#include "RCASDispatchProduction.inl"

bool Audit(const char* route, bool explicitSlots)
{
    constexpr UINT listCount = 3;
    constexpr std::array sharpness {0.25f, 0.50f, 0.75f};
    RCAS_Dx12 pass;
    std::array<ID3D12GraphicsCommandList, listCount> lists {};
    std::array<ID3D12Resource, listCount> sources {}, motions {}, outputs {};
    for (UINT index = 0; index < listCount; ++index)
    {
        if (!pass.Dispatch(&lists[index], &sources[index], &motions[index], {sharpness[index]},
                           &outputs[index], nullptr, explicitSlots ? std::optional<UINT>(index) : std::nullopt))
        {
            std::fprintf(stderr, "%s list=%u did not record dispatch\n", route, index);
            return false;
        }
    }

    bool intact = true;
    for (UINT index = 0; index < listCount; ++index)
    {
        const auto& list = lists[index];
        const auto& descriptors = *list.recordedHeap;
        const auto observedSharpness = descriptors.bufferView->upload;
        const bool correctDescriptors = descriptors.source == &sources[index] && descriptors.motion == &motions[index] &&
                                        descriptors.output == &outputs[index] && descriptors.bufferView == list.recordedUpload;
        const bool correctUpload = observedSharpness == sharpness[index];
        intact &= correctDescriptors && correctUpload;
        std::printf("%s list=%u heap=%p upload=%p descriptors=%s sharpness=%.2f expected=%.2f\n", route, index,
                    static_cast<const void*>(list.recordedHeap), static_cast<const void*>(list.recordedUpload),
                    correctDescriptors ? "intact" : "overwritten", observedSharpness, sharpness[index]);
    }
    return intact;
}

int main()
{
    std::puts("CPU-only production dispatch selection; fake writes to recorded addresses, no device, queue or fence.");
    const bool explicitIntact = Audit("explicit-slot control", true);
    const bool unindexedIntact = Audit("unindexed baseline", false);
    return !explicitIntact ? 2 : !unindexedIntact ? 1 : 0;
}
