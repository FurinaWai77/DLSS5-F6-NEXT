// SPDX-License-Identifier: GPL-3.0-or-later
// Own offscreen HWND/device and generated assets; never attaches to a game.
#define NOMINMAX
#include <Windows.h>
#include <ShlObj.h>
#include <d3d11.h>
#include <d3d11_1.h>
#include <d3d11_4.h>
#include <d3d12.h>
#include <dxgi1_2.h>
#include <d3dcompiler.h>
#include <intrin.h>
#include <wrl/client.h>
#include <mods/gimi/GimiCaptureDiagnostics.h>
#include <mods/gimi/GimiCommands.h>
#include <mods/MiCrc32c.h>
#include <mods/textures/MiTextureStream.h>
#include <mods/gimi/third_party/texfx-overlay/DebugShaderOutputSource.h>
#include <detours/detours.h>
#include <array>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <semaphore>
#include <source_location>
#include <span>
#include <stdexcept>
#include <string>
#include <tuple>
#include <thread>
#include <unordered_set>
#include <utility>
#include <vector>

#pragma comment(lib,"d3d12.lib")

using Microsoft::WRL::ComPtr;
namespace {
void Check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
void Hr(HRESULT hr,std::source_location origin=std::source_location::current()){
    if(FAILED(hr)){std::fprintf(stderr,"HRESULT=%08lX at %s:%u\n",static_cast<unsigned long>(hr),origin.file_name(),origin.line());
        throw std::runtime_error("fixture API");}}
ComPtr<ID3DBlob> Compile(const char* source,const char* target) {
    ComPtr<ID3DBlob> code,error;Hr(D3DCompile(source,std::strlen(source),nullptr,nullptr,nullptr,"main",target,D3DCOMPILE_ENABLE_STRICTNESS,0,&code,&error));return code;
}
std::array<unsigned char,16> Entry(FARPROC address){std::array<unsigned char,16> bytes{};SIZE_T count=0;
    Check(ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(address),bytes.data(),bytes.size(),&count)&&count==bytes.size(),"read factory entry");return bytes;}
std::uint64_t ShaderHash(ID3DBlob* code){std::uint64_t hash=0;const auto* bytes=static_cast<const unsigned char*>(code->GetBufferPointer());
    for(SIZE_T i=0;i<code->GetBufferSize();++i)hash=hash*1099511628211ull^bytes[i];return hash;}
void File(const char* path,const void* bytes,size_t count){std::ofstream out(path,std::ios::binary);out.write(static_cast<const char*>(bytes),count);Check(bool(out),"write generated asset");}
void Dds(const char* name,std::uint32_t rgba) {
    const std::array<std::uint32_t,33> dds{0x20534444,124,0x100f,1,1,4,0,1,
        0,0,0,0,0,0,0,0,0,0,0,32,0x41,0,32,0xff,0xff00,0xff0000,0xff000000,0x1000,0,0,0,0,rgba};
    File(name,dds.data(),sizeof(dds));
}
void Bc3MipDds(const char* name) {
    const std::array<std::uint32_t,37> header{0x20534444,124,0x000a1007,8,8,64,0,4,
        0,0,0,0,0,0,0,0,0,0,0,32,4,0x30315844,0,0,0,0,0,0x401008,0,0,0,0,
        DXGI_FORMAT_BC3_UNORM_SRGB,D3D11_RESOURCE_DIMENSION_TEXTURE2D,0,1,0};
    constexpr std::array<std::uint16_t,4> colors{0x8000,0x0400,0x0010,0xffe0};
    std::ofstream out(name,std::ios::binary);
    out.write(reinterpret_cast<const char*>(header.data()),sizeof(header));
    for(unsigned level=0;level<colors.size();++level){
        std::array<std::uint8_t,16> block{255};
        block[8]=static_cast<std::uint8_t>(colors[level]);
        block[9]=static_cast<std::uint8_t>(colors[level]>>8);
        for(unsigned index=0;index<(level?1u:4u);++index)
            out.write(reinterpret_cast<const char*>(block.data()),sizeof(block));
    }
    Check(bool(out),"write a four-mip BC3 sRGB texture");
}
#include "VodyanitsaFixture.h"
decltype(&SHGetKnownFolderPath) originalKnownFolder=SHGetKnownFolderPath;
std::wstring fixtureLocalData;
std::atomic<unsigned> localDataRedirects=0;
HRESULT WINAPI FixtureKnownFolder(REFKNOWNFOLDERID id, DWORD flags, HANDLE token, PWSTR* path)
{
    if (id!=FOLDERID_LocalAppData) return originalKnownFolder(id,flags,token,path);
    if (!path) return E_POINTER;
    *path=static_cast<PWSTR>(CoTaskMemAlloc((fixtureLocalData.size()+1)*sizeof(wchar_t)));
    if (!*path) return E_OUTOFMEMORY;
    std::memcpy(*path,fixtureLocalData.c_str(),(fixtureLocalData.size()+1)*sizeof(wchar_t));
    ++localDataRedirects;
    return S_OK;
}
void IsolateLocalData()
{
    fixtureLocalData=std::filesystem::absolute(L"fixture-local-data").native();
    Check(DetourTransactionBegin()==NO_ERROR&&DetourUpdateThread(GetCurrentThread())==NO_ERROR&&
        DetourAttach(reinterpret_cast<PVOID*>(&originalKnownFolder),reinterpret_cast<PVOID>(&FixtureKnownFolder))==NO_ERROR&&
        DetourTransactionCommit()==NO_ERROR,"isolate fixture LocalAppData before loading F6");
    PWSTR resolved=nullptr;
    Hr(SHGetKnownFolderPath(FOLDERID_LocalAppData,KF_FLAG_DEFAULT,nullptr,&resolved));
    const bool redirected=resolved&&fixtureLocalData==resolved;
    CoTaskMemFree(resolved);
    Check(redirected&&localDataRedirects.exchange(0)==1,"F6 process must not use the user's LocalAppData");
}
struct Vertex {float x,y;};
constexpr std::array<Vertex,6> Full{{{-1,1},{1,1},{-1,-1},{-1,-1},{1,1},{1,-1}}};
constexpr std::array<Vertex,12> Halves{{{-1,1},{0,1},{-1,-1},{-1,-1},{0,1},{0,-1},
    {0,1},{1,1},{0,-1},{0,-1},{1,1},{1,-1}}};
using GetPixelShaderFunction = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*,ID3D11PixelShader**,ID3D11ClassInstance**,UINT*);
GetPixelShaderFunction originalGetPixel=nullptr;
gimi::runtime::ReadRasterAtQuiescentPointV1 inspectRaster=nullptr;
ID3D11DeviceContext* opaqueContext=nullptr;
ID3D11CommandList* opaqueList=nullptr;
bool failArmed=false,failFired=false;
using CreateGeometryShaderFunction=HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*,const void*,SIZE_T,
    ID3D11ClassLinkage*,ID3D11GeometryShader**);
CreateGeometryShaderFunction originalCreateGeometry=nullptr;
__declspec(noinline) HRESULT STDMETHODCALLTYPE ReboundCreateGeometry(ID3D11Device* device,const void* bytes,SIZE_T size,
    ID3D11ClassLinkage* linkage,ID3D11GeometryShader** shader) {
    return originalCreateGeometry(device,bytes,size,linkage,shader);
}
struct CreationTableOverride {
    std::array<void*,69> entries{};
    void*** deviceTable=nullptr;
    void** original=nullptr;
    void Install(ID3D11Device* device) {
        ComPtr<ID3D11Device5> fullDevice;
        Hr(device->QueryInterface(IID_PPV_ARGS(&fullDevice)));
        Check(static_cast<ID3D11Device*>(fullDevice.Get())==device,"fixture verifies the Device5 table ABI");
        deviceTable=reinterpret_cast<void***>(device);
        original=*deviceTable;
        std::copy_n(original,entries.size(),entries.begin());
        originalCreateGeometry=reinterpret_cast<CreateGeometryShaderFunction>(entries[13]);
        entries[13]=reinterpret_cast<void*>(&ReboundCreateGeometry);
        *deviceTable=entries.data();
    }
    void Restore() noexcept {
        if(deviceTable)*deviceTable=original;
        deviceTable=nullptr;
    }
    ~CreationTableOverride() { Restore(); }
};
std::uint64_t failBaseline=0;
std::array<ComPtr<ID3D11ShaderResourceView>,8> parameterReaders;
unsigned parameterReaderCount=0;
using GetPixelConstantsFunction=void(STDMETHODCALLTYPE*)(ID3D11DeviceContext1*,UINT,UINT,ID3D11Buffer**,UINT*,UINT*);
GetPixelConstantsFunction originalGetPixelConstants=nullptr;
bool observeOrderedQuery=false,orderedQueryTooEarly=false;
unsigned orderedQueries=0;
std::uint64_t orderedQueryBaseline=0;
void STDMETHODCALLTYPE ObserveOrderedQuery(ID3D11DeviceContext1* context,UINT first,UINT count,
    ID3D11Buffer** buffers,UINT* offsets,UINT* sizes) {
    originalGetPixelConstants(context,first,count,buffers,offsets,sizes);
    if(observeOrderedQuery&&first==2&&count==1) {
        ++orderedQueries;
        gimi::runtime::RasterDiagnostics state;
        if(!inspectRaster||!inspectRaster(&state)||state.miScene<=orderedQueryBaseline)
            orderedQueryTooEarly=true;
    }
}
using SetPixelViewsFunction=void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*,UINT,UINT,ID3D11ShaderResourceView* const*);
SetPixelViewsFunction originalSetPixelViews=nullptr;
void STDMETHODCALLTYPE CaptureParameterBinding(ID3D11DeviceContext* context,UINT first,UINT count,ID3D11ShaderResourceView* const* views) {
    originalSetPixelViews(context,first,count,views);
    if(first<=120&&120-first<count&&views&&views[120-first]&&parameterReaderCount<parameterReaders.size())
        parameterReaders[parameterReaderCount++]=views[120-first];
}
std::array<float,4> ReadParameters(ID3D11Device* device,ID3D11DeviceContext* context,ID3D11ShaderResourceView* view) {
    Check(view!=nullptr,"actual DLL reader bound t120");ComPtr<ID3D11Resource> resource;view->GetResource(&resource);
    ComPtr<ID3D11Texture1D> texture;Hr(resource.As(&texture));D3D11_TEXTURE1D_DESC desc{};texture->GetDesc(&desc);
    Check(desc.Width==4096&&desc.Format==DXGI_FORMAT_R32G32B32A32_FLOAT,"actual DLL complete parameter ABI");
    desc.Usage=D3D11_USAGE_STAGING;desc.BindFlags=0;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture1D> staging;Hr(device->CreateTexture1D(&desc,nullptr,&staging));context->CopyResource(staging.Get(),texture.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};Hr(context->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped));
    std::array<float,4> values{};std::memcpy(values.data(),mapped.pData,sizeof(values));context->Unmap(staging.Get(),0);return values;
}
void STDMETHODCALLTYPE FailAfterPhysicalRaster(ID3D11DeviceContext* context,ID3D11PixelShader** shader,ID3D11ClassInstance** classes,UINT* count) {
    originalGetPixel(context,shader,classes,count);
    gimi::runtime::RasterDiagnostics state;
    if(failArmed&&!failFired&&inspectRaster&&inspectRaster(&state)&&state.miScene>failBaseline) {
        failFired=true;
        // Main is paused outside the real getter. A serialized foreign-thread
        // command list revokes capture mid-packet through the real public hooks.
        // There are no simultaneous immediate-context API calls.
        std::thread([]{opaqueContext->ExecuteCommandList(opaqueList,TRUE);}).join();
    }
}
}
#include "HealthbarFixture.h"
#include "BackbufferFixture.h"
#include "DispatchFixture.h"
#include "CoverageFixture.h"
#include "ColdIndexWindowFixture.h"

