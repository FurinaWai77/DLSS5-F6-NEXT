#include "NrFp8Dx12.h"
#include "NrFp8Sequence.h"

#include <dxgi.h>
#include <nvapi.h>
#include <atomic>
#include <map>
#include <mutex>

namespace DlssNr::Fp8
{
namespace
{
using Microsoft::WRL::ComPtr;
using Action = EvaluationSequence::Action;
constexpr unsigned CreateId = 0xe2436e22, LaunchId = 0x24973538, DestroyId = 0xdf295ea6;

struct Upload
{
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12Resource> source;
    bool signaled = false;
};

struct Weights
{
    ComPtr<IUnknown> device;
    WeightManifest manifest;
    ComPtr<ID3D12Resource> target;
    std::optional<Upload> upload;
    uint64_t base = 0, blend = 0;
    bool release = false;
    std::string error;
};

struct Evaluation
{
    ID3D12GraphicsCommandList* commands;
    ID3D12CommandList* native;
    ComPtr<IUnknown> identity;
    const DlssNrGpuLifetime::Token* recording;
    uint64_t generation;
    unsigned preset;
    Weights& weights;
    EvaluationSequence sequence;
};

struct Function
{
    std::string name;
    unsigned refs = 1;
};

struct Runtime
{
    std::recursive_mutex mutex;
    std::atomic<decltype(&NvAPI_D3D12_CreateCuFunction)> create = nullptr;
    std::atomic<decltype(&NvAPI_D3D12_DestroyCuFunction)> destroy = nullptr;
    std::atomic<decltype(&NvAPI_D3D12_LaunchCuKernelChain)> launch = nullptr;
    std::atomic_bool armed = false;
    std::map<std::pair<IUnknown*, NVDX_ObjectHandle>, Function> functions;
    std::map<std::pair<IUnknown*, unsigned>, Weights> weights;
    std::optional<Evaluation> evaluation;
    std::array<std::string, 2> status;
};

Runtime& State()
{
    static auto* runtime = new Runtime;
    return *runtime;
}

ComPtr<IUnknown> DeviceIdentity(ID3D12Device* device) noexcept
{
    auto identity = D3D12DeviceIdentity::NativeIdentity(device);
    return identity ? identity : D3D12DeviceIdentity::ComIdentity(device);
}

std::string& Status(Runtime& runtime, unsigned preset)
{
    return runtime.status[preset == ModelTwoTriple4k ? 1 : 0];
}

void Check(HRESULT result, const char* reason)
{
    if (FAILED(result))
        throw std::runtime_error(reason);
}

void StartUpload(Weights& weights, ID3D12Device* device, const std::filesystem::path& root, unsigned preset)
{
    weights.manifest = LoadWeightManifest(root, preset);
    const auto& manifest = weights.manifest;
    constexpr uint64_t maxBytes = 1ull << 30;
    if (manifest.binaryBytes > maxBytes)
        throw std::runtime_error("FP8 weight binary exceeds the upload limit");
    const uint64_t blendAt = (manifest.binaryBytes + 511) & ~uint64_t(511);
    const uint64_t bytes = blendAt + 512 + 4096;
    std::ifstream records(manifest.binary, std::ios::binary | std::ios::ate);
    if (!records || records.tellg() != static_cast<std::streamoff>(manifest.binaryBytes))
        throw std::runtime_error("FP8 weight binary changed after validation");
    records.seekg(0);

    Upload transfer;
    ComPtr<ID3D12Resource> target;
    D3D12_RESOURCE_DESC desc {};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = bytes;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    D3D12_HEAP_PROPERTIES heap {};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    Check(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON,
                                          nullptr, IID_PPV_ARGS(&target)), "FP8 weight buffer allocation failed");
    heap.Type = D3D12_HEAP_TYPE_UPLOAD;
    desc.Flags = D3D12_RESOURCE_FLAG_NONE;
    Check(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_GENERIC_READ,
                                          nullptr, IID_PPV_ARGS(&transfer.source)), "FP8 upload buffer allocation failed");
    void* mapped = nullptr;
    const D3D12_RANGE noRead { 0, 0 };
    Check(transfer.source->Map(0, &noRead, &mapped), "FP8 upload buffer map failed");
    records.read(static_cast<char*>(mapped), static_cast<std::streamsize>(manifest.binaryBytes));
    std::memset(static_cast<char*>(mapped) + manifest.binaryBytes, 0, static_cast<size_t>(bytes - manifest.binaryBytes));
    std::memcpy(static_cast<char*>(mapped) + blendAt, &HistoryBlendWeight, sizeof(HistoryBlendWeight));
    transfer.source->Unmap(0, nullptr);
    if (!records)
        throw std::runtime_error("FP8 weight binary is truncated");

