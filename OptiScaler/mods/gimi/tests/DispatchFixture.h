#pragma once

struct DispatchReflectionGate
{
    std::binary_semaphore entered{0}, proceed{0};
    void* module = nullptr;
    unsigned remaining = 2;
    static inline thread_local DispatchReflectionGate* active = nullptr;
    static inline decltype(&D3DReflect) reflect = D3DReflect;

    static HRESULT WINAPI Pause(LPCVOID bytes, SIZE_T size, REFIID iid, void** result)
    {
        MEMORY_BASIC_INFORMATION caller{};
        if (auto* gate = active; gate && VirtualQuery(_ReturnAddress(), &caller, sizeof(caller)) &&
            caller.AllocationBase == gate->module && --gate->remaining == 0)
        {
            active = nullptr;
            gate->entered.release();
            gate->proceed.acquire();
        }
        return reflect(bytes, size, iid, result);
    }

    static void Install()
    {
        Check(DetourTransactionBegin()==NO_ERROR && DetourUpdateThread(GetCurrentThread())==NO_ERROR &&
              DetourAttach(reinterpret_cast<PVOID*>(&reflect),reinterpret_cast<PVOID>(&Pause))==NO_ERROR &&
              DetourTransactionCommit()==NO_ERROR, "intercept creation reflection in the offscreen host");
    }
};

struct DispatchResourceTagGate
{
    using SetPrivateDataInterface = HRESULT (STDMETHODCALLTYPE*)(ID3D11DeviceChild*, REFGUID, const IUnknown*);
    static constexpr GUID resourceTag{0xf6a60001,0x080e,0x46ed,{0x99,0xa6,0xd1,0x2f,0xca,0xbe,0x05,0x37}};
    std::binary_semaphore entered{0}, proceed{0};
    static inline thread_local DispatchResourceTagGate* active = nullptr;
    static inline SetPrivateDataInterface original = nullptr;

    static HRESULT STDMETHODCALLTYPE Pause(ID3D11DeviceChild* resource, REFGUID key, const IUnknown* tag)
    {
        if (auto* gate = active; gate && key == resourceTag && tag)
        {
            active = nullptr;
            gate->entered.release();
            gate->proceed.acquire();
        }
        return original(resource, key, tag);
    }

    static void Install(ID3D11Buffer* resource)
    {
        original = reinterpret_cast<SetPrivateDataInterface>((*reinterpret_cast<void***>(resource))[6]);
        Check(DetourTransactionBegin()==NO_ERROR && DetourUpdateThread(GetCurrentThread())==NO_ERROR &&
              DetourAttach(reinterpret_cast<PVOID*>(&original),reinterpret_cast<PVOID>(&Pause))==NO_ERROR &&
              DetourTransactionCommit()==NO_ERROR, "intercept resource tag publication in the offscreen host");
    }
};

inline constexpr UINT DispatchFixtureStride = 40, DispatchFixtureLargeVertices = 207504, DispatchFixtureFirstReplacement = 30'000;
inline constexpr D3D11_BUFFER_DESC DispatchFixtureEarlyDesc{969240, D3D11_USAGE_DEFAULT,
    D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS, 0, 0, DispatchFixtureStride};
inline constexpr std::array DispatchFixturePositions{
    std::array<float, 10>{-0.75f, 0.75f, 0, 0, 0, 1, 1, 0, 0, 1},
    std::array<float, 10>{0.0f, 0.75f, 0, 0, 0, 1, 1, 0, 0, 1},
    std::array<float, 10>{-0.75f, -0.75f, 0, 0, 0, 1, 1, 0, 0, 1}};

#include "DispatchMaterialFallbackFixture.h"

inline ComPtr<ID3D11Buffer> CreateEarlyDispatchFixtureOutput(ID3D11Device* device)
{
    ComPtr<ID3D11Buffer> buffer;
    Hr(device->CreateBuffer(&DispatchFixtureEarlyDesc, nullptr, &buffer));
    return buffer;
}

inline ComPtr<ID3DBlob> FixtureDispatchCode(bool captured)
{
    if (captured)
    {
        ComPtr<ID3DBlob> code;
        Hr(D3DReadFileToBlob(L"caller.dxbc", &code));
        return code;
    }
    return Compile("RWBuffer<float> target:register(u0);"
                   "[numthreads(1,1,1)] void main(uint3 tid:SV_DispatchThreadID){"
                   "target[tid.x]=target[tid.x]+1;}", "cs_5_0");
}

inline void WriteDispatchFixture(bool resize, bool captured)
{
    std::ofstream config("fixture-host.ini", std::ios::app);
    if (captured)
        config << "\n[IncludePose]\ninclude=Core/BatchedPose.ini\n[Constants]\nglobal $costume_mods=1\n";
    else {
    const auto shader = FixtureDispatchCode(false);
    config << "\n[Constants]\nglobal $\\fixture\\vertices=0\n[ShaderOverrideCaller]\nhash="
           << std::hex << std::setw(16) << std::setfill('0') << ShaderHash(shader.Get()) << std::dec << R"(
handling=skip
draw=from_caller
checktextureoverride=cs-t0
if $\fixture\vertices > 0
    Resource\fixture\Matrix=ref cs-t2
    run=CustomShaderInherit
    Resource\fixture\Matrix=null
    Resource\fixture\Position=null
    Resource\fixture\Weights=null
    $\fixture\vertices=0
endif
[CustomShaderInherit]
cs=pose.hlsl
local $px=x0
local $py=y0
x0=$\fixture\vertices
y0=)" << (resize ? 10 : 30) << R"(
cs-t20=Resource\fixture\Position
cs-t21=Resource\fixture\Weights
cs-t22=Resource\fixture\Matrix
dispatch=($\fixture\vertices+63)//64,1,1
x0=$px
y0=$py
)";
    }
    const auto vertices = resize ? DispatchFixtureLargeVertices : UINT(DispatchFixturePositions.size());
    std::vector<std::array<float, 10>> positions(vertices);
    std::copy(DispatchFixturePositions.begin(), DispatchFixturePositions.end(),
              positions.begin() + (resize ? DispatchFixtureFirstReplacement : 0));
    constexpr std::array<UINT, 8> weighted{0x3f800000, 0, 0, 0, 0, 0, 0, 0};
    File("Mods/VisibilityFixture/position.buf", positions.data(), positions.size() * sizeof(positions.front()));
    if (resize)
    {
        const std::vector weights(vertices, weighted);
        File("Mods/VisibilityFixture/weight.buf", weights.data(), weights.size() * sizeof(weighted));
    }
    else
    {
        constexpr std::array<UINT, DispatchFixturePositions.size()> weights{};
        File("Mods/VisibilityFixture/weight.buf", weights.data(), sizeof(weights));
    }
    std::ofstream package("Mods/VisibilityFixture/mi.ini", std::ios::app);
    package << R"(
