#define NOMINMAX
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#pragma warning(push)
#pragma warning(disable : 4324)
#include <shaders/dlssnr/DlssNr_Common.h>
#pragma warning(pop)
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string_view>

namespace
{
using Microsoft::WRL::ComPtr;
using Pixel = std::array<float, 4>;
constexpr unsigned Width = 32, Height = 16;
constexpr unsigned ProbeX = 16, ProbeY = 8;

void Require(HRESULT result)
{
    if (FAILED(result))
    {
        std::fprintf(stderr, "WARP failure %08lx\n", static_cast<unsigned long>(result));
        throw std::runtime_error("WARP setup or dispatch failed");
    }
}

struct Fixture
{
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11ComputeShader> shader;

    Fixture(const wchar_t* source, bool exactEndpoint)
    {
        Require(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                  &device, nullptr, &context));
        ComPtr<ID3DBlob> code, errors;
        const D3D_SHADER_MACRO exactDefines[] { {"NR_ZZZ_BACKGROUND_BAND", "1"}, {"NR_EXACT_FAR_ENDPOINT", "1"}, {nullptr, nullptr} };
        const auto compiled = D3DCompileFromFile(source, exactEndpoint ? exactDefines : nullptr,
                                                 D3D_COMPILE_STANDARD_FILE_INCLUDE, "CSMain", "cs_5_0",
                                                 D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
        if (errors) std::fwrite(errors->GetBufferPointer(), 1, errors->GetBufferSize(), stderr);
        Require(compiled);
        Require(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader));
    }

    ComPtr<ID3D11Texture2D> Texture(Pixel value, unsigned width, unsigned height, UINT binding)
    {
        std::array<Pixel, Width * Height> storage;
        storage.fill(value);
        D3D11_TEXTURE2D_DESC desc { width, height, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0},
                                    D3D11_USAGE_DEFAULT, binding, 0, 0 };
        D3D11_SUBRESOURCE_DATA input { storage.data(), width * static_cast<UINT>(sizeof(Pixel)), 0 };
        ComPtr<ID3D11Texture2D> result;
        Require(device->CreateTexture2D(&desc, &input, &result));
        return result;
    }

    float Run(float previousDepth, float previousLumaDelta, float previousMotion, float sharedMotion,
              float colourLimit, float motionLimit, float depthLimit, unsigned flags, bool foliage, float currentDepth,
              float compactEdit = .35f, bool movingCompactCell = false, bool greenSurface = false)
    {
        constexpr float raw = 0.4f, currentNr = 0.5f, depth = 0.5f;
        const float red = greenSurface ? .5f : 1.f, blue = greenSurface ? .75f : 1.f;
        const auto guide = [](float channel) { return channel / (1.f + channel); };
        const float sourceLuma = .2126f * guide(raw * red) + .7152f * guide(raw) + .0722f * guide(raw * blue);
        const Pixel pixels[] {
            { guide(raw * red), guide(raw), guide(raw * blue), depth },
            foliage ? Pixel {0.0f, 0.0f, 0.5f, 1025.0f + 128.0f} : Pixel {0.2f, 0.8f, compactEdit, movingCompactCell ? -1.f : 1.f},
            { currentNr * red, currentNr, currentNr * blue, 1.0f }, { currentDepth, 0, 0, 0 }, { raw * red, raw, raw * blue, 1.0f },
            { previousMotion, 0, sourceLuma + previousLumaDelta, previousDepth }, {}, {sharedMotion, 0, sharedMotion != 0 ? 1.0f : 0.0f, 0}, {}
        };
        std::array<ComPtr<ID3D11ShaderResourceView>, std::size(pixels)> views;
        std::array<ID3D11ShaderResourceView*, std::size(pixels)> bound {};
        for (unsigned slot = 0; slot < views.size(); ++slot)
        {
            const bool compact = slot == 0 || slot == 1 || slot == 7;
            const auto texture = Texture(pixels[slot], compact ? Width / 2 : Width, compact ? Height / 2 : Height,
                                         D3D11_BIND_SHADER_RESOURCE);
            Require(device->CreateShaderResourceView(texture.Get(), nullptr, &views[slot]));
            bound[slot] = views[slot].Get();
        }
        const auto target = Texture({}, Width, Height, D3D11_BIND_UNORDERED_ACCESS);
        const auto keep = Texture({}, Width, Height, D3D11_BIND_UNORDERED_ACCESS);
        ComPtr<ID3D11UnorderedAccessView> targetView, keepView;
        Require(device->CreateUnorderedAccessView(target.Get(), nullptr, &targetView));
        Require(device->CreateUnorderedAccessView(keep.Get(), nullptr, &keepView));
        ID3D11UnorderedAccessView* writes[] { targetView.Get(), keepView.Get() };
        DlssNrConstants settings {};
        settings.Mode = DlssNrMode_LightCompose;
        settings.Width = settings.GuideWidth = Width;
        settings.Height = settings.GuideHeight = Height;
        settings.MvScaleX = settings.MvScaleY = 1.0f;
        settings.sceneDepth = {0, 0, Width, Height, 0, 0, 1, depthLimit};
        settings.OriginalIsGameColour = 1;
        settings.ColourStrength = colourLimit;
        settings.SceneMotionTolerance = motionLimit;
        settings.LookStrength = 1.0f;
        settings.LayerLookFlags = flags;
        const D3D11_BUFFER_DESC cb { (sizeof(settings) + 15u) & ~15u, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0 };
        std::array<std::byte, (sizeof(settings) + 15u) & ~15u> packed {};
        std::memcpy(packed.data(), &settings, sizeof(settings));
        const D3D11_SUBRESOURCE_DATA data { packed.data(), 0, 0 };
        ComPtr<ID3D11Buffer> parameters;
        Require(device->CreateBuffer(&cb, &data, &parameters));
        context->CSSetShader(shader.Get(), nullptr, 0);
        context->CSSetConstantBuffers(0, 1, parameters.GetAddressOf());
        context->CSSetShaderResources(0, static_cast<UINT>(bound.size()), bound.data());
        context->CSSetUnorderedAccessViews(0, 2, writes, nullptr);
        context->Dispatch(Width / 8, Height / 8, 1);
        context->ClearState();
        D3D11_TEXTURE2D_DESC staging;
        target->GetDesc(&staging);
        staging.BindFlags = 0;
        staging.Usage = D3D11_USAGE_STAGING;
        staging.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> readback;
        Require(device->CreateTexture2D(&staging, nullptr, &readback));
        context->CopyResource(readback.Get(), target.Get());
        D3D11_MAPPED_SUBRESOURCE mapped;
        Require(context->Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped));
        const auto* row = static_cast<const std::byte*>(mapped.pData) + ProbeY * mapped.RowPitch;
        Pixel result {};
        std::memcpy(result.data(), row + ProbeX * sizeof(Pixel), sizeof(Pixel));
        context->Unmap(readback.Get(), 0);
        if (greenSurface && (std::abs(result[0] - result[1] * red) > 1e-6f ||
            std::abs(result[2] - result[1] * blue) > 1e-6f || result[3] != 1.f))
            throw std::runtime_error("scene correction changed the green surface chroma or alpha");
        return std::log2(result[1] / currentNr);
    }
};

