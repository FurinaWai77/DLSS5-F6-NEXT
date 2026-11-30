#include <mods/gimi/GimiDxbcBridge.h>
#include <mods/gimi/GimiShaderTools.h>
#include "camera_packet.h"
#include <d3dcompiler.h>
#include <iostream>

using Microsoft::WRL::ComPtr;
using namespace gimi;

namespace
{
void Require(bool value, const std::string& message)
{
    if (!value) throw std::runtime_error(message);
}
ComPtr<ID3DBlob> Compile(const char* source, const char* profile)
{
    ComPtr<ID3DBlob> code, error;
    const auto result = D3DCompile(source, std::strlen(source), nullptr, nullptr, nullptr, "main", profile, 0, 0, &code, &error);
    Require(SUCCEEDED(result), error ? static_cast<const char*>(error->GetBufferPointer()) : "D3DCompile");
    return code;
}
std::string FadeShader(std::string_view profile, unsigned slot, char lane, unsigned uv, unsigned branch)
{
    const auto sample = profile == "ps_5_0" ? "sample_indexable(texture2d)(float,float,float,float)" : "sample";
    auto witness = "mul r1.xyzw, v0.xyxy, cb0[" + std::to_string(uv) + "].xyzw\n" + sample + " r1.xyzw, r1.xyxx, t0.xyzw, s0\n";
    if (branch == 1) witness = "dp3 r1.x, v1.xyzx, v1.xyzx\nrsq r1.x, r1.x\nmul r1.xyz, r1.xxxx, v1.xyzx\n";
    if (branch == 2) witness = "mov r1.x, v2.w\nmov r1.y, v3.w\nmov r1.z, v4.w\nadd r1.xyz, -r1.xyzx, cb0[5].xyzx\n";
    return "dp2 r0.x, v0.xyxx, l(0.0671105608, 0.00583714992, 0.000000, 0.000000)\n"
           "frc r0.x, r0.x\nmul r0.x, r0.x, l(52.982918)\nfrc r0.x, r0.x\n"
           "add r0.x, -r0.x, cb0[" + std::to_string(slot) + "]." + lane + "\nlt r0.x, r0.x, l(0.000000)\n"
           "discard_nz r0.x\n" + witness + "ld r1.xyzw, l(0, 0, 0, 0), t120.xyzw\nmov o0.xyzw, r1.xyzw\nret\n";
}
}