[ResourceMatrix]
[ResourcePosition]
[ResourceWeights]
[ResourcePosePosition]
type=StructuredBuffer
stride=40
filename=position.buf
[ResourcePoseWeight]
type=StructuredBuffer
stride=)" << (resize ? sizeof(weighted) : sizeof(UINT)) << "\nfilename=weight.buf\n";
}

inline std::uint32_t FixtureCrc(std::uint32_t value, const void* bytes, std::size_t size)
{
    value = ~value;
    const auto* data = static_cast<const std::uint8_t*>(bytes);
    for (std::size_t index = 0; index < size; ++index)
    {
        value ^= data[index];
        for (unsigned bit = 0; bit < 8; ++bit) value = (value >> 1) ^ ((value & 1u) ? 0x82f63b78u : 0u);
    }
    return ~value;
}

inline void WriteDispatchTriggers(bool resize, bool captured, bool materialFallback)
{
    constexpr std::uint32_t trigger = 191711;
    constexpr D3D11_BUFFER_DESC triggerDesc{4, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 4};
    constexpr std::array<std::uint16_t, 3> fixtureIndices{0, 1, 2};
    constexpr D3D11_BUFFER_DESC indexDesc{sizeof(fixtureIndices), D3D11_USAGE_IMMUTABLE, D3D11_BIND_INDEX_BUFFER, 0, 0, 0};
    const auto hash = [](const void* data, const D3D11_BUFFER_DESC& desc) {
        return FixtureCrc(FixtureCrc(0, data, desc.ByteWidth), &desc, sizeof(desc));
    };
    std::ofstream config("fixture-host.ini");
    config << "[Include]\ninclude_recursive=Mods\n[ShaderRegexFixture]\nshader_model=vs_5_0\n";
    if (materialFallback) config << "checktextureoverride=ps-t4\nchecktextureoverride=ps-t5\n";
    config << "checktextureoverride=ib\n";
    std::ofstream package("Mods/VisibilityFixture/mi.ini");
    package << "namespace=fixture\n[TextureOverridePoseTrigger]\nhash=" << std::hex << std::setw(8) << std::setfill('0') << hash(&trigger, triggerDesc)
            << "\nif DRAW_TYPE == 8\n"
            << (captured ? "Resource\\SRMI\\PositionBuffer=ref ResourcePosePosition\nResource\\SRMI\\BlendBuffer=ref ResourcePoseWeight\n$\\SRMI\\vertex_count=" :
                           "ResourcePosition=ref ResourcePosePosition\nResourceWeights=ref ResourcePoseWeight\n$vertices=")
            << std::dec << (resize ? DispatchFixtureLargeVertices : UINT(fixtureIndices.size())) << "\nendif\n" << std::hex
            << "[TextureOverrideIndex]\nhash=" << std::setw(8)
            << (materialFallback ? hash(FallbackIndices.data(), FallbackIndexDesc) : hash(fixtureIndices.data(), indexDesc)) << std::dec
            << "\nhandling=skip\nib=ResourceReplacementIndex\n";
    if (materialFallback)
        package << "vb1=ResourceReplacementAux\nps-t4=ResourceReplacementMaterial\n";
    package << "drawindexed=3,0," << (resize ? DispatchFixtureFirstReplacement : 0)
            << "\n[ResourceReplacementIndex]\ntype=Buffer\nformat=R16_UINT\nfilename=replacement.ib\n";
    File("Mods/VisibilityFixture/replacement.ib", fixtureIndices.data(), sizeof(fixtureIndices));
    if (materialFallback)
    {
        package << "[ResourceReplacementAux]\ntype=Buffer\nstride=4\nfilename=replacement-aux.buf\n"
                   "[ResourceReplacementMaterial]\nfilename=replacement-material.dds\n";
        const std::vector<float> auxiliary(DispatchFixtureFirstReplacement + 3, 1.0f);
        File("Mods/VisibilityFixture/replacement-aux.buf", auxiliary.data(), auxiliary.size() * sizeof(float));
        Dds("Mods/VisibilityFixture/replacement-material.dds", 0xffff00ff);
    }
    if (resize)
    {
        const auto outputHash = FixtureCrc(0, &DispatchFixtureEarlyDesc, sizeof(DispatchFixtureEarlyDesc));
        Check(outputHash == 0x7e2ebec3, "early output has the observed resize descriptor");
        package << "[TextureOverridePoseOutput]\nhash=" << std::hex << std::setw(8) << outputHash << std::dec
                << "\noverride_vertex_count=" << DispatchFixtureLargeVertices << "\noverride_byte_stride=" << DispatchFixtureStride
                << "\nuav_byte_stride=4\n";
    }
}

