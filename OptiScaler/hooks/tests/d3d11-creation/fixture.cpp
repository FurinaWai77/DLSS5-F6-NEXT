// SPDX-License-Identifier: GPL-3.0-or-later
#include <hooks/MethodHooks.h>
#include <hooks/Hook_Utils.h>
#include <inputs/taa/TaaConstantBuffer.h>
#include <d3dcompiler.h>
#include <array>
#include <cassert>
#include <cstdio>
#include <vector>

using Microsoft::WRL::ComPtr;
static std::recursive_mutex hookLifecycle;
using PFN_CreateSamplerState = rewrite_signature<decltype(&ID3D11Device::CreateSamplerState)>::type;
using PFN_Release = rewrite_signature<decltype(&IUnknown::Release)>::type;
static bool enabled = true, internal = false, writeCoverage = true;
static int mutationKind = -1;
static bool dropForwardedInitial = false;
static unsigned layoutRecords = 0, shaderRecords = 0, miRecords = 0;
static unsigned coverageTrue = 0, coverageFalse = 0, warnings = 0;
template<class... Args> static void Warn(Args&&...) { ++warnings; }
#define LOG_WARN(...) Warn(__VA_ARGS__)
#define LOG_ERROR(...) Warn(__VA_ARGS__)
struct RouteStub { void AppendSlots(std::vector<HookOwnership::Own::Slot*>&) {} };
static RouteStub o_D3D11CreateDevice, o_D3D11CreateDeviceAndSwapChain, o_D3D11On12CreateDevice;
namespace D3D11On12FactoryRoutes { static RouteStub routes; }
namespace D3D11Hooks { LONG InstallGimiCreationHooks(ID3D11Device*) noexcept; void Unhook(); }
namespace GenericDepthDx11 {
bool ModInternal() { return internal; }
bool EnsureTaaWriteCoverage(ID3D11Device*) { return writeCoverage; }
void RevokeModStreamOutputCoverage() {}
}
namespace DrawObservationDx11 {
std::uint64_t ShaderByteHash(const void*, SIZE_T) { return 42; }
template<class T> void RememberShader(T*, std::uint64_t, SIZE_T) { ++shaderRecords; }
}
namespace taa {
template<class T> void RememberShader(T*, const void*, SIZE_T) {}
namespace fullscreen { void Remember(ID3D11InputLayout*, const D3D11_INPUT_ELEMENT_DESC*, UINT) { ++layoutRecords; } }
}
struct Device {
    PVOID* table;
    int kind;
    Device* next;
    ID3D11Device* backend;
    std::array<unsigned, 19> calls{};
    ID3D11Device* Api() { return reinterpret_cast<ID3D11Device*>(this); }
};
namespace gimi {
struct BufferCreationEdit {
    D3D11_BUFFER_DESC effective{};
    D3D11_SUBRESOURCE_DATA initial{};
    std::vector<unsigned char> padded;
    bool changed = false, qualified = false;
};
namespace runtime {
bool Enabled() { return enabled; }
bool CaptureEnabled() { return Enabled(); }
void StopAccepting() {}
void CreationCoverage(ID3D11Device*, bool complete) { complete ? ++coverageTrue : ++coverageFalse; }
void PrepareBufferCreation(ID3D11Device* device, const D3D11_BUFFER_DESC* desc,
                           const D3D11_SUBRESOURCE_DATA* data, BufferCreationEdit& edit) {
    if (reinterpret_cast<Device*>(device)->kind != mutationKind || !desc || !data || !data->pSysMem) return;
    edit.effective = *desc; edit.effective.ByteWidth *= 2;
    edit.padded.assign(edit.effective.ByteWidth, 0xa5);
    std::memcpy(edit.padded.data(), data->pSysMem, desc->ByteWidth);
    edit.initial = *data; edit.initial.pSysMem = edit.padded.data();
    edit.changed = edit.qualified = true;
}
template<class... A> void BufferCreated(A&&...) { ++miRecords; }
template<class... A> void TextureCreated(A&&...) { ++miRecords; }
template<class... A> void ViewCreated(A&&...) { ++miRecords; }
template<class... A> void LayoutCreated(A&&...) { ++miRecords; }
template<class... A> void PrepareUnorderedView(A&&...) {}
template<class... A> void GeometryShaderCreated(A&&...) { ++miRecords; }
template<class... A> void ShaderCreated(A&&...) { ++miRecords; }
}
}
#include "production.inc"

