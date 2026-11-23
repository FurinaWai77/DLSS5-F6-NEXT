// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace {
void WriteHealthbarIni(std::ostream& ini, std::uint64_t probe, std::uint64_t actor, std::uint64_t vertex)
{
    // Keep the source compute programs intact. Only the ingress and the
    // output probe are synthetic; this is not a complete ZZMI Core.
    std::ifstream source("hp.ini");
    Check(bool(source),"original hp.ini fixture input");
    std::string line;
    bool copy=false;
    unsigned sections=0;
    ini << "[Include]\ninclude=fixture-healthbar.ini\n";
    while(std::getline(source,line)) {
        if(!line.empty()&&line.front()=='[') {
            copy=line=="[Resource.UAV]"||line=="[CustomShader.OrderIds]"||line=="[CustomShader.SummHp]";
            if(copy) ++sections;
        }
        if(copy) ini << line << '\n';
    }
    Check(sections==3,"authentic compute section closure");
    std::ofstream deps("fixture-healthbar.ini");
    deps << "namespace = Healthbar\n[Constants]\nglobal $character_id=0\n";
    ini << R"ini(
[Constants]
global $character_counter=0
global $pending=0
global $hp=-1
global $ids=-1
[Present]
if $pending
    store=$hp,Resource.UAV,7
    store=$ids,Resource.UAV,15
    $pending=0
endif
post clear=Resource.UAV
[ShaderOverrideActorVS]
)ini" << "hash=" << std::hex << vertex << std::dec << R"ini(
filter_index=8681.594
[ShaderOverrideActors]
)ini" << "hash=" << std::hex << actor << std::dec << R"ini(
if vs == 8681.594 && index_count == 6 && ps-t0->Width == 512 && ps-t0->Height == 512 && ps-t0->Format == DXGI_FORMAT_BC3_UNORM_SRGB && ps-t0->Mips == 1
    store=$character_counter,ps-cb1,0
    store=$\Healthbar\character_id,ps-cb1,1
    run=CustomShader.SummHp
    run=CustomShader.OrderIds
    $pending=1
endif
[ShaderOverrideFixture]
)ini" << "hash=" << std::hex << probe << std::dec << R"ini(
handling=skip
x0=$ids
y0=($hp >> 14) & 127
z0=($hp >> 7) & 127
w0=$hp & 127
draw=from_caller
)ini";
}