enum class DispatchProbe { None, CreationOverlap, Preflight, Motion, Pressure, MaterialFallback, MaterialTracking };
enum class DispatchConstantBinding { Whole, Clipped, Offset };

constexpr bool IsDispatchMaterialProbe(DispatchProbe probe)
{
    return probe == DispatchProbe::MaterialFallback || probe == DispatchProbe::MaterialTracking;
}

template<class RasterSnapshot>
void RunDispatchFixture(ID3D11Device* device, ID3D11DeviceContext* context, IDXGISwapChain* chain,
                        RasterSnapshot&& snapshot, gimi::runtime::ReadCaptureAtQuiescentPointV1 read, ID3D11Buffer* earlyOutput,
                        ID3D11Buffer* earlyOtherOutput,
                        bool captured, bool expanded = false, DispatchProbe probe = DispatchProbe::None)
{
    const auto callerCode = FixtureDispatchCode(captured);
    const auto callerHash = ShaderHash(callerCode.Get());
    const bool multi = captured && callerHash == 0x1c932707d4d8df41ull;
    Check(!captured || multi || callerHash == 0xfee307b98a965c16ull, "expected a captured four-weight SRMI caller");
    const UINT poseSlot = multi ? 2 : 0;
    const UINT paletteSlot = multi ? 10 : 2;
    const auto buffer = [&](D3D11_BUFFER_DESC desc, const void* data = nullptr) {
        ComPtr<ID3D11Buffer> result;
        D3D11_SUBRESOURCE_DATA initial{data, 0, 0};
        Hr(device->CreateBuffer(&desc, data ? &initial : nullptr, &result));
        return result;
    };
    const auto compute = [&](ID3DBlob* bytes) {
        ComPtr<ID3D11ComputeShader> result;
        Hr(device->CreateComputeShader(bytes->GetBufferPointer(), bytes->GetBufferSize(), nullptr, &result));
        return result;
    };
    constexpr std::uint32_t trigger = 191711, otherTrigger = 191712;
    constexpr D3D11_BUFFER_DESC triggerDesc{4, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 4};
    const auto selected = buffer(triggerDesc, &trigger), unrelated = buffer(triggerDesc, &otherTrigger);
    using Matrix = std::array<float, 16>;
    const auto matrix = [](float x) { return Matrix{1,0,0,0, 0,1,0,0, 0,0,1,0, x,0,0,1}; };
    const std::array palette{matrix(-0.1f), matrix(0.7f)};
    const auto matrices = buffer({sizeof(palette), D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0,
        D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, sizeof(Matrix)}, palette.data());
    const auto srv = [&](ID3D11Buffer* resource, UINT elements, UINT first = 0) {
        D3D11_SHADER_RESOURCE_VIEW_DESC desc{}; desc.ViewDimension = D3D11_SRV_DIMENSION_BUFFER; desc.Buffer.NumElements = elements;
        desc.Buffer.FirstElement = first;
        ComPtr<ID3D11ShaderResourceView> result; Hr(device->CreateShaderResourceView(resource, &desc, &result)); return result;
    };
    const auto match = srv(selected.Get(), 1), miss = srv(unrelated.Get(), 1), skinningMatrices = srv(matrices.Get(), 2);
    const bool shortConstants = captured && !multi;
    const auto offsetMatrices = srv(matrices.Get(), 1, 1);
    auto* paletteView = skinningMatrices.Get();
    std::array<std::uint32_t, 24> inputConstants{};
    const auto constants = buffer({shortConstants ? 16u : UINT(sizeof(inputConstants)), D3D11_USAGE_DEFAULT,
        D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0}, inputConstants.data());
    ComPtr<ID3D11DeviceContext1> rangeContext;
    ComPtr<ID3D11Buffer> clippedConstants, offsetConstants;
    constexpr UINT offsetFirst = 288, rangeCount = 16;
    std::array<UINT, (offsetFirst + rangeCount) * 4> offsetImage{};
    if (probe == DispatchProbe::Preflight)
    {
        Check(multi && earlyOutput && !expanded, "preflight probe requires the captured four-weight batch");
        Hr(context->QueryInterface(IID_PPV_ARGS(&rangeContext)));
        const std::array<UINT, 80> clippedImage{};
        clippedConstants = buffer({sizeof(clippedImage), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0}, clippedImage.data());
        offsetConstants = buffer({sizeof(offsetImage), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0}, offsetImage.data());
        DispatchResourceTagGate::Install(offsetConstants.Get());
    }
    const auto unrelatedConstants = buffer({16, D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0});
    constexpr UINT vertexStride = DispatchFixtureStride;
    auto poseDesc = earlyOutput ? DispatchFixtureEarlyDesc : D3D11_BUFFER_DESC{160, D3D11_USAGE_DEFAULT,
        D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_UNORDERED_ACCESS, 0, 0, 0};
    if (earlyOutput)
    {
        D3D11_BUFFER_DESC observed{}; earlyOutput->GetDesc(&observed);
        gimi::runtime::CaptureDiagnostics earlyWitness;
        Check(read(device, nullptr, earlyOutput, &earlyWitness) && earlyWitness.bufferKnown && earlyWitness.bufferHash == 0x7e2ebec3,
              "original output retains the exact creation hash");
        const UINT expectedBytes = expanded ? DispatchFixtureLargeVertices * vertexStride : DispatchFixtureEarlyDesc.ByteWidth;
        Check(observed.ByteWidth == expectedBytes, "native buffer has the expected size for the selection time");
        poseDesc = observed;
        std::printf("Dispatch native descriptor width=%u layoutStride=%u driverStride=%u\n", observed.ByteWidth, vertexStride, observed.StructureByteStride);
    }
    const auto nativeBytes = poseDesc.ByteWidth;
    const std::vector<float> zero(nativeBytes / 4);
    const auto output = earlyOutput ? ComPtr<ID3D11Buffer>(earlyOutput) : buffer(poseDesc, zero.data());
    const auto otherOutput = earlyOtherOutput ? ComPtr<ID3D11Buffer>(earlyOtherOutput) : buffer(poseDesc, zero.data());
    const auto uav = [&](ID3D11Buffer* resource) {
        D3D11_UNORDERED_ACCESS_VIEW_DESC desc{}; desc.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
        desc.Format = DXGI_FORMAT_R32_FLOAT;
        desc.Buffer.NumElements = (expanded && resource == output.Get() ? DispatchFixtureEarlyDesc.ByteWidth : nativeBytes) / 4;
        ComPtr<ID3D11UnorderedAccessView> result;
        Hr(device->CreateUnorderedAccessView(resource, &desc, &result));
        result->GetDesc(&desc);
        Check(desc.Buffer.NumElements == nativeBytes / 4, "native UAV covers the actual vertex buffer");
        return result;
    };
    const auto outputView = uav(output.Get()), otherOutputView = uav(otherOutput.Get());
    const auto caller = compute(callerCode.Get());
    gimi::runtime::CaptureDiagnostics witness;
    Check(read(device, caller.Get(), selected.Get(), &witness), "read compute and input identity");
    std::printf("Dispatch identity cs=%u/%016llX buffer=%u/%08X lost=%u\n", witness.shaderKnown, witness.shaderHash,
        witness.bufferKnown, witness.bufferHash, witness.coverageLost);
    const auto overwrite = compute(Compile("RWBuffer<float> target:register(u0);"
        "[numthreads(1,1,1)] void main(uint3 tid:SV_DispatchThreadID){target[tid.x]=0;}", "cs_5_0").Get());
    const auto readback = buffer({nativeBytes, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0});
    const auto vertices = [&](ID3D11Buffer* source) {
        context->CopyResource(readback.Get(), source);
        D3D11_MAPPED_SUBRESOURCE mapped{}; Hr(context->Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped));
        std::vector<float> result(nativeBytes / 4);
        std::memcpy(result.data(), mapped.pData, nativeBytes); context->Unmap(readback.Get(), 0); return result;
    };
    const auto dispatch = [&](ID3D11ComputeShader* shader, ID3D11ShaderResourceView* input, ID3D11UnorderedAccessView* destination,
                              DispatchConstantBinding binding = DispatchConstantBinding::Whole, bool nativeOnly = false) {
        std::array<ID3D11ShaderResourceView*, 11> sources{};
        sources[multi ? 7 : 0] = input;
        sources[paletteSlot] = paletteView;
        const UINT targetSlot = shader == caller.Get() ? poseSlot : 0;
        const bool clipped = binding == DispatchConstantBinding::Clipped;
        auto* constant = binding == DispatchConstantBinding::Whole ? constants.Get() : clipped ? clippedConstants.Get() : offsetConstants.Get();
        context->CSSetShader(shader, nullptr, 0);
        if (binding != DispatchConstantBinding::Whole)
        {
            const UINT first = clipped ? 16 : offsetFirst;
            rangeContext->CSSetConstantBuffers1(0, 1, &constant, &first, &rangeCount);
            ComPtr<ID3D11Buffer> bound;
            UINT observedFirst = 0, observedCount = 0;
            rangeContext->CSGetConstantBuffers1(0, 1, &bound, &observedFirst, &observedCount);
            Check(bound.Get() == constant && observedFirst == first && observedCount == rangeCount, "bind the exact nonzero b0 window");
        }
        else context->CSSetConstantBuffers(0, 1, &constant);
        context->CSSetShaderResources(0, UINT(sources.size()), sources.data());
        context->CSSetUnorderedAccessViews(targetSlot, 1, &destination, nullptr);
        if (nativeOnly) DispatchFallbackWitness::originalDispatch(context, 1, 1, 1);
        else context->Dispatch(earlyOutput ? 1 : nativeBytes / 4, 1, 1);
        ComPtr<ID3D11ComputeShader> restored; context->CSGetShader(&restored, nullptr, nullptr);
        ComPtr<ID3D11UnorderedAccessView> target; context->CSGetUnorderedAccessViews(targetSlot, 1, &target);
        ComPtr<ID3D11ShaderResourceView> inherited; context->CSGetShaderResources(paletteSlot, 1, &inherited);
        ComPtr<ID3D11ShaderResourceView> privateInput, parameters;
        context->CSGetShaderResources(20, 1, &privateInput); context->CSGetShaderResources(120, 1, &parameters);
        Check(restored.Get() == shader && target.Get() == destination && inherited.Get() == paletteView && !privateInput && !parameters,
              "native compute state restores shader, input and UAV bindings");
        ID3D11UnorderedAccessView* empty = nullptr; context->CSSetUnorderedAccessViews(targetSlot, 1, &empty, nullptr);
    };
    if (IsDispatchMaterialProbe(probe))
    {
        Check(multi && earlyOutput, "material fallback requires the captured batched four-weight caller");
        const auto submitPose = [&](unsigned frame, bool nativeOnly) {
            inputConstants[16 + poseSlot] = frame % 2;
            context->UpdateSubresource(constants.Get(), 0, nullptr, inputConstants.data(), 0, 0);
            dispatch(caller.Get(), match.Get(), outputView.Get(), DispatchConstantBinding::Whole, nativeOnly);
        };
        RunDispatchMaterialFallback(device, context, chain, snapshot, read, buffer, submitPose, output.Get(), caller.Get(), nativeBytes,
                                    expanded, probe == DispatchProbe::MaterialTracking);
        return;
    }
    constexpr std::array<std::uint16_t, 3> indices{0,1,2}, negativeIndices{2,1,0};
    constexpr D3D11_BUFFER_DESC indexDesc{sizeof(indices), D3D11_USAGE_IMMUTABLE, D3D11_BIND_INDEX_BUFFER, 0, 0, 0};
    const auto ib = buffer(indexDesc, indices.data()), otherIb = buffer(indexDesc, negativeIndices.data());
    const auto vsCode = Compile("float4 main(float2 p:POSITION,float4 tangent:TANGENT):SV_Position{return float4(p,tangent.w-1,1);}", "vs_5_0");
    const auto psCode = Compile("float4 main():SV_Target{return float4(1,1,1,1);}", "ps_5_0");
    ComPtr<ID3D11VertexShader> vs; Hr(device->CreateVertexShader(vsCode->GetBufferPointer(), vsCode->GetBufferSize(), nullptr, &vs));
    ComPtr<ID3D11PixelShader> ps; Hr(device->CreatePixelShader(psCode->GetBufferPointer(), psCode->GetBufferSize(), nullptr, &ps));
    constexpr D3D11_INPUT_ELEMENT_DESC elements[]{
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TANGENT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0}};
    ComPtr<ID3D11InputLayout> layout; Hr(device->CreateInputLayout(elements, UINT(std::size(elements)), vsCode->GetBufferPointer(), vsCode->GetBufferSize(), &layout));
    D3D11_RASTERIZER_DESC raster{}; raster.FillMode = D3D11_FILL_SOLID; raster.CullMode = D3D11_CULL_NONE; raster.DepthClipEnable = TRUE;
    ComPtr<ID3D11RasterizerState> rs; Hr(device->CreateRasterizerState(&raster, &rs));
    constexpr UINT extent = 64;
    D3D11_TEXTURE2D_DESC desc{extent, extent, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1,0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0};
    ComPtr<ID3D11Texture2D> target, pixels;
    Hr(device->CreateTexture2D(&desc, nullptr, &target));
    ComPtr<ID3D11RenderTargetView> view; Hr(device->CreateRenderTargetView(target.Get(), nullptr, &view));
    desc.Usage = D3D11_USAGE_STAGING; desc.BindFlags = 0; desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Hr(device->CreateTexture2D(&desc, nullptr, &pixels));
    ComPtr<ID3D11InputLayout> motionLayout;
    ComPtr<ID3D11VertexShader> motionVs;
    ComPtr<ID3D11PixelShader> motionPs;
    if (probe == DispatchProbe::Motion)
    {
        const auto vertex = Compile(R"(
            struct Raster { float4 position : SV_Position; float2 motion : TEXCOORD0; };
            Raster main(float3 current : POSITION, float3 previous : TEXCOORD4) {
                Raster result;
                result.position = float4(current, 1);
                result.motion = current.xy - previous.xy;
                return result;
            })", "vs_5_0");
        const auto pixel = Compile(R"(
            float4 main(float4 position : SV_Position, float2 motion : TEXCOORD0) : SV_Target {
                return float4(0.5 + 0.5 * motion, position.x / 64.0, 1);
            })", "ps_5_0");
        constexpr D3D11_INPUT_ELEMENT_DESC motionElements[]{
            {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 4, DXGI_FORMAT_R32G32B32_FLOAT, 3, 0, D3D11_INPUT_PER_VERTEX_DATA, 0}};
        Hr(device->CreateInputLayout(motionElements, UINT(std::size(motionElements)),
                                     vertex->GetBufferPointer(), vertex->GetBufferSize(), &motionLayout));
        Hr(device->CreateVertexShader(vertex->GetBufferPointer(), vertex->GetBufferSize(), nullptr, &motionVs));
        Hr(device->CreatePixelShader(pixel->GetBufferPointer(), pixel->GetBufferSize(), nullptr, &motionPs));
    }
    struct RasterPixels
    {
        std::vector<UINT> values;
        UINT covered = 0;
        bool operator==(const RasterPixels&) const = default;
    };
    const auto draw = [&](ID3D11Buffer* positions, ID3D11Buffer* indicesNow, ID3D11Buffer* previous = nullptr,
                          bool readPixels = true) {
        auto* outputTarget = view.Get(); context->OMSetRenderTargets(1, &outputTarget, nullptr);
        constexpr float black[4]{}; context->ClearRenderTargetView(outputTarget, black);
        constexpr D3D11_VIEWPORT viewport{0,0,float(extent),float(extent),0,1};
        context->RSSetViewports(1, &viewport); context->RSSetState(rs.Get());
        context->IASetInputLayout(previous ? motionLayout.Get() : layout.Get());
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        constexpr UINT offset = 0; context->IASetVertexBuffers(0, 1, &positions, &vertexStride, &offset);
        if (previous) context->IASetVertexBuffers(3, 1, &previous, &vertexStride, &offset);
        context->IASetIndexBuffer(indicesNow, DXGI_FORMAT_R16_UINT, 0);
        context->VSSetShader(previous ? motionVs.Get() : vs.Get(), nullptr, 0);
        context->PSSetShader(previous ? motionPs.Get() : ps.Get(), nullptr, 0);
        const auto before = snapshot(); context->DrawIndexed(3, 0, 0); const auto after = snapshot();
        ComPtr<ID3D11Buffer> restored; UINT stride = 0, offsetAfter = 0;
        context->IAGetVertexBuffers(0, 1, &restored, &stride, &offsetAfter);
        Check(restored.Get() == positions && stride == vertexStride && !offsetAfter, "vertex binding restores the native buffer");
        if (previous)
        {
            context->IAGetVertexBuffers(3, 1, restored.ReleaseAndGetAddressOf(), &stride, &offsetAfter);
            Check(restored.Get() == previous && stride == vertexStride && !offsetAfter, "previous vertex binding restores the native buffer");
        }
        if (!readPixels) return std::pair{after.miScene - before.miScene, RasterPixels{}};
        context->CopyResource(pixels.Get(), target.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{}; Hr(context->Map(pixels.Get(), 0, D3D11_MAP_READ, 0, &mapped));
        RasterPixels result;
        result.values.reserve(extent * extent);
        for (UINT row = 0; row < extent; ++row)
        {
            const auto* values = reinterpret_cast<const UINT*>(static_cast<const char*>(mapped.pData) + row * mapped.RowPitch);
            result.values.insert(result.values.end(), values, values + extent);
            result.covered += static_cast<UINT>(std::count_if(values, values + extent, [](UINT pixel) { return pixel != 0; }));
        }
        context->Unmap(pixels.Get(), 0);
        ID3D11Buffer* empty = nullptr; context->IASetVertexBuffers(0, 1, &empty, &vertexStride, &offset);
        if (previous) context->IASetVertexBuffers(3, 1, &empty, &vertexStride, &offset);
        return std::pair{after.miScene - before.miScene, result};
    };
    ComPtr<ID3DBlob> competingCode;
    if (probe == DispatchProbe::CreationOverlap)
    {
        competingCode = Compile("RWBuffer<uint> target:register(u3);"
            "[numthreads(1,1,1)] void main(uint3 tid:SV_DispatchThreadID){target[tid.x]=317;}", "cs_5_0");
        DispatchReflectionGate::Install();
    }
    unsigned consecutive = 0;
    for (unsigned frame = 0; frame < 12 && consecutive < 4; ++frame)
    {
        Hr(chain->Present(0,0));
        context->UpdateSubresource(output.Get(), 0, nullptr, zero.data(), 0, 0);
        paletteView = shortConstants && frame % 2 ? offsetMatrices.Get() : skinningMatrices.Get();
        inputConstants[16 + poseSlot] = frame % 2; context->UpdateSubresource(constants.Get(), 0, nullptr, inputConstants.data(), 0, 0);
        if (probe == DispatchProbe::CreationOverlap && consecutive == 1)
        {
            DispatchReflectionGate gate;
            MEMORY_BASIC_INFORMATION runtimeModule{};
            Check(VirtualQuery(reinterpret_cast<const void*>(read), &runtimeModule, sizeof(runtimeModule)) != 0,
                  "locate the loaded MI runtime for the reflection gate");
            gate.module = runtimeModule.AllocationBase;
            HRESULT creation = E_FAIL;
            ComPtr<ID3D11ComputeShader> competing;
            std::jthread creator([&] {
                DispatchReflectionGate::active = &gate;
                creation = device->CreateComputeShader(competingCode->GetBufferPointer(), competingCode->GetBufferSize(), nullptr, &competing);
            });
            const bool entered = gate.entered.try_acquire_for(std::chrono::seconds(8));
            try
            {
                if (entered) dispatch(caller.Get(), match.Get(), outputView.Get());
            }
            catch (...)
            {
                gate.proceed.release();
                throw;
            }
            gate.proceed.release();
            creator.join();
            Check(entered, "background shader creation reached MI reflection after TAA");
            Hr(creation);
            gimi::runtime::CaptureDiagnostics created;
            Check(read(device, competing.Get(), nullptr, &created) && created.shaderKnown &&
                  created.shaderHash == ShaderHash(competingCode.Get()), "background compute metadata must publish");
            std::printf("Dispatch creation reflection held across source dispatch\n");
        }
        else dispatch(caller.Get(), match.Get(), outputView.Get());
        const auto pose = vertices(output.Get());
        D3D11_MAPPED_SUBRESOURCE mappedConstants{};
        Hr(context->Map(unrelatedConstants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mappedConstants));
        std::memcpy(mappedConstants.pData, inputConstants.data(), 16);
        context->Unmap(unrelatedConstants.Get(), 0);
        const auto shift = frame % 2 ? 0.7f : -0.1f;
        if (earlyOutput)
        {
            auto expected = DispatchFixturePositions;
            for (auto& vertex : expected) vertex[0] += shift;
            const auto reference = buffer({sizeof(expected), D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER, 0, 0, 0}, expected.data());
            const auto [nativeCalls, nativePixels] = draw(output.Get(), otherIb.Get());
            const auto [miCalls, actual] = draw(output.Get(), ib.Get());
            Check(read(device, caller.Get(), output.Get(), &witness), "read current dispatch and raster status");
            std::printf("Dispatch early buffer frame=%u bytes=%u replacement=%u nativePixels=%u replacementPixels=%u matched=%llu unknown=%llu error=%u status=%s\n",
                frame, nativeBytes, unsigned(miCalls), nativePixels.covered, actual.covered, witness.matched, witness.unknown, witness.lastExecution, witness.message);
            Check(pose.front() == (captured ? 0.0f : 1.0f) &&
                  std::all_of(pose.begin() + 1, pose.end(), [](float value) { return value == 0.0f; }) &&
                  !nativeCalls && !nativePixels.covered, "native indices and vertices must retain the original pose at either capacity");
            if (!miCalls && !consecutive) continue;
            const auto [referenceCalls, expectedPixels] = draw(reference.Get(), otherIb.Get());
            Check(miCalls == 1 && !referenceCalls && actual == expectedPixels && actual.covered,
                "replacement indices consume vertices beyond the native buffer");
            if (probe == DispatchProbe::Pressure)
            {
                Hr(chain->Present(0,0));
                vertices(output.Get()); // Finish pre-pressure work so only the following submissions occupy slots.
                ComPtr<ID3D11Device5> device5;
                ComPtr<ID3D11DeviceContext4> context4;
                ComPtr<ID3D11Fence> fence;
                Hr(device->QueryInterface(IID_PPV_ARGS(&device5)));
                Hr(context->QueryInterface(IID_PPV_ARGS(&context4)));
                Hr(device5->CreateFence(0, D3D11_FENCE_FLAG_SHARED, IID_PPV_ARGS(&fence)));
                ComPtr<IDXGIDevice> dxgi;
                ComPtr<IDXGIAdapter> adapter;
                ComPtr<ID3D12Device> signalDevice;
                Hr(device->QueryInterface(IID_PPV_ARGS(&dxgi)));
                Hr(dxgi->GetAdapter(&adapter));
                Hr(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&signalDevice)));
                HANDLE shared = nullptr;
                Hr(fence->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &shared));
                ComPtr<ID3D12Fence> signal;
                const auto opened = signalDevice->OpenSharedHandle(shared, IID_PPV_ARGS(&signal));
                CloseHandle(shared);
                Hr(opened);
                Hr(context4->Wait(fence.Get(), 1));
                struct Unblock { ID3D12Fence* fence; ~Unblock() { fence->Signal(1); } } unblock{signal.Get()};
                for (unsigned i = 0; i < 15; ++i) dispatch(caller.Get(), match.Get(), outputView.Get());
                const auto seed = draw(output.Get(), ib.Get(), nullptr, false).first;
                const auto second = draw(output.Get(), ib.Get(), nullptr, false).first;
                const auto pending = fence->GetCompletedValue();
                Hr(signal->Signal(1));
                context->CopyResource(pixels.Get(), target.Get());
                D3D11_MAPPED_SUBRESOURCE finalPixels{};
                Hr(context->Map(pixels.Get(), 0, D3D11_MAP_READ, 0, &finalPixels));
                bool equal = true;
                for (UINT row = 0; row < extent; ++row)
                    equal &= !std::memcmp(static_cast<const char*>(finalPixels.pData) + row * finalPixels.RowPitch,
                                          expectedPixels.values.data() + row * extent, extent * sizeof(UINT));
                context->Unmap(pixels.Get(), 0);
                std::printf("SRMI pressure: seed=%llu second=%llu pending=%llu referencePixels=%u\n",
                            seed, second, pending, unsigned(equal));
                Check(pending == 0 && seed == 1 && second == 1 && equal,
                      "both warm raster draws preserve pose pixels during blocked native skinning");
                return;
            }
            if (probe == DispatchProbe::Motion)
            {
                const auto shiftedReference = [&](float x) {
                    auto posed = DispatchFixturePositions;
                    for (auto& vertex : posed) vertex[0] += x;
                    return buffer({sizeof(posed), D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER, 0, 0, 0}, posed.data());
                };
                const auto otherReference = shiftedReference(frame % 2 ? -0.1f : 0.7f);
                const auto poseInFrame = [&](ID3D11UnorderedAccessView* destination, UINT poseIndex) {
                    inputConstants[16 + poseSlot] = poseIndex;
                    context->UpdateSubresource(constants.Get(), 0, nullptr, inputConstants.data(), 0, 0);
                    dispatch(caller.Get(), match.Get(), destination);
                };
                poseInFrame(otherOutputView.Get(), 1 - frame % 2);
                draw(otherOutput.Get(), ib.Get(), output.Get()); // Queue the two-input pipeline while both writes are current.
                Hr(chain->Present(0,0));
                poseInFrame(otherOutputView.Get(), 1 - frame % 2);
                const auto expectedMotion = draw(otherReference.Get(), otherIb.Get(), reference.Get());
                const auto zeroMotion = draw(otherReference.Get(), otherIb.Get(), otherReference.Get());
                const auto firstPixel = [](const RasterPixels& image) {
                    const auto it = std::find_if(image.values.begin(), image.values.end(), [](UINT pixel) { return pixel != 0; });
                    return it == image.values.end() ? 0 : *it;
                };
                std::printf("Dispatch motion references: moving=%08X stationary=%08X coverage=%u/%u submissions=%llu/%llu same=%d\n",
                            firstPixel(expectedMotion.second), firstPixel(zeroMotion.second), expectedMotion.second.covered,
                            zeroMotion.second.covered, expectedMotion.first, zeroMotion.first, expectedMotion.second == zeroMotion.second);
                Check(!expectedMotion.first && !zeroMotion.first && expectedMotion.second.covered && expectedMotion.second != zeroMotion.second,
                      "independent moving and stationary poses must render different motion pixels");
                const auto motion = draw(otherOutput.Get(), ib.Get(), output.Get());
                std::printf("Dispatch motion: replacement=%llu covered=%u reference=%d\n",
                            motion.first, motion.second.covered, motion.second == expectedMotion.second);
                Check(motion.first == 1 && motion.second == expectedMotion.second,
                      "the replacement motion draw uses the previous output's exact pose");
                context->UpdateSubresource(output.Get(), 0, nullptr, zero.data(), 0, 0);
                const auto revoked = draw(otherOutput.Get(), ib.Get(), output.Get());
                Check(!revoked.first && !revoked.second.covered, "a native write revokes the previous pose");
                Hr(chain->Present(0,0));
                poseInFrame(outputView.Get(), frame % 2);
                const auto reverseReference = draw(reference.Get(), otherIb.Get(), otherReference.Get());
                const auto reverse = draw(output.Get(), ib.Get(), otherOutput.Get());
                Check(reverse.first == 1 && !reverseReference.first && reverse.second == reverseReference.second && reverse.second.covered,
                      "alternating output objects keep the next native frame's pose pair");
                Hr(chain->Present(0,0));
                poseInFrame(outputView.Get(), frame % 2);
                const auto expired = draw(output.Get(), ib.Get(), otherOutput.Get());
                Check(!expired.first && !expired.second.covered, "a two-frame-old pose cannot replace a native binding");
                std::puts("Dispatch motion: native overwrite and expired previous pose refused; alternating pair matched");
                return;
            }
            if (probe == DispatchProbe::Preflight && consecutive == 1)
            {
                dispatch(caller.Get(), match.Get(), outputView.Get(), DispatchConstantBinding::Clipped);
                const auto [refusedCalls, refusedPixels] = draw(output.Get(), ib.Get());
                Check(!refusedCalls && !refusedPixels.covered, "clipped b0 must revoke the preceding replacement in the same frame");
                dispatch(caller.Get(), match.Get(), outputView.Get());
                const auto [recoveredCalls, recoveredPixels] = draw(output.Get(), ib.Get());
                Check(recoveredCalls == 1 && recoveredPixels == expectedPixels, "complete b0 must recover the current pose");
                std::printf("Dispatch clipped b0: same-frame replacement refused then recovered\n");

                offsetImage[offsetFirst * 4 + 16 + poseSlot] = frame % 2;
                rangeContext->UpdateSubresource1(offsetConstants.Get(), 0, nullptr, offsetImage.data(), 0, 0, 0);
                dispatch(caller.Get(), match.Get(), outputView.Get(), DispatchConstantBinding::Offset);
                const auto [beforeGapCalls, beforeGapPixels] = draw(output.Get(), ib.Get());
                Check(beforeGapCalls == 1 && beforeGapPixels == expectedPixels, "uncontended b0 at offset 288 supplies the current pose");

                DispatchResourceTagGate gate;
                HRESULT creation = E_FAIL;
                ComPtr<ID3D11Buffer> competing;
                const D3D11_SUBRESOURCE_DATA competingData{&trigger, 0, 0};
                std::jthread creator([&] {
                    DispatchResourceTagGate::active = &gate;
                    creation = device->CreateBuffer(&triggerDesc, &competingData, &competing);
                });
                const bool entered = gate.entered.try_acquire_for(std::chrono::seconds(8));
                offsetImage[offsetFirst * 4 + 16 + poseSlot] = 1 - frame % 2;
                if (entered) rangeContext->UpdateSubresource1(offsetConstants.Get(), 0, nullptr, offsetImage.data(), 0, 0, 0);
                gate.proceed.release();
                creator.join();
                Check(entered, "resource tag publication held the owner lock across the source b0 upload");
                Hr(creation);
                std::printf("Dispatch b0: contended upload completed at first=288 count=16\n");
                dispatch(caller.Get(), match.Get(), outputView.Get(), DispatchConstantBinding::Offset);
                const auto [afterGapCalls, afterGapPixels] = draw(output.Get(), ib.Get());
                auto shifted = DispatchFixturePositions;
                for (auto& vertex : shifted) vertex[0] += frame % 2 ? -0.1f : 0.7f;
                const auto updatedReference = buffer({sizeof(shifted), D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER, 0, 0, 0}, shifted.data());
                const auto [updatedReferenceCalls, updatedPixels] = draw(updatedReference.Get(), otherIb.Get());
                Check(!updatedReferenceCalls && afterGapCalls == 1 && afterGapPixels != beforeGapPixels && afterGapPixels == updatedPixels,
                    "same GPU b0 window must render the newly uploaded pose after CPU witness contention");
                std::printf("Dispatch b0: contended 256-byte window matched fresh pose pixels\n");
            }
            const auto [otherCalls, otherPixels] = draw(otherOutput.Get(), ib.Get());
            Check(!otherCalls && !otherPixels.covered, "private compute output belongs to the exact native buffer");
            dispatch(overwrite.Get(), miss.Get(), outputView.Get());
            const auto [staleCalls, stalePixels] = draw(output.Get(), ib.Get());
            Check(!staleCalls && !stalePixels.covered, "an intervening native write revokes the larger output");
            ++consecutive;
            continue;
        }
        Check(std::all_of(pose.begin(), pose.end(), [](float value) { return value == 1.0f; }),
              "native vertex buffer must retain the complete original dispatch result");
        auto expected = DispatchFixturePositions;
        for (auto& vertex : expected) vertex[0] += shift;
        const auto reference = buffer({sizeof(expected), D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER, 0, 0, 0}, expected.data());
        const auto [referenceCalls, expectedPixels] = draw(reference.Get(), otherIb.Get());
        const auto [nativeCalls, nativePixels] = draw(output.Get(), otherIb.Get());
        const auto [miCalls, actual] = draw(output.Get(), ib.Get());
        if (!miCalls && !consecutive) continue;
        Check(!nativeCalls && !nativePixels.covered && !referenceCalls && miCalls == 1 && actual == expectedPixels && actual.covered,
              "native indices use the native pose and replacement indices use the current private pose");
        const auto [otherCalls, otherPixels] = draw(otherOutput.Get(), ib.Get());
        Check(otherCalls == 0 && otherPixels.covered == 0, "same-sized output with a different object cannot reuse dispatch receipt");
        dispatch(overwrite.Get(), miss.Get(), outputView.Get());
        const auto [staleCalls, stalePixels] = draw(output.Get(), ib.Get());
        Check(staleCalls == 0 && stalePixels.covered == 0, "an unrelated dispatch invalidates the prior pose receipt");
        dispatch(caller.Get(), miss.Get(), outputView.Get());
        const auto unrelatedData = vertices(output.Get());
        Check(std::all_of(unrelatedData.begin(), unrelatedData.end(), [](float value) { return value == 1; }),
              "unmatched compute input executes the original exactly once with no replacement");
        ++consecutive;
    }
    Check(consecutive == 4, "four consecutive posed draws retain verified dispatch output across unrelated constant updates");
}
