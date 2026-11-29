#define NOMINMAX
#include <d3d11.h>
#include <d3dcompiler.h>
#include <DirectXPackedVector.h>
#include <wrl/client.h>
#pragma warning(push)
#pragma warning(disable : 4324)
#include <shaders/dlssnr/DlssNr_DetailReuseConstants.h>
#pragma warning(pop)
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

namespace
{
using Microsoft::WRL::ComPtr;
using Pixel = std::array<float, 4>;
using HalfPixel = std::array<DirectX::PackedVector::HALF, 4>;
using BytePixel = std::array<uint8_t, 4>;
constexpr unsigned width = 86, height = 10, centerX = 43, centerY = 5;
constexpr float halfTolerance = .0015f;
constexpr float sourceDelta = .048f;
constexpr std::array diagnosticViews{1u, 6u, 7u};
using Image = std::vector<Pixel>;

unsigned checks = 0, failures = 0;

void Check(bool ok, const char* message)
{
    ++checks;
    if (!ok)
    {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", message);
    }
}

void Require(HRESULT result)
{
    if (FAILED(result))
    {
        std::fprintf(stderr, "WARP failure 0x%08lx\n", static_cast<unsigned long>(result));
        throw std::runtime_error("WARP setup or dispatch failed");
    }
}

Image Fill(Pixel value)
{
    return Image(width * height, value);
}

const Pixel& At(const Image& image, unsigned column = centerX, unsigned row = centerY)
{
    return image[row * width + column];
}

bool Close(const Pixel& first, const Pixel& second, float tolerance = halfTolerance)
{
    for (unsigned channel = 0; channel < first.size(); ++channel)
        if (!(std::abs(first[channel] - second[channel]) <= tolerance)) return false;
    return true;
}

struct Output
{
    Image colour, history;
    std::array<Image, diagnosticViews.size()> diagnostic;
};

class Fixture
{
    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11DeviceContext> context_;
    ComPtr<ID3D11ComputeShader> shader_, inspector_;

    ComPtr<ID3D11ComputeShader> Compile(const wchar_t* source, const char* entry, const D3D_SHADER_MACRO* defines = nullptr)
    {
        ComPtr<ID3DBlob> code, errors;
        const auto compiled = D3DCompileFromFile(source, defines, D3D_COMPILE_STANDARD_FILE_INCLUDE,
            entry, "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
        if (errors) std::fwrite(errors->GetBufferPointer(), 1, errors->GetBufferSize(), stderr);
        Require(compiled);
        ComPtr<ID3D11ComputeShader> shader;
        Require(device_->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader));
        return shader;
    }

    ComPtr<ID3D11Texture2D> Texture(const Image& image, unsigned textureWidth, unsigned textureHeight,
                                  DXGI_FORMAT format, UINT binding)
    {
        D3D11_TEXTURE2D_DESC desc{textureWidth, textureHeight, 1, 1, format, {1, 0},
                                 D3D11_USAGE_DEFAULT, binding, 0, 0};
        D3D11_SUBRESOURCE_DATA input{image.data(), textureWidth * static_cast<UINT>(sizeof(Pixel)), 0};
        std::array<HalfPixel, width * height> half{};
        std::array<BytePixel, width * height> bytes{};
        if (format == DXGI_FORMAT_R16G16B16A16_FLOAT)
        {
            for (unsigned index = 0; index < textureWidth * textureHeight; ++index)
                DirectX::PackedVector::XMConvertFloatToHalfStream(half[index].data(), sizeof(HalfPixel::value_type),
                    image[index].data(), sizeof(float), image[index].size());
            input = {half.data(), textureWidth * static_cast<UINT>(sizeof(HalfPixel)), 0};
        }
        else if (format == DXGI_FORMAT_R8G8B8A8_UNORM)
        {
            for (unsigned index = 0; index < textureWidth * textureHeight; ++index)
                for (unsigned channel = 0; channel < bytes[index].size(); ++channel)
                    bytes[index][channel] = static_cast<uint8_t>(std::lround(255.0f * std::clamp(image[index][channel], 0.0f, 1.0f)));
            input = {bytes.data(), textureWidth * static_cast<UINT>(sizeof(BytePixel)), 0};
        }
        ComPtr<ID3D11Texture2D> texture;
        Require(device_->CreateTexture2D(&desc, &input, &texture));
        return texture;
    }

    Image Read(ID3D11Texture2D* texture)
    {
        D3D11_TEXTURE2D_DESC desc;
        texture->GetDesc(&desc);
        desc.BindFlags = 0;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> staging;
        Require(device_->CreateTexture2D(&desc, nullptr, &staging));
        context_->CopyResource(staging.Get(), texture);
        D3D11_MAPPED_SUBRESOURCE mapped;
        Require(context_->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped));
        Image output(width * height);
        for (unsigned row = 0; row < height; ++row)
        {
            const auto* scanline = static_cast<const std::byte*>(mapped.pData) + row * mapped.RowPitch;
            auto* pixels = output.data() + row * width;
            if (desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT)
            {
                for (unsigned column = 0; column < width; ++column)
                {
                    HalfPixel value;
                    std::memcpy(value.data(), scanline + column * sizeof(value), sizeof(value));
                    DirectX::PackedVector::XMConvertHalfToFloatStream(pixels[column].data(), sizeof(float),
                        value.data(), sizeof(HalfPixel::value_type), value.size());
                }
            }
            else if (desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM)
            {
                for (unsigned column = 0; column < width; ++column)
                {
                    BytePixel value;
                    std::memcpy(value.data(), scanline + column * sizeof(value), sizeof(value));
                    for (unsigned channel = 0; channel < value.size(); ++channel)
                        pixels[column][channel] = static_cast<float>(value[channel]) / 255.0f;
                }
            }
            else std::memcpy(pixels, scanline, width * sizeof(Pixel));
        }
        context_->Unmap(staging.Get(), 0);
        return output;
    }