template<int Kind> struct Methods {
    static Device& Get(ID3D11Device* api, unsigned slot) {
        auto& d = *reinterpret_cast<Device*>(api); assert(d.kind == Kind); ++d.calls[slot]; return d;
    }
    template<class Fn, class... A> static HRESULT Forward(Device& d, unsigned slot, A... args) {
        assert(d.next); return reinterpret_cast<Fn>(d.next->table[slot])(d.next->Api(), args...);
    }
    static HRESULT Buffer(ID3D11Device* p, const D3D11_BUFFER_DESC* a, const D3D11_SUBRESOURCE_DATA* b, ID3D11Buffer** c) {
        auto& d = Get(p,3); return d.next ? Forward<PFN_ModCreateBuffer>(d,3,a,dropForwardedInitial ? nullptr : b,c) : d.backend->CreateBuffer(a,b,c);
    }
    static HRESULT Texture(ID3D11Device* p, const D3D11_TEXTURE2D_DESC* a, const D3D11_SUBRESOURCE_DATA* b, ID3D11Texture2D** c) {
        auto& d = Get(p,5); return d.next ? Forward<PFN_ModCreateTexture>(d,5,a,b,c) : d.backend->CreateTexture2D(a,b,c);
    }
    static HRESULT View(ID3D11Device* p, ID3D11Resource* a, const D3D11_SHADER_RESOURCE_VIEW_DESC* b, ID3D11ShaderResourceView** c) {
        auto& d = Get(p,7); return d.next ? Forward<PFN_ModCreateView>(d,7,a,b,c) : d.backend->CreateShaderResourceView(a,b,c);
    }
    static HRESULT Unordered(ID3D11Device* p, ID3D11Resource* a, const D3D11_UNORDERED_ACCESS_VIEW_DESC* b, ID3D11UnorderedAccessView** c) {
        auto& d = Get(p,8); return d.next ? Forward<PFN_ModCreateUnordered>(d,8,a,b,c) : d.backend->CreateUnorderedAccessView(a,b,c);
    }
    static HRESULT Layout(ID3D11Device* p, const D3D11_INPUT_ELEMENT_DESC* a, UINT b, const void* c, SIZE_T e, ID3D11InputLayout** f) {
        auto& d = Get(p,11); return d.next ? Forward<PFN_ModCreateLayout>(d,11,a,b,c,e,f) : d.backend->CreateInputLayout(a,b,c,e,f);
    }
    static HRESULT Vertex(ID3D11Device* p, const void* a, SIZE_T b, ID3D11ClassLinkage* c, ID3D11VertexShader** e) {
        auto& d = Get(p,12); return d.next ? Forward<PFN_CreateVertexShader>(d,12,a,b,c,e) : d.backend->CreateVertexShader(a,b,c,e);
    }
    static HRESULT Geometry(ID3D11Device* p, const void* a, SIZE_T b, ID3D11ClassLinkage* c, ID3D11GeometryShader** e) {
        auto& d = Get(p,13); return d.next ? Forward<PFN_ModCreateGeometry>(d,13,a,b,c,e) : d.backend->CreateGeometryShader(a,b,c,e);
    }
    static HRESULT GeometrySo(ID3D11Device* p, const void* a, SIZE_T b, const D3D11_SO_DECLARATION_ENTRY* c, UINT e,
                              const UINT* f, UINT g, UINT h, ID3D11ClassLinkage* i, ID3D11GeometryShader** j) {
        auto& d = Get(p,14); return d.next ? Forward<PFN_ModCreateGeometrySO>(d,14,a,b,c,e,f,g,h,i,j) :
            d.backend->CreateGeometryShaderWithStreamOutput(a,b,c,e,f,g,h,i,j);
    }
    static HRESULT Pixel(ID3D11Device* p, const void* a, SIZE_T b, ID3D11ClassLinkage* c, ID3D11PixelShader** e) {
        auto& d = Get(p,15); return d.next ? Forward<PFN_CreatePixelShader>(d,15,a,b,c,e) : d.backend->CreatePixelShader(a,b,c,e);
    }
    static HRESULT Compute(ID3D11Device* p, const void* a, SIZE_T b, ID3D11ClassLinkage* c, ID3D11ComputeShader** e) {
        auto& d = Get(p,18); return d.next ? Forward<PFN_CreateComputeShader>(d,18,a,b,c,e) : d.backend->CreateComputeShader(a,b,c,e);
    }
    static auto Table() {
        std::array<PVOID,43> t{};
        t[3]=(PVOID)&Buffer;t[5]=(PVOID)&Texture;t[7]=(PVOID)&View;t[8]=(PVOID)&Unordered;t[11]=(PVOID)&Layout;
        t[12]=(PVOID)&Vertex;t[13]=(PVOID)&Geometry;t[14]=(PVOID)&GeometrySo;t[15]=(PVOID)&Pixel;t[18]=(PVOID)&Compute;
        return t;
    }
};
static ComPtr<ID3DBlob> Compile(const char* text, const char* target) {
    ComPtr<ID3DBlob> code, error;
    const auto hr = D3DCompile(text,std::strlen(text),nullptr,nullptr,nullptr,"main",target,0,0,&code,&error);
    if (FAILED(hr) && error) std::fputs((const char*)error->GetBufferPointer(),stderr);
    assert(SUCCEEDED(hr));return code;
}
static HRESULT STDMETHODCALLTYPE ReboundGeometry(ID3D11Device* device, const void* bytes, SIZE_T size,
    ID3D11ClassLinkage* linkage, ID3D11GeometryShader** shader) {
    auto& fixture = Methods<0>::Get(device,13);
    return fixture.backend->CreateGeometryShader(bytes,size,linkage,shader);
}
struct Shaders { ComPtr<ID3DBlob> vs,ps,cs,gs; };
static void Exercise(Device& d, const Shaders& s) {
    auto* p=d.Api();
    const std::array<float,4> input{1,2,3,4}; D3D11_SUBRESOURCE_DATA initial{input.data(),0,0};
    D3D11_BUFFER_DESC desc{sizeof(input),D3D11_USAGE_IMMUTABLE,D3D11_BIND_VERTEX_BUFFER,0,0,0};
    ComPtr<ID3D11Buffer> buffer;
    assert(SUCCEEDED(reinterpret_cast<PFN_ModCreateBuffer>(d.table[3])(p,&desc,&initial,&buffer)));
    auto shadow=taa::constants::Find(buffer.Get());assert(shadow&&shadow->initialContentsObserved);
    const auto bytes=mutationKind>=0?sizeof(input)*2:sizeof(input);
    assert(shadow->bytes.size()==bytes&&std::memcmp(shadow->bytes.data(),input.data(),sizeof(input))==0);
    if(mutationKind>=0)for(size_t i=sizeof(input);i<bytes;++i)assert(shadow->bytes[i]==0xa5);
    D3D11_TEXTURE2D_DESC td{4,4,1,1,DXGI_FORMAT_R8G8B8A8_UNORM,{1,0},D3D11_USAGE_DEFAULT,D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS,0,0};
    ComPtr<ID3D11Texture2D> texture;ComPtr<ID3D11ShaderResourceView> view;ComPtr<ID3D11UnorderedAccessView> uav;
    assert(SUCCEEDED(reinterpret_cast<PFN_ModCreateTexture>(d.table[5])(p,&td,nullptr,&texture)));
    assert(SUCCEEDED(reinterpret_cast<PFN_ModCreateView>(d.table[7])(p,texture.Get(),nullptr,&view)));
    assert(SUCCEEDED(reinterpret_cast<PFN_ModCreateUnordered>(d.table[8])(p,texture.Get(),nullptr,&uav)));
    D3D11_INPUT_ELEMENT_DESC element{"POSITION",0,DXGI_FORMAT_R32G32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0};
    ComPtr<ID3D11InputLayout> layout;ComPtr<ID3D11VertexShader> vs;ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11ComputeShader> cs;ComPtr<ID3D11GeometryShader> gs,so;
    assert(SUCCEEDED(reinterpret_cast<PFN_ModCreateLayout>(d.table[11])(p,&element,1,s.vs->GetBufferPointer(),s.vs->GetBufferSize(),&layout)));
    assert(SUCCEEDED(reinterpret_cast<PFN_CreateVertexShader>(d.table[12])(p,s.vs->GetBufferPointer(),s.vs->GetBufferSize(),nullptr,&vs)));
    assert(SUCCEEDED(reinterpret_cast<PFN_CreatePixelShader>(d.table[15])(p,s.ps->GetBufferPointer(),s.ps->GetBufferSize(),nullptr,&ps)));
    assert(SUCCEEDED(reinterpret_cast<PFN_CreateComputeShader>(d.table[18])(p,s.cs->GetBufferPointer(),s.cs->GetBufferSize(),nullptr,&cs)));
    assert(SUCCEEDED(reinterpret_cast<PFN_ModCreateGeometry>(d.table[13])(p,s.gs->GetBufferPointer(),s.gs->GetBufferSize(),nullptr,&gs)));
    D3D11_SO_DECLARATION_ENTRY entry{0,"SV_POSITION",0,0,4,0};UINT stride=16;
    assert(SUCCEEDED(reinterpret_cast<PFN_ModCreateGeometrySO>(d.table[14])(p,s.gs->GetBufferPointer(),s.gs->GetBufferSize(),&entry,1,&stride,1,D3D11_SO_NO_RASTERIZED_STREAM,nullptr,&so)));
}
int main() {
    ComPtr<ID3D11Device> backend;ComPtr<ID3D11DeviceContext> context;
    assert(SUCCEEDED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&backend,nullptr,&context)));
    auto a=Methods<0>::Table(),b=Methods<1>::Table(),c=Methods<2>::Table();
    Device native{a.data(),0,nullptr,backend.Get()},proxy{b.data(),1,&native,backend.Get()},other{c.data(),2,nullptr,backend.Get()};
    Shaders shaders{Compile("float4 main(float2 p:POSITION):SV_POSITION{return float4(p,0,1);}","vs_5_0"),
        Compile("float4 main():SV_TARGET{return 1;}","ps_5_0"),Compile("[numthreads(1,1,1)]void main(){}","cs_5_0"),
        Compile("struct V{float4 p:SV_POSITION;};[maxvertexcount(1)]void main(point V p[1],inout PointStream<V> s){s.Append(p[0]);}","gs_5_0")};
    assert(EnsureShaderHooks(native.Api())==NO_ERROR);
    assert(D3D11Hooks::InstallGimiCreationHooks(native.Api())==NO_ERROR);
