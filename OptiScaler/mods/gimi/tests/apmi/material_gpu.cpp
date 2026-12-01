#include "GimiBufferCompute.h"
#include "GimiDx11Executor.h"
#include "GimiDx11Parameters.h"
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <algorithm>
#include <bit>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace
{
using Microsoft::WRL::ComPtr;
using Row = std::array<UINT, 4>;
using Material = std::array<Row, gimi::ApmiMaterialRows>;

void Require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

void Require(bool condition, const std::vector<gimi::Diagnostic>& diagnostics, const char* message)
{
    if (condition) return;
    for (const auto& diagnostic : diagnostics)
        std::cerr << gimi::PathUtf8(diagnostic.source.file) << ':' << diagnostic.source.line << ": " << diagnostic.message << '\n';
    throw std::runtime_error(message);
}

void CheckOriginalBodyPacket(ID3D11Device*, ID3D11DeviceContext*, gimi::CommandState&,
    const std::shared_ptr<const gimi::Dx11StaticResources>&, const std::shared_ptr<const gimi::BufferComputeLibrary>&, bool);

void CheckOriginalPackage(ID3D11Device* device, ID3D11DeviceContext* context, const std::filesystem::path& original,
    const std::filesystem::path& backing)
{
    gimi::LoadRequest load;
    load.hostRoot = backing / "Config/AP/d3dx.ini";
    load.modsRoot = backing / "Mods/AP";
    auto selected = std::filesystem::path{};
    for (const auto& directory : gimi::DiscoverHostModDirectories(load.hostRoot, load.modsRoot,
        gimi::runtime::Game::AzurPromilia, gimi::HostGraphicsApi::Dx11))
    {
        const auto relative = original.lexically_relative(directory);
        if (!relative.empty() && *relative.begin() != ".." && (selected.empty() || selected.native().size() < directory.native().size()))
            selected = directory;
    }
    Require(!selected.empty(), "original INI must be in an actual Rocket card");
    load.packages = {selected};
    const auto config = gimi::LoadConfig(load);
    Require(bool(config), config.diagnostics, "load unchanged Rocket APMI card");
    gimi::CompileRequest compile;
    compile.config = config.config;
    compile.package = compile.apmiConstantIdentity = true;
    const auto plan = gimi::CompilePlan(compile);
    Require(bool(plan), plan.diagnostics, "compile full original card");
    Require(plan.plan->ApmiMaterials().size() == 6 && plan.plan->ApmiMaterialSnapshots().size() == 2,
        "full package must preserve all five scene scopes, Stocking and both body copies");
    gimi::Diagnostic failure;
    std::vector<bool> dispatch, raster;
    if (!gimi::QualifyApmiDispatch(*plan.plan, dispatch, failure)) Require(false, {failure}, "qualify original dispatch graph");
    if (!gimi::QualifyApmiRaster(*plan.plan, raster, failure)) Require(false, {failure}, "qualify original raster graph");
    for (gimi::Id id = 0; id < plan.plan->Programs().size(); ++id)
        if (plan.plan->Programs()[id].kind == gimi::ProgramKind::Present)
        {
            gimi::PresentValueRequirements values{};
            if (!gimi::ValidatePresentVariables(*plan.plan, id, failure, values)) Require(false, {failure}, "qualify original Present graph");
        }
    const auto files = gimi::PreloadResources(plan.plan);
    Require(bool(files), files.diagnostics, "preload the entire original resource graph");
    const auto resources = gimi::CreateDx11Resources(files.files, device, 1, 1);
    Require(bool(resources), resources.diagnostics, "create original resources on this device");
    std::vector<gimi::Diagnostic> diagnostics;
    const auto library = gimi::CreateBufferComputeLibrary(plan.plan, device, diagnostics, files.files);
    Require(bool(library), diagnostics, "compile and create all original private shaders on this device");
    gimi::CommandState state(plan.plan);
    Require(resources.resources->Initialize(state), "initialize all immutable owners in the original command VM");
    std::cout << "PASS unchanged full Rocket card: " << plan.plan->Programs().size() << " programs, " << plan.plan->Resources().size()
        << " resource declarations, " << library->shaders.size() << " compute stages, " << library->materials.size()
        << " material scopes, checked dispatch/raster/Present; device preload only\n";
    CheckOriginalBodyPacket(device, context, state, resources.resources, library, false);
    CheckOriginalBodyPacket(device, context, state, resources.resources, library, true);
}

ComPtr<ID3DBlob> ShaderCode(const char* source, const char* entry, const char* model)
{
    ComPtr<ID3DBlob> result, errors;
    if (FAILED(D3DCompile(source, std::strlen(source), nullptr, nullptr, nullptr, entry, model, 0, 0, &result, &errors)))
        throw std::runtime_error(errors ? static_cast<const char*>(errors->GetBufferPointer()) : "probe shader compile failed");
    return result;
}

ComPtr<ID3D11Buffer> Buffer(ID3D11Device* device, UINT size, UINT flags, const void* bytes)
{
    D3D11_BUFFER_DESC description{};
    description.ByteWidth = size;
    description.BindFlags = flags;
    description.Usage = flags ? D3D11_USAGE_DEFAULT : D3D11_USAGE_STAGING;
    description.CPUAccessFlags = flags ? 0 : D3D11_CPU_ACCESS_READ;
    const D3D11_SUBRESOURCE_DATA initial{bytes};
    ComPtr<ID3D11Buffer> result;
    Require(SUCCEEDED(device->CreateBuffer(&description, bytes ? &initial : nullptr, &result)), "create probe buffer");
    return result;
}

Material ReadBody(const std::filesystem::path& path)
{
    Material result{};
    std::ifstream input(path, std::ios::binary);
    Require(input.read(reinterpret_cast<char*>(result.data()), sizeof(result)) && input.peek() == std::char_traits<char>::eof(),
        "read original body defaults");
    return result;
}

Material Assemble(Material host, const Material* body)
{
    if (!body)
    {
        host[16][1] = std::bit_cast<UINT>(0.75f);
        return host;
    }
    constexpr std::pair<unsigned, unsigned> patches[] = {
        {2,6}, {3,1}, {13,7}, {14,5}, {16,14}, {17,7}, {19,6}, {36,8}, {37,11}, {38,3}, {39,7}, {40,1},
        {42,8}, {43,15}, {50,8}, {54,15}, {55,2}, {56,7}, {57,7}, {59,7}, {60,1}, {62,1}, {76,4}
    };
    for (const auto [row, mask] : patches)
        for (unsigned lane = 0; lane < host[row].size(); ++lane)
            if (mask & (1u << lane)) host[row][lane] = (*body)[row][lane];
    return host;
}

constexpr const char* ProbeSource = R"(
cbuffer Vertex : register(b2) { uint4 vertexRows[89]; }
cbuffer Detail : register(b3) { uint4 detailRows[89]; }
struct VsOut { float4 position:SV_Position; nointerpolation uint4 vertex:ROW; };
VsOut VertexMain(uint index:SV_VertexID) {
    VsOut result;
    result.position = float4(index == 1 ? 3 : -1, index == 2 ? 3 : -1, 0, 1);
    result.vertex = vertexRows[16];
    return result;
}
struct Targets { uint4 a:SV_Target0; uint4 b:SV_Target1; uint4 c:SV_Target2; uint4 d:SV_Target3; uint4 e:SV_Target4; };
Targets Emit(VsOut input, uint4 material) {
    Targets result;
    result.a = material; result.b = input.vertex; result.c = input.vertex ^ material;
    result.d = material.yzwx; result.e = input.vertex.wxyz;
    return result;
}
Targets PixelMain(VsOut input) { return Emit(input, vertexRows[43]); }
Targets PixelDetail(VsOut input) { return Emit(input, detailRows[43]); }
[numthreads(1,1,1)] void ComputeMain() {}
)";