  public:
    explicit Fixture(const wchar_t* source, bool inspect)
    {
        Require(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                  &device_, nullptr, &context_));
        shader_ = Compile(source, "CSMain");
        const D3D_SHADER_MACRO inspectionDefine[]{{"FINISHED_RESIDUAL_INSPECT", "1"}, {nullptr, nullptr}};
        if (inspect) inspector_ = Compile(source, "CSInspect", inspectionDefine);
    }

    Output Run(const Image& before, const Image& fresh, const Image& previous, const Image& motion,
               const Image& distrust, bool hasHistory, bool fp16 = false, float strength = .85f,
               bool typedSdr = false, float delta = .016f, const Image* previousRaw = nullptr,
               float spatial = .65f, float response = .8f, float stabilitySeconds = .1f, bool linearFloat = true,
               bool inspect = false)
    {
        constexpr auto floatFormat = DXGI_FORMAT_R32G32B32A32_FLOAT;
        constexpr auto halfFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
        const auto colourFormat = fp16 ? halfFormat : typedSdr ? DXGI_FORMAT_R8G8B8A8_UNORM : floatFormat;
        const Image* inputs[]{&before, &fresh, &previous, &motion, &distrust, previousRaw ? previousRaw : &before};
        const DXGI_FORMAT formats[]{colourFormat, colourFormat, halfFormat, halfFormat, halfFormat, colourFormat};
        std::array<ComPtr<ID3D11ShaderResourceView>, std::size(inputs)> views;
        std::array<ID3D11ShaderResourceView*, std::size(inputs)> reads{};
        for (unsigned slot = 0; slot < views.size(); ++slot)
        {
            const bool halfExtent = slot == 4;
            const auto texture = Texture(*inputs[slot], halfExtent ? width / 2 : width, halfExtent ? height / 2 : height,
                                         formats[slot], D3D11_BIND_SHADER_RESOURCE);
            Require(device_->CreateShaderResourceView(texture.Get(), nullptr, &views[slot]));
            reads[slot] = views[slot].Get();
        }
        const auto untouched = Fill({.8125f, .8125f, .8125f, .8125f});
        const auto target = Texture(untouched, width, height, colourFormat, D3D11_BIND_UNORDERED_ACCESS);
        const auto history = Texture(untouched, width, height, halfFormat, D3D11_BIND_UNORDERED_ACCESS);
        ComPtr<ID3D11UnorderedAccessView> targetView, historyView;
        Require(device_->CreateUnorderedAccessView(target.Get(), nullptr, &targetView));
        Require(device_->CreateUnorderedAccessView(history.Get(), nullptr, &historyView));
        ID3D11UnorderedAccessView* writes[]{targetView.Get(), historyView.Get()};
        DlssNrDetailReuseConstants constants{};
        constants.Mode = 101;
        constants.WorkWidth = width;
        constants.WorkHeight = height;
        constants.ClipGamma = .12f;
        constants.MotionReject = .3f;
        constants.DebugView = inspect ? diagnosticViews.front() : 0u;
        constants.SceneColourContract = fp16 ? (linearFloat ? 3u : 2u) : 0u;
        constants.FeedbackDeltaSeconds = delta;
        constants.FeedbackStrength = strength;
        constants.FeedbackHistoryValid = hasHistory ? 1u : 0u;
        constants.FeedbackStabilitySeconds = stabilitySeconds;
        constants.ReconstructionStrength = strength;
        constants.ReconstructionSpatial = spatial;
        constants.ReconstructionResponse = response;
        const D3D11_BUFFER_DESC bufferDesc{sizeof(constants), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
        const D3D11_SUBRESOURCE_DATA data{&constants, 0, 0};
        ComPtr<ID3D11Buffer> parameters;
        Require(device_->CreateBuffer(&bufferDesc, &data, &parameters));
        context_->CSSetShader(shader_.Get(), nullptr, 0);
        context_->CSSetConstantBuffers(0, 1, parameters.GetAddressOf());
        context_->CSSetShaderResources(0, static_cast<UINT>(reads.size()), reads.data());
        context_->CSSetUnorderedAccessViews(0, 2, writes, nullptr);
        context_->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
        std::array<ComPtr<ID3D11Texture2D>, diagnosticViews.size()> diagnostic;
        if (inspect)
        {
            context_->CSSetShader(inspector_.Get(), nullptr, 0);
            for (unsigned index = 0; index < diagnostic.size(); ++index)
            {
                diagnostic[index] = Texture(untouched, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_UNORDERED_ACCESS);
                ComPtr<ID3D11UnorderedAccessView> view;
                Require(device_->CreateUnorderedAccessView(diagnostic[index].Get(), nullptr, &view));
                constants.DebugView = diagnosticViews[index];
                context_->UpdateSubresource(parameters.Get(), 0, nullptr, &constants, 0, 0);
                context_->CSSetUnorderedAccessViews(0, 1, view.GetAddressOf(), nullptr);
                context_->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
            }
        }
        context_->ClearState();
        Output result{Read(target.Get()), Read(history.Get()), {}};
        for (unsigned index = 0; inspect && index < diagnostic.size(); ++index)
            result.diagnostic[index] = Read(diagnostic[index].Get());
        return result;
    }

    Output RunSdr(const Image& before, const Image& fresh, const Image& previous, const Image& previousRaw,
                  const Image& motion, bool hasHistory)
    {
        return Run(before, fresh, previous, motion, Fill({0, 0, 0, 0}), hasHistory, false, .85f, true,
                   sourceDelta, &previousRaw, .45f, .75f);
    }
};

Pixel Codes(int red, int green, int blue, int alpha = 255)
{
    return {static_cast<float>(red) / 255.f, static_cast<float>(green) / 255.f,
            static_cast<float>(blue) / 255.f, static_cast<float>(alpha) / 255.f};
}

int Code(float value)
{
    return static_cast<int>(std::lround(value * 255.f));
}

constexpr unsigned frameCount = 16, warmupFrames = 4;
using Sequence = std::array<Image, frameCount>;