#ifdef LEGACY_CREATION
    assert(EnsureShaderHooks(proxy.Api())==ERROR_INVALID_OPERATION);
    assert(warnings==1&&ModCreationEnabled(native.Api()));
    assert(!pixelHooks.Covers(b[15])&&!vertexHooks.Covers(b[12])&&!computeHooks.Covers(b[18]));
    Exercise(native,shaders);D3D11Hooks::Unhook();
    std::puts("PASS baseline reproduced win32=0x10DD at second implementation; first route intact, staged shaders rolled back");
#else
    for(auto* d:{&proxy,&other})assert(D3D11Hooks::InstallGimiCreationHooks(d->Api())==NO_ERROR);
    for(unsigned cycle=0;cycle<2;++cycle) {
        for(auto* d:{&native,&proxy,&other}) {
            assert(D3D11Hooks::InstallGimiCreationHooks(d->Api())==NO_ERROR&&ModCreationEnabled(d->Api()));
            Exercise(*d,shaders);
        }
        assert(layoutRecords==(cycle+1)*3&&shaderRecords==(cycle+1)*9);
        D3D11Hooks::Unhook();
        for(auto* d:{&native,&proxy,&other})assert(!ModCreationEnabled(d->Api()));
        if(!cycle)for(auto* d:{&native,&proxy,&other})assert(D3D11Hooks::InstallGimiCreationHooks(d->Api())==NO_ERROR);
    }
    for(auto* d:{&native,&proxy,&other}) {
        const auto expected=d==&native?4u:2u;
        for(auto index:{3,5,7,8,11,12,13,14,15,18})assert(d->calls[index]==expected);
        assert(D3D11Hooks::InstallGimiCreationHooks(d->Api())==NO_ERROR);
    }
    // A native policy may grow and replace input after a proxy forwarded its
    // original bytes. The outer callback must preserve the inner observation.
    mutationKind=0;Exercise(proxy,shaders);mutationKind=-1;
    // Unknown initialization at the covered inner API remains unknown, even
    // when a wrapper's caller supplied bytes of the same size.
    dropForwardedInitial=true;
    D3D11_BUFFER_DESC unknownDesc{16,D3D11_USAGE_DEFAULT,D3D11_BIND_VERTEX_BUFFER,0,0,0};
    std::array<unsigned char,16> callerBytes{};D3D11_SUBRESOURCE_DATA callerData{callerBytes.data(),0,0};
    ComPtr<ID3D11Buffer> unknownBuffer;
    assert(SUCCEEDED(reinterpret_cast<PFN_ModCreateBuffer>(proxy.table[3])(proxy.Api(),&unknownDesc,&callerData,&unknownBuffer)));
    auto unknownShadow=taa::constants::Find(unknownBuffer.Get());
    assert(unknownShadow&&!unknownShadow->initialContentsObserved);
    assert(std::all_of(unknownShadow->known.begin(),unknownShadow->known.end(),[](auto v){return v==0;}));
    dropForwardedInitial=false;
    // Wrapper-only coverage with an uncovered inner implementation still
    // observes the valid returned geometry once, without depending on recursion.
    D3D11Hooks::Unhook();assert(D3D11Hooks::InstallGimiCreationHooks(proxy.Api())==NO_ERROR);
    Exercise(proxy,shaders);
    assert(D3D11Hooks::InstallGimiCreationHooks(native.Api())==NO_ERROR);
    a[13]=reinterpret_cast<PVOID>(&ReboundGeometry);
    assert(!ModCreationEnabled(native.Api()));
    assert(D3D11Hooks::InstallGimiCreationHooks(native.Api())==NO_ERROR&&ModCreationEnabled(native.Api()));
    ComPtr<ID3D11GeometryShader> rebound;
    const auto beforeRebound=miRecords;
    assert(SUCCEEDED(reinterpret_cast<PFN_ModCreateGeometry>(a[13])(native.Api(),shaders.gs->GetBufferPointer(),
        shaders.gs->GetBufferSize(),nullptr,&rebound))&&miRecords==beforeRebound+1);
    assert(coverageTrue&&coverageFalse&&miRecords&&warnings==0);
    D3D11Hooks::Unhook();
    std::puts("PASS production 10 creation routes x 3 implementations, exact originals, forwarding, coverage, detach/reinstall and resized initial-byte provenance");
#endif
}
