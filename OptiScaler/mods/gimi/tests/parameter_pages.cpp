// Production compiler, parameter transport and real DX11 shader/readback test.
#include <mods/gimi/GimiDx11Parameters.h>
#include <mods/gimi/GimiBufferCompute.h>
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <iostream>
#ifdef F6_APMI_SKIN_FIXTURE
#include <mods/gimi/GimiDx11Executor.h>
#include <bit>
#endif

using Microsoft::WRL::ComPtr;
namespace
{
unsigned checks = 0;
void Check(bool good, const char* message)
{ ++checks; if (!good) throw std::runtime_error(message); }
void Hr(HRESULT result) { Check(SUCCEEDED(result), "DX11 operation failed"); }
#include "apmi/attach_fixture.h"
#include "apmi/copy_fixture.h"
#ifdef F6_APMI_SKIN_FIXTURE
#include "apmi/skin_fixture.h"
#endif
std::shared_ptr<const gimi::Plan> Plan(const std::filesystem::path& root)
{
    std::filesystem::create_directories(root);
    std::ofstream ini(root / "main.ini");
    // The former finite-domain preload rejected continuous store operands.
    ini << "[Constants]\nglobal $value = 0\nx0=0.125\nw4095=3.5\n"
           "[CommandListEntry]\nstore=$value,ps-cb0,0\nx0=$value\ny0=x0+0.5\n";
    ini.close();
    gimi::LoadRequest request; request.root = root; request.files = {"main.ini"};
    const auto loaded = gimi::LoadConfig(request); Check(bool(loaded), "Load parameter corpus");
    gimi::CompileRequest compile; compile.config = loaded.config; compile.entries = {"commandlistentry"};
    const auto compiled = gimi::CompilePlan(compile); Check(bool(compiled), "Compile parameter corpus");
    return compiled.plan;
}
struct Values
{
    float next = 0;
    static bool Read(void* raw, gimi::Id, gimi::Id, float& value) noexcept
    { value = static_cast<Values*>(raw)->next; return true; }
};

void CheckApmiPalette(ID3D11Device* device, ID3D11DeviceContext* context)
{
    gimi::LoadRequest input;
    input.root = std::filesystem::path(__FILE__).parent_path() / "apmi";
    input.files = {"typed-palette.ini"};
    const auto loaded = gimi::LoadConfig(input);
    Check(bool(loaded), "Load APMI palette declaration");
    gimi::CompileRequest request;
    request.config = loaded.config;
    request.entries = {"commandlistpalette"};
    const auto compiled = gimi::CompilePlan(request);
    Check(bool(compiled) && compiled.plan->Resources().size() == 1, "Compile bounded float4 palette");
    request.hostApi = gimi::HostGraphicsApi::Dx12;
    Check(!gimi::CompilePlan(request), "DX11 palette does not admit native DX12");
    const auto files = gimi::PreloadResources(compiled.plan);
    Check(bool(files), "Preload APMI palette");
    const auto prepared = gimi::CreateDx11Resources(files.files, device, 1, 1);
    gimi::Dx11LeaseView lease;
    Check(prepared && prepared.resources->Get(0, lease) && lease.buffer && lease.uav && lease.srv, "Create APMI palette views");
    D3D11_SHADER_RESOURCE_VIEW_DESC srv{};
    D3D11_UNORDERED_ACCESS_VIEW_DESC uav{};
    D3D11_BUFFER_DESC buffer{};
    lease.srv->GetDesc(&srv);
    lease.uav->GetDesc(&uav);
    lease.buffer->GetDesc(&buffer);
    Check(buffer.ByteWidth == 2476 * 16 && !buffer.StructureByteStride && !buffer.MiscFlags &&
          srv.Format == DXGI_FORMAT_R32G32B32A32_FLOAT && srv.Buffer.NumElements == 2476 &&
          uav.Format == srv.Format && uav.Buffer.NumElements == 2476, "Typed palette is not a structured or raw view");
    const float rgba[]{-1.0f, 0.25f, 8.0f, 0.5f};
    context->ClearUnorderedAccessViewFloat(lease.uav, rgba);
    buffer.BindFlags = 0;
    buffer.Usage = D3D11_USAGE_STAGING;
    buffer.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Buffer> staging;
    Hr(device->CreateBuffer(&buffer, nullptr, &staging));
    context->CopyResource(staging.Get(), lease.buffer);
    D3D11_MAPPED_SUBRESOURCE read{};
    Hr(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &read));
    const auto* values = static_cast<const float*>(read.pData);
    bool exact = true;
    for (UINT index = 0; index < buffer.ByteWidth / sizeof(float); ++index)
        exact &= values[index] == rgba[index % 4];
    context->Unmap(staging.Get(), 0);
    Check(exact, "All APMI palette elements retain four independent float channels");
    std::cout << "PASS APMI float4 palette: 2476 elements GPU write/readback\n";
    CheckInstalledApmiAttach(device, context);
}