Sequence VerifySequence(Fixture& fixture, bool textured, int speed, const Sequence* stillReference = nullptr)
{
    const auto invalid = Fill({0, 0, 0, -1});
    constexpr std::array offsets{0, 1, 2, 1, 0, -1, -2, -1};
    constexpr int center = static_cast<int>(centerX);
    Sequence resolved;
    Image previousRaw, previousEdit;
    int previousOffset = 0;
    unsigned count = 0;
    int largestMismatch = 0, alphaMismatches = 0;
    double squaredFresh = 0, squaredResolved = 0, wrongLocationError = 0;
    std::array<double, 3> freshDC{}, resolvedDC{};
    for (unsigned frame = 0; frame < frameCount; ++frame)
    {
        const int offset = speed * offsets[frame % offsets.size()];
        const int wave = frame % 2 == 0 ? -4 : 4;
        auto raw = Fill({});
        auto fresh = raw;
        auto ideal = raw;
        for (unsigned row = 0; row < height; ++row)
            for (unsigned column = 0; column < width; ++column)
            {
                const int world = static_cast<int>(column) - offset;
                const int stripe = textured ? (3 * (world + 64) + 2 * static_cast<int>(row)) % 7 : 0;
                const int red = 65 + 23 * stripe, green = 157 - 12 * stripe, blue = 51 + 9 * stripe;
                const int alpha = 21 + 9 * stripe + 3 * static_cast<int>(frame);
                const int redEdit = textured ? 7 + 2 * stripe : 0;
                const int greenEdit = textured ? -8 - 3 * stripe : 0;
                const int blueEdit = textured ? 7 + 3 * stripe : 0;
                const auto index = row * width + column;
                raw[index] = Codes(red, green, blue);
                ideal[index] = Codes(red + redEdit, green + greenEdit, blue + blueEdit, alpha);
                fresh[index] = Codes(red + redEdit + wave, green + greenEdit - wave, blue + blueEdit + wave, alpha);
            }
        const auto motion = Fill({static_cast<float>(previousOffset - offset), 0, 0, 0});
        const auto result = fixture.RunSdr(raw, fresh, frame ? previousEdit : invalid, frame ? previousRaw : raw,
                                          motion, frame != 0);
        Image wrongLocation;
        if (stillReference && frame >= warmupFrames)
            wrongLocation = fixture.RunSdr(raw, fresh, previousEdit, previousRaw, Fill({}), true).colour;
        for (unsigned row = 3; frame >= warmupFrames && row < 7; ++row)
            for (int world = center - 5; world <= center + 5; ++world)
            {
                const auto column = static_cast<unsigned>(world + offset);
                const auto stationaryColumn = static_cast<unsigned>(world);
                alphaMismatches += Code(At(result.colour, column, row)[3]) != Code(At(fresh, column, row)[3]);
                for (unsigned channel = 0; channel < 3; ++channel)
                {
                    const int reference = Code(At(ideal, column, row)[channel]);
                    const int rawError = Code(At(fresh, column, row)[channel]) - reference;
                    const int resolvedError = Code(At(result.colour, column, row)[channel]) - reference;
                    freshDC[channel] += rawError;
                    resolvedDC[channel] += resolvedError;
                    squaredFresh += rawError * rawError;
                    squaredResolved += resolvedError * resolvedError;
                    if (stillReference)
                    {
                        const int expected = Code(At((*stillReference)[frame], stationaryColumn, row)[channel]);
                        largestMismatch = std::max(largestMismatch, std::abs(resolvedError + reference - expected));
                        wrongLocationError += std::abs(Code(At(wrongLocation, column, row)[channel]) - expected);
                    }
                }
                ++count;
            }
        resolved[frame] = result.colour;
        previousEdit = result.history;
        previousRaw = std::move(raw);
        previousOffset = offset;
    }
    const double freshRms = std::sqrt(squaredFresh / (3 * count));
    const double resolvedRms = std::sqrt(squaredResolved / (3 * count));
    const auto maxDC = [count](const auto& dc) {
        return std::max({std::abs(dc[0]), std::abs(dc[1]), std::abs(dc[2])}) / count;
    };
    const double wrongLocationMean = wrongLocationError / (3 * count);
    std::printf("48ms RGBA8 %-8s %2dpx: frames=%u warmup=%u pixels=%u RMS=%.3f -> %.3f LSB (%+.1f%%), "
                "max |DC|=%.3f -> %.3f LSB, matched motion max=%d LSB, zeroed motion mean=%.3f LSB, alpha errors=%d\n",
                textured ? "textured" : "flat", speed, frameCount, warmupFrames, count, freshRms, resolvedRms,
                100.0 * (resolvedRms / freshRms - 1.0), maxDC(freshDC), maxDC(resolvedDC), largestMismatch,
                wrongLocationMean, alphaMismatches);
    Check(resolvedRms <= .65 * freshRms, "48ms quantized sequence must reduce edit RMS by at least 35%");
    Check(maxDC(resolvedDC) <= 1.0, "stabilization must retain the signed colour edit DC (within one RGBA8 code)");
    Check(alphaMismatches == 0, "temporal correction must preserve each frame's quantized alpha");
    if (stillReference)
    {
        Check(largestMismatch <= 1, "translated texture must match the static reference at motion-compensated coordinates");
        Check(wrongLocationMean >= .75, "wrong position sampling must be distinguishable from actual motion compensation");
    }
    return resolved;
}