int wmain(int argc, wchar_t** argv)
{
    try
    {
        Require(argc == 3, "Expected original CloseCamera.ini and driver");
        LoadRequest request; request.packages = {std::filesystem::canonical(argv[1])};
        auto config = LoadConfig(request); Require(bool(config), "Original package load failed");
        CompileRequest compile; compile.config = config.config; compile.package = compile.apmiConstantIdentity = true;
        auto compiled = CompilePlan(compile); Require(bool(compiled), compiled ? "" : compiled.diagnostics.front().message);
        Require(compiled.plan->CameraFadeOnly() && compiled.plan->ShaderRegexGroups().size() == 6 && !compiled.plan->Touches().iniParameters, "Expected six original no-resource groups");
        std::vector<Diagnostic> diagnostics;
        auto library = ShaderRegexLibrary::Compile(compiled.plan, diagnostics); Require(bool(library), "PCRE compilation");
        ComPtr<ID3D11Device> device; ComPtr<ID3D11DeviceContext> context;
        const auto driver = std::wstring_view(argv[2]) == L"warp" ? D3D_DRIVER_TYPE_WARP : D3D_DRIVER_TYPE_HARDWARE;
        Require(SUCCEEDED(D3D11CreateDevice(nullptr, driver, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)), "create device");
        D3D11_TEXTURE2D_DESC texture{}; texture.Width = texture.Height = texture.ArraySize = texture.MipLevels = texture.SampleDesc.Count = 1;
        texture.Format = DXGI_FORMAT_R8G8B8A8_UNORM; texture.BindFlags = D3D11_BIND_RENDER_TARGET;
        ComPtr<ID3D11Texture2D> color, staging; ComPtr<ID3D11RenderTargetView> target;
        Require(SUCCEEDED(device->CreateTexture2D(&texture, nullptr, &color)) && SUCCEEDED(device->CreateRenderTargetView(color.Get(), nullptr, &target)), "create render target");
        texture.Usage = D3D11_USAGE_STAGING; texture.CPUAccessFlags = D3D11_CPU_ACCESS_READ; texture.BindFlags = 0;
        Require(SUCCEEDED(device->CreateTexture2D(&texture, nullptr, &staging)), "create readback");
        const auto vertexCode = Compile("struct V{float4 p:SV_Position;float4 a:TEXCOORD0;float4 b:TEXCOORD1;float4 c:TEXCOORD2;float4 d:TEXCOORD3;}; V main(float2 pos:POSITION){V o;o.p=float4(pos,0,1);o.a=o.b=o.c=o.d=1;return o;}", "vs_4_0");
        ComPtr<ID3D11VertexShader> vertex;
        Require(SUCCEEDED(device->CreateVertexShader(vertexCode->GetBufferPointer(), vertexCode->GetBufferSize(), nullptr, &vertex)), "create VS");
        context->VSSetShader(vertex.Get(), nullptr, 0); context->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);
        D3D11_VIEWPORT viewport{0,0,1,1,0,1}; context->RSSetViewports(1, &viewport);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        std::array<float, 4 * 74> values; values.fill(-2);
        D3D11_BUFFER_DESC buffer{}; buffer.ByteWidth = sizeof(values); buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        D3D11_SUBRESOURCE_DATA data{values.data()}; ComPtr<ID3D11Buffer> constants;
        Require(SUCCEEDED(device->CreateBuffer(&buffer, &data, &constants)), "create material constants");
        context->PSSetConstantBuffers(0, 1, constants.GetAddressOf());
        texture.Usage = D3D11_USAGE_IMMUTABLE; texture.CPUAccessFlags = 0; texture.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        const std::uint32_t red = 0xff0000ffu; D3D11_SUBRESOURCE_DATA texel{&red, 4};
        ComPtr<ID3D11Texture2D> sentinel; ComPtr<ID3D11ShaderResourceView> view;
        Require(SUCCEEDED(device->CreateTexture2D(&texture, &texel, &sentinel)) &&
                SUCCEEDED(device->CreateShaderResourceView(sentinel.Get(), nullptr, &view)), "create game-owned t120 sentinel");
        context->PSSetShaderResources(IniParameterRegister, 1, view.GetAddressOf());
        CameraPacket owner; owner.device = device.Get(); owner.context = context.Get(); owner.expectedView = view.Get();
        ComPtr<ID3D11Device5> device5;
        Require(SUCCEEDED(device.As(&device5)) && SUCCEEDED(context.As(&owner.queue)) && SUCCEEDED(device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&owner.fence))), "create owner fence");
        auto game = std::make_shared<CameraBuffer>(); const float positions[] = {-1,1,3,1,-1,-3};
        buffer.ByteWidth = sizeof(positions); buffer.BindFlags = D3D11_BIND_VERTEX_BUFFER; buffer.Usage = D3D11_USAGE_IMMUTABLE;
        data.pSysMem = positions; Require(SUCCEEDED(device->CreateBuffer(&buffer, &data, &game->buffer)), "game VB");
        auto& value = owner.vertex.value; value.binding = {7,0,1,8,0,0,sizeof(positions)};
        value.resource = value.buffer = game->buffer.Get(); value.identity.knowledge = Knowledge::Known;
        value.identity.kind = IdentityKind::Buffer; value.identity.origin = ResourceOrigin::Game; value.identity.object = 7;
        value.identity.contentGeneration = value.identity.descriptorGeneration = value.identity.deviceGeneration = 1;
        value.identity.contentKnown = value.identity.hashKnown = true; value.identity.buffer = buffer;
        Require(HashBuffer(buffer, {positions, sizeof(positions)}, value.identity.dataHash, value.identity.upstreamHash), "hash vertex source");
        owner.vertex.game = game; owner.vertex.stableReadOnly = true;
        UINT stride = 8, offset = 0; context->IASetVertexBuffers(0, 1, game->buffer.GetAddressOf(), &stride, &offset);
        const D3D11_INPUT_ELEMENT_DESC element{"POSITION",0,DXGI_FORMAT_R32G32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0};
        ComPtr<ID3D11InputLayout> input; Require(SUCCEEDED(device->CreateInputLayout(&element, 1, vertexCode->GetBufferPointer(), vertexCode->GetBufferSize(), &input)), "input layout"); context->IASetInputLayout(input.Get());
        LayoutRequest layout; layout.contract = 1; layout.vertexShaderHash = 18; layout.strides[0] = 8;
        layout.elements = {{"POSITION",0,0,0,DXGI_FORMAT_R32G32_FLOAT}}; const auto contract = CompileLayout(layout); Require(bool(contract), "typed layout");
        const auto files = PreloadResources(compiled.plan); Require(bool(files), "resource preload");
        const auto resources = CreateDx11Resources(files.files, device.Get(), 1, 1); Require(bool(resources), "device resources");
        CommandState state(compiled.plan); Dx11Executor executor(compiled.plan->Limits().actions, 2, device.Get(), resources.resources, nullptr);
        Dx11ExecutionRequest packet; packet.enabled = true; packet.device = device.Get(); packet.context = context.Get(); packet.commands = &state;
        packet.statics = resources.resources; packet.resources = &owner; packet.owner = &owner; packet.programCount = 1;
        packet.draw.drawIndexed = false; packet.draw.vertexCount = 3; packet.draw.physicalCall = PhysicalDrawCall::Draw;
        packet.originalDraw = +[](ID3D11DeviceContext* immediate, UINT count, UINT first){ immediate->Draw(count,first); };
        packet.pipeline.owner = std::make_shared<CameraPipeline>(); packet.pipeline.layout = contract.layout; packet.pipeline.inputLayout = input.Get();
        packet.pipeline.vertexShader = vertex.Get(); packet.pipeline.vertexIdentity = {Knowledge::Known,18,2,1}; packet.pipeline.epochs = {1,1,1,1,1};
        packet.pipeline.qualified = contract.layout->Qualify(9,1,&element,1,packet.pipeline.vertexIdentity);
        packet.pipeline.topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST; Dx11VertexInputs vsInputs{}; vsInputs.qualified = true; packet.pipeline.vertexInputs = &vsInputs;
        dxbc::PixelBindings pixelInputs{}; pixelInputs.qualified = true; packet.pipeline.pixelInputs = &pixelInputs;
        std::vector<std::uint8_t> admissions(compiled.plan->Programs().size(), SelectPassive); packet.selectionPrograms = admissions.data(); packet.useRasterBatch = true;
        const float blue[4] = {0,0,1,1};
        const auto readPixel = [&] {
            context->CopyResource(staging.Get(), color.Get());
            D3D11_MAPPED_SUBRESOURCE mapped{}; Require(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "read pixel");
            std::uint32_t pixel; std::memcpy(&pixel, mapped.pData, sizeof(pixel)); context->Unmap(staging.Get(), 0); return pixel;
        };
        const auto draw = [&](ID3D11PixelShader* shader) {
            context->ClearRenderTargetView(target.Get(), blue); context->PSSetShader(shader, nullptr, 0); context->Draw(3,0); return readPixel();
        };
        unsigned compared = 0;
        for (const auto profile : {"ps_4_0", "ps_4_1", "ps_5_0"})
        {
            const auto donor = Compile("cbuffer B:register(b0){float4 mat[74];}; Texture2D tex:register(t0); Texture2D game:register(t120); SamplerState ss:register(s0); float4 main(float4 p:SV_Position,float4 a:TEXCOORD0,float4 b:TEXCOORD1,float4 c:TEXCOORD2,float4 d:TEXCOORD3):SV_Target{return tex.Sample(ss,p.xy)*mat[73]+game.Load(int3(0,0,0))+a+b+c+d;}", profile);
            const auto ptr = static_cast<const std::uint8_t*>(donor->GetBufferPointer());
            std::vector<std::uint8_t> seed(ptr, ptr + donor->GetBufferSize()); std::string text, error;
            Require(dxbc::Disassemble(seed, text, error), error);
            const auto temps = text.find("dcl_temps "); Require(temps != text.npos, "donor temp declaration");
            const auto header = text.substr(0, temps) + "dcl_temps 2\n";
            struct Variant { unsigned fade; char lane; unsigned uv, branch = 0; };
            for (const auto variant : {Variant{73,'z',71}, {34,'y',32}, {32,'y',30}, {32,'y',30,1}, {17,'z',22}, {17,'z',22,2}, {4,'x',9}, {0,'y',4}, {73,'z',70}})
            {
                const bool matches = variant.uv != 70;
                std::vector<std::uint8_t> bytes;
                Require(dxbc::AssemblePreservingSignatures(header + FadeShader(profile, variant.fade, variant.lane, variant.uv, variant.branch), seed, bytes, error), error);
                ComPtr<ID3D11PixelShader> original; ComPtr<ID3D11ShaderReflection> reflection; D3D11_SHADER_DESC desc{};
                Require(SUCCEEDED(device->CreatePixelShader(bytes.data(), bytes.size(), nullptr, &original)) && SUCCEEDED(D3DReflect(bytes.data(), bytes.size(), IID_PPV_ARGS(&reflection))) && SUCCEEDED(reflection->GetDesc(&desc)), "create original PS");
                auto model = std::string_view(profile) == "ps_5_0" ? ShaderModel::PS50 : std::string_view(profile) == "ps_4_1" ? ShaderModel::PS41 : ShaderModel::PS40;
                std::uint64_t hash = 0;
                for (const auto octet : bytes) hash = (hash * 1099511628211ULL) ^ octet;
                ShaderIdentity identity{Knowledge::Known, hash, 1 + compared, 1};
                const auto source = CaptureShaderSource(identity, model, bytes.data(), bytes.size(), *reflection.Get(), desc);
                const auto prepared = library->Prepare(source, identity, model, device.Get(), original.Get(), 1, 1);
                Require(bool(prepared), prepared.diagnostics.empty() ? "invalid entry" : prepared.diagnostics.front().message);
                Require(draw(original.Get()) == 0xffff0000u, "original must discard and retain blue");
                Require(bool(prepared.replacement) == matches && prepared.link.count == (matches ? 1u : 0u), std::string(profile) + " incorrect match at cb[" + std::to_string(variant.fade) + "]");
                if (matches)
                {
                    Require(prepared.replacement->CameraFadeProgram() == prepared.link.programs[0].program && prepared.replacement->ValidFor(device.Get(), original.Get(), identity, 1, 1) && !prepared.replacement->ValidFor(device.Get(), original.Get(), identity, 2, 1), "source ownership");
                    packet.programs = prepared.link.programs.data(); packet.requiredProgram = prepared.replacement->CameraFadeProgram();
                    packet.pipeline.pixelShader = original.Get(); packet.pipeline.pixelIdentity = identity; packet.pipeline.pixelReplacement = prepared.replacement;
                    owner.expectedPixel = prepared.replacement->Shader(); owner.verified = false;
                    if (!compared)
                    {
                        const auto matched = packet.requiredProgram;
                        packet.requiredProgram = InvalidId;
                        const auto refused = executor.Execute(packet);
                        Require(refused.error != Dx11ExecutionError::None && !refused.consumed && !owner.pending && !owner.verified && readPixel() == 0xffff0000u, "wrong root must not consume the original boundary");
                        packet.requiredProgram = matched;
                    }
                    const auto result = executor.Execute(packet);
                    Require(result.originalCalled && result.error == Dx11ExecutionError::None && owner.verified && owner.pending && owner.Retire(),
                        "original-draw packet failed: " + std::to_string(unsigned(result.error)) + " " + (result.failureReason ? result.failureReason : ""));
                    ComPtr<ID3D11PixelShader> restored; ComPtr<ID3D11ShaderResourceView> restoredView;
                    context->PSGetShader(&restored, nullptr, nullptr); context->PSGetShaderResources(IniParameterRegister, 1, &restoredView);
                    Require(restored == original && restoredView == view && readPixel() == 0xff0000ffu && draw(original.Get()) == 0xffff0000u, "F6 pixel, restored original shader and untouched game t120");
                }
                ++compared;
            }
        }
        std::cout << "PASS APMI camera fade: driver=" << (driver == D3D_DRIVER_TYPE_WARP ? "warp" : "hardware") << " cases=" << compared << " original-draw packets=" << owner.serial << " (PS, t120, pixels and real fence verified)\n";
        return 0;
    }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
