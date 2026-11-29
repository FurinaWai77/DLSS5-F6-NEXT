// SPDX-License-Identifier: GPL-3.0-or-later
// Included by raster_host.cpp after its D3D and fixture helpers.

ComPtr<ID3D11ShaderResourceView> VodyanitsaReference(ID3D11Device* device,
    const char* filename = "expected-vodyanitsa.dds")
{
    // Read the shipped single-mip BC7 sRGB file independently of F6's DDS decoder.
    std::array<std::uint32_t, 37> header{};
    std::ifstream file(filename, std::ios::binary);
    file.read(reinterpret_cast<char*>(header.data()), sizeof(header));
    const UINT width = header[4], height = header[3];
    Check(bool(file) && header[0] == 0x20534444 && width && height && width <= 4096 && height <= 4096 &&
        width % 4 == 0 && height % 4 == 0 &&
        header[7] == 1 && header[21] == 0x30315844 && header[32] == DXGI_FORMAT_BC7_UNORM_SRGB &&
        header[33] == D3D11_RESOURCE_DIMENSION_TEXTURE2D && header[35] == 1, "original Vodyanitsa DDS header");
    const UINT pitch = width / 4 * 16;
    std::vector<unsigned char> texels(pitch * (height / 4));
    file.read(reinterpret_cast<char*>(texels.data()), texels.size());
    Check(bool(file) && file.peek() == EOF, "original Vodyanitsa DDS payload");
    const D3D11_TEXTURE2D_DESC desc{width, height, 1, 1, DXGI_FORMAT_BC7_UNORM_SRGB, {1, 0},
        D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
    const D3D11_SUBRESOURCE_DATA data{texels.data(), pitch, 0};
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> result;
    Hr(device->CreateTexture2D(&desc, &data, &texture));
    Hr(device->CreateShaderResourceView(texture.Get(), nullptr, &result));
    return result;
}

struct VodyanitsaPart
{
    const char* mesh;
    const char* material;
    UINT vertices, first, indexCount;
    std::uint32_t fixtureKey;
    std::array<std::pair<UINT, UINT>, 2> draws; // count, first in the shipped IB
};

// Fixture keys put the synthetic caller IB in the same hash family as the
// original rule. The reference draw uses the original package's IB and DDS.
constexpr VodyanitsaPart VodyanitsaParts[]{
    {"Hair", "HairA", 3229, 0, 11535, 0x2b7a0fa3, {{{11535,0},{}}}},
    {"Eye", "EyeA", 316, 0, 1176, 0xd1d21a22, {{{1176,0},{}}}},
    {"Head", "HeadA", 68, 0, 240, 0x3922f2d3, {{{240,0},{}}}},
    {"Accessory", "AccessoryA", 2191, 0, 5724, 0x809a4836, {{{5724,0},{}}}},
    {"Upperbody", "UpperbodyA", 27718, 0, 25002, 0x6cdd291e, {{{25002,0},{}}}},
    {"Upperbody", "UpperbodyB", 27718, 25002, 17385, 0xbec58168, {{{8535,0},{4866,12519}}}},
    {"Upperbody", "UpperbodyD", 27718, 46005, 65691, 0xbb09724a, {{{32964,0},{21423,44268}}}},
    {"Upperbody", "UpperbodyF", 27718, 70257, 48, 0x91737c94, {{{48,0},{}}}},
    {"Lowerbody", "LowerbodyA", 9864, 0, 8448, 0xb06bf7e4, {}},
    {"Lowerbody", "LowerbodyC", 9864, 22887, 29676, 0x61640746, {{{29676,0},{}}}},
};

template<typename T>
std::vector<T> ReadVodyanitsaAsset(const char* name, std::size_t count)
{
    std::vector<T> data(count);
    std::ifstream file(name, std::ios::binary);
    file.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(count * sizeof(T)));
    Check(bool(file) && file.peek() == EOF, "original Vodyanitsa mesh file length");
    return data;
}

template<class Compile>
auto CompileVodyanitsaSkinningShader(Compile compile, bool tbuffer)
{
    return compile(tbuffer ?
        "tbuffer Bones : register(t3) { float4 transforms[16]; float4 unusedPalette[240]; };"
        "float4 main(float2 p:POSITION,float4 w:BLENDWEIGHT,uint4 j:BLENDINDICES):SV_Position {"
        "float2 delta=w.x*transforms[j.x&15].xy+w.y*transforms[j.y&15].xy+"
        "w.z*transforms[j.z&15].xy+w.w*transforms[j.w&15].xy;"
        "return float4(float2(p.x,p.y-1.39453125)*78+delta+transforms[0].zw,0,1);}" :
        "float4 main(float2 p:POSITION,float4 w:BLENDWEIGHT,uint4 j:BLENDINDICES):SV_Position {"
        "float dx=dot(w,float4(j&15))/32.0;return float4(p.x*78+dx,(p.y-1.39453125)*78,0,1);}","vs_4_0");
}

ComPtr<ID3D11Buffer> CreateVodyanitsaResizeFixtureOutput(ID3D11Device* device)
{
    std::array<std::array<float,10>,6> initial{};
    constexpr std::uint32_t streamKey=0x0525ea2f;
    std::memcpy(&initial.back()[9],&streamKey,sizeof(streamKey));
    const D3D11_BUFFER_DESC desc{sizeof(initial),D3D11_USAGE_DEFAULT,D3D11_BIND_VERTEX_BUFFER|D3D11_BIND_STREAM_OUTPUT,0,0,0};
    const D3D11_SUBRESOURCE_DATA data{initial.data(),0,0};
    ComPtr<ID3D11Buffer> output;
    Hr(device->CreateBuffer(&desc,&data,&output));
    return output;
}

enum class VodyanitsaDefaultWrite { None, Unwritten, SameBytes, ChangedBytes, Partial, NoInitial };