void VerifyRecurrence(Fixture& fixture)
{
    const auto raw = Fill(Codes(116, 128, 139));
    const auto mean = Fill(Codes(135, 106, 165, 161));
    const auto pulse = Fill(Codes(147, 94, 177, 73));
    const auto still = Fill({});
    const auto invalid = Fill({0, 0, 0, -1});
    const auto seed = fixture.RunSdr(raw, pulse, invalid, raw, still, false);
    const auto firstAfterPulse = fixture.RunSdr(raw, mean, seed.history, raw, still, true);
    const auto secondAfterPulse = fixture.RunSdr(raw, mean, firstAfterPulse.history, raw, still, true);
    const auto currentOnly = fixture.RunSdr(raw, mean, invalid, raw, still, false);
    const auto twoFrameFir = fixture.RunSdr(raw, mean, currentOnly.history, raw, still, true);
    const int meanRed = Code(At(mean)[0]);
    const int tail = Code(At(secondAfterPulse.colour)[0]) - meanRed;
    const auto filteredEdit = At(firstAfterPulse.history)[0];
    const auto seedEdit = At(currentOnly.history)[0];
    std::printf("48ms RGBA8 pulse: fresh=%d, filtered seed=%d, frame+1=%d (edit delta=%.3f LSB), "
                "frame+2 recursive=%d two-frame=%d\n", meanRed, Code(At(seed.colour)[0]),
                Code(At(firstAfterPulse.colour)[0]), (filteredEdit - seedEdit) * 255.f,
                Code(At(secondAfterPulse.colour)[0]), Code(At(twoFrameFir.colour)[0]));
    Check(filteredEdit > seedEdit + .5f / 255.f, "previous corrected edit, not just the fresh edit, must be carried forward");
    Check(tail >= 1 && Code(At(twoFrameFir.colour)[0]) == meanRed,
          "true multi-frame history must outlive the immediately previous fresh edit in RGBA8");
    Check(At(secondAfterPulse.colour)[3] == At(twoFrameFir.colour)[3], "pulse history never filters alpha");
}

void VerifyCadence(Fixture& fixture)
{
    const auto raw = Fill(Codes(74, 121, 163));
    const auto prior = Fill(Codes(91, 111, 183, 64));
    const auto fresh = Fill(Codes(96, 118, 171, 159));
    const auto invalid = Fill({0, 0, 0, -1});
    const auto still = Fill({});
    const auto seed = fixture.RunSdr(raw, prior, invalid, raw, still, false);
    constexpr std::array deltas{.024f, .048f, .072f, .095f};
    Pixel previousAnswer = At(prior);
    bool monotonic = true, stable = true;
    std::array<int, deltas.size()> blueCodes{};
    for (unsigned index = 0; index < deltas.size(); ++index)
    {
        const auto answer = fixture.Run(raw, fresh, seed.history, still, still, true, false, .85f, true,
                                        deltas[index], &raw, .45f, .75f);
        const auto steady = fixture.Run(raw, prior, seed.history, still, still, true, false, .85f, true,
                                        deltas[index], &raw, .45f, .75f);
        const auto pixel = At(answer.colour);
        blueCodes[index] = Code(pixel[2]);
        monotonic &= pixel[0] >= previousAnswer[0] && pixel[0] <= At(fresh)[0] &&
                     pixel[1] >= previousAnswer[1] && pixel[1] <= At(fresh)[1] &&
                     pixel[2] <= previousAnswer[2] && pixel[2] >= At(fresh)[2] && pixel[3] == At(fresh)[3];
        stable &= steady.colour == prior;
        previousAnswer = pixel;
    }
    std::printf("RGBA8 nonalternating colour step: fresh blue=%d, 24/48/72/95ms blue=%d/%d/%d/%d, steady edit=%s\n",
                Code(At(fresh)[2]), blueCodes[0], blueCodes[1], blueCodes[2], blueCodes[3], stable ? "exact" : "changed");
    Check(monotonic && blueCodes.front() > blueCodes.back() && blueCodes.back() > Code(At(fresh)[2]),
          "a single colour step must respond monotonically and retain less history at longer safe frame gaps");
    Check(stable, "a steady nonneutral colour grade must remain exactly unchanged across frame intervals");
}

void VerifyAppearance(Fixture& fixture)
{
    const auto previousRaw = Fill(Codes(107, 115, 76));
    const auto previousFresh = Fill(Codes(114, 106, 87, 73));
    const auto invalid = Fill({0, 0, 0, -1});
    const auto still = Fill({});
    const auto seed = fixture.RunSdr(previousRaw, previousFresh, invalid, previousRaw, still, false);
    const auto cutRaw = Fill(Codes(174, 95, 76));
    const auto cutFresh = Fill(Codes(189, 78, 95, 178));
    const auto reset = fixture.RunSdr(cutRaw, cutFresh, seed.history, previousRaw, still, false);
    const auto unmarked = fixture.RunSdr(cutRaw, cutFresh, seed.history, previousRaw, still, true);
    const float lumaDelta = (67.f * .2126f - 20.f * .7152f) / 255.f;
    std::printf("48ms RGBA8 equal-luma cut: luma delta=%.6f, fresh=%d feedback=%d\n", lumaDelta,
                Code(At(reset.colour)[0]), Code(At(unmarked.colour)[0]));
    Check(reset.colour == cutFresh, "camera cut/reset must immediately display only the fresh output");
    Check(unmarked.colour == reset.colour && unmarked.history == reset.history,
          "equal-luminance unrelated colours must display and seed the fresh edit on an unmarked cut");

    auto raw = previousRaw;
    auto fresh = Fill(Codes(122, 98, 95, 178));
    constexpr unsigned hudWidth = 5;
    for (unsigned row = 2; row < height - 2; ++row)
        for (unsigned column = centerX; column < centerX + hudWidth; ++column)
        {
            raw[row * width + column] = At(cutRaw);
            fresh[row * width + column] = At(cutFresh);
        }
    const auto motion = Fill({-8, 0, 0, 0});
    const auto freshOnly = fixture.RunSdr(raw, fresh, seed.history, previousRaw, motion, false);
    const auto projected = fixture.RunSdr(raw, fresh, seed.history, previousRaw, motion, true);
    bool freshOnReveal = true;
    for (unsigned row = 0; row < height; ++row)
        for (unsigned column = 0; column < width; ++column)
            if (column < 8 || (column >= centerX && column < centerX + hudWidth && row >= 2 && row < height - 2))
                freshOnReveal &= At(projected.colour, column, row) == At(freshOnly.colour, column, row) &&
                    At(projected.history, column, row) == At(freshOnly.history, column, row);
    std::printf("48ms RGBA8 reveal: HUD/edge fresh=%s, tracked neighbour %d -> %d\n", freshOnReveal ? "yes" : "no",
                Code(At(freshOnly.colour, centerX - 1)[0]), Code(At(projected.colour, centerX - 1)[0]));
    Check(freshOnReveal, "newly revealed HUD and offscreen strip must display and seed only fresh edits");
    Check(Code(At(projected.colour, centerX - 1)[0]) < Code(At(freshOnly.colour, centerX - 1)[0]),
          "valid tracked background beside a revealed HUD cannot be rejected with the HUD");
}

