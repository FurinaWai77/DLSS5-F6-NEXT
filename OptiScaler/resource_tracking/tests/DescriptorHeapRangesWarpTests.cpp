#define NOMINMAX
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <runtime/PrivateGraphicsScope.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace
{
unsigned checks = 0;

void Check(bool condition, const char* label)
{
    if (!condition)
    {
        std::fprintf(stderr, "DescriptorHeapRangesWarp: %s\n", label);
        std::exit(1);
    }
    ++checks;
}

template <class... Args> void IgnoreLog(Args&&...) {}
#define LOG_TRACE IgnoreLog
#define LOG_DEBUG IgnoreLog
#define LOG_ERROR IgnoreLog

struct DescriptorResourceInfo {};
struct HeapInfo;

struct State
{
    bool skipHeapCapture = false;
    static State& Instance()
    {
        static State state;
        return state;
    }
};

struct ResTrack_Dx12
{
    static HRESULT hkCreateDescriptorHeap(ID3D12Device*, D3D12_DESCRIPTOR_HEAP_DESC*, REFIID, void**);
    static std::shared_ptr<HeapInfo> GetHeapByCpuHandle(SIZE_T);
    static std::shared_ptr<HeapInfo> GetHeapByCpuHandleRTV(SIZE_T);
    static std::shared_ptr<HeapInfo> GetHeapByCpuHandleSRV(SIZE_T);
    static std::shared_ptr<HeapInfo> GetHeapByCpuHandleUAV(SIZE_T);
    static std::shared_ptr<HeapInfo> GetHeapByGpuHandleGR(SIZE_T);
    static std::shared_ptr<HeapInfo> GetHeapByGpuHandleCR(SIZE_T);
};

using PFN_HeapRelease = ULONG(STDMETHODCALLTYPE*)(ID3D12DescriptorHeap*);
PFN_HeapRelease o_HeapRelease = +[](ID3D12DescriptorHeap* heap) -> ULONG { return heap->Release(); };
const auto o_CreateDescriptorHeap = [](ID3D12Device* device, D3D12_DESCRIPTOR_HEAP_DESC* desc, REFIID iid, void** output)
{
    return device->CreateDescriptorHeap(desc, iid, output);
};

[[noreturn]] void UnexpectedDetour()
{
    std::fprintf(stderr, "DescriptorHeapRangesWarp: test must not install a detour\n");
    std::exit(1);
}

ULONG STDMETHODCALLTYPE hkHeapRelease(ID3D12DescriptorHeap*) { UnexpectedDetour(); }
LONG DetourTransactionBegin() { UnexpectedDetour(); }
LONG DetourUpdateThread(HANDLE) { UnexpectedDetour(); }
LONG DetourAttach(PVOID*, PFN_HeapRelease) { UnexpectedDetour(); }
LONG DetourTransactionCommit() { UnexpectedDetour(); }

#include "DescriptorHeapRangesProduction.inl"

ComPtr<ID3D12DescriptorHeap> CheckHeap(ID3D12Device* device, D3D12_DESCRIPTOR_HEAP_TYPE type,
                                       D3D12_DESCRIPTOR_HEAP_FLAGS flags)
{
    D3D12_DESCRIPTOR_HEAP_DESC desc {};
    desc.Type = type;
    desc.Flags = flags;
    desc.NumDescriptors = 3;
    ComPtr<ID3D12DescriptorHeap> heap;
    Check(ResTrack_Dx12::hkCreateDescriptorHeap(device, &desc, IID_PPV_ARGS(&heap)) == S_OK, "create tracked WARP heap");

    const auto cpuStart = heap->GetCPUDescriptorHandleForHeapStart().ptr;
    const SIZE_T increment = device->GetDescriptorHandleIncrementSize(type);
    const auto lastOffset = (desc.NumDescriptors - 1) * increment;
    const auto endOffset = desc.NumDescriptors * increment;
    const auto registered = ResTrack_Dx12::GetHeapByCpuHandle(cpuStart);
    Check(registered && registered->heap == heap.Get() && registered->type == static_cast<UINT>(type),
          "CPU start identifies the heap");
    Check(ResTrack_Dx12::GetHeapByCpuHandle(cpuStart + lastOffset) == registered, "CPU range includes last descriptor");
    Check(ResTrack_Dx12::GetHeapByCpuHandle(cpuStart + endOffset) != registered, "CPU range has exclusive end");

    if (type == D3D12_DESCRIPTOR_HEAP_TYPE_RTV)
        Check(ResTrack_Dx12::GetHeapByCpuHandleRTV(cpuStart) == registered, "RTV lookup keeps CPU-only heap");
    else
        Check(ResTrack_Dx12::GetHeapByCpuHandleSRV(cpuStart) == registered &&
                  ResTrack_Dx12::GetHeapByCpuHandleUAV(cpuStart) == registered,
              "SRV and UAV lookups keep CPU range");

    if (flags == D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE)
    {
        const auto gpuStart = heap->GetGPUDescriptorHandleForHeapStart().ptr;
        Check(gpuStart != 0 && registered->gpuStart == gpuStart && registered->gpuEnd == gpuStart + endOffset,
              "shader-visible heap registers its WARP GPU range");
        Check(ResTrack_Dx12::GetHeapByGpuHandleGR(gpuStart) == registered &&
                  ResTrack_Dx12::GetHeapByGpuHandleCR(gpuStart) == registered,
              "graphics and compute find the shader-visible GPU range");
        Check(ResTrack_Dx12::GetHeapByGpuHandleGR(gpuStart + lastOffset) == registered &&
                  ResTrack_Dx12::GetHeapByGpuHandleCR(gpuStart + lastOffset) == registered,
              "GPU range includes last descriptor");
        Check(ResTrack_Dx12::GetHeapByGpuHandleGR(gpuStart + endOffset) != registered &&
                  ResTrack_Dx12::GetHeapByGpuHandleCR(gpuStart + endOffset) != registered,
              "GPU range has exclusive end");
    }
    else
    {
        Check(registered->gpuStart == 0 && registered->gpuEnd == 0, "CPU-only heap has no GPU range");
        Check(!ResTrack_Dx12::GetHeapByGpuHandleGR(1) && !ResTrack_Dx12::GetHeapByGpuHandleCR(1),
              "nonzero near-null GPU handle must not match a CPU-only heap");
    }
    return heap;
}
}