struct SceneCase
{
    const char* name;
    float depth, appearance, motion, common;
    bool foliage = false;
    float currentDepth = .5f;
};
}

int wmain(int argc, wchar_t** argv)
{
    if (argc != 2 && argc != 3) return 2;
    try
    {
        const bool exact = argc == 3 && std::wstring_view(argv[2]) == L"verify-exact";
        const bool verify = argc == 3;
        Fixture warp(argv[1], exact);
        const SceneCase cases[] {
            {"same-surface", .5f, 0, 0, 0}, {"reflection-low", .5f, .035f, 0, 0},
            {"reflection-high", .5f, .09f, 0, 0}, {"newly-exposed-floor", .7f, 0, 0, 0},
            {"silhouette-motion", .507f, 0, 8, 0}, {"camera-turn-motion", .5f, 0, 8, -8},
            {"foliage-spatial", .75f, 0, 0, 0, true},
            {"endpoint-current", .5f, 0, 0, 0, false, 0}, {"endpoint-previous", -3.0f, 0, 0, 0}
        };
        constexpr unsigned SafeVisibility = 8192;
        bool passed = true;
        for (const auto& scene : cases)
        {
            const bool endpoint = scene.currentDepth == 0 || scene.depth == -3;
            if (endpoint && !exact) continue;
            const auto sample = [&](float colour, float motion, float depth, unsigned flags) {
                return warp.Run(scene.depth, scene.appearance, scene.motion, scene.common, colour, motion, depth,
                                flags, scene.foliage, scene.currentDepth);
            };
            const float current = sample(.161f, 64.19f, .346f, 0);
            const float accepted = sample(.19f, 34.17f, .4f, 0);
            const float guarded = sample(.161f, 64.19f, .346f, SafeVisibility);
            const float guardedAccepted = sample(.19f, 34.17f, .4f, SafeVisibility);
            std::printf("%s %.6f %.6f %.6f %.6f\n", scene.name, current, accepted, guarded, guardedAccepted);
            if (verify)
            {
                const bool alwaysFresh = endpoint || (!scene.foliage && scene.depth > .6f);
                const bool freshRequired = alwaysFresh || scene.appearance > .065f || (scene.motion != 0 && scene.common == 0);
                passed = passed && std::isfinite(guarded) && std::isfinite(guardedAccepted) &&
                         (alwaysFresh ? std::abs(current) < 1e-6f && std::abs(accepted) < 1e-6f
                                      : current > .15f && accepted > .15f) &&
                         (freshRequired ? std::abs(guarded) < 1e-6f && std::abs(guardedAccepted) < 1e-6f
                                        : std::abs(guarded - current) < 1e-6f && std::abs(guardedAccepted - accepted) < 1e-6f);
            }
        }
        const auto motionTexture = [&](float edit, unsigned flags, bool moving) {
            return warp.Run(.5f, 0.f, moving ? 8.f : 0.f, moving ? -8.f : 0.f,
                            .161f, 64.19f, .346f, flags, false, .5f, edit, moving, true);
        };
        const float movingLow = motionTexture(0.f, 0, true);
        const float movingHigh = motionTexture(.75f, 0, true);
        const float guardedMovingLow = motionTexture(0.f, SafeVisibility, true);
        const float guardedMovingHigh = motionTexture(.75f, SafeVisibility, true);
        const float still = motionTexture(.75f, 0, false);
        const float guardedStill = motionTexture(.75f, SafeVisibility, false);
        std::printf("moving-texture ordinary=(%.6f,%.6f) genshin=(%.6f,%.6f) still=(%.6f,%.6f)\n",
                    movingLow, movingHigh, guardedMovingLow, guardedMovingHigh, still, guardedStill);
        if (verify && !exact)
        {
            passed = passed && movingHigh - movingLow > .25f && still > .25f &&
                     std::abs(guardedMovingLow - .2f) < 1e-5f && std::abs(guardedMovingHigh - .2f) < 1e-5f &&
                     std::abs(guardedStill - still) < 1e-5f;
        }
        return passed ? 0 : 1;
    }
    catch (const std::exception& failure)
    {
        std::fprintf(stderr, "%s\n", failure.what());
        return 1;
    }
}