void VerifyTypedRange(Fixture& fixture)
{
    const auto invalid = Fill({0, 0, 0, -1});
    const auto still = Fill({});
    const auto previousSdrRaw = Fill(Codes(228, 24, 112));
    const auto previousSdrFresh = Fill(Codes(255, 0, 125, 81));
    const auto sdrRaw = Fill(Codes(240, 12, 112));
    const auto sdrFresh = Fill(Codes(254, 1, 130, 174));
    const auto sdrSeed = fixture.RunSdr(previousSdrRaw, previousSdrFresh, invalid, previousSdrRaw, still, false);
    const auto sdrControl = fixture.RunSdr(sdrRaw, sdrFresh, invalid, sdrRaw, still, false);
    const auto sdrResolved = fixture.RunSdr(sdrRaw, sdrFresh, sdrSeed.history, previousSdrRaw, still, true);
    const auto interior = fixture.RunSdr(sdrRaw, Fill(Codes(250, 5, 130, 81)), invalid, sdrRaw, still, false);
    const auto endpoint = fixture.RunSdr(sdrRaw, Fill(Codes(255, 0, 126, 174)), interior.history, sdrRaw, still, true);
    std::printf("RGBA8 typed range: fresh=(%d %d %d %d), resolved=(%d %d %d %d), valid endpoint -> (%d %d %d %d)\n",
                Code(At(sdrControl.colour)[0]), Code(At(sdrControl.colour)[1]), Code(At(sdrControl.colour)[2]),
                Code(At(sdrControl.colour)[3]), Code(At(sdrResolved.colour)[0]), Code(At(sdrResolved.colour)[1]),
                Code(At(sdrResolved.colour)[2]), Code(At(sdrResolved.colour)[3]), Code(At(endpoint.colour)[0]),
                Code(At(endpoint.colour)[1]), Code(At(endpoint.colour)[2]), Code(At(endpoint.colour)[3]));
    Check(sdrSeed.colour == previousSdrFresh && sdrResolved.colour == sdrControl.colour &&
          sdrResolved.history == sdrControl.history,
          "an overflowing UNORM correction must display all fresh colour and alpha and seed the fresh signed edit");
    Check(Code(At(endpoint.colour)[0]) < 255 && Code(At(endpoint.colour)[1]) > 0 &&
          Code(At(endpoint.colour)[3]) == 174, "a representable correction may move inward from exact UNORM endpoints");

    const auto runHalf = [&](const Image& raw, const Image& fresh, const Image& edit, const Image& olderRaw,
                             bool hasHistory, bool linear) {
        return fixture.Run(raw, fresh, edit, still, still, hasHistory, true, .85f, false,
                           sourceDelta, &olderRaw, .45f, .75f, .1f, linear);
    };
    const auto previousLinearRaw = Fill({64000, -64000, 1.25f, 1});
    const auto previousHalfFresh = Fill({65504, -65504, 1.75f, .25f});
    const auto linearRaw = Fill({64992, -64992, 1.25f, 1});
    const auto linearFresh = Fill({65472, -65472, 2.0f, .625f});
    const auto linearSeed = runHalf(previousLinearRaw, previousHalfFresh, invalid, previousLinearRaw, false, true);
    const auto linearControl = runHalf(linearRaw, linearFresh, invalid, linearRaw, false, true);
    const auto linearResolved = runHalf(linearRaw, linearFresh, linearSeed.history, previousLinearRaw, true, true);
    std::printf("linear FP16 typed range: seed=(%g %g) fresh=(%g %g %g %g), resolved=(%g %g %g %g)\n",
                At(linearSeed.history)[0], At(linearSeed.history)[1], At(linearControl.colour)[0],
                At(linearControl.colour)[1], At(linearControl.colour)[2], At(linearControl.colour)[3],
                At(linearResolved.colour)[0], At(linearResolved.colour)[1], At(linearResolved.colour)[2],
                At(linearResolved.colour)[3]);
    Check(linearSeed.colour == previousHalfFresh && linearResolved.colour == linearControl.colour &&
          linearResolved.history == linearControl.history && At(linearControl.history) == Pixel{480, -480, .75f, 1},
          "linear FP16 overflow must revert to fresh signed RGBA and record only the fresh signed edit");

    const auto previousGammaRaw = Fill({0, 0, 1.25f, 1});
    const auto gammaRaw = Fill({.0625f, -.0625f, 1.25f, 1});
    const auto gammaFresh = Fill({65504, -65504, 2.0f, .625f});
    const auto gammaSeed = runHalf(previousGammaRaw, previousHalfFresh, invalid, previousGammaRaw, false, false);
    const auto gammaControl = runHalf(gammaRaw, gammaFresh, invalid, gammaRaw, false, false);
    const auto gammaResolved = runHalf(gammaRaw, gammaFresh, gammaSeed.history, previousGammaRaw, true, false);
    Check(gammaSeed.colour == previousHalfFresh && gammaResolved.colour == gammaControl.colour &&
          gammaResolved.history == gammaControl.history,
          "gamma FP16 must also reject a correction beyond either signed finite endpoint before UAV rounding");
    const auto nominalGammaFresh = Fill({1.5f, -.625f, 2.25f, .625f});
    const auto nominalGammaSeed = runHalf(gammaRaw, Fill({1.25f, -.75f, 2.0f, .25f}), invalid, gammaRaw, false, false);
    const auto nominalGamma = runHalf(gammaRaw, nominalGammaFresh, nominalGammaSeed.history, gammaRaw, true, false);
    const auto gamma = At(nominalGamma.colour);
    std::printf("gamma FP16 typed range: seed=(%g %g), endpoint rejected=%s (blue %g -> %g), "
                "valid extended range=(%g %g %g %g)\n", At(gammaSeed.history)[0], At(gammaSeed.history)[1],
                gammaResolved.colour == gammaControl.colour && gammaResolved.history == gammaControl.history ? "yes" : "no",
                At(gammaControl.colour)[2], At(gammaResolved.colour)[2], gamma[0], gamma[1], gamma[2], gamma[3]);
    Check(gamma[0] > 1.0f && gamma[0] < At(nominalGammaFresh)[0] && gamma[1] < 0 &&
          gamma[2] > 1 && gamma[3] == At(nominalGammaFresh)[3],
          "gamma-valued FP16 storage must accept signed and over-one colour rather than apply UNORM bounds");

    const auto unrepresentableEdit = runHalf(Fill({-65504, 65504, 1.25f, 1}), gammaFresh, invalid, gammaRaw, false, true);
    Check(unrepresentableEdit.colour == gammaFresh && unrepresentableEdit.history == invalid,
          "two valid finite FP16 pictures can have an unrepresentable edit: preserve fresh and invalidate history");
}