template<class Compile, class Render, class Snapshot, class Inspect, class Diagnostics>
void RunVodyanitsaSkinning(ID3D11Device* device,ID3D11DeviceContext* context,IDXGISwapChain* chain,
    Compile compile,Render render,Snapshot snapshot,Inspect inspect,const Diagnostics& diagnostics,bool tbuffer,bool motionCase,
    ID3D11Buffer* earlyOutput,VodyanitsaDefaultWrite defaultWrite,bool writerTransition,bool singleInstanceWriter,bool writerDomain)
{
    constexpr auto part=VodyanitsaParts[7];
    constexpr UINT positionStride=40, blendStride=32, vertices=6;
    using Position=std::array<float,10>;
    struct Blend { std::array<float,4> weights; std::array<UINT,4> joints; };
    static_assert(sizeof(Position)==positionStride&&sizeof(Blend)==blendStride);
    const auto positions=ReadVodyanitsaAsset<Position>("VodyanitsaUpperbodyPosition.buf",part.vertices);
    const auto blends=ReadVodyanitsaAsset<Blend>("VodyanitsaUpperbodyBlend.buf",part.vertices);
    const auto indices=ReadVodyanitsaAsset<std::uint32_t>("VodyanitsaUpperbodyF.ib",part.indexCount);
    constexpr UINT vertexFlags=D3D11_BIND_VERTEX_BUFFER;
    const auto buffer=[&](const void* data,UINT bytes,UINT flags,D3D11_USAGE usage=D3D11_USAGE_IMMUTABLE) {
        const D3D11_BUFFER_DESC desc{bytes,usage,flags,0,0,0};
        const D3D11_SUBRESOURCE_DATA initial{data,0,0};
        ComPtr<ID3D11Buffer> result;
        Hr(device->CreateBuffer(&desc,data?&initial:nullptr,&result));return result;
    };
    const auto modPosition=buffer(positions.data(),part.vertices*positionStride,D3D11_BIND_VERTEX_BUFFER);
    const auto modBlend=buffer(blends.data(),part.vertices*blendStride,D3D11_BIND_VERTEX_BUFFER);
    std::array<Position,vertices> gamePositions{};
    std::array<Blend,vertices> gameBlends{};
    constexpr float corners[vertices][2]{{-1,1},{1,1},{-1,-1},{-1,-1},{1,1},{1,-1}};
    for (UINT v=0;v<vertices;++v) {
        gamePositions[v][0]=corners[v][0]/128;
        gamePositions[v][1]=corners[v][1]/128+1.39453125f;
        gameBlends[v].weights[0]=1;
        gameBlends[v].joints[0]=2;
    }
    // Unused lanes give the synthetic game buffers the original rule hashes.
    constexpr std::uint32_t positionKey=0x62290ad1, blendKey=0xe6f92093;
    std::memcpy(&gamePositions.back()[9],&positionKey,sizeof(positionKey));
    gameBlends.back().joints[3]=blendKey;
    const auto gamePosition=buffer(gamePositions.data(),sizeof(gamePositions),vertexFlags);
    const auto gameBlend=buffer(gameBlends.data(),sizeof(gameBlends),vertexFlags);
    gamePositions.back()[9]=0;gameBlends.back().joints[3]=0;
    const auto plainPosition=buffer(gamePositions.data(),sizeof(gamePositions),vertexFlags);
    const auto plainBlend=buffer(gameBlends.data(),sizeof(gameBlends),vertexFlags);
    std::vector<Position> fullGamePositions(part.vertices);
    std::vector<Blend> fullGameBlends(part.vertices);
    for (UINT vertex=0;vertex<part.vertices;++vertex) {
        fullGamePositions[vertex]=gamePositions[vertex%vertices];
        fullGameBlends[vertex]=gameBlends[vertex%vertices];
    }
    const auto fullGamePosition=buffer(fullGamePositions.data(),part.vertices*positionStride,vertexFlags);
    const auto fullGameBlend=buffer(fullGameBlends.data(),part.vertices*blendStride,vertexFlags);
    ComPtr<ID3D11Buffer> motionPosition, motionBlend;
    if (motionCase) {
        constexpr std::uint32_t motionPositionKey=0xeb1d025c, motionBlendKey=0xec3b3fa1;
        std::memcpy(&fullGamePositions.back()[9],&motionPositionKey,sizeof(motionPositionKey));
        fullGameBlends.back().joints[3]=motionBlendKey;
        motionPosition=buffer(fullGamePositions.data(),part.vertices*positionStride,vertexFlags);
        motionBlend=buffer(fullGameBlends.data(),part.vertices*blendStride,vertexFlags);
    }
    const auto modIndex=buffer(indices.data(),part.indexCount*sizeof(std::uint32_t),D3D11_BIND_INDEX_BUFFER);
    const auto image=VodyanitsaReference(device,"VodyanitsaUpperbodyFDiffuse.dds");
    std::vector<std::uint16_t> gameIndices(part.first+12);
    for (UINT i=0;i<vertices;++i) gameIndices[part.first+i]=static_cast<std::uint16_t>(i);
    std::memcpy(gameIndices.data(),&part.fixtureKey,sizeof(part.fixtureKey));
    const auto gameIndex=buffer(gameIndices.data(),UINT(gameIndices.size()*2),D3D11_BIND_INDEX_BUFFER);
    gameIndices[0]^=1;
    const auto plainIndex=buffer(gameIndices.data(),UINT(gameIndices.size()*2),D3D11_BIND_INDEX_BUFFER);

    std::array<std::array<float,4>,17> transforms{};
    for (UINT i=0;i<16;++i) transforms[i+1][0]=static_cast<float>(i)/32.0f;
    ComPtr<ID3D11Buffer> bones;
    ComPtr<ID3D11ShaderResourceView> validView,shortView;
    const auto uploadBones=[&](const auto& palette) {
        D3D11_MAPPED_SUBRESOURCE mapped{};
        Hr(context->Map(bones.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&mapped));
        std::memcpy(mapped.pData,palette.data(),sizeof(transforms));
        context->Unmap(bones.Get(),0);
    };
    if (tbuffer) {
        const D3D11_BUFFER_DESC dynamicBones{UINT(sizeof(transforms)),D3D11_USAGE_DYNAMIC,
            D3D11_BIND_SHADER_RESOURCE,D3D11_CPU_ACCESS_WRITE,0,0};
        Hr(device->CreateBuffer(&dynamicBones,nullptr,&bones));
        uploadBones(transforms);
        D3D11_SHADER_RESOURCE_VIEW_DESC desc{};
        desc.Format=DXGI_FORMAT_R32G32B32A32_UINT;
        desc.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;
        desc.Buffer.FirstElement=1;desc.Buffer.NumElements=16;
        Hr(device->CreateShaderResourceView(bones.Get(),&desc,&validView));
        desc.Buffer.NumElements=1;
        Hr(device->CreateShaderResourceView(bones.Get(),&desc,&shortView));
    }
    const auto code=CompileVodyanitsaSkinningShader(compile,tbuffer);
    ComPtr<ID3D11VertexShader> vs;ComPtr<ID3D11GeometryShader> gs;ComPtr<ID3D11InputLayout> layout;
    Hr(device->CreateVertexShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&vs));
    const D3D11_INPUT_ELEMENT_DESC elements[]{
        {"POSITION",0,DXGI_FORMAT_R32G32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"BLENDWEIGHT",0,DXGI_FORMAT_R32G32B32A32_FLOAT,1,0,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"BLENDINDICES",0,DXGI_FORMAT_R32G32B32A32_UINT,1,16,D3D11_INPUT_PER_VERTEX_DATA,0}};
    Hr(device->CreateInputLayout(elements,3,code->GetBufferPointer(),code->GetBufferSize(),&layout));
    const D3D11_SO_DECLARATION_ENTRY declaration{0,"SV_Position",0,0,4,0};
    Hr(device->CreateGeometryShaderWithStreamOutput(code->GetBufferPointer(),code->GetBufferSize(),
        &declaration,1,&positionStride,1,D3D11_SO_NO_RASTERIZED_STREAM,nullptr,&gs));
    constexpr UINT flags=D3D11_BIND_VERTEX_BUFFER|D3D11_BIND_STREAM_OUTPUT;
    const auto reference=buffer(nullptr,part.vertices*positionStride,flags,D3D11_USAGE_DEFAULT);
    const auto shortReference=buffer(nullptr,part.vertices*positionStride,flags,D3D11_USAGE_DEFAULT);
    constexpr UINT appendVertices=vertices-1;
    const auto produce=[&](ID3D11Buffer* position,ID3D11Buffer* blend,ID3D11Buffer* stream,UINT count,
                           bool shortRead=false,bool appendNative=false,bool singleInstance=false) {
        constexpr UINT strides[]{positionStride,blendStride},offsets[]{0,0};
        ID3D11Buffer* input[]{position,blend};
        context->OMSetRenderTargets(0,nullptr,nullptr);
        ID3D11ShaderResourceView* noView=nullptr;
        context->PSSetShaderResources(1,1,&noView);
        context->PSSetShader(nullptr,nullptr,0);
        context->IASetVertexBuffers(0,2,input,strides,offsets);
        context->IASetIndexBuffer(nullptr,DXGI_FORMAT_UNKNOWN,0);
        context->IASetInputLayout(layout.Get());
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
        context->VSSetShader(vs.Get(),nullptr,0);context->GSSetShader(gs.Get(),nullptr,0);
        ID3D11ShaderResourceView* boneView=shortRead?shortView.Get():validView.Get();
        if (tbuffer) context->VSSetShaderResources(3,1,&boneView);
        context->SOSetTargets(1,&stream,offsets);
        const auto before=snapshot();
        if (singleInstance) context->DrawInstanced(count,1,0,0);
        else context->Draw(count,0);
        const auto after=snapshot();
        ComPtr<ID3D11Buffer> restoredStream;
        context->SOGetTargets(1,&restoredStream);
        Check(restoredStream.Get()==stream,"producer restores the caller's actual stream output target");
        ID3D11Buffer* restored[2]{};UINT restoredStrides[2]{},restoredOffsets[2]{};
        context->IAGetVertexBuffers(0,2,restored,restoredStrides,restoredOffsets);
        const bool exact=restored[0]==position&&restored[1]==blend&&restoredStrides[0]==positionStride&&
            restoredStrides[1]==blendStride&&!restoredOffsets[0]&&!restoredOffsets[1];
        for (auto* resource:restored) if(resource) resource->Release();
        Check(exact,"producer restores both original input streams");
        if (tbuffer) {
            ComPtr<ID3D11ShaderResourceView> retained;
            context->VSGetShaderResources(3,1,&retained);
            Check(retained.Get()==boneView,"producer preserves the caller's tbuffer view");
        }
        if (appendNative) {
            ID3D11Buffer* native[] {plainPosition.Get(),plainBlend.Get()};
            context->IASetVertexBuffers(0,2,native,strides,offsets);
            context->Draw(appendVertices,1);
            Check(snapshot().miScene==after.miScene,"appended draw uses only the native path");
        }
        context->SOSetTargets(0,nullptr,nullptr);context->GSSetShader(nullptr,nullptr,0);
        return after.miScene-before.miScene;
    };
    constexpr UINT appendBytes=(vertices+appendVertices)*positionStride;
    const D3D11_BUFFER_DESC appendReadback{appendBytes,D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0,0};
    ComPtr<ID3D11Buffer> staging;
    Hr(device->CreateBuffer(&appendReadback,nullptr,&staging));
    const auto readAppended=[&](ID3D11Buffer* stream) {
        constexpr D3D11_BOX region{0,0,0,appendBytes,1,1};
        context->CopySubresourceRegion(staging.Get(),0,0,0,0,stream,0,&region);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        Hr(context->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped));
        std::array<std::array<float,4>,vertices+appendVertices> result{};
        const auto* bytes=static_cast<const std::byte*>(mapped.pData);
        for (UINT vertex=0;vertex<result.size();++vertex)
            std::memcpy(result[vertex].data(),bytes+vertex*positionStride,sizeof(result[vertex]));
        context->Unmap(staging.Get(),0);
        return result;
    };
    const auto checkMotion=[&](ID3D11Buffer* previousGame,ID3D11Buffer* currentGame) {
        constexpr UINT extent=64;
        const auto vertexCode=compile(
            "struct Result{float4 position:SV_Position;float2 motion:TEXCOORD0;};"
            "Result main(float2 current:POSITION,float2 previous:POSITION1){Result result;"
            "result.position=float4(current,0,1);result.motion=(previous-current)*float2(0.5,-0.5);return result;}","vs_5_0");
        const auto pixelCode=compile(
            "float2 main(float4 position:SV_Position,float2 motion:TEXCOORD0):SV_Target{return position.w>0?motion:0;}","ps_5_0");
        ComPtr<ID3D11VertexShader> motionVs;
        ComPtr<ID3D11PixelShader> motionPs;
        ComPtr<ID3D11InputLayout> motionLayout;
        Hr(device->CreateVertexShader(vertexCode->GetBufferPointer(),vertexCode->GetBufferSize(),nullptr,&motionVs));
        Hr(device->CreatePixelShader(pixelCode->GetBufferPointer(),pixelCode->GetBufferSize(),nullptr,&motionPs));
        constexpr D3D11_INPUT_ELEMENT_DESC motionElements[]{
            {"POSITION",0,DXGI_FORMAT_R32G32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"POSITION",1,DXGI_FORMAT_R32G32_FLOAT,2,0,D3D11_INPUT_PER_VERTEX_DATA,0}};
        Hr(device->CreateInputLayout(motionElements,2,vertexCode->GetBufferPointer(),vertexCode->GetBufferSize(),&motionLayout));
        D3D11_TEXTURE2D_DESC motionDesc{extent,extent,1,1,DXGI_FORMAT_R32G32_FLOAT,{1,0},
            D3D11_USAGE_DEFAULT,D3D11_BIND_RENDER_TARGET,0,0};
        ComPtr<ID3D11Texture2D> motion,readback;
        ComPtr<ID3D11RenderTargetView> output;
        Hr(device->CreateTexture2D(&motionDesc,nullptr,&motion));
        Hr(device->CreateRenderTargetView(motion.Get(),nullptr,&output));
        motionDesc.Usage=D3D11_USAGE_STAGING;
        motionDesc.BindFlags=0;
        motionDesc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        Hr(device->CreateTexture2D(&motionDesc,nullptr,&readback));
        D3D11_RASTERIZER_DESC rasterDesc{};
        rasterDesc.FillMode=D3D11_FILL_SOLID;
        rasterDesc.CullMode=D3D11_CULL_NONE;
        rasterDesc.DepthClipEnable=TRUE;
        ComPtr<ID3D11RasterizerState> raster;
        Hr(device->CreateRasterizerState(&rasterDesc,&raster));
        const auto directPrevious=buffer(nullptr,part.vertices*positionStride,flags,D3D11_USAGE_DEFAULT);
        const auto directCurrent=buffer(nullptr,part.vertices*positionStride,flags,D3D11_USAGE_DEFAULT);
        const auto readVertex=[&](ID3D11Buffer* stream) {
            const auto offset=indices.front()*positionStride;
            const D3D11_BOX range{offset,0,0,offset+8,1,1};
            context->CopySubresourceRegion(staging.Get(),0,0,0,0,stream,0,&range);
            D3D11_MAPPED_SUBRESOURCE mapped{};
            Hr(context->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped));
            std::array<float,2> value{};
            std::memcpy(value.data(),mapped.pData,sizeof(value));
            context->Unmap(staging.Get(),0);
            return value;
        };
        const auto drawMotion=[&](ID3D11Buffer* current,ID3D11Buffer* previous,ID3D11Buffer* index,bool direct=false) {
            auto* target=output.Get();
            context->OMSetRenderTargets(1,&target,nullptr);
            constexpr float background[4]{0.025f,-0.035f};
            context->ClearRenderTargetView(target,background);
            constexpr D3D11_VIEWPORT viewport{0,0,float(extent),float(extent),0,1};
            context->RSSetViewports(1,&viewport);
            context->RSSetState(raster.Get());
            context->OMSetBlendState(nullptr,nullptr,~0u);
            context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            context->IASetInputLayout(motionLayout.Get());
            constexpr UINT stride=positionStride,offset=0;
            context->IASetVertexBuffers(0,1,&current,&stride,&offset);
            context->IASetVertexBuffers(2,1,&previous,&stride,&offset);
            context->IASetIndexBuffer(index,direct?DXGI_FORMAT_R32_UINT:DXGI_FORMAT_R16_UINT,0);
            context->VSSetShader(motionVs.Get(),nullptr,0);
            context->PSSetShader(motionPs.Get(),nullptr,0);
            const auto before=snapshot();
            context->DrawIndexed(direct?part.indexCount:vertices,direct?0:part.first,0);
            const auto after=snapshot();
            ComPtr<ID3D11Buffer> restored;
            UINT restoredStride=0,restoredOffset=0;
            context->IAGetVertexBuffers(2,1,&restored,&restoredStride,&restoredOffset);
            Check(restored.Get()==previous&&restoredStride==stride&&!restoredOffset,"motion draw restores original history binding");
            ID3D11Buffer* unbound=nullptr;
            context->IASetVertexBuffers(2,1,&unbound,&stride,&offset);
            context->OMSetRenderTargets(0,nullptr,nullptr);
            context->CopyResource(readback.Get(),motion.Get());
            D3D11_MAPPED_SUBRESOURCE mapped{};
            Hr(context->Map(readback.Get(),0,D3D11_MAP_READ,0,&mapped));
            std::vector<std::array<float,2>> values(extent*extent);
            for (UINT row=0;row<extent;++row)
                std::memcpy(values.data()+row*extent,static_cast<const std::byte*>(mapped.pData)+row*mapped.RowPitch,
                    extent*sizeof(values.front()));
            context->Unmap(readback.Get(),0);
            return std::pair{after.miScene-before.miScene,std::move(values)};
        };
        auto moved=transforms;
        moved[1][2]=0.25f;
        moved[1][3]=0.125f;
        const auto producePrevious=[&] {
            uploadBones(transforms);
            Check(produce(motionPosition.Get(),motionBlend.Get(),previousGame,part.vertices)==1,"the original package writes previous pose");
            Check(produce(modPosition.Get(),modBlend.Get(),directPrevious.Get(),part.vertices)==0,"independent previous pose");
        };
        const auto produceCurrent=[&] {
            uploadBones(moved);
            Check(produce(motionPosition.Get(),motionBlend.Get(),currentGame,part.vertices)==1,"the original package writes current pose");
            Check(produce(modPosition.Get(),modBlend.Get(),directCurrent.Get(),part.vertices)==0,"independent current pose");
        };
        const auto compare=[](const auto& pixels,const auto& expected) {
            return std::equal(pixels.begin(),pixels.end(),expected.begin(),[](const auto& left,const auto& right) {
                return std::abs(left[0]-right[0])<0.00001f&&std::abs(left[1]-right[1])<0.00001f;
            });
        };
        std::vector<std::array<float,2>> expected;
        for (unsigned tick=0;tick<8;++tick) {
            producePrevious();
            produceCurrent();
            if (!tick) {
                const auto oldPosition=readVertex(directPrevious.Get());
                const auto newPosition=readVertex(directCurrent.Get());
                std::printf("motion poses: previous=%g,%g current=%g,%g\n",oldPosition[0],oldPosition[1],newPosition[0],newPosition[1]);
                Check(std::abs(newPosition[0]-oldPosition[0]-0.25f)<0.00001f&&
                    std::abs(newPosition[1]-oldPosition[1]-0.125f)<0.00001f,"raw SO outputs encode distinct pose positions");
            }
            expected=drawMotion(directCurrent.Get(),directPrevious.Get(),modIndex.Get(),true).second;
            const auto covered=std::count_if(expected.begin(),expected.end(),[](const auto& pixel) {
                return std::abs(pixel[0]+0.125f)<0.00001f&&std::abs(pixel[1]-0.0625f)<0.00001f;
            });
            const auto foreground=std::find_if(expected.begin(),expected.end(),[](const auto& pixel) {
                return pixel != std::array{0.025f,-0.035f};
            });
            if (!tick && foreground!=expected.end())
                std::printf("motion direct: first=%g,%g background=%g,%g signed_pixels=%zu\n",(*foreground)[0],(*foreground)[1],
                    expected.front()[0],expected.front()[1],static_cast<std::size_t>(covered));
            Check(covered>0&&covered<extent*extent,"direct guide contains nonzero signed motion on the replacement mesh and untouched background");
            const auto actual=drawMotion(currentGame,previousGame,gameIndex.Get());
            if (actual.first) {
                Check(actual.first==1&&compare(actual.second,expected),"current-frame dual SO inputs preserve the signed motion raster");
                std::printf("motion same-source: replacement=%llu signed_pixels=%zu\n",actual.first,static_cast<std::size_t>(covered));
                break;
            }
            Check(tick<7,"same-source motion pipeline did not prepare");
            Hr(chain->Present(0,0));
        }
        producePrevious();
        Check(render(previousGame,gameIndex.Get(),nullptr).first==1,"previous source shows the replacement mesh");
        Hr(chain->Present(0,0));
        produceCurrent();
        const auto native=drawMotion(currentGame,previousGame,plainIndex.Get());
        const auto adjacent=drawMotion(currentGame,previousGame,gameIndex.Get());
        std::printf("motion adjacent-source: replacement=%llu matches_reference=%d matches_native=%d\n",adjacent.first,
            compare(adjacent.second,expected),compare(adjacent.second,native.second));
        Check(adjacent.first==1&&compare(adjacent.second,expected),"the authentic previous binding uses its own earlier replacement pose");
        const auto requireNative=[&](ID3D11Buffer* current,ID3D11Buffer* previous,const char* reason) {
            const auto actual=drawMotion(current,previous,gameIndex.Get());
            const auto reference=drawMotion(current,previous,plainIndex.Get());
            Check(actual.first==0&&compare(actual.second,reference.second),reason);
        };
        producePrevious();
        Hr(chain->Present(0,0));
        produceCurrent();
        const auto producerOnly=drawMotion(currentGame,previousGame,gameIndex.Get());
        std::printf("motion predecessor write: replacement=%llu matches_reference=%d\n",
            producerOnly.first,compare(producerOnly.second,expected));
        Check(producerOnly.first==1&&compare(producerOnly.second,expected),
            "the game-bound predecessor stream reads its own write even if it was not drawn as primary");
        producePrevious();
        Check(render(previousGame,gameIndex.Get(),nullptr).first==1,"the sparse mesh presents this exact version as primary");
        for (unsigned gap=0;gap<16;++gap) {
            Check(drawMotion(currentGame,previousGame,plainIndex.Get()).first==0,"unrelated draws do not advance the mesh history");
            Hr(chain->Present(0,0));
        }
        produceCurrent();
        const auto sparse=drawMotion(currentGame,previousGame,gameIndex.Get());
        std::printf("motion sparse-source: replacement=%llu matches_reference=%d\n",sparse.first,compare(sparse.second,expected));
        Check(sparse.first==1&&compare(sparse.second,expected),
            "a sparse mesh uses the last presented version of the exact history binding");
        requireNative(previousGame,currentGame,"an older pose cannot be substituted for the primary current position");
        Hr(chain->Present(0,0));
        produceCurrent();
        requireNative(currentGame,previousGame,"a superseded primary cannot authorize the motion draw");
        producePrevious();
        Hr(chain->Present(0,0));
        Hr(chain->Present(0,0));
        produceCurrent();
        requireNative(currentGame,previousGame,"an older never-used pose cannot authorize the motion draw");
        const auto otherBlend=buffer(fullGameBlends.data(),part.vertices*blendStride,vertexFlags);
        uploadBones(transforms);
        Check(produce(motionPosition.Get(),otherBlend.Get(),previousGame,part.vertices)==1,
            "the same mod can be used by another authentic producer");
        Hr(chain->Present(0,0));
        produceCurrent();
        requireNative(currentGame,previousGame,"an adjacent pose from another producer cannot pair with the current position");
        producePrevious();
        Check(render(previousGame,gameIndex.Get(),nullptr).first==1,"the previous frame consumes this exact stream version");
        Hr(chain->Present(0,0));
        produceCurrent();
        uploadBones(transforms);
        Check(produce(fullGamePosition.Get(),fullGameBlend.Get(),previousGame,part.vertices)==0,"native write overwrites the previous stream");
        requireNative(currentGame,previousGame,"an intervening original write revokes the previous replacement");
        std::puts("motion negatives: wrong current binding, superseded, older unconsumed, other producer, overwritten");
        uploadBones(transforms);
    };
    const auto nativeAppendReference=buffer(nullptr,appendBytes,flags,D3D11_USAGE_DEFAULT);
    Check(produce(plainPosition.Get(),plainBlend.Get(),nativeAppendReference.Get(),vertices,false,true)==0,
        "independent native producer appends without rebinding");
    const auto appended=readAppended(nativeAppendReference.Get());
    Check(appended.front()!=appended[1]&&std::equal(appended.begin()+1,appended.begin()+vertices,appended.begin()+vertices),
        "native append reference has a distinguishable prefix and populated suffix");
    Check(produce(modPosition.Get(),modBlend.Get(),reference.Get(),part.vertices)==0,"independent reference producer");
    const auto wanted=render(reference.Get(),modIndex.Get(),image.Get()).second;
    Check(wanted[1]!=0,"reference skinned mesh must cover pixels");
    if (writerTransition) {
        const auto skinned=CreateVodyanitsaResizeFixtureOutput(device);
        const auto nativeReference=buffer(nullptr,part.vertices*positionStride,flags,D3D11_USAGE_DEFAULT);
        auto prefixPositions=gamePositions;
        for (auto& position:prefixPositions) position[0]-=0.25f/78;
        const auto prefixPosition=buffer(prefixPositions.data(),sizeof(prefixPositions),vertexFlags);
        const auto packageFirst=*std::min_element(indices.begin(),indices.end());
        const auto packageLast=*std::max_element(indices.begin(),indices.end());
        Check(packageFirst>=vertices&&packageLast<part.vertices,"the short native write covers the caller indices but not the package tail");
        const auto readPosition=[&](ID3D11Buffer* stream,UINT vertex) {
            constexpr UINT positionBytes=sizeof(std::array<float,4>);
            const auto offset=vertex*positionStride;
            const D3D11_BOX region{offset,0,0,offset+positionBytes,1,1};
            context->CopySubresourceRegion(staging.Get(),0,0,0,0,stream,0,&region);
            D3D11_MAPPED_SUBRESOURCE mapped{};
            Hr(context->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped));
            std::array<float,4> value{};
            std::memcpy(value.data(),mapped.pData,positionBytes);
            context->Unmap(staging.Get(),0);
            return value;
        };
        Check(!produce(fullGamePosition.Get(),fullGameBlend.Get(),nativeReference.Get(),part.vertices),"independent full native producer");
        const auto [fullNativeDraws,fullNativePixels]=render(nativeReference.Get(),plainIndex.Get(),nullptr);
        Check(!fullNativeDraws&&fullNativePixels[1]&&fullNativePixels!=wanted,"full native pixels differ from the package reference");
        if (singleInstanceWriter) {
            const auto nativeInstance=buffer(nullptr,part.vertices*positionStride,flags,D3D11_USAGE_DEFAULT);
            Check(!produce(plainPosition.Get(),plainBlend.Get(),shortReference.Get(),vertices),"independent ordinary native producer remains native");
            Check(!produce(plainPosition.Get(),plainBlend.Get(),nativeInstance.Get(),vertices,false,false,true),
                "independent single-instance native producer remains native");
            for (UINT vertex=0;vertex<vertices;++vertex)
                Check(readPosition(nativeInstance.Get(),vertex)==readPosition(shortReference.Get(),vertex),
                    "Draw and DrawInstanced write identical native SO positions for every caller vertex");
            const auto [draws,instancePixels]=render(nativeInstance.Get(),plainIndex.Get(),nullptr);
            const auto [ordinaryDraws,ordinaryPixels]=render(shortReference.Get(),plainIndex.Get(),nullptr);
            Check(!draws&&!ordinaryDraws&&instancePixels==ordinaryPixels&&ordinaryPixels==fullNativePixels,
                "DrawInstanced produces the same independent native pixels as Draw");
        }
        Check(!produce(prefixPosition.Get(),plainBlend.Get(),nativeReference.Get(),vertices),"independent short native producer");
        const auto [shortNativeDraws,shortNativePixels]=render(nativeReference.Get(),plainIndex.Get(),nullptr);
        Check(!shortNativeDraws&&shortNativePixels[1]&&shortNativePixels!=wanted&&shortNativePixels!=fullNativePixels,
            "short native pixels differ from both the package and full native references");
        const auto nativePrefix=readPosition(nativeReference.Get(),0);
        const auto packageDraw=[&](const char* stage,const auto& expected,unsigned expectedDraws) {
            const auto before=snapshot();
            const auto [draws,pixels]=render(skinned.Get(),gameIndex.Get(),nullptr);
            const auto sceneDraws=snapshot().scene-before.scene;
            std::printf("writer transition %s: draws=%llu replacement=%llu pixels=%08X/%u expected=%08X/%u\n",
                stage,sceneDraws,draws,pixels[0],pixels[1],expected[0],expected[1]);
            Check(sceneDraws==1&&draws==expectedDraws&&pixels==expected,stage);
        };
        bool ready=false;
        for (unsigned attempt=0;attempt<32&&!ready;++attempt) {
            if (attempt) Hr(chain->Present(0,0));
            const auto writes=produce(gamePosition.Get(),gameBlend.Get(),skinned.Get(),vertices);
            const auto [draws,pixels]=render(skinned.Get(),gameIndex.Get(),nullptr);
            ready=writes==1&&draws==1&&pixels==wanted;
        }
        Check(ready,"the real package producer and matching consumer are live before the writer transition");
        packageDraw("package-before-native-write",wanted,1);
        D3D11_BUFFER_DESC desc{};
        skinned->GetDesc(&desc);
        Check(desc.ByteWidth==part.vertices*positionStride,"the same native buffer can hold the package tail");
        const auto priorPrefix=readPosition(skinned.Get(),0);
        const auto priorTail=readPosition(skinned.Get(),packageLast);
        Check(!produce(prefixPosition.Get(),plainBlend.Get(),skinned.Get(),vertices),"ordinary native Draw overwrites the same object's short prefix");
        Check(readPosition(skinned.Get(),0)==nativePrefix&&nativePrefix!=priorPrefix&&readPosition(skinned.Get(),packageLast)==priorTail,
            "GPU readback shows a changed prefix and untouched tail on the original SO object");
        packageDraw("short-native-rejects-package-tail",shortNativePixels,0);
        bool instanceDelivered=false;
        if (singleInstanceWriter) {
            inspect();
            const auto matchedBefore=diagnostics.matched;
            const auto writes=produce(gamePosition.Get(),gameBlend.Get(),skinned.Get(),vertices,false,false,true);
            inspect();
            const auto producerMatches=diagnostics.matched-matchedBefore;
            const auto before=snapshot();
            const auto [draws,pixels]=render(skinned.Get(),gameIndex.Get(),nullptr);
            const auto sceneDraws=snapshot().scene-before.scene;
            inspect();
            std::printf("writer single instance: producer=%llu producerMatches=%llu draws=%llu replacement=%llu pixels=%08X/%u "
                "package=%08X/%u native=%08X/%u consumerStatus=%s\n",
                writes,static_cast<unsigned long long>(producerMatches),sceneDraws,draws,pixels[0],pixels[1],
                wanted[0],wanted[1],fullNativePixels[0],fullNativePixels[1],diagnostics.message);
            Check(sceneDraws==1,"the indexed consumer submits exactly one draw after the instanced producer");
            if (!writes&&!draws) Check(pixels==fullNativePixels,"the unsupported writer falls back to its independent native reference");
            instanceDelivered=writes==1&&draws==1&&pixels==wanted;
        }
        Check(produce(gamePosition.Get(),gameBlend.Get(),skinned.Get(),vertices)==1,"a real package draw writes again after the short native write");
        packageDraw("package-recovers-after-short-write",wanted,1);
        Check(!produce(fullGamePosition.Get(),fullGameBlend.Get(),skinned.Get(),part.vertices),"ordinary native Draw now covers the entire old package range");
        Check(readPosition(skinned.Get(),packageLast)==readPosition(nativeReference.Get(),packageLast),
            "GPU readback verifies that the native writer reached the last package vertex");
        packageDraw("in-range-native-rejects-old-package-writer",fullNativePixels,0);
        Check(produce(gamePosition.Get(),gameBlend.Get(),skinned.Get(),vertices)==1,"a real package draw writes again after the in-range native write");
        packageDraw("package-recovers-after-in-range-write",wanted,1);
        if (writerDomain) {
            const auto domainCode=compile(
                "float4 main(float2 p:POSITION,float4 w:BLENDWEIGHT,uint4 j:BLENDINDICES,float shift:TEXCOORD,"
                "uint id:SV_InstanceID):SV_Position {return float4(p.x*78+shift+float(id)/8+dot(w,float4(j&15))/32,"
                "(p.y-1.39453125)*78,0,1);}","vs_5_0");
            const D3D11_INPUT_ELEMENT_DESC instanceElements[]{elements[0],elements[1],elements[2],
                {"TEXCOORD",0,DXGI_FORMAT_R32_FLOAT,3,0,D3D11_INPUT_PER_INSTANCE_DATA,2}};
            ComPtr<ID3D11VertexShader> domainVs;
            ComPtr<ID3D11GeometryShader> domainGs;
            ComPtr<ID3D11InputLayout> domainLayout;
            Hr(device->CreateVertexShader(domainCode->GetBufferPointer(),domainCode->GetBufferSize(),nullptr,&domainVs));
            Hr(device->CreateGeometryShaderWithStreamOutput(domainCode->GetBufferPointer(),domainCode->GetBufferSize(),
                &declaration,1,&positionStride,1,D3D11_SO_NO_RASTERIZED_STREAM,nullptr,&domainGs));
            Hr(device->CreateInputLayout(instanceElements,4,domainCode->GetBufferPointer(),domainCode->GetBufferSize(),&domainLayout));
            constexpr std::array<float,4> shifts{-0.25f,0.0f,0.125f,0.25f};
            const auto instanceData=buffer(shifts.data(),sizeof(shifts),vertexFlags);
            constexpr UINT maxInstances=3, capacity=maxInstances*vertices+1;
            std::array<Position,capacity> initial{};
            const auto makeTarget=[&]() { return buffer(initial.data(),sizeof(initial),flags,D3D11_USAGE_DEFAULT); };
            const D3D11_BUFFER_DESC domainReadbackDesc{sizeof(initial),D3D11_USAGE_STAGING,0,D3D11_CPU_ACCESS_READ,0,0};
            ComPtr<ID3D11Buffer> domainReadback;
            Hr(device->CreateBuffer(&domainReadbackDesc,nullptr,&domainReadback));
            const auto collect=[&](ID3D11Buffer* position,ID3D11Buffer* blend,UINT count,UINT first,bool rich) {
                const auto stream=makeTarget();
                constexpr UINT zero=0,instanceStride=sizeof(float);
                constexpr UINT streamStrides[]{positionStride,blendStride}, offsets[]{0,0};
                ID3D11Buffer* inputs[]{position,blend};
                auto* instance=instanceData.Get();
                auto* target=stream.Get();
                context->OMSetRenderTargets(0,nullptr,nullptr);
                context->PSSetShader(nullptr,nullptr,0);
                context->IASetIndexBuffer(nullptr,DXGI_FORMAT_UNKNOWN,0);
                context->IASetVertexBuffers(0,2,inputs,streamStrides,offsets);
                context->IASetVertexBuffers(3,1,&instance,&instanceStride,&zero);
                context->IASetInputLayout(rich?domainLayout.Get():layout.Get());
                context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
                context->VSSetShader(rich?domainVs.Get():vs.Get(),nullptr,0);
                context->GSSetShader(rich?domainGs.Get():gs.Get(),nullptr,0);
                context->SOSetTargets(1,&target,&zero);
                ComPtr<ID3D11Query> query;
                D3D11_QUERY_DESC queryDesc{D3D11_QUERY_SO_STATISTICS,0};
                Hr(device->CreateQuery(&queryDesc,&query));
                const auto before=snapshot();
                context->Begin(query.Get());
                context->DrawInstanced(vertices,count,0,first);
                context->End(query.Get());
                const auto after=snapshot();
                context->SOSetTargets(0,nullptr,nullptr);
                context->GSSetShader(nullptr,nullptr,0);
                std::array<std::array<float,4>,capacity> result{};
                context->CopyResource(domainReadback.Get(),stream.Get());
                D3D11_MAPPED_SUBRESOURCE mapped{};
                Hr(context->Map(domainReadback.Get(),0,D3D11_MAP_READ,0,&mapped));
                for (UINT vertex=0;vertex<capacity;++vertex)
                    std::memcpy(result[vertex].data(),static_cast<const std::byte*>(mapped.pData)+vertex*positionStride,sizeof(result[vertex]));
                context->Unmap(domainReadback.Get(),0);
                D3D11_QUERY_DATA_SO_STATISTICS stats{};
                Check(context->GetData(query.Get(),&stats,sizeof(stats),0)==S_OK&&stats.NumPrimitivesWritten==vertices*count&&
                    stats.PrimitivesStorageNeeded==vertices*count,"only the native instance count reaches stream output");
                Check(after.miScene==before.miScene,"out-of-domain instanced draw must not become a package producer");
                return result;
            };
            for (const auto [count,first]:{std::pair{3u,0u},std::pair{0u,0u},std::pair{1u,1u}}) {
                for (const bool rich:{false,true}) {
                    const auto expected=collect(plainPosition.Get(),plainBlend.Get(),count,first,rich);
                    const auto actual=collect(gamePosition.Get(),gameBlend.Get(),count,first,rich);
                    Check(actual==expected,"the package-matching streams must preserve the native instanced output bytes");
                    Check(std::all_of(actual.begin()+count*vertices,actual.end(),[](const auto& position) {
                        return position==std::array<float,4>{};
                    }),"the zero/short instance range must leave unwritten records intact");
                    if (rich&&count==3) {
                        Check(actual[vertices][0]-actual[0][0]==0.125f&&actual[2*vertices][0]-actual[vertices][0]==0.375f,
                            "the shader observes both changing SV_InstanceID and a step-rate-two instance element");
                    }
                    if (rich&&first) {
                        const auto base=collect(plainPosition.Get(),plainBlend.Get(),1,0,true);
                        Check(actual[0][0]!=base[0][0],"a nonzero first instance selects a different native record");
                    }
                }
                std::printf("writer domain native SO: instanceCount=%u firstInstance=%u primitives=%u bytes match\n",count,first,count*vertices);
            }
            constexpr UINT extent=32;
            D3D11_TEXTURE2D_DESC targetDesc{extent,extent,1,1,DXGI_FORMAT_R8G8B8A8_UNORM,{1,0},
                D3D11_USAGE_DEFAULT,D3D11_BIND_RENDER_TARGET,0,0};
            ComPtr<ID3D11Texture2D> targetTexture, targetReadback;
            ComPtr<ID3D11RenderTargetView> targetView;
            Hr(device->CreateTexture2D(&targetDesc,nullptr,&targetTexture));
            Hr(device->CreateRenderTargetView(targetTexture.Get(),nullptr,&targetView));
            targetDesc.Usage=D3D11_USAGE_STAGING;
            targetDesc.BindFlags=0;
            targetDesc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
            Hr(device->CreateTexture2D(&targetDesc,nullptr,&targetReadback));
            const auto domainPixelCode=compile("float4 main():SV_Target{return float4(1,0,0,1);}","ps_5_0");
            ComPtr<ID3D11PixelShader> domainPs;
            Hr(device->CreatePixelShader(domainPixelCode->GetBufferPointer(),domainPixelCode->GetBufferSize(),nullptr,&domainPs));
            const auto drawWithoutSo=[&](ID3D11Buffer* position,ID3D11Buffer* blend,UINT count) {
                constexpr UINT streamStrides[]{positionStride,blendStride},offsets[]{0,0},zero=0,instanceStride=sizeof(float);
                constexpr D3D11_VIEWPORT viewport{0,0,float(extent),float(extent),0,1};
                constexpr float clear[4]{};
                ID3D11Buffer* inputs[]{position,blend};
                auto* instance=instanceData.Get();
                auto* target=targetView.Get();
                context->OMSetRenderTargets(1,&target,nullptr);
                context->ClearRenderTargetView(target,clear);
                context->RSSetViewports(1,&viewport);
                context->IASetVertexBuffers(0,2,inputs,streamStrides,offsets);
                context->IASetVertexBuffers(3,1,&instance,&instanceStride,&zero);
                context->IASetInputLayout(domainLayout.Get());
                context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
                context->VSSetShader(domainVs.Get(),nullptr,0);
                context->PSSetShader(domainPs.Get(),nullptr,0);
                const auto before=snapshot();
                context->DrawInstanced(vertices,count,0,0);
                const auto after=snapshot();
                Check(after.scene==before.scene+1&&after.miScene==before.miScene,"a raster-only instanced draw is one native scene draw");
                context->OMSetRenderTargets(0,nullptr,nullptr);
                context->CopyResource(targetReadback.Get(),targetTexture.Get());
                D3D11_MAPPED_SUBRESOURCE mapped{};
                Hr(context->Map(targetReadback.Get(),0,D3D11_MAP_READ,0,&mapped));
                std::array<std::uint32_t,extent*extent> pixels{};
                for (UINT row=0;row<extent;++row)
                    std::memcpy(pixels.data()+row*extent,static_cast<const std::byte*>(mapped.pData)+row*mapped.RowPitch,extent*sizeof(pixels[0]));
                context->Unmap(targetReadback.Get(),0);
                return pixels;
            };
            const auto one=drawWithoutSo(plainPosition.Get(),plainBlend.Get(),1);
            const auto many=drawWithoutSo(plainPosition.Get(),plainBlend.Get(),maxInstances);
            const auto covered=[](const auto& pixels) { return std::count(pixels.begin(),pixels.end(),0xff0000ffu); };
            Check(covered(one)>0&&covered(many)>covered(one),"native no-SO raster observes the additional instances");
            Check(drawWithoutSo(gamePosition.Get(),gameBlend.Get(),1)==one&&
                drawWithoutSo(gamePosition.Get(),gameBlend.Get(),maxInstances)==many,"no-SO instanced draws preserve independently rendered pixels");
            std::printf("writer domain native raster: no SO single=%zu multi=%zu pixels match\n",
                static_cast<std::size_t>(covered(one)),static_cast<std::size_t>(covered(many)));
        }
        if (singleInstanceWriter) Check(instanceDelivered,"the zero-offset single-instance SO producer must deliver the same package pixels as Draw");
        return;
    }
    if (defaultWrite!=VodyanitsaDefaultWrite::None) {
        const auto nativeOutput=CreateVodyanitsaResizeFixtureOutput(device);
        Check(produce(plainPosition.Get(),plainBlend.Get(),nativeOutput.Get(),vertices)==0,"independent native producer");
        const auto native=render(nativeOutput.Get(),plainIndex.Get(),nullptr).second;
        Check(native[1]!=0&&native!=wanted,"native and package references must both cover distinguishable pixels");

        constexpr std::uint32_t defaultPositionKey=0xcbe4d0dc, defaultBlendKey=0x4f34fa9e;
        std::memcpy(&gamePositions.back()[9],&defaultPositionKey,sizeof(defaultPositionKey));
        gameBlends.back().joints[3]=defaultBlendKey;
        constexpr D3D11_BUFFER_DESC positionDesc{sizeof(gamePositions),D3D11_USAGE_DEFAULT,vertexFlags,0,0,0};
        constexpr D3D11_BUFFER_DESC blendDesc{sizeof(gameBlends),D3D11_USAGE_DEFAULT,vertexFlags,0,0,0};
        const auto resourceHash=[](const D3D11_BUFFER_DESC& desc,const void* bytes) {
            return gimi::ResourceCrc32c(gimi::ResourceCrc32c(0,bytes,desc.ByteWidth),&desc,sizeof(desc));
        };
        const auto positionHash=resourceHash(positionDesc,gamePositions.data());
        const auto blendHash=resourceHash(blendDesc,gameBlends.data());
        Check(positionHash==0x83b4afa7&&blendHash==0x7c7d6532,"DEFAULT input bytes and descriptors match the original INI rules");
        const auto captureInput=[&](bool hasInitial) {
            return std::pair{
                buffer(hasInitial?gamePositions.data():nullptr,positionDesc.ByteWidth,vertexFlags,D3D11_USAGE_DEFAULT),
                buffer(hasInitial?gameBlends.data():nullptr,blendDesc.ByteWidth,vertexFlags,D3D11_USAGE_DEFAULT)};
        };
        const auto [warmPosition,warmBlend]=captureInput(true);
        const auto warmOutput=CreateVodyanitsaResizeFixtureOutput(device);
        bool ready=false;
        for (unsigned attempt=0;attempt<32&&!ready;++attempt) {
            const auto writes=produce(warmPosition.Get(),warmBlend.Get(),warmOutput.Get(),vertices);
            const auto [draws,pixels]=render(warmOutput.Get(),gameIndex.Get(),nullptr);
            ready=writes==1&&draws==1&&pixels==wanted;
            std::printf("default-vb warm attempt=%u producer=%llu consumer=%llu packagePixels=%u ready=%u\n",
                attempt,writes,draws,unsigned(pixels==wanted),unsigned(ready));
            Hr(chain->Present(0,0));
        }
        Check(ready,"separate unwritten DEFAULT buffers must prepare the producer and consumer pipelines");

        const bool hasInitial=defaultWrite!=VodyanitsaDefaultWrite::NoInitial;
        const auto [position,blend]=captureInput(hasInitial);
        D3D11_BUFFER_DESC actualPosition{},actualBlend{};
        position->GetDesc(&actualPosition);blend->GetDesc(&actualBlend);
        Check(std::memcmp(&actualPosition,&positionDesc,sizeof(positionDesc))==0&&
            std::memcmp(&actualBlend,&blendDesc,sizeof(blendDesc))==0,"fixture is using the requested pure DEFAULT vertex buffers");
        const auto output=CreateVodyanitsaResizeFixtureOutput(device);
        std::array<Position,vertices> uploadPositions=gamePositions;
        std::array<Blend,vertices> uploadBlends=gameBlends;
        const bool changed=defaultWrite==VodyanitsaDefaultWrite::ChangedBytes||defaultWrite==VodyanitsaDefaultWrite::Partial;
        if (changed) {
            const auto marker=defaultPositionKey^1u;
            std::memcpy(&uploadPositions.back()[9],&marker,sizeof(marker));
            uploadBlends.back().joints[3]^=1u;
        }
        if (defaultWrite==VodyanitsaDefaultWrite::Partial) {
            const D3D11_BOX positionTail{positionDesc.ByteWidth-4,0,0,positionDesc.ByteWidth,1,1};
            const D3D11_BOX blendTail{blendDesc.ByteWidth-4,0,0,blendDesc.ByteWidth,1,1};
            context->UpdateSubresource(position.Get(),0,&positionTail,&uploadPositions.back()[9],0,0);
            context->UpdateSubresource(blend.Get(),0,&blendTail,&uploadBlends.back().joints[3],0,0);
        } else if (defaultWrite!=VodyanitsaDefaultWrite::Unwritten) {
            context->UpdateSubresource(position.Get(),0,nullptr,uploadPositions.data(),0,0);
            context->UpdateSubresource(blend.Get(),0,nullptr,uploadBlends.data(),0,0);
        }
        const char* update=defaultWrite==VodyanitsaDefaultWrite::Unwritten?"none":
            defaultWrite==VodyanitsaDefaultWrite::Partial?"partial-changed":"whole";
        std::printf("default-vb caller usage=%u bind=%u cpu=0 misc=0 initial=%u update=%s sameBytes=%u "
            "position=%u/%u/%08X->%08X blend=%u/%u/%08X->%08X priorTargetWriters=0\n",
            unsigned(actualPosition.Usage),actualPosition.BindFlags,unsigned(hasInitial),update,unsigned(hasInitial&&!changed),
            positionStride,actualPosition.ByteWidth,hasInitial?positionHash:0,resourceHash(actualPosition,uploadPositions.data()),
            blendStride,actualBlend.ByteWidth,hasInitial?blendHash:0,resourceHash(actualBlend,uploadBlends.data()));
        const auto writes=produce(position.Get(),blend.Get(),output.Get(),vertices);
        inspect();const std::string producerStatus=diagnostics.message;
        const auto [draws,pixels]=render(output.Get(),gameIndex.Get(),nullptr);
        inspect();
        std::printf("default-vb first producer=%llu consumer=%llu pixels=%08X/%u package=%08X/%u native=%08X/%u "
            "producerStatus=%s consumerStatus=%s\n",writes,draws,pixels[0],pixels[1],wanted[0],wanted[1],
            native[0],native[1],producerStatus.c_str(),diagnostics.message);
        const bool expectedPackage=defaultWrite==VodyanitsaDefaultWrite::Unwritten||defaultWrite==VodyanitsaDefaultWrite::SameBytes;
        if (expectedPackage)
            Check(writes==1&&draws==1&&pixels==wanted,"first eligible DEFAULT producer and consumer must deliver package pixels");
        else
            Check(!writes&&!draws&&pixels==native,"DEFAULT input without matching creation bytes must remain native");
        return;
    }
    std::array<std::uint32_t,2> shortWanted{}, positionOnlyWanted{};
    if (tbuffer) {
        Check(produce(modPosition.Get(),modBlend.Get(),shortReference.Get(),part.vertices,true)==0,"independent short tbuffer reference");
        shortWanted=render(shortReference.Get(),modIndex.Get(),image.Get()).second;
        Check(shortWanted!=wanted,"the original tbuffer view bounds affect shader output");
        positionOnlyWanted=render(reference.Get(),modIndex.Get(),image.Get(),nullptr,false).second;
        Check(positionOnlyWanted==wanted,"the position-only shader preserves the direct reference");
    }
    const auto run=[&](ID3D11Buffer* existing=nullptr) {
        const auto skinned=existing?ComPtr<ID3D11Buffer>(existing):CreateVodyanitsaResizeFixtureOutput(device);
        D3D11_BUFFER_DESC desc{};skinned->GetDesc(&desc);
        Check(desc.ByteWidth==(existing?vertices:part.vertices)*positionStride,"caller output has the expected creation-time size");
        Check(produce(plainPosition.Get(),plainBlend.Get(),skinned.Get(),vertices)==0,"nonmatching producer keeps original streams");
        const auto original=render(skinned.Get(),plainIndex.Get(),nullptr).second;
        Check(original!=wanted,"original geometry differs from the direct replacement");
        unsigned delivered=0;
        for (unsigned tick=0;tick<32&&delivered<2;++tick) {
            const auto writes=produce(gamePosition.Get(),gameBlend.Get(),skinned.Get(),vertices);
            if (!tick) Check(writes==1,"the first named SO producer must submit without a second producer or Present");
            inspect();const std::string producerStatus=diagnostics.message;
            const auto [draws,pixels]=render(skinned.Get(),gameIndex.Get(),nullptr);
            inspect();
            std::printf("skin tick=%u producer=%llu consumer=%llu pixels=%08X/%u expected=%08X/%u producerStatus=%s consumerStatus=%s\n",
                tick,writes,draws,pixels[0],pixels[1],wanted[0],wanted[1],producerStatus.c_str(),diagnostics.message);
            if(writes&&draws) {
                Check(writes==1&&draws==1&&pixels==wanted,"GPU produced the same skinned geometry as the original package streams");
                ++delivered;
            } else delivered=0;
            Hr(chain->Present(0,0));
        }
        Check(delivered==2,"replacement producer and consumer must succeed together on consecutive frames");
        if (motionCase) {
            const auto current=CreateVodyanitsaResizeFixtureOutput(device);
            checkMotion(skinned.Get(),current.Get());
            return;
        }
        Check(produce(gamePosition.Get(),gameBlend.Get(),skinned.Get(),vertices)==1,"replacement producer runs before native fallback");
        const auto [bypassDraws,bypassPixels]=render(skinned.Get(),plainIndex.Get(),nullptr);
        Check(!bypassDraws&&bypassPixels==original,"same-frame native fallback never reads replacement vertices");
        const auto [isolatedDraws,isolatedPixels]=render(skinned.Get(),gameIndex.Get(),nullptr);
        Check(isolatedDraws==1&&isolatedPixels==wanted,"replacement draw reads its own same-frame stream after native fallback");
        Hr(chain->Present(0,0));
        if (existing) {
            const auto [staleDraws,stalePixels]=render(skinned.Get(),gameIndex.Get(),nullptr);
            Check(!staleDraws&&stalePixels==original,"the next frame cannot read the larger replacement without a current writer");
            Check(produce(gamePosition.Get(),gameBlend.Get(),skinned.Get(),vertices)==1,"replacement can reuse its private output");
            const auto [freshDraws,freshPixels]=render(skinned.Get(),gameIndex.Get(),nullptr);
            Check(freshDraws==1&&freshPixels==wanted,"early output replacement resumes after the same-frame write");
            skinned->GetDesc(&desc);
            Check(desc.ByteWidth==vertices*positionStride,"submitting the larger replacement leaves the caller's buffer unchanged");
            std::puts("early SO: native descriptor and pixels unchanged; replacement range consumed; stale frame rejected");
            return;
        }
        if (tbuffer) {
            const auto shortSkinned=CreateVodyanitsaResizeFixtureOutput(device);
            Check(produce(gamePosition.Get(),gameBlend.Get(),shortSkinned.Get(),vertices,true)==1,
                "short tbuffer view uses the original shader path");
            const auto [shortDraws,shortPixels]=render(shortSkinned.Get(),gameIndex.Get(),nullptr);
            Check(shortDraws==1&&shortPixels==shortWanted,
                "short tbuffer production and indexed consumption match direct D3D11 output");
            Check(produce(gamePosition.Get(),gameBlend.Get(),skinned.Get(),vertices)==1,"full tbuffer uses the same pipeline");
            const auto [recovered,pixels]=render(skinned.Get(),gameIndex.Get(),nullptr);
            Check(recovered==1&&pixels==wanted,"full tbuffer produces the direct reference mesh");

            Check(produce(fullGamePosition.Get(),fullGameBlend.Get(),shortSkinned.Get(),part.vertices)==0,
                "the separate auxiliary stream was overwritten by a full native write");
            const auto auxiliaryReference=render(skinned.Get(),plainIndex.Get(),nullptr,shortSkinned.Get()).second;
            const auto [auxiliaryDraws,auxiliaryPixels]=render(skinned.Get(),gameIndex.Get(),nullptr,shortSkinned.Get());
            Check(!auxiliaryDraws&&auxiliaryPixels==auxiliaryReference,
                "valid slot zero must not authorize package indices with an unproven auxiliary stream");
            Check(produce(plainPosition.Get(),plainBlend.Get(),shortSkinned.Get(),vertices)==0,
                "the separate auxiliary stream has a short native write");
            const auto shortAuxiliaryReference=render(skinned.Get(),plainIndex.Get(),nullptr,shortSkinned.Get()).second;
            const auto [shortAuxiliaryDraws,shortAuxiliaryPixels]=render(skinned.Get(),gameIndex.Get(),nullptr,shortSkinned.Get());
            Check(!shortAuxiliaryDraws&&shortAuxiliaryPixels==shortAuxiliaryReference,
                "valid slot zero must not authorize an indexed read past the auxiliary stream write");
            render(skinned.Get(),gameIndex.Get(),nullptr,shortSkinned.Get(),false);
            Hr(chain->Present(0,0));
            Check(produce(gamePosition.Get(),gameBlend.Get(),skinned.Get(),vertices)==1,
                "position-only pass shares the current replacement producer");
            Check(produce(plainPosition.Get(),plainBlend.Get(),shortSkinned.Get(),vertices)==0,
                "the unread auxiliary slot still has only a short native write");
            const auto [positionOnlyDraws,positionOnlyPixels]=render(skinned.Get(),gameIndex.Get(),nullptr,shortSkinned.Get(),false);
            std::printf("skin unread-slot2 draws=%llu pixels=%08X/%u expected=%08X/%u\n",positionOnlyDraws,
                positionOnlyPixels[0],positionOnlyPixels[1],positionOnlyWanted[0],positionOnlyWanted[1]);
            Check(positionOnlyDraws==1&&positionOnlyPixels==positionOnlyWanted,
                "a layout slot not read by the current shader must not reject the replacement");
            Check(produce(fullGamePosition.Get(),fullGameBlend.Get(),shortSkinned.Get(),part.vertices)==0,
                "the unread auxiliary slot was overwritten with a full native stream");
            const auto [unprovenDraws,unprovenPixels]=render(skinned.Get(),gameIndex.Get(),nullptr,shortSkinned.Get(),false);
            Check(unprovenDraws==1&&unprovenPixels==positionOnlyWanted,
                "an unread stream needs no replacement receipt even after a full native overwrite");
        }
        Check(produce(fullGamePosition.Get(),fullGameBlend.Get(),skinned.Get(),part.vertices)==0,
            "full native overwrite keeps original streams");
        const auto nativePixels=render(skinned.Get(),plainIndex.Get(),nullptr).second;
        Check(nativePixels==original&&nativePixels[1]!=0,"full native reference covers the original mesh");
        const auto [mixedDraws,mixedPixels]=render(skinned.Get(),gameIndex.Get(),nullptr);
        Check(!mixedDraws&&mixedPixels==nativePixels,"full native stream must not be mixed with package indices or material");
        Check(produce(gamePosition.Get(),gameBlend.Get(),skinned.Get(),vertices)==1,"replacement recovers after native overwrite");
        const auto [freshDraws,freshPixels]=render(skinned.Get(),gameIndex.Get(),nullptr);
        Check(freshDraws==1&&freshPixels==wanted,"fresh producer recovers the reference mesh");
        Hr(chain->Present(0,0));
        const auto staleReference=render(skinned.Get(),plainIndex.Get(),nullptr).second;
        const auto [staleDraws,stalePixels]=render(skinned.Get(),gameIndex.Get(),nullptr);
        Check(!staleDraws&&stalePixels==staleReference&&stalePixels==original,
            "stale replacement stream falls back to the independent native reference");
        // Blend alone requests more vertices than the unchanged Position stream.
        Check(produce(plainPosition.Get(),gameBlend.Get(),skinned.Get(),vertices)==0,"blend-only producer falls back before an out-of-range read");
        const auto [draws,pixels]=render(skinned.Get(),gameIndex.Get(),nullptr);
        Check(!draws&&pixels==original,"short fallback output does not reuse the old mod tail");
        if (tbuffer) {
            Hr(chain->Present(0,0));
            auto updated=transforms;
            for (auto& transform:updated) transform[0]+=0.25f;
            uploadBones(updated);
            Check(produce(modPosition.Get(),modBlend.Get(),reference.Get(),part.vertices)==0,"direct producer uses the reuploaded palette");
            const auto updatedWanted=render(reference.Get(),modIndex.Get(),image.Get()).second;
            Check(updatedWanted!=wanted&&updatedWanted[1]!=0,"updated palette changes the skinned mesh");
            Check(produce(gamePosition.Get(),gameBlend.Get(),skinned.Get(),vertices)==1,"replacement producer accepts the reuploaded tbuffer");
            const auto [updatedDraws,updatedPixels]=render(skinned.Get(),gameIndex.Get(),nullptr);
            Check(updatedDraws==1&&updatedPixels==updatedWanted,"replacement consumer uses the current upload, not the previous palette");
            uploadBones(transforms);
        }
        Hr(chain->Present(0,0));
        Check(produce(gamePosition.Get(),gameBlend.Get(),skinned.Get(),vertices,false,true)==1,
            "isolated producer precedes a second native stream output draw");
        Check(readAppended(skinned.Get())==appended,"isolated producer preserves the native SO prefix and append cursor");
    };
    run(earlyOutput);context->ClearState();run();
}
