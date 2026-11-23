// SPDX-License-Identifier: GPL-3.0-or-later
#include "../PresentQueue.h"
#include <dxgi1_6.h>
#include <cstdio>
#include <stdexcept>

using Microsoft::WRL::ComPtr;
namespace
{
unsigned checks = 0;
void Check(bool value, const char* label)
{
    ++checks;
    if (!value) throw std::runtime_error(label);
}
class Alias final : public IUnknown
{
    ComPtr<ID3D12CommandQueue> queue_;
public:
    ULONG refs = 1;
    explicit Alias(ID3D12CommandQueue* queue) : queue_(queue) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** result) override
    {
        *result = nullptr;
        if (iid == __uuidof(IUnknown)) { *result = static_cast<IUnknown*>(this); AddRef(); return S_OK; }
        if (queue_ && iid == __uuidof(ID3D12CommandQueue)) return queue_->QueryInterface(iid, result);
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { return --refs; }
};

class ProxyQueue final : public ID3D12CommandQueue
{
    ComPtr<IUnknown> native_;

public:
    ULONG refs = 1;

    explicit ProxyQueue(IUnknown* native) : native_(native) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** result) override
    {
        *result = nullptr;
        if (iid == __uuidof(IUnknown) || iid == __uuidof(ID3D12CommandQueue))
        {
            *result = static_cast<ID3D12CommandQueue*>(this);
            AddRef();
            return S_OK;
        }
        if (iid == MenuPresent::NativeInterfaceId)
        {
            *result = native_.Get();
            if (!native_)
                return E_NOINTERFACE;
            native_->AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { return --refs; }
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID, UINT*, void*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID, UINT, const void*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID, const IUnknown*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetName(LPCWSTR) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetDevice(REFIID, void**) override { return E_NOTIMPL; }
    void STDMETHODCALLTYPE UpdateTileMappings(ID3D12Resource*, UINT, const D3D12_TILED_RESOURCE_COORDINATE*,
        const D3D12_TILE_REGION_SIZE*, ID3D12Heap*, UINT, const D3D12_TILE_RANGE_FLAGS*, const UINT*, const UINT*,
        D3D12_TILE_MAPPING_FLAGS) override {}
    void STDMETHODCALLTYPE CopyTileMappings(ID3D12Resource*, const D3D12_TILED_RESOURCE_COORDINATE*, ID3D12Resource*,
        const D3D12_TILED_RESOURCE_COORDINATE*, const D3D12_TILE_REGION_SIZE*, D3D12_TILE_MAPPING_FLAGS) override {}
    void STDMETHODCALLTYPE ExecuteCommandLists(UINT, ID3D12CommandList* const*) override {}
    void STDMETHODCALLTYPE SetMarker(UINT, const void*, UINT) override {}
    void STDMETHODCALLTYPE BeginEvent(UINT, const void*, UINT) override {}
    void STDMETHODCALLTYPE EndEvent() override {}
    HRESULT STDMETHODCALLTYPE Signal(ID3D12Fence*, UINT64) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Wait(ID3D12Fence*, UINT64) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetTimestampFrequency(UINT64*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetClockCalibration(UINT64*, UINT64*) override { return E_NOTIMPL; }
    D3D12_COMMAND_QUEUE_DESC STDMETHODCALLTYPE GetDesc() override { return {}; }
};
}
int main()
{
    try
    {
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter> warp;
        ComPtr<ID3D12Device> device;
        Check(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))), "create factory");
        Check(SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))), "get WARP adapter");
        Check(SUCCEEDED(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))), "create WARP device");
        D3D12_COMMAND_QUEUE_DESC desc {};
        ComPtr<ID3D12CommandQueue> first, second;
        Check(SUCCEEDED(device->CreateCommandQueue(&desc, IID_PPV_ARGS(&first))), "create first queue");
        Check(SUCCEEDED(device->CreateCommandQueue(&desc, IID_PPV_ARGS(&second))), "create second queue");
        Alias source(first.Get());
        Check(static_cast<IUnknown*>(&source) != static_cast<IUnknown*>(first.Get()), "COM input and queue addresses differ");
        const auto plain = MenuPresent::ResolveQueue(&source);
        Check(plain.Get() == first.Get(), "ordinary queue is obtained through its typed interface");
        ComPtr<ID3D12Device> owner;
        Check(SUCCEEDED(plain->GetDevice(IID_PPV_ARGS(&owner))) && owner.Get() == device.Get(), "resolved queue has actual work device");

        Alias native(second.Get());
        Check(static_cast<IUnknown*>(&native) != static_cast<IUnknown*>(second.Get()),
            "proxy native identity differs from the native queue address");
        ProxyQueue proxy(&native);
        Alias incoming(&proxy);
        const auto unwrapped = MenuPresent::ResolveQueue(&incoming);
        Check(unwrapped.Get() == second.Get(), "native identity is queried for its typed queue");
        ComPtr<ID3D12Device> nativeOwner;
        Check(SUCCEEDED(unwrapped->GetDevice(IID_PPV_ARGS(&nativeOwner))) && nativeOwner.Get() == device.Get(),
            "resolved proxy queue dispatches GetDevice to the WARP queue");
        Check(proxy.refs == 2 && native.refs == 2 && incoming.refs == 1, "temporary proxy and identity references released");

        Alias notQueue(nullptr);
        ProxyQueue invalidProxy(&notQueue);
        Check(!MenuPresent::ResolveQueue(&invalidProxy), "proxy with a non-queue native identity has no queue route");
        Check(!MenuPresent::ResolveQueue(&notQueue), "non-queue input has no queue route");
        Check(!MenuPresent::ResolveQueue(nullptr), "null input has no queue route");
        Check(invalidProxy.refs == 1 && notQueue.refs == 2 && source.refs == 1, "invalid inputs release temporary references");
    }
    catch (const std::exception& error) { std::fprintf(stderr, "FAILED: %s\n", error.what()); return 1; }
    std::printf("PresentQueue: %u checks passed\n", checks);
}