void VerifyDiagnostics(Fixture& fixture)
{
    constexpr Pixel noPrevious{.16f, .16f, .16f, 1.f};
    constexpr Pixel expired{.48f, .48f, .48f, 1.f};
    constexpr Pixel accepted{.1f, .86f, .23f, 1.f};
    constexpr Pixel colourMismatch{1.f, .08f, .78f, 1.f};
    constexpr unsigned boundsColumn = 2, motionColumn = 10, maskColumn = 18, rgbColumn = 26, isoLumaColumn = 34;
    constexpr unsigned invalidPreviousColumn = 42, neutralColumn = 50, subCodeColumn = 58, contributionColumn = 66;
    const auto raw = Fill(Codes(107, 115, 76));
    const auto seedFresh = Fill(Codes(113, 108, 85, 81));
    const auto invalid = Fill({0, 0, 0, -1});
    const auto still = Fill({});
    const auto run = [&](const Image& currentRaw, const Image& fresh, const Image& previous,
                         const Image& motion, const Image& mask, bool hasHistory, bool inspect, float delta = sourceDelta) {
        return fixture.Run(currentRaw, fresh, previous, motion, mask, hasHistory, false, .85f, true,
                           delta, &raw, .45f, .75f, .1f, true, inspect);
    };
    const auto seed = run(raw, seedFresh, invalid, still, still, false, true);
    Check(seed.colour == seedFresh && Close(At(seed.diagnostic[0], width - 1, height - 1), noPrevious, 1.f / 255.f) &&
          At(seed.diagnostic[1]) == Pixel{0, 0, 0, 1} && Close(At(seed.diagnostic[2]), noPrevious, 1.f / 255.f),
          "no-history seed shows fresh, with the no-previous reason and no effective contribution");
    const auto old = run(raw, seedFresh, seed.history, still, still, true, true, .11f);
    Check(old.colour == seedFresh && Close(At(old.diagnostic[0]), expired, 1.f / 255.f) &&
          At(old.diagnostic[1]) == Pixel{0, 0, 0, 1}, "expired history gets its own no-contribution reason");

    auto currentRaw = raw;
    auto fresh = Fill(Codes(121, 102, 95, 178));
    auto previous = seed.history;
    auto motion = still;
    auto mask = still;
    const auto indexAt = [](unsigned column) { return centerY * width + column; };
    const auto maskIndexAt = [](unsigned column) { return (centerY / 2) * (width / 2) + column / 2; };
    motion[indexAt(boundsColumn)][0] = -3.f;
    motion[indexAt(motionColumn)][0] = std::numeric_limits<float>::quiet_NaN();
    mask[maskIndexAt(maskColumn)][0] = 1.f;
    mask[maskIndexAt(subCodeColumn)][0] = .5f;
    currentRaw[indexAt(rgbColumn)] = Codes(39, 188, 155);
    fresh[indexAt(rgbColumn)] = Codes(46, 174, 170, 178);
    currentRaw[indexAt(isoLumaColumn)] = Codes(174, 95, 76);
    fresh[indexAt(isoLumaColumn)] = Codes(189, 78, 95, 178);
    previous[indexAt(invalidPreviousColumn)] = At(invalid);
    fresh[indexAt(neutralColumn)] = Codes(107, 115, 76, 178);
    fresh[indexAt(subCodeColumn)] = Codes(114, 108, 85, 178);

    const auto freshOnly = run(currentRaw, fresh, previous, motion, mask, false, false);
    const auto withoutInspector = run(currentRaw, fresh, previous, motion, mask, true, false);
    const auto mixed = run(currentRaw, fresh, previous, motion, mask, true, true);
    Check(mixed.colour == withoutInspector.colour && mixed.history == withoutInspector.history,
          "all three preview passes must leave the same-frame game colour and production history untouched");

    struct Probe { const char* label; unsigned column; Pixel reason; bool contributes; };
    const std::array probes{
        Probe{"offscreen", boundsColumn, {.0f, .72f, 1.f, 1.f}, false},
        Probe{"bad motion", motionColumn, {.13f, .32f, 1.f, 1.f}, false},
        Probe{"mask", maskColumn, {1.f, .08f, .08f, 1.f}, false},
        Probe{"RGB mismatch", rgbColumn, colourMismatch, false},
        Probe{"equal-luma chroma change", isoLumaColumn, colourMismatch, false},
        Probe{"invalid previous", invalidPreviousColumn, {.52f, .22f, .08f, 1.f}, false},
        Probe{"neutral", neutralColumn, {.0f, .06f, .24f, 1.f}, false},
        Probe{"blended below RGBA8 quantum", subCodeColumn, {1.f, 1.f, 1.f, 1.f}, false},
        Probe{"visible RGBA8 contribution", contributionColumn, accepted, true},
    };
    for (const auto& probe : probes)
    {
        const auto freshPixel = At(freshOnly.colour, probe.column);
        const auto shown = At(mixed.colour, probe.column);
        const auto reason = At(mixed.diagnostic[0], probe.column);
        const auto amount = At(mixed.diagnostic[1], probe.column);
        const auto participation = At(mixed.diagnostic[2], probe.column);
        int peakCode = 0;
        for (unsigned channel = 0; channel < 3; ++channel)
            peakCode = std::max(peakCode, std::abs(Code(shown[channel]) - Code(freshPixel[channel])));
        const int expectedAmount = std::min(255, peakCode * 16);
        std::printf("mode101 preview: %-29s pixel=%u reason=(%d,%d,%d) visible=%d LSB, amount=%d/%d, alpha=%d\n",
                    probe.label, probe.column, Code(reason[0]), Code(reason[1]), Code(reason[2]), peakCode,
                    Code(amount[0]), expectedAmount, Code(shown[3]));
        Check(Close(reason, probe.reason, 1.f / 255.f), probe.label);
        Check((peakCode != 0) == probe.contributes && shown[3] == freshPixel[3] &&
              Close(amount, Codes(expectedAmount, expectedAmount, expectedAmount), 1.f / 255.f) &&
              Close(participation, probe.contributes ? accepted : noPrevious, 1.f / 255.f),
              "contribution and participation views agree with the actual quantized displayed RGB delta, not blend weight");
        if (probe.column != subCodeColumn && !probe.contributes)
            Check(At(mixed.history, probe.column) == At(freshOnly.history, probe.column),
                  "rejected pixel writes only the freshly computed edit to recurrence");
    }
    Check(At(mixed.history, subCodeColumn)[0] < At(freshOnly.history, subCodeColumn)[0],
          "the below-one-code probe blended internal history but did not change any displayed channel");
}

