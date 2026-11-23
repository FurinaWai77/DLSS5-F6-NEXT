#pragma once

inline void WriteCoverageFixture()
{
    std::filesystem::create_directories("Mods/MaskFixture");
    std::ifstream source("mask-source.ini", std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(source)), std::istreambuf_iterator<char>());
    const auto rules = text.find("[ShaderRegex");
    Check(rules != text.npos, "original coverage rules available");
    std::ofstream host("fixture-host.ini", std::ios::binary);
    host << "[Include]\ninclude_recursive=Mods\n[ShaderRegexFixture]\nshader_model=vs_5_0\nchecktextureoverride=ib\n"
         << text.substr(rules);
    constexpr D3D11_BUFFER_DESC desc{12, D3D11_USAGE_IMMUTABLE, D3D11_BIND_INDEX_BUFFER, 0, 0, 0};
    constexpr std::array<std::uint16_t, 6> replacement{0,1,2,3,4,5};
    File("Mods/MaskFixture/replacement.ib", replacement.data(), sizeof(replacement));
    std::ofstream package("Mods/MaskFixture/mi.ini");
    const std::array names{"black", "gray", "white", "unmasked"};
    constexpr std::array<std::uint32_t, 3> colors{0xff000000,0xff808080,0xffffffff};
    for (UINT index = 0; index < names.size(); ++index)
    {
        auto indices = replacement;
        std::swap(indices[3], indices[3 + index % 3]);
        if (index == 3) std::swap(indices[0], indices[1]);
        else Dds((std::string("Mods/MaskFixture/") + names[index] + ".dds").c_str(), colors[index]);
        const auto hash = FixtureCrc(FixtureCrc(0, indices.data(), sizeof(indices)), &desc, sizeof(desc));
        package << "[TextureOverride" << names[index] << "]\nhash=" << std::hex << std::setw(8) << std::setfill('0') << hash
                << std::dec << "\nhandling=skip\nib=ResourceIndex\n";
        if (index != 3) package << "ResourceSaved=ref ps-t119\nps-t119=Resource" << names[index] << '\n';
        package << "drawindexed=6,0,0\n";
        if (index != 3) package << "ps-t119=ref ResourceSaved\nResourceSaved=null\n[Resource" << names[index] << "]\nfilename=" << names[index] << ".dds\n";
    }
    package << "[ResourceSaved]\n[ResourceIndex]\nfilename=replacement.ib\nformat=R16_UINT\n";
}