struct Probe
{
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11DeviceContext1> ranges;
    ComPtr<ID3D11DeviceContext4> queue;
    ComPtr<ID3D11Fence> fence;
    ComPtr<ID3D11VertexShader> vertex;
    std::array<ComPtr<ID3D11PixelShader>, 2> pixel;
    ComPtr<ID3D11ComputeShader> compute;
    ComPtr<ID3D11UnorderedAccessView> originalOutput;
    ComPtr<ID3D11RasterizerState> raster;
    std::array<ComPtr<ID3D11Texture2D>, 5> color, readback;
    std::array<ComPtr<ID3D11RenderTargetView>, 5> views;
    UINT64 fenceValue = 0;

    explicit Probe(D3D_DRIVER_TYPE driver)
    {
        Require(SUCCEEDED(D3D11CreateDevice(nullptr, driver, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)),
            "create material probe device");
        ComPtr<ID3D11Device5> device5;
        Require(SUCCEEDED(device.As(&device5)) && SUCCEEDED(context.As(&ranges)) && SUCCEEDED(context.As(&queue)) &&
            SUCCEEDED(device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))), "create material completion fence");
        const auto vertexCode = ShaderCode(ProbeSource, "VertexMain", "vs_5_0");
        Require(SUCCEEDED(device->CreateVertexShader(vertexCode->GetBufferPointer(), vertexCode->GetBufferSize(), nullptr, &vertex)), "create probe VS");
        for (unsigned index = 0; index < pixel.size(); ++index)
        {
            const auto code = ShaderCode(ProbeSource, index ? "PixelDetail" : "PixelMain", "ps_5_0");
            Require(SUCCEEDED(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &pixel[index])), "create probe PS");
        }
        const auto computeCode = ShaderCode(ProbeSource, "ComputeMain", "cs_5_0");
        Require(SUCCEEDED(device->CreateComputeShader(computeCode->GetBufferPointer(), computeCode->GetBufferSize(), nullptr, &compute)), "create original CS");
        const auto buffer = Buffer(device.Get(), 16, D3D11_BIND_UNORDERED_ACCESS, nullptr);
        D3D11_UNORDERED_ACCESS_VIEW_DESC uav{};
        uav.Format = DXGI_FORMAT_R32G32B32A32_UINT;
        uav.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
        uav.Buffer.NumElements = 1;
        Require(SUCCEEDED(device->CreateUnorderedAccessView(buffer.Get(), &uav, &originalOutput)), "create original UAV");
        D3D11_RASTERIZER_DESC rasterDesc{};
        rasterDesc.FillMode = D3D11_FILL_SOLID;
        rasterDesc.CullMode = D3D11_CULL_NONE;
        rasterDesc.DepthClipEnable = TRUE;
        Require(SUCCEEDED(device->CreateRasterizerState(&rasterDesc, &raster)), "create probe raster state");
        for (unsigned index = 0; index < color.size(); ++index)
        {
            D3D11_TEXTURE2D_DESC description{};
            description.Width = description.Height = description.MipLevels = description.ArraySize = description.SampleDesc.Count = 1;
            description.Format = DXGI_FORMAT_R32G32B32A32_UINT;
            description.BindFlags = D3D11_BIND_RENDER_TARGET;
            Require(SUCCEEDED(device->CreateTexture2D(&description, nullptr, &color[index])) &&
                SUCCEEDED(device->CreateRenderTargetView(color[index].Get(), nullptr, &views[index])), "create probe MRT");
            description.BindFlags = 0;
            description.Usage = D3D11_USAGE_STAGING;
            description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            Require(SUCCEEDED(device->CreateTexture2D(&description, nullptr, &readback[index])), "create probe readback");
        }
    }

    void Finish(const gimi::Dx11ApmiMaterialStorage& storage, const gimi::Dx11ApmiMaterialShader& shader,
        UINT psSlot, ID3D11Buffer* body)
    {
        Require(SUCCEEDED(queue->Signal(fence.Get(), ++fenceValue)), "signal actual material queue");
        gimi::Dx11ApmiMaterial premature;
        Require(premature.Prepare(context.Get(), shader, storage, psSlot, body) != nullptr && !premature.SubmitAndBind(),
            "unfinished packet must not permit material storage reuse");
        HANDLE ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        Require(ready != nullptr, "create material completion event");
        const HRESULT request = fence->SetEventOnCompletion(fenceValue, ready);
        context->Flush();
        const DWORD wait = SUCCEEDED(request) ? WaitForSingleObject(ready, 15000) : WAIT_FAILED;
        CloseHandle(ready);
        Require(wait == WAIT_OBJECT_0 && fence->GetCompletedValue() >= fenceValue && SUCCEEDED(device->GetDeviceRemovedReason()),
            "wait for the owning material fence");
    }

    void Run(const gimi::Dx11ApmiMaterialStorage& storage, const gimi::Dx11ApmiMaterialShader& shader,
        const Material* body, UINT psSlot, const gimi::Dx11ApmiMaterialSnapshot::Storage* snapshotStorage = nullptr)
    {
        constexpr UINT first = 16, count = 96;
        Material host{};
        for (unsigned row = 0; row < host.size(); ++row)
            for (unsigned lane = 0; lane < host[row].size(); ++lane) host[row][lane] = 1000 + row * 4 + lane;
        host[16][1] = std::bit_cast<UINT>(1.5f);
        std::array<Row, first + count> pool{};
        std::copy(host.begin(), host.end(), pool.begin() + first);
        auto original = Buffer(device.Get(), sizeof(pool), D3D11_BIND_CONSTANT_BUFFER, pool.data());
        auto other = Buffer(device.Get(), sizeof(pool), D3D11_BIND_CONSTANT_BUFFER, pool.data());
        auto bodyBuffer = body ? Buffer(device.Get(), sizeof(*body), D3D11_BIND_CONSTANT_BUFFER, body->data()) : ComPtr<ID3D11Buffer>{};
        auto* originalPtr = original.Get();
        auto* otherPtr = other.Get();
        ranges->VSSetConstantBuffers1(2, 1, &originalPtr, &first, &count);
        ranges->PSSetConstantBuffers1(psSlot, 1, &originalPtr, &first, &count);
        ranges->CSSetConstantBuffers1(0, 1, &otherPtr, &first, &count);
        ranges->CSSetConstantBuffers1(1, 1, &otherPtr, &first, &count);
        context->CSSetShader(compute.Get(), nullptr, 0);
        auto* uav = originalOutput.Get();
        context->CSSetUnorderedAccessViews(0, 1, &uav, nullptr);

        std::shared_ptr<gimi::Dx11ApmiMaterialSnapshot> snapshot;
        if (snapshotStorage)
        {
            Require(body != nullptr, "body snapshot fixture lacks material data");
            std::array<Row, first + count> snapshotPool{};
            std::copy(body->begin(), body->end(), snapshotPool.begin() + first);
            const auto source = Buffer(device.Get(), sizeof(snapshotPool), D3D11_BIND_CONSTANT_BUFFER, snapshotPool.data());
            auto* sourcePtr = source.Get();
            ranges->VSSetConstantBuffers1(2, 1, &sourcePtr, &first, &count);
            context->VSSetConstantBuffers(0, 1, &originalPtr);
            context->VSSetConstantBuffers(1, 1, &otherPtr);
            snapshot = std::make_shared<gimi::Dx11ApmiMaterialSnapshot>();
            if (const auto* error = snapshot->Prepare(context.Get(), *snapshotStorage)) throw std::runtime_error(error);
            Require(!snapshot->Matches(context.Get()) && snapshot->Submit() && !snapshot->Submit(), "snapshot published without exactly one copy");
            snapshotPool.fill({});
            context->UpdateSubresource(source.Get(), 0, nullptr, snapshotPool.data(), 0, 0);
            ranges->VSSetConstantBuffers1(2, 1, &originalPtr, &first, &count);
            Require(snapshot->Matches(context.Get()), "snapshot did not follow the two original owners");
            context->VSSetConstantBuffers(0, 1, &otherPtr);
            gimi::Dx11ApmiMaterial foreign;
            Require(!snapshot->Matches(context.Get()) && foreign.Prepare(context.Get(), shader, storage, psSlot, nullptr, snapshot) &&
                !foreign.SubmitAndBind(), "body snapshot from a different view must not bind");
            context->VSSetConstantBuffers(0, 1, &originalPtr);
        }

        context->VSSetShader(vertex.Get(), nullptr, 0);
        auto* originalPixel = pixel[(psSlot - 2) ^ (body ? 1u : 0u)].Get();
        auto* replacement = body ? pixel[psSlot - 2].Get() : nullptr;
        context->PSSetShader(originalPixel, nullptr, 0);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->RSSetState(raster.Get());
        const D3D11_VIEWPORT viewport{0, 0, 1, 1, 0, 1};
        context->RSSetViewports(1, &viewport);
        std::array<ID3D11RenderTargetView*, 5> targets{};
        for (unsigned index = 0; index < targets.size(); ++index) targets[index] = views[index].Get();
        context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);

        const auto checkConstant = [&](auto getter, UINT slot, ID3D11Buffer* expected) {
            ComPtr<ID3D11Buffer> actual;
            UINT actualFirst = 0, actualCount = 0;
            (ranges.Get()->*getter)(slot, 1, &actual, &actualFirst, &actualCount);
            Require(actual.Get() == expected && actualFirst == first && actualCount == count, "original constant window was not preserved");
        };
        const auto checkPixel = [&](ID3D11PixelShader* expected) {
            ComPtr<ID3D11PixelShader> current;
            context->PSGetShader(&current, nullptr, nullptr);
            Require(current.Get() == expected, "scene PS scope leaked or did not bind");
        };
        constexpr UINT shortCount = 64;
        ranges->VSSetConstantBuffers1(2, 1, &originalPtr, &first, &shortCount);
        gimi::Dx11ApmiMaterial invalid;
        Require(invalid.Prepare(context.Get(), shader, storage, psSlot, bodyBuffer.Get()) != nullptr && !invalid.SubmitAndBind(), "short native constant window must fail closed");
        ranges->VSSetConstantBuffers1(2, 1, &originalPtr, &first, &count);

        gimi::Dx11ApmiMaterial packet;
        if (const auto* error = packet.Prepare(context.Get(), shader, storage, psSlot, snapshot ? nullptr : bodyBuffer.Get(), snapshot, replacement))
            throw std::runtime_error(error);
        if (snapshotStorage)
        {
            snapshot.reset();
            gimi::Dx11ApmiMaterialSnapshot writer;
            Require(writer.Prepare(context.Get(), *snapshotStorage) != nullptr, "active reader must pin snapshot storage");
        }
        checkConstant(&ID3D11DeviceContext1::VSGetConstantBuffers1, 2, original.Get());
        checkConstant(&ID3D11DeviceContext1::PSGetConstantBuffers1, psSlot, original.Get());
        checkPixel(originalPixel);
        Require(packet.SubmitAndBind(), "submit prepared material packet");
        checkPixel(replacement ? replacement : originalPixel);
        checkConstant(&ID3D11DeviceContext1::CSGetConstantBuffers1, 0, other.Get());
        checkConstant(&ID3D11DeviceContext1::CSGetConstantBuffers1, 1, other.Get());
        ComPtr<ID3D11ComputeShader> actualCompute;
        ComPtr<ID3D11UnorderedAccessView> actualUav;
        context->CSGetShader(&actualCompute, nullptr, nullptr);
        context->CSGetUnorderedAccessViews(0, 1, &actualUav);
        Require(actualCompute == compute && actualUav == originalOutput, "compute shader or UAV not restored");
        ComPtr<ID3D11Buffer> result, resultPixel;
        context->VSGetConstantBuffers(2, 1, &result);
        context->PSGetConstantBuffers(psSlot, 1, &resultPixel);
        Require(result && result == resultPixel && result != original, "private material not bound to both stages");
        D3D11_BUFFER_DESC description{};
        result->GetDesc(&description);
        Require(description.BindFlags == D3D11_BIND_CONSTANT_BUFFER && description.ByteWidth == sizeof(Material), "material buffer must be constant-only");
        auto staging = Buffer(device.Get(), sizeof(Material), 0, nullptr);
        context->CopyResource(staging.Get(), result.Get());
        context->Draw(3, 0);
        context->Draw(3, 0);
        Require(packet.Restore() && !packet.Restore(), "restore material scope once");
        checkPixel(originalPixel);
        checkConstant(&ID3D11DeviceContext1::VSGetConstantBuffers1, 2, original.Get());
        checkConstant(&ID3D11DeviceContext1::PSGetConstantBuffers1, psSlot, original.Get());
        context->OMSetRenderTargets(0, nullptr, nullptr);
        for (unsigned index = 0; index < color.size(); ++index) context->CopyResource(readback[index].Get(), color[index].Get());
        Finish(storage, shader, psSlot, bodyBuffer.Get());

        const auto expected = Assemble(host, body);
        Material actual{};
        D3D11_MAPPED_SUBRESOURCE mapped{};
        Require(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "map material output");
        std::memcpy(actual.data(), mapped.pData, sizeof(actual));
        context->Unmap(staging.Get(), 0);
        Require(actual == expected, "material output differs across its 89 registers");
        auto ps = expected[43], vs = expected[16];
        const std::array<Row, 5> expectedPixels{ps, vs, {vs[0] ^ ps[0], vs[1] ^ ps[1], vs[2] ^ ps[2], vs[3] ^ ps[3]},
            {ps[1], ps[2], ps[3], ps[0]}, {vs[3], vs[0], vs[1], vs[2]}};
        for (unsigned index = 0; index < expectedPixels.size(); ++index)
        {
            Row pixelValue{};
            Require(SUCCEEDED(context->Map(readback[index].Get(), 0, D3D11_MAP_READ, 0, &mapped)), "map material render target");
            std::memcpy(pixelValue.data(), mapped.pData, sizeof(pixelValue));
            context->Unmap(readback[index].Get(), 0);
            Require(pixelValue == expectedPixels[index], "material raster output mismatch");
        }
    }
};
#include "material_packet.h"
}