void Verify(Fixture& fixture)
{
    const auto still = Fill({0, 0, 0, 0});
    const auto trusted = Fill({0, 0, 0, 0});
    const auto rejected = Fill({1, 0, 0, 0});
    const auto invalid = Fill({0, 0, 0, -1});
    auto base = Fill({.48f, .46f, .42f, 1});
    base[centerY * width + centerX] = {.51f, .49f, .45f, 1};
    auto first = base;
    auto next = base;
    for (unsigned index = 0; index < first.size(); ++index)
    {
        first[index][0] -= .025f; first[index][1] += .025f; first[index][2] += .025f; first[index][3] = .25f;
        next[index][0] -= .055f; next[index][1] += .055f; next[index][2] += .055f; next[index][3] = .625f;
    }
    const auto seed = fixture.Run(base, first, invalid, still, trusted, false);
    Check(Close(At(seed.colour), At(first), 1e-6f), "history-invalid seed must preserve current output exactly");
    Check(Close(At(seed.colour, width - 1, height - 1), At(first, width - 1, height - 1), 1e-6f),
          "partial last thread group must write its final pixel");
    const auto seedHistory = At(seed.history);
    Check(seedHistory[0] < 0 && seedHistory[1] > 0 && seedHistory[2] > 0 &&
          seedHistory[3] >= 0 && seedHistory[3] <= 1, "history stores signed edit and valid raw luma");

    const auto control = fixture.Run(base, next, seed.history, still, trusted, false);
    const auto stabilized = fixture.Run(base, next, seed.history, still, trusted, true);
    const auto firstGreen = At(first)[1], controlGreen = At(control.colour)[1], shownGreen = At(stabilized.colour)[1];
    std::printf("SDR trusted residual: previous=%g fresh-control=%g filtered=%g alpha=%g\n",
                firstGreen, controlGreen, shownGreen, At(stabilized.colour)[3]);
    Check(std::abs(shownGreen - firstGreen) + .0005f < std::abs(controlGreen - firstGreen) &&
          shownGreen >= firstGreen - halfTolerance, "trusted history reduces flicker without overshoot");
    Check(At(stabilized.colour)[3] == At(next)[3], "trusted feedback must preserve fresh display alpha");
    Check(At(stabilized.colour)[0] < At(base)[0] && At(stabilized.colour)[1] > At(base)[1],
          "trusted feedback retains signed channel edits");
    const auto shownEdge = shownGreen - At(stabilized.colour, centerX - 1, centerY)[1];
    const auto freshEdge = controlGreen - At(control.colour, centerX - 1, centerY)[1];
    Check(std::abs(shownEdge - freshEdge) < .006f, "feedback must not blur a current displayed colour edge");

    const auto neutral = fixture.Run(base, base, invalid, still, trusted, false);
    const auto neutralRepeat = fixture.Run(base, base, neutral.history, still, trusted, true);
    Check(Close(At(neutralRepeat.colour), At(base), 1e-6f), "neutral repeated frame must not invent an NR edit");
    const auto neutralAfterEdit = fixture.Run(base, base, seed.history, still, trusted, true);
    Check(Close(At(neutralAfterEdit.colour), At(base), 1e-6f), "old residual must not stain a neutral current frame");
    const auto disabled = fixture.Run(base, next, seed.history, still, trusted, true, false, 0.f);
    Check(Close(At(disabled.colour), At(control.colour), 1e-6f), "zero strength must reproduce the fresh control");
    const auto lowConfidence = fixture.Run(base, next, seed.history, still, rejected, true);
    Check(Close(At(lowConfidence.colour), At(control.colour), 1e-6f), "fully distrusted flow must reproduce the fresh control");
    auto neighbourDistrust = trusted;
    neighbourDistrust[(centerY / 2 + 1) * (width / 2) + centerX / 2 + 1][0] = 1.f;
    const auto nearDistrust = fixture.Run(base, next, seed.history, still, neighbourDistrust, true);
    Check(Close(At(nearDistrust.colour), At(control.colour), 1e-6f) &&
          At(nearDistrust.colour, centerX - 4)[1] < At(control.colour, centerX - 4)[1] - .0005f,
          "a single distrusted tap must veto its local flow footprint without rejecting a trusted neighbour");
    const auto unrelatedRaw = Fill({0, 0, 0, 1});
    const auto appearance = fixture.Run(base, next, Fill({-.025f, .025f, .025f, 1}), still, trusted, true,
                                        false, .85f, false, .016f, &unrelatedRaw);
    Check(Close(At(appearance.colour), At(control.colour), 1e-6f), "disocclusion with mismatched raw appearance must reject history");
    const auto invalidHistory = fixture.Run(base, next, invalid, still, trusted, true);
    Check(Close(At(invalidHistory.colour), At(control.colour), 1e-6f), "invalid history texel must reproduce the fresh control");
    const auto expiredHistory = fixture.Run(base, next, seed.history, still, trusted, true, false, .85f, false, .11f);
    Check(Close(At(expiredHistory.colour), At(control.colour), 1e-6f), "history outside stability time must not be borrowed");
    const auto defaultBoundary = fixture.Run(base, next, seed.history, still, trusted, true, false, .85f, false, .1f);
    const auto extendedWindow = fixture.Run(base, next, seed.history, still, trusted, true, false, .85f, false,
                                            .11f, nullptr, .45f, .75f, .15f);
    const auto extendedBoundary = fixture.Run(base, next, seed.history, still, trusted, true, false, .85f, false,
                                              .15f, nullptr, .45f, .75f, .15f);
    Check(Close(At(defaultBoundary.colour), At(control.colour), 1e-6f), "100ms default stability window resets at its boundary");
    Check(At(extendedWindow.colour)[1] < controlGreen - .0005f &&
          Close(At(extendedBoundary.colour), At(control.colour), 1e-6f),
          "a configured 150ms window accepts a safe 110ms sample but resets at 150ms");
    const auto sentOffscreen = fixture.Run(base, next, seed.history, Fill({-.25f, 0, 0, 0}), trusted, true);
    Check(Close(At(sentOffscreen.colour, 0, 0), At(control.colour, 0, 0), 1e-6f),
          "offscreen motion must not clamp and sample history from a border");
    Check(At(sentOffscreen.colour)[1] < controlGreen - .0005f,
          "same subpixel motion must accept valid interior history");
    const auto tracked = fixture.Run(base, next, seed.history, Fill({1, 0, 0, 0}), trusted, true);
    Check(At(tracked.colour, centerX - 3)[1] < At(control.colour, centerX - 3)[1] - .0005f,
          "valid interior motion is measured in picture pixels and must not be capped below one pixel");
    const auto badMotion = fixture.Run(base, next, seed.history,
        Fill({std::numeric_limits<float>::quiet_NaN(), 0, 0, 0}), trusted, true);
    Check(Close(At(badMotion.colour), At(control.colour), 1e-6f), "non-finite motion must reject history");

    const auto byteSeed = fixture.Run(base, first, invalid, still, trusted, false, false, .85f, true);
    const auto byteFresh = fixture.Run(base, next, invalid, still, trusted, false, false, .85f, true);
    const auto byteRepeat = fixture.Run(base, next, byteSeed.history, still, trusted, true, false, .85f, true);
    const auto byteFirstGreen = At(byteSeed.colour)[1], byteFreshGreen = At(byteFresh.colour)[1];
    const auto byteRepeatGreen = At(byteRepeat.colour)[1];
    std::printf("SDR RGBA8 typed UAV: previous=%g fresh-control=%g filtered=%g alpha=%g\n",
                byteFirstGreen, byteFreshGreen, byteRepeatGreen, At(byteRepeat.colour)[3]);
    Check(byteRepeatGreen > byteFirstGreen && byteRepeatGreen < byteFreshGreen &&
          At(byteRepeat.colour)[3] == At(byteFresh.colour)[3], "RGBA8 typed UAV must preserve alpha and visibly stabilize after quantization");

    const auto hdrBase = Fill({1.5f, -.125f, 2.25f, .375f});
    const auto hdrFirst = fixture.Run(hdrBase, Fill({1.625f, -.109375f, 2.125f, .375f}), invalid, still, trusted, false, true);
    const auto hdrFresh = Fill({1.6875f, -.078125f, 2.0625f, .625f});
    const auto hdrNext = fixture.Run(hdrBase, hdrFresh, hdrFirst.history, still, trusted, true, true);
    std::printf("scRGB FP16: fresh=(%g %g %g %g) filtered=(%g %g %g %g)\n", At(hdrFresh)[0], At(hdrFresh)[1],
                At(hdrFresh)[2], At(hdrFresh)[3], At(hdrNext.colour)[0], At(hdrNext.colour)[1],
                At(hdrNext.colour)[2], At(hdrNext.colour)[3]);
    Check(Close(At(hdrFirst.colour), {1.625f, -.109375f, 2.125f, .375f}, 0.f), "scRGB seed preserves extended range");
    Check(At(hdrNext.colour)[0] > 1 && At(hdrNext.colour)[1] < 0 && At(hdrNext.colour)[2] > 1 &&
          At(hdrNext.colour)[3] == At(hdrFresh)[3], "scRGB feedback must not clamp extended range or alter alpha");
}
}