void CheckApmiSkinOutput(ID3D11Device* device, ID3D11DeviceContext* context)
{
    gimi::LoadRequest input;
    input.root = std::filesystem::path(__FILE__).parent_path() / "apmi";
    input.files = {"skin-output.ini"};
    const auto loaded = gimi::LoadConfig(input);
    Check(bool(loaded), "Load APMI skin output");
    gimi::CompileRequest request;
    request.config = loaded.config;
    request.entries = {"commandlistskinoutput"};
    const auto compiled = gimi::CompilePlan(request);
    Check(compiled && compiled.plan->Resources().size() == 1, "Compile APMI scalar output declaration and u1 binding");
    constexpr UINT count = 1135110, bytes = count * sizeof(float);
    for (const auto limits : {gimi::PreloadLimits{bytes - 1, bytes}, gimi::PreloadLimits{bytes, bytes - 1}})
    {
        const auto denied = gimi::PreloadResources(compiled.plan, limits);
        Check(!denied && !denied.diagnostics.empty() && denied.diagnostics.front().code == gimi::DiagnosticCode::Limit,
              "APMI scalar buffer obeys per-file and total budgets");
    }
    const auto files = gimi::PreloadResources(compiled.plan, {bytes, bytes});
    Check(bool(files), "Preload APMI scalar output at exact budget");
    const auto prepared = gimi::CreateDx11Resources(files.files, device, 1, 1);
    gimi::Dx11LeaseView lease;
    Check(prepared && prepared.resources->Get(0, lease) && lease.buffer && lease.uav && !lease.srv, "UAV-only scalar output");
    D3D11_UNORDERED_ACCESS_VIEW_DESC view{};
    D3D11_BUFFER_DESC desc{};
    lease.uav->GetDesc(&view);
    lease.buffer->GetDesc(&desc);
    Check(desc.ByteWidth == bytes && desc.BindFlags == D3D11_BIND_UNORDERED_ACCESS && !desc.MiscFlags && !desc.StructureByteStride &&
          view.Format == DXGI_FORMAT_R32_FLOAT && view.Buffer.NumElements == count, "Exact scalar output descriptor");
    const char source[] = "RWBuffer<float> result : register(u1); [numthreads(64,1,1)] void main(uint i:SV_DispatchThreadID)"
                          "{uint n; result.GetDimensions(n); if(i<n) result[i]=float(i)-0.5;}";
    ComPtr<ID3DBlob> code, error;
    Hr(D3DCompile(source, sizeof(source)-1, nullptr, nullptr, nullptr, "main", "cs_5_0", D3DCOMPILE_ENABLE_STRICTNESS, 0, &code, &error));
    ComPtr<ID3D11ComputeShader> shader;
    Hr(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader));
    context->CSSetShader(shader.Get(), nullptr, 0);
    context->CSSetUnorderedAccessViews(1, 1, &lease.uav, nullptr);
    context->Dispatch((count + 63) / 64, 1, 1);
    ID3D11UnorderedAccessView* none = nullptr;
    context->CSSetUnorderedAccessViews(1, 1, &none, nullptr);
    context->CSSetShader(nullptr, nullptr, 0);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Buffer> staging;
    Hr(device->CreateBuffer(&desc, nullptr, &staging));
    context->CopyResource(staging.Get(), lease.buffer);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    Hr(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped));
    const auto values = static_cast<const float*>(mapped.pData);
    bool exact = true;
    for (UINT index = 0; index < count; ++index) exact &= values[index] == static_cast<float>(index) - 0.5f;
    context->Unmap(staging.Get(), 0);
    Check(exact, "Indexed GPU writes across the largest installed outfit output");
    std::cout << "PASS APMI R32_FLOAT skin output: 1135110 elements GPU write/readback\n";
}
}
int main(int argc, char** argv)
{
    try
    {
        Check(argc >= 1, "Executable path");
        const auto root = std::filesystem::current_path() / "parameter-input";
        const auto plan = Plan(root);
        const auto files = gimi::PreloadResources(plan);
        Check(bool(files), "Continuous store values preload without finite-domain enumeration");
        ComPtr<ID3D11Device> device; ComPtr<ID3D11DeviceContext> context;
        const auto driver = argc > 1 && std::string_view(argv[1]) == "hardware" ? D3D_DRIVER_TYPE_HARDWARE : D3D_DRIVER_TYPE_WARP;
        Hr(D3D11CreateDevice(nullptr, driver, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context));
        CheckApmiRawCopyViews(device.Get(), context.Get());
        CheckApmiPalette(device.Get(), context.Get());
        CheckApmiSkinOutput(device.Get(), context.Get());
        CheckApmiVertexCopies(device.Get(), context.Get(), std::filesystem::path(__FILE__).parent_path() / "apmi");
#ifdef F6_APMI_SKIN_FIXTURE
        wchar_t shaders[32768]{};
        const auto length = GetEnvironmentVariableW(L"F6_TEST_APMI_SKIN_SHADERS", shaders, static_cast<DWORD>(std::size(shaders)));
        Check(length && length < std::size(shaders), "Supply the original installed APMI shader directory");
        CheckInstalledApmiSkin(device.Get(), context.Get(), shaders, {}, 1, true);
        wchar_t bodyMeshes[32768]{};
        const auto meshLength = GetEnvironmentVariableW(L"F6_TEST_APMI_BODY_MESHES", bodyMeshes, static_cast<DWORD>(std::size(bodyMeshes)));
        Check(meshLength < std::size(bodyMeshes), "Valid optional body mesh path");
        CheckInstalledApmiSkin(device.Get(), context.Get(), shaders, {}, 3, true, true, bodyMeshes);
        wchar_t sceneShaders[32768]{};
        const auto sceneLength = GetEnvironmentVariableW(L"F6_TEST_APMI_SCENE_SKIN_SHADERS", sceneShaders, static_cast<DWORD>(std::size(sceneShaders)));
        Check(sceneLength < std::size(sceneShaders), "Valid APMI Scene2 shader directory path");
        if (sceneLength)
        {
            CheckInstalledApmiSkin(device.Get(), context.Get(), shaders, sceneShaders, 1, false, false, {}, true);
            CheckInstalledApmiSkin(device.Get(), context.Get(), shaders, sceneShaders, 3, false);
        }
#endif
        const auto prepared = gimi::CreateDx11Resources(files.files, device.Get(), 1, 1);
        Check(bool(prepared), "Production static resource preparation");
        gimi::CommandState state(plan);
        Check(prepared.resources->Initialize(state), "Initialize authoritative command state");
        gimi::Dx11ParameterPages pages(device.Get(), prepared.resources, 64);
        const char shader[] =
            "Texture1D<float4> params:register(t120);RWStructuredBuffer<uint4> result:register(u0);"
            "cbuffer Index:register(b0){uint index;};[numthreads(1,1,1)]void main(){"
            "result[index]=uint4(asuint(params.Load(int2(0,0)).x),asuint(params.Load(int2(0,0)).y),"
            "asuint(params.Load(int2(5,0)).x),asuint(params.Load(int2(4095,0)).w));}";
        ComPtr<ID3DBlob> bytecode, error;
        Hr(D3DCompile(shader, sizeof(shader)-1, nullptr, nullptr, nullptr, "main", "cs_5_0", D3DCOMPILE_ENABLE_STRICTNESS, 0, &bytecode, &error));
        ComPtr<ID3D11ComputeShader> compute;
        Hr(device->CreateComputeShader(bytecode->GetBufferPointer(), bytecode->GetBufferSize(), nullptr, &compute));
        D3D11_BUFFER_DESC desc{}; desc.ByteWidth = 64 * 16; desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS; desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED; desc.StructureByteStride = 16;
        ComPtr<ID3D11Buffer> output, readback; Hr(device->CreateBuffer(&desc, nullptr, &output));
        D3D11_UNORDERED_ACCESS_VIEW_DESC uavDesc{}; uavDesc.Format = DXGI_FORMAT_UNKNOWN;
        uavDesc.ViewDimension = D3D11_UAV_DIMENSION_BUFFER; uavDesc.Buffer.NumElements = 64;
        ComPtr<ID3D11UnorderedAccessView> uav; Hr(device->CreateUnorderedAccessView(output.Get(), &uavDesc, &uav));
        desc.Usage = D3D11_USAGE_STAGING; desc.BindFlags = desc.MiscFlags = desc.StructureByteStride = 0; desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        Hr(device->CreateBuffer(&desc, nullptr, &readback));
        std::array<ComPtr<ID3D11Buffer>, 64> indices;
        for (unsigned i = 0; i < indices.size(); ++i)
        {
            const std::array<unsigned, 4> index{i,0,0,0};
            D3D11_BUFFER_DESC cb{}; cb.ByteWidth = sizeof(index); cb.Usage = D3D11_USAGE_IMMUTABLE; cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            D3D11_SUBRESOURCE_DATA data{index.data(),0,0}; Hr(device->CreateBuffer(&cb, &data, &indices[i]));
        }
        ComPtr<ID3D11Device5> device5; ComPtr<ID3D11DeviceContext4> context4;
        Hr(device.As(&device5)); Hr(context.As(&context4));
        ComPtr<ID3D11Fence> fence; Hr(device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
        gimi::Id program = gimi::InvalidId;
        for (gimi::Id id = 0; id < plan->Programs().size(); ++id)
            if (plan->Programs()[id].name == "commandlistentry") program = id;
        Check(program != gimi::InvalidId, "Actual program identity");
        const gimi::ProgramInvocation invocation{program,{}};
        Values values; gimi::CommandQueries queries; queries.context = &values; queries.readPixelConstant = Values::Read;
        gimi::DrawContext draw; draw.physicalCall = gimi::PhysicalDrawCall::DrawIndexed;
        unsigned total = 0; std::uint64_t signal = 0;
        while (total < 4100)
        {
            if (signal) Check(fence->GetCompletedValue() >= signal && fence->GetCompletedValue() != UINT64_MAX,
                              "Only actual owning fence completion permits reuse");
            pages.Reset(state.Parameters());
            std::array<std::array<unsigned,4>,64> expected{};
            std::array<unsigned,64> readers{};
            const auto count = (std::min)(64u, 4100-total);
            for (unsigned i = 0; i < count; ++i)
            {
                values.next = static_cast<float>(total+i) * 0.03125f + 0.125f;
                const auto tape = state.PrepareDraw(&invocation,1,draw,queries);
                Check(bool(tape), "Real VM evaluates reached continuous store");
                for (unsigned a = 0; a < tape.batch.count; ++a)
                    if (tape.batch.actions[a].op == gimi::ActionOp::SetParameter)
                        Check(pages.Write(tape.batch.actions[a].parameter,tape.batch.actions[a].value), "Ordered write");
                Check(pages.Write(20, i % 2 ? -0.0f : 0.0f), "Write exact signed zero");
                Check(pages.Reader(readers[i]), "Freeze actual reader version");
                unsigned same = UINT_MAX;
                Check(pages.Reader(same) && same == readers[i], "Unchanged readers share their exact version");
                expected[i] = {gimi::IniParameterBits(values.next),gimi::IniParameterBits(values.next+0.5f),
                               i%2 ? 0x80000000u:0u,gimi::IniParameterBits(3.5f)};
                state.Accept();
            }
            if (count == 64)
            {
                Check(pages.Write(0, -123.5f), "Prepare excess reader"); unsigned excess = 0;
                Check(!pages.Reader(excess) && pages.Count() == 64, "Capacity refuses without overwriting retained readers");
            }
            pages.Upload(context.Get());
            context->CSSetShader(compute.Get(),nullptr,0); auto* target = uav.Get();
            const UINT keep = UINT_MAX; context->CSSetUnorderedAccessViews(0,1,&target,&keep);
            for (unsigned i = 0; i < count; ++i)
            {
                auto* srv = pages.View(readers[i]); auto* cb = indices[i].Get();
                context->CSSetShaderResources(gimi::IniParameterRegister,1,&srv); context->CSSetConstantBuffers(0,1,&cb);
                context->Dispatch(1,1,1);
            }
            ID3D11UnorderedAccessView* noUav = nullptr; ID3D11ShaderResourceView* noSrv = nullptr;
            context->CSSetUnorderedAccessViews(0,1,&noUav,&keep); context->CSSetShaderResources(gimi::IniParameterRegister,1,&noSrv);
            context->CopyResource(readback.Get(),output.Get()); Hr(context4->Signal(fence.Get(),++signal));
            D3D11_MAPPED_SUBRESOURCE mapped{}; Hr(context->Map(readback.Get(),0,D3D11_MAP_READ,0,&mapped));
            const auto* actual = static_cast<const std::array<unsigned,4>*>(mapped.pData);
            bool exact = true;
            for (unsigned i = 0; i < count; ++i) exact &= actual[i] == expected[i];
            context->Unmap(readback.Get(),0); Check(exact, "GPU shader sees every reader image, signed zero and unwritten tail exactly");
            context->Flush();
            const auto deadline = GetTickCount64()+10000;
            while (fence->GetCompletedValue() < signal && GetTickCount64() < deadline) SwitchToThread();
            Check(fence->GetCompletedValue() >= signal && fence->GetCompletedValue() != UINT64_MAX, "Actual final-reader fence completed");
            total += count;
        }
        Check(SUCCEEDED(device->GetDeviceRemovedReason()), "No device removal");
        std::cout << "PASS MI parameter versions driver=" << (driver == D3D_DRIVER_TYPE_WARP ? "warp":"hardware")
                  << " images=" << total << " batches=" << signal << " checks=" << checks << '\n';
        return 0;
    }
    catch (const std::exception& error)
    { std::cerr << "FAIL MI parameters after " << checks << ": " << error.what() << '\n'; return 1; }
}
