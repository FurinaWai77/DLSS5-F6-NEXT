#define NOMINMAX
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <shaders/dlssnr/DlssNr_DetailReuseConstants.h>
#include <array>
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace
{
using Microsoft::WRL::ComPtr;
using Pixel = std::array<float, 4>;
using CompactOutputs = std::array<Pixel, 4>;
constexpr UINT WorkSize = 4, RawSize = 16, GuideSize = 8;
constexpr UINT ProbeX = 1, ProbeY = 1;
constexpr unsigned GenshinSourceVisibility = 8192u;

void Require(HRESULT result)
{
    if (FAILED(result))
    {
        std::fprintf(stderr, "WARP failure %08lx\n", static_cast<unsigned long>(result));
        throw std::runtime_error("WARP shader compilation, setup or dispatch failed");
    }
}

enum class Pattern { ColourEdge, MotionEdge, CoherentGrass, LowMotionGrass, Checker, CheckerMismatch, Sparse };

struct Fixture
{
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11ComputeShader> shader;
    ComPtr<ID3D11Buffer> constants;

    explicit Fixture(const wchar_t* source)
    {
        Require(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                  &device, nullptr, &context));
        constexpr D3D_SHADER_MACRO defines[] {
            {"NR_TURN_SUPPRESSION", "1"}, {"NR_ORDINARY_SHIPPED_MOTION", "1"}, {nullptr, nullptr}
        };
        ComPtr<ID3DBlob> code, diagnostics;
        const auto result = D3DCompileFromFile(source, defines, D3D_COMPILE_STANDARD_FILE_INCLUDE, "ReconstructionMain",
                                                "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &diagnostics);
        if (diagnostics) std::fwrite(diagnostics->GetBufferPointer(), 1, diagnostics->GetBufferSize(), stderr);
        Require(result);
        Require(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader));
        D3D11_BUFFER_DESC description {};
        description.ByteWidth = sizeof(DlssNrDetailReuseConstants);
        description.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        Require(device->CreateBuffer(&description, nullptr, &constants));
    }

    ComPtr<ID3D11Texture2D> Texture(UINT size, UINT bindings, const Pixel* pixels = nullptr)
    {
        const D3D11_TEXTURE2D_DESC description {size, size, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0},
            bindings ? D3D11_USAGE_DEFAULT : D3D11_USAGE_STAGING, bindings, bindings ? 0u : D3D11_CPU_ACCESS_READ, 0};
        const D3D11_SUBRESOURCE_DATA data {pixels, size * static_cast<UINT>(sizeof(Pixel)), 0};
        ComPtr<ID3D11Texture2D> texture;
        Require(device->CreateTexture2D(&description, pixels ? &data : nullptr, &texture));
        return texture;
    }

    ComPtr<ID3D11ShaderResourceView> Input(UINT size, const Pixel* pixels)
    {
        auto texture = Texture(size, D3D11_BIND_SHADER_RESOURCE, pixels);
        ComPtr<ID3D11ShaderResourceView> view;
        Require(device->CreateShaderResourceView(texture.Get(), nullptr, &view));
        return view;
    }

    CompactOutputs Run(Pattern pattern, bool genshin)
    {
        std::array<Pixel, RawSize * RawSize> raw, fresh;
        std::array<Pixel, GuideSize * GuideSize> motion, depth;
        std::array<Pixel, WorkSize * WorkSize> previous, priorGuide;
        const bool checker = pattern == Pattern::Checker || pattern == Pattern::CheckerMismatch;
        for (UINT row = 0; row < RawSize; ++row) for (UINT column = 0; column < RawSize; ++column)
        {
            const bool left = column < 6;
            const bool different = (pattern == Pattern::ColourEdge || pattern == Pattern::CheckerMismatch) && left;
            const float value = different || (pattern == Pattern::Sparse && (left || row < 6)) ? 0.05f : 0.75f;
            const bool noisy = pattern == Pattern::CoherentGrass || checker ||
                ((pattern == Pattern::ColourEdge || pattern == Pattern::MotionEdge || pattern == Pattern::LowMotionGrass) && left);
            const float edited = value * (noisy ? 1.7f : 1.0f);
            raw[row * RawSize + column] = {value, value, value, 1.0f};
            fresh[row * RawSize + column] = {edited, edited, edited, 1.0f};
        }
        for (UINT row = 0; row < GuideSize; ++row) for (UINT column = 0; column < GuideSize; ++column)
        {
            const bool left = column < 3;
            const float offset = left && pattern == Pattern::MotionEdge ? 3.0f : left && pattern == Pattern::LowMotionGrass ? 1.0f : 0.0f;
            motion[row * GuideSize + column] = {offset * GuideSize / RawSize, 0.0f, 0.0f, 0.0f};
            depth[row * GuideSize + column] = {checker && ((row + column) & 1u) ? .34f : .5f, 0, 0, 0};
        }
        previous.fill({.22f, 0, 0, 16.0f});
        const float centreGuide = .75f / 1.75f;
        priorGuide.fill({centreGuide, centreGuide, centreGuide, checker ? .95f : .5f});
        const auto rawView = Input(RawSize, raw.data()), freshView = Input(RawSize, fresh.data());
        const auto previousView = Input(WorkSize, previous.data()), guideView = Input(WorkSize, priorGuide.data());
        const auto motionView = Input(GuideSize, motion.data()), depthView = Input(GuideSize, depth.data());
        ID3D11ShaderResourceView* sources[] {
            rawView.Get(), freshView.Get(), previousView.Get(), guideView.Get(), motionView.Get(), depthView.Get(), nullptr
        };
        std::array<ComPtr<ID3D11Texture2D>, 4> targets;
        std::array<ComPtr<ID3D11UnorderedAccessView>, 4> targetViews;
        std::array<ID3D11UnorderedAccessView*, 4> writes {};
        for (UINT index = 0; index < targets.size(); ++index)
        {
            targets[index] = Texture(WorkSize, D3D11_BIND_UNORDERED_ACCESS);
            Require(device->CreateUnorderedAccessView(targets[index].Get(), nullptr, &targetViews[index]));
            writes[index] = targetViews[index].Get();
        }
        DlssNrDetailReuseConstants settings {};
        settings.Mode = DlssNrDetailReuse_FeedbackResolve;
        settings.WorkWidth = settings.WorkHeight = WorkSize;
        settings.ScenePictureWidth = settings.ScenePictureHeight = RawSize;
        settings.MotionWidth = settings.MotionHeight = settings.DepthWidth = settings.DepthHeight = GuideSize;
        settings.DepthInverted = 1;
        settings.MvScaleX = settings.MvScaleY = 1.0f;
        settings.DepthTolerance = .346f;
        settings.ClipGamma = .161f;
        settings.MotionReject = 64.19f;
        settings.SceneColourContract = genshin ? GenshinSourceVisibility : 0u;
        settings.FeedbackDeltaSeconds = .016f;
        settings.FeedbackStabilitySeconds = .25f;
        settings.FeedbackHistoryValid = 1;
        settings.Reconstruction = 3;
        settings.ReconstructionSpatial = settings.ReconstructionStrength = settings.ReconstructionResponse = 1.0f;
        context->UpdateSubresource(constants.Get(), 0, nullptr, &settings, 0, 0);
        context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
        context->CSSetShader(shader.Get(), nullptr, 0);
        context->CSSetShaderResources(0, static_cast<UINT>(std::size(sources)), sources);
        context->CSSetUnorderedAccessViews(0, static_cast<UINT>(writes.size()), writes.data(), nullptr);
        context->Dispatch(1, 1, 1);
        context->ClearState();
        const auto staging = Texture(WorkSize, 0);
        CompactOutputs results {};
        for (UINT index = 0; index < targets.size(); ++index)
        {
            context->CopyResource(staging.Get(), targets[index].Get());
            D3D11_MAPPED_SUBRESOURCE mapped {};
            Require(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped));
            const auto* row = static_cast<const char*>(mapped.pData) + ProbeY * mapped.RowPitch;
            results[index] = reinterpret_cast<const Pixel*>(row)[ProbeX];
            context->Unmap(staging.Get(), 0);
        }
        return results;
    }
};
}

