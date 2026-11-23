#include <mods/gimi/GimiResources.h>
#include <d3dcompiler.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>

using Microsoft::WRL::ComPtr;
namespace
{
void Require(bool pass, const char* why) { if (!pass) throw std::runtime_error(why); }
void Check(HRESULT status) { Require(SUCCEEDED(status), "D3D11 mesh fixture failed"); }
template<class Element> std::vector<Element> Read(const std::filesystem::path& path)
{
    std::ifstream stream(path,std::ios::binary|std::ios::ate);
    const std::streamoff bytes=stream.tellg();
    Require(bytes>0 && bytes%sizeof(Element)==0,"Unexpected package element size");
    std::vector<Element> data(static_cast<size_t>(bytes)/sizeof(Element)); stream.seekg(0);
    Require(bool(stream.read(reinterpret_cast<char*>(data.data()),bytes)),"Cannot read package asset");
    return data;
}
struct Blend { std::array<float,4> weights; std::array<UINT,4> indices; };
using Position=std::array<float,10>;
using Matrix=std::array<float,16>;
using Vector=std::array<float,4>;
ComPtr<ID3D11Buffer> Buffer(ID3D11Device* device, UINT bytes, UINT bind, UINT stride, const void* data)
{
    const D3D11_BUFFER_DESC desc{bytes,D3D11_USAGE_DEFAULT,bind,0,stride?UINT(D3D11_RESOURCE_MISC_BUFFER_STRUCTURED):0,stride};
    const D3D11_SUBRESOURCE_DATA initial{data,0,0}; ComPtr<ID3D11Buffer> result;
    Check(device->CreateBuffer(&desc,data?&initial:nullptr,&result)); return result;
}
void Part(ID3D11Device* device, ID3D11DeviceContext* context, const gimi::Dx11StaticResources& statics,
    std::string_view part, UINT expectedCount)
{
    const auto& plan=statics.Files()->Commands();
    const auto resource=[&](std::string_view ending, UINT stride) {
        for(gimi::Id index=0;index<plan.Resources().size();++index) {
            const auto& spec=plan.Resources()[index];
            if(!spec.name.ends_with(gimi::LowerAscii(std::string(part)+std::string(ending)))) continue;
            gimi::Dx11LeaseView view; Require(statics.Get(index,view)&&view.srv&&view.buffer,"Missing production structured SRV");
            D3D11_BUFFER_DESC desc{}; view.buffer->GetDesc(&desc);
            D3D11_SHADER_RESOURCE_VIEW_DESC srv{}; view.srv->GetDesc(&srv);
            Require(desc.StructureByteStride==stride && desc.ByteWidth==stride*expectedCount &&
                desc.BindFlags==D3D11_BIND_SHADER_RESOURCE && srv.Format==DXGI_FORMAT_UNKNOWN &&
                srv.Buffer.FirstElement==0 && srv.Buffer.NumElements==expectedCount,"Incorrect mesh view range");
            return std::pair{spec.filename,view.srv};
        }
        throw std::runtime_error("Mesh input missing");
    };
    const auto position=resource("PositionCS",40), blend=resource("BlendCS",32);
    const auto vertices=Read<Position>(position.first); const auto influences=Read<Blend>(blend.first);
    const auto count=static_cast<UINT>(vertices.size()); Require(count==expectedCount && influences.size()==count,"Vertex count");
    UINT maxBone=0; for(const auto& skin:influences) for(const auto bone:skin.indices) maxBone=(std::max)(bone,maxBone);
    Require(maxBone<65535,"Invalid fixture bone palette");
    const auto bytes=(count+1)*UINT(sizeof(Position));
    std::vector<Position> untouched(count+1); for(auto& sentinel:untouched) sentinel.fill(-123.5f);
    const auto target=Buffer(device,bytes,D3D11_BIND_UNORDERED_ACCESS,4,untouched.data());
    ComPtr<ID3D11UnorderedAccessView> output; Check(device->CreateUnorderedAccessView(target.Get(),nullptr,&output));
    D3D11_BUFFER_DESC stagingDesc{bytes,D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0,0};
    ComPtr<ID3D11Buffer> readback; Check(device->CreateBuffer(&stagingDesc,nullptr,&readback));
    for(unsigned pose=0;pose<2;++pose) {
        const UINT slot=pose?2:0;
        std::array<std::array<UINT,4>,6> constants{}; constants[4][slot]=1;
        const auto cb=Buffer(device,sizeof(constants),D3D11_BIND_CONSTANT_BUFFER,0,&constants);
        std::vector<Matrix> bones(maxBone+2);
        const auto translation=[pose](UINT bone,unsigned axis) { return (0.08f+0.03f*float(pose))*float(axis+1)+0.001f*float((bone+axis)%13); };
        for(UINT bone=0;bone<bones.size();++bone) for(unsigned axis=0;axis<3;++axis) {
            bones[bone][axis*4+axis]=1; bones[bone][12+axis]=translation(bone,axis);
        }
        const auto palette=Buffer(device,UINT(bones.size()*sizeof(Matrix)),D3D11_BIND_SHADER_RESOURCE,64,bones.data());
        ComPtr<ID3D11ShaderResourceView> matrices; Check(device->CreateShaderResourceView(palette.Get(),nullptr,&matrices));
        const Vector image{float(count),float(10+slot),0,0};
        D3D11_TEXTURE1D_DESC desc{1,1,1,DXGI_FORMAT_R32G32B32A32_FLOAT,D3D11_USAGE_IMMUTABLE,D3D11_BIND_SHADER_RESOURCE,0,0};
        const D3D11_SUBRESOURCE_DATA initial{&image,sizeof(image),0}; ComPtr<ID3D11Texture1D> params;
        ComPtr<ID3D11ShaderResourceView> view; Check(device->CreateTexture1D(&desc,&initial,&params)); Check(device->CreateShaderResourceView(params.Get(),nullptr,&view));
        ID3D11ShaderResourceView* readers[]{position.second,blend.second,matrices.Get()};
        context->CSSetShaderResources(20,3,readers); context->CSSetShaderResources(120,1,view.GetAddressOf()); context->CSSetConstantBuffers(0,1,cb.GetAddressOf());
        ID3D11UnorderedAccessView* none=nullptr;
        const auto dispatch=[&](UINT boundSlot) {
            context->UpdateSubresource(target.Get(),0,nullptr,untouched.data(),0,0);
            context->CSSetUnorderedAccessViews(boundSlot,1,output.GetAddressOf(),nullptr); context->Dispatch((count+63)/64,1,1);
            context->CSSetUnorderedAccessViews(boundSlot,1,&none,nullptr); context->CopyResource(readback.Get(),target.Get());
            D3D11_MAPPED_SUBRESOURCE mapped{}; Check(context->Map(readback.Get(),0,D3D11_MAP_READ,0,&mapped));
            std::vector<Position> result(count+1); std::memcpy(result.data(),mapped.pData,bytes); context->Unmap(readback.Get(),0); return result;
        };
        Require(dispatch(slot+1)==untouched,"Non-target output was modified");
        const auto actual=dispatch(slot); Require(actual.back()==untouched.back(),"Out-of-range vertex was modified");
        float maximumError=0;
        for(UINT index=0;index<count;++index) {
            Position expected=vertices[index]; const auto& skin=influences[index];
            float sum=0; for(auto weight:skin.weights) sum+=weight;
            for(unsigned axis=0;axis<3;++axis) {
                expected[axis]*=sum;
                for(unsigned lane=0;lane<4;++lane) expected[axis]+=skin.weights[lane]*translation(skin.indices[lane]+1,axis);
            }
            for(const unsigned first:{3u,6u}) {
                const auto length=std::sqrt(expected[first]*expected[first]+expected[first+1]*expected[first+1]+expected[first+2]*expected[first+2]);
                for(unsigned axis=0;axis<3;++axis) expected[first+axis]=length>0 && sum!=0?expected[first+axis]*std::copysign(1.f,sum)/length:0;
            }
            for(unsigned component=0;component<10;++component) {
                if(!std::isfinite(actual[index][component])) {
                    const auto first=component<6?3u:6u;
                    Require(component>=3&&component<9&&std::isnan(actual[index][component])&&expected[first]==0&&expected[first+1]==0&&expected[first+2]==0,
                        "Unexpected non-finite skinning output");
                    continue;
                }
                maximumError=(std::max)(maximumError,std::abs(actual[index][component]-expected[component]));
            }
        }
        std::cout<<part<<" vertices="<<count<<" groups="<<(count+63)/64<<" uav="<<slot<<" maxError="<<maximumError<<'\n';
        Require(maximumError<0.0001f,"GPU vertices differ from independently weighted CPU pose");
    }
}
}
int wmain(int argc,wchar_t** argv)
{
    try {
        Require(argc==4,"Expected fixture directory, Core CS, driver");
        gimi::LoadRequest input; input.root=argv[1]; input.files={"mesh.ini"}; const auto loaded=gimi::LoadConfig(input); Require(bool(loaded),"Resource import failed");
        gimi::CompileRequest compile; compile.config=loaded.config; compile.entries={"commandlistinputs"}; const auto result=gimi::CompilePlan(compile);
        if (!result) throw std::runtime_error(result.diagnostics.front().message);
        const auto files=gimi::PreloadResources(result.plan); if (!files) throw std::runtime_error(files.diagnostics.front().message);
        ComPtr<ID3D11Device> device; ComPtr<ID3D11DeviceContext> context;
        Check(D3D11CreateDevice(nullptr,std::wstring_view(argv[3])==L"warp"?D3D_DRIVER_TYPE_WARP:D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&context));
        const auto resources=gimi::CreateDx11Resources(files.files,device.Get(),1,1); if(!resources) throw std::runtime_error(resources.diagnostics.front().message);
        ComPtr<ID3DBlob> bytes,errors; Check(D3DCompileFromFile(argv[2],nullptr,nullptr,"main","cs_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&bytes,&errors));
        ComPtr<ID3D11ComputeShader> shader; Check(device->CreateComputeShader(bytes->GetBufferPointer(),bytes->GetBufferSize(),nullptr,&shader)); context->CSSetShader(shader.Get(),nullptr,0);
        Part(device.Get(),context.Get(),*resources.resources,"Hair",5103); Part(device.Get(),context.Get(),*resources.resources,"Face",4285);
        Part(device.Get(),context.Get(),*resources.resources,"Body",207504); return 0;
    } catch(const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