int wmain(int argc,wchar_t** argv) {
    try {
        std::setvbuf(stdout,nullptr,_IONBF,0);
        Check(argc>=3 && argc<=5,"expected case and factory route");
        const std::wstring mode=argv[1],route=argv[2];
        bool capturedDispatch=false;
        bool admissionTiming=false;
        bool beforeCapture=false, afterCapture=false;
        bool bundledMi=false;
        DispatchProbe dispatchProbe=DispatchProbe::None;
        bool miniPackage=false;
        for (int argument=3; argument<argc; ++argument) {
            const std::wstring_view option=argv[argument];
            if (option==L"captured" && !capturedDispatch) capturedDispatch=true;
            else if (option==L"creation-overlap" && dispatchProbe==DispatchProbe::None) dispatchProbe=DispatchProbe::CreationOverlap;
            else if (option==L"dispatch-preflight" && dispatchProbe==DispatchProbe::None) dispatchProbe=DispatchProbe::Preflight;
            else if (option==L"dispatch-motion" && dispatchProbe==DispatchProbe::None) dispatchProbe=DispatchProbe::Motion;
            else if (option==L"dispatch-pressure" && dispatchProbe==DispatchProbe::None) dispatchProbe=DispatchProbe::Pressure;
            else if (option==L"dispatch-material-fallback" && dispatchProbe==DispatchProbe::None) dispatchProbe=DispatchProbe::MaterialFallback;
            else if (option==L"dispatch-material-tracking" && dispatchProbe==DispatchProbe::None) dispatchProbe=DispatchProbe::MaterialTracking;
            else if (option==L"admission-timing" && mode==L"package-unrelated-draw") admissionTiming=true;
            else if (option==L"create-before-capture" && mode==L"package-unrelated-draw" && !afterCapture) beforeCapture=true;
            else if (option==L"create-after-capture" && mode==L"package-unrelated-draw" && !beforeCapture) afterCapture=true;
            else if (option==L"bundled-mi" && mode==L"package-unrelated-draw") bundledMi=true;
            else if (option==L"mini-package" && mode==L"texture-stream-mi") miniPackage=true;
            else Check(false,"unexpected fixture option");
        }
        const bool indexed=mode!=L"draw",instanced=mode==L"instanced",original=mode==L"original";
        const bool realTexture=mode==L"texture-stream-real", textureOrder=mode==L"texture-stream-order"||mode==L"texture-stream-reverse";
        const bool streamMips=mode==L"texture-stream-mips", streamOff=mode==L"texture-stream-off";
        const bool textureStream=mode==L"texture-stream"||realTexture||textureOrder||streamMips||streamOff;
        const bool texturePriority=mode==L"texture-stream-mi";
        const bool skipOnly=mode==L"skip-only",reject=mode==L"reject",miss=mode==L"hash-miss",disabled=mode==L"disabled";
        const bool packageVisibility=mode==L"package-unrelated-draw";
        const bool coldIndexWindow=mode==L"cold-index-window";
        const bool depthRecopy=mode==L"private-depth-recopy";
        const bool srmiBackbuffer=mode==L"srmi-backbuffer";
        const bool srmiMesh=mode==L"srmi-mesh";
        const bool srmiDispatchResize=mode==L"srmi-dispatch-resize";
        const bool srmiDispatch=mode==L"srmi-dispatch"||srmiDispatchResize;
        const bool materialFallback=IsDispatchMaterialProbe(dispatchProbe);
        Check(!materialFallback||(srmiDispatchResize&&capturedDispatch&&route==L"native"),"material fallback requires the captured WARP native DX11 pose fixture");
        const bool srmiCoverage=mode==L"srmi-coverage";
        const bool privateTargets=mode==L"private-targets-present"||depthRecopy;
        const bool bindingRefusal=mode==L"binding-refusal";
        const bool bindingRestore=mode==L"binding-restore", bindingForeign=mode==L"binding-foreign";
        const bool checkUnregistered=mode==L"check-unregistered";
        const bool checkViewAlias=mode==L"check-view-alias";
        const bool checkVertex=mode==L"check-vertex", checkRestored=mode==L"check-restored";
        const bool filterRestore=mode==L"filter-restore";
        const bool partial=mode==L"partial"||mode==L"parameters-partial";
        const bool exact=mode==L"exact"||mode==L"exact-present";
        const bool orderedMap=mode==L"ordered-map",ordered=mode==L"ordered"||orderedMap,orderedFailure=mode==L"ordered-failure";
        const bool nativeParameters=mode==L"parameters-present"||mode==L"exact-present";
        const bool drawTime=mode==L"draw-time";
        const bool parameters=mode==L"parameters"||mode==L"parameters-partial"||nativeParameters||exact||ordered||drawTime;
        const bool temporal=mode==L"taa";
        const bool creationRebind=mode==L"vodyanitsa-creation-rebind";
        const bool textureBudget=mode==L"vodyanitsa-texture-budget";
        const bool textureChurn=mode==L"vodyanitsa-texture-churn";
        const bool defaultBc7=mode==L"vodyanitsa-default-bc7";
        const bool mipChain=mode==L"vodyanitsa-texture-mips";
        const bool textureLive=mode==L"vodyanitsa-texture-live";
        const bool layoutLive=mode==L"vodyanitsa-layout-live";
        const bool shaderLive=mode==L"vodyanitsa-shader-live";
        const bool pipelineRecovery=mode==L"vodyanitsa-pipeline-recovery";
        const bool defaultTexture=mode==L"vodyanitsa-default"||defaultBc7||mipChain||textureBudget||textureChurn||textureLive||layoutLive||shaderLive||pipelineRecovery;
        const bool clearState=mode==L"vodyanitsa-clear-state"||creationRebind;
        const bool interop=route==L"interop"||route==L"interop-wrapped", startupCommandList=mode==L"startup-command-list";
        const bool runtimeCommandList=mode==L"vodyanitsa-runtime-command-list";
        const bool wrapped=route==L"wrapped"||route==L"interop-wrapped";
        const bool outfitChurn=mode==L"vodyanitsa-package-outfit-churn";
        const bool outfitRefusal=mode==L"vodyanitsa-package-outfit-refusal";
        const bool packagePair=mode==L"vodyanitsa-package-pair";
        const bool fullModel=mode==L"vodyanitsa-package-outfit-model";
        const bool streamPressure=mode==L"vodyanitsa-package-outfit-so-pressure";
        const bool streamRange=mode==L"vodyanitsa-package-outfit-so-range"||streamPressure;
        const bool gsMarker=mode==L"vodyanitsa-package-skinning-gs-marker";
        const bool skinningMotion=mode==L"vodyanitsa-package-skinning-motion";
        const bool singleInstanceWriter=mode==L"vodyanitsa-package-writer-single-instance";
        const bool writerDomain=mode==L"vodyanitsa-package-writer-domain";
        const bool writerTransition=mode==L"vodyanitsa-package-writer-transition"||singleInstanceWriter||writerDomain;
        const bool tbufferSkinning=mode==L"vodyanitsa-package-skinning-tbuffer"||gsMarker||skinningMotion;
        const bool skinningExistingSo=mode==L"vodyanitsa-package-skinning-existing-so";
        const auto skinningDefaultWrite=mode==L"vodyanitsa-package-skinning-default-unwritten"?VodyanitsaDefaultWrite::Unwritten:
            mode==L"vodyanitsa-package-skinning-default-same"?VodyanitsaDefaultWrite::SameBytes:
            mode==L"vodyanitsa-package-skinning-default-changed"?VodyanitsaDefaultWrite::ChangedBytes:
            mode==L"vodyanitsa-package-skinning-default-partial"?VodyanitsaDefaultWrite::Partial:
            mode==L"vodyanitsa-package-skinning-default-no-initial"?VodyanitsaDefaultWrite::NoInitial:VodyanitsaDefaultWrite::None;
        const bool skinning=mode==L"vodyanitsa-package-skinning"||tbufferSkinning||skinningExistingSo||writerTransition||
            skinningDefaultWrite!=VodyanitsaDefaultWrite::None;
        const bool outfit=srmiMesh||mode==L"vodyanitsa-package-outfit"||outfitChurn||outfitRefusal||packagePair||fullModel||streamRange||skinning;
        const bool healthbar=mode==L"healthbar",vodyanitsa=mode==L"vodyanitsa"||mode==L"vodyanitsa-package"||outfit||clearState||runtimeCommandList||defaultTexture;
        const bool duplicateGroup=mode==L"duplicate-group";
        const bool replacing=!reject&&!miss&&!disabled&&!skipOnly;
        const auto vsCode=Compile(pipelineRecovery ?
            "float4 main(uint2 a:TAG8,uint b:TAG16,float2 p:POSITION,uint v:SV_VertexID,uint i:SV_InstanceID):SV_Position{"
            "return float4(a.x==7&&a.y==9&&b==300&&v<6&&i==0?p:float2(2,2),0,1);}" :
            skinning ? "float4 main(float2 p:POSITION,float2 aux:POSITION1):SV_Position{return float4((p+aux)*0.5,0,1);}" :
            "float4 main(float2 p:POSITION):SV_Position{return float4(p,0,1);}","vs_5_0");
        const auto psCode=Compile(privateTargets?
            "Texture2D<float4> image:register(t0);struct Output{float4 color:SV_Target0;float4 mask:SV_Target1;float depth:SV_Depth;};"
            "Output main(){Output value;value.color=image.Load(int3(0,0,0));value.mask=float4(0,0,0,0.5);value.depth=0.75;return value;}":
            temporal?"float4 main(float4 p:SV_Position):SV_Target{return float4(1,0,1,1);}":outfit?
            "Texture2D<float4> image:register(t1);float4 main(float4 p:SV_Position):SV_Target{uint w,h;image.GetDimensions(w,h);float3 c=image.Load(int3(int2(p.xy)*int2(w,h)/64,0)).rgb;return float4(c,1);}":vodyanitsa?
            "Texture2D<float4> image:register(t0);float4 main(float4 p:SV_Position):SV_Target{uint w,h;image.GetDimensions(w,h);return image.Load(int3(int2(p.xy)*int2(w,h)/64,0));}":
            filterRestore?"Texture2D<float4> image:register(t0);Texture2D<float4> aux:register(t4);"
            "float4 main():SV_Target{return float4(image.Load(int3(0,0,0)).rgb,1-aux.Load(int3(0,0,0)).r);}":
            streamMips?"Texture2D<float4> image:register(t0);float4 main(float4 p:SV_Position):SV_Target{return image.Load(int3(0,0,p.x<32?0:1));}":
            bindingRestore?"Texture2D<float4> image:register(t0);Texture2D<float4> aux:register(t1);"
            "float4 main():SV_Target{return float4(image.Load(int3(0,0,0)).rgb,1-aux.Load(int3(0,0,0)).r);}":
            "Texture2D<float4> image:register(t0);float4 main(float4 p:SV_Position):SV_Target{return image.Load(int3(0,0,0));}","ps_5_0");
        const auto actorCode=healthbar?Compile("float4 main():SV_Target{return float4(0,0,1,1);}","ps_5_0"):ComPtr<ID3DBlob>{};
        if (gsMarker) {
            const auto skin=CompileVodyanitsaSkinningShader(Compile,true);
            std::ofstream marker("../inputs/marker-host/skin-marker.ini");
            marker<<"[ShaderOverrideSkinMarker]\nhash="<<std::hex<<std::setw(16)<<std::setfill('0')
                <<ShaderHash(skin.Get())<<"\nfilter_index=12345564\n";
            Check(bool(marker),"write exact metadata-only skin marker");
        }
        const std::array<std::uint16_t,12> indices{0,1,2,3,4,5,6,7,8,9,10,11};
        constexpr std::array<std::uint16_t,12> visibilityIndices{0,1,2,3,4,5,6,7,8,10,11,9};
        if (srmiCoverage) {
            WriteCoverageFixture();
        } else if (srmiDispatch) {
            std::filesystem::create_directories("Mods/VisibilityFixture");
            WriteDispatchTriggers(srmiDispatchResize, capturedDispatch, materialFallback);
            WriteDispatchFixture(srmiDispatchResize, capturedDispatch);
        } else if (srmiBackbuffer) {
            std::ifstream sourceSections("source-sections.ini",std::ios::binary);
            std::ofstream ini("mi.ini",std::ios::binary);
            ini << "[Constants]\nglobal $probe=0\n[ShaderOverrideFixture]\nhash=" << std::hex << ShaderHash(psCode.Get())
                << "\n$probe=1\n[Present]\nif $probe >= 2\nx87=341/512\ny87=341/512\nz87=0\nw87=0\nps-t100=ResourceUIButtonSelect\nrun=CustomShaderElement\n"
                "z87=171/512\nw87=171/512\nps-t100=ResourceButtonPush\nrun=CustomShaderElement\nendif\npost $probe=$probe+1\n" << sourceSections.rdbuf();
            Check(bool(ini)&&bool(sourceSections),"construct offscreen driver from original backbuffer shader declarations");
        } else if (coldIndexWindow) {
            WriteColdIndexWindowFixture();
        } else if (packageVisibility) {
            std::filesystem::create_directories("Mods/VisibilityFixture");
            std::ofstream host("fixture-host.ini");
            host << "[Include]\ninclude_recursive=Mods\n"
                 << "[ShaderRegexVisibilityChecks]\nshader_model=vs_5_0\n"
                 << "checktextureoverride=vb2\nchecktextureoverride=ps-t2\n"
                 << "if draw_type == 2\nchecktextureoverride=ib\nendif\nchecktextureoverride=ps-t0\n"
                 << "checktextureoverride=ps-t1\nchecktextureoverride=ps-t3\nchecktextureoverride=ps-t4\nchecktextureoverride=ps-t5\n";
            Dds("Mods/VisibilityFixture/green.dds",0xff00ff00);
            if (bundledMi)
            {
                std::ofstream second("Mods/visibility-switch.ini");
                second << "namespace=fixturesecond\n[Constants]\nglobal $visible=1\n";
                Check(bool(second),"write second bundled Mod fixture");
            }
            std::ofstream ini("Mods/VisibilityFixture/mi.ini");
            ini << "[Constants]\nglobal $matched=0\n"
                << "[TextureOverrideAuxiliaryVB]\nhash=36b4a9ea\nhandling=skip\n"
                << "[TextureOverrideAuxiliaryPS]\nhash=bf35f380\nhandling=skip\n"
                << "[TextureOverrideMatchedMaterial]\nhash=ba8af3fa\n$matched=1\n"
                << "[TextureOverrideMesh]\nhash=0417bb0b\nhandling=skip\n"
                << "[TextureOverrideMeshVisible]\nhash=0417bb0b\nmatch_first_index=0\n"
                << (bundledMi ? "if $\\fixturesecond\\visible == 1\n" : "")
                << "ps-t0=ResourceGreen\ndrawindexed=6,0,0\n"
                << (bundledMi ? "endif\n" : "")
                << "[ResourceGreen]\nfilename=green.dds\n";
            Check(bool(host)&&bool(ini),"write package visibility fixture");
        } else if (privateTargets) {
            Dds("green.dds",0xff00ff00);
            File("halves.buf",Halves.data(),sizeof(Halves));
            File("indices.ib",indices.data(),sizeof(indices));
            const auto shader=gimi::detail::FixedDebugShaderOutput;
            File("DebugShaderOutput.hlsl",shader.data(),shader.size());
            std::ofstream ini("mi.ini");
            ini << "[Constants]\nglobal $ready=0\n"
                << (depthRecopy ? "global $resize=0\n" : "")
                << "[ShaderOverrideFixture]\nhash=" << std::hex << ShaderHash(psCode.Get()) << std::dec
                << "\nhandling=skip\n"
                << (depthRecopy ?
                    "if $ready || $resize\nResourceSceneDepth=copy oD\nendif\n"
                    "ResourceColor=copy_desc o0\nResourceMask=copy_desc o0\nResourceDepth=copy_desc oD\n"
                    "if !$ready && !$resize\nResourceSceneDepth=copy oD\nendif\n$resize=0\n" :
                    "ResourceColor=copy_desc o0\nResourceMask=copy_desc o0\nResourceDepth=copy_desc oD\n"
                    "if !$ready\nResourceSceneDepth=copy oD\nendif\n")
                << "o0=ref ResourceColor\no1=ref ResourceMask\noD=ref ResourceDepth\n"
                << "vb0=ResourceMesh\nib=ResourceIndices\nps-t0=ResourceGreen\n"
                << "if $ready\ndrawindexed=6,6,0\nelse\ndrawindexed=6,0,0\nendif\n$ready=1\n"
                << "[Present]\nif $ready\nrun=BuiltInCommandListUnbindAllRenderTargets\no0=set_viewport bb\n"
                << "z0=0\nw0=1\nx70=2\nps-t20=ResourceColor\nps-t21=ResourceMask\nps-t22=ResourceSceneDepth\nps-t23=ResourceDepth\n"
                << "run=CustomShaderShowShaderOutput\npost clear=ResourceColor\npost clear=ResourceMask\npost clear=ResourceDepth\npost $ready=0\n"
                << (depthRecopy ? "post $resize=1\n" : "")
                << "endif\n"
                << "[ResourceColor]\n[ResourceMask]\n[ResourceDepth]\n[ResourceSceneDepth]\n"
                << "[ResourceGreen]\nfilename=green.dds\n[ResourceMesh]\nfilename=halves.buf\nstride=8\n"
                << "[ResourceIndices]\nfilename=indices.ib\nformat=R16_UINT\n"
                << "[CustomShaderShowShaderOutput]\nvs=DebugShaderOutput.hlsl\nhs=null\nds=null\ngs=null\nps=DebugShaderOutput.hlsl\ncs=null\n"
                << "alpha_to_coverage=0\nsample_mask=ffffffff\nblend_factor[0]=0\nblend_factor[1]=0\nblend_factor[2]=0\nblend_factor[3]=0\n"
                << "blend=ADD SRC_ALPHA INV_SRC_ALPHA\nalpha=ADD ONE ZERO\ncull=back\ntopology=TRIANGLE_LIST\ndraw=3,0\n";
            Check(bool(ini),"write private-target Present fixture");
        } else if (!vodyanitsa) {
        File("halves.buf",Halves.data(),sizeof(Halves));Dds("green.dds",0xff00ff00);Dds("blue.dds",0xffff0000);
        File("indices.ib",indices.data(),sizeof(indices));
        std::ofstream ini("mi.ini");
        if(healthbar) WriteHealthbarIni(ini,ShaderHash(psCode.Get()),ShaderHash(actorCode.Get()),ShaderHash(vsCode.Get()));
        else if(duplicateGroup) {
            const auto hash=ShaderHash(psCode.Get());
            // Declare Z first on disk. Canonical A then Z must run in each phase.
            ini<<"[Constants]\nglobal $phase=0\n"
               <<"[ShaderOverrideZSibling]\nhash="<<std::hex<<hash<<std::dec
               <<"\nallow_duplicate_hash=overrule\nif $phase == 1\nps-t0=ResourceBlue\nendif\npost $phase=$phase/2-2\n"
               <<"[ShaderOverrideFixture]\nhash="<<std::hex<<hash<<std::dec
               <<"\n$phase=$phase+1\nps-t0=ResourceGreen\npost $phase=$phase*2+2\n"
               <<"[ResourceGreen]\nfilename=green.dds\n[ResourceBlue]\nfilename=blue.dds\n";
        }
        else {
        if(mode==L"keys") {
            ini<<"[Constants]\nglobal $mi_key0=0\nglobal $mi_key1=0\nglobal $mi_key2=0\nglobal $mi_key3=0\nglobal $mi_key4=0\n";
            for(unsigned i=0;i<5;++i)
                ini<<"[KeyAnyName"<<i<<"]\nkey=no_modifiers F"<<(i+1)<<"\ntype=cycle\n$mi_key"<<i<<"=0,1,2\n";
        }
        if(parameters)ini<<"[Constants]\nglobal $value=0\n";
        if(checkViewAlias)ini<<"[Constants]\nglobal $aux=0\n";
        if(exact)ini<<"global $null=null\n";
        if(nativeParameters){
            ini<<"[Present]\n";
            if(exact)ini<<"if ResourceEmpty === null && $null !== 0\n";
            ini<<"z0=time\nw0=w0+0.125\n";
            if(exact)ini<<"endif\nif ResourceEmpty === -0 && 0 !== null\n";
            ini<<"post z0=z0+0.5\npost w0=w0+0.25\n";
            if(exact)ini<<"endif\n";
        }
        ini<<"[ShaderOverrideFixture]\nhash="<<std::hex<<std::setw(16)<<std::setfill('0')<<(ShaderHash(psCode.Get())^(miss?1ull:0ull))<<std::dec<<"\n";
        if(!original)ini<<"handling=skip\n";
        if(parameters)ini<<"x0=$value+0.125\ny0=x0+0.5\n";
        if(drawTime)ini<<"z0=time\n"; // deliberately no global [Present] program
        if(temporal)ini<<"draw=from_caller\n";
        else if(!skipOnly) {
            if(bindingRefusal)ini<<"if ps-t1 !== null\nResourceProbe=null\nendif\n";
            if(checkUnregistered)ini<<"checktextureoverride=ps-t2\n";
            if(checkViewAlias)ini<<"checktextureoverride=ps-t4\n";
            if(checkVertex)ini<<"checktextureoverride=vb2\n";
            if(checkRestored)ini<<"checktextureoverride=ps-t2\nResourceSavedAux=ref ps-t2\nps-t2=null\n"
                                  "post ps-t2=ref ResourceSavedAux\npost checktextureoverride=ps-t2\n";
            if(filterRestore)ini<<"if ps-t4 == 917031\nResourceSavedAux=ref ps-t4\nps-t4=ResourceGreen\nendif\n";
            if(bindingRestore||bindingForeign){
                ini<<"checktextureoverride=ps-t1\nchecktextureoverride=vb2\nResourceSavedAux=ref ps-t1 unless_null\n";
                if(bindingRestore)ini<<"ps-t1=null\nps-t1=ref ResourceSavedAux unless_null\n";
                else ini<<"ps-t2=ref ResourceSavedAux unless_null\n";
            }
            ini<<"ResourceSavedVB=ref vb0\nResourceSavedTex=ref ps-t0\nResourceSavedIB=ref ib\n"
               <<"vb0=ResourceMesh\nps-t0=ResourceGreen\nib=ResourceIndices\n";
            if(exact)ini<<"if ResourceSavedTex !== null && ResourceSavedTex === 0 && ResourceEmpty === null\n";
            const char* op=instanced?"drawindexedinstanced":indexed?"drawindexed":"draw";
            ini<<op<<"="<<(reject?9999:6)<<(instanced?",2,0,0,7\n":indexed?",0,0\n":",0\n");
            if(exact)ini<<"endif\nResourceProbe=ref ResourceSavedTex\nResourceProbe=null\n"
                        <<"if ResourceProbe !== null\ndrawindexed=9999,0,0\nendif\n";
            if(ordered)ini<<"store=$value,ps-cb2,0\nx0=$value+0.125\ny0=x0+0.5\n";
            if(orderedFailure)ini<<"drawindexed=-1,0,0\n";
            if(filterRestore)ini<<"ps-t4=ref ResourceSavedAux unless_null\nResourceSavedAux=null\n";
            ini<<"vb0=ResourceSavedVB\nps-t0=ResourceSavedTex\nib=ResourceSavedIB\n"
               <<"post vb0=ResourceMesh\n"
               <<(texturePriority?"post ps-t0=ref ResourceSavedTex\n":"post ps-t0=ResourceBlue\n")
               <<"post ib=ResourceIndices\n";
            if(parameters)ini<<"post x0=x0+0.25\npost y0=y0+0.25\npost $value=$value+0.03125\n";
            if(exact)ini<<"if ResourceSavedTex !== null && null === $null && 0 !== null\n";
            ini<<"post "<<op<<"=6"
               <<(instanced?",2,6,0,11\n":indexed?",6,0\n":",6\n");
            if(exact)ini<<"endif\n";
        }
        ini<<"[ResourceSavedVB]\n[ResourceSavedTex]\n[ResourceSavedIB]\n[ResourceEmpty]\n[ResourceProbe]\n"
           <<"[ResourceMesh]\nfilename=halves.buf\nstride=8\n"
           <<"[ResourceIndices]\nfilename=indices.ib\nformat=R16_UINT\n"
           <<"[ResourceGreen]\nfilename=green.dds\n[ResourceBlue]\nfilename=blue.dds\n";
        if(bindingRestore||bindingForeign||filterRestore||checkRestored)ini<<"[ResourceSavedAux]\n";
        if(filterRestore)ini<<"[TextureOverrideAux]\nhash=7a7b1d1f\nfilter_index=917031\n";
        if(checkViewAlias)ini<<"[TextureOverrideAux]\nhash=7a7b1d1f\n$aux=1\n";
        }
        }
        if(temporal){std::uint64_t hash=14695981039346656037ull;const auto* bytes=static_cast<const unsigned char*>(psCode->GetBufferPointer());
            for(SIZE_T i=0;i<psCode->GetBufferSize();++i){hash^=bytes[i];hash*=1099511628211ull;}
            std::ofstream profile("taa-profile.ini");profile<<"[TAA.Profile]\nSchema=1\nStage=pixel\nShaderHash="<<std::hex<<std::setw(16)<<std::setfill('0')<<hash
                <<"\nColorSlot=0\nDepthSlot=1\nMotionSlot=2\nOutputSlot=0\nMotionEncoding=linear\nMotionUnits=pixels\nMotionScaleX=1\nMotionScaleY=1\nMotionJittered=false\nJitterSlot=0\nJitterOffsetX=0\nJitterOffsetY=4\nJitterUnits=pixels\nJitterScaleX=1\nJitterScaleY=1\nDepthInverted=false\nHDR=false\nHistory=preserve-original\n";}
        if(textureStream||(texturePriority&&!miniPackage)){
            std::array<std::uint32_t,64> texels{};
            texels.fill(0xff0000ff);
            const UINT size=streamMips?8u:1u;
            const D3D11_TEXTURE2D_DESC descriptor{size,size,streamMips?4u:1u,1,
                (realTexture||streamMips)?DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:DXGI_FORMAT_R8G8B8A8_UNORM,{1,0},
                D3D11_USAGE_DEFAULT,D3D11_BIND_SHADER_RESOURCE,0,0};
            const auto hash=gimi::ResourceCrc32c(gimi::ResourceCrc32c(0,texels.data(),size*size),&descriptor,sizeof(descriptor));
            const auto writeLayer=[&](const char* ini,const char* payload){
                std::ofstream out(ini);
                out<<"[Constants]\nglobal $info=0\n[Present]\nrun=CommandListInfo\n[CommandListInfo]\n$info=1\n"
                    <<"[TextureOverrideTex]\nhash="<<std::hex<<std::setw(8)<<std::setfill('0')<<hash<<"\nmatch_priority=-1\nthis=ResourceAsset\n"
                    <<"[ResourceAsset]\nfilename="<<payload<<'\n';
                Check(bool(out),"write streaming index");
            };
            writeLayer("stream.ini",realTexture?(std::filesystem::exists("real.png")?"real.png":"real.dds"):"stream.dds");
            if(streamMips)Bc3MipDds("stream.dds");
            else if(!realTexture)Dds("stream.dds",0xffff00ff);
            if(textureOrder){Dds("top.dds",0xffffff00);writeLayer("top.ini","top.dds");}
        }
        WNDCLASSW wc{};wc.lpfnWndProc=DefWindowProcW;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"F6MiRasterFixture";
        Check(RegisterClassW(&wc)!=0,"register fixture window");
        // IsWindowVisible is part of production source selection. Keep this
        // nonactivating owned fixture entirely offscreen; no desktop input.
        const auto hwnd=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,wc.lpszClassName,L"F6 MI raster fixture",
            WS_POPUP|WS_VISIBLE,-32000,-32000,64,64,nullptr,nullptr,wc.hInstance,nullptr);
        Check(hwnd&&IsWindowVisible(hwnd),"offscreen fixture HWND meets production source selection");
        const auto deviceEntry=GetProcAddress(GetModuleHandleW(L"d3d11.dll"),"D3D11CreateDevice");
        const auto factoryEntry=GetProcAddress(GetModuleHandleW(L"dxgi.dll"),"CreateDXGIFactory1");
        Check(deviceEntry&&factoryEntry,"resolve source factories");const auto beforeDevice=Entry(deviceEntry),beforeFactory=Entry(factoryEntry);
        if (materialFallback) DispatchFallbackWitness::Install();
        IsolateLocalData();
        const auto module=LoadLibraryW(L"OptiScaler.dll");Check(module!=nullptr,"load actual F6 DLL");
        const auto deadline=GetTickCount64()+15000;
        while(Entry(deviceEntry)==beforeDevice||Entry(factoryEntry)==beforeFactory){Check(GetTickCount64()<deadline,"factory readiness barrier");Sleep(10);}
        wchar_t path[32768]{};Check(GetModuleFileNameW(module,path,32768)!=0,"actual loaded DLL path");std::printf("loaded=%ls\n",path);
        const auto read=reinterpret_cast<gimi::runtime::ReadCaptureAtQuiescentPointV1>(GetProcAddress(module,"F6MiReadCaptureAtQuiescentPointV1"));
        const auto raster=reinterpret_cast<gimi::runtime::ReadRasterAtQuiescentPointV1>(GetProcAddress(module,"F6MiReadRasterAtQuiescentPointV1"));
        const auto readTexture=reinterpret_cast<mi::textures::ReadEvidenceV1>(GetProcAddress(module,"F6MiReadTextureEvidenceV1"));
        Check(read&&raster,"resolve readonly production diagnostics");
        gimi::runtime::RasterDiagnostics invalid;invalid.version=2;Check(!raster(&invalid)&&invalid.version==2,"diagnostic version guard");Check(!raster(nullptr),"diagnostic null guard");
        ComPtr<ID3D11Device> device;ComPtr<ID3D11DeviceContext> context;
        Hr(D3D11CreateDevice(nullptr,coldIndexWindow||materialFallback ? D3D_DRIVER_TYPE_WARP : D3D_DRIVER_TYPE_HARDWARE,
            nullptr,0,nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&context));
        using CreateFactory=HRESULT(WINAPI*)(REFIID,void**);ComPtr<IDXGIFactory2> factory;
        Hr(reinterpret_cast<CreateFactory>(factoryEntry)(IID_PPV_ARGS(&factory)));
        constexpr GUID wrapperId{0x1af622a3,0x82d0,0x49cd,{0x12,0x4f,0xcc,0xe0,0x51,0x22,0xc2,0x22}};
        ComPtr<IUnknown> wrapper;const auto query=factory->QueryInterface(wrapperId,&wrapper);
        Check(wrapped?SUCCEEDED(query):query==E_NOINTERFACE,"actual factory route identity");
        DXGI_SWAP_CHAIN_DESC1 sd{};sd.Width=sd.Height=512;sd.Format=DXGI_FORMAT_R8G8B8A8_UNORM;sd.BufferCount=sd.SampleDesc.Count=1;
        sd.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;sd.SwapEffect=DXGI_SWAP_EFFECT_DISCARD;
        if (privateTargets || srmiBackbuffer) sd.SwapEffect=DXGI_SWAP_EFFECT_SEQUENTIAL;
        ComPtr<IDXGISwapChain1> chain;Hr(factory->CreateSwapChainForHwnd(device.Get(),hwnd,&sd,nullptr,nullptr,&chain));
        if (interop) {
            Hr(chain->SetFullscreenState(FALSE,nullptr));
            Hr(chain->ResizeBuffers(sd.BufferCount,sd.Width,sd.Height,sd.Format,sd.Flags));
        }
        const auto executeOpaqueList=[&] {
            ComPtr<ID3D11DeviceContext> deferred;
            ComPtr<ID3D11CommandList> list;
            Hr(device->CreateDeferredContext(0,&deferred));
            Hr(deferred->FinishCommandList(FALSE,&list));
            context->ExecuteCommandList(list.Get(),TRUE);
        };
        if (startupCommandList) executeOpaqueList();
        const auto earlySkinningOutput=skinningExistingSo?CreateVodyanitsaResizeFixtureOutput(device.Get()):ComPtr<ID3D11Buffer>{};
        if (materialFallback)
        {
            const auto captureDeadline = GetTickCount64() + 26000;
            for (;;)
            {
                gimi::runtime::CaptureDiagnostics capture;
                Check(read(device.Get(),nullptr,nullptr,&capture)!=FALSE,"read pose capture readiness");
                if (capture.enabled && capture.captured && capture.contextCoverage && capture.futureCreationCoverage && !capture.coverageLost) break;
                if (GetTickCount64() >= captureDeadline) {
                    std::fprintf(stderr,"pose capture never became available: %s\n",capture.message);
                    Check(false,"pose fixture requires naturally admitted SRMI capture");
                }
                Hr(chain->Present(0,0)); Sleep(20);
            }
        }
        const auto earlyDispatchOutput=srmiDispatchResize?CreateEarlyDispatchFixtureOutput(device.Get()):ComPtr<ID3D11Buffer>{};
        const auto earlyOtherDispatchOutput=dispatchProbe==DispatchProbe::Motion ?
            CreateEarlyDispatchFixtureOutput(device.Get()) : ComPtr<ID3D11Buffer>{};
        CreationTableOverride creationTable;
        ComPtr<ID3D11PixelShader> startupShader;
        if(creationRebind) {
            gimi::runtime::CaptureDiagnostics before, gap;
            Check(read(device.Get(),nullptr,nullptr,&before)&&before.futureCreationCoverage,"startup coverage is live before rebind");
            creationTable.Install(device.Get());
            Hr(device->CreatePixelShader(psCode->GetBufferPointer(),psCode->GetBufferSize(),nullptr,&startupShader));
            creationTable.Restore();
            Check(read(device.Get(),startupShader.Get(),nullptr,&gap)&&!gap.futureCreationCoverage&&
                !gap.shaderKnown&&gap.deviceGeneration==before.deviceGeneration,"missed startup shader stays unknown");
            ComPtr<ID3D11VertexShader> recovered;
            Hr(device->CreateVertexShader(vsCode->GetBufferPointer(),vsCode->GetBufferSize(),nullptr,&recovered));
            Check(read(device.Get(),recovered.Get(),nullptr,&gap)&&gap.futureCreationCoverage&&gap.shaderKnown,
                "restored entry observes fresh shader before Present");
        }
        // Establish real source dimensions before creating hashable textures.
        // Pre-Present texture bytes are not retroactively certified as Known.
        if(clearState) context->ClearState();
        const auto waitForCapture=[&] {
            const auto deadline=GetTickCount64()+20000;
            for (;;) {
                gimi::runtime::CaptureDiagnostics state;
                if (read(device.Get(),nullptr,nullptr,&state)&&state.enabled&&state.captured&&state.contextCoverage&&
                    state.futureCreationCoverage&&!state.coverageLost) return;
                Check(GetTickCount64()<deadline,"no effective capture in this process");
                Hr(chain->Present(0,0));Sleep(5);
            }
        };
        if (!beforeCapture) Hr(chain->Present(0,0));
        if (afterCapture) waitForCapture();
        if (coldIndexWindow) {
            gimi::runtime::CaptureDiagnostics ready;
            const auto captureDeadline=GetTickCount64()+3000;
            for (;;) {
                Check(read(device.Get(),nullptr,nullptr,&ready)!=FALSE,"read capture readiness");
                if (ready.enabled&&ready.captured&&ready.contextCoverage&&ready.futureCreationCoverage&&!ready.coverageLost) break;
                if (GetTickCount64()>=captureDeadline) {
                    std::fprintf(stderr,"cold index fixture capture unavailable: %s\n",ready.message);
                    Check(false,"the normal runtime must enable capture before creating fixture resources");
                }
                Sleep(10);
                Hr(chain->Present(0,0));
            }
        }
        if(creationRebind) {
            gimi::runtime::CaptureDiagnostics restored;
            Check(read(device.Get(),startupShader.Get(),nullptr,&restored)&&restored.futureCreationCoverage&&
                !restored.shaderKnown&&!restored.coverageLost&&!restored.opaque,"first Present rebinds creation hooks without inventing history");
        }
        if (startupCommandList) {
            gimi::runtime::CaptureDiagnostics state;
            Check(read(device.Get(), nullptr, nullptr, &state)&&state.coverageLost&&state.opaque&&state.matched==0&&state.executed==0,
                "unobserved startup command list refuses the first session");
            std::printf("PASS MI raster mode=%ls route=%ls frames=0 pid=%lu\n",mode.c_str(),route.c_str(),GetCurrentProcessId());
            DestroyWindow(hwnd);return 0;
        }
        if (runtimeCommandList) {
            gimi::runtime::CaptureDiagnostics state;
            Check(read(device.Get(),nullptr,nullptr,&state)&&!state.coverageLost&&!state.opaque&&
                std::strstr(state.message,"Loaded 1 exact component(s)")&&state.matched==0&&state.executed==0,
                "first Present admitted the original face component before any match");
            executeOpaqueList();
            Hr(chain->Present(0,0));Hr(chain->Present(0,0));
            Check(read(device.Get(),nullptr,nullptr,&state)&&state.coverageLost&&state.opaque&&
                std::strstr(state.message,"coverage lost (ExecuteCommandList)")&&
                state.matched==0&&state.executed==0&&state.pending==0&&state.quarantined==0,
                "runtime capture loss is diagnosed even when there are no packets to quarantine");
            std::printf("PASS MI raster mode=%ls route=%ls frames=0 pid=%lu\n",mode.c_str(),route.c_str(),GetCurrentProcessId());
            DestroyWindow(hwnd);return 0;
        }
        std::vector<ComPtr<ID3D11PixelShader>> liveShaders;
        if(shaderLive) {
            std::unordered_set<ID3D11PixelShader*> identities;
            for(UINT n=1;n<=2304;++n) {
                char source[128];
                std::snprintf(source,sizeof(source),"float4 main():SV_Target{return float4(%u,0,0,1);}",n);
                const auto code=Compile(source,"ps_5_0");
                auto& shader=liveShaders.emplace_back();
                Hr(device->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&shader));
                Check(identities.insert(shader.Get()).second,"live shaders must be distinct D3D11 objects");
            }
            std::printf("live_shaders=%zu before face shader creation\n",liveShaders.size());
            Hr(chain->Present(0,0));
            gimi::runtime::CaptureDiagnostics state;
            Check(read(device.Get(),liveShaders.back().Get(),nullptr,&state)&&!state.exhausted&&state.shaderKnown,
                "live shader population must not stop capture or hide newly created shaders");
        }
        ComPtr<ID3D11VertexShader> vs;ComPtr<ID3D11PixelShader> ps;ComPtr<ID3D11InputLayout> layout;
        if (beforeCapture || afterCapture) {
            gimi::runtime::CaptureDiagnostics state;
            Check(read(device.Get(),nullptr,nullptr,&state)!=FALSE,"observe creation window");
            std::printf("creation-window before-resources enabled=%u captured=%u creations=%u\n",state.enabled,state.captured,state.futureCreationCoverage);
        }
        Hr(device->CreateVertexShader(vsCode->GetBufferPointer(),vsCode->GetBufferSize(),nullptr,&vs));
        Hr(device->CreatePixelShader(psCode->GetBufferPointer(),psCode->GetBufferSize(),nullptr,&ps));
        const D3D11_INPUT_ELEMENT_DESC element{"POSITION",0,DXGI_FORMAT_R32G32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0};
        const D3D11_INPUT_ELEMENT_DESC skinningElements[]{element,
            {"POSITION",1,DXGI_FORMAT_R32G32_FLOAT,2,0,D3D11_INPUT_PER_VERTEX_DATA,0}};
        const D3D11_INPUT_ELEMENT_DESC packedElements[]{
            {"TAG",8,DXGI_FORMAT_R8G8_UINT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"TAG",16,DXGI_FORMAT_R16_UINT,0,D3D11_APPEND_ALIGNED_ELEMENT,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"POSITION",0,DXGI_FORMAT_R32G32_FLOAT,0,D3D11_APPEND_ALIGNED_ELEMENT,D3D11_INPUT_PER_VERTEX_DATA,0}};
        if(!layoutLive) Hr(device->CreateInputLayout(pipelineRecovery?packedElements:skinning?skinningElements:&element,
            pipelineRecovery?3u:skinning?2u:1u,
            vsCode->GetBufferPointer(),vsCode->GetBufferSize(),&layout));
        std::array<Vertex,12> gameVertices{};std::copy(Full.begin(),Full.end(),gameVertices.begin());std::copy(Full.begin(),Full.end(),gameVertices.begin()+6);
        const auto buffer=[&](const void* data,UINT size,UINT flags){D3D11_BUFFER_DESC desc{};desc.ByteWidth=size;desc.Usage=D3D11_USAGE_IMMUTABLE;desc.BindFlags=flags;
            const D3D11_SUBRESOURCE_DATA initial{data,0,0};ComPtr<ID3D11Buffer> result;Hr(device->CreateBuffer(&desc,&initial,&result));return result;};
        struct PackedVertex { std::uint8_t tag8[2]; std::uint16_t tag16; Vertex position; };
        static_assert(offsetof(PackedVertex,tag16)==2&&offsetof(PackedVertex,position)==4&&sizeof(PackedVertex)==12);
        std::array<PackedVertex,12> packedVertices{};
        for(std::size_t i=0;pipelineRecovery&&i<gameVertices.size();++i)packedVertices[i]={{7,9},300,gameVertices[i]};
        const bool differentReplacementStride=mode==L"indexed";
        struct PaddedVertex { Vertex position; float padding; };
        std::array<PaddedVertex,12> paddedVertices{};
        for(std::size_t vertex=0;differentReplacementStride&&vertex<gameVertices.size();++vertex)
            paddedVertices[vertex]={gameVertices[vertex],123.0f};
        const auto vb=pipelineRecovery?buffer(packedVertices.data(),sizeof(packedVertices),D3D11_BIND_VERTEX_BUFFER):
            differentReplacementStride?buffer(paddedVertices.data(),sizeof(paddedVertices),D3D11_BIND_VERTEX_BUFFER):
            buffer(gameVertices.data(),sizeof(gameVertices),D3D11_BIND_VERTEX_BUFFER);
        const auto ib=buffer(indices.data(),sizeof(indices),D3D11_BIND_INDEX_BUFFER);
        ComPtr<ID3D11Buffer> startupWrittenVertex;
        if (beforeCapture || afterCapture) {
            D3D11_BUFFER_DESC desc{};
            desc.ByteWidth=sizeof(gameVertices);
            desc.Usage=D3D11_USAGE_DEFAULT;
            desc.BindFlags=D3D11_BIND_VERTEX_BUFFER|D3D11_BIND_STREAM_OUTPUT|D3D11_BIND_SHADER_RESOURCE;
            Hr(device->CreateBuffer(&desc,nullptr,&startupWrittenVertex));
            context->UpdateSubresource(startupWrittenVertex.Get(),0,nullptr,gameVertices.data(),0,0);
        }
        if (beforeCapture) { Hr(chain->Present(0,0));waitForCapture(); }
        std::array<float,4> orderedValue{42.25f,0,0,0};
        ComPtr<ID3D11Buffer> orderedConstant;
        if(orderedMap) {
            const D3D11_BUFFER_DESC desc{sizeof(orderedValue),D3D11_USAGE_DYNAMIC,D3D11_BIND_CONSTANT_BUFFER,D3D11_CPU_ACCESS_WRITE,0,0};
            Hr(device->CreateBuffer(&desc,nullptr,&orderedConstant));
        } else if(ordered) orderedConstant=buffer(orderedValue.data(),sizeof(orderedValue),D3D11_BIND_CONSTANT_BUFFER);
        D3D11_TEXTURE2D_DESC td{};td.Width=td.Height=td.MipLevels=td.ArraySize=td.SampleDesc.Count=1;td.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
        td.Usage=D3D11_USAGE_IMMUTABLE;td.BindFlags=D3D11_BIND_SHADER_RESOURCE;const std::uint32_t red=0xff0000ff;
        if(temporal)td.Width=td.Height=256;
        if(vodyanitsa)td.Width=td.Height=2;
        if(defaultTexture||textureStream||texturePriority)td.Usage=D3D11_USAGE_DEFAULT;
        if(realTexture||streamMips)td.Format=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        if(miniPackage){td.Width=td.Height=2;td.Format=DXGI_FORMAT_R8G8B8A8_TYPELESS;}
        if(streamMips){td.Width=td.Height=8;td.MipLevels=4;}
        if(mipChain)td.MipLevels=2;
        if(defaultBc7){td.Width=td.Height=256;td.Format=DXGI_FORMAT_BC7_UNORM;}
        std::vector<std::uint32_t> redPixels(size_t(td.Width)*td.Height,red);
        if(miniPackage){
            // The legacy hash reads four bytes for this 2x2 source.
            redPixels[0]=0xcc0d58e7u;
            const auto hash=gimi::ResourceCrc32c(gimi::ResourceCrc32c(0,redPixels.data(),4),&td,sizeof(td));
            Check(hash==0x87a8783eu,"fixture matches the original Mini Bennett summer body rule");
        }
        // First four bytes of the v0 input plus this descriptor yield 60512e64.
        if(vodyanitsa&&(!outfit||streamPressure))redPixels[0]=defaultTexture?0x7d1273b4u:0x32754389u;
        if(mipChain)redPixels[0]=0x23c03b08u;
        if(defaultBc7){
            redPixels.assign(256*256/4,0);
            for(size_t i=0;i<redPixels.size();i+=4)redPixels[i]=0x40u; // BC7 mode 6 black
            redPixels[0]=0x8bba9782u; // DEFAULT/BC7 CRC: half of the real 512x512 swapchain
        }
        const D3D11_SUBRESOURCE_DATA texInitial{redPixels.data(),defaultBc7?1024u:td.Width*4,0};
        const auto inputDesc=td;
        const std::array<D3D11_SUBRESOURCE_DATA,2> mipInitial{texInitial,{&red,4,0}};
        const std::array<D3D11_SUBRESOURCE_DATA,4> streamMipInitial{texInitial,
            {redPixels.data(),16,0},{redPixels.data(),8,0},{redPixels.data(),4,0}};
        const auto createFaceTexture=[&](ComPtr<ID3D11Texture2D>& tex,ComPtr<ID3D11ShaderResourceView>& srv) {
            Hr(device->CreateTexture2D(&inputDesc,streamMips?streamMipInitial.data():mipChain?mipInitial.data():&texInitial,&tex));
            const CD3D11_SHADER_RESOURCE_VIEW_DESC srgb(D3D11_SRV_DIMENSION_TEXTURE2D,DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,0,1);
            Hr(device->CreateShaderResourceView(tex.Get(),miniPackage?&srgb:nullptr,&srv));
        };
        if(textureBudget) {
            // Exceed the old aggregate creation snapshot budget before the face texture is created.
            constexpr UINT size=1024;
            std::vector<std::uint32_t> pixels(size_t(size)*size,red);
            const auto allocate=[&](UINT width,UINT height,UINT nonce){
                auto filler=td; filler.Width=width; filler.Height=height;
                const D3D11_SUBRESOURCE_DATA initial{pixels.data(),width*4,0};
                pixels[0]=nonce;
                ComPtr<ID3D11Texture2D> texture;
                Hr(device->CreateTexture2D(&filler,&initial,&texture));
            };
            for(UINT i=0;i<33;++i) allocate(size,size,i);
            // A rejected 4 MiB texture can leave room for the 16-byte face.
            // Fill the remainder down to the smallest size that would fit it.
            for(UINT w=size,h=size/2; w*h>=4;) {
                allocate(w,h,w*h);
                if(w>=h) w/=2; else h/=2;
            }
            std::puts("Created more than 128 MiB of initial texture contents before the face input");
        }
        // Keep every resource and SRV alive through the face draws. The churn
        // case drops each pair immediately and covers a different failure.
        struct TextureAndView { ComPtr<ID3D11Texture2D> texture; ComPtr<ID3D11ShaderResourceView> view; };
        std::vector<TextureAndView> retainedTextures;
        if(textureChurn||textureLive) {
            if(textureLive) retainedTextures.reserve(9216);
            auto filler=td; filler.Width=filler.Height=1;
            std::uint32_t pixel=0;
            const D3D11_SUBRESOURCE_DATA initial{&pixel,4,0};
            for(UINT i=0;i<9216;++i) {
                pixel=i;
                {
                    TextureAndView pair;
                    Hr(device->CreateTexture2D(&filler,&initial,&pair.texture));
                    Hr(device->CreateShaderResourceView(pair.texture.Get(),nullptr,&pair.view));
                    if(textureLive) retainedTextures.push_back(std::move(pair));
                }
                // Allow periodic collection; no filler is ever bound or submitted.
                if((i+1)%128==0) Hr(chain->Present(0,0));
            }
            gimi::runtime::CaptureDiagnostics churn;
            Check(read(device.Get(),ps.Get(),ib.Get(),&churn)&&!churn.opaque&&!churn.coverageLost&&!churn.exhausted,
                textureLive?"simultaneously live textures and views stopped capture before the face input":
                    "released transient textures and views exhausted the creation registry");
        }
        ComPtr<ID3D11Texture2D> tex;ComPtr<ID3D11ShaderResourceView> srv;
        createFaceTexture(tex,srv);
        std::array<ComPtr<ID3D11ShaderResourceView>,2> guides;ComPtr<ID3D11Buffer> jitter;
        if(temporal){for(unsigned i=0;i<2;++i){auto desc=td;desc.Format=i?DXGI_FORMAT_R32G32_FLOAT:DXGI_FORMAT_R32_FLOAT;
                const std::vector<float> data(256*256*(i?2:1),i?0.f:.5f);const D3D11_SUBRESOURCE_DATA initial{data.data(),256u*(i?8u:4u),0};
                ComPtr<ID3D11Texture2D> guide;Hr(device->CreateTexture2D(&desc,&initial,&guide));Hr(device->CreateShaderResourceView(guide.Get(),nullptr,&guides[i]));}
            D3D11_BUFFER_DESC cb{};cb.ByteWidth=16;cb.Usage=D3D11_USAGE_DYNAMIC;cb.BindFlags=D3D11_BIND_CONSTANT_BUFFER;cb.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
            Hr(device->CreateBuffer(&cb,nullptr,&jitter));}
        const UINT extent=temporal?256:64;
        td.Width=td.Height=extent;td.MipLevels=1;td.Format=DXGI_FORMAT_R8G8B8A8_UNORM;td.Usage=D3D11_USAGE_DEFAULT;td.BindFlags=D3D11_BIND_RENDER_TARGET;
        ComPtr<ID3D11Texture2D> target,staging;ComPtr<ID3D11RenderTargetView> rtv;
        Hr(device->CreateTexture2D(&td,nullptr,&target));Hr(device->CreateRenderTargetView(target.Get(),nullptr,&rtv));
        td.Usage=D3D11_USAGE_STAGING;td.BindFlags=0;td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;Hr(device->CreateTexture2D(&td,nullptr,&staging));
        D3D11_RASTERIZER_DESC rd{};rd.FillMode=D3D11_FILL_SOLID;rd.CullMode=D3D11_CULL_NONE;rd.DepthClipEnable=TRUE;
        ComPtr<ID3D11RasterizerState> rs;Hr(device->CreateRasterizerState(&rd,&rs));
        D3D11_DEPTH_STENCIL_DESC dd{};ComPtr<ID3D11DepthStencilState> ds;Hr(device->CreateDepthStencilState(&dd,&ds));
        if (coldIndexWindow) {
            RunColdIndexWindowFixture(device.Get(),context.Get(),chain.Get(),layout.Get(),vs.Get(),ps.Get(),srv.Get(),
                rtv.Get(),target.Get(),staging.Get(),rs.Get(),read,raster);
            std::printf("PASS MI raster mode=%ls route=%ls frames=2 pid=%lu\n",mode.c_str(),route.c_str(),GetCurrentProcessId());
            DestroyWindow(hwnd);return 0;
        }
        gimi::runtime::CaptureDiagnostics capture;
        const auto inspect=[&]{Check(read(device.Get(),ps.Get(),ib.Get(),&capture)!=FALSE,"read capture");};inspect();
        if (srmiMesh) std::printf("SRMI package admission: %s\n",capture.message);
        if (srmiBackbuffer) {
            RunBackbufferFixture(device.Get(),context.Get(),chain.Get(),rtv.Get(),srv.Get(),vs.Get(),ps.Get(),layout.Get(),inspect,capture);
            std::printf("PASS MI raster mode=%ls route=%ls frames=4 pid=%lu\n",mode.c_str(),route.c_str(),GetCurrentProcessId());
            DestroyWindow(hwnd);return 0;
        }
        if(clearState) std::printf("after startup ClearState: coverageLost=%u opaque=%u status=%s\n",
            capture.coverageLost,capture.opaque,capture.message);
        if (beforeCapture || afterCapture) {
            gimi::runtime::CaptureDiagnostics vertex;
            Check(read(device.Get(),nullptr,vb.Get(),&vertex)!=FALSE,"observe startup vertex buffer");
            std::printf("creation-window after-capture enabled=%u captured=%u lost=%u ps=%u ib=%u vb=%u contents=%u\n",
                capture.enabled,capture.captured,capture.coverageLost,capture.shaderKnown,capture.bufferKnown,vertex.bufferKnown,vertex.bufferContentKnown);
            Check(read(device.Get(),nullptr,startupWrittenVertex.Get(),&vertex)!=FALSE,"observe startup-written DEFAULT vertex");
            std::printf("creation-window default-vertex bind=25 wrote=UpdateSubresource object=%llu hashKnown=%u contentKnown=%u\n",
                vertex.bufferObject,vertex.bufferKnown,vertex.bufferContentKnown);
            Check(capture.enabled&&capture.captured&&!capture.coverageLost,"no valid capture after resource creation");
        }
        if(!disabled&&!textureStream&&!beforeCapture && (!capture.shaderKnown || !capture.bufferKnown || capture.coverageLost)) {
            std::fprintf(stderr,"early capture: enabled=%u captured=%u creation=%u PS=%u IB=%u lost=%u status=%s\n",
                capture.enabled,capture.captured,capture.futureCreationCoverage,capture.shaderKnown,capture.bufferKnown,
                capture.coverageLost,capture.message);
            throw std::runtime_error("real early PS and IB registration");
        }
        if(textureStream&&!streamOff)Check(capture.futureCreationCoverage&&!capture.shaderKnown&&!capture.bufferKnown&&!capture.coverageLost,
            "pure texture capture does not register shaders or index buffers");
        if(streamOff)Check(!capture.enabled&&!capture.captured&&!capture.shaderKnown&&!capture.bufferKnown,
            "disabled outfit and texture features do not retain a game capture");
        std::vector<ComPtr<ID3D11InputLayout>> liveLayouts;
        if(layoutLive) {
            std::unordered_set<ID3D11InputLayout*> identities;
            for(UINT n=1;n<=320;++n) {
                auto other=element;other.AlignedByteOffset=n*4;
                auto& active=liveLayouts.emplace_back();
                Hr(device->CreateInputLayout(&other,1,vsCode->GetBufferPointer(),vsCode->GetBufferSize(),&active));
                Check(identities.insert(active.Get()).second,"live layouts must be distinct D3D11 objects");
            }
            Hr(device->CreateInputLayout(&element,1,vsCode->GetBufferPointer(),vsCode->GetBufferSize(),&layout));
            Check(!identities.contains(layout.Get()),"face layout must be created after the live fillers");
            std::printf("live_layouts=%zu before face layout creation\n",liveLayouts.size());
        }
        const auto snapshot=[&]{gimi::runtime::RasterDiagnostics value;Check(raster(&value)!=FALSE,"read physical counters");return value;};
        if (srmiDispatch) {
            RunDispatchFixture(device.Get(), context.Get(), chain.Get(), snapshot, read, earlyDispatchOutput.Get(),
                               earlyOtherDispatchOutput.Get(), capturedDispatch, false, dispatchProbe);
            if (srmiDispatchResize)
            {
                const auto expandedOutput = CreateEarlyDispatchFixtureOutput(device.Get());
                RunDispatchFixture(device.Get(), context.Get(), chain.Get(), snapshot, read, expandedOutput.Get(), nullptr, capturedDispatch, true,
                                   materialFallback ? dispatchProbe : DispatchProbe::None);
            }
            std::printf("PASS MI raster mode=%ls route=%ls frames=%u pid=%lu\n", mode.c_str(), route.c_str(), materialFallback ? 2u : 4u, GetCurrentProcessId());
            DestroyWindow(hwnd); return 0;
        }
        if (srmiCoverage) {
            RunCoverageFixture(device.Get(), context.Get(), chain.Get(), snapshot, inspect, capture);
            std::printf("PASS MI raster mode=%ls route=%ls frames=4 pid=%lu\n", mode.c_str(), route.c_str(), GetCurrentProcessId());
            DestroyWindow(hwnd); return 0;
        }
        if(healthbar) {
            RunHealthbar(device.Get(),context.Get(),chain.Get(),vs.Get(),ps.Get(),layout.Get(),actorCode.Get(),
                ib.Get(),srv.Get(),rtv.Get(),rs.Get(),ds.Get(),read,snapshot);
            std::printf("PASS MI raster mode=%ls route=%ls frames=4 pid=%lu\n",mode.c_str(),route.c_str(),GetCurrentProcessId());
            DestroyWindow(hwnd);return 0;
        }
        const auto render=[&](ID3D11ShaderResourceView* image=nullptr,
                              D3D11_PRIMITIVE_TOPOLOGY topology=D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST,
                              ID3D11Buffer* outfitVertex=nullptr, ID3D11Buffer* outfitIndex=nullptr, bool directOutfit=false,
                              ID3D11PixelShader* variant=nullptr, UINT strideOverride=0,
                              const VodyanitsaPart& part=VodyanitsaParts[6], ID3D11Buffer* auxiliaryStream=nullptr,
                              UINT firstIndex=0, ID3D11VertexShader* vertexVariant=nullptr,
                              ID3D11InputLayout* uvLayout=nullptr) {
            constexpr UINT uvStride=28;
            const bool usesUv=uvLayout!=nullptr;
            if(!image)image=srv.Get();
            auto* output=rtv.Get();context->OMSetRenderTargets(1,&output,nullptr);
            constexpr float black[4]{};context->ClearRenderTargetView(rtv.Get(),black);
            const D3D11_VIEWPORT viewport{0,0,float(extent),float(extent),0,1};context->RSSetViewports(1,&viewport);context->RSSetState(rs.Get());context->OMSetDepthStencilState(ds.Get(),0);
            context->IASetPrimitiveTopology(topology);context->IASetInputLayout(usesUv?uvLayout:layout.Get());
            auto* vertex=outfitVertex?outfitVertex:vb.Get();
            const UINT stride=strideOverride?strideOverride:pipelineRecovery?sizeof(PackedVertex):
                differentReplacementStride?sizeof(PaddedVertex):sizeof(Vertex),offset=0;
            auto* index=outfitIndex?outfitIndex:ib.Get();const auto format=directOutfit?DXGI_FORMAT_R32_UINT:DXGI_FORMAT_R16_UINT;
            UINT textureSlot=outfit?1u:0u;
            if(usesUv) textureSlot=2; // Body A's stripped PS reads t2.
            context->IASetVertexBuffers(0,1,&vertex,&stride,&offset);context->IASetIndexBuffer(index,format,0);
            auto* auxiliaryVertex=auxiliaryStream?auxiliaryStream:vertex;
            if(skinning) context->IASetVertexBuffers(2,1,&auxiliaryVertex,&stride,&offset);
            if(usesUv) {
                ID3D11ShaderResourceView* empty=nullptr;
                context->PSSetShaderResources(1,1,&empty);
                context->IASetVertexBuffers(1,1,&auxiliaryVertex,&uvStride,&offset);
            }
            auto* pixelShader=variant?variant:ps.Get();
            auto* vertexShader=vertexVariant?vertexVariant:vs.Get();
            context->VSSetShader(vertexShader,nullptr,0);context->PSSetShader(pixelShader,nullptr,0);context->PSSetShaderResources(textureSlot,1,&image);
            if(ordered){
                auto* cb=orderedConstant.Get();
                if(orderedMap){
                    orderedValue[0]+=1.0f;
                    D3D11_MAPPED_SUBRESOURCE updated{};Hr(context->Map(cb,0,D3D11_MAP_WRITE_DISCARD,0,&updated));
                    std::memcpy(updated.pData,orderedValue.data(),sizeof(orderedValue));context->Unmap(cb,0);
                }
                context->PSSetConstantBuffers(2,1,&cb);
            }
            if(temporal){ID3D11ShaderResourceView* bound[]{guides[0].Get(),guides[1].Get()};context->PSSetShaderResources(1,2,bound);
                D3D11_MAPPED_SUBRESOURCE mapped{};Hr(context->Map(jitter.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&mapped));
                const std::array<float,4> values{.25f,-.25f,0,0};std::memcpy(mapped.pData,values.data(),sizeof(values));context->Unmap(jitter.Get(),0);
                auto* cb=jitter.Get();context->PSSetConstantBuffers(0,1,&cb);}
            const auto first=snapshot();
            orderedQueryBaseline=first.miScene;
            if(directOutfit) {for (const auto& [count,start]:part.draws) if (count) context->DrawIndexed(count,start,0);}
            else if(outfit)context->DrawIndexed(6,part.first,0);
            else if(instanced)context->DrawIndexedInstanced(6,2,0,0,3);else if(indexed)context->DrawIndexed(6,firstIndex,0);else context->Draw(6,0);
            const auto last=snapshot();
            ComPtr<ID3D11Buffer> actualVertex,actualIndex;UINT actualStride=0,actualOffset=0,indexOffset=0;DXGI_FORMAT indexFormat{};
            context->IAGetVertexBuffers(0,1,&actualVertex,&actualStride,&actualOffset);context->IAGetIndexBuffer(&actualIndex,&indexFormat,&indexOffset);
            ComPtr<ID3D11ShaderResourceView> actualImage;context->PSGetShaderResources(textureSlot,1,&actualImage);
            ComPtr<ID3D11PixelShader> actualPixel;ComPtr<ID3D11VertexShader> actualVs;context->PSGetShader(&actualPixel,nullptr,nullptr);context->VSGetShader(&actualVs,nullptr,nullptr);
            if(!partial||!failFired)Check(actualVertex.Get()==vertex&&actualStride==stride&&!actualOffset&&actualIndex.Get()==index&&indexFormat==format&&!indexOffset&&actualImage.Get()==image&&actualPixel.Get()==pixelShader&&actualVs.Get()==vertexShader,"MI restores exact game IA, texture and shader state");
            if(usesUv) {
                ComPtr<ID3D11Buffer> actualUv;
                context->IAGetVertexBuffers(1,1,&actualUv,&actualStride,&actualOffset);
                Check(actualUv.Get()==auxiliaryVertex&&actualStride==uvStride&&!actualOffset,"MI restores original vb1 after the sampled draw");
            }
            if(skinning){
                actualVertex.Reset();context->IAGetVertexBuffers(2,1,&actualVertex,&actualStride,&actualOffset);
                Check(actualVertex.Get()==auxiliaryVertex&&actualStride==stride&&!actualOffset,"MI restores the auxiliary stream binding after each draw");
                ID3D11Buffer* unbound=nullptr;constexpr UINT zero=0;
                context->IASetVertexBuffers(2,1,&unbound,&zero,&zero);
            }
            context->CopyResource(staging.Get(),target.Get());D3D11_MAPPED_SUBRESOURCE mapped{};Hr(context->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped));
            std::array<std::uint32_t,2> colors{};
            if(outfit) {
                colors[0]=2166136261u;
                for(unsigned y=0;y<extent;++y) for(unsigned x=0;x<extent;++x) {
                    std::uint32_t pixel=0;
                    std::memcpy(&pixel,static_cast<const unsigned char*>(mapped.pData)+y*mapped.RowPitch+x*4,4);
                    colors[0]=(colors[0]^pixel)*16777619u; colors[1]+=pixel!=0;
                }
            } else for(unsigned n=0;n<2;++n)std::memcpy(&colors[n],static_cast<const unsigned char*>(mapped.pData)+32*mapped.RowPitch+(n?48:16)*4,4);
            context->Unmap(staging.Get(),0);
            return std::tuple{first,last,colors};
        };
        // Real Present confirms the selected native source, then subsequent
        // Present preparation compiles actual witnessed pipeline/index owners.
        Hr(chain->Present(0,0));
        if(textureStream||texturePriority){
            Check(readTexture!=nullptr,"read stream evidence from the tested DLL");
            mi::textures::Evidence result;
            const auto evidence=[&]{Check(readTexture(&result)!=FALSE,"valid texture stream evidence");};
            if(realTexture){
                const auto until=GetTickCount64()+8000;
                std::uint32_t pixel=red;
                do{
                    pixel=std::get<2>(render()).front();evidence();
                    if(result.draws)break;
                    Sleep(3);Hr(chain->Present(0,0));
                }while(GetTickCount64()<until);
                Check(result.reads==1&&result.ready==1&&result.draws&&pixel!=red,"actual BC DDS is resident and changes the sampled pixel");
                std::printf("real_pixel=%08x gpuStorage=%llu mappings=%u\n",pixel,result.gpuStorage,result.mappings);
                std::printf("PASS MI raster mode=%ls route=%ls frames=4 pid=%lu\n",mode.c_str(),route.c_str(),GetCurrentProcessId());
                DestroyWindow(hwnd);return 0;
            }
            if(streamOff){
                for(unsigned frame=0;frame<4;++frame){
                    Check(std::get<2>(render())==std::array{red,red},"disabled pack preserves both original pixels");
                    Hr(chain->Present(0,0));
                }
                evidence();
                Check(!result.revision&&!result.mappings&&!result.reads&&!result.ready&&!result.draws,
                    "configured but disabled pack never builds an index or issues a read or replacement draw");
                std::printf("PASS MI raster mode=%ls route=%ls frames=4 pid=%lu\n",mode.c_str(),route.c_str(),GetCurrentProcessId());
                DestroyWindow(hwnd);return 0;
            }
            if(streamMips){
                Check(std::get<2>(render())==std::array{red,red},"source mip zero and one survive until the texture is ready");
                std::array<std::uint32_t,2> high{};
                const auto until=GetTickCount64()+8000;
                do{
                    Hr(chain->Present(0,0));Sleep(3);
                    high=std::get<2>(render());evidence();
                }while(!result.draws&&GetTickCount64()<until);
                Check(result.mappings==1&&result.reads==1&&result.ready==1&&result.draws,
                    "one visible four-mip BC texture is loaded through the standalone stream");
                const auto matches=[](std::uint32_t actual,std::uint32_t expected){
                    for(unsigned shift=0;shift<32;shift+=8){
                        const auto channel=static_cast<int>((actual>>shift)&255);
                        const auto target=static_cast<int>((expected>>shift)&255);
                        if(std::abs(channel-target)>2)return false;
                    }
                    return true;
                };
                Check(matches(high[0],0xff00003bu)&&matches(high[1],0xff003900u),"upper mip pixels are distinct and sRGB-decoded");
                const auto tailCode=Compile("Texture2D<float4> image:register(t0);float4 main(float4 p:SV_Position):SV_Target"
                    "{return image.Load(int3(0,0,p.x<32?2:3));}","ps_5_0");
                ComPtr<ID3D11PixelShader> tailShader;
                Hr(device->CreatePixelShader(tailCode->GetBufferPointer(),tailCode->GetBufferSize(),nullptr,&tailShader));
                const auto tail=std::get<2>(render(nullptr,D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST,nullptr,nullptr,false,tailShader.Get()));
                Check(matches(tail[0],0xff3b0000u)&&matches(tail[1],0xff00ffffu),"two sub-block-size mip levels are sampled, including the 1x1 tail");
                std::printf("bc3_srgb_mips=%08x,%08x,%08x,%08x\n",high[0],high[1],tail[0],tail[1]);
                context->UpdateSubresource(tex.Get(),3,nullptr,&red,4,0);
                Check(std::get<2>(render())==std::array{red,red},"a tail mip write revokes the whole source identity");
                std::printf("PASS MI raster mode=%ls route=%ls frames=4 pid=%lu\n",mode.c_str(),route.c_str(),GetCurrentProcessId());
                DestroyWindow(hwnd);return 0;
            }
            const auto pump=[&](std::uint32_t expected){
                std::array<std::uint32_t,2> pixels{};
                for(unsigned frame=0;frame<180;++frame){
                    pixels=std::get<2>(render());
                    if(pixels.front()==expected)return;
                    Hr(chain->Present(0,0)); Sleep(3);
                }
                inspect();std::fprintf(stderr,"loaded pixel=%08x expected=%08x MI=%s\n",pixels.front(),expected,capture.message);
                Check(false,"streamed physical pixel never appeared");
            };
            if(texturePriority){
                // An unmodified shader must use the pending replacement first. The MI shader below
                // then tests the same slot with a different SRV and with the exact original SRV.
                const auto passThrough=Compile("Texture2D<float4> image:register(t0);"
                    "float4 main(float4 p:SV_Position):SV_Target{return image.Load(int3(0,0,p.x>=64?1:0));}","ps_5_0");
                Check(ShaderHash(passThrough.Get())!=ShaderHash(psCode.Get()),"stream warmup bypasses the MI shader rule");
                ComPtr<ID3D11PixelShader> ordinary;
                Hr(device->CreatePixelShader(passThrough->GetBufferPointer(),passThrough->GetBufferSize(),nullptr,&ordinary));
                const auto ordinaryPixels=[&]{
                    return std::get<2>(render(nullptr,D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST,nullptr,nullptr,false,ordinary.Get()));
                };
                const auto expected=miniPackage?0x00010101u:0xffff00ffu;
                const auto originalPixels=ordinaryPixels();
                Check(originalPixels[0]==originalPixels[1]&&originalPixels[0]!=expected,"cold stream preserves the original sampled pixel");
                auto ready=originalPixels;
                const auto until=GetTickCount64()+8000;
                do{
                    Hr(chain->Present(0,0));Sleep(3);
                    ready=ordinaryPixels();evidence();
                }while(!result.draws&&GetTickCount64()<until);
                Check(ready==std::array{expected,expected}&&result.mappings==(miniPackage?373u:1u)&&
                    result.reads==1&&result.ready==1&&result.draws,"the selected pack serves a visible texture before MI claims the slot");
                bool overridden=false;
                // The shader's first draw may only witness a pipeline for Present to prepare.
                for(unsigned frame=0;frame<180;++frame){
                    const auto streamDraws=result.draws;
                    const auto [before,after,pixels]=render();
                    evidence();
                    if(after.miScene!=before.miScene){
                        Check(after.miScene-before.miScene==2,"MI submits both explicit subdraws");
                        if(pixels!=std::array{0xff00ff00u,originalPixels[1]})
                            std::fprintf(stderr,"MI pixels=%08x,%08x expected=%08x,%08x\n",pixels[0],pixels[1],0xff00ff00u,originalPixels[1]);
                        Check(pixels==std::array{0xff00ff00u,originalPixels[1]},
                            "explicit MI material and explicit restoration of the original both beat a resident texture pack");
                        Check(result.draws==streamDraws,"MI drew without applying the competing texture pack");
                        overridden=true;
                        break;
                    }
                    Hr(chain->Present(0,0));Sleep(3);
                }
                inspect();
                if(!overridden)std::fprintf(stderr,"MI pipeline admission: %s\n",capture.message);
                Check(overridden&&capture.executed!=0,"the package executed over the ready stream");
                Check(ordinaryPixels()==ready,"the next ordinary draw resumes the ready texture pack");
                std::printf("ready_stream=%08x original=%08x mappings=%u reads=%llu\n",ready[0],originalPixels[0],result.mappings,result.reads);
            } else {
                Check(std::get<2>(render()).front()==red,"first draw uses original while worker has not produced a texture");
                const auto expected=mode==L"texture-stream-order"?0xffffff00u:0xffff00ffu;
                pump(expected);
                evidence();Check(result.reads==1&&result.ready==1&&result.draws,"one visible identity produces one load and a real draw");
                context->DrawIndexed(6,0,0);
                context->CopyResource(staging.Get(),target.Get());
                D3D11_MAPPED_SUBRESOURCE mapped{}; Hr(context->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped));
                std::uint32_t pixel=0;
                std::memcpy(&pixel,static_cast<const unsigned char*>(mapped.pData)+32*mapped.RowPitch+16*4,4);
                context->Unmap(staging.Get(),0);
                Check(pixel==expected,"persistent binding reuses ready texture on a draw without rebinding");
                context->UpdateSubresource(tex.Get(),0,nullptr,&red,4,0);
                Check(std::get<2>(render()).front()==red,"covered source write revokes the replacement before the next draw");
            }
            std::printf("PASS MI raster mode=%ls route=%ls frames=4 pid=%lu\n",mode.c_str(),route.c_str(),GetCurrentProcessId());
            DestroyWindow(hwnd);return 0;
        }
        if(!disabled&&!startupCommandList){
            const auto waitForPlan=GetTickCount64()+(mode==L"vodyanitsa-package-pair" ? 30000 : 6000);
            for(;;){
                inspect();
                if(!std::strstr(capture.message,"Preparing MOD package on worker"))break;
                Check(GetTickCount64()<waitForPlan,"timed out waiting for prepared package");
                Sleep(2);Hr(chain->Present(0,0));
            }
        }
        if (privateTargets) {
            D3D11_TEXTURE2D_DESC colorDesc{};
            target->GetDesc(&colorDesc);
            ComPtr<ID3D11Texture2D> alternateColor;
            ComPtr<ID3D11RenderTargetView> alternateView;
            Hr(device->CreateTexture2D(&colorDesc,nullptr,&alternateColor));
            Hr(device->CreateRenderTargetView(alternateColor.Get(),nullptr,&alternateView));
            colorDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
            ComPtr<ID3D11Texture2D> srgbColor;
            ComPtr<ID3D11RenderTargetView> srgbView;
            Hr(device->CreateTexture2D(&colorDesc,nullptr,&srgbColor));
            Hr(device->CreateRenderTargetView(srgbColor.Get(),nullptr,&srgbView));
            D3D11_TEXTURE2D_DESC depthDesc{};
            depthDesc.Width=depthDesc.Height=extent;
            depthDesc.MipLevels=depthDesc.ArraySize=depthDesc.SampleDesc.Count=1;
            depthDesc.Format=depthRecopy?DXGI_FORMAT_R32G8X24_TYPELESS:DXGI_FORMAT_R32_TYPELESS;
            depthDesc.BindFlags=D3D11_BIND_DEPTH_STENCIL|D3D11_BIND_SHADER_RESOURCE;
            ComPtr<ID3D11Texture2D> depth;
            ComPtr<ID3D11DepthStencilView> depthView;
            Hr(device->CreateTexture2D(&depthDesc,nullptr,&depth));
            D3D11_DEPTH_STENCIL_VIEW_DESC depthViewDesc{};
            depthViewDesc.Format=depthRecopy?DXGI_FORMAT_D32_FLOAT_S8X24_UINT:DXGI_FORMAT_D32_FLOAT;
            depthViewDesc.ViewDimension=D3D11_DSV_DIMENSION_TEXTURE2D;
            Hr(device->CreateDepthStencilView(depth.Get(),&depthViewDesc,&depthView));
            ComPtr<ID3D11DepthStencilView> rotatedDepthView;
            if (depthRecopy) {
                ComPtr<ID3D11Texture2D> rotatedDepth;
                Hr(device->CreateTexture2D(&depthDesc,nullptr,&rotatedDepth));
                Hr(device->CreateDepthStencilView(rotatedDepth.Get(),&depthViewDesc,&rotatedDepthView));
            }
            ComPtr<ID3D11DepthStencilState> depthTest;
            D3D11_DEPTH_STENCIL_DESC depthTestDesc{};
            depthTestDesc.DepthEnable=TRUE;
            depthTestDesc.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ALL;
            depthTestDesc.DepthFunc=D3D11_COMPARISON_GREATER;
            Hr(device->CreateDepthStencilState(&depthTestDesc,&depthTest));
            D3D11_SAMPLER_DESC samplerDesc{};
            samplerDesc.Filter=D3D11_FILTER_MIN_MAG_MIP_POINT;
            samplerDesc.AddressU=samplerDesc.AddressV=samplerDesc.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
            samplerDesc.ComparisonFunc=D3D11_COMPARISON_NEVER;
            samplerDesc.MaxLOD=D3D11_FLOAT32_MAX;
            ComPtr<ID3D11SamplerState> sampler;
            Hr(device->CreateSamplerState(&samplerDesc,&sampler));
            const D3D11_VIEWPORT viewport{0,0,float(extent),float(extent),0,1};
            context->RSSetViewports(1,&viewport);
            context->RSSetState(rs.Get());
            context->OMSetDepthStencilState(depthTest.Get(),0);
            context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            context->IASetInputLayout(layout.Get());
            const UINT stride=sizeof(Vertex),offset=0;
            auto* vertices=vb.Get();
            context->IASetVertexBuffers(0,1,&vertices,&stride,&offset);
            context->IASetIndexBuffer(ib.Get(),DXGI_FORMAT_R16_UINT,0);
            context->VSSetShader(vs.Get(),nullptr,0);
            context->PSSetShader(ps.Get(),nullptr,0);
            auto* texture=srv.Get();
            context->PSSetShaderResources(0,1,&texture);
            auto* sample=sampler.Get();
            context->PSSetSamplers(0,1,&sample);
            unsigned verified=0;
            for (unsigned frame=0;frame<32&&verified<4;++frame) {
                const bool differentDescription=verified==(depthRecopy?1u:2u);
                auto* output=differentDescription?srgbView.Get():rtv.Get();
                auto* sceneDepth=depthRecopy&&differentDescription?rotatedDepthView.Get():depthView.Get();
                context->OMSetRenderTargets(1,&output,sceneDepth);
                context->ClearDepthStencilView(sceneDepth,D3D11_CLEAR_DEPTH,0.25f,0);
                const auto before=snapshot();
                context->DrawIndexed(6,0,0);
                const auto first=snapshot();
                const bool replaced=first.miScene==before.miScene+1;
                if (verified&&!replaced) {
                    inspect();
                    std::printf("first private draw frame=%u scene=%llu replaced=%llu matched=%llu executed=%llu busy=%llu lastExecution=%u lastPrepare=%u status=%s\n",
                        frame,first.scene-before.scene,first.miScene-before.miScene,capture.matched,capture.executed,
                        capture.busy,capture.lastExecution,capture.lastPrepare,capture.message);
                }
                const bool drawBothHalves=verified==(depthRecopy?0u:1u)&&replaced;
                if (depthRecopy&&drawBothHalves) {
                    const auto limit=gimi::DepthCopyCapacity+1;
                    for (unsigned copy=1;copy<limit;++copy) {
                        const float depthValue=copy==1||copy+1==limit?0.875f:0.25f;
                        context->ClearDepthStencilView(sceneDepth,D3D11_CLEAR_DEPTH,depthValue,0);
                        const auto probe=snapshot();
                        context->DrawIndexed(6,0,0);
                        if (snapshot().miScene!=probe.miScene+1) {
                            inspect();
                            std::printf("depth recopy=%u lastExecution=%u lastPrepare=%u\n",copy+1,capture.lastExecution,capture.lastPrepare);
                            Check(false,"repeated copies to the same depth alias do not fall back before Present");
                        }
                    }
                    std::printf("depth copies in one source frame=%u\n",limit);
                } else if (drawBothHalves) {
                    auto* alternate=alternateView.Get();
                    context->OMSetRenderTargets(1,&alternate,depthView.Get());
                    context->DrawIndexed(6,0,0);
                    inspect();
                    std::printf("second private draw lastExecution=%u lastPrepare=%u\n",capture.lastExecution,capture.lastPrepare);
                    Check(snapshot().miScene==before.miScene+2,"a first-seen view with an equal description accepts the second draw before Present");
                }
                ComPtr<ID3D11Texture2D> backbuffer;
                Hr(chain->GetBuffer(0,IID_PPV_ARGS(&backbuffer)));
                ComPtr<ID3D11RenderTargetView> backbufferView;
                Hr(device->CreateRenderTargetView(backbuffer.Get(),nullptr,&backbufferView));
                constexpr float clear[4]{0,0,1,1};
                context->ClearRenderTargetView(backbufferView.Get(),clear);
                const auto presentResult=chain->Present(0,0);
                Hr(presentResult);
                inspect();
                if (!replaced&&verified==0) continue;
                std::printf("private targets frame=%u present=%08lX status=%s\n",
                    frame,static_cast<unsigned long>(presentResult),capture.message);
                Check(replaced,"MI replacement survives the previous frame's overlay and clear");
                Check(!std::strstr(capture.message,"Native overlay ordered OM/PS/viewport action unavailable"),
                    "the first native overlay must accept its initialized private inputs");
                D3D11_TEXTURE2D_DESC readDesc{};
                backbuffer->GetDesc(&readDesc);
                readDesc.Usage=D3D11_USAGE_STAGING;
                readDesc.BindFlags=readDesc.MiscFlags=0;
                readDesc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
                ComPtr<ID3D11Texture2D> readback;
                Hr(device->CreateTexture2D(&readDesc,nullptr,&readback));
                context->CopyResource(readback.Get(),backbuffer.Get());
                D3D11_MAPPED_SUBRESOURCE mapped{};
                Hr(context->Map(readback.Get(),0,D3D11_MAP_READ,0,&mapped));
                const auto* row=static_cast<const unsigned char*>(mapped.pData)+(readDesc.Height/2)*mapped.RowPitch;
                std::uint32_t left=0,right=0;
                std::memcpy(&left,row+(readDesc.Width/4)*4,sizeof(left));
                std::memcpy(&right,row+(readDesc.Width*3/4)*4,sizeof(right));
                context->Unmap(readback.Get(),0);
                std::printf("overlay pixels=%08X/%08X\n",left,right);
                if (depthRecopy&&drawBothHalves)
                    Check(left==0x00ff0000u&&right==0x00ff0000u,
                        "the native overlay reads the last depth overwrite and changes alpha on both rendered halves");
                else {
                    Check((left&0x00ffffffu)==0x00807f00u||(left&0x00ffffffu)==0x007f8000u,
                        "private MRT color/mask/depth compose the first and subsequent frame pixels");
                    Check(right==(drawBothHalves?left:0xffff0000u),
                        "repeated copy_desc preserves earlier writes and POST clears them for the next frame");
                }
                ++verified;
            }
            Check(verified==4,"four replacement frames must survive native Present");
            std::printf("PASS MI raster mode=%ls route=%ls frames=%u pid=%lu\n",mode.c_str(),route.c_str(),verified,GetCurrentProcessId());
            DestroyWindow(hwnd);return 0;
        }
        if (packageVisibility) {
            auto staleVertices=gameVertices;
            staleVertices.back().y=2;
            const auto unusedVertex=buffer(staleVertices.data(),sizeof(staleVertices),D3D11_BIND_VERTEX_BUFFER);
            const auto targetIndex=buffer(visibilityIndices.data(),sizeof(visibilityIndices),D3D11_BIND_INDEX_BUFFER);
            const auto solidView=[&](std::uint32_t rgba) {
                const D3D11_SUBRESOURCE_DATA data{&rgba,4,0};
                ComPtr<ID3D11Texture2D> texture;
                ComPtr<ID3D11ShaderResourceView> view;
                Hr(device->CreateTexture2D(&inputDesc,&data,&texture));
                Hr(device->CreateShaderResourceView(texture.Get(),nullptr,&view));
                return view;
            };
            constexpr std::uint32_t background=0xff00ffaa;
            const auto backgroundView=solidView(background);
            const auto unusedPixel=solidView(0xffff0000);
            const auto auxiliaryCode=Compile("Texture2D<float4> aux:register(t2);"
                "float4 main():SV_Target{return aux.Load(int3(0,0,0));}","ps_5_0");
            ComPtr<ID3D11PixelShader> auxiliaryShader;
            Hr(device->CreatePixelShader(auxiliaryCode->GetBufferPointer(),auxiliaryCode->GetBufferSize(),nullptr,&auxiliaryShader));
            const auto setLeftovers=[&](bool vertex, bool pixel) {
                auto* vertexBinding=vertex?unusedVertex.Get():nullptr;
                auto* pixelBinding=pixel?unusedPixel.Get():nullptr;
                constexpr UINT stride=sizeof(Vertex),offset=0;
                context->IASetVertexBuffers(2,1,&vertexBinding,&stride,&offset);
                context->PSSetShaderResources(2,1,&pixelBinding);
            };
            const auto draw=[&](ID3D11ShaderResourceView* image, ID3D11Buffer* index=nullptr,
                                ID3D11PixelShader* shader=nullptr, UINT firstIndex=0) {
                return render(image,D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST,nullptr,index,false,shader,0,
                              VodyanitsaParts[6],nullptr,firstIndex);
            };
            const auto expect=[&](const auto& sample, std::uint32_t color, std::uint64_t draws, const char* label) {
                const auto& [before,after,pixels]=sample;
                std::printf("visibility %s pixels=%08X/%08X draws=%llu mi=%llu\n",label,pixels[0],pixels[1],
                    after.scene-before.scene,after.miScene-before.miScene);
                return pixels==std::array{color,color} && after.scene-before.scene==draws;
            };
            bool ready=false;
            for (unsigned frame=0;frame<32&&!ready;++frame) {
                ready=expect(draw(srv.Get(),targetIndex.Get()),0xff00ff00,1,"target-replacement-warmup");
                if (ready && (beforeCapture || afterCapture)) {
                    SYSTEMTIME sampleTime{};
                    GetLocalTime(&sampleTime);
                    std::printf("creation-window first-replacement local=%02u:%02u:%02u.%03u\n",
                        unsigned(sampleTime.wHour),unsigned(sampleTime.wMinute),unsigned(sampleTime.wSecond),unsigned(sampleTime.wMilliseconds));
                }
                Hr(chain->Present(0,0));
            }
            Check(ready,"package target mesh never replaced");
            if (startupWrittenVertex) {
                const auto written=render(srv.Get(),D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST,startupWrittenVertex.Get(),targetIndex.Get());
                expect(written,0xff00ff00,1,"startup-written-default");
            }
            if (bundledMi) {
                for (unsigned frame=0;frame<4;++frame) {
                    Check(expect(draw(srv.Get(),targetIndex.Get()),0xff00ff00,1,"bundled-target"),"bundled core lost the Mod replacement");
                    Check(expect(draw(backgroundView.Get()),background,1,"bundled-original"),"bundled core altered an unrelated draw");
                    Hr(chain->Present(0,0));
                }
                std::printf("PASS MI raster mode=%ls route=%ls frames=4 pid=%lu\n",mode.c_str(),route.c_str(),GetCurrentProcessId());
                DestroyWindow(hwnd);return 0;
            }
            setLeftovers(false,true);
            ready=false;
            for (unsigned frame=0;frame<32&&!ready;++frame) {
                ready=expect(draw(backgroundView.Get(),nullptr,auxiliaryShader.Get()),0,0,"live-pixel-slot-warmup");
                Hr(chain->Present(0,0));
            }
            Check(ready,"legitimate exact hide in a used pixel slot never executed");
            setLeftovers(false,false);
            ready=false;
            for (unsigned frame=0;frame<32&&!ready;++frame) {
                ready=expect(draw(srv.Get(),targetIndex.Get(),nullptr,6),0,0,"target-hidden-range-warmup");
                Hr(chain->Present(0,0));
            }
            Check(ready,"legitimate hide on the second target index range never executed");
            for (unsigned frame=0;frame<4;++frame) {
                setLeftovers(false,false);
                Check(expect(draw(backgroundView.Get()),background,1,"unrelated-clear"),"ordinary draw must be visible");
                setLeftovers(true,false);
                const bool keptWithVertex=expect(draw(backgroundView.Get()),background,1,"unrelated-unused-vb");
                setLeftovers(false,true);
                const bool keptWithTexture=expect(draw(backgroundView.Get()),background,1,"unrelated-unused-ps");
                setLeftovers(true,true);
                const bool keptWithMatch=expect(draw(srv.Get()),0xff0000ff,1,"matched-material-unused-slots");
                const bool replaced=expect(draw(srv.Get(),targetIndex.Get()),0xff00ff00,1,"target-replacement");
                const bool hidden=expect(draw(srv.Get(),targetIndex.Get(),nullptr,6),0,0,"target-hidden-range");
                Check(keptWithVertex&&keptWithTexture&&keptWithMatch,"unused bindings hid an unrelated mesh");
                Check(replaced&&hidden,"valid package replacement and hide must remain active");
                Hr(chain->Present(0,0));
            }
            if (admissionTiming) {
                const auto code=Compile("Texture2D<float4> images[6]:register(t0);"
                    "float4 main():SV_Target{float4 sum=0;[unroll]for(uint i=0;i<6;i++)sum+=images[i].Load(int3(0,0,0));return sum/6;}",
                    "ps_5_0");
                ComPtr<ID3D11PixelShader> shader;
                Hr(device->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&shader));
                std::array<ComPtr<ID3D11ShaderResourceView>,6> images;
                std::array<ID3D11ShaderResourceView*,6> views{};
                for (unsigned slot=0;slot<views.size();++slot) {
                    images[slot]=solidView(background+slot);
                    views[slot]=images[slot].Get();
                }
                draw(backgroundView.Get(),nullptr,shader.Get());
                context->PSSetShaderResources(0,UINT(views.size()),views.data());
                // Native and MI use the same untargeted triangle, state and bindings.
                constexpr UINT draws=4096;
                std::array<double,11> samples{};
                const D3D11_QUERY_DESC fenceDesc{D3D11_QUERY_EVENT,0};
                ComPtr<ID3D11Query> fence;
                Hr(device->CreateQuery(&fenceDesc,&fence));
                const auto first=snapshot();
                for (auto& sample:samples) {
                    const auto begin=std::chrono::steady_clock::now();
                    for (UINT n=0;n<draws;++n) context->DrawIndexed(6,0,0);
                    sample=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-begin).count()/draws;
                    context->End(fence.Get());
                    context->Flush();
                    const auto limit=GetTickCount64()+5000;
                    HRESULT poll;
                    while ((poll=context->GetData(fence.Get(),nullptr,0,D3D11_ASYNC_GETDATA_DONOTFLUSH))==S_FALSE &&
                           GetTickCount64()<limit) Sleep(0);
                    Check(poll==S_OK,"benchmark draw batch must finish");
                }
                const auto last=snapshot();
                Check(last.scene-first.scene==draws*samples.size()&&last.miScene==first.miScene,"admission benchmark must preserve every original draw");
                std::printf("MI admission ns/draw:");
                for (const auto sample:samples) std::printf(" %.1f",sample);
                std::puts("");
            }
            std::printf("PASS MI raster mode=%ls route=%ls frames=4 pid=%lu\n",mode.c_str(),route.c_str(),GetCurrentProcessId());
            DestroyWindow(hwnd);return 0;
        }
        if(skinning) {
            ComPtr<ID3D11VertexShader> positionOnly;
            if(tbufferSkinning) {
                const auto code=Compile("float4 main(float2 p:POSITION,float2 aux:POSITION1):SV_Position{return float4(p,0,1);}","vs_4_0");
                Hr(device->CreateVertexShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&positionOnly));
            }
            const auto renderPart=[&](ID3D11Buffer* stream,ID3D11Buffer* index,ID3D11ShaderResourceView* image,
                                      ID3D11Buffer* auxiliaryStream=nullptr,bool usesAuxiliary=true) {
                ID3D11Buffer* none=nullptr; constexpr UINT zero=0;
                context->IASetVertexBuffers(1,1,&none,&zero,&zero);
                const auto [before,after,pixels]=render(image,D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST,
                    stream,index,image!=nullptr,nullptr,40,VodyanitsaParts[7],auxiliaryStream,0,
                    usesAuxiliary?nullptr:positionOnly.Get());
                return std::pair{after.miScene-before.miScene,pixels};
            };
            RunVodyanitsaSkinning(device.Get(),context.Get(),chain.Get(),Compile,renderPart,snapshot,inspect,capture,
                tbufferSkinning,skinningMotion,earlySkinningOutput.Get(),skinningDefaultWrite,writerTransition,singleInstanceWriter,writerDomain);
            std::printf("PASS MI raster mode=%ls route=%ls frames=%u pid=%lu\n",mode.c_str(),route.c_str(),
                skinningDefaultWrite==VodyanitsaDefaultWrite::None?4u:1u,GetCurrentProcessId());
            DestroyWindow(hwnd);return 0;
        }
        if(outfit) {
            struct PartInputs {
                ComPtr<ID3D11Buffer> vertex, originalIndex, differentIndex, shippedIndex;
                ComPtr<ID3D11ShaderResourceView> shippedDiffuse;
                std::vector<Vertex> projected;
                std::vector<std::uint16_t> gameIndices;
                std::vector<std::uint32_t> shipped;
            };
            constexpr auto topology=D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
            const auto loadPart=[&](std::string_view prefix,const VodyanitsaPart& part) {
            const auto stem=std::string(prefix)+part.material;
            const auto mesh=std::string(prefix)+part.mesh+"Position.buf";
            const auto vertices=ReadVodyanitsaAsset<std::array<float,10>>(mesh.c_str(),part.vertices);
            PartInputs result;
            result.shipped=ReadVodyanitsaAsset<std::uint32_t>((stem+".ib").c_str(),part.indexCount);
            const auto& shipped=result.shipped;
            auto& projected=result.projected;
            projected.reserve(vertices.size());
            for(const auto& pos:vertices) projected.push_back({pos[0],pos[1]});
            float left=INFINITY,bottom=INFINITY,right=-INFINITY,top=-INFINITY;
            for (auto i:shipped) {
                Check(i<projected.size(),"shipped index fits original mesh");
                left=(std::min)(left,projected[i].x); right=(std::max)(right,projected[i].x);
                bottom=(std::min)(bottom,projected[i].y); top=(std::max)(top,projected[i].y);
            }
            const float width=right-left,height=top-bottom;
            Check(width>0&&height>0,"original mesh vertex projection is nonempty");
            for(auto& p:projected) p={1.8f*(p.x-left)/width-.9f,1.8f*(p.y-bottom)/height-.9f};
            if (!srmiMesh) {
                if(std::string_view(part.material)=="EyeA")
                    std::fill_n(projected.begin(),6,Vertex{2,2});
                else std::copy(Full.begin(),Full.end(),projected.begin());
            }
            result.vertex=buffer(projected.data(),UINT(projected.size()*sizeof(Vertex)),D3D11_BIND_VERTEX_BUFFER);
            result.shippedIndex=buffer(shipped.data(),UINT(shipped.size()*sizeof(std::uint32_t)),D3D11_BIND_INDEX_BUFFER);
            result.shippedDiffuse=VodyanitsaReference(device.Get(),(stem+"Diffuse.dds").c_str());
            result.gameIndices.resize(part.first+12);
            auto& gameIndices=result.gameIndices;
            auto* key=part.first ? gameIndices.data() : gameIndices.data()+10;
            std::memcpy(key,&part.fixtureKey,sizeof(part.fixtureKey));
            std::copy_n(indices.begin(),6,gameIndices.begin()+part.first);
            const auto makeIndex=[&]{return buffer(gameIndices.data(),UINT(gameIndices.size()*sizeof(std::uint16_t)),D3D11_BIND_INDEX_BUFFER);};
            result.originalIndex=makeIndex();
            *key^=1;result.differentIndex=makeIndex();*key^=1;
            return result;
            };
            const auto drawCountFor=[](const VodyanitsaPart& part) {
                return static_cast<unsigned>(std::count_if(part.draws.begin(),part.draws.end(),[](auto draw){return draw.first!=0;}));
            };
            const auto referencePixels=[&](const PartInputs& inputs,const VodyanitsaPart& part) {
                const auto [before,after,pixels]=render(inputs.shippedDiffuse.Get(),topology,inputs.vertex.Get(),
                    inputs.shippedIndex.Get(),true,nullptr,0,part);
                const auto drawCount=drawCountFor(part);
                Check(after.scene-before.scene==drawCount&&after.miScene==before.miScene&&((pixels[1]>0)==(drawCount>0)),
                    "direct shipped mesh/texture produces the expected draw count and coverage");
                return pixels;
            };
            if(packagePair || srmiMesh) {
                constexpr std::array parts{VodyanitsaParts[6],
                    VodyanitsaPart{"Body","BodyA",94116,0,17775,0x47da6413,{{{17775,0},{}}}},
                    VodyanitsaPart{"Hair","HairA",3903,0,15600,0xc458e118,{{{15600,0},{}}}}};
                constexpr std::array srmiParts{
                    VodyanitsaPart{"Hair","HairA",5103,0,20274,0x0486ef4b,{{{20274,0},{}}}},
                    VodyanitsaPart{"Face","FaceB",4285,1188,14478,0x654be684,{{{14478,0},{}}}},
                    VodyanitsaPart{"Body","BodyA",207504,0,9060,0x7eb4d6f4,{{{7248,0},{}}}}};
                const auto& selected=srmiMesh?srmiParts:parts;
                std::array<ComPtr<ID3D11ShaderResourceView>,3> originalDiffuse;
                if (srmiMesh) {
                    constexpr std::array<std::uint32_t,3> fixturePixels{0x9ed30b8c,0xf6c62b9e,0xd9a4788b};
                    for (size_t index=0;index<fixturePixels.size();++index) {
                        const std::array<std::uint32_t,4> pixels{fixturePixels[index],red,red,red};
                        const D3D11_SUBRESOURCE_DATA data{pixels.data(),8,0}; ComPtr<ID3D11Texture2D> material;
                        Hr(device->CreateTexture2D(&inputDesc,&data,&material)); Hr(device->CreateShaderResourceView(material.Get(),nullptr,&originalDiffuse[index]));
                    }
                }
                const std::array inputs{loadPart(srmiMesh?"reference":"Vodyanitsa",selected[0]),loadPart(srmiMesh?"reference":"Odette",selected[1]),loadPart(srmiMesh?"reference":"Odette",selected[2])};
                const std::array wanted{referencePixels(inputs[0],selected[0]),referencePixels(inputs[1],selected[1]),
                    referencePixels(inputs[2],selected[2])};
                Check(wanted[0]!=wanted[1]&&wanted[0]!=wanted[2]&&wanted[1]!=wanted[2],
                    "Both packages and the second package's parts must produce distinct reference pixels");
                std::uint32_t background=2166136261u;
                for(UINT pixel=0;pixel<extent*extent;++pixel) background=(background^0xff0000ffu)*16777619u;
                std::array<std::array<std::uint32_t,2>,3> unmodified;
                unmodified.fill({background,extent*extent});
                if (srmiMesh) {
                    constexpr std::array<UINT,6> directIndices{0,1,2,3,4,5};
                    const auto direct=buffer(directIndices.data(),sizeof(directIndices),D3D11_BIND_INDEX_BUFFER);
                    for(size_t index=0;index<selected.size();++index) {
                        auto originalPart=selected[index]; originalPart.draws={{{6,0},{}}};
                        unmodified[index]=std::get<2>(render(nullptr,topology,inputs[index].vertex.Get(),direct.Get(),true,nullptr,0,originalPart));
                        Check(unmodified[index]!=wanted[index],"Unmodified draw and shipped asset reference must be distinguishable");
                    }
                }
                const auto exercise=[&](std::size_t testPart,bool require) {
                    const auto& part=selected[testPart];
                    const auto& input=inputs[testPart];
                    const auto [nativeBefore,nativeAfter,nativePixels]=render(nullptr,topology,input.vertex.Get(),
                        input.differentIndex.Get(),false,nullptr,0,part);
                    const auto [before,after,pixels]=render(originalDiffuse[testPart].Get(),topology,input.vertex.Get(),input.originalIndex.Get(),false,nullptr,0,part);
                    Check(nativeAfter.scene-nativeBefore.scene==1&&nativeAfter.miScene==nativeBefore.miScene&&
                        nativePixels==unmodified[testPart],"Unmatched geometry must equal its independent original draw");
                    const auto& reference=wanted[testPart];
                    const bool passed=after.scene-before.scene==drawCountFor(part)&&after.miScene-before.miScene==drawCountFor(part)&&pixels==reference;
                    std::printf("pair part=%s actual=%08X/%u reference=%08X/%u draws=%llu mi=%llu\n",
                        part.material,pixels[0],pixels[1],reference[0],reference[1],after.scene-before.scene,after.miScene-before.miScene);
                    if(require) Check(passed,"Each selected package must draw its own original assets in this frame");
                    return passed;
                };
                bool ready=false;
                for(unsigned frame=0;frame<16&&!ready;++frame) {
                    ready=true;
                    for(std::size_t part=0;part<parts.size();++part) ready=exercise(part,false)&&ready;
                    Hr(chain->Present(0,0));
                }
                inspect();std::printf("pair status=%s\n",capture.message);
                Check(ready,"The selected geometry sections must render in the same process and source frame");
                if(packagePair && !srmiMesh) {
                    // The shipped final eye highlight is optional and absent in this package.
                    // Exercise the eye geometry independently from its material.
                    const VodyanitsaPart eye{"Eye","EyeA",376,0,1356,0xf69a6c8e,{{{1356,0},{}}}};
                    const auto source=loadPart("Odette",eye);
                    auto code=Compile("float4 main():SV_Target{return float4(0,1,0,1);}","ps_4_0");
                    ComPtr<ID3D11PixelShader> silhouette;
                    Hr(device->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&silhouette));
                    const auto drawEye=[&](ID3D11Buffer* ib,bool direct){
                        return render(nullptr,topology,source.vertex.Get(),ib,direct,silhouette.Get(),0,eye);
                    };
                    const auto expected=std::get<2>(drawEye(source.shippedIndex.Get(),true));
                    const auto originalEye=std::get<2>(drawEye(source.differentIndex.Get(),false));
                    Check(expected!=originalEye,"shipped Odette eye and original draw have distinct silhouettes");
                    bool replaced=false;
                    for(unsigned frame=0;frame<197;++frame){
                        const auto [before,after,pixels]=drawEye(source.originalIndex.Get(),false);
                        replaced=after.miScene==before.miScene+1 && pixels==expected;
                        if(frame>=10)Check(replaced,"Odette eye retains its own index stream after switch");
                        Hr(chain->Present(0,0));
                    }
                    std::printf("Odette eye: 187 consecutive replacements, silhouette=%08X/%u\n",expected[0],expected[1]);
                }
                if (srmiMesh) {
                    // Three distinct pixel shaders reading the same authentic material.
                    // The extra condition is outside this fixture's viewport.
                    std::array<ComPtr<ID3D11PixelShader>,3> cold;
                    for (size_t i=0;i<cold.size();++i) {
                        const auto text=std::string("Texture2D<float4> image:register(t1);float4 main(float4 p:SV_Position):SV_Target{uint w,h;image.GetDimensions(w,h);if(p.x>")+
                            std::to_string(1000+i)+")discard;return float4(image.Load(int3(int2(p.xy)*int2(w,h)/64,0)).rgb,1);}";
                        const auto code=Compile(text.c_str(),"ps_5_0");
                        Hr(device->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&cold[i]));
                    }
                    unsigned rounds=0;
                    for (;rounds<8;++rounds) {
                        bool complete=true;
                        for (size_t i=0;i<cold.size();++i) {
                            const auto [before,after,pixels]=render(originalDiffuse[i].Get(),topology,inputs[i].vertex.Get(),
                                inputs[i].originalIndex.Get(),false,cold[i].Get(),0,selected[i]);
                            complete &= after.miScene-before.miScene==drawCountFor(selected[i]) && pixels==wanted[i];
                        }
                        if (complete) break;
                        Hr(chain->Present(0,0));
                    }
                    std::printf("SRMI three cold pipelines ready after %u Presents\n",rounds);
                    Check(rounds>0 && rounds<8,"distinct cold part pipelines must converge to reference pixels");
                    const auto& body=selected[2];
                    const auto& assets=inputs[2];
                    const auto uvCode=Compile(
                        "struct Output{float4 position:SV_Position;float2 uv:TEXCOORD0;};"
                        "Output main(float2 position:POSITION,float2 uv:TEXCOORD0){"
                        "Output value;value.position=float4(position,0,1);value.uv=uv;return value;}", "vs_5_0");
                    const auto diffuseSource=Compile(
                        "Texture2D<float4> diffuse:register(t2);"
                        "float4 main(float2 uv:TEXCOORD0):SV_Target{uint width,height;diffuse.GetDimensions(width,height);"
                        "return float4(diffuse.Load(int3(int2(frac(uv)*float2(width,height)),0)).rgb,1);}", "ps_5_0");
                    // Star Rail's shader binaries commonly omit the RDEF resource table.
                    ComPtr<ID3DBlob> diffuseCode;
                    Hr(D3DStripShader(diffuseSource->GetBufferPointer(),diffuseSource->GetBufferSize(),
                        D3DCOMPILER_STRIP_REFLECTION_DATA,&diffuseCode));
                    ComPtr<ID3D11VertexShader> uvVs;
                    ComPtr<ID3D11PixelShader> diffusePs;
                    ComPtr<ID3D11InputLayout> uvLayout;
                    Hr(device->CreateVertexShader(uvCode->GetBufferPointer(),uvCode->GetBufferSize(),nullptr,&uvVs));
                    Hr(device->CreatePixelShader(diffuseCode->GetBufferPointer(),diffuseCode->GetBufferSize(),nullptr,&diffusePs));
                    const D3D11_INPUT_ELEMENT_DESC uvElements[]{element,
                        {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,1,4,D3D11_INPUT_PER_VERTEX_DATA,0}};
                    Hr(device->CreateInputLayout(uvElements,UINT(std::size(uvElements)),uvCode->GetBufferPointer(),uvCode->GetBufferSize(),&uvLayout));
                    const auto coords=ReadVodyanitsaAsset<std::array<UINT,7>>("referenceBodyTexcoord.buf",body.vertices);
                    const auto modUv=buffer(coords.data(),UINT(coords.size()*sizeof(coords.front())),D3D11_BIND_VERTEX_BUFFER);
                    constexpr std::array<UINT,7*6> gameCoords{0xbfb41bfd};
                    const auto gameUv=buffer(gameCoords.data(),sizeof(gameCoords),D3D11_BIND_VERTEX_BUFFER);
                    gimi::runtime::CaptureDiagnostics uvIdentity;
                    Check(read(device.Get(),nullptr,gameUv.Get(),&uvIdentity)&&uvIdentity.bufferKnown&&uvIdentity.bufferHash==0x5ab3bd2b,
                          "fixture vb1 has the BodyTexcoord identity");
                    const auto exerciseUv=[&](ID3D11ShaderResourceView* image,ID3D11Buffer* index,ID3D11Buffer* uv,bool reference) {
                        const auto [before,after,pixels]=render(image,topology,assets.vertex.Get(),index,reference,
                              diffusePs.Get(),/*strideOverride=*/0,body,uv,0,uvVs.Get(),uvLayout.Get());
                        return std::pair{after.miScene-before.miScene,pixels};
                    };
                    const auto [referenceDraws,expected]=exerciseUv(assets.shippedDiffuse.Get(),assets.shippedIndex.Get(),modUv.Get(),true);
                    const auto [missDraws,expectedMiss]=exerciseUv(srv.Get(),assets.shippedIndex.Get(),modUv.Get(),true);
                    Check(!referenceDraws&&!missDraws&&expected[1]&&expectedMiss[1]&&expected!=expectedMiss,
                          "independent Body A draws distinguish shipped and original UV-sampled materials");
                    // Body A's track_texture_updates=0 hash includes the DEFAULT descriptor.
                    const std::array<UINT,4> creation{0x96c348b6u,red,red,red};
                    const std::array<UINT,4> typelessCreation{0x549c7324u,red,red,red};
                    const std::array<UINT,4> uploaded{0xffff0000u,0xffff0000u,0xffff0000u,0xffff0000u};
                    const D3D11_SUBRESOURCE_DATA streamedData{creation.data(),8,0};
                    const D3D11_SUBRESOURCE_DATA typelessData{typelessCreation.data(),8,0};
                    const auto makeStreamed=[&](DXGI_FORMAT format,const D3D11_SUBRESOURCE_DATA* data) {
                        auto desc=inputDesc;
                        desc.Usage=D3D11_USAGE_DEFAULT;
                        desc.Format=format;
                        const CD3D11_SHADER_RESOURCE_VIEW_DESC sample(D3D11_SRV_DIMENSION_TEXTURE2D,inputDesc.Format,0,1);
                        ComPtr<ID3D11Texture2D> texture;
                        ComPtr<ID3D11ShaderResourceView> view;
                        Hr(device->CreateTexture2D(&desc,data,&texture));
                        Hr(device->CreateShaderResourceView(texture.Get(),&sample,&view));
                        return std::pair{texture,view};
                    };
                    const auto [streamed,streamedView]=makeStreamed(inputDesc.Format,&streamedData);
                    const auto [unknown,unknownView]=makeStreamed(inputDesc.Format,nullptr);
                    const auto [typeless,typelessView]=makeStreamed(DXGI_FORMAT_R8G8B8A8_TYPELESS,&typelessData);
                    bool materialReady=false;
                    for(unsigned frame=0;frame<12&&!materialReady;++frame) {
                        const auto [calls,pixels]=exerciseUv(originalDiffuse[2].Get(),assets.originalIndex.Get(),gameUv.Get(),false);
                        materialReady=calls==1&&pixels==expected;
                        Hr(chain->Present(0,0));
                    }
                    Check(materialReady,"Body A t2 in a stripped PS and vb1 reproduce the package UV-sampled pixels");
                    const auto [liveCalls,live]=exerciseUv(streamedView.Get(),assets.originalIndex.Get(),gameUv.Get(),false);
                    Check(liveCalls==1&&live==expected,"the streaming texture must match before it is written");
                    const auto [typelessCalls,typelessPixels]=exerciseUv(typelessView.Get(),assets.originalIndex.Get(),gameUv.Get(),false);
                    Check(typelessCalls==1&&typelessPixels==expected,"Body A typeless resource with typed SRV must match and use the package UV");
                    context->UpdateSubresource(streamed.Get(),0,nullptr,uploaded.data(),8,0);
                    context->UpdateSubresource(typeless.Get(),0,nullptr,uploaded.data(),8,0);
                    context->CopyResource(unknown.Get(),streamed.Get());
                    const auto [unknownDraws,expectedUnknown]=exerciseUv(unknownView.Get(),assets.shippedIndex.Get(),modUv.Get(),true);
                    Check(!unknownDraws&&expectedUnknown!=expected,"the uploaded texture differs from the shipped reference");
                    for(unsigned frame=0;frame<4;++frame) {
                        const auto [hitCalls,hit]=exerciseUv(originalDiffuse[2].Get(),assets.originalIndex.Get(),gameUv.Get(),false);
                        const auto [missCalls,missPixels]=exerciseUv(srv.Get(),assets.originalIndex.Get(),gameUv.Get(),false);
                        Check(hitCalls==1&&hit==expected&&missCalls==1&&missPixels==expectedMiss,
                              "Body A preserves unmatched t2 and selects the checked package diffuse only on a hash hit");
                        const auto [dirtyCalls,dirty]=exerciseUv(streamedView.Get(),assets.originalIndex.Get(),gameUv.Get(),false);
                        const auto [unknownCalls,unknownPixels]=exerciseUv(unknownView.Get(),assets.originalIndex.Get(),gameUv.Get(),false);
                        const auto [dirtyTypelessCalls,dirtyTypeless]=exerciseUv(typelessView.Get(),assets.originalIndex.Get(),gameUv.Get(),false);
                        std::printf("SRMI Body A updated=%08X/%u unknown=%08X/%u\n",dirty[0],dirty[1],unknownPixels[0],unknownPixels[1]);
                        Check(dirtyCalls==1&&dirty==expected&&unknownCalls==1&&unknownPixels==expectedUnknown,
                              "SRMI retains the original-host creation hash only for the object that had it");
                        Check(dirtyTypelessCalls==1&&dirtyTypeless==expected,
                              "SRMI keeps the typeless texture's original creation hash across writes when track_texture_updates=0");
                        Hr(chain->Present(0,0));
                    }
                    std::printf("SRMI Body A vb1+ps-t2: hit=%08X/%u miss=%08X/%u\n",expected[0],expected[1],expectedMiss[0],expectedMiss[1]);
                    std::printf("SRMI Body A typeless vb1+ps-t2: %08X/%u\n",typelessPixels[0],typelessPixels[1]);
                }
                for(unsigned frame=0;frame<4;++frame) {
                    for(std::size_t part=0;part<parts.size();++part) exercise((frame+part)%parts.size(),true);
                    Hr(chain->Present(0,0));
                }
                std::printf("PASS MI raster mode=%ls route=%ls frames=4 pid=%lu\n",mode.c_str(),route.c_str(),GetCurrentProcessId());
                DestroyWindow(hwnd);return 0;
            }
            const auto parts=fullModel ? std::span<const VodyanitsaPart>(VodyanitsaParts) :
                std::span<const VodyanitsaPart>(VodyanitsaParts+(streamPressure?7:6),streamRange&&!streamPressure?2:1);
            for (const auto& part:parts) {
            const auto inputs=loadPart("Vodyanitsa",part);
            const auto& [vertex,index,other,referenceIB,reference,projected,gameIndices,shipped]=inputs;
            const auto makeVertex=[&]{return buffer(projected.data(),UINT(projected.size()*sizeof(Vertex)),D3D11_BIND_VERTEX_BUFFER);};
            const auto makeIndex=[&]{return buffer(gameIndices.data(),UINT(gameIndices.size()*sizeof(std::uint16_t)),D3D11_BIND_INDEX_BUFFER);};
            const auto wanted=referencePixels(inputs,part);
            const auto drawCount=drawCountFor(part);
            const auto negative=[&](ID3D11Buffer* stream) {
                const auto [before,after,pixels]=render(nullptr,topology,stream,other.Get(),false,nullptr,0,part);
                Check(after.scene-before.scene==1&&after.miScene==before.miScene&&pixels!=wanted,
                    "different index identity must retain the original draw");
            };
            const auto verify=[&](ID3D11Buffer* stream,ID3D11Buffer* binding,ID3D11PixelShader* variant=nullptr) {
                unsigned consecutive=0;
                for(unsigned tick=0;tick<32&&consecutive<2;++tick) {
                    const auto [before,after,pixels]=render(nullptr,topology,stream,binding,false,variant,0,part);
                    inspect();
                    std::printf("outfit part=%s tick=%u hash=%08X covered=%u expected=%08X/%u draws=%llu mi=%llu status=%s\n",
                        part.material,tick,pixels[0],pixels[1],wanted[0],wanted[1],after.scene-before.scene,after.miScene-before.miScene,capture.message);
                    if (consecutive||(drawCount ? after.miScene>before.miScene : after.scene==before.scene)) {
                        Check(after.scene-before.scene==drawCount&&after.miScene-before.miScene==drawCount&&pixels==wanted,
                            "package replacement reproduces the reference mesh and diffuse, or explicit skip");
                        ++consecutive;
                    }
                    Hr(chain->Present(0,0));
                }
                Check(consecutive==2,"automatic package rule did not apply for two consecutive frames");
            };
            if(streamRange) {
                // Use a real pass-through SO producer. The original draw needs
                // only the first six vertices; the shipped F IB reads the tail.
                const D3D11_SO_DECLARATION_ENTRY declaration{0,"SV_Position",0,0,2,0};
                constexpr UINT stride=sizeof(Vertex),zero=0;
                ComPtr<ID3D11GeometryShader> streamShader;
                Hr(device->CreateGeometryShaderWithStreamOutput(vsCode->GetBufferPointer(),vsCode->GetBufferSize(),
                    &declaration,1,&stride,1,D3D11_SO_NO_RASTERIZED_STREAM,nullptr,&streamShader));
                const D3D11_BUFFER_DESC streamDesc{part.vertices*stride,D3D11_USAGE_DEFAULT,
                    D3D11_BIND_STREAM_OUTPUT|D3D11_BIND_VERTEX_BUFFER,0,0,0};
                ComPtr<ID3D11Buffer> skinned;
                Hr(device->CreateBuffer(&streamDesc,nullptr,&skinned));
                const auto produce=[&](UINT count,UINT first=0,UINT streamOffset=0) {
                    auto* source=vertex.Get();auto* destination=skinned.Get();
                    context->OMSetRenderTargets(0,nullptr,nullptr);
                    context->IASetVertexBuffers(0,1,&source,&stride,&zero);
                    context->IASetIndexBuffer(nullptr,DXGI_FORMAT_UNKNOWN,0);
                    context->IASetInputLayout(layout.Get());
                    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
                    context->VSSetShader(vs.Get(),nullptr,0);
                    context->GSSetShader(streamShader.Get(),nullptr,0);
                    context->PSSetShader(nullptr,nullptr,0);
                    context->SOSetTargets(1,&destination,&streamOffset);
                    context->Draw(count,first);
                    context->SOSetTargets(0,nullptr,nullptr);
                    context->GSSetShader(nullptr,nullptr,0);
                };
                produce(part.vertices);
                verify(skinned.Get(),index.Get());
                if (part.draws[1].first) {
                    auto chestOnly=part;
                    chestOnly.draws[0]={};
                    const auto chestPixels=std::get<2>(render(reference.Get(),topology,skinned.Get(),referenceIB.Get(),true,nullptr,0,chestOnly));
                    auto firstOnly=part;
                    firstOnly.draws[1]={};
                    const auto firstPixels=std::get<2>(render(reference.Get(),topology,skinned.Get(),referenceIB.Get(),true,nullptr,0,firstOnly));
                    Check(chestPixels[1]!=0&&wanted!=firstPixels,"second package segment contributes visible chest pixels");
                    const auto firstEnd=shipped.begin()+part.draws[0].second+part.draws[0].first;
                    const auto firstVertices=*std::max_element(shipped.begin()+part.draws[0].second,firstEnd)+1;
                    const auto chestBegin=shipped.begin()+part.draws[1].second;
                    Check(*std::min_element(chestBegin,chestBegin+part.draws[1].first)>=firstVertices,
                        "short SO write covers only the first segment");
                    produce(firstVertices);
                    const auto nativePixels=std::get<2>(render(nullptr,topology,skinned.Get(),other.Get(),false,nullptr,0,part));
                    const auto [shortBefore,shortAfter,shortPixels]=render(nullptr,topology,skinned.Get(),index.Get(),false,nullptr,0,part);
                    Check(shortAfter.scene-shortBefore.scene==1&&shortAfter.miScene==shortBefore.miScene&&shortPixels==nativePixels,
                        "second segment outside the current write must fall back before either replacement draw");
                    produce(part.vertices-firstVertices,firstVertices,UINT(-1));
                    verify(skinned.Get(),index.Get());
                }
                produce(6);
                const auto [originalBefore,originalAfter,originalPixels]=render(nullptr,topology,skinned.Get(),other.Get(),false,nullptr,0,part);
                Check(originalAfter.scene-originalBefore.scene==1&&originalPixels!=wanted,"short SO write still supports the original draw");
                const auto [before,after,pixels]=render(nullptr,topology,skinned.Get(),index.Get(),false,nullptr,0,part);
                Check(after.scene-before.scene==1&&after.miScene==before.miScene&&pixels==originalPixels,
                    "replacement IB consumed the tail left over from an older SO write");
                produce(part.vertices-6,6,UINT(-1));
                verify(skinned.Get(),index.Get());
                constexpr UINT hideOnlyFirstDelta=3;
                if (streamPressure) {
                    const auto cold=snapshot();
                    context->DrawIndexed(3,part.first+hideOnlyFirstDelta,0);
                    const auto pending=snapshot();
                    Check(pending.scene==cold.scene+1 && pending.miScene==cold.miScene,
                          "new game index window takes the native path pending Present preparation");
                    Hr(chain->Present(0,0));
                    const auto warm=snapshot();
                    context->DrawIndexed(3,part.first+hideOnlyFirstDelta,0);
                    const auto hidden=snapshot();
                    Check(hidden.scene==warm.scene && hidden.miScene==warm.miScene,
                          "the exact fixture window is a pure package skip before GPU pressure");
                    produce(part.vertices);
                    verify(skinned.Get(),index.Get());
                }
                // Keep the actual replacement pipeline bound from verify().
                // No Present or readback in the burst: it fills the real
                // shared retirement packets before native PRE can reserve.
                const auto burstStart=snapshot();
                for (unsigned draw=0;draw<48;++draw) context->DrawIndexed(6,part.first,0);
                const auto burstEnd=snapshot();
                Check(burstEnd.miScene>burstStart.miScene,"same-frame MOD draws reach the executor");
                if (streamPressure) {
                    const auto faceCode=Compile("Texture2D<float4> image:register(t0);"
                        "float4 main():SV_Target{return image.Load(int3(0,0,0));}","ps_5_0");
                    ComPtr<ID3D11PixelShader> face;
                    Hr(device->CreatePixelShader(faceCode->GetBufferPointer(),faceCode->GetBufferSize(),nullptr,&face));
                    const auto drawFace=[&] {
                        auto* faceVertex=vb.Get(); auto* faceImage=srv.Get();
                        context->IASetVertexBuffers(0,1,&faceVertex,&stride,&zero);
                        context->IASetIndexBuffer(ib.Get(),DXGI_FORMAT_R16_UINT,0);
                        context->PSSetShader(face.Get(),nullptr,0);
                        context->PSSetShaderResources(0,1,&faceImage);
                        context->DrawIndexed(6,0,0);
                        ID3D11ShaderResourceView* unbound=nullptr;
                        context->PSSetShaderResources(0,1,&unbound);
                        auto* meshVertex=skinned.Get();
                        context->IASetVertexBuffers(0,1,&meshVertex,&stride,&zero);
                        context->IASetIndexBuffer(index.Get(),DXGI_FORMAT_R16_UINT,0);
                        context->PSSetShader(ps.Get(),nullptr,0);
                    };
                    bool faceReady=false;
                    for (unsigned tick=0;tick<8&&!faceReady;++tick) {
                        const auto beforeFace=snapshot();
                        drawFace();
                        faceReady=snapshot().miScene==beforeFace.miScene+1;
                        if (!faceReady) Hr(chain->Present(0,0));
                    }
                    Check(faceReady,"original face rule reaches texture-only replacement before pressure");
                    produce(part.vertices);
                    verify(skinned.Get(),index.Get());
                    ComPtr<ID3D11Device5> device5; ComPtr<ID3D11DeviceContext4> context4;
                    ComPtr<ID3D11Fence> marker;
                    Hr(device.As(&device5)); Hr(context.As(&context4));
                    Hr(device5->CreateFence(0,D3D11_FENCE_FLAG_NONE,IID_PPV_ARGS(&marker)));
                    ComPtr<IDXGIDevice> dxgiDevice; ComPtr<IDXGIAdapter> adapter; ComPtr<ID3D12Device> signalDevice;
                    Hr(device.As(&dxgiDevice)); Hr(dxgiDevice->GetAdapter(&adapter));
                    Hr(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&signalDevice)));
                    struct Gate {
                        ComPtr<ID3D12Fence> signal;
                        UINT64 value=0;
                        ~Gate() { if (signal&&value) signal->Signal(value); }
                    } gate;
                    ComPtr<ID3D11Fence> gateFence;
                    Hr(device5->CreateFence(0,D3D11_FENCE_FLAG_SHARED,IID_PPV_ARGS(&gateFence)));
                    HANDLE shared=nullptr;
                    Hr(gateFence->CreateSharedHandle(nullptr,GENERIC_ALL,nullptr,&shared));
                    const auto opened=signalDevice->OpenSharedHandle(shared,IID_PPV_ARGS(&gate.signal));
                    CloseHandle(shared); Hr(opened);
                    for (UINT64 phase=1;phase<=3;++phase) {
                        gate.value=phase;
                        Hr(context4->Wait(gateFence.Get(),phase));
                        inspect();
                        const auto beforeBurst=capture;
                        const auto saturated=snapshot();
                        for (unsigned draw=0;draw<55;++draw) {
                            drawFace();
                            context->DrawIndexed(6,part.first,0);
                        }
                        const auto blocked=snapshot();
                        inspect();
                        std::printf("raster pressure phase=%llu gate=%llu scene=%llu replacement=%llu matched=%llu executed=%llu busy=%llu unknown=%llu status=%s\n",
                            phase,gateFence->GetCompletedValue(),blocked.scene-saturated.scene,blocked.miScene-saturated.miScene,
                            capture.matched-beforeBurst.matched,capture.executed-beforeBurst.executed,
                            capture.busy-beforeBurst.busy,capture.unknown-beforeBurst.unknown,capture.message);
                        Check(gateFence->GetCompletedValue()<phase && blocked.miScene-saturated.miScene==110 &&
                              blocked.scene-saturated.scene==110 && capture.busy==beforeBurst.busy,
                              "mixed texture and mesh replacements submit before GPU completion without per-draw retirement slots");
                        context->DrawIndexed(3,part.first+hideOnlyFirstDelta,0);
                        const auto hidden=snapshot();
                        Check(hidden.scene==blocked.scene && hidden.miScene==blocked.miScene,
                              "pure package skip keeps native geometry hidden even when all GPU leases are busy");
                        context->DrawIndexed(6,part.first,0);
                        const auto mixed=snapshot();
                        Check(mixed.scene==hidden.scene+1 && mixed.miScene==hidden.miScene+1,
                              "replacement and skip remain one transaction while the GPU gate is closed");
                        Hr(context4->Signal(marker.Get(),phase));
                        Hr(gate.signal->Signal(phase));
                        gate.value=0;
                        const HANDLE completed=CreateEventW(nullptr,FALSE,FALSE,nullptr);
                        Check(completed!=nullptr,"create GPU completion event");
                        const auto queued=marker->SetEventOnCompletion(phase,completed);
                        context->Flush();
                        const auto wait=SUCCEEDED(queued)?WaitForSingleObject(completed,3000):WAIT_FAILED;
                        CloseHandle(completed);
                        Check(wait==WAIT_OBJECT_0&&marker->GetCompletedValue()==phase,"burst GPU work completed before any Present");
                        context->DrawIndexed(6,part.first,0);
                        const auto resumed=snapshot();
                        Check(resumed.miScene==mixed.miScene+1,"first draw after GPU completion continues to replace");
                    }
                }
                Hr(chain->Present(0,0));
                // verify() advances real Presents until fences retire, and
                // requires the same selection to draw replacement pixels again.
                verify(skinned.Get(),index.Get());
                continue;
            }
            negative(vertex.Get());verify(vertex.Get(),index.Get());
            context->ClearState();
            const auto freshVertex=makeVertex(),freshIndex=makeIndex();
            Check(freshVertex!=vertex&&freshIndex!=index,"recreated geometry must use new DX11 objects");
            negative(freshVertex.Get());verify(freshVertex.Get(),freshIndex.Get());
            if(outfitChurn||outfitRefusal) {
                const auto requireCurrent=[&](ID3D11PixelShader* variant = nullptr) {
                    const auto [before,after,pixels]=render(nullptr,topology,freshVertex.Get(),freshIndex.Get(),false,variant);
                    Check(after.scene-before.scene==2&&after.miScene-before.miScene==2&&pixels==wanted,
                        "previously prepared outfit variant must replace on its next draw without warmup");
                };
                std::vector<ComPtr<ID3D11PixelShader>> variants;
                std::unordered_set<ID3D11PixelShader*> identities{ps.Get()};
                for(unsigned n=0;n<20;++n) {
                    const auto source="Texture2D<float4> image:register(t1);float4 main(float4 p:SV_Position):SV_Target{"
                        "if(p.x>"+std::to_string(1000+n)+".0)return float4(1,0,0,1);"
                        "uint w,h;image.GetDimensions(w,h);float3 c=image.Load(int3(int2(p.xy)*int2(w,h)/64,0)).rgb;return float4(c,1);}";
                    const auto bytecode=Compile(source.c_str(),"ps_5_0");
                    auto& variant=variants.emplace_back();
                    Hr(device->CreatePixelShader(bytecode->GetBufferPointer(),bytecode->GetBufferSize(),nullptr,&variant));
                    Check(identities.insert(variant.Get()).second,"pipeline pressure requires distinct shader objects");
                    if(outfitRefusal) {
                        // D3D11 permits overlapping elements, but MI requires
                        // each element to fit within its qualified stride.
                        for(unsigned tick=0;tick<2;++tick) {
                            const auto [before,after,pixels]=render(nullptr,topology,freshVertex.Get(),freshIndex.Get(),false,variant.Get(),4);
                            Check(after.scene-before.scene==1&&after.miScene==before.miScene&&pixels!=wanted,
                                "unsupported layout must make only the original draw");
                            Hr(chain->Present(0,0));
                        }
                    } else verify(freshVertex.Get(),freshIndex.Get(),variant.Get());
                    requireCurrent(); // keep the main outfit pipeline hot across eviction
                }
                if (outfitChurn) for (const auto& variant : variants) {
                    Hr(chain->Present(0,0));
                    requireCurrent(variant.Get());
                }
                else verify(freshVertex.Get(),freshIndex.Get(),variants.front().Get());
                requireCurrent();
                std::printf("PASS outfit survives %zu %s pipelines\n",variants.size(),outfitRefusal?"unsupported":"ready");
            }
            std::printf("PASS package part=%s indexed_replacements=%u\n",part.material,drawCount);
            }
            Check(localDataRedirects.load()>0,"production session used only the isolated state root");
            std::printf("PASS MI raster mode=%ls route=%ls frames=4 pid=%lu\n",mode.c_str(),route.c_str(),GetCurrentProcessId());
            DestroyWindow(hwnd);return 0;
        }
        if(vodyanitsa) {
            const auto reference=VodyanitsaReference(device.Get());
            const auto [refBefore,refAfter,wanted]=render(reference.Get());
            Check(refAfter.scene-refBefore.scene==1&&refAfter.miScene==refBefore.miScene&&
                wanted!=std::array<std::uint32_t,2>{red,red}&&wanted!=std::array<std::uint32_t,2>{},
                "direct original DDS gives distinct nonempty reference pixels");
            inspect();
            std::printf("component_init localdata_redirects=%u status=%s\n",localDataRedirects.load(),capture.message);
            if(pipelineRecovery) {
                const auto [before,after,pixels]=render(nullptr,D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP);
                inspect();
                std::printf("initial_refusal matched=%llu executed=%llu status=%s\n",capture.matched,capture.executed,capture.message);
                Check(after.scene-before.scene==1&&after.miScene==before.miScene&&capture.matched==1&&capture.executed==0&&
                    !capture.coverageLost&&!capture.exhausted&&pixels!=wanted,"rejected topology must make exactly one original draw");
            }
            const auto verifyMatches=[&] {
            unsigned checked=0;
            for(unsigned n=0;n<32&&checked<4;++n) {
                const auto old=capture.executed;
                if(clearState) context->ClearState(); // render rebinds the real game inputs
                const auto [before,after,pixels]=render();
                inspect();
                std::printf("vodyanitsa tick=%u pixels=%08X/%08X expected=%08X/%08X draws=%llu mi=%llu matched=%llu executed=%llu status=%s\n",
                    n,pixels[0],pixels[1],wanted[0],wanted[1],after.scene-before.scene,after.miScene-before.miScene,
                    capture.matched,capture.executed,capture.message);
                if (checked||capture.executed>old) {
                    Check(capture.executed==old+1&&after.scene-before.scene==1&&after.miScene-before.miScene==1&&pixels==wanted,
                        "original GIMI texture check draws exactly once with the real DDS and restores the game binding");
                    ++checked;
                }
                Hr(chain->Present(0,0));
                if (!checked) Sleep(5);
            }
            Check(localDataRedirects.load()>0,"production session used only the isolated state root");
            Check(checked==4,"Vodyanitsa production texture override did not match and execute");
            };
            verifyMatches();
            if(defaultTexture) {
                // A DEFAULT texture without creation bytes cannot acquire a
                // creation identity from a later upload, even of matching bytes.
                ComPtr<ID3D11Texture2D> unknown;ComPtr<ID3D11ShaderResourceView> unknownView;
                Hr(device->CreateTexture2D(&inputDesc,nullptr,&unknown));
                Hr(device->CreateShaderResourceView(unknown.Get(),nullptr,&unknownView));
                context->UpdateSubresource(unknown.Get(),0,nullptr,texInitial.pSysMem,texInitial.SysMemPitch,0);
                if(mipChain) context->UpdateSubresource(unknown.Get(),1,nullptr,&red,4,0);
                inspect();const auto baseline=capture.executed;
                const auto [ub,ua,originalPixels]=render(unknownView.Get());inspect();
                Check(capture.executed==baseline&&ua.scene-ub.scene==1&&ua.miScene==ub.miScene&&originalPixels!=wanted,
                    "upload after unknown DEFAULT creation preserves original pixels without MI");
                const auto verifyRevoked=[&] {
                    inspect();const auto old=capture.executed;
                    for(unsigned n=0;n<3;++n){
                        const auto [before,after,pixels]=render();inspect();
                        Check(!capture.coverageLost&&!capture.opaque&&capture.executed==old&&after.scene-before.scene==1&&after.miScene==before.miScene&&pixels==originalPixels,
                            "DEFAULT write revokes cached match and leaves the actual original draw");
                        Hr(chain->Present(0,0));
                    }
                };
                // Although v0 only hashes subresource 0, a mutation to any mip revokes the lease.
                if(mipChain) context->UpdateSubresource(tex.Get(),1,nullptr,&red,4,0);
                else context->UpdateSubresource(tex.Get(),0,nullptr,texInitial.pSysMem,texInitial.SysMemPitch,0);
                verifyRevoked();
                // Fresh creation must qualify independently; the old owner is
                // not re-certified from its unchanged creation hash.
                srv.Reset();tex.Reset();
                createFaceTexture(tex,srv);
                verifyMatches();
                context->CopyResource(tex.Get(),unknown.Get());
                verifyRevoked();
                std::puts("PASS DEFAULT texture initialization, Update/Copy revocation and unknown upload");
            }
            std::printf("PASS MI raster mode=%ls route=%ls frames=4 pid=%lu\n",mode.c_str(),route.c_str(),GetCurrentProcessId());
            DestroyWindow(hwnd);return 0;
        }
        bool ready=false;
        for(unsigned frame=0;frame<32&&!ready;++frame) {
            const auto [first,last,colors]=render();
            const auto wanted=skipOnly?0u:(orderedFailure||temporal||duplicateGroup)?1u:replacing?(original?3u:2u):1u;
            const auto wantedMi=(replacing||skipOnly)?wanted:0u;
            ready=last.scene-first.scene==wanted&&last.miScene-first.miScene==wantedMi&&(!temporal||(colors[0]==0xff0000ff&&colors[1]==0xff0000ff));
            if(frame<8||frame==31){inspect();std::printf("warmup=%u physical=%llu mi=%llu matched=%llu executed=%llu unknown=%llu busy=%llu error=%u action=%u rasters=%u prepare=%u status=%s\n",frame,
                last.scene-first.scene,last.miScene-first.miScene,capture.matched,capture.executed,capture.unknown,capture.busy,
                capture.lastExecution,capture.lastAction,capture.lastRasterCalls,capture.lastPrepare,capture.message);}
            Hr(chain->Present(0,0));Sleep(5);
        }
        inspect();std::printf("capture pid=%u enabled=%u known=%u/%u lost=%u status=%s\n",capture.pid,capture.enabled,capture.shaderKnown,capture.bufferKnown,capture.coverageLost,capture.message);
        Check(ready,"production MI raster path did not reach expected physical count");
        if (skipOnly) {
            ComPtr<ID3D11Device5> device5; ComPtr<ID3D11DeviceContext4> context4;
            Hr(device.As(&device5)); Hr(context.As(&context4));
            ComPtr<IDXGIDevice> dxgiDevice; ComPtr<IDXGIAdapter> adapter; ComPtr<ID3D12Device> signalDevice;
            Hr(device.As(&dxgiDevice)); Hr(dxgiDevice->GetAdapter(&adapter));
            Hr(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&signalDevice)));
            struct Gate {
                ComPtr<ID3D12Fence> signal;
                ~Gate() { if (signal) signal->Signal(1); }
            } gate;
            ComPtr<ID3D11Fence> fence;
            Hr(device5->CreateFence(0,D3D11_FENCE_FLAG_SHARED,IID_PPV_ARGS(&fence)));
            HANDLE handle=nullptr;
            Hr(fence->CreateSharedHandle(nullptr,GENERIC_ALL,nullptr,&handle));
            const auto opened=signalDevice->OpenSharedHandle(handle,IID_PPV_ARGS(&gate.signal));
            CloseHandle(handle); Hr(opened);
            Hr(context4->Wait(fence.Get(),1));
            constexpr unsigned draws=64;
            const auto before=snapshot();
            inspect(); const auto executed=capture.executed;
            for (unsigned draw=0;draw<draws;++draw) context->DrawIndexed(6,0,0);
            const auto after=snapshot();
            inspect();
            Check(fence->GetCompletedValue()==0,"GPU gate remains closed during the skip burst");
            Check(after.scene==before.scene&&capture.executed-executed==draws,
                "skip-only transaction must not occupy a GPU retirement packet");
        }
        if(checkViewAlias) {
            ComPtr<ID3D11Device3> viewDevice;
            Hr(device.As(&viewDevice));
            auto desc=inputDesc;desc.Width=desc.Height=2;desc.Usage=D3D11_USAGE_DEFAULT;
            const std::array<std::uint32_t,4> match{0xf3f5eb37u,red,red,red}, missData{red,red,red,red};
            D3D11_SHADER_RESOURCE_VIEW_DESC arrayDesc{};
            arrayDesc.Format=desc.Format;arrayDesc.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
            arrayDesc.Texture2DArray.MipLevels=1;arrayDesc.Texture2DArray.ArraySize=1;
            D3D11_SHADER_RESOURCE_VIEW_DESC1 planeDesc{};
            planeDesc.Format=desc.Format;planeDesc.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2D;
            planeDesc.Texture2D.MipLevels=1;
            for(unsigned frame=0;frame<6;++frame) {
                const bool matched=frame>=3;
                const auto viewKind=frame%3;
                const D3D11_SUBRESOURCE_DATA data{(matched?match:missData).data(),8,0};
                ComPtr<ID3D11Texture2D> texture;ComPtr<ID3D11ShaderResourceView> view;
                Hr(device->CreateTexture2D(&desc,&data,&texture));
                if(viewKind==0) Hr(device->CreateShaderResourceView(texture.Get(),nullptr,&view));
                else if(viewKind==1) Hr(device->CreateShaderResourceView(texture.Get(),&arrayDesc,&view));
                else {
                    ComPtr<ID3D11ShaderResourceView1> alias;
                    Hr(viewDevice->CreateShaderResourceView1(texture.Get(),&planeDesc,&alias));
                    view=std::move(alias);
                }
                auto* bound=view.Get();context->PSSetShaderResources(4,1,&bound);
                const auto [first,last,colors]=render();
                ComPtr<ID3D11ShaderResourceView> actual;context->PSGetShaderResources(4,1,&actual);
                inspect();
                std::printf("check-view-alias frame=%u prepare=%u execution=%u physical=%llu mi=%llu colors=%08X/%08X\n",
                    frame,capture.lastPrepare,capture.lastExecution,last.scene-first.scene,last.miScene-first.miScene,colors[0],colors[1]);
                Check(actual.Get()==bound,"metadata check preserves the auxiliary view");
                if(matched) Check(last.scene-first.scene==1&&last.miScene==first.miScene&&
                      colors[0]==red&&colors[1]==red&&capture.lastPrepare==unsigned(gimi::ExecutionError::UnselectedOverride),
                      "matching backing resource still detects an unselected override");
                else Check(last.scene-first.scene==2&&last.miScene-first.miScene==2&&
                      colors[0]==0xff00ff00u&&colors[1]==0xffff0000u&&capture.lastExecution==0,
                      "an unrelated auxiliary view must not cancel replacement draws");
                Hr(chain->Present(0,0));
            }
            std::printf("PASS MI raster mode=%ls route=%ls frames=6 pid=%lu\n",mode.c_str(),route.c_str(),GetCurrentProcessId());
            DestroyWindow(hwnd);return 0;
        }
        if(checkUnregistered||checkVertex||checkRestored) {
            auto desc=inputDesc;desc.ArraySize=2;
            ComPtr<ID3D11Texture2D> texture;ComPtr<ID3D11ShaderResourceView> view;
            ComPtr<ID3D11Buffer> auxiliaryVertex;
            if (checkVertex) {
                const D3D11_BUFFER_DESC bufferDesc{96,D3D11_USAGE_DEFAULT,
                    D3D11_BIND_VERTEX_BUFFER|D3D11_BIND_SHADER_RESOURCE,0,D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,0};
                Hr(device->CreateBuffer(&bufferDesc,nullptr,&auxiliaryVertex));
            } else {
                Hr(device->CreateTexture2D(&desc,mipInitial.data(),&texture));
                Hr(device->CreateShaderResourceView(texture.Get(),nullptr,&view));
            }
            for(unsigned frame=0;frame<4;++frame) {
                auto* bound=(frame%2)==0?view.Get():nullptr;
                auto* vertex=(frame%2)==0?auxiliaryVertex.Get():nullptr;
                constexpr UINT stride=8,offset=0;
                if (checkVertex) context->IASetVertexBuffers(2,1,&vertex,&stride,&offset);
                else context->PSSetShaderResources(2,1,&bound);
                const auto [first,last,colors]=render();
                inspect();
                if (checkVertex) {
                    ComPtr<ID3D11Buffer> actual;UINT actualStride=0,actualOffset=0;
                    context->IAGetVertexBuffers(2,1,&actual,&actualStride,&actualOffset);
                    Check(actual.Get()==vertex&&(!vertex||(actualStride==stride&&actualOffset==offset)),
                          "query must leave the original auxiliary vertex buffer bound");
                } else {
                    ComPtr<ID3D11ShaderResourceView> actual;context->PSGetShaderResources(2,1,&actual);
                    Check(actual.Get()==bound,"query must leave the original auxiliary SRV bound");
                }
                std::printf("check frame=%u prepare=%u execution=%u physical=%llu mi=%llu\n",frame,capture.lastPrepare,
                    capture.lastExecution,last.scene-first.scene,last.miScene-first.miScene);
                Check(last.scene-first.scene==2&&last.miScene-first.miScene==2&&
                      colors[0]==0xff00ff00&&colors[1]==0xffff0000&&capture.lastExecution==0,
                      "a bound view without override candidates must not cancel later replacement commands");
                Hr(chain->Present(0,0));
            }
            std::printf("PASS MI raster mode=%ls route=%ls frames=4 pid=%lu\n",mode.c_str(),route.c_str(),GetCurrentProcessId());
            DestroyWindow(hwnd);return 0;
        }
        if(filterRestore) {
            auto desc=inputDesc;desc.Width=desc.Height=2;desc.Usage=D3D11_USAGE_DEFAULT;
            const std::array<std::uint32_t,4> initial{0xf3f5eb37u,red,red,red}, update{red,red,red,red};
            const D3D11_SUBRESOURCE_DATA data{initial.data(),8,0};
            for(unsigned frame=0;frame<4;++frame) {
                const bool unknown=frame==1, match=frame==0||frame==3;
                auto actualDesc=desc;
                if(unknown)actualDesc.BindFlags|=D3D11_BIND_RENDER_TARGET;
                ComPtr<ID3D11Texture2D> texture;ComPtr<ID3D11ShaderResourceView> view;
                Hr(device->CreateTexture2D(&actualDesc,match?&data:nullptr,&texture));
                context->UpdateSubresource(texture.Get(),0,nullptr,update.data(),8,0);
                Hr(device->CreateShaderResourceView(texture.Get(),nullptr,&view));
                auto* aux=view.Get();context->PSSetShaderResources(4,1,&aux);
                const auto [first,last,colors]=render();
                ComPtr<ID3D11ShaderResourceView> restored;context->PSGetShaderResources(4,1,&restored);
                std::printf("filter frame=%u mi=%llu colors=%08X/%08X\n",frame,last.miScene-first.miScene,colors[0],colors[1]);
                Check(restored.Get()==aux,"filter backup restores the exact t4 SRV");
                Check(last.scene-first.scene==(unknown?1u:2u)&&last.miScene-first.miScene==(unknown?0u:2u),
                    "unknown filter refuses, while a proven match and no-match both render");
                Check(colors[0]==(unknown?0x000000ffu:match?0xff00ff00u:0x0000ff00u)&&
                    colors[1]==(unknown?0x000000ffu:0x00ff0000u),"filter match changes only the first draw's material");
                Hr(chain->Present(0,0));
            }
            std::printf("PASS MI raster mode=%ls route=%ls frames=4 pid=%lu\n",mode.c_str(),route.c_str(),GetCurrentProcessId());
            DestroyWindow(hwnd);return 0;
        }
        if(bindingRefusal||bindingRestore||bindingForeign) {
            auto desc=inputDesc;desc.Usage=D3D11_USAGE_DEFAULT;
            desc.BindFlags|=D3D11_BIND_RENDER_TARGET;
            ComPtr<ID3D11Texture2D> texture;ComPtr<ID3D11ShaderResourceView> view;
            Hr(device->CreateTexture2D(&desc,nullptr,&texture));
            Hr(device->CreateShaderResourceView(texture.Get(),nullptr,&view));
            ComPtr<ID3D11RenderTargetView> auxiliaryOutput;
            Hr(device->CreateRenderTargetView(texture.Get(),nullptr,&auxiliaryOutput));
            constexpr float auxiliaryRed[]{1,0,0,1};
            context->ClearRenderTargetView(auxiliaryOutput.Get(),auxiliaryRed);
            const D3D11_BUFFER_DESC vbDesc{96,D3D11_USAGE_DYNAMIC,D3D11_BIND_VERTEX_BUFFER,D3D11_CPU_ACCESS_WRITE,0,0};
            ComPtr<ID3D11Buffer> auxiliaryVertex;Hr(device->CreateBuffer(&vbDesc,nullptr,&auxiliaryVertex));
            auto* vertex=auxiliaryVertex.Get();const UINT auxiliaryStride=8, auxiliaryOffset=0;
            context->IASetVertexBuffers(2,1,&vertex,&auxiliaryStride,&auxiliaryOffset);
            for(unsigned frame=0;frame<4;++frame) {
                const bool unknown=(frame%2)==0;
                const bool refused=unknown&&!bindingRestore;
                auto* bound=unknown?view.Get():nullptr;
                context->PSSetShaderResources(1,1,&bound);
                const auto [first,last,colors]=render();
                ComPtr<ID3D11ShaderResourceView> retained;context->PSGetShaderResources(1,1,&retained);
                inspect();
                if (bindingRefusal && unknown)
                    Check(capture.lastPrepare==static_cast<std::uint32_t>(gimi::ExecutionError::UnknownFilter),
                          "an authored filter cannot use a bound view with no authenticated hash");
                std::printf("binding frame=%u unknown=%u physical=%llu mi=%llu colors=%08X/%08X status=%s\n",
                            frame,unknown,last.scene-first.scene,last.miScene-first.miScene,colors[0],colors[1],capture.message);
                Check(retained.Get()==bound,"MI keeps the actual secondary game binding");
                Check(last.scene-first.scene==(refused?1u:2u)&&last.miScene-first.miScene==(refused?0u:2u),
                      "same pipeline keeps one original on rejection and resumes replacement with known binding");
                const std::uint32_t alpha=bindingRestore&&unknown?0u:0xff000000u;
                Check(colors[0]==(alpha|(refused?0x0000ffu:0x00ff00u))&&colors[1]==(alpha|(refused?0x0000ffu:0xff0000u)),
                      "independent pixels verify the actual in-draw slot restore and reject stale/cross-slot reads");
                Hr(chain->Present(0,0));Sleep(5);
            }
            std::printf("PASS MI raster mode=%ls route=%ls frames=4 pid=%lu\n",mode.c_str(),route.c_str(),GetCurrentProcessId());
            DestroyWindow(hwnd);return 0;
        }
        if(ordered) {
            inspectRaster=raster;
            ComPtr<ID3D11DeviceContext1> rangeContext;Hr(context.As(&rangeContext));
            auto** table=*reinterpret_cast<void***>(rangeContext.Get());
            originalGetPixelConstants=reinterpret_cast<GetPixelConstantsFunction>(table[129]);
            Check(DetourTransactionBegin()==NO_ERROR&&DetourUpdateThread(GetCurrentThread())==NO_ERROR&&
                DetourAttach(reinterpret_cast<PVOID*>(&originalGetPixelConstants),reinterpret_cast<PVOID>(&ObserveOrderedQuery))==NO_ERROR&&
                DetourTransactionCommit()==NO_ERROR,"attach exact current constant query observation");
            observeOrderedQuery=true;
        }
        if(partial) {
            opaqueContext=context.Get();
            ComPtr<ID3D11DeviceContext> deferred;Hr(device->CreateDeferredContext(0,&deferred));
            ComPtr<ID3D11CommandList> list;Hr(deferred->FinishCommandList(FALSE,&list));opaqueList=list.Get();
            auto** table=*reinterpret_cast<void***>(context.Get());
            originalGetPixel=reinterpret_cast<GetPixelShaderFunction>(table[74]);
            Check(DetourTransactionBegin()==NO_ERROR&&DetourUpdateThread(GetCurrentThread())==NO_ERROR&&
                DetourAttach(reinterpret_cast<PVOID*>(&originalGetPixel),reinterpret_cast<PVOID>(&FailAfterPhysicalRaster))==NO_ERROR&&
                DetourTransactionCommit()==NO_ERROR,"attach fixture getter boundary");
            inspectRaster=raster;failBaseline=snapshot().miScene;failArmed=true;
            const auto [first,last,colors]=render();
            failArmed=false;
            Check(DetourTransactionBegin()==NO_ERROR&&DetourUpdateThread(GetCurrentThread())==NO_ERROR&&
                DetourDetach(reinterpret_cast<PVOID*>(&originalGetPixel),reinterpret_cast<PVOID>(&FailAfterPhysicalRaster))==NO_ERROR&&
                DetourTransactionCommit()==NO_ERROR,"detach fixture getter boundary");inspect();
            std::printf("partial fired=%u lost=%u error=%u executed=%llu colors=%08X/%08X physical=%llu mi=%llu\n",failFired,capture.coverageLost,capture.lastExecution,
                capture.executed,colors[0],colors[1],last.scene-first.scene,last.miScene-first.miScene);
            Check(failFired&&capture.coverageLost&&capture.lastExecution!=0&&capture.executed>0,"real in-packet capture revocation reached quarantine");
            Check(last.miScene-first.miScene==2&&last.scene-first.scene==2&&colors[0]==0xff00ff00&&colors[1]==0xffff0000,
                "submitted prefix retained and original red draw never replayed after partial failure");
            Hr(chain->Present(0,0));Hr(chain->Present(0,0));inspect();
            Check(capture.quarantined>0&&std::strstr(capture.message,"coverage lost (ExecuteCommandList)"),
                "uncertain GPU packet stays retained with the independent capture-loss reason");
            std::printf("PASS MI partial submission: physical=2 original_replayed=0 quarantine=%u error=%u action=%u pid=%lu\n",
                capture.quarantined,capture.lastExecution,capture.lastAction,GetCurrentProcessId());
            std::printf("PASS MI raster mode=%ls route=%ls frames=1 pid=%lu\n",mode.c_str(),route.c_str(),GetCurrentProcessId());
            DestroyWindow(hwnd);return 0;
        }
        if(parameters) {
            auto** table=*reinterpret_cast<void***>(context.Get());originalSetPixelViews=reinterpret_cast<SetPixelViewsFunction>(table[8]);
            Check(DetourTransactionBegin()==NO_ERROR&&DetourUpdateThread(GetCurrentThread())==NO_ERROR&&
                DetourAttach(reinterpret_cast<PVOID*>(&originalSetPixelViews),reinterpret_cast<PVOID>(&CaptureParameterBinding))==NO_ERROR&&
                DetourTransactionCommit()==NO_ERROR,"attach parameter reader observation");
        }
        ComPtr<ID3D11Predicate> presentPredicate;
        if(nativeParameters){const D3D11_QUERY_DESC queryDesc{D3D11_QUERY_OCCLUSION_PREDICATE,0};
            Hr(device->CreatePredicate(&queryDesc,&presentPredicate));context->Begin(presentPredicate.Get());context->End(presentPredicate.Get());}
        std::array<float,4> previousParameters{};
        for(unsigned frame=0;frame<4;++frame) {
            if(parameters){for(auto& reader:parameterReaders)reader.Reset();parameterReaderCount=0;}
            const auto [first,last,colors]=render();
            if(parameters) {
                Check(parameterReaderCount==2,"two real DLL raster readers retain two parameter versions");
                const auto pre=ReadParameters(device.Get(),context.Get(),parameterReaders[0].Get());
                const auto post=ReadParameters(device.Get(),context.Get(),parameterReaders[1].Get());
                Check(pre[1]==pre[0]+0.5f&&(ordered||
                    (post[0]==pre[0]+0.25f&&post[1]==pre[1]+0.25f)),
                    "actual DLL PRE and POST readers see their exact ordered values");
                if(ordered)Check(post[0]==orderedValue[0]+0.125f+0.25f&&post[1]==post[0]+0.5f,
                    "resumed store reads the real bound constant before POST parameters");
                if(nativeParameters){
                    Check(pre[2]==post[2]&&pre[3]==post[3]&&pre[2]>=0.5f&&pre[3]>0,
                        "native PRE TIME and parameter POST commit into the following raster image");
                    if(frame)Check(pre[2]>previousParameters[2]&&pre[3]==previousParameters[3]+0.375f,
                        "continuous native values and both phase writes survive active Present predication");
                    previousParameters=pre;
                    std::printf("present_parameters frame=%u time_post=%g phase_sum=%g\n",frame,pre[2],pre[3]);
                }
                if(drawTime){
                    Check(std::isfinite(pre[2])&&pre[2]>0&&post[2]==pre[2],
                        "draw TIME reads the authentic native PRE snapshot");
                    if(frame)Check(pre[2]>previousParameters[2],"next actual Present advances draw TIME");
                    previousParameters=pre;
                }
                std::printf("parameters frame=%u pre=%g,%g post=%g,%g\n",frame,pre[0],pre[1],post[0],post[1]);
                ComPtr<ID3D11ShaderResourceView> restoredVs,restoredPs;
                context->VSGetShaderResources(120,1,&restoredVs);context->PSGetShaderResources(120,1,&restoredPs);
                Check(!restoredVs&&!restoredPs,"actual DLL restores original reserved parameter bindings");
            }
            const auto wanted=skipOnly?0u:(orderedFailure||temporal||duplicateGroup)?1u:replacing?(original?3u:2u):1u;
            const auto wantedMi=(replacing||skipOnly)?wanted:0u;
            const auto expectedLeft=duplicateGroup?0xffff0000u:skipOnly?0u:temporal?0xff0000ffu:replacing&&!original?0xff00ff00u:0xff0000ffu;
            const auto expectedRight=skipOnly||orderedFailure?0u:temporal?0xff0000ffu:replacing?0xffff0000u:0xff0000ffu;
            std::printf("frame=%u pixels=%08X/%08X scene=%llu mi=%llu observations=%llu/%llu mi_observations=%llu/%llu depth=%llu/%llu args=%u,%u,%u,%d,%u,%u\n",
                frame,colors[0],colors[1],last.scene-first.scene,last.miScene-first.miScene,last.observed-first.observed,last.observationReturns-first.observationReturns,
                last.miObserved-first.miObserved,last.miObservationReturns-first.miObservationReturns,last.depth-first.depth,last.miDepth-first.miDepth,
                last.lastKind,last.lastCount,last.lastFirst,last.lastBase,last.lastInstances,last.lastFirstInstance);
            Check(colors[0]==expectedLeft&&colors[1]==expectedRight,"independent GPU pixel oracle for PRE/skip/original/POST");
            Check(last.scene-first.scene==wanted&&last.miScene-first.miScene==wantedMi,"one observation per physical scene draw, no request duplicate");
            Check(last.observed-first.observed==wanted&&last.observationReturns-first.observationReturns==wanted&&
                last.miObserved-first.miObserved==wantedMi&&last.miObservationReturns-first.miObservationReturns==wantedMi,"existing production observers paired at every physical draw");
            Check(last.depth-first.depth==wanted&&last.miDepth-first.miDepth==wantedMi,"depth accounting follows physical scene operations");
            if(instanced)Check(last.lastInstances==2&&last.lastFirstInstance==11&&last.lastFirst==6,"typed indexed-instanced arguments preserved");
            if(drawTime){
                Sleep(10); // no Present: a per-draw clock must fail this oracle
                Hr(chain->Present(0,DXGI_PRESENT_TEST)); // TEST cannot publish a new snapshot
                for(auto& reader:parameterReaders)reader.Reset();parameterReaderCount=0;
                const auto [sameFirst,sameLast,sameColors]=render();
                Check(parameterReaderCount==2,"same-frame draws retain both actual parameter versions");
                const auto samePre=ReadParameters(device.Get(),context.Get(),parameterReaders[0].Get());
                const auto samePost=ReadParameters(device.Get(),context.Get(),parameterReaders[1].Get());
                Check(samePre[2]==previousParameters[2]&&samePost[2]==previousParameters[2],
                    "separate draws without Present share one native TIME despite elapsed wall time");
                Check(sameColors==colors&&sameLast.scene-sameFirst.scene==wanted&&sameLast.miScene-sameFirst.miScene==wantedMi,
                    "same-frame TIME probe preserves physical draws and independent pixels");
                std::printf("draw_time frame=%u snapshot=%g repeated=%g\n",frame,previousParameters[2],samePre[2]);
            }
            if(nativeParameters)context->SetPredication(presentPredicate.Get(),FALSE);
            if(drawTime&&(frame&1)){
                ComPtr<IDXGISwapChain1> chain1;Hr(chain.As(&chain1));
                const DXGI_PRESENT_PARAMETERS presentParameters{};
                Hr(chain1->Present1(0,0,&presentParameters));
            }else Hr(chain->Present(0,0));
            if(nativeParameters){ComPtr<ID3D11Predicate> actual;BOOL expected=TRUE;context->GetPredication(&actual,&expected);
                Check(actual==presentPredicate&&expected==FALSE,"native parameter phases preserve the actual GPU predicate");
                context->SetPredication(nullptr,FALSE);Sleep(5);}
        }
        if(parameters)Check(DetourTransactionBegin()==NO_ERROR&&DetourUpdateThread(GetCurrentThread())==NO_ERROR&&
            DetourDetach(reinterpret_cast<PVOID*>(&originalSetPixelViews),reinterpret_cast<PVOID>(&CaptureParameterBinding))==NO_ERROR&&
            DetourTransactionCommit()==NO_ERROR,"detach parameter reader observation");
        if(ordered) {
            observeOrderedQuery=false;
            std::printf("ordered queries=%u before_effect=%u\n",orderedQueries,orderedQueryTooEarly);
            Check(orderedQueries==4&&!orderedQueryTooEarly,"every live constant query follows its actual submitted prefix");
            Check(DetourTransactionBegin()==NO_ERROR&&DetourUpdateThread(GetCurrentThread())==NO_ERROR&&
                DetourDetach(reinterpret_cast<PVOID*>(&originalGetPixelConstants),reinterpret_cast<PVOID>(&ObserveOrderedQuery))==NO_ERROR&&
                DetourTransactionCommit()==NO_ERROR,"detach exact current constant query observation");
            std::printf("ordered queries=%u before_effect=%u value=%g\n",orderedQueries,orderedQueryTooEarly,orderedValue[0]);
        }
        std::printf("PASS MI raster mode=%ls route=%ls frames=4 pid=%lu\n",mode.c_str(),route.c_str(),GetCurrentProcessId());
        DestroyWindow(hwnd);return 0;
    } catch(const std::exception& error){std::fprintf(stderr,"FAIL MI raster: %s\n",error.what());return 1;}
}