int wmain(int argc, wchar_t** argv)
{
    if (argc != 2)
    {
        std::fputs("Usage: NrCompactSourceWarpTests <dlssnr_detail_reuse.hlsl>\n", stderr);
        return 2;
    }
    try
    {
        Fixture fixture(argv[1]);
        unsigned failures = 0;
        const auto check = [&](bool pass, const char* description) {
            std::printf("%s %s\n", pass ? "PASS" : "FAIL", description);
            failures += !pass;
        };
        const auto run = [&](Pattern pattern, const char* description) {
            const auto ordinary = fixture.Run(pattern, false), genshin = fixture.Run(pattern, true);
            std::printf("%s ordinary/Genshin: guide %.6f / %.6f, edit %.6f / %.6f, confidence %.6f / %.6f, footprint %.0f / %.0f\n",
                        description, ordinary[2][0], genshin[2][0], ordinary[0][2], genshin[0][2], ordinary[0][1],
                        genshin[0][1], ordinary[0][3], genshin[0][3]);
            return std::array {ordinary, genshin};
        };
        const auto [ordinaryColour, genshinColour] = run(Pattern::ColourEdge, "Equal-depth colour boundary");
        check(std::abs(genshinColour[2][0] - .75f / 1.75f) < .001f && std::abs(genshinColour[0][2]) < .001f &&
              genshinColour[0][1] > .75f && ordinaryColour[0][1] == 0.0f, "foreign colour excluded and centre history restored");
        const auto [ordinaryMotion, genshinMotion] = run(Pattern::MotionEdge, "Equal-depth motion boundary");
        check(std::abs(genshinMotion[0][2]) < .001f && ordinaryMotion[0][2] > .1f, "foreign edit excluded at similar-colour motion edge");
        const auto [ordinaryCoherent, genshinCoherent] = run(Pattern::CoherentGrass, "Coherent grass");
        check(ordinaryCoherent == genshinCoherent && genshinCoherent[0][1] > .75f, "coherent grass retains temporal support");
        const auto [ordinaryNearby, genshinNearby] = run(Pattern::LowMotionGrass, "One-pixel same-surface motion variation");
        check(ordinaryNearby == genshinNearby && genshinNearby[0][1] > .75f, "ordinary local motion variation unchanged");
        const auto [ordinaryChecker, genshinChecker] = run(Pattern::Checker, "Same-appearance two-layer checker");
        check(ordinaryChecker == genshinChecker && genshinChecker[0][3] < -1024.0f && genshinChecker[0][1] == 0.0f,
              "coherent checker remains spatial-only");
        const auto mismatch = run(Pattern::CheckerMismatch, "Checker with foreign colour");
        check(std::abs(mismatch[1][0][3]) <= 1024.0f && mismatch[1][0][1] == 0.0f, "incompatible checker never requests spatial borrowing");
        const auto [ordinarySparse, genshinSparse] = run(Pattern::Sparse, "One compatible contributor");
        check(ordinarySparse[2][3] == .5f && genshinSparse[2][3] == -1.0f && genshinSparse[0][1] == 0.0f,
              "one tap never establishes a Genshin history cell");
        return failures ? 1 : 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        return 2;
    }
}