    D3D12_COMMAND_QUEUE_DESC queueDesc {};
    queueDesc.Type = D3D12_COMMAND_LIST_TYPE_COPY;
    Check(device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&transfer.queue)), "FP8 upload queue creation failed");
    Check(device->CreateCommandAllocator(queueDesc.Type, IID_PPV_ARGS(&transfer.allocator)), "FP8 upload allocator creation failed");
    Check(device->CreateCommandList(0, queueDesc.Type, transfer.allocator.Get(), nullptr, IID_PPV_ARGS(&transfer.list)),
          "FP8 upload list creation failed");
    Check(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&transfer.fence)), "FP8 upload fence creation failed");
    transfer.list->CopyBufferRegion(target.Get(), 0, transfer.source.Get(), 0, bytes);
    Check(transfer.list->Close(), "FP8 upload list close failed");
    weights.base = target->GetGPUVirtualAddress();
    if (!weights.base)
        throw std::runtime_error("FP8 buffer has no GPU virtual address");
    weights.blend = weights.base + blendAt;
    weights.target = std::move(target);
    auto& pending = weights.upload.emplace(std::move(transfer));
    ID3D12CommandList* lists[] { pending.list.Get() };
    pending.queue->ExecuteCommandLists(1, lists);
    pending.signaled = SUCCEEDED(pending.queue->Signal(pending.fence.Get(), 1));
}

bool UploadReady(Weights& weights)
{
    if (weights.upload)
    {
        auto& transfer = *weights.upload;
        if (!transfer.signaled)
            transfer.signaled = SUCCEEDED(transfer.queue->Signal(transfer.fence.Get(), 1));
        const auto value = transfer.fence->GetCompletedValue();
        if (value == UINT64_MAX)
        {
            weights.upload.reset();
            weights.target.Reset();
            weights.error = "Device removed during FP8 upload";
        }
        else if (value != 0)
            weights.upload.reset();
    }
    return weights.target && !weights.upload;
}

NvAPI_Status __cdecl CreateFunction(ID3D12Device* device, NVDX_ObjectHandle module, const char* name, NVDX_ObjectHandle* out)
{
    auto& runtime = State();
    const auto result = runtime.create.load()(device, module, name, out);
    if (result == NVAPI_OK && name && out && *out)
    {
        try
        {
            auto identity = DeviceIdentity(device);
            if (identity)
            {
                std::lock_guard guard(runtime.mutex);
                const auto key = std::pair { identity.Get(), *out };
                const auto found = runtime.functions.find(key);
                if (found != runtime.functions.end() && found->second.name == name)
                    ++found->second.refs;
                else
                    runtime.functions.insert_or_assign(key, Function { name });
            }
        }
        catch (...) {}
    }
    return result;
}

NvAPI_Status __cdecl DestroyFunction(ID3D12Device* device, NVDX_ObjectHandle handle)
{
    auto& runtime = State();
    auto identity = DeviceIdentity(device);
    std::lock_guard guard(runtime.mutex);
    const auto result = runtime.destroy.load()(device, handle);
    if (result == NVAPI_OK)
    {
        const auto found = runtime.functions.find({ identity.Get(), handle });
        if (found != runtime.functions.end() && --found->second.refs == 0)
            runtime.functions.erase(found);
    }
    return result;
}

NvAPI_Status __cdecl Launch(ID3D12GraphicsCommandList* commands, const NVAPI_CU_KERNEL_LAUNCH_PARAMS* kernels, NvU32 count)
{
    auto& runtime = State();
    const auto forward = runtime.launch.load();
    if (!runtime.armed.load(std::memory_order_acquire))
        return forward(commands, kernels, count);

    std::unique_lock guard(runtime.mutex);
    if (!runtime.evaluation || (commands != runtime.evaluation->commands && commands != runtime.evaluation->native &&
        D3D12DeviceIdentity::ComIdentity(commands).Get() != runtime.evaluation->identity.Get()))
    {
        guard.unlock();
        return forward(commands, kernels, count);
    }

    auto& evaluation = *runtime.evaluation;
    std::string_view name;
    for (NvU32 index = 0; kernels && index < count; ++index)
    {
        const auto found = runtime.functions.find({ evaluation.weights.device.Get(), kernels[index].hFunction });
        if (found != runtime.functions.end())
        {
            name = found->second.name;
            if (name == "cc_cb_clear")
                break;
        }
    }
    LaunchPatch patch {};
    const auto action = evaluation.sequence.Observe(name, kernels ? count : 0, count == 1 && kernels ? kernels->pParams : nullptr,
                                                    count == 1 && kernels ? kernels->paramSize : 0, patch);
    if (action == Action::Reject)
        return NVAPI_ERROR;

    NvAPI_Status result;
    if (action == Action::Replace)
    {
        std::array<unsigned char, MaxParameterBytes> parameters;
        std::memcpy(parameters.data(), kernels->pParams, kernels->paramSize);
        ReplaceWeightPointers(parameters.data(), patch, evaluation.weights.base, evaluation.weights.blend);
        auto modified = *kernels;
        modified.pParams = parameters.data();
        result = forward(commands, &modified, 1);
    }
    else
        result = forward(commands, kernels, count);
    evaluation.sequence.Receipt(action, result == NVAPI_OK);
    return result;
}
}

