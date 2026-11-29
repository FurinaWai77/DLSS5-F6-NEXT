#pragma once

#pragma warning(push)
#pragma warning(disable: 4100 4389)
#include <mods/gimi/GimiDx11Executor.h>
#pragma warning(pop)

inline constexpr UINT FallbackFirst = 1, FallbackBase = 2000, FallbackIndexOffset = 2;
inline constexpr std::array<std::uint16_t, 6> FallbackIndices{65535, 65400, 4, 5, 6, 65000};
inline constexpr D3D11_BUFFER_DESC FallbackIndexDesc{sizeof(FallbackIndices), D3D11_USAGE_IMMUTABLE,
    D3D11_BIND_INDEX_BUFFER, 0, 0, 0};

struct DispatchFallbackWitness
{
    struct Bindings
    {
        std::array<ComPtr<ID3D11Buffer>, 2> vertices;
        std::array<UINT, 2> strides{}, offsets{};
        ComPtr<ID3D11Buffer> indices;
        DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
        UINT indexOffset = 0;
        ComPtr<ID3D11ShaderResourceView> material, materialMask;
        bool operator==(const Bindings&) const = default;

        static Bindings Read(ID3D11DeviceContext* context)
        {
            Bindings result;
            ID3D11Buffer* vertices[2]{};
            context->IAGetVertexBuffers(0, 2, vertices, result.strides.data(), result.offsets.data());
            for (UINT slot = 0; slot < result.vertices.size(); ++slot) result.vertices[slot].Attach(vertices[slot]);
            context->IAGetIndexBuffer(&result.indices, &result.format, &result.indexOffset);
            context->PSGetShaderResources(4, 1, &result.material);
            context->PSGetShaderResources(5, 1, &result.materialMask);
            return result;
        }
    };

    struct Dispatch
    {
        std::array<UINT, 3> groups{};
        ComPtr<ID3D11ComputeShader> shader;
        ComPtr<ID3D11Buffer> output;
        D3D11_UNORDERED_ACCESS_VIEW_DESC view{};
    };

    ID3D11DeviceContext* context;
    Bindings bindings;
    std::array<Dispatch, 2> dispatches;
    UINT drawCount = 0, count = 0, first = 0, dispatchCount = 0;
    INT base = 0;

    using DrawCall = void (STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, INT);
    using DispatchCall = void (STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, UINT);
    static inline DrawCall originalDraw = nullptr;
    static inline DispatchCall originalDispatch = nullptr;
    static inline thread_local DispatchFallbackWitness* active = nullptr;

    static void STDMETHODCALLTYPE ObserveDraw(ID3D11DeviceContext* context, UINT count, UINT first, INT base)
    {
        if (auto* witness = active; witness && witness->context == context && !witness->drawCount++)
        {
            witness->bindings = Bindings::Read(context);
            witness->count = count; witness->first = first; witness->base = base;
        }
        originalDraw(context, count, first, base);
    }

    static void STDMETHODCALLTYPE ObserveDispatch(ID3D11DeviceContext* context, UINT groupsX, UINT groupsY, UINT groupsZ)
    {
        if (auto* witness = active; witness && witness->context == context && witness->dispatchCount++ < witness->dispatches.size())
        {
            auto& result = witness->dispatches[witness->dispatchCount - 1];
            result.groups = {groupsX, groupsY, groupsZ};
            context->CSGetShader(&result.shader, nullptr, nullptr);
            ComPtr<ID3D11UnorderedAccessView> uav;
            context->CSGetUnorderedAccessViews(2, 1, &uav);
            if (uav)
            {
                uav->GetDesc(&result.view);
                ComPtr<ID3D11Resource> resource; uav->GetResource(&resource);
                resource.As(&result.output);
            }
        }
        originalDispatch(context, groupsX, groupsY, groupsZ);
    }

    static void Install()
    {
        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> context;
        Hr(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context));
        auto** table = *reinterpret_cast<void***>(context.Get());
        originalDraw = reinterpret_cast<DrawCall>(table[12]);
        originalDispatch = reinterpret_cast<DispatchCall>(table[41]);
        Check(DetourTransactionBegin() == NO_ERROR && DetourUpdateThread(GetCurrentThread()) == NO_ERROR &&
              DetourAttach(reinterpret_cast<PVOID*>(&originalDraw), reinterpret_cast<PVOID>(&ObserveDraw)) == NO_ERROR &&
              DetourAttach(reinterpret_cast<PVOID*>(&originalDispatch), reinterpret_cast<PVOID>(&ObserveDispatch)) == NO_ERROR &&
              DetourTransactionCommit() == NO_ERROR, "observe the WARP driver draw and dispatch beneath F6");
    }
};

