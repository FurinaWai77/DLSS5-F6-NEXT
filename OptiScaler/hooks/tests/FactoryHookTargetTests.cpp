// SPDX-License-Identifier: GPL-3.0-or-later
#include "../FactoryHookTarget.h"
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
class Proxy final : public IDXGIFactory
{
    ComPtr<IUnknown> inner_;
    GUID protocol_;
public:
    ULONG refs = 1;
    unsigned lookups = 0;
    Proxy(IUnknown* inner, const GUID& protocol) : inner_(inner), protocol_(protocol) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** result) override
    {
        *result = nullptr;
        if (iid == __uuidof(IUnknown) || iid == __uuidof(IDXGIFactory))
        { *result = static_cast<IDXGIFactory*>(this); AddRef(); return S_OK; }
        if (iid == protocol_)
        { ++lookups; return inner_->QueryInterface(__uuidof(IUnknown), result); }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { return --refs; }
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID, UINT, const void*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID, const IUnknown*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID, UINT*, void*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetParent(REFIID, void**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE EnumAdapters(UINT, IDXGIAdapter**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE MakeWindowAssociation(HWND, UINT) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetWindowAssociation(HWND*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateSwapChain(IUnknown*, DXGI_SWAP_CHAIN_DESC*, IDXGISwapChain**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateSoftwareAdapter(HMODULE, IDXGIAdapter**) override { return E_NOTIMPL; }
};
}
int main()
{
    try
    {
        ComPtr<IDXGIFactory> real;
        Check(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&real))), "create real system DXGI factory");
        Check(!FactoryHookTarget::Resolve(nullptr), "null factory has no hook target");
        Check(FactoryHookTarget::Resolve(real.Get()).Get() == real.Get(), "ordinary factory identity stays unchanged");
        Proxy reshade(real.Get(), FactoryHookTarget::ReShadeOriginal);
        IDXGIFactory* gameFactory = &reshade;
        {
            const auto target = FactoryHookTarget::Resolve(gameFactory);
            Check(target.Get() == real.Get(), "ReShade factory hook installs behind proxy");
            Check(gameFactory == &reshade && reshade.refs == 1, "game receives original proxy with balanced references");
            ComPtr<IDXGIFactory2> modern;
            Check(SUCCEEDED(target.As(&modern)), "real target exposes exact modern factory methods");
        }
        Proxy streamline(&reshade, FactoryHookTarget::StreamlineOriginal);
        {
            const auto target = FactoryHookTarget::Resolve(&streamline);
            Check(target.Get() == real.Get(), "Streamline outside ReShade resolves both original protocols");
        }
        Check(streamline.refs == 1 && reshade.refs == 2, "nested lookup retains no additional proxy references");
        Check(reshade.lookups == 2 && streamline.lookups == 1, "each lookup follows only the explicit protocols");
    }
    catch (const std::exception& error) { std::fprintf(stderr, "FAILED: %s\n", error.what()); return 1; }
    std::printf("FactoryHookTarget: %u checks passed\n", checks);
}