void* WrapNvapi(unsigned id, void* original)
{
    if (!original || (id != CreateId && id != LaunchId && id != DestroyId))
        return original;
    auto& runtime = State();
    switch (id)
    {
    case CreateId: runtime.create = reinterpret_cast<decltype(&NvAPI_D3D12_CreateCuFunction)>(original); return &CreateFunction;
    case LaunchId: runtime.launch = reinterpret_cast<decltype(&NvAPI_D3D12_LaunchCuKernelChain)>(original); return &Launch;
    case DestroyId: runtime.destroy = reinterpret_cast<decltype(&NvAPI_D3D12_DestroyCuFunction)>(original); return &DestroyFunction;
    default: return original;
    }
}

bool BeginDx12(unsigned preset, const std::filesystem::path& root, ID3D12GraphicsCommandList* commands,
              const DlssNrGpuLifetime::Use& recording)
{
    auto& runtime = State();
    std::lock_guard guard(runtime.mutex);
    auto& status = Status(runtime, preset);
    try
    {
        if (!WeightSet(preset) || !commands || !recording || !recording->listOwner ||
            recording->closed || recording->quarantined || runtime.evaluation)
            throw std::runtime_error("FP8 recording unavailable");
        auto* list = recording->listOwner.Get();
        auto listIdentity = D3D12DeviceIdentity::ComIdentity(list);
        ComPtr<ID3D12Device> device;
        Check(list->GetDevice(IID_PPV_ARGS(&device)), "FP8 recording device unavailable");
        auto identity = DeviceIdentity(device.Get());
        if (!identity || !listIdentity)
            throw std::runtime_error("FP8 recording identity unavailable");

        for (auto entry = runtime.weights.begin(); entry != runtime.weights.end();)
        {
            if (entry->second.release)
            {
                UploadReady(entry->second);
                if (!entry->second.upload)
                {
                    entry = runtime.weights.erase(entry);
                    continue;
                }
            }
            ++entry;
        }
        auto [entry, inserted] = runtime.weights.try_emplace({ identity.Get(), preset });
        auto& weights = entry->second;
        if (inserted)
        {
            weights.device = identity;
            try { StartUpload(weights, device.Get(), root, preset); }
            catch (const std::exception& error) { weights.error = error.what(); }
        }
        weights.release = false;
        const bool ready = UploadReady(weights);
        if (!weights.error.empty())
            throw std::runtime_error(weights.error);
        if (!ready)
        {
            status = "FP8 weight upload pending";
            return false;
        }
        if (!recording->Retain(weights.target.Get()))
            throw std::runtime_error("Could not retain FP8 weights on the NR recording");
        runtime.evaluation.emplace(Evaluation { commands, list, std::move(listIdentity), recording.get(),
                                                recording->generation, preset, weights,
                                                EvaluationSequence(weights.manifest) });
        runtime.armed.store(true, std::memory_order_release);
        return true;
    }
    catch (const std::exception& error)
    {
        status = error.what();
        return false;
    }
}

bool EndDx12(unsigned preset, const DlssNrGpuLifetime::Use& recording, bool evaluated)
{
    auto& runtime = State();
    std::lock_guard guard(runtime.mutex);
    if (!runtime.evaluation)
        return false;
    runtime.armed.store(false, std::memory_order_release);
    const auto& evaluation = *runtime.evaluation;
    const auto actualPreset = evaluation.preset;
    const bool complete = evaluated && preset == actualPreset && recording && recording.get() == evaluation.recording &&
                          recording->generation == evaluation.generation && !recording->closed && evaluation.sequence.Complete();
    runtime.evaluation.reset();
    Status(runtime, actualPreset) = complete ? "FP8 model recorded" : "FP8 Model A kernel sequence did not match or did not finish";
    return complete;
}

void ReleaseDx12(ID3D12Device* device)
{
    auto identity = DeviceIdentity(device);
    if (!identity)
        return;
    auto& runtime = State();
    std::lock_guard guard(runtime.mutex);
    for (const auto preset : { ModelTwoDouble4k, ModelTwoTriple4k })
    {
        const auto entry = runtime.weights.find({ identity.Get(), preset });
        if (entry == runtime.weights.end())
            continue;
        if (runtime.evaluation && &runtime.evaluation->weights == &entry->second)
            continue;
        UploadReady(entry->second);
        if (entry->second.upload)
            entry->second.release = true;
        else
            runtime.weights.erase(entry);
        Status(runtime, preset).clear();
    }
}

void RefuseDx12(unsigned preset, const char* reason)
{
    auto& runtime = State();
    std::lock_guard guard(runtime.mutex);
    Status(runtime, preset) = reason;
}

std::string StatusDx12(unsigned preset)
{
    auto& runtime = State();
    std::lock_guard guard(runtime.mutex);
    return Status(runtime, preset);
}
}