template<class RasterSnapshot, class MakeBuffer, class SubmitPose>
void RunDispatchMaterialFallback(ID3D11Device* device, ID3D11DeviceContext* context, IDXGISwapChain* chain,
                                 RasterSnapshot& snapshot, gimi::runtime::ReadCaptureAtQuiescentPointV1 read,
                                 const MakeBuffer& buffer, const SubmitPose& submitPose, ID3D11Buffer* nativePosition,
                                 ID3D11ComputeShader* caller, UINT nativeBytes, bool expanded, bool tracking)
{
    constexpr UINT poseBytes = DispatchFixtureLargeVertices * DispatchFixtureStride;
    constexpr UINT extent = 64;
    constexpr UINT nativeVertex = FallbackBase + FallbackIndices[2];
    constexpr std::array<UINT, 2> strides{DispatchFixtureStride, sizeof(float)}, nativeOffsets{0, sizeof(float)}, privateOffsets{};
    const auto marker = buffer({16, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0});
    if (!expanded) DispatchResourceTagGate::Install(marker.Get());
    const auto nativeIndex = buffer(FallbackIndexDesc, FallbackIndices.data());
    const std::vector<float> nativeAuxiliary(nativeVertex + 4);
    const auto nativeAux = buffer({UINT(nativeAuxiliary.size() * sizeof(float)), D3D11_USAGE_IMMUTABLE,
        D3D11_BIND_VERTEX_BUFFER, 0, 0, 0}, nativeAuxiliary.data());
    const auto nativePositionSeed = [&] {
        std::vector<std::array<float, 10>> result(nativeBytes / DispatchFixtureStride);
        std::copy(DispatchFixturePositions.begin(), DispatchFixturePositions.end(), result.begin() + nativeVertex);
        return result;
    }();

    constexpr UINT cyan = 0xffffff00, magenta = 0xffff00ff, blue = 0xffff0000;
    const D3D11_TEXTURE2D_DESC materialDesc{1, 1, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, {1, 0},
        D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
    const auto material = [&](UINT color) {
        ComPtr<ID3D11Texture2D> texture; ComPtr<ID3D11ShaderResourceView> view;
        const D3D11_SUBRESOURCE_DATA initial{&color, sizeof(color), 0};
        Hr(device->CreateTexture2D(&materialDesc, &initial, &texture));
        Hr(device->CreateShaderResourceView(texture.Get(), nullptr, &view));
        return std::pair{texture, view};
    };
    const auto [knownTexture, knownView] = material(cyan);
    const auto [contendedTexture, contendedView] = material(0xff00ff00);
    const auto [referenceTexture, referenceView] = material(magenta);
    ComPtr<ID3D11ShaderResourceView> rawMaterialMask;
    if (tracking)
    {
        constexpr float mask = 1;
        const auto raw = buffer({sizeof(mask), D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS,
            0, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, 0}, &mask);
        D3D11_SHADER_RESOURCE_VIEW_DESC rawView{};
        rawView.Format = DXGI_FORMAT_R32_TYPELESS; rawView.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
        rawView.BufferEx.NumElements = 1; rawView.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;
        Hr(device->CreateShaderResourceView(raw.Get(), &rawView, &rawMaterialMask));
    }
    DispatchResourceTagGate gate;
    HRESULT created = E_FAIL;
    std::jthread creator([&] {
        DispatchResourceTagGate::active = &gate;
        constexpr std::array<UINT, 4> bytes{};
        constexpr D3D11_BUFFER_DESC desc{sizeof(bytes), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
        const D3D11_SUBRESOURCE_DATA initial{bytes.data(), 0, 0};
        ComPtr<ID3D11Buffer> held;
        created = device->CreateBuffer(&desc, &initial, &held);
    });
    const bool entered = gate.entered.try_acquire_for(std::chrono::seconds(3));
    if (entered) context->UpdateSubresource(contendedTexture.Get(), 0, nullptr, &cyan, sizeof(cyan), 0);
    gate.proceed.release(); creator.join();
    Check(entered, "hold buffer tag publication while the immediate owner writes the tracked ps-t4 texture");
    Hr(created);

    const auto vsCode = Compile(R"(
        float4 main(float2 position : POSITION, float4 tangent : TANGENT, float auxiliary : TEXCOORD0) : SV_Position {
            return float4(position.x, position.y + auxiliary * 0.125, tangent.w - 1, 1);
        })", "vs_5_0");
    const auto psCode = Compile(R"(
        Texture2D<float4> material : register(t4);
        ByteAddressBuffer materialMask : register(t5);
        float4 main() : SV_Target {
            float4 color = material.Load(int3(0,0,0));
            color.g *= 1 - asfloat(materialMask.Load(0));
            return color;
        })", "ps_5_0");
    constexpr D3D11_INPUT_ELEMENT_DESC elements[] {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TANGENT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32_FLOAT, 1, 0, D3D11_INPUT_PER_VERTEX_DATA, 0}};
    ComPtr<ID3D11VertexShader> vs; ComPtr<ID3D11PixelShader> ps; ComPtr<ID3D11InputLayout> layout;
    Hr(device->CreateVertexShader(vsCode->GetBufferPointer(), vsCode->GetBufferSize(), nullptr, &vs));
    Hr(device->CreatePixelShader(psCode->GetBufferPointer(), psCode->GetBufferSize(), nullptr, &ps));
    Hr(device->CreateInputLayout(elements, UINT(std::size(elements)), vsCode->GetBufferPointer(), vsCode->GetBufferSize(), &layout));
    D3D11_RASTERIZER_DESC raster{}; raster.FillMode = D3D11_FILL_SOLID; raster.CullMode = D3D11_CULL_NONE; raster.DepthClipEnable = TRUE;
    ComPtr<ID3D11RasterizerState> state; Hr(device->CreateRasterizerState(&raster, &state));
    D3D11_TEXTURE2D_DESC targetDesc{extent, extent, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0},
        D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0};
    ComPtr<ID3D11Texture2D> target, pixels; ComPtr<ID3D11RenderTargetView> output;
    Hr(device->CreateTexture2D(&targetDesc, nullptr, &target)); Hr(device->CreateRenderTargetView(target.Get(), nullptr, &output));
    targetDesc.Usage = D3D11_USAGE_STAGING; targetDesc.BindFlags = 0; targetDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Hr(device->CreateTexture2D(&targetDesc, nullptr, &pixels));
    const auto bind = [&](ID3D11Buffer* position, ID3D11Buffer* auxiliary, ID3D11Buffer* index,
                          const std::array<UINT, 2>& offsets, UINT ibOffset, ID3D11ShaderResourceView* input,
                          ID3D11ShaderResourceView* mask = nullptr) {
        auto* rtv = output.Get(); context->OMSetRenderTargets(1, &rtv, nullptr);
        constexpr float black[4]{}; context->ClearRenderTargetView(rtv, black);
        constexpr D3D11_VIEWPORT viewport{0, 0, float(extent), float(extent), 0, 1};
        context->RSSetViewports(1, &viewport); context->RSSetState(state.Get());
        context->IASetInputLayout(layout.Get()); context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ID3D11Buffer* vertices[]{position, auxiliary};
        context->IASetVertexBuffers(0, 2, vertices, strides.data(), offsets.data());
        context->IASetIndexBuffer(index, DXGI_FORMAT_R16_UINT, ibOffset);
        context->VSSetShader(vs.Get(), nullptr, 0); context->PSSetShader(ps.Get(), nullptr, 0);
        ID3D11ShaderResourceView* materials[]{input, mask};
        context->PSSetShaderResources(4, UINT(std::size(materials)), materials);
    };
    const auto readPixels = [&] {
        context->CopyResource(pixels.Get(), target.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{}; Hr(context->Map(pixels.Get(), 0, D3D11_MAP_READ, 0, &mapped));
        std::array<UINT, extent * extent> result{};
        for (UINT row = 0; row < extent; ++row)
            std::memcpy(result.data() + extent * row, static_cast<const char*>(mapped.pData) + mapped.RowPitch * row, extent * sizeof(UINT));
        context->Unmap(pixels.Get(), 0);
        return result;
    };
    const auto bytes = [&](ID3D11Buffer* source) {
        D3D11_BUFFER_DESC desc{}; source->GetDesc(&desc);
        const auto staging = buffer({desc.ByteWidth, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0});
        context->CopyResource(staging.Get(), source);
        D3D11_MAPPED_SUBRESOURCE mapped{}; Hr(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped));
        std::vector<std::byte> result(desc.ByteWidth);
        std::memcpy(result.data(), mapped.pData, result.size()); context->Unmap(staging.Get(), 0);
        return result;
    };

    const auto deadline = GetTickCount64() + 16000;
    for (unsigned frame = 0; GetTickCount64() < deadline; ++frame)
    {
        Hr(chain->Present(0, 0));
        std::array<ID3D11Buffer*, 2> empty{};
        context->IASetVertexBuffers(0, 2, empty.data(), strides.data(), privateOffsets.data());
        context->UpdateSubresource(nativePosition, 0, nullptr, nativePositionSeed.data(), 0, 0);
        DispatchFallbackWitness compute{context, {}, {}};
        DispatchFallbackWitness::active = &compute;
        submitPose(frame, false);
        DispatchFallbackWitness::active = nullptr;

        const auto bindNative = [&](ID3D11ShaderResourceView* texture, ID3D11ShaderResourceView* mask = nullptr) {
            bind(nativePosition, nativeAux.Get(), nativeIndex.Get(), nativeOffsets, FallbackIndexOffset, texture, mask);
        };
        const auto draw = [&] {
            DispatchFallbackWitness result{context, {}, {}};
            DispatchFallbackWitness::active = &result;
            context->DrawIndexed(3, FallbackFirst, FallbackBase);
            DispatchFallbackWitness::active = nullptr;
            return result;
        };
        bindNative(knownView.Get());
        const auto goodNativeBindings = DispatchFallbackWitness::Bindings::Read(context);
        const auto first = snapshot(); const auto success = draw(); const auto ready = snapshot();
        Check(success.drawCount == 1 && ready.scene == first.scene + 1, "exactly one physical draw reached WARP");
        if (ready.miScene == first.miScene)
        {
            gimi::runtime::CaptureDiagnostics pending;
            Check(read(device, caller, nativePosition, &pending), "read pending pose fixture status");
            if (frame < 3 || frame % 25 == 0)
                std::printf("Dispatch fallback warming nativeBytes=%u frame=%u computes=%u error=%u prepare=%u status=%s\n",
                    nativeBytes, frame, compute.dispatchCount, pending.lastExecution, pending.lastPrepare, pending.message);
            Sleep(20);
            continue;
        }
        Check(compute.dispatchCount == 2 && compute.dispatches[0].groups == std::array<UINT, 3>{1, 1, 1} &&
              compute.dispatches[0].shader.Get() == caller && compute.dispatches[0].output.Get() == nativePosition &&
              compute.dispatches[1].groups == std::array<UINT, 3>{3243, 1, 1} && compute.dispatches[1].shader &&
              compute.dispatches[1].shader.Get() != caller && compute.dispatches[1].output &&
              compute.dispatches[1].output.Get() != nativePosition, "same-frame native and private compute operations are distinct");
        D3D11_BUFFER_DESC poseDesc{}; compute.dispatches[1].output->GetDesc(&poseDesc);
        const auto& poseView = compute.dispatches[1].view;
        std::printf("Dispatch private UAV bytes=%u stride=%u misc=%X format=%u dimension=%u first=%u elements=%u\n",
            poseDesc.ByteWidth, poseDesc.StructureByteStride, poseDesc.MiscFlags, UINT(poseView.Format), UINT(poseView.ViewDimension),
            poseView.Buffer.FirstElement, poseView.Buffer.NumElements);
        Check(poseDesc.ByteWidth == poseBytes && poseDesc.MiscFlags == D3D11_RESOURCE_MISC_BUFFER_STRUCTURED &&
              poseView.ViewDimension == D3D11_UAV_DIMENSION_BUFFER && poseView.Format == DXGI_FORMAT_UNKNOWN &&
              poseView.Buffer.FirstElement == 0 && UINT64(poseView.Buffer.NumElements) * poseDesc.StructureByteStride == poseBytes,
              "the actual compute UAV covers all 207504 40-byte vertices");

        const auto& replacement = success.bindings;
        std::printf("Dispatch private tuple physical=%u/%u/%d strides=%u/%u offsets=%u/%u ibFormat=%u ibOffset=%u private=%u/%u/%u/%u\n",
            success.count, success.first, success.base, replacement.strides[0], replacement.strides[1], replacement.offsets[0],
            replacement.offsets[1], UINT(replacement.format), replacement.indexOffset,
            UINT(replacement.vertices[0].Get() != nativePosition), UINT(replacement.vertices[1].Get() != nativeAux.Get()),
            UINT(replacement.indices.Get() != nativeIndex.Get()), UINT(replacement.material.Get() != knownView.Get()));
        Check(ready.miScene == first.miScene + 1 && success.count == 3 && !success.first && success.base == DispatchFixtureFirstReplacement &&
              replacement.vertices[0] && replacement.vertices[1] && replacement.indices && replacement.material &&
              replacement.vertices[0].Get() != nativePosition && replacement.vertices[1].Get() != nativeAux.Get() &&
              replacement.indices.Get() != nativeIndex.Get() && replacement.material.Get() != knownView.Get() && !replacement.materialMask &&
              replacement.strides == strides && replacement.offsets == privateOffsets && !replacement.indexOffset &&
              replacement.format == DXGI_FORMAT_R16_UINT && DispatchFallbackWitness::Bindings::Read(context) == goodNativeBindings,
              "successful draw used and restored the complete private VB0/VB1/IB/ps-t4 tuple");
        const auto replacementPixels = readPixels();

        if (tracking)
        {
            bindNative(contendedView.Get());
            const auto contendedNative = DispatchFallbackWitness::Bindings::Read(context);
            const auto before = snapshot(); const auto contended = draw(); const auto after = snapshot();
            Check(after.scene == before.scene + 1 && after.miScene == before.miScene + 1 && contended.drawCount == 1 &&
                  contended.count == success.count && contended.first == success.first && contended.base == success.base &&
                  contended.bindings == replacement && DispatchFallbackWitness::Bindings::Read(context) == contendedNative &&
                  readPixels() == replacementPixels, "a real contended ps-t4 write still consumes the same private pose and material");
            std::printf("PASS Dispatch material contention WARP nativeBytes=%u slot=ps-t4 mode=private\n", nativeBytes);
        }

        bindNative(contendedView.Get(), rawMaterialMask.Get());
        const auto original = DispatchFallbackWitness::Bindings::Read(context);
        const std::array originalBytes{bytes(nativePosition), bytes(nativeAux.Get()), bytes(nativeIndex.Get())};
        DispatchFallbackWitness::originalDraw(context, 3, FallbackFirst, FallbackBase);
        const auto originalPixels = readPixels();
        bindNative(contendedView.Get(), rawMaterialMask.Get());
        const auto before = snapshot(); const auto fallback = draw(); const auto after = snapshot();
        gimi::runtime::CaptureDiagnostics rejected;
        Check(read(device, caller, nativePosition, &rejected) && !rejected.coverageLost && !rejected.quarantined &&
              rejected.lastExecution == UINT(gimi::Dx11ExecutionError::Prepare) &&
              rejected.lastPrepare == UINT(gimi::ExecutionError::UnknownBinding) && !rejected.lastRasterCalls,
              "the selected draw reached material Prepare refusal, not pipeline wait or pose rejection");
        Check(after.scene == before.scene + 1 && after.miScene == before.miScene && fallback.drawCount == 1 &&
              fallback.count == 3 && fallback.first == FallbackFirst && fallback.base == FallbackBase &&
              after.lastCount == fallback.count && after.lastFirst == fallback.first && after.lastBase == fallback.base &&
              fallback.bindings == original && DispatchFallbackWitness::Bindings::Read(context) == original,
              "fallback submits one native indexed draw with original bindings, index offset, range and base");
        for (UINT slot = 0; slot < 2; ++slot)
            Check(bytes(fallback.bindings.vertices[slot].Get()) == originalBytes[slot], "fallback preserves all native vertex bytes");
        Check(bytes(fallback.bindings.indices.Get()) == originalBytes[2] &&
              originalBytes[2].size() == sizeof(FallbackIndices) &&
              !std::memcmp(originalBytes[2].data(), FallbackIndices.data(), sizeof(FallbackIndices)),
              "fallback preserves the native IB prefix, selected range and suffix");
        const auto fallbackPixels = readPixels();
        const auto nativePixels = std::count(fallbackPixels.begin(), fallbackPixels.end(), tracking ? blue : cyan);
        Check(nativePixels > 0 && fallbackPixels == originalPixels, "fallback pixels equal the exact native control");

        const auto pose = bytes(compute.dispatches[1].output.Get());
        const auto position = bytes(replacement.vertices[0].Get());
        const auto auxiliary = bytes(replacement.vertices[1].Get());
        const auto indices = bytes(replacement.indices.Get());
        constexpr std::array<std::uint16_t, 3> referenceIndices{0, 1, 2};
        constexpr std::array<float, 3> referenceAux{1, 1, 1};
        auto referencePositions = DispatchFixturePositions;
        for (auto& vertex : referencePositions) vertex[0] += frame % 2 ? 0.7f : -0.1f;
        Check(position == pose && position.size() == poseBytes && indices.size() == sizeof(referenceIndices) &&
              !std::memcmp(indices.data(), referenceIndices.data(), sizeof(referenceIndices)) &&
              auxiliary.size() == (DispatchFixtureFirstReplacement + 3) * sizeof(float) &&
              !std::memcmp(auxiliary.data() + DispatchFixtureFirstReplacement * sizeof(float), referenceAux.data(), sizeof(referenceAux)),
              "physical replacement consumes the full computed pose and expected private index and auxiliary data");
        const auto refPosition = buffer({sizeof(referencePositions), D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER, 0, 0, 0}, referencePositions.data());
        const auto refAux = buffer({sizeof(referenceAux), D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER, 0, 0, 0}, referenceAux.data());
        const auto refIndex = buffer({sizeof(referenceIndices), D3D11_USAGE_IMMUTABLE, D3D11_BIND_INDEX_BUFFER, 0, 0, 0}, referenceIndices.data());
        bind(refPosition.Get(), refAux.Get(), refIndex.Get(), privateOffsets, 0, referenceView.Get());
        DispatchFallbackWitness::originalDraw(context, 3, 0, 0);
        const auto privatePixels = std::count(replacementPixels.begin(), replacementPixels.end(), magenta);
        const auto referencePixels = readPixels();
        Check(privatePixels > 0 && replacementPixels != fallbackPixels && replacementPixels == referencePixels,
              "private tuple pixels equal an independently rendered expected pose and material");
        bind(refPosition.Get(), nativeAux.Get(), refIndex.Get(), privateOffsets, 0, referenceView.Get());
        DispatchFallbackWitness::originalDraw(context, 3, 0, 0);
        Check(referencePixels != readPixels(), "the independent pixel oracle changes if native VB1 is mixed into the private tuple");
        context->UpdateSubresource(nativePosition, 0, nullptr, nativePositionSeed.data(), 0, 0);
        submitPose(frame, true);
        Check(bytes(nativePosition) == originalBytes[0] && originalBytes[1].size() == nativeAuxiliary.size() * sizeof(float) &&
              !std::memcmp(originalBytes[1].data(), nativeAuxiliary.data(), originalBytes[1].size()),
              "fallback VB0 equals native-only compute output and VB1 equals its original initialization");
        std::printf("PASS Dispatch material fallback WARP nativeBytes=%u poseBytes=%u nativeArgs=3/%u/%u nativeRange=%u-%u "
                    "privateArgs=3/0/%u privateRange=%u-%u nativePixels=%zu privatePixels=%zu prepare=%u/%u refusal=%s\n",
            nativeBytes, poseBytes, FallbackFirst, FallbackBase, nativeVertex, nativeVertex + 2,
            DispatchFixtureFirstReplacement, DispatchFixtureFirstReplacement, DispatchFixtureFirstReplacement + 2,
            std::size_t(nativePixels), std::size_t(privatePixels), rejected.lastExecution, rejected.lastPrepare,
            tracking ? "ps-t5-bufferex" : "ps-t4-contended");
        return;
    }
    Check(false, "same-frame private compute and raster never became ready");
}
