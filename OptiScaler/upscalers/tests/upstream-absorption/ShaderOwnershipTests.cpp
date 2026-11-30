// SPDX-License-Identifier: GPL-3.0-or-later
#include <d3d11.h>
#include <wrl/client.h>
#include <cstdio>
#include <stdexcept>

using Microsoft::WRL::ComPtr;
#define SAFE_RELEASE(value) do { if (value) { (value)->Release(); (value) = nullptr; } } while (false)
#define LOG_ERROR(...) ((void)0)
#define LOG_FUNC() ((void)0)
struct State
{
    bool isShuttingDown = false;
    static State& Instance() { static State state; return state; }
};
struct CreationDevice
{
    ID3D11Device* real;
    bool failSrv = false, failUav = false;
    bool failTexture = false;
    HRESULT CreateShaderResourceView(ID3D11Resource* resource, const D3D11_SHADER_RESOURCE_VIEW_DESC* view,
        ID3D11ShaderResourceView** result)
    {
        // A failed wrapper is allowed to leave the out pointer untouched. The
        // production owner must clear its released reference before calling it.
        return failSrv ? E_OUTOFMEMORY : real->CreateShaderResourceView(resource, view, result);
    }
    HRESULT CreateUnorderedAccessView(ID3D11Resource* resource, const D3D11_UNORDERED_ACCESS_VIEW_DESC* view,
        ID3D11UnorderedAccessView** result)
    {
        return failUav ? E_OUTOFMEMORY : real->CreateUnorderedAccessView(resource, view, result);
    }
    HRESULT CreateTexture2D(const D3D11_TEXTURE2D_DESC* desc, const D3D11_SUBRESOURCE_DATA* data,
        ID3D11Texture2D** result)
    {
        return failTexture ? E_OUTOFMEMORY : real->CreateTexture2D(desc, data, result);
    }
};
// Private host declarations only: the runner extracts all five method bodies
// from current production files. Success uses real WARP views and resources.
struct Shader_Dx11
{
    bool _init = true;
    CreationDevice* _device = nullptr;
    ID3D11ComputeShader* _computeShader = nullptr;
    ID3D11Buffer* _constantBuffer = nullptr;
    ID3D11Texture2D* _buffer = nullptr;
    ID3D11ShaderResourceView* _srvInput = nullptr;
    ID3D11UnorderedAccessView* _uavOutput = nullptr;
    ID3D11Texture2D* _currentInResource = nullptr;
    ID3D11Texture2D* _currentOutResource = nullptr;
    ~Shader_Dx11();
    static DXGI_FORMAT TranslateTypelessFormats(DXGI_FORMAT);
    bool InitializeSRV(ID3D11Texture2D*, ID3D11Texture2D*&, ID3D11ShaderResourceView*&);
    bool InitializeUAV(ID3D11Texture2D*, ID3D11Texture2D*&, ID3D11UnorderedAccessView*&);
};
struct RCAS_Dx11 : Shader_Dx11
{
    ID3D11ComputeShader* _computeShaderDA = nullptr;
    ID3D11ComputeShader* _computeShaderDASDA = nullptr;
    ID3D11ShaderResourceView* _srvMotionVectors = nullptr;
    ID3D11ShaderResourceView* _srvDepth = nullptr;
    ID3D11Texture2D* _currentMotionVectors = nullptr;
    ID3D11Texture2D* _currentDepth = nullptr;
    ~RCAS_Dx11();
};
struct FSR31FeatureDx11
{
    struct D3D11_TEXTURE2D_RESOURCE_C
    {
        struct { UINT Width, Height; DXGI_FORMAT Format; UINT BindFlags; } Desc {};
        ID3D11Texture2D* Texture = nullptr;
        bool usingOriginal = false;
    };
    CreationDevice* Device;
    ID3D11DeviceContext* DeviceContext;
    D3D11_TEXTURE2D_RESOURCE_C bufferColor {};
    bool CopyTexture(ID3D11Resource*, D3D11_TEXTURE2D_RESOURCE_C*, UINT, bool);
    void ReleaseResources();
};
#include "UpstreamShaderOwnership.inl"
namespace
{
unsigned checks = 0;
void Check(bool value, const char* label)
{
    ++checks;
    if (!value) throw std::runtime_error(label);
}
ULONG References(IUnknown* object) { object->AddRef(); return object->Release(); }
}
int main()
{
    try
    {
        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> context;
        Check(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
            D3D11_SDK_VERSION, &device, nullptr, &context)), "create WARP device");
        CreationDevice creation {device.Get()};
        D3D11_TEXTURE2D_DESC desc {};
        desc.Width = desc.Height = 4;
        desc.MipLevels = desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
        ComPtr<ID3D11Texture2D> first, second;
        Check(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &first)), "create first resource");
        Check(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &second)), "create replacement resource");
        {
            Shader_Dx11 cache;
            cache._device = &creation;
            Check(cache.InitializeSRV(first.Get(), cache._currentInResource, cache._srvInput), "create original SRV");
            creation.failSrv = true;
            Check(!cache.InitializeSRV(second.Get(), cache._currentInResource, cache._srvInput), "replacement SRV failure returns false");
            Check(!cache._srvInput, "released SRV pointer stays null on untouched failure output");
            creation.failSrv = false;
            Check(cache.InitializeSRV(first.Get(), cache._currentInResource, cache._srvInput), "same old key retries after SRV failure");
            Check(cache.InitializeSRV(second.Get(), cache._currentInResource, cache._srvInput), "later replacement SRV succeeds");
            Check(cache.InitializeUAV(first.Get(), cache._currentOutResource, cache._uavOutput), "create original UAV");
            creation.failUav = true;
            Check(!cache.InitializeUAV(second.Get(), cache._currentOutResource, cache._uavOutput), "replacement UAV failure returns false");
            Check(!cache._uavOutput, "released UAV pointer stays null on untouched failure output");
            creation.failUav = false;
            Check(cache.InitializeUAV(first.Get(), cache._currentOutResource, cache._uavOutput), "same old key retries after UAV failure");
            Check(cache.InitializeUAV(second.Get(), cache._currentOutResource, cache._uavOutput), "later replacement UAV succeeds");
        }
        const ULONG firstBefore = References(first.Get()), secondBefore = References(second.Get());
        // Keep two spare references so a negative-control over-release can be
        // measured without destroying the object before the assertion.
        first->AddRef(); first->AddRef(); second->AddRef(); second->AddRef();
        {
            RCAS_Dx11 rcas;
            rcas._device = &creation;
            rcas._currentMotionVectors = first.Get();
            rcas._currentDepth = second.Get();
            Check(SUCCEEDED(device->CreateShaderResourceView(first.Get(), nullptr, &rcas._srvMotionVectors)), "create owned motion SRV");
            Check(SUCCEEDED(device->CreateShaderResourceView(second.Get(), nullptr, &rcas._srvDepth)), "create owned depth SRV");
        }
        Check(References(first.Get()) == firstBefore + 2, "RCAS releases owned view, not borrowed motion resource");
        Check(References(second.Get()) == secondBefore + 2, "RCAS releases owned view, not borrowed depth resource");
        first->Release(); first->Release(); second->Release(); second->Release();

        const UINT requiredFlags = desc.BindFlags;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        ComPtr<ID3D11Texture2D> copySource, resizedSource;
        Check(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &copySource)), "create FSR source that requires a copy");
        desc.Width *= 2;
        Check(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &resizedSource)), "create resized FSR source");
        FSR31FeatureDx11 fsr { &creation, context.Get() };
        auto& color = fsr.bufferColor;
        Check(fsr.CopyTexture(copySource.Get(), &color, requiredFlags, false) && color.Texture && !color.usingOriginal,
              "FSR allocates its private texture");
        ComPtr<ID3D11Texture2D> privateCopy = color.Texture;
        const auto privateReferences = References(privateCopy.Get());
        Check(fsr.CopyTexture(first.Get(), &color, requiredFlags, false) && color.Texture == first.Get() &&
              color.usingOriginal, "FSR switches to the exact borrowed texture");
        Check(References(privateCopy.Get()) == privateReferences - 1, "FSR releases the owned copy exactly once");
        Check(References(first.Get()) == firstBefore, "FSR does not retain the borrowed texture");
        fsr.ReleaseResources();
        Check(References(first.Get()) == firstBefore, "FSR cleanup does not release a borrowed texture");
        Check(fsr.CopyTexture(copySource.Get(), &color, requiredFlags, false) && !color.usingOriginal,
              "FSR can switch from a borrowed texture back to a copy");
        Check(References(first.Get()) == firstBefore, "FSR reallocation leaves the borrowed reference alone");
        privateCopy = color.Texture;
        const auto beforeFailure = References(privateCopy.Get());
        creation.failTexture = true;
        Check(!fsr.CopyTexture(resizedSource.Get(), &color, requiredFlags, false) && !color.Texture,
              "failed replacement cannot leave a stale released pointer");
        Check(References(privateCopy.Get()) == beforeFailure - 1, "failed reallocation releases the previous copy");
        creation.failTexture = false;
        Check(fsr.CopyTexture(resizedSource.Get(), &color, requiredFlags, false) && color.Texture,
              "FSR retries allocation after failure");
        fsr.ReleaseResources();
    }
    catch (const std::exception& error) { std::fprintf(stderr, "FAILED: %s\n", error.what()); return 1; }
    std::printf("Dx11ShaderOwnership: %u checks passed\n", checks);
}