int wmain(int argc, wchar_t** argv)
{
    try
    {
        Require(argc == 3 || argc == 4, "usage: material_gpu.exe <original INI> <warp|hardware> [<Rocket backing>]");
        const auto original = std::filesystem::canonical(argv[1]);
        const auto root = original.parent_path();
        const auto driver = std::wstring_view(argv[2]) == L"warp" ? D3D_DRIVER_TYPE_WARP : D3D_DRIVER_TYPE_HARDWARE;
        Probe probe(driver);
        const auto stocking = gimi::Dx11ApmiMaterialShader::Load(probe.device.Get(), root / "Shaders/StockingMaterial.hlsl", gimi::ApmiMaterialKind::Stocking);
        const auto body = gimi::Dx11ApmiMaterialShader::Load(probe.device.Get(), root / "SkinFallback/Material.hlsl", gimi::ApmiMaterialKind::Body);
        Require(bool(stocking) && bool(body), "compile and authenticate both original material shaders");
        Require(!gimi::Dx11ApmiMaterialShader::Load(probe.device.Get(), root / "SkinFallback/Material.hlsl", gimi::ApmiMaterialKind::Stocking),
            "body shader must not be admitted as stocking");
        const auto camera = ReadBody(root / "SkinFallback/Default.buf");
        const auto world = ReadBody(root / "SkinFallback/WorldDefault.buf");
        struct Scene { const char* shader; const char* defaults; std::uint64_t hash; UINT slot; };
        constexpr Scene scenePasses[] = {
            {"CameraAux.hlsl", "Default.buf", 0x3412d778adf96887, 2},
            {"CameraLit.hlsl", "Default.buf", 0x24f46d0cfae8f9c5, 2},
            {"WorldAux.hlsl", "WorldDefault.buf", 0x1a7b1be92c53fc3b, 2},
            {"WorldLit.hlsl", "WorldDefault.buf", 0x4bf287b27892d3d2, 2},
            {"DetailLit.hlsl", "Default.buf", 0x7b3c997e778f3208, 3}
        };
        for (const auto& pass : scenePasses)
        {
            const auto assets = root / "SkinFallback";
            const gimi::ApmiMaterialSpec spec{{}, assets / "Material.hlsl", assets / pass.shader, assets / pass.defaults, 0, pass.slot};
            gimi::Dx11ApmiMaterialProgram program;
            if (!program.Load(probe.device.Get(), spec)) throw std::runtime_error(std::string("load actual scene shader: ") + pass.shader);
            Require(program.Matches(pass.hash, pass.slot) && !program.Matches(pass.hash + 1, pass.slot) &&
                !program.Matches(pass.hash, pass.slot == 2 ? 3 : 2), "scene shader must require the original hash and CB slot");
        }
        gimi::Dx11ApmiMaterialStorage storage;
        Require(storage.Initialize(probe.device.Get()), "allocate typed work and pure constant buffer");
        gimi::Dx11ApmiMaterialSnapshot::Storage snapshotStorage;
        Require(snapshotStorage.Initialize(probe.device.Get()), "allocate private native-body snapshot");
        for (auto slot : {2u, 3u})
        {
            probe.Run(storage, stocking, nullptr, slot);
            probe.Run(storage, body, &camera, slot);
            probe.Run(storage, body, &world, slot);
            probe.Run(storage, body, &world, slot, &snapshotStorage);
        }
        std::cout << "PASS five original scene PS loads; eight original material CS cases, body window snapshots, 89 registers, 5 MRT probe pixels, restored state, owning queue fence\n";
        if (argc == 4) CheckOriginalPackage(probe.device.Get(), probe.context.Get(), original, std::filesystem::canonical(argv[3]));
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