template<class Snapshot>
void RunHealthbar(ID3D11Device* device, ID3D11DeviceContext* context, IDXGISwapChain1* chain,
    ID3D11VertexShader* vs, ID3D11PixelShader* probe, ID3D11InputLayout* layout, ID3DBlob* actorCode,
    ID3D11Buffer* indices, ID3D11ShaderResourceView* image, ID3D11RenderTargetView* output,
    ID3D11RasterizerState* rs, ID3D11DepthStencilState* ds,
    gimi::runtime::ReadCaptureAtQuiescentPointV1 read, Snapshot snapshot)
{
    const auto makeBuffer=[&](const void* data,UINT size,UINT flags,UINT misc=0,UINT stride=0) {
        const D3D11_BUFFER_DESC desc{size,D3D11_USAGE_DEFAULT,flags,0,misc,stride};
        const D3D11_SUBRESOURCE_DATA initial{data,0,0};
        ComPtr<ID3D11Buffer> result;Hr(device->CreateBuffer(&desc,&initial,&result));return result;
    };
    ComPtr<ID3D11PixelShader> actor;
    Hr(device->CreatePixelShader(actorCode->GetBufferPointer(),actorCode->GetBufferSize(),nullptr,&actor));
    // Typeless resource with typed sRGB SRV distinguishes resource format
    // from the effective binding format. Use full extent and a single mip.
    const D3D11_TEXTURE2D_DESC td{512,512,1,1,DXGI_FORMAT_BC3_TYPELESS,{1,0},D3D11_USAGE_IMMUTABLE,D3D11_BIND_SHADER_RESOURCE,0,0};
    const std::vector<unsigned char> blocks(512*512);
    const D3D11_SUBRESOURCE_DATA initial{blocks.data(),512*4,0};
    ComPtr<ID3D11Texture2D> tex;Hr(device->CreateTexture2D(&td,&initial,&tex));
    D3D11_SHADER_RESOURCE_VIEW_DESC vd{};vd.Format=DXGI_FORMAT_BC3_UNORM_SRGB;
    vd.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2D;vd.Texture2D.MipLevels=1;
    ComPtr<ID3D11ShaderResourceView> bars;Hr(device->CreateShaderResourceView(tex.Get(),&vd,&bars));

    constexpr UINT stride=sizeof(Vertex),offset=2*sizeof(Vertex),cbStart=16,cbCount=32,savedStart=32,savedCount=16;
    const auto makeVertices=[&](int x) {
        std::array<Vertex,26> vertices{};vertices[0].x=-900;vertices[2].x=-800;
        for(unsigned i=0;i<3;++i) {
            std::copy(Full.begin(),Full.end(),vertices.begin()+8+6*i);
            vertices[8+6*i].x=static_cast<float>(x);
        }
        return vertices;
    };
    const auto initialVertices=makeVertices(-1);
    const auto probeVb=makeBuffer(initialVertices.data(),sizeof(initialVertices),D3D11_BIND_VERTEX_BUFFER);
    const auto gameVb=makeBuffer(initialVertices.data(),sizeof(initialVertices),D3D11_BIND_VERTEX_BUFFER);
    using ConstantData=std::array<std::array<float,4>,64>;
    const ConstantData zero{};
    const auto savedCb=makeBuffer(zero.data(),sizeof(zero),D3D11_BIND_CONSTANT_BUFFER);
    const std::array<unsigned,4> uavInitial{};
    const auto unrelated=makeBuffer(uavInitial.data(),sizeof(uavInitial),D3D11_BIND_UNORDERED_ACCESS,D3D11_RESOURCE_MISC_BUFFER_STRUCTURED,4);
    D3D11_UNORDERED_ACCESS_VIEW_DESC uv{};uv.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;uv.Buffer.NumElements=4;
    ComPtr<ID3D11UnorderedAccessView> savedUav;Hr(device->CreateUnorderedAccessView(unrelated.Get(),&uv,&savedUav));
    const auto shader=Compile("[numthreads(1,1,1)]void main(){}","cs_5_0");
    ComPtr<ID3D11ComputeShader> savedShader;Hr(device->CreateComputeShader(shader->GetBufferPointer(),shader->GetBufferSize(),nullptr,&savedShader));
    ComPtr<ID3D11DeviceContext1> range;Hr(context->QueryInterface(IID_PPV_ARGS(&range)));
    D3D11_FEATURE_DATA_D3D11_OPTIONS options{};
    Hr(device->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS,&options,sizeof(options)));
    Check(options.ConstantBufferOffsetting,"hardware supports fixture CB range control");
    const auto bindGameCompute=[&] {
        auto* cb=savedCb.Get();auto* uav=savedUav.Get();
        context->CSSetShader(savedShader.Get(),nullptr,0);context->CSSetUnorderedAccessViews(0,1,&uav,nullptr);
        context->CSSetShaderResources(0,1,&image);context->CSSetShaderResources(120,1,&image);
        range->CSSetConstantBuffers1(1,1,&cb,&savedStart,&savedCount);
    };
    const auto restored=[&] {
        ComPtr<ID3D11ComputeShader> actualShader;ComPtr<ID3D11UnorderedAccessView> actualUav;
        ComPtr<ID3D11ShaderResourceView> actualT0,actualT120;ComPtr<ID3D11Buffer> actualCb;
        UINT start=0,count=0;
        context->CSGetShader(&actualShader,nullptr,nullptr);context->CSGetUnorderedAccessViews(0,1,&actualUav);
        context->CSGetShaderResources(0,1,&actualT0);context->CSGetShaderResources(120,1,&actualT120);
        range->CSGetConstantBuffers1(1,1,&actualCb,&start,&count);
        if(!(actualShader==savedShader&&actualUav==savedUav&&actualT0.Get()==image&&actualT120.Get()==image&&
            actualCb==savedCb&&start==savedStart&&count==savedCount)) {
            std::printf("CS restored shader=%u uav=%u t0=%u t120=%u cb=%u first=%u size=%u\n",
                unsigned(actualShader==savedShader),unsigned(actualUav==savedUav),unsigned(actualT0.Get()==image),
                unsigned(actualT120.Get()==image),unsigned(actualCb==savedCb),start,count);
            Check(false,"compute restored game CS bindings and ranges");
        }
    };
    const auto setup=[&](ID3D11PixelShader* ps,ID3D11ShaderResourceView* srv,ID3D11Buffer* vb) {
        const D3D11_VIEWPORT viewport{0,0,64,64,0,1};
        context->OMSetRenderTargets(1,&output,nullptr);context->RSSetViewports(1,&viewport);
        context->RSSetState(rs);context->OMSetDepthStencilState(ds,0);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);context->IASetInputLayout(layout);
        context->IASetVertexBuffers(0,1,&vb,&stride,&offset);context->IASetIndexBuffer(indices,DXGI_FORMAT_R16_UINT,0);
        context->VSSetShader(vs,nullptr,0);context->PSSetShader(ps,nullptr,0);context->PSSetShaderResources(0,1,&srv);
    };
    bool warming=true;
    const auto drawActor=[&](unsigned slot,unsigned total,unsigned hp,unsigned id,int x,ID3D11ShaderResourceView* srv) {
        const auto vertices=makeVertices(x);
        context->UpdateSubresource(gameVb.Get(),0,nullptr,vertices.data(),0,0);
        setup(actor.Get(),srv,gameVb.Get());bindGameCompute();restored();
        ConstantData data{};data[cbStart][0]=static_cast<float>(total);data[cbStart][1]=static_cast<float>(id);
        data[cbStart+11][2]=static_cast<float>(hp)/100.0f;data[cbStart+12][2]=.5f;
        const auto constant=makeBuffer(data.data(),sizeof(data),D3D11_BIND_CONSTANT_BUFFER);
        auto* b=constant.Get();range->PSSetConstantBuffers1(1,1,&b,&cbStart,&cbCount);
        const auto before=snapshot();context->DrawIndexed(6,0,static_cast<INT>(6*(slot+1)));const auto after=snapshot();
        if(warming) {
            gimi::runtime::CaptureDiagnostics info;read(device,actor.Get(),indices,&info);
            std::printf("actor physical=%llu mi=%llu matched=%llu executed=%llu unknown=%llu err=%u/%u %s\n",
                after.scene-before.scene,after.miScene-before.miScene,info.matched,info.executed,info.unknown,
                info.lastExecution,info.lastPrepare,info.message);
        }
        Check(after.scene==before.scene+1,"original actor draw occurs once");restored();
    };
    originalSetPixelViews=reinterpret_cast<SetPixelViewsFunction>((*reinterpret_cast<void***>(context))[8]);
    Check(DetourTransactionBegin()==NO_ERROR&&DetourUpdateThread(GetCurrentThread())==NO_ERROR&&
        DetourAttach(reinterpret_cast<PVOID*>(&originalSetPixelViews),reinterpret_cast<PVOID>(&CaptureParameterBinding))==NO_ERROR&&
        DetourTransactionCommit()==NO_ERROR,"observe actual result parameter page");
    const auto readProbe=[&] {
        setup(probe,image,probeVb.Get());parameterReaderCount=0;context->Draw(6,6);
        if(!parameterReaderCount) {
            gimi::runtime::CaptureDiagnostics info;read(device,probe,indices,&info);
            std::printf("probe unavailable: %s\n",info.message);return std::array<float,4>{-2,-2,-2,-2};
        }
        return ReadParameters(device,context,parameterReaders[0].Get());
    };
    Hr(chain->Present(0,0));
    // Exact original raster pipelines and the float-copy shape are prepared
    // at Present. Ignore those intentional misses before measuring frames.
    bool ready=false;
    for(unsigned n=0;n<12&&!ready;++n) {
        drawActor(0,1,55,4,17,bars.Get());Hr(chain->Present(0,0));
        const auto v=readProbe();ready=v[0]==262144.f&&v[1]==55.f&&v[2]==100.f&&v[3]==100.f;
        gimi::runtime::CaptureDiagnostics info;read(device,actor.Get(),indices,&info);
        std::printf("healthbar warmup=%u values=%g,%g,%g,%g err=%u/%u %s\n",n,v[0],v[1],v[2],v[3],info.lastExecution,info.lastPrepare,info.message);
        Hr(chain->Present(0,0));
    }
    Check(ready,"actual healthbar GPU dispatch and Present store ready");
    warming=false;
    const auto verify=[&](const std::array<float,4>& expected) {
        Hr(chain->Present(0,0));const auto value=readProbe();
        std::printf("healthbar packed_id=%g hp=%g,%g,%g\n",value[0],value[1],value[2],value[3]);
        Check(value==expected,"fresh GPU results match independent ordered actor oracle");
    };
    drawActor(0,3,25,7,300,bars.Get());drawActor(1,3,100,2,-12,bars.Get());drawActor(2,3,50,9,200,bars.Get());
    verify({133383.f,100.f,50.f,25.f});
    drawActor(0,2,77,8,20,bars.Get());drawActor(1,2,34,3,-8,bars.Get());verify({198656.f,34.f,77.f,100.f});
    drawActor(0,1,82,5,-10,bars.Get());verify({327680.f,82.f,100.f,100.f});
    drawActor(0,1,23,1,4,image);verify({327680.f,82.f,100.f,100.f}); // wrong metadata, no store
    Check(DetourTransactionBegin()==NO_ERROR&&DetourUpdateThread(GetCurrentThread())==NO_ERROR&&
        DetourDetach(reinterpret_cast<PVOID*>(&originalSetPixelViews),reinterpret_cast<PVOID>(&CaptureParameterBinding))==NO_ERROR&&
        DetourTransactionCommit()==NO_ERROR,"detach result parameter observation");
}
}
