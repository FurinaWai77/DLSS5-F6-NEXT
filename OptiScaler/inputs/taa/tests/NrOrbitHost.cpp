#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <resource_tracking/DrawObservation_Dx11.h>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using Microsoft::WRL::ComPtr;

static void Check(bool ok, const char* label) { if (!ok) throw std::runtime_error(label); }
static void Hr(HRESULT result) { if (FAILED(result)) { std::fprintf(stderr,"HRESULT 0x%08lx\n",result); throw std::runtime_error("D3D call failed"); } }
static ComPtr<ID3DBlob> Compile(const char* text, const char* profile) {
    ComPtr<ID3DBlob> result,errors;
    Hr(D3DCompile(text,std::strlen(text),"TAA hook host",nullptr,nullptr,"main",profile,D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&result,&errors));
    return result;
}

static void Replay(unsigned width, unsigned height, unsigned sourceFrames, unsigned timingFrames, bool capture) {
    const size_t plane = size_t(width)*height;
    Check(std::filesystem::file_size("grass-input.bin")==sourceFrames*plane*16,"input size");
    const auto frames = timingFrames ? timingFrames : sourceFrames;
    auto pixel=Compile("struct O{float4 color:SV_Target0;float4 history:SV_Target1;};O main(float4 p:SV_Position){O o;o.color=float4(1,0,1,1);o.history=float4(0,1,0,1);return o;}","ps_5_0");
    auto vertex=Compile("float4 main(uint id:SV_VertexID):SV_Position{return float4(float2((id<<1)&2,id&2)*float2(2,-2)+float2(-1,1),0,1);}","vs_5_0");
    {
        std::ofstream profile("taa-profile.ini");
        profile<<"[TAA.Profile]\nSchema=1\nStage=pixel\nShaderHash="<<std::hex<<DrawObservationDx11::ShaderByteHash(pixel->GetBufferPointer(),pixel->GetBufferSize())
            <<"\nColorSlot=2\nDepthSlot=0\nMotionSlot=1\nOutputSlot=0\nMotionEncoding=linear\nMotionUnits=pixels\nMotionScaleX=1\nMotionScaleY=1\nMotionJittered=false\nJitterSlot=0\nJitterOffsetX=0\nJitterOffsetY=4\nJitterUnits=pixels\nJitterScaleX=1\nJitterScaleY=1\nDepthInverted=true\nHDR=false\nHistory=preserve-original\nThreadsX=8\nThreadsY=8\n";
        Check(bool(profile),"profile write");
    }
    const auto module=LoadLibraryW(L".\\OptiScaler.dll"); Check(module!=nullptr,"load local F6");
    using ReadStage=int(*)(unsigned,unsigned);
    const auto readStage=capture ? reinterpret_cast<ReadStage>(GetProcAddress(module,"F6SceneLightRead")) : nullptr;
    Check(!capture || readStage,"diagnostic DLL does not export same-source capture");
    std::this_thread::sleep_for(std::chrono::seconds(1));
    HWND window=CreateWindowExW(0,L"STATIC",L"F6 grass fixture",WS_OVERLAPPEDWINDOW,0,0,width,height,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    Check(window!=nullptr,"hidden fixture window");
    DXGI_SWAP_CHAIN_DESC chainDesc{};chainDesc.BufferDesc.Width=width;chainDesc.BufferDesc.Height=height;
    chainDesc.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;chainDesc.BufferCount=2;chainDesc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
    chainDesc.OutputWindow=window;chainDesc.SampleDesc.Count=1;chainDesc.Windowed=TRUE;
    ComPtr<ID3D11Device> device;ComPtr<ID3D11DeviceContext> context;ComPtr<IDXGISwapChain> chain;
    Hr(D3D11CreateDeviceAndSwapChain(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&chainDesc,&chain,&device,nullptr,&context));
    ComPtr<ID3D11VertexShader> vs;ComPtr<ID3D11PixelShader> ps;
    Hr(device->CreateVertexShader(vertex->GetBufferPointer(),vertex->GetBufferSize(),nullptr,&vs));Hr(device->CreatePixelShader(pixel->GetBufferPointer(),pixel->GetBufferSize(),nullptr,&ps));
    auto texture=[&](DXGI_FORMAT format, bool staging=false){
        D3D11_TEXTURE2D_DESC desc{};desc.Width=width;desc.Height=height;desc.Format=format;desc.MipLevels=desc.ArraySize=desc.SampleDesc.Count=1;
        desc.Usage=staging?D3D11_USAGE_STAGING:D3D11_USAGE_DEFAULT;desc.CPUAccessFlags=staging?D3D11_CPU_ACCESS_READ:0;
        desc.BindFlags=staging?0:D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS;
        ComPtr<ID3D11Texture2D> item;Hr(device->CreateTexture2D(&desc,nullptr,&item));return item;
    };
    std::array<ComPtr<ID3D11Texture2D>,3> inputs{texture(DXGI_FORMAT_R32_FLOAT),texture(DXGI_FORMAT_R16G16_FLOAT),texture(DXGI_FORMAT_R16G16B16A16_FLOAT)};
    auto target=texture(DXGI_FORMAT_R16G16B16A16_FLOAT), auxiliary=texture(DXGI_FORMAT_R16G16B16A16_FLOAT), readback=texture(DXGI_FORMAT_R16G16B16A16_FLOAT,true);
    std::array<ComPtr<ID3D11ShaderResourceView>,3> views;
    for (unsigned slot=0;slot<inputs.size();++slot) Hr(device->CreateShaderResourceView(inputs[slot].Get(),nullptr,&views[slot]));
    ComPtr<ID3D11RenderTargetView> targetRtv,auxRtv;Hr(device->CreateRenderTargetView(target.Get(),nullptr,&targetRtv));Hr(device->CreateRenderTargetView(auxiliary.Get(),nullptr,&auxRtv));
    D3D11_BUFFER_DESC cbDesc{};cbDesc.ByteWidth=16;cbDesc.BindFlags=D3D11_BIND_CONSTANT_BUFFER;cbDesc.Usage=D3D11_USAGE_DYNAMIC;cbDesc.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
    ComPtr<ID3D11Buffer> constants;Hr(device->CreateBuffer(&cbDesc,nullptr,&constants));
    D3D11_DEPTH_STENCIL_DESC ds{};ds.DepthFunc=D3D11_COMPARISON_ALWAYS;ComPtr<ID3D11DepthStencilState> noDepth;Hr(device->CreateDepthStencilState(&ds,&noDepth));
    D3D11_VIEWPORT viewport{0,0,float(width),float(height),0,1};
    std::ifstream input("grass-input.bin",std::ios::binary);std::ofstream output("grass-output.rgba16f",std::ios::binary);
    std::vector<unsigned char> frame(plane*16),zero(plane*4);
    constexpr unsigned warmup=16;
    for (unsigned index=0; index<frames+warmup; ++index) {
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::microseconds(33333);
        if (!index || index>warmup) {
            if (timingFrames && index>warmup && (index-warmup)%sourceFrames==0) input.seekg(0);
            Check(bool(input.read(reinterpret_cast<char*>(frame.data()),frame.size())),"read source");
        }
        context->ClearState();context->UpdateSubresource(inputs[2].Get(),0,nullptr,frame.data(),width*8,0);
        context->UpdateSubresource(inputs[0].Get(),0,nullptr,frame.data()+plane*8,width*4,0);
        context->UpdateSubresource(inputs[1].Get(),0,nullptr,index<=warmup?zero.data():frame.data()+plane*12,width*4,0);
        D3D11_MAPPED_SUBRESOURCE mapped{};Hr(context->Map(constants.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&mapped));std::memset(mapped.pData,0,16);context->Unmap(constants.Get(),0);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);context->VSSetShader(vs.Get(),nullptr,0);context->PSSetShader(ps.Get(),nullptr,0);
        ID3D11ShaderResourceView* srvs[]{views[0].Get(),views[1].Get(),views[2].Get()};context->PSSetShaderResources(0,3,srvs);context->PSSetConstantBuffers(0,1,constants.GetAddressOf());
        ID3D11RenderTargetView* rtvs[]{targetRtv.Get(),auxRtv.Get()};context->OMSetRenderTargets(2,rtvs,nullptr);context->OMSetDepthStencilState(noDepth.Get(),0);context->RSSetViewports(1,&viewport);
        if (capture && index>=warmup) Check(readStage(1,index-warmup)==1,"arm one exact source");
        context->Draw(3,0);context->ClearState();Hr(chain->Present(0,0));
        context->CopyResource(readback.Get(),target.Get());Hr(context->Map(readback.Get(),0,D3D11_MAP_READ,0,&mapped));
        if (index>=warmup) {
            const auto* bytes=static_cast<const char*>(mapped.pData);
            const auto* probe=reinterpret_cast<const uint16_t*>(bytes+(height/2)*mapped.RowPitch+(width/2)*8);
            Check(!(probe[0]==0x3c00 && !probe[1] && probe[2]==0x3c00),"TAA replacement missing");
            if (!timingFrames || index+1==frames+warmup)
                for (unsigned row=0;row<height;++row) output.write(bytes+row*mapped.RowPitch,width*8);
            Check(bool(output),"write actual target");
        }
        context->Unmap(readback.Get(),0);
        if (capture && index>=warmup) {
            const auto end=GetTickCount64()+5000; int status;
            while ((status=readStage(0,index-warmup))==0 && GetTickCount64()<end) Sleep(1);
            Check(status==1,"same-source fence or readback failed");
        }
        std::this_thread::sleep_until(deadline);
    }
    output.close();Check(std::filesystem::file_size("grass-output.rgba16f")==size_t(timingFrames ? 1 : frames)*plane*8,"output size");
    std::printf("PASS %u source frames %ux%u\n",frames,width,height);std::fflush(stdout);ExitProcess(0);
}

int main(int argc,char** argv) {
    try {
        const bool capture=argc==5 && std::string(argv[4])=="--stages";
        Check(argc==4 || capture || (argc==6 && std::string(argv[4])=="--timing-frames"),"usage: NrOrbitHost width height frames [--timing-frames N | --stages]");
        unsigned width=std::stoul(argv[1]),height=std::stoul(argv[2]),frames=std::stoul(argv[3]);
        Check(width && width<=4096 && height && height<=4096 && frames && frames<=10000,"invalid dimensions or frame count");
        const auto timingFrames=argc==6 ? std::stoul(argv[5]) : 0u;
        Check(argc!=6 || (timingFrames>=frames && timingFrames<=10000),"invalid timing frame count");
        Replay(width,height,frames,timingFrames,capture);return 0;
    } catch(const std::exception& error) {std::fprintf(stderr,"FAIL: %s\n",error.what());return 1;}
}