template<class RasterSnapshot, class Inspect>
void RunCoverageFixture(ID3D11Device* device, ID3D11DeviceContext* context, IDXGISwapChain* chain,
                        RasterSnapshot&& snapshot, Inspect&& inspect, const gimi::runtime::CaptureDiagnostics& status)
{
    const auto buffer = [&](const void* data, UINT bytes, UINT binds) {
        ComPtr<ID3D11Buffer> result;
        const D3D11_BUFFER_DESC desc{bytes, D3D11_USAGE_IMMUTABLE, binds, 0, 0, 0};
        const D3D11_SUBRESOURCE_DATA initial{data,0,0};
        Hr(device->CreateBuffer(&desc, &initial, &result)); return result;
    };
    const auto vertex = [&](const char* source) {
        const auto code = Compile(source, "vs_5_0");
        ComPtr<ID3D11VertexShader> shader;
        Hr(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader));
        constexpr D3D11_INPUT_ELEMENT_DESC element{"POSITION",0,DXGI_FORMAT_R32G32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0};
        ComPtr<ID3D11InputLayout> layout;
        Hr(device->CreateInputLayout(&element, 1, code->GetBufferPointer(), code->GetBufferSize(), &layout));
        return std::pair{shader,layout};
    };
    const auto [vs, layout] = vertex("struct Output{float4 p:SV_Position;float2 uv:TEXCOORD0;float4 pad1:TEXCOORD1;"
        "float4 pad2:TEXCOORD2;float4 depth:TEXCOORD3;}; Output main(float2 p:POSITION){Output o;"
        "o.p=float4(p,0,1);o.uv=p*0.5+0.5;o.pad1=1;o.pad2=1;o.depth=float4(1,2,0.25,4);return o;}");
    const auto [badVs, badLayout] = vertex("struct Output{float4 p:SV_Position;uint4 pad0:TEXCOORD0;float4 pad1:TEXCOORD1;"
        "float4 pad2:TEXCOORD2;float4 depth:TEXCOORD3;}; Output main(float2 p:POSITION){Output o;"
        "o.p=float4(p,0,1);o.pad0=1;o.pad1=1;o.pad2=1;o.depth=float4(1,2,0.25,4);return o;}");
    const auto pixel = [&](const char* source) {
        ComPtr<ID3D11PixelShader> shader;
        const auto code = Compile(source, "ps_4_0");
        Hr(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader));
        return shader;
    };
    const auto depth = pixel("float4 main(float4 p:SV_Position,float2 uv:TEXCOORD0,float4 pad1:TEXCOORD1,"
        "float4 pad2:TEXCOORD2,float4 depth:TEXCOORD3):SV_Target{return float4(depth.zzz,1);}");
    const auto shadow = pixel("float4 main():SV_Target{return 0;}");
    const auto vb = buffer(Full.data(), sizeof(Full), D3D11_BIND_VERTEX_BUFFER);
    std::array<ComPtr<ID3D11Buffer>, 5> ibs;
    constexpr std::array<std::uint16_t, 6> indices{0,1,2,3,4,5};
    for (UINT index = 0; index < ibs.size(); ++index)
    {
        auto variant = indices;
        std::swap(variant[3], variant[3 + index % 3]);
        if (index == 3) std::swap(variant[0], variant[1]);
        if (index == 4) std::swap(variant[0], variant[2]);
        ibs[index] = buffer(variant.data(), sizeof(variant), D3D11_BIND_INDEX_BUFFER);
    }
    constexpr UINT extent = 64;
    D3D11_TEXTURE2D_DESC desc{extent,extent,1,1,DXGI_FORMAT_R8G8B8A8_UNORM,{1,0},D3D11_USAGE_DEFAULT,D3D11_BIND_RENDER_TARGET,0,0};
    ComPtr<ID3D11Texture2D> image, staging;
    Hr(device->CreateTexture2D(&desc, nullptr, &image));
    ComPtr<ID3D11RenderTargetView> target; Hr(device->CreateRenderTargetView(image.Get(), nullptr, &target));
    desc.Usage = D3D11_USAGE_STAGING; desc.BindFlags = 0; desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Hr(device->CreateTexture2D(&desc, nullptr, &staging));
    desc.Width = desc.Height = 1; desc.Usage = D3D11_USAGE_IMMUTABLE; desc.BindFlags = D3D11_BIND_SHADER_RESOURCE; desc.CPUAccessFlags = 0;
    constexpr UINT color = 0xffff00ff;
    const D3D11_SUBRESOURCE_DATA initial{&color,4,0};
    ComPtr<ID3D11Texture2D> texture; Hr(device->CreateTexture2D(&desc, &initial, &texture));
    ComPtr<ID3D11ShaderResourceView> sentinel; Hr(device->CreateShaderResourceView(texture.Get(), nullptr, &sentinel));
    D3D11_RASTERIZER_DESC raster{}; raster.FillMode = D3D11_FILL_SOLID; raster.CullMode = D3D11_CULL_NONE; raster.DepthClipEnable = TRUE;
    ComPtr<ID3D11RasterizerState> rs; Hr(device->CreateRasterizerState(&raster, &rs));
    const auto draw = [&](ID3D11PixelShader* ps, unsigned variant, bool incompatible = false) {
        auto* output = target.Get(); context->OMSetRenderTargets(1, &output, nullptr);
        constexpr float clear[4]{1,0,1,1}; context->ClearRenderTargetView(target.Get(), clear);
        constexpr D3D11_VIEWPORT viewport{0,0,float(extent),float(extent),0,1}; context->RSSetViewports(1, &viewport); context->RSSetState(rs.Get());
        auto* positions = vb.Get(); constexpr UINT stride = sizeof(Vertex), offset = 0;
        context->IASetVertexBuffers(0,1,&positions,&stride,&offset); context->IASetIndexBuffer(ibs[variant].Get(), DXGI_FORMAT_R16_UINT, 0);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); context->IASetInputLayout(incompatible ? badLayout.Get() : layout.Get());
        context->VSSetShader(incompatible ? badVs.Get() : vs.Get(), nullptr, 0); context->PSSetShader(ps, nullptr, 0);
        auto* slot = sentinel.Get(); context->PSSetShaderResources(119,1,&slot);
        const auto before = snapshot(); context->DrawIndexed(6,0,0); const auto after = snapshot();
        ComPtr<ID3D11PixelShader> restored; context->PSGetShader(&restored, nullptr, nullptr);
        ComPtr<ID3D11ShaderResourceView> bound; context->PSGetShaderResources(119, 1, &bound);
        Check(restored.Get() == ps && bound == sentinel, "PS and original t119 restored after each physical draw");
        context->CopyResource(staging.Get(), image.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{}; Hr(context->Map(staging.Get(),0,D3D11_MAP_READ,0,&mapped));
        unsigned written = 0;
        for (unsigned row = 0; row < extent; ++row)
        {
            const auto* line = reinterpret_cast<const UINT*>(static_cast<const char*>(mapped.pData) + row * mapped.RowPitch);
            for (unsigned column = 0; column < extent; ++column) written += line[column] != color;
        }
        context->Unmap(staging.Get(),0);
        return std::pair{after.miScene - before.miScene, written};
    };
    unsigned consecutive = 0;
    for (unsigned attempt = 0; attempt < 16 && consecutive < 4; ++attempt)
    {
        Hr(chain->Present(0,0));
        const auto black = draw(depth.Get(),0), gray = draw(depth.Get(),1), white = draw(depth.Get(),2), clear = draw(depth.Get(),3);
        const auto native = draw(depth.Get(),4), noUv = draw(shadow.Get(),2), noUvClear = draw(shadow.Get(),3);
        const auto bad = draw(depth.Get(),0,true);
        inspect();
        std::printf("coverage depth B/G/W=%u/%u/%u unmasked=%u unrelated=%u shadow=%u/%u linkage=%llu/%u status=%s\n",
            black.second, gray.second, white.second, clear.second, native.second, noUv.second, noUvClear.second,
            bad.first, bad.second, status.message);
        if (!black.first || !noUv.first) { Check(!consecutive,"qualified coverage must not regress"); continue; }
        Check(black.second == 0 && gray.second > 1800 && gray.second < 2300 && white.second == extent * extent && clear.second == white.second,
              "depth mask needs linked UV, with black clipping, gray dither, and full white or unmasked coverage");
        Check(native.first == 0 && native.second == white.second && noUv.second == 0 && noUvClear.second == white.second,
              "unrelated and unmasked draws preserve the original while no-UV shadow mask discards");
        Check(!bad.first && bad.second == white.second,"incompatible VS does not receive a wider PS signature");
        ++consecutive;
    }
    Check(consecutive == 4, "four consecutive coverage checks pass for both authentic shader rules");
}