int main()
{
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<ID3D12Device> device;
    Check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)) == S_OK, "create DXGI factory");
    Check(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)) == S_OK, "find WARP adapter");
    Check(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)) == S_OK, "create WARP device");

    const std::array heaps {
        CheckHeap(device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_RTV, D3D12_DESCRIPTOR_HEAP_FLAG_NONE),
        CheckHeap(device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, D3D12_DESCRIPTOR_HEAP_FLAG_NONE),
        CheckHeap(device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE),
    };
    const auto generation = gHeapGeneration.load();
    const auto registrySize = fgHeaps.size();
    ComPtr<ID3D12DescriptorHeap> privateHeap;
    D3D12_DESCRIPTOR_HEAP_DESC desc{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1024, D3D12_DESCRIPTOR_HEAP_FLAG_NONE};
    {
        PrivateGraphics::DescriptorMirror mirror;
        mirror.BeginHeapCreation(&desc);
        Check(ResTrack_Dx12::hkCreateDescriptorHeap(device.Get(), &desc, IID_PPV_ARGS(&privateHeap)) == S_OK && privateHeap,
            "private mirror forwards the actual allocation");
        Check(mirror.EndHeapCreation(), "the real registration path acknowledged the private mirror");
    }
    Check(gHeapGeneration.load() == generation && fgHeaps.size() == registrySize &&
        !ResTrack_Dx12::GetHeapByCpuHandle(privateHeap->GetCPUDescriptorHandleForHeapStart().ptr),
        "private mirror did not register or invalidate the handle cache");
    const auto ordinary = CheckHeap(device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, D3D12_DESCRIPTOR_HEAP_FLAG_NONE);
    Check(gHeapGeneration.load() != generation && fgHeaps.size() == registrySize + 1,
        "ordinary CPU-only heap still registers after the private scope");
    std::printf("DescriptorHeapRangesWarp: %u checks passed\n", checks);
}