int wmain(int argc, wchar_t** argv) try
{
    const bool inspect = argc == 2;
    if (!inspect && (argc != 3 || std::wcscmp(argv[2], L"--production-only") != 0))
        throw std::runtime_error("Usage: NrFinishedResidualWarpTests.exe <shader.hlsl> [--production-only]");
    Fixture fixture(argv[1], inspect);
    VerifySequence(fixture, false, 0);
    const auto stillReference = VerifySequence(fixture, true, 0);
    for (int speed : {4, 8, 16}) VerifySequence(fixture, true, speed, &stillReference);
    VerifyRecurrence(fixture);
    VerifyCadence(fixture);
    VerifyAppearance(fixture);
    VerifyTypedRange(fixture);
    Verify(fixture);
    const unsigned productionChecks = checks;
    const unsigned productionFailures = failures;
    if (inspect) VerifyDiagnostics(fixture);
    if (failures != 0)
    {
        std::fprintf(stderr, "FAIL %u/%u finished residual WARP pixel checks\n", failures, checks);
        return 1;
    }
    if (productionFailures == 0) std::printf("PASS %u finished residual WARP production pixel checks\n", productionChecks);
    if (inspect) std::printf("PASS %u mode101 same-frame preview WARP pixel checks\n", checks - productionChecks);
    return 0;
}
catch (const std::exception& error)
{
    std::fprintf(stderr, "FAIL: %s\n", error.what());
    return 1;
}
