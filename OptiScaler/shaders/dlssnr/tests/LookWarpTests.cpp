// SPDX-License-Identifier: GPL-3.0-or-later
// Production NR Look HLSL on WARP. No embedded bytecode generation or DLL build.
// Analytic grayscale checks plus real layer/final dispatches and legacy-final comparison.
#define NOMINMAX
#include <d3d11.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <DirectXPackedVector.h>
#include <wrl/client.h>
#pragma warning(push)
#pragma warning(disable : 4324) // Production constants occupy a 256-byte CB slot.
#include <shaders/dlssnr/DlssNr_Look.h>
#include <shaders/dlssnr/DlssNr_SurfaceFormats.h>
#include <shaders/dlssnr/DlssNr_HistoryExposure.h>
#include <shaders/dlssnr/DlssNr_Spatial.h>
#include <shaders/dlssnr/DlssNr_NativeSpatialPack.h>
#include <shaders/dlssnr/DlssNr_Guides.h>
#pragma warning(pop)
#include <fstream>
#include <iterator>
#include <memory>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
using Microsoft::WRL::ComPtr;
using Constants = DlssNrConstants;
using Clock = std::chrono::steady_clock;
constexpr UINT kWidth = 24, kHeight = 16;
constexpr UINT kProbeX = 8, kProbeY = 4;
constexpr float kEpsilon = 8e-5f;

struct Pixel
{
    float r = 0, g = 0, b = 0, a = 0;
};
static_assert(sizeof(Pixel) == 4 * sizeof(float));

struct Image
{
    UINT width, height;
    std::vector<Pixel> pixels;

    Image(Pixel value = {}, UINT w = kWidth, UINT h = kHeight)
        : width(w), height(h), pixels(static_cast<size_t>(w) * h, value)
    {
    }

    Pixel& At(UINT x, UINT y) { return pixels.at(static_cast<size_t>(y) * width + x); }
    const Pixel& At(UINT x, UINT y) const { return pixels.at(static_cast<size_t>(y) * width + x); }
    const Pixel& Probe() const { return At(kProbeX, kProbeY); }
};
using Inputs = std::array<Image, 9>;

bool Near(float a, float b)
{
    return std::isfinite(a) && std::isfinite(b) && std::abs(a - b) <= kEpsilon * std::max({1.0f, std::abs(a), std::abs(b)});
}

bool Near(Pixel a, Pixel b)
{
    return Near(a.r, b.r) && Near(a.g, b.g) && Near(a.b, b.b) && Near(a.a, b.a);
}

float RgbError(Pixel actual, Pixel expected)
{
    if (!std::isfinite(actual.r) || !std::isfinite(actual.g) || !std::isfinite(actual.b))
        return std::numeric_limits<float>::infinity();
    return std::max({std::abs(actual.r - expected.r), std::abs(actual.g - expected.g), std::abs(actual.b - expected.b)});
}

class Checks
{
public:
    void Expect(bool ok, const std::string& name)
    {
        ++count;
        if (!ok)
        {
            ++failures;
            std::cout << "FAIL: " << name << std::endl;
        }
    }

    void PixelEquals(Pixel actual, Pixel expected, const std::string& name)
    {
        Expect(Near(actual, expected), name);
        if (!Near(actual, expected))
            std::cout << "  actual=" << actual.r << ',' << actual.g << ',' << actual.b << ',' << actual.a
                      << " expected=" << expected.r << ',' << expected.g << ',' << expected.b << ',' << expected.a
                      << std::endl;
    }

    void ImageEquals(const Image& actual, const Image& expected, const std::string& name)
    {
        if (actual.width != expected.width || actual.height != expected.height)
        {
            Expect(false, name + ": dimensions");
            return;
        }
        for (UINT y = 0; y < actual.height; ++y)
            for (UINT x = 0; x < actual.width; ++x)
                if (!Near(actual.At(x, y), expected.At(x, y)))
                {
                    PixelEquals(actual.At(x, y), expected.At(x, y),
                                name + " at " + std::to_string(x) + "," + std::to_string(y));
                    return;
                }
        Expect(true, name);
    }

    void ImageExact(const Image& actual, const Image& expected, const std::string& name)
    {
        Expect(actual.width == expected.width && actual.height == expected.height &&
            actual.pixels.size() == expected.pixels.size() &&
            std::memcmp(actual.pixels.data(), expected.pixels.data(), actual.pixels.size() * sizeof(Pixel)) == 0, name);
    }

    int Finish() const
    {
        std::cout << "NR Look production shader WARP: " << count << " checks, " << failures
                  << " failures" << std::endl;
        return failures ? 1 : 0;
    }

private:
    unsigned count = 0, failures = 0;
};

void RequireHr(HRESULT result, const char* operation)
{
    if (FAILED(result))
    {
        std::ostringstream message;
        message << operation << " failed: HRESULT 0x" << std::hex << static_cast<unsigned long>(result);
        throw std::runtime_error(message.str());
    }
}

struct DispatchResult
{
    Image primary;
    Image colourDepth;
};

// Exercise the same typed boundaries as NR, while existing Look tests retain
// their full-precision oracle. Copyback uses a separate, exact-format resource.
struct TextureStorage
{
    std::array<DXGI_FORMAT, 9> inputs;
    DXGI_FORMAT output = DXGI_FORMAT_R32G32B32A32_FLOAT;
    DXGI_FORMAT secondOutput = DXGI_FORMAT_UNKNOWN;
    bool copyback = false;
    TextureStorage() { inputs.fill(DXGI_FORMAT_R32G32B32A32_FLOAT); }
};

UINT PixelBytes(DXGI_FORMAT format)
{
    switch (format)
    {
    case DXGI_FORMAT_R32G32B32A32_FLOAT: return 16;
    case DXGI_FORMAT_R32G32_FLOAT: return 8;
    case DXGI_FORMAT_R32_FLOAT: return 4;
    case DXGI_FORMAT_R16G16B16A16_FLOAT: return 8;
    case DXGI_FORMAT_R11G11B10_FLOAT: return 4;
    default: throw std::runtime_error("Unsupported fixture storage format");
    }
}

std::vector<unsigned char> Pack(const Image& image, DXGI_FORMAT format)
{
    using namespace DirectX;
    using namespace DirectX::PackedVector;
    const UINT bytes = PixelBytes(format);
    std::vector<unsigned char> packed(image.pixels.size() * bytes);
    for (size_t i = 0; i < image.pixels.size(); ++i)
    {
        const auto p = image.pixels[i];
        auto* target = packed.data() + i * bytes;
        if (format == DXGI_FORMAT_R32_FLOAT)
        {
            std::memcpy(target, &p.r, sizeof(float));
        }
        else if (format == DXGI_FORMAT_R32G32_FLOAT)
        {
            const std::array<float, 2> value{p.r, p.g};
            std::memcpy(target, value.data(), sizeof(value));
        }
        else if (format == DXGI_FORMAT_R11G11B10_FLOAT)
        {
            XMFLOAT3PK value;
            XMStoreFloat3PK(&value, XMVectorSet(p.r, p.g, p.b, p.a));
            std::memcpy(target, &value, sizeof(value));
        }
        else if (format == DXGI_FORMAT_R16G16B16A16_FLOAT)
        {
            const std::array<HALF, 4> value {XMConvertFloatToHalf(p.r), XMConvertFloatToHalf(p.g),
                XMConvertFloatToHalf(p.b), XMConvertFloatToHalf(p.a)};
            std::memcpy(target, value.data(), sizeof(value));
        }
        else std::memcpy(target, &p, sizeof(p));
    }
    return packed;
}

Pixel Unpack(const void* data, DXGI_FORMAT format)
{
    using namespace DirectX;
    using namespace DirectX::PackedVector;
    if (format == DXGI_FORMAT_R32_FLOAT)
    {
        float value = 0.0f;
        std::memcpy(&value, data, sizeof(value));
        return {value, 0.0f, 0.0f, 1.0f};
    }
    if (format == DXGI_FORMAT_R32G32_FLOAT)
    {
        std::array<float, 2> value{};
        std::memcpy(value.data(), data, sizeof(value));
        return {value[0], value[1], 0.0f, 1.0f};
    }
    if (format == DXGI_FORMAT_R11G11B10_FLOAT)
    {
        XMFLOAT3PK packed;
        std::memcpy(&packed, data, sizeof(packed));
        XMFLOAT3 value;
        XMStoreFloat3(&value, XMLoadFloat3PK(&packed));
        return {value.x, value.y, value.z, 1.0f};
    }
    if (format == DXGI_FORMAT_R16G16B16A16_FLOAT)
    {
        std::array<HALF, 4> value;
        std::memcpy(value.data(), data, sizeof(value));
        return {XMConvertHalfToFloat(value[0]), XMConvertHalfToFloat(value[1]),
            XMConvertHalfToFloat(value[2]), XMConvertHalfToFloat(value[3])};
    }
    Pixel value;
    std::memcpy(&value, data, sizeof(value));
    return value;
}

class Fixture
{
public:
    Fixture(const std::string& source = {}, bool basicColourOnly = false, bool layerSizesOnly = false, bool hardware = false)
    {
        D3D_FEATURE_LEVEL level {};
        RequireHr(D3D11CreateDevice(nullptr, hardware ? D3D_DRIVER_TYPE_HARDWARE : D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
                                   D3D11_SDK_VERSION, &device, &level, &context), "Create test device");
        if (level < D3D_FEATURE_LEVEL_11_0)
            throw std::runtime_error("WARP feature level 11.0 is required");

        // The runner compiles an absolute source filename. Derive the production
        // shader from it so running the executable does not depend on cwd.
        const auto shaderPath = std::filesystem::path(__FILE__).parent_path().parent_path() / "precompile/dlssnr.hlsl";
        std::cout << "Compiling production HLSL once: " << shaderPath << std::endl;
        std::string text = source;
        if (text.empty())
        {
            std::ifstream file(shaderPath, std::ios::binary);
            if (!file) throw std::runtime_error("Cannot read production HLSL");
            text.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        }
        // Specialize only the uniform dispatch mode AFTER its cbuffer
        // declaration. All production branch bodies/resources remain intact.
        // The unspecialized multi-mode CS faults this Windows WARP build on
        // first dispatch; these are the same mode-14 and resolve pixel paths.
        for (unsigned mode : {0u, 1u, 2u, 12u, 14u, 15u, 16u, 18u, 20u, 21u, 22u, 23u})
        {
            if (layerSizesOnly && mode < 22u) continue;
            if (basicColourOnly && mode > 2u) continue;
            const auto modePath = mode >= 22u ? shaderPath.parent_path() / "dlssnr_layer_resolution.hlsl" :
                                  mode >= 15u ? shaderPath.parent_path() / "dlssnr_scene_history.hlsl" : shaderPath;
            auto specialized = text;
            if (mode >= 15u)
            {
                std::ifstream file(modePath, std::ios::binary);
                if (!file) throw std::runtime_error("Cannot read scene-history HLSL");
                specialized.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
            }
            const auto anchor = mode >= 15u ? specialized.find("[numthreads(") : specialized.find("float SkinColourWeight(");
            if (anchor == std::string::npos) throw std::runtime_error("Production mode anchor missing");
            if (mode < 22u)
                specialized.insert(anchor, "#define gLayerLookUiMask gLayerLookFlags\n#define gMode " +
                                            std::to_string(mode) + "u\n");
            ComPtr<ID3DBlob> code, errors;
            const auto pathText = modePath.string();
            const auto result = D3DCompile(specialized.data(), specialized.size(), pathText.c_str(), nullptr,
                D3D_COMPILE_STANDARD_FILE_INCLUDE, "CSMain", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
            if (FAILED(result) && errors)
                std::cerr.write(static_cast<const char*>(errors->GetBufferPointer()),
                                static_cast<std::streamsize>(errors->GetBufferSize()));
            RequireHr(result, "Compile production HLSL");
            auto& shader = shaders.at(mode);
            RequireHr(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader),
                      "Create production compute shader");
            std::cout << "Production mode " << mode << " ready (" << code->GetBufferSize() << " bytes)" << std::endl;
        }

        D3D11_SAMPLER_DESC desc {};
        desc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        desc.AddressU = desc.AddressV = desc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        desc.MaxLOD = D3D11_FLOAT32_MAX;
        RequireHr(device->CreateSamplerState(&desc, &sampler), "Create linear clamp sampler");
    }

    DispatchResult Run(const Inputs& inputs, const Constants& constants, const TextureStorage& storage = {})
    {
        return RunPass(inputs, constants, constants.Mode, constants.Width, constants.Height,
            shaders.at(constants.Mode).Get(), storage,
            constants.Mode == DlssNrMode_Encode || constants.Mode == DlssNrMode_HistoryScene);
    }

    void TimeLayerTransfers()
    {
        constexpr std::array<UINT, 4> widths {1920, 960, 960, 1920}, heights {1080, 544, 544, 1080};
        std::array<ComPtr<ID3D11ShaderResourceView>, 4> reads;
        std::array<ComPtr<ID3D11UnorderedAccessView>, 4> writes;
        for (unsigned image = 0; image < widths.size(); ++image)
        {
            auto desc = TextureDesc(widths[image], heights[image]);
            desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
            ComPtr<ID3D11Texture2D> texture;
            std::vector<uint16_t> pattern;
            D3D11_SUBRESOURCE_DATA initial {};
            if (image == 0 || image == 2)
            {
                pattern.resize(size_t(widths[image]) * heights[image] * 4);
                uint32_t seed = image + 1;
                for (auto& value : pattern)
                {
                    seed = seed * 1664525u + 1013904223u;
                    value = static_cast<uint16_t>(0x3000u + (seed >> 21));
                }
                initial.pSysMem = pattern.data();
                initial.SysMemPitch = widths[image] * 8;
            }
            RequireHr(device->CreateTexture2D(&desc, initial.pSysMem ? &initial : nullptr, &texture), "Allocate timing image");
            RequireHr(device->CreateShaderResourceView(texture.Get(), nullptr, &reads[image]), "Timing SRV");
            RequireHr(device->CreateUnorderedAccessView(texture.Get(), nullptr, &writes[image]), "Timing UAV");
        }
        std::array<ComPtr<ID3D11Buffer>, 2> constants;
        for (unsigned phase = 0; phase < constants.size(); ++phase)
        {
            Constants params {};
            params.Mode = phase ? DlssNrMode_LayerReturn : DlssNrMode_LayerInput;
            params.Width = widths[phase ? 3 : 1];
            params.Height = heights[phase ? 3 : 1];
            D3D11_BUFFER_DESC desc {};
            desc.ByteWidth = sizeof(params);
            desc.Usage = D3D11_USAGE_IMMUTABLE;
            desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            D3D11_SUBRESOURCE_DATA data {&params, 0, 0};
            RequireHr(device->CreateBuffer(&desc, &data, &constants[phase]), "Timing constants");
        }
        auto query = [&](D3D11_QUERY type) {
            ComPtr<ID3D11Query> result;
            D3D11_QUERY_DESC desc {type, 0};
            RequireHr(device->CreateQuery(&desc, &result), "Timing query");
            return result;
        };
        auto disjoint = query(D3D11_QUERY_TIMESTAMP_DISJOINT), start = query(D3D11_QUERY_TIMESTAMP), finish = query(D3D11_QUERY_TIMESTAMP);
        std::vector<double> samples;
        context->CSSetSamplers(0, 1, sampler.GetAddressOf());
        constexpr unsigned pairs = 16;
        for (unsigned batch = 0; batch < 8; ++batch)
        {
            context->Begin(disjoint.Get());
            context->End(start.Get());
            for (unsigned iteration = 0; iteration < pairs; ++iteration)
                for (unsigned phase = 0; phase < 2; ++phase)
                {
                    ID3D11ShaderResourceView* views[] = {reads[phase ? 2 : 0].Get(), phase ? reads[1].Get() : nullptr, phase ? reads[0].Get() : nullptr};
                    ID3D11ShaderResourceView* emptyReads[3] {};
                    ID3D11UnorderedAccessView* emptyWrite {};
                    const unsigned output = phase ? 3 : 1;
                    context->CSSetShader(shaders[phase ? DlssNrMode_LayerReturn : DlssNrMode_LayerInput].Get(), nullptr, 0);
                    context->CSSetConstantBuffers(0, 1, constants[phase].GetAddressOf());
                    context->CSSetShaderResources(0, 3, views);
                    context->CSSetUnorderedAccessViews(0, 1, writes[output].GetAddressOf(), nullptr);
                    context->Dispatch((widths[output] + 7) / 8, (heights[output] + 7) / 8, 1);
                    context->CSSetShaderResources(0, 3, emptyReads);
                    context->CSSetUnorderedAccessViews(0, 1, &emptyWrite, nullptr);
                }
            context->End(finish.Get());
            context->End(disjoint.Get());
            context->Flush();
            const auto deadline = Clock::now() + std::chrono::seconds(5);
            const auto read = [&](ID3D11Query* handle, auto& value) {
                HRESULT status;
                while ((status = context->GetData(handle, &value, sizeof(value), D3D11_ASYNC_GETDATA_DONOTFLUSH)) == S_FALSE && Clock::now() < deadline) Sleep(1);
                if (status != S_OK) throw std::runtime_error("GPU timing unavailable");
            };
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT timebase {};
            UINT64 begin {}, end {};
            read(disjoint.Get(), timebase); read(start.Get(), begin); read(finish.Get(), end);
            if (batch && !timebase.Disjoint && timebase.Frequency && end > begin)
                samples.push_back(double(end - begin) * 1000. / double(timebase.Frequency) / pairs);
        }
        if (samples.empty()) throw std::runtime_error("no valid GPU timestamps");
        ComPtr<IDXGIDevice> graphics; ComPtr<IDXGIAdapter> adapter; DXGI_ADAPTER_DESC desc {};
        RequireHr(device.As(&graphics), "DXGI device"); RequireHr(graphics->GetAdapter(&adapter), "DXGI adapter");
        RequireHr(adapter->GetDesc(&desc), "Adapter description");
        std::sort(samples.begin(), samples.end());
        std::wcout << desc.Description << L"; FP16 1920x1080 -> 960x544 -> 1920x1080; transfers only (no NR); "
                   << samples.size() << L" GPU batches of " << pairs << L"; median " << samples[samples.size()/2]
                   << L" ms/pair; range " << samples.front() << L".." << samples.back() << L" ms\n";
    }

    DispatchResult RunSpatial(const Inputs& inputs, const DlssNr::Spatial::Constants& constants,
                              const TextureStorage& storage)
    {
        if (!spatialShader)
        {
            const auto path = std::filesystem::path(__FILE__).parent_path().parent_path() /
                "precompile/dlssnr_spatial.hlsl";
            ComPtr<ID3DBlob> code, errors;
            const auto result = D3DCompileFromFile(path.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE,
                "CSMain", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
            if (FAILED(result) && errors) std::cerr << static_cast<const char*>(errors->GetBufferPointer());
            RequireHr(result, "Compile production spatial HLSL");
            RequireHr(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr,
                &spatialShader), "Create production spatial shader");
        }
        return RunPass(inputs, constants, constants.mode, constants.width, constants.height,
            spatialShader.Get(), storage, constants.mode >= 102u);
    }

    DispatchResult RunSpatialGuides(const Inputs& inputs, const DlssNr::Spatial::Constants& constants)
    {
        if (!spatialGuidesShader)
        {
            const auto path = std::filesystem::path(__FILE__).parent_path().parent_path() /
                "precompile/dlssnr_spatial.hlsl";
            const D3D_SHADER_MACRO macros[] = { { "SPATIAL_GUIDES", "1" }, { nullptr, nullptr } };
            ComPtr<ID3DBlob> code, errors;
            const auto result = D3DCompileFromFile(path.c_str(), macros, D3D_COMPILE_STANDARD_FILE_INCLUDE,
                "CSMain", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
            if (FAILED(result) && errors) std::cerr << static_cast<const char*>(errors->GetBufferPointer());
            RequireHr(result, "Compile production spatial guides HLSL");
            RequireHr(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr,
                &spatialGuidesShader), "Create production spatial guides shader");
        }
        TextureStorage storage;
        storage.output = DXGI_FORMAT_R32_FLOAT;
        storage.secondOutput = DXGI_FORMAT_R32G32_FLOAT;
        return RunPass(inputs, constants, constants.mode, constants.width, constants.height,
            spatialGuidesShader.Get(), storage, true);
    }

private:
    template<class PassConstants>
    DispatchResult RunPass(const Inputs& inputs, const PassConstants& constants, unsigned mode, UINT width,
                           UINT height, ID3D11ComputeShader* shader, const TextureStorage& storage, bool readSecond)
    {
        if (!reportedFirstDispatch)
        {
            std::cout << "First production dispatch, mode=" << mode << std::endl;
            reportedFirstDispatch = true;
        }
        std::array<ComPtr<ID3D11Texture2D>, std::tuple_size_v<Inputs>> textures;
        std::array<ComPtr<ID3D11ShaderResourceView>, std::tuple_size_v<Inputs>> views;
        std::array<ID3D11ShaderResourceView*, std::tuple_size_v<Inputs>> rawViews {};
        for (size_t i = 0; i < inputs.size(); ++i)
        {
            const auto& input = inputs[i];
            auto desc = TextureDesc(input.width, input.height);
            desc.Format = storage.inputs[i];
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            const auto packed = Pack(input, desc.Format);
            D3D11_SUBRESOURCE_DATA data {};
            data.pSysMem = packed.data();
            data.SysMemPitch = input.width * PixelBytes(desc.Format);
            RequireHr(device->CreateTexture2D(&desc, &data, &textures[i]), "Upload input texture");
            RequireHr(device->CreateShaderResourceView(textures[i].Get(), nullptr, &views[i]), "Create input SRV");
            rawViews[i] = views[i].Get();
        }

        auto desc = TextureDesc(width, height);
        desc.Format = storage.output;
        desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
        std::array<ComPtr<ID3D11Texture2D>, 2> outputs;
        std::array<ComPtr<ID3D11UnorderedAccessView>, 2> uavs;
        std::array<ID3D11UnorderedAccessView*, 2> rawUavs {};
        const float clear[4] {};
        for (size_t i = 0; i < outputs.size(); ++i)
        {
            auto outDesc = desc;
            outDesc.Format = (i == 1 && storage.secondOutput != DXGI_FORMAT_UNKNOWN) ? storage.secondOutput : storage.output;
            RequireHr(device->CreateTexture2D(&outDesc, nullptr, &outputs[i]), "Create output texture");
            RequireHr(device->CreateUnorderedAccessView(outputs[i].Get(), nullptr, &uavs[i]), "Create output UAV");
            context->ClearUnorderedAccessViewFloat(uavs[i].Get(), clear);
            rawUavs[i] = uavs[i].Get();
        }

        D3D11_BUFFER_DESC bufferDesc {};
        bufferDesc.ByteWidth = static_cast<UINT>(sizeof(constants));
        bufferDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        D3D11_SUBRESOURCE_DATA bufferData {};
        bufferData.pSysMem = &constants;
        ComPtr<ID3D11Buffer> buffer;
        RequireHr(device->CreateBuffer(&bufferDesc, &bufferData, &buffer), "Create constants buffer");
        auto* rawBuffer = buffer.Get();
        auto* rawSampler = sampler.Get();
        context->CSSetShader(shader, nullptr, 0);
        context->CSSetConstantBuffers(0, 1, &rawBuffer);
        context->CSSetSamplers(0, 1, &rawSampler);
        context->CSSetShaderResources(0, static_cast<UINT>(rawViews.size()), rawViews.data());
        context->CSSetUnorderedAccessViews(0, static_cast<UINT>(rawUavs.size()), rawUavs.data(), nullptr);
        context->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
        context->ClearState();

        if (storage.copyback)
        {
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            ComPtr<ID3D11Texture2D> gameTarget;
            RequireHr(device->CreateTexture2D(&desc, nullptr, &gameTarget), "Create exact-format game target");
            context->CopyResource(gameTarget.Get(), outputs[0].Get());
            outputs[0] = gameTarget;
        }

        DispatchResult result;
        result.primary = Readback(outputs[0].Get());
        if (readSecond)
            result.colourDepth = Readback(outputs[1].Get());
        return result;
    }

    static D3D11_TEXTURE2D_DESC TextureDesc(UINT width, UINT height)
    {
        D3D11_TEXTURE2D_DESC desc {};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
        desc.SampleDesc.Count = 1;
        return desc;
    }

    Image Readback(ID3D11Texture2D* output)
    {
        D3D11_TEXTURE2D_DESC desc {};
        output->GetDesc(&desc);
        desc.BindFlags = 0;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> staging;
        RequireHr(device->CreateTexture2D(&desc, nullptr, &staging), "Create readback texture");
        context->CopyResource(staging.Get(), output);
        D3D11_MAPPED_SUBRESOURCE mapped {};
        // Blocking Map observes real WARP output rather than a CPU reference.
        RequireHr(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "Map WARP output");
        Image result({}, desc.Width, desc.Height);
        for (UINT y = 0; y < desc.Height; ++y)
            for (UINT x = 0; x < desc.Width; ++x)
                result.At(x, y) = Unpack(static_cast<const char*>(mapped.pData) +
                    static_cast<size_t>(y) * mapped.RowPitch + x * PixelBytes(desc.Format), desc.Format);
        context->Unmap(staging.Get(), 0);
        return result;
    }

    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    std::array<ComPtr<ID3D11ComputeShader>, DlssNrMode_LayerReturn + 1> shaders;
    ComPtr<ID3D11ComputeShader> spatialShader;
    ComPtr<ID3D11ComputeShader> spatialGuidesShader;
    ComPtr<ID3D11SamplerState> sampler;
    bool reportedFirstDispatch = false;
};

// Only storage/standard transfer functions live on the CPU. Look, composition,
// gamut compression, halo and protection execute the actual production CSMain.
double SrgbLight(double x)
{
    x = std::clamp(x, 0.0, 1.0);
    return x < 0.04045 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4);
}
double SrgbCode(double x)
{
    x = std::clamp(x, 0.0, 1.0);
    return x < 0.0031308 ? x * 12.92 : 1.055 * std::pow(x, 1.0 / 2.4) - 0.055;
}
double Uncurve(double y, unsigned mode)
{
    if (mode == 2) return y / std::sqrt(std::max(1.0 - y * y, 1e-8));
    if (mode == 4 && y > 0.75)
    {
        const double u = (y - 0.75) / 0.25;
        return 0.75 + 0.25 * u / std::sqrt(std::max(1.0 - u * u, 1e-8));
    }
    const double signal = SrgbCode(y);
    if (mode == 5)
        return (signal <= 0.5 ? signal * signal / 3.0
            : (std::exp((signal - 0.55991073) / 0.17883277) + 0.28466892) / 12.0) / 0.26496256;
    if (mode == 6)
    {
        const double p = std::pow(signal, 32.0 / 2523.0);
        return std::pow(std::max(p - 3424.0 / 4096.0, 0.0) /
            std::max(2413.0 / 128.0 - 2392.0 / 128.0 * p, 1e-6), 16384.0 / 2610.0) / 0.0203;
    }
    return y;
}
Pixel Working(Pixel p, unsigned mode, bool passthrough)
{
    if (passthrough || mode == 7) return p;
    Pixel out {static_cast<float>(SrgbLight(p.r)), static_cast<float>(SrgbLight(p.g)),
               static_cast<float>(SrgbLight(p.b)), p.a};
    const double peak = std::max({out.r, out.g, out.b});
    if (peak > 1e-6)
    {
        const float scale = static_cast<float>(Uncurve(peak, mode) / peak);
        out.r *= scale; out.g *= scale; out.b *= scale;
    }
    return out;
}
double Storage(double working, unsigned mode, bool passthrough)
{
    if (passthrough || mode == 7) return working;
    if (mode == 2) working /= std::sqrt(working * working + 1.0);
    if (mode == 4 && working > 0.75)
    {
        const double excess = (working - 0.75) / 0.25;
        working = 0.75 + 0.25 * excess / std::sqrt(excess * excess + 1.0);
    }
    if (mode == 5)
    {
        const double e = working * 0.26496256;
        return e <= 1.0 / 12.0 ? std::sqrt(3.0 * e)
            : 0.17883277 * std::log(12.0 * e - 0.28466892) + 0.55991073;
    }
    if (mode == 6)
    {
        const double y = std::pow(working * 0.0203, 2610.0 / 16384.0);
        return std::pow((3424.0 / 4096.0 + 2413.0 / 128.0 * y) /
            (1.0 + 2392.0 / 128.0 * y), 2523.0 / 32.0);
    }
    return SrgbCode(working);
}

Constants Settings(unsigned mode, bool passthrough)
{
    Constants c {};
    c.Width = kWidth; c.Height = kHeight; c.WhitePoint = 1;
    c.Passthrough = passthrough ? 1u : 0u; c.ReversibleMode = mode;
    c.TransferStrength = c.ColourStrength = c.ModelWorkScale = 1;
    c.MaxRatio = 8; c.ApplyModel = 1; c.DebugScale = 1;
    DlssNr::LayerLook::Profile p;
    p.enabled = true;
    for (unsigned i = 0; i < p.values.size(); ++i)
        p.values[i] = DlssNr::LayerLook::Parameters[i].neutral;
    DlssNrLook::Fill(c, p);
    return c;
}
Inputs LayerInputs(const Image& base, const Image& answer, const Image& mask = Image())
{
    return {answer, base, Image(), Image(), mask, Image()};
}
Inputs FinalInputs(const Image& base, const Image& answer, const Constants& c)
{
    Image original = base;
    for (auto& p : original.pixels) p = Working(p, c.ReversibleMode, c.Passthrough != 0);
    return {base, answer, original, Image(), Image(), Image()};
}

void SdrFootprintTrial(Fixture& production, Fixture& linear, Checks& checks)
{
    Image game;
    for (UINT y = 0; y < game.height; ++y) for (UINT x = 0; x < game.width; ++x)
    {
        const bool dark = (x + y) % 2 == 0;
        game.At(x, y) = dark ? Pixel{0, .125f, .25f, .375f} : Pixel{1, .625f, .75f, .875f};
    }
    auto encode = Settings(0, true);
    encode.Mode = DlssNrMode_Encode;
    TextureStorage half;
    half.inputs[0] = half.inputs[1] = half.inputs[2] = half.output = DXGI_FORMAT_R16G16B16A16_FLOAT;
    const auto encoded = production.Run({game}, encode, half);
    auto down = encode;
    down.Mode = DlssNrMode_Downsample;
    down.Width /= 2;
    down.Height /= 2;
    const auto current = production.Run({encoded.primary}, down, half).primary;
    const auto reference = linear.Run({encoded.primary}, down, half).primary;
    const auto midpoint = [](double dark, double bright) {
        return static_cast<float>(SrgbCode((SrgbLight(dark) + SrgbLight(bright)) * .5));
    };
    checks.PixelEquals(current.Probe(), {.5f, .375f, .5f, .375f}, "production SDR averages encoded samples");
    const auto trial = reference.Probe();
    checks.Expect(std::abs(trial.r - midpoint(0, 1)) < .0005f &&
                  std::abs(trial.g - midpoint(.125, .625)) < .0005f &&
                  std::abs(trial.b - midpoint(.25, .75)) < .0005f && Near(trial.a, .375f),
                  "trial averages light and returns encoded RGB; the centre alpha is untouched");
    std::cout << "SDR .5-footprint red: encoded-mean " << current.Probe().r
              << ", linear-mean encoded " << trial.r << '\n';

    auto resolve = encode;
    resolve.Mode = DlssNrMode_Resolve;
    resolve.Transfer = 1;
    resolve.ModelWorkScale = .5f;
    resolve.LookMidtones = 1.6f;
    resolve.LookHighlights = 1.7f;
    resolve.LookTone = 1.5f;
    resolve.LookColour = .59f;
    resolve.LookDetailRadius = .25f;
    for (unsigned look : {0u, 1u})
    {
        resolve.LookMode = look;
        const auto currentImage = production.Run({current, current, encoded.colourDepth}, resolve, half).primary;
        const auto referenceImage = linear.Run({reference, reference, encoded.colourDepth}, resolve, half).primary;
        checks.ImageEquals(referenceImage, currentImage, "trial introduces no resolve or Look change at zero model edit");
        bool withinStorageStep = true;
        for (size_t index = 0; index < game.pixels.size(); ++index)
        {
            const auto original = game.pixels[index];
            const auto actual = currentImage.pixels[index];
            withinStorageStep &= std::abs(original.r - actual.r) <= .0005f &&
                                 std::abs(original.g - actual.g) <= .0005f &&
                                 std::abs(original.b - actual.b) <= .0005f && original.a == actual.a;
        }
        checks.Expect(withinStorageStep, "zero model edit preserves full-size input to one FP16 step, with exact alpha");
    }
}

// A model that returns its input has no edit to transfer, at any working size
// or signal range. These are actual typed Encode/Downsample/Resolve dispatches;
// no claim is made about a vendor model or the game's colour transfer.
void HdrRangeIdentity(Fixture& f, Checks& checks)
{
    for (unsigned encoding : {0u, 3u}) for (unsigned pattern : {0u, 1u})
    {
        Image game;
        const std::array<Pixel, 6> colours {{{4, .5f, .25f, 1}, {.5f, 4, .25f, 1},
            {.25f, .5f, 4, 1}, {.0625f, .03125f, .015625f, 1},
            {.75f, .5f, .25f, 1}, {10, .125f, 2, 1}}};
        for (UINT y = 0; y < game.height; ++y) for (UINT x = 0; x < game.width; ++x)
            game.At(x, y) = colours[pattern == 0 ? 0 : (x / 4 + y / 4) % colours.size()];
        auto c = Settings(0, true);
        c.Mode = DlssNrMode_Encode;
        c.InputEncoding = encoding;
        TextureStorage encodeStorage;
        encodeStorage.inputs[0] = DXGI_FORMAT_R11G11B10_FLOAT;
        encodeStorage.output = static_cast<DXGI_FORMAT>(DlssNr::WorkingColourFormat(DXGI_FORMAT_R11G11B10_FLOAT));
        const auto encoded = f.Run({game, Image(), Image(), Image(), Image(), Image()}, c, encodeStorage);
        const auto packedOriginal = Pack(game, DXGI_FORMAT_R11G11B10_FLOAT);
        for (unsigned reduction : {1u, 2u})
        {
            auto down = c;
            down.Mode = DlssNrMode_Downsample;
            down.Width /= reduction;
            down.Height /= reduction;
            TextureStorage workStorage;
            workStorage.inputs[0] = workStorage.output = encodeStorage.output;
            const auto proxy = f.Run({encoded.primary, Image(), Image(), Image(), Image(), Image()}, down, workStorage).primary;
            for (unsigned transfer : {1u, 2u}) for (bool copyback : {false, true})
            {
                auto resolve = c;
                resolve.Mode = DlssNrMode_Resolve;
                resolve.ModelWorkScale = 1.0f / reduction;
                resolve.Transfer = transfer;
                TextureStorage resolveStorage;
                resolveStorage.inputs[0] = resolveStorage.inputs[1] = resolveStorage.inputs[2] = encodeStorage.output;
                resolveStorage.output = DXGI_FORMAT_R11G11B10_FLOAT;
                resolveStorage.copyback = copyback;
                const auto result = f.Run({proxy, proxy, encoded.colourDepth, Image(), Image(), Image()}, resolve,
                    resolveStorage).primary;
                float worstRelative = 0;
                for (UINT y = 0; y < game.height; ++y) for (UINT x = 0; x < game.width; ++x)
                {
                    const auto expected = Unpack(packedOriginal.data() +
                        (static_cast<size_t>(y) * game.width + x) * 4, DXGI_FORMAT_R11G11B10_FLOAT);
                    const auto actual = result.At(x, y);
                    const std::array<float, 3> a {actual.r, actual.g, actual.b}, b {expected.r, expected.g, expected.b};
                    for (unsigned k = 0; k < 3; ++k)
                    {
                        const float relative = std::abs(a[k] - b[k]) / std::max(b[k], 1e-4f);
                        worstRelative = std::max(worstRelative, std::isfinite(relative) ? relative : 1e10f);
                    }
                }
                // R11 blue has 5 fraction bits; the two format conversions can
                // round an inverse-transform result to the neighbouring value.
                const std::string name = "R11 -> FP16 -> R11 zero edit encoding=" + std::to_string(encoding) +
                    " pattern=" + std::to_string(pattern) + " reduction=" + std::to_string(reduction) +
                    " transfer=" + std::to_string(transfer) + " copy=" + std::to_string(copyback);
                checks.Expect(worstRelative <= 0.032f, name);
                if (worstRelative > 0.032f)
                    std::cout << "  maximum relative channel error=" << worstRelative << std::endl;
            }
        }
    }
}

void FinishedPictureReducedResolve(Fixture& fixture, Checks& checks)
{
    constexpr UINT width = 2560, height = 1600;
    constexpr float scale = .77f, edit = .0625f;
    DlssNr::Spatial::Settings settings;
    settings.enabled = true;
    settings.centerX = settings.centerY = 58;
    settings.workX = settings.workY = 80.5f;
    const auto layout = DlssNr::Spatial::Build(settings, width, height, scale);
    checks.Expect(layout.active && layout.ordinaryW == 1968 && layout.ordinaryH == 1232 &&
        layout.modelW == 1584 && layout.modelH == 992, "reported source, work and model extents");

    Image source({}, width, height);
    for (UINT row = 0; row < height; ++row)
        for (UINT col = 0; col < width; ++col)
        {
            const bool dark = (col + row) % 2 == 0;
            const float alpha = dark ? .375f : .875f;
            const float gray = dark ? .25f : .5f;
            source.At(col, row) = col < width / 2 ? Pixel{gray, gray, gray, alpha} :
                dark ? Pixel{.5625f, .25f, .375f, alpha} : Pixel{.25f, .34375f, .375f, alpha};
        }
    TextureStorage half;
    half.inputs[0] = half.inputs[1] = half.inputs[2] = half.output = DXGI_FORMAT_R16G16B16A16_FLOAT;
    auto constants = Settings(0, true);
    constants.Mode = DlssNrMode_Encode;
    constants.Width = width;
    constants.Height = height;
    const auto encoded = fixture.Run({source}, constants, half);
    const auto pack = DlssNr::Spatial::MakeConstants(layout, 100, {}, 1, 1);
    const auto unpack = DlssNr::Spatial::MakeConstants(layout, 102, {}, 1, 1);
    const auto packed = fixture.RunSpatial({encoded.primary}, pack, half).primary;
    auto model = packed;
    for (auto& pixel : model.pixels)
        pixel = {pixel.r + edit, pixel.g + edit, pixel.b + edit, 1};
    const auto unedited = fixture.RunSpatial({packed, packed}, unpack, half);
    const auto edited = fixture.RunSpatial({packed, model}, unpack, half);
    checks.ImageExact(unedited.colourDepth, unedited.primary, "identity model has no edit after packed resampling");

    constants.Mode = DlssNrMode_Resolve;
    constants.ModelWorkScale = scale;
    constants.Transfer = 1;
    constants.LookMode = 0;
    const auto resolve = [&](const DispatchResult& pair, bool copyback) {
        half.copyback = copyback;
        constants.OriginalIsGameColour = copyback;
        return fixture.Run({pair.primary, pair.colourDepth, copyback ? source : encoded.colourDepth},
            constants, half).primary;
    };
    const auto checkIdentity = [&](const Image& picture, const std::string& name) {
        float maxError = 0;
        bool exactAlpha = true;
        for (size_t index = 0; index < source.pixels.size(); ++index)
        {
            const auto& base = source.pixels[index];
            const auto& actual = picture.pixels[index];
            maxError = std::max(maxError, RgbError(actual, base));
            exactAlpha &= actual.a == base.a;
        }
        checks.Expect(maxError <= .00049f && exactAlpha, name + " preserves native RGB and exact alpha at zero edit");
        return maxError;
    };
    const auto chromaContrast = [&](const Image& picture) {
        const UINT edgeCol = width - 32, edgeRow = height / 2;
        return std::abs(picture.At(edgeCol, edgeRow).r - picture.At(edgeCol + 1, edgeRow).r);
    };
    const auto checkLook = [&](const DispatchResult& pair, const auto& target, const std::string& name) {
        constants.LookMode = 1;
        constants.LookStrength = .5f;
        const auto positive = resolve(pair, false);
        checks.ImageExact(positive, resolve(pair, true), name + " UAV resolve matches exact-format copyback");
        float maxError = 0;
        bool exactAlpha = true;
        for (UINT row = 0; row < height; ++row)
            for (UINT col = 0; col < width; ++col)
            {
                const auto& base = source.At(col, row);
                const auto& actual = positive.At(col, row);
                exactAlpha &= actual.a == base.a;
                if (col + 32 >= width / 2) continue;
                const float expected = std::sqrt(base.r * target(base.r));
                maxError = std::max(maxError, RgbError(actual, {expected, expected, expected, base.a}));
            }
        checks.Expect(maxError < .001f && exactAlpha, name + " keeps native detail and applies the configured Look");
        constants.LookMode = 0;
        return maxError;
    };
    const auto unchanged = resolve(unedited, false);
    const float matchedError = checkIdentity(unchanged, "Transfer=1");
    const float matchedLookError = checkLook(edited, [](float base) { return base + edit; }, "Transfer=1");

    constants.Transfer = 2;
    constexpr float gain = 1.25f;
    float oklabContrast = 0;
    float oklabIdentityError = 0;
    float oklabLookError = 0;
    {
        const auto oklab = resolve(unedited, false);
        oklabContrast = chromaContrast(oklab);
        oklabIdentityError = checkIdentity(oklab, "Transfer=2 (OkLab)");
        model = packed;
        for (auto& pixel : model.pixels)
            pixel = {pixel.r * gain, pixel.g * gain, pixel.b * gain, 1};
        const auto gained = fixture.RunSpatial({packed, model}, unpack, half);
        oklabLookError = checkLook(gained, [](float base) { return base * gain; }, "Transfer=2 (OkLab)");
        constants.Transfer = 1;
        const auto wrongTransfer = resolve(gained, false);
        const auto rawPixel = source.At(32, height / 2).r;
        checks.Expect(std::abs(wrongTransfer.At(32, height / 2).r - rawPixel * gain) > .01f,
            "linear RGB residual cannot satisfy the OkLab multiplicative oracle");
    }

    constants.Transfer = 0;
    const auto classic = resolve(unedited, false);
    const auto lumaContrast = [&](const Image& picture) {
        return std::abs(picture.At(32, height / 2).r - picture.At(33, height / 2).r);
    };
    checks.Expect(chromaContrast(classic) < .25f * chromaContrast(source),
        "negative control: Classic can lose native fine chroma even with no model edit");

    constants.Transfer = 1;
    constants.ReversibleMode = 2;
    constants.ReplaceDetailStrength = .5f;
    auto replaceUnpack = unpack;
    replaceUnpack.mode = 103;
    auto down = constants;
    down.Mode = DlssNrMode_Downsample;
    down.Width = layout.ordinaryW;
    down.Height = layout.ordinaryH;
    const auto reference = fixture.Run({encoded.primary}, down, half).primary;
    const auto replacePair = fixture.RunSpatial({packed, packed, reference}, replaceUnpack, half);
    const auto replacement = resolve(replacePair, false);
    checks.Expect(lumaContrast(replacement) < .95f * lumaContrast(source),
        "negative control: configured Replace cannot fully retain the native luma edge");
    std::cout << "Reduced FinishedPicture, native/Matched/OkLab/Classic chroma=" << chromaContrast(source) << '/'
              << chromaContrast(unchanged) << '/' << oklabContrast << '/' << chromaContrast(classic)
              << ", native/Replace luma=" << lumaContrast(source) << '/' << lumaContrast(replacement)
              << ", Matched/OkLab zero-edit max error=" << matchedError << '/' << oklabIdentityError
              << ", Matched/OkLab Look max error=" << matchedLookError << '/' << oklabLookError << '\n';
}

// Compile the actual output descriptor ownership and resolve bindings, then
// run production HLSL. Source permissions must never stand in for output flags.
bool ProductionResolveUav(bool sourceUav, bool separateInput, bool outputUav, bool cropColor)
{
    struct Resource {
        bool uav;
        D3D12_RESOURCE_DESC GetDesc() const {
            D3D12_RESOURCE_DESC desc {};
            desc.Flags = uav ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE;
            return desc;
        }
    } source {sourceUav}, destination {outputUav};
    auto* output = separateInput ? &destination : &source;
#include "colour-destination.inl"
    return targetSupportsUav;
}
void CurrentSourceResolve(Fixture& f, Checks& checks)
{
    for (unsigned path = 0; path < 4; ++path) for (bool hdr : {false, true})
        for (unsigned frame = 0; frame < 3; ++frame) for (unsigned variant = 0; variant < 3; ++variant)
        {
            const bool separateInput = path < 2;
            const bool sourceUav = path != 0 && path != 3;
            const bool outputUav = separateInput || sourceUav;
            const Image current({0.15f + 0.1f * frame, 0.28f, 0.19f, 0.37f});
            const Image answer({0.22f + 0.1f * frame, 0.32f, 0.23f, 0.37f});
            const Image stale({0.83f, 0.06f + 0.1f * frame, 0.77f, 0.91f});
            auto resolveParams = Settings(hdr ? 2u : 0u, !hdr);
            resolveParams.Mode = DlssNrMode_Resolve;
            if (variant == 0) resolveParams.ApplyModel = 0;
            if (variant == 2) resolveParams.LookStrength = 0.5f;
            auto inputs = FinalInputs(current, answer, resolveParams);
            // The fixture's default game encoding is linear. Its model proxy
            // is encoded separately, so raw game colour equals saved working colour.
            const Image gameCurrent = inputs[2];
            const struct { const Image* hdrCopy; } g_nr {&inputs[2]};
            const Image* target = separateInput ? &stale : &gameCurrent;
            const bool targetSupportsUav = ProductionResolveUav(sourceUav, separateInput, outputUav, false);
#include "colour-bindings.inl"
            checks.Expect(resolveTarget == (outputUav ? target : g_nr.hdrCopy) &&
                          resolveOriginal == (outputUav ? g_nr.hdrCopy : target) &&
                          resolveParams.OriginalIsGameColour == (outputUav ? 0u : 1u),
                          "resolve binds the actual destination and this source's saved original");
            auto expectedParams = resolveParams; expectedParams.OriginalIsGameColour = 0;
            const auto expected = f.Run(FinalInputs(current, answer, expectedParams), expectedParams).primary;
            inputs[2] = *resolveOriginal;
            checks.ImageEquals(f.Run(inputs, resolveParams).primary, expected,
                "no previous private colour in final resolve source=" + std::to_string(frame) +
                " path=" + std::to_string(path) + " hdr=" + std::to_string(hdr) +
                " variant=" + std::to_string(variant));
        }
    checks.Expect(!ProductionResolveUav(false, false, false, false), "in-place non-UAV still uses legal copy-back");
    checks.Expect(ProductionResolveUav(false, false, false, true), "cropped private surface is writable");
}
Image Layer(Fixture& f, const Image& base, const Image& answer, const Constants& settings)
{
    auto c = settings;
    c.Mode = DlssNrMode_LayerLook;
    return f.Run(LayerInputs(base, answer), c).primary;
}
Image Decode(const Image& image, const Constants& c)
{
    Image out = image;
    for (auto& p : out.pixels) p = Working(p, c.ReversibleMode, c.Passthrough != 0);
    return out;
}
Image Pattern(bool answer)
{
    Image out;
    for (UINT y = 0; y < kHeight; ++y)
        for (UINT x = 0; x < kWidth; ++x)
        {
            const float v = ((x / 3 + y / 2) % 2 == 0) ? 0.28f : 0.58f;
            out.At(x,y) = answer ? Pixel{v * 1.05f, v * 0.86f, v * 1.10f, 0.37f}
                                : Pixel{v, v * 0.95f, v * 0.90f, 0.37f};
        }
    return out;
}
struct RegionConfig
{
    template <typename T> struct Option { T v; T value_or_default() const { return v; } };
    Option<bool> DlssNrSkinProtection{true}, DlssNrSkinFaithful{false}, DlssNrShowSkinMask{false},
        DlssNrSkinToneEnabled{true};
    Option<int> DlssNrSkinTargetRgb{-1};
    std::array<Option<int>, 3> DlssNrExtraSkinTargets{{{-1}, {-1}, {-1}}};
    Option<float> DlssNrSkinTargetRange{.12f};
    Option<float> DlssNrSkinDetail{1}, DlssNrSkinColour{1}, DlssNrEnvironmentDetail{1}, DlssNrEnvironmentColour{1};
};

void OutsideRangeAndSkin(Fixture& f, Checks& checks)
{
    using namespace DlssNr::LayerLook;
    for (float strength : {-2.0f, 3.5f})
    {
        auto c = Settings(0, true);
        Profile p; p.enabled = true;
        for (unsigned i=0; i<Parameters.size(); ++i) p.values[i] = Parameters[i].neutral;
        p.values[0] = Sanitize(strength, Parameters[0]);
        DlssNrLook::Fill(c, p);
        checks.Expect(c.LookStrength == strength, "outside rail reaches production GPU constants");
        const float expected = .25f * std::exp2(strength);
        checks.ImageEquals(Layer(f, Image({.25f,.25f,.25f,.37f}), Image({.5f,.5f,.5f,.37f}), c),
            Image({expected,expected,expected,.37f}), "outside rail has unclamped shader contribution");
    }
    RegionConfig cfg;
    const Image base({.3f,.2f,.1f,.37f}), model({.36f,.24f,.12f,.37f});
    auto c = Settings(0, true); c.Mode = DlssNrMode_Resolve; c.OriginalIsGameColour = 1;
    c.ShowSkinMask = 1; c.SkinProtection = 1;
    const float mask = f.Run({base,model,base,Image(),Image(),Image()}, c).primary.Probe().r;
    checks.Expect(mask > .9f, "skin fixture selects the actual production colour mask");
    for (float value : {-1.0f, 10.0f, 20.0f})
    {
        cfg.DlssNrSkinDetail.v = value; cfg.DlssNrSkinColour.v = value;
        DlssNrLook::FillRegions(c, cfg);
        checks.Expect(c.SkinDetail == value && c.SkinColour == value, "skin -1..20 reaches shared backend constants");
        const float factor = 1 + mask * (value - 1);
        const Pixel expected{.3f + .06f*factor,.2f + .04f*factor,.1f + .02f*factor,.37f};
        checks.PixelEquals(f.Run({base,model,base,Image(),Image(),Image()}, c).primary.Probe(),
            expected, "skin extended range changes actual resolved pixels");
        checks.Expect(DlssNr::Profiles::BoundedSkinScalar(value) == value, "model skin scalar preserves extended range");
    }
}

void FaithfulSkin(Fixture& f, Checks& checks)
{
    constexpr std::array<Pixel, 6> palette {{
        {.90f, .76f, .68f, .37f}, // pale skin
        {.56f, .40f, .28f, .37f}, // warm wood: no material identity can be inferred from RGB
        {.90f, .91f, .94f, .37f}, // cool white
        {.41f, .49f, .18f, .37f}, // vegetation
        {.08f, .04f, .02f, .37f}, // very dark warm colour
        {.92f, .38f, .08f, .37f}, // saturated orange
    }};
    // Display RGB sampled from the Star Rail portrait: cheek, shoulder,
    // skin in shadow, hair, cloth, and a saturated red control.
    constexpr std::array<Pixel, 6> portrait {{
        {225/255.f,185/255.f,181/255.f,.37f}, {230/255.f,195/255.f,197/255.f,.37f},
        {116/255.f,76/255.f,72/255.f,.37f}, {96/255.f,82/255.f,143/255.f,.37f},
        {26/255.f,16/255.f,62/255.f,.37f}, {1.f,.1f,.1f,.37f},
    }};
    constexpr Pixel recoloured {.18f, .42f, .53f, .37f};
    const auto luminance = [](Pixel p) { return .2126 * p.r + .7152 * p.g + .0722 * p.b; };
    Image sdrMask;
    for (bool sdr : {true, false})
    {
        auto c = Settings(2, sdr); // Replace cleanly isolates region composition from the transfer blend.
        c.Mode = DlssNrMode_Resolve;
        c.WhitePoint = sdr ? 1.0f : 2.5f;
        const auto scene = [&](Pixel rgb) {
            if (sdr) return rgb;
            return Pixel{static_cast<float>(SrgbLight(rgb.r) * c.WhitePoint),
                         static_cast<float>(SrgbLight(rgb.g) * c.WhitePoint),
                         static_cast<float>(SrgbLight(rgb.b) * c.WhitePoint), rgb.a};
        };
        const auto proxy = [&](Pixel rgb) {
            if (sdr) return rgb;
            return Pixel{static_cast<float>(Storage(SrgbLight(rgb.r), c.ReversibleMode, sdr)),
                         static_cast<float>(Storage(SrgbLight(rgb.g), c.ReversibleMode, sdr)),
                         static_cast<float>(Storage(SrgbLight(rgb.b), c.ReversibleMode, sdr)), rgb.a};
        };
        const auto light = [&](Pixel rgb) {
            if (!sdr) return rgb;
            return Pixel{static_cast<float>(SrgbLight(rgb.r)), static_cast<float>(SrgbLight(rgb.g)),
                         static_cast<float>(SrgbLight(rgb.b)), rgb.a};
        };
        Image source, base, answer(proxy(recoloured));
        for (UINT y = 0; y < kHeight; ++y)
            for (UINT x = 0; x < kWidth; ++x)
            {
                const auto rgb = (y < kHeight / 2 ? palette : portrait).at(x / 4);
                source.At(x, y) = scene(rgb);
                base.At(x, y) = proxy(rgb);
            }
        const Inputs input {base, answer, source, Image(), Image(), Image()};
        const auto run = [&] { return f.Run(input, c).primary; };
        const auto baseline = run();
        RegionConfig cfg;
        cfg.DlssNrSkinFaithful.v = true;
        cfg.DlssNrSkinProtection.v = false;
        DlssNrLook::FillRegions(c, cfg);
        checks.ImageExact(run(), baseline, "faithful preference is dormant when region controls are off");
        cfg.DlssNrSkinProtection.v = true;
        cfg.DlssNrShowSkinMask.v = true;
        DlssNrLook::FillRegions(c, cfg);
        const auto mask = run();
        checks.Expect(mask.At(2, 4).r / c.WhitePoint > .97f && mask.At(6, 4).r / c.WhitePoint > .90f,
            "Oklab mask selects pale skin and can include similarly coloured material");
        checks.Expect(mask.At(10, 4).r == 0 && mask.At(14, 4).r == 0 && mask.At(18, 4).r == 0 &&
            mask.At(22, 4).r / c.WhitePoint < .30f, "white, green, deep shadow and saturated orange are rejected or downweighted");
        for (UINT i = 0; i < portrait.size(); ++i)
        {
            const float weight = mask.At(i * 4 + 2, 12).r / c.WhitePoint;
            checks.Expect(i < 3 ? weight > .90f : weight < .01f,
                "portrait mask covers rose cheek, shoulder and shadow while rejecting hair, cloth and red");
        }
        if (sdr) sdrMask = mask;
        else for (UINT x = 2; x < kWidth; x += 4)
            checks.Expect(Near(mask.At(x, 4).r / c.WhitePoint, sdrMask.At(x, 4).r),
                "HDR normalized-light mask matches the equivalent SDR colour");

        cfg.DlssNrSkinTargetRgb.v = 0x60528F; // hair swatch
        cfg.DlssNrSkinTargetRange.v = .02f;
        DlssNrLook::FillRegions(c, cfg);
        const auto selected = run();
        checks.Expect(selected.At(14, 12).r / c.WhitePoint > .99f && selected.At(2, 12).r == 0,
            "custom colour replaces built-in skin selection in both working domains");
        const auto oneTargetRevision = DlssNrLook::Revision(c);
        cfg.DlssNrExtraSkinTargets[0].v = 0xE1B9B5; // cheek swatch
        DlssNrLook::FillRegions(c, cfg);
        const auto combined = run();
        checks.Expect(combined.At(14, 12).r / c.WhitePoint > .99f &&
                      combined.At(2, 12).r / c.WhitePoint > .99f && combined.At(18, 12).r == 0 &&
                      DlssNrLook::Revision(c) != oneTargetRevision, "both custom colours contribute to one mask");
        cfg.DlssNrSkinTargetRgb.v = -1;
        DlssNrLook::FillRegions(c, cfg);
        checks.Expect(run().At(2, 12).r / c.WhitePoint > .99f && run().At(14, 12).r == 0,
            "deleting the first colour leaves the remaining swatch active");
        cfg.DlssNrSkinTargetRgb.v = 0x60528F;
        cfg.DlssNrExtraSkinTargets[0].v = -1;
        cfg.DlssNrSkinTargetRange.v = .50f;
        DlssNrLook::FillRegions(c, cfg);
        checks.Expect(run().At(10, 4).r > selected.At(10, 4).r, "wider custom tolerance includes nearby shades");
        cfg.DlssNrSkinTargetRgb.v = -1;
        cfg.DlssNrShowSkinMask.v = false;
        DlssNrLook::FillRegions(c, cfg);
        const Pixel faithful = light(run().At(2, 4));
        const Pixel original = light(source.At(2, 4));
        const Pixel unprotected = light(baseline.At(2, 4));
        const auto edit = [&](Pixel p) { return std::log2(luminance(p) / luminance(original)); };
        const auto chromaError = [&](Pixel p) { return std::abs(p.r / luminance(p) - original.r / luminance(original)); };
        checks.Expect(chromaError(faithful) < .30 * chromaError(unprotected) && edit(faithful) < -.05 &&
            std::abs(edit(faithful)) < .70 * std::abs(edit(unprotected)),
            "faithful skin retains most source chromaticity and some NR light change");
        checks.PixelEquals(run().At(10, 4), baseline.At(10, 4), "eye-white fixture keeps the normal NR edit");

        cfg.DlssNrSkinToneEnabled.v = false;
        cfg.DlssNrSkinDetail.v = 2.0f;
        DlssNrLook::FillRegions(c, cfg);
        const float atTwo = static_cast<float>(edit(light(run().At(2, 4))));
        cfg.DlssNrSkinDetail.v = 20.0f;
        DlssNrLook::FillRegions(c, cfg);
        const Pixel stronger = light(run().At(2, 4));
        checks.Expect(edit(stronger) < atTwo - .10 && edit(stronger) > -1.06 && chromaError(stronger) < .0002,
            "skin light 2 to 20 changes pixels within the soft limit while the colour toggle preserves chromaticity");
        cfg.DlssNrSkinDetail.v = 0.0f;
        DlssNrLook::FillRegions(c, cfg);
        checks.PixelEquals(run().At(2, 4), source.At(2, 4), "both skin edit strengths off restore original RGBA");
    }
}

void ResolvePreservesModelLighting(Fixture& fixture, Checks& checks)
{
    const Image source({.4f,.4f,.4f,.37f});
    auto settings = Settings(0, true);
    settings.Mode = DlssNrMode_Resolve;
    for (float value : {.1f,.4f,.41f,.8f})
    {
        const Image model({value,value,value,.9f});
        const auto inputs = FinalInputs(source, model, settings);
        checks.PixelEquals(fixture.Run(inputs,settings).primary.Probe(), {value,value,value,.37f},
                           "resolve retains the signed model edit and source alpha");
    }
    const Image grass({.10f,.42f,.20f,.37f});
    for (const float green : {.11f,.78f})
    {
        const Image model({.10f,green,.20f,.9f});
        const auto inputs = FinalInputs(grass, model, settings);
        checks.PixelEquals(fixture.Run(inputs,settings).primary.Probe(), {.10f,green,.20f,.37f},
                           "resolve retains a strong single-channel grass edit");
    }
}

void CompositionOwnership(Fixture& fixture, Checks& checks)
{
    const Image source({.25f,.25f,.25f,.37f}), model({.5f,.5f,.5f,.7f});
    auto settings = Settings(0, true);
    settings.LookStrength = .5f;
    const auto layer = Layer(fixture, source, model, settings);
    settings.Mode = DlssNrMode_Resolve;
    const auto resolve = [&](const Image& answer) {
        return fixture.Run(FinalInputs(source, answer, settings), settings).primary;
    };
    const auto globalOnly = resolve(model);
    checks.PixelEquals(globalOnly.Probe(), {std::sqrt(.125f),std::sqrt(.125f),std::sqrt(.125f),.37f},
        "single half-strength global Look in the final working domain");
    settings.LookMode = 0;
    checks.ImageEquals(resolve(layer),globalOnly,"consumed layer Look is not repeated by resolve");
    const Image colour({.15f,.48f,.20f,.7f});
    const auto fullColour = resolve(colour);
    settings.ColourStrength = 0;
    const auto mono = resolve(colour).Probe();
    checks.Expect(std::abs(mono.r-mono.g)<kEpsilon && std::abs(mono.g-mono.b)<kEpsilon &&
        std::abs(fullColour.Probe().r-fullColour.Probe().g)>.1f, "composed colour follows its final slider");
    settings.TransferStrength = 0;
    checks.ImageEquals(resolve(colour),source,"zero transfer keeps the source at neutral colour");
    settings.ReversibleMode = 2;
    const auto replace = resolve(colour);
    settings.ColourStrength = 2; settings.TransferStrength = 2;
    checks.ImageExact(resolve(colour),replace,"replace ignores both composed-only sliders");
}

void HighlightResponse(Fixture& fixture, Checks& checks)
{
    for (const bool passthrough : {false, true})
    {
        auto settings = Settings(2, passthrough);
        for (const float luminance : {0.18f, 0.75f})
        {
            const auto gray = [&](float value) {
                const auto code = static_cast<float>(Storage(value, 2, passthrough));
                return Image({code, code, code, .37f});
            };
            const auto source = gray(luminance);
            for (const float modelGain : {0.8f, 1.0f, 1.2f})
            {
                const auto answer = gray(luminance * modelGain);
                for (const float highlights : {0.f, 1.f, 2.f})
                {
                    settings.LookHighlights = highlights;
                    settings.Mode = DlssNrMode_Resolve;
                    const auto amount = 1.f + (highlights - 1.f) * luminance * luminance;
                    const auto expected = luminance * std::pow(modelGain, amount);
                    const Pixel expectedPixel{expected, expected, expected, .37f};
                    checks.PixelEquals(fixture.Run(FinalInputs(source, answer, settings), settings).primary.Probe(),
                        expectedPixel, "final highlights scale only the existing edit in the source brightness zone");
                    checks.PixelEquals(Decode(Layer(fixture, source, answer, settings), settings).Probe(),
                        expectedPixel, "per-layer highlights scale the edit in working light");
                }
            }
        }
    }
}

void AnalyticAndEndpoints(Fixture& f, Checks& checks)
{
    for (bool passthrough : {false, true}) for (unsigned mode = 0; mode < 8; ++mode)
    {
        auto c = Settings(mode, passthrough);
        const std::string tag = "mode=" + std::to_string(mode) + " passthrough=" + std::to_string(passthrough);
        Image base({0.25f,0.25f,0.25f,0.37f}), answer({0.5f,0.5f,0.5f,0.37f});
        checks.ImageExact(Layer(f, base, answer, c), answer, "neutral exact " + tag);
        c.LookMode = 0;
        checks.ImageExact(Layer(f, base, answer, c), answer, "disabled exact " + tag);
        c.LookMode = 1; c.LookStrength = 0;
        checks.ImageExact(Layer(f, base, answer, c), base, "zero exact " + tag);
        c.LookStrength = 0.5f;
        const double lo = Working(base.Probe(), mode, passthrough).r;
        const double hi = Working(answer.Probe(), mode, passthrough).r;
        const float expected = static_cast<float>(Storage(std::sqrt(lo * hi), mode, passthrough));
        checks.ImageEquals(Layer(f, base, answer, c), Image({expected,expected,expected,0.37f}),
                           "half strength is geometric mean in final working domain " + tag);
        c.LookStrength = 1; c.LookMaxBrighten = 0.7f;
        const double ev = std::log2(hi / lo);
        const double bounded = 0.7 * (1.0 - std::exp(-ev / 0.7));
        const float capped = static_cast<float>(Storage(lo * std::exp2(bounded), mode, passthrough));
        checks.ImageEquals(Layer(f, base, answer, c), Image({capped,capped,capped,0.37f}),
                           "soft EV ceiling in final working domain " + tag);
        c.LookMaxBrighten = 0; c.LookMaxDarken = 0.7f;
        const double dark = -0.7 * (1.0 - std::exp(-ev / 0.7));
        const float floored = static_cast<float>(Storage(hi * std::exp2(dark), mode, passthrough));
        checks.ImageEquals(Layer(f, answer, base, c), Image({floored,floored,floored,0.37f}),
                           "soft darkening EV floor " + tag);
        c.LookMaxDarken = 0; c.LookStrength = 0.6f;
        checks.ImageEquals(Layer(f, base, base, c), base, "zero residual stays zero " + tag);
        // Hybrid Replace's inverse is identity below 0.75 LIGHT. These stored
        // values cross that knee, so an sRGB-only fix cannot pass by accident.
        const Image highlightBase({0.91f,0.91f,0.91f,0.37f});
        const Image highlightAnswer({0.96f,0.96f,0.96f,0.37f});
        c.LookStrength = 0.5f;
        const double highLo = Working(highlightBase.Probe(), mode, passthrough).r;
        const double highHi = Working(highlightAnswer.Probe(), mode, passthrough).r;
        const float highExpected = static_cast<float>(Storage(std::sqrt(highLo * highHi), mode, passthrough));
        checks.ImageEquals(Layer(f, highlightBase, highlightAnswer, c),
            Image({highExpected,highExpected,highExpected,0.37f}), "highlight inverse/forward pair " + tag);
        auto domain = Settings(7, !passthrough);
        DlssNrLook::FillWorkingDomain(domain, c);
        checks.Expect(domain.Passthrough == c.Passthrough && domain.ReversibleMode == mode &&
                      domain.LookStrength == 1, "caller copies only domain " + tag);
    }
    auto c = Settings(2, true);
    const Image base({0.7f,0.4f,0.2f,0.37f}), wide({1.3f,0.6f,0.2f,0.37f});
    checks.ImageExact(Layer(f, base, wide, c), wide, "passthrough neutral does not cube-clamp HDR-like values");
    c.LookStrength = 0.5f;
    const auto out = Layer(f, base, wide, c);
    checks.Expect(out.Probe().r > 0.7f && out.Probe().a == 0.37f, "passthrough nonneutral retains alpha and signal");
    c = Settings(4, false);
    Image extreme({0.9999f,0.9998f,0.9f,0.37f});
    checks.ImageExact(Layer(f, base, extreme, c), extreme, "neutral avoids Replace inverse pole round trip");
    c.LookStrength = 0;
    checks.ImageExact(Layer(f, base, extreme, c), base, "zero avoids Replace inverse pole round trip");
}

// Compare to the final compositor itself, with its original deliberately set
// to the current layer base in the final working domain. Other composition
// controls remain at identity; no CPU implementation of Look is the oracle.
void LayerFinalParity(Fixture& f, Checks& checks)
{
    const auto base = Pattern(false), answer = Pattern(true);
    for (bool passthrough : {false, true}) for (unsigned mode = 0; mode < 8; ++mode)
        for (unsigned variant = 0; variant < 6; ++variant)
        {
            auto c = Settings(mode, passthrough);
            if (variant == 0) c.LookStrength = 0.6f;
            if (variant == 1) {c.LookColour = 0.4f; c.LookHue = 1.2f; c.LookMaxColour = 0.4f;}
            if (variant == 2) {c.LookTone = 0.5f; c.LookDetail = 1.3f; c.LookDetailRadius = 2.3f;}
            if (variant == 3) {c.LookHalo = 0.7f; c.LookHaloBrightSide = 0.6f; c.LookDetailRadius = 3.2f;}
            if (variant == 4) {c.LookShadows = 0.6f; c.LookMidtones = 1.2f; c.LookHighlights = 0.8f;}
            if (variant == 5) {c.LookMaxBrighten = 0.7f; c.LookMaxDarken = 0.8f; c.LookBrighten = 0.9f;}
            const auto layer = Decode(Layer(f, base, answer, c), c);
            c.Mode = DlssNrMode_Resolve;
            const auto final = f.Run(FinalInputs(base, answer, c), c).primary;
            checks.ImageEquals(layer, final, "layer/final working-domain parity " + std::to_string(mode) +
                "/" + std::to_string(passthrough) + "/" + std::to_string(variant));
        }
    // Exercise the existing mode-14 mask branch with an explicitly supplied
    // same-size fixture texture. This is no authorization for a runtime mask.
    auto c = Settings(2, false); c.Mode = DlssNrMode_LayerLook; c.LookStrength = 0;
    c.LayerLookFlags = DlssNrLayerLook_ProtectUi;
    checks.ImageEquals(f.Run(LayerInputs(base, answer, Image({1,0,0,0})), c).primary, answer,
                       "explicit protected pixels preserve pre-Look answer");
    checks.ImageEquals(f.Run(LayerInputs(base, answer, Image()), c).primary, base,
                       "unprotected pixels apply zero strength");
}

void FinalCompatibility(Fixture& current, Fixture& baseline, Checks& checks)
{
    const auto base = Pattern(false), answer = Pattern(true);
    for (bool passthrough : {false,true}) for (unsigned mode = 0; mode < 8; ++mode)
        for (unsigned variant = 0; variant < 14; ++variant)
        {
            auto c = Settings(mode, passthrough); c.Mode = DlssNrMode_Resolve;
            c.LookStrength = 0.7f; c.LookTone = 0.6f; c.LookDetail = 1.3f;
            c.LookHalo = 0.4f; c.LookHaloBrightSide = 0.5f; c.LookDetailRadius = 2.7f;
            c.LookColour = 0.6f; c.LookHue = 1.2f; c.LookMaxBrighten = 0.8f; c.LookMaxColour = 0.5f;
            if (variant == 1) c.LookMode = 0;
            if (variant == 2) c.LookStrength = 0;
            if (variant == 3) c.TransferStrength = 0.3f;
            if (variant == 4) c.ColourStrength = 0;
            if (variant == 5) {c.SkinProtection = 1; c.SkinDetail = 0.4f; c.SkinColour = 0.3f;
                              c.EnvironmentDetail = 0.8f; c.EnvironmentColour = 0.6f;}
            if (variant == 6) {c.CompareMode = 1; c.CompareZoom = 1.2f;}
            if (variant == 7) {c.CompareMode = 2; c.CompareSplit = 0.4f;}
            if (variant == 8) c.ApplyModel = 0;
            if (variant == 9) c.DebugView = 2;
            if (variant == 10) {c.Transfer = 1; c.ModelWorkScale = 0.5f; c.ReplaceDetailStrength = 0.5f;}
            if (variant == 11) {c.WhitePoint = 2.3f; c.MaxRatio = 1.1f;}
            if (variant == 12) {c.InputEncoding = 3; c.OriginalIsGameColour = 1;}
            if (variant == 13) {c.InputEncoding = 4; c.OriginalIsGameColour = 1;}
            auto inputs = FinalInputs(base, answer, c);
            checks.ImageEquals(current.Run(inputs, c).primary, baseline.Run(inputs, c).primary,
                "unchanged legacy final resolve " + std::to_string(mode) + "/" +
                std::to_string(passthrough) + "/" + std::to_string(variant));
        }
}
std::string ReadSource(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("Cannot read shader: " + path.string());
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}
} // namespace


// Ordinary source-output passthrough must not lose history to parameters that
// no encode/resize/resolve pixel reads. Test the production HLSL as well as its
// history-only key; transformed HDR and divider remain distinct negative controls.
void ExposureIndependentHistory(Fixture& f, Checks& checks)
{
    using namespace DlssNrHistoryExposure;
    for(unsigned encoding:{0u,3u}) for(unsigned reversible:{0u,1u,2u}) {
        Input domain;domain.feedback=domain.sourceOutput=true;domain.linearHdr=false;
        domain.inputEncoding=encoding;domain.colourEncoding=encoding==3?3:0;domain.encodingKnown=false;
        auto encode=Settings(reversible,true);encode.Mode=DlssNrMode_Encode;encode.InputEncoding=encoding;
        encode.PreExposure=1.25f;domain.preExposure=encode.PreExposure;
        checks.Expect(Independent(domain,encode),"ordinary source passthrough has an exposure-independent domain");
        const auto canonical=CanonicalEncoding(encode);
        checks.Expect(std::memcmp(&encode,&canonical,sizeof(encode))!=0,"history canonicalization uses a separate copy");
        Image game;for(UINT y=0;y<game.height;++y)for(UINT x=0;x<game.width;++x)
            game.At(x,y)={.1f+x*.013f,.05f+y*.021f,.15f+((x+2*y)%9)*.047f,1};
        Image expectedEncode,expectedProxy,expectedResolve;
        for(unsigned variant=0;variant<5;++variant) {
            auto c=encode;c.WhitePoint=variant?float(variant)*7.f:1.f;
            c.UseGameExposure=variant%2;c.UseExposureWhitePoint=1;
            c.ExposurePreMul=variant?float(variant)*3:0;c.ExposureBaseScale=3+float(variant);
            c.ExposureTrim=2+float(variant);c.ExposureTrimAnchorCount=2;c.ExposureTrimPreview=variant%2;
            c.ExposureTrimAnchorExposure0=.1f+variant;c.ExposureTrimAnchorTrim0=.2f+variant;
            c.ExposureTrimAnchorExposure1=7+float(variant);c.ExposureTrimAnchorTrim1=8+float(variant);
            c.AutoExposureShadowProtection=variant*25.f;
            const auto normalized=CanonicalEncoding(c);
            checks.Expect(std::memcmp(&canonical,&normalized,sizeof(canonical))==0,"unused exposure changes preserve history key");
            checks.Expect(canonical.PreExposure==encode.PreExposure&&canonical.ReversibleMode==reversible,
                "producer pre-exposure and reversible mode remain in history key");
            const float values[]{.125f,8,0,std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity()};
            const Image exposure({values[variant],values[variant],values[variant],1},1,1);
            const auto encoded=f.Run({game,Image(),Image(),Image(),exposure,Image()},c);
            auto down=c;down.Mode=DlssNrMode_Downsample;down.Width/=2;down.Height/=2;
            const auto proxy=f.Run({encoded.primary,Image(),Image(),Image(),exposure,Image()},down).primary;
            auto answer=proxy;for(auto& p:answer.pixels){p.r+=.03f;p.g+=.02f;p.b+=.01f;}
            auto resolve=c;resolve.Mode=DlssNrMode_Resolve;resolve.ModelWorkScale=.5f;
            const auto output=f.Run({proxy,answer,encoded.colourDepth,Image(),exposure,Image()},resolve).primary;
            if(!variant){expectedEncode=encoded.primary;expectedProxy=proxy;expectedResolve=output;}
            else {checks.ImageEquals(encoded.primary,expectedEncode,"encode does not read exposure in passthrough");
                checks.ImageEquals(proxy,expectedProxy,"resize does not read exposure in passthrough");
                checks.ImageEquals(output,expectedResolve,"resolve does not read exposure in ordinary passthrough");}
        }
        for(unsigned negative=0;negative<15;++negative) {
            auto d=domain;auto c=encode;
            switch(negative){case 0:d.feedback=false;break;case 1:d.sourceOutput=false;break;
            case 2:d.beforeUpscale=true;break;case 3:d.nativePreSr=true;break;case 4:d.finishedPicture=true;break;
            case 5:d.linearHdr=true;break;case 6:d.spatial=true;break;case 7:d.compare=1;break;case 8:d.debug=1;break;
            case 9:c.Passthrough=0;break;case 10:d.inputEncoding=c.InputEncoding=4;d.colourEncoding=4;break;
            case 11:d.preExposure=0;break;case 12:d.preExposure=std::nanf("");break;
            case 13:c.Mode=DlssNrMode_Resolve;break;case 14:c.InputEncoding=encoding==0?3:0;break;}
            checks.Expect(!Independent(d,c),"unproven or exposure-dependent domain retains exact gate");
        }
        auto changed=domain;changed.colourEncoding=2;checks.Expect(Domain(domain)!=Domain(changed),"unknown and declared sRGB are distinct histories");
        changed=domain;changed.encodingKnown=!domain.encodingKnown;checks.Expect(Domain(domain)!=Domain(changed),"producer declaration changes history domain");
        changed=domain;changed.encodingForced=true;checks.Expect(Domain(domain)!=Domain(changed),"forced encoding changes history domain");
        auto c=canonical;c.PreExposure+=.5f;checks.Expect(std::memcmp(&canonical,&c,sizeof(c))!=0,"producer pre-exposure changes history key");
        c=canonical;c.ReversibleMode+=1;checks.Expect(std::memcmp(&canonical,&c,sizeof(c))!=0,"reversible mode changes history key");
    }
}

void FusedLayerFeedback(Fixture& f, Checks& checks)
{
    Image base({.25f, .5f, .75f, .4f}), raw({.52f, .67f, .34f, .125f}), mask({0, 0, 0, 1});
    for (unsigned y = 0; y < kHeight; ++y)
        for (unsigned x = 0; x < kWidth; ++x)
        {
            const auto px = static_cast<float>(x), py = static_cast<float>(y);
            base.At(x, y).r = .06f + .0751f * px;
            raw.At(x, y) = {-.18f + .1207f * px, .42f + .151f * py, .63f - .0397f * px, .1f + .045f * px};
            mask.At(x, y).r = (x + y) % 2 ? 1.f : 0.f;
        }
    raw.At(1, 0).r = std::numeric_limits<float>::infinity();
    raw.At(3, 0).g = std::nanf("");
    base.At(4, 0).g = std::nanf("");
    for (auto format : {DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT})
    {
        TextureStorage storage;
        storage.output = storage.inputs[0] = storage.inputs[1] = format;
        for (unsigned look = 0; look < 4; ++look)
        {
            auto c = Settings(2, look == 3);
            c.Mode = DlssNrMode_LayerLook;
            if (look == 1) c.LookStrength = 0;
            if (look >= 2) { c.LookTone = 1.4f; c.LookDetail = .75f; c.LookHalo = .4f; }
            for (const bool protectUi : {false, true})
            {
                c.LayerLookFlags = protectUi ? static_cast<uint32_t>(DlssNrLayerLook_ProtectUi) : 0u;
                const auto looked = f.Run({raw, base, Image(), Image(), mask, Image()}, c, storage).primary;
                for (float feedback : {0.0f, .47f, 1.0f})
                {
                    auto clamp = c;
                    clamp.Mode = DlssNrMode_ClampProxy;
                    clamp.PassFeedback = feedback;
                    const auto expected = f.Run({looked, base, Image(), Image(), Image(), Image()}, clamp, storage).primary;
                    auto fused = c;
                    fused.PassFeedback = feedback;
                    fused.LayerLookFlags |= DlssNrLayerLook_Feedback;
                    if (format == DXGI_FORMAT_R16G16B16A16_FLOAT) fused.LayerLookFlags |= DlssNrLayerLook_FeedbackHalf;
                    const auto actual = f.Run({raw, base, Image(), Image(), mask, Image()}, fused, storage).primary;
                    if (format == DXGI_FORMAT_R16G16B16A16_FLOAT)
                        checks.ImageExact(actual, expected, "fused Look preserves typed half write, mask, feedback and alpha");
                    else
                        checks.ImageEquals(actual, expected, "fused float Look and feedback match separate passes");
                }
            }
        }
    }
}

void SceneDomainHistory(Fixture& f, Checks& checks)
{
    using namespace DlssNrHistoryExposure;
    auto c = Settings(0, false); c.Mode = DlssNrMode_HistoryScene;
    Input domain; domain.feedback = domain.sourceOutput = domain.finishedPicture = true;
    auto encode = c; encode.Mode = DlssNrMode_Encode;
    checks.Expect(SceneDomain(domain, encode), "finished linear HDR admits post-resolve scene history");
    domain.spatial = true;
    checks.Expect(SceneDomain(domain, encode), "packed HDR is a post-unpack scene history candidate");
    domain.linearHdr = false; encode.Passthrough = 1;
    checks.Expect(SceneDomain(domain, encode), "packed passthrough uses the post-resolve scene grid too");
    auto finished = domain;
    finished.sourceOutput = false;
    checks.Expect(!SceneDomain(finished, encode), "packed finished picture requires authenticated scene output");
    finished.verifiedFinishedScene = true;
    checks.Expect(SceneDomain(finished, encode), "current SR output reconstructs after spatial unpack");
    domain.linearHdr = true; domain.spatial = false; encode.Passthrough = 0;
    checks.Expect(!Independent(domain, encode), "HDR never bypasses the ordinary proxy exposure gate");
    for (unsigned n=0; n<8; ++n)
    {
        auto d=domain; auto e=encode;
        switch(n) {case 0:d.sourceOutput=false;break;case 1:d.beforeUpscale=true;break;
        case 2:d.nativePreSr=true;break;case 3:d.feedback=false;break;case 4:d.compare=1;break;
        case 5:d.debug=1;break;case 6:e.Passthrough=1;break;case 7:d.preExposure=0;break;}
        checks.Expect(!SceneDomain(d,e), "unsupported placement retains refusal");
    }
    Image raw, current;
    for (UINT y=0;y<kHeight;++y) for (UINT x=0;x<kWidth;++x)
    {
        raw.At(x,y)={.1f+x*.07f,.02f+y*.11f,.15f+((x+2*y)%9)*2.f,1};
        current.At(x,y)={.07f+x*.071f,.01f+y*.107f,.18f+((x+2*y)%9)*2.1f,.15f+x*.02f};
    }
    c.Width=kWidth/2; c.Height=kHeight/2;
    TextureStorage half; half.output=DXGI_FORMAT_R16G16B16A16_FLOAT;
    Image expectedRaw, expectedFresh;
    const float exposures[]{.125f,8.f,0.f,std::nanf(""),std::numeric_limits<float>::infinity()};
    for (unsigned n=0;n<5;++n)
    {
        c.UseExposureWhitePoint=1; c.WhitePoint=1+n*7.f; c.DebugScale=c.WhitePoint;
        const auto key=SceneEncoding(c);
        auto reference=c;reference.WhitePoint=1;reference.DebugScale=1;
        const auto referenceKey=SceneEncoding(reference);
        checks.Expect(std::memcmp(&key,&referenceKey,sizeof(key))==0,"HDR debug white point cannot reset scene-domain history");
        const Image exposure({exposures[n],0,0,1},1,1);
        const auto pair=f.Run({raw,current,raw,Image(),exposure,Image()},c,half);
        if (!n) {expectedRaw=pair.primary;expectedFresh=pair.colourDepth;}
        else {
            checks.ImageExact(pair.primary,expectedRaw,"scene raw ignores changing/invalid internal exposure");
            checks.ImageExact(pair.colourDepth,expectedFresh,"resolved scene ignores changing/invalid internal exposure");
        }
        auto compose=c;compose.Mode=DlssNrMode_HistoryCompose;compose.Width=kWidth;compose.Height=kHeight;
        checks.ImageExact(f.Run({pair.colourDepth,pair.colourDepth,current,Image(),exposure,Image()},compose).primary,
            current,"zero history delta preserves full-resolution pixels and alpha exactly");
    }
    auto sample = c;
    sample.sceneDepth = {0,0,kWidth,kHeight,0,0,1,.03f};
    Image sampleRaw({},kWidth,kHeight), sampleFresh({},kWidth,kHeight), sampleDepth({.25f,0,0,0},kWidth,kHeight);
    for (UINT y=0;y<kHeight;++y) for (UINT x=0;x<kWidth;++x)
    {
        sampleRaw.At(x,y)={.1f+.02f*x,.2f+.01f*y,.3f+.005f*(x+y),1};
        sampleFresh.At(x,y)={.2f+.01f*x,.1f+.02f*y,.4f+.003f*(x+y),1};
    }
    sampleDepth.At(4,4).r=.9f;
    TextureStorage sampleStorage;
    const auto admitted=f.Run({sampleRaw,sampleFresh,sampleRaw,sampleDepth,Image(),Image()},sample,sampleStorage);
    auto averageTap=[](const Image& image)
    {
        Pixel result{};
        for (const auto [x,y] : {std::pair{5u,4u},std::pair{4u,5u},std::pair{5u,5u}})
        {
            const auto value=image.At(x,y);
            result.r+=value.r/3;result.g+=value.g/3;result.b+=value.b/3;
        }
        return Pixel{std::log2(1+result.r),std::log2(1+result.g),std::log2(1+result.b),1};
    };
    checks.PixelEquals(admitted.primary.At(2,2),averageTap(sampleRaw),
        "scene-domain downsample renormalizes same-depth taps");
    checks.PixelEquals(admitted.colourDepth.At(2,2),averageTap(sampleFresh),
        "scene-domain source and model use identical depth support");
    sample.Width=8; sample.Height=8;
    sampleDepth=Image({.25f,0,0,0},kWidth,kHeight);
    const auto exactWeights=f.Run({sampleRaw,sampleFresh,sampleRaw,sampleDepth,Image(),Image()},sample,sampleStorage);
    sampleDepth.At(8,4).r=.9f;
    const auto zeroWeightEdge=f.Run({sampleRaw,sampleFresh,sampleRaw,sampleDepth,Image(),Image()},sample,sampleStorage);
    checks.PixelEquals(zeroWeightEdge.primary.At(2,2),exactWeights.primary.At(2,2),
        "zero-weight depth taps cannot switch scene samples");
    checks.PixelEquals(zeroWeightEdge.colourDepth.At(2,2),exactWeights.colourDepth.At(2,2),
        "zero-weight depth taps preserve paired source samples");
    auto compose=c; compose.Mode=DlssNrMode_HistoryCompose;compose.Width=kWidth;compose.Height=kHeight;
    compose.sceneDepth={0,0,kWidth,kHeight,0,0,1,.03f};
    compose.MaxRatio=2.f;
    auto compact=compose; compact.Mode=DlssNrMode_LightCompose; compact.ColourStrength=.08f;
    compact.SceneMotionTolerance=64.f;
    Image source({.25f,.5f,.75f,1}), surface({.2f,.5f/1.5f,.75f/1.75f,.40f},kWidth/2,kHeight/2);
    Image light({.02f,.8f,0,1},kWidth/2,kHeight/2), depthNow({.4f,0,0,0});
    compact.GuideWidth=kWidth; compact.GuideHeight=kHeight; compact.MvScaleX=compact.MvScaleY=1;
    auto seed=compact; seed.Mode=DlssNrMode_LightVisibilitySeed;
    auto prior=f.Run({surface,light,current,depthNow,source,Image(),Image()},seed).primary;
    Image motion, common({},kWidth/2,kHeight/2);
    TextureStorage visibilityStorage;
    visibilityStorage.inputs[5] = visibilityStorage.inputs[7] = DXGI_FORMAT_R16G16B16A16_FLOAT;
    const auto compactResult=[&](unsigned mode = DlssNrMode_LightCompose) {
        auto params=compact; params.Mode=mode;
        return f.Run({surface,light,current,depthNow,source,prior,motion,common},params,visibilityStorage).primary;
    };
    Image scaled=current;
    {
        auto spatial=compact;spatial.LookStrength=1;
        auto blocked=prior;for(auto& pixel:blocked.pixels)pixel.a=.9f;
        Image marks({0,0,0,-1383},surface.width,surface.height);
        auto flicker=source;float originalSwing=0, filteredSwing=0;
        for(float sign : {-1.f,1.f})
        {
            for(unsigned row=0;row<flicker.height;++row)for(unsigned col=0;col<flicker.width;++col)
            {
                const float factor=std::exp2(.16f*sign*(((row+col)%2) ? -1.f : 1.f));
                auto& pixel=flicker.At(col,row);pixel=source.At(col,row);pixel.r*=factor;pixel.g*=factor;pixel.b*=factor;
            }
            const auto result=f.Run({surface,marks,flicker,depthNow,source,blocked,motion,common},spatial,visibilityStorage).primary;
            originalSwing+=sign*flicker.At(2,2).r;filteredSwing+=sign*result.At(2,2).r;
            checks.Expect(result.At(2,2).a==flicker.At(2,2).a,"foliage denoising leaves alpha unchanged");
        }
        checks.Expect(std::abs(filteredSwing)<.1f*originalSwing,"current-only filter suppresses alternating leaf shimmer with rejected history");
        auto foreground=depthNow;foreground.At(2,2).r=.7f;
        const auto protectedEdge=f.Run({surface,marks,flicker,foreground,source,blocked,motion,common},spatial,visibilityStorage).primary;
        checks.PixelEquals(protectedEdge.At(2,2),flicker.At(2,2),"unwitnessed depth receives no foliage correction");
    }
    {
        auto audit=compact; audit.Mode=DlssNrMode_LightVisibilityInspect; audit.LookMode=7;
        auto recorded=common; for(auto& value:recorded.pixels)value.a=9.1875f;
        auto fitted=audit;fitted.LayerLookFlags=512u;
        Image camera({},4,1);camera.At(0,0)={1,0,0,0};camera.At(1,0)={0,1,0,0};
        camera.At(2,0)={0,0,1,0};camera.At(3,0)={.88f,0,0,0};
        auto transported=prior;for(auto& value:transported.pixels)value.a=.352f;
        auto fittedAtlas=f.Run({surface,light,current,depthNow,source,transported,motion,recorded,camera},fitted,visibilityStorage).primary;
        checks.Expect(fittedAtlas.At(0,0).g==0 && std::abs(fittedAtlas.At(0,0).a-.88f)<.001f,
            "full-resolution visibility independently transports its own depth even without compact scale");
        camera.At(0,0).b=.1f;
        fittedAtlas=f.Run({surface,light,current,depthNow,source,transported,motion,recorded,camera},fitted,visibilityStorage).primary;
        checks.Expect(fittedAtlas.At(0,0).g!=0 && fittedAtlas.At(0,0).a==1,
            "full-resolution motion inconsistent with fitted camera never borrows its depth");
        auto atlas=f.Run({surface,light,current,depthNow,source,prior,motion,recorded},audit,visibilityStorage).primary;
        checks.PixelEquals(atlas.At(0,0),{9.1875f,0,1,1},"gate atlas preserves compact foreground subreason independently of passing full gate");
        const auto measured=atlas.At(3,0);
        checks.Expect(measured.r==1 && std::abs(measured.g-prior.At(0,0).a)<.00025f && measured.b>=0 && measured.b<.00025f && measured.a==0,
            "gate atlas reports previous FP16 primary tap weight, depth, appearance and motion");
        auto blocker=prior;blocker.At(0,0).a=.8f;
        atlas=f.Run({surface,light,current,depthNow,source,blocker,motion,recorded},audit,visibilityStorage).primary;
        checks.PixelEquals(atlas.At(0,0),{9.1875f,16,1,1},"gate atlas keeps both failures instead of showing just the compact reason");
        checks.Expect(atlas.At(2,0).a==11,"full hard depth veto identifies its first effective tap");
        audit.LookMode=8;
        atlas=f.Run({surface,light,current,depthNow,source,prior,motion,recorded},audit,visibilityStorage).primary;
        checks.PixelEquals(atlas.At(0,0),{-1,-1,-1,-1},"a seed frame carries no invented visibility decision");
    }
    for (auto& pixel:scaled.pixels) {pixel.r*=std::exp2(.02f);pixel.g*=std::exp2(.02f);pixel.b*=std::exp2(.02f);}
    checks.ImageEquals(compactResult(),scaled,"compact compose keeps exact current RGB proportions, fine texture and alpha in HDR");
    for (auto& pixel:depthNow.pixels) pixel.r=.35f;
    compact.sceneDepth.tolerance=.4f;
    checks.ImageExact(compactResult(),current,"wide depth tolerance cannot put a coherent foreground's light onto revealed ground");
    for (auto& pixel:light.pixels) pixel.a=17.f;
    checks.ImageEquals(compactResult(),scaled,"only witnessed thin-layer depth support carries brightness across grass");
    auto nearLeaves=prior;
    for (auto& pixel:prior.pixels) pixel.a=.55f;
    for (auto& pixel:surface.pixels) pixel.a=.35f;
    for (auto& pixel:light.pixels) pixel.a=865.f;
    compact.sceneDepth.tolerance=.20f;
    checks.ImageExact(compactResult(),current,"the previous depth limit vetoes the wider grass layering");
    compact.sceneDepth.tolerance=.40f;
    checks.ImageEquals(compactResult(),scaled,"the new limit uses the encoded local depth span at full resolution");
    prior=std::move(nearLeaves);
    for (auto& pixel:surface.pixels) pixel.a=.40f;
    for (auto& pixel:light.pixels) pixel.a=17.f;
    prior.At(kProbeX,kProbeY)={8,0,0,.70f};
    checks.PixelEquals(compactResult().Probe(),current.Probe(),"subpixel foreground missing on the compact grid vetoes the full-resolution correction");
    for (auto& pixel:source.pixels) pixel={.7f,.02f,.01f,1};
    checks.ImageExact(compactResult(),current,"different source material cannot inherit the grass correction");
    for (auto& pixel:source.pixels) pixel={.25f,.5f,.75f,1};
    for (auto& pixel:depthNow.pixels) pixel.r=.40f;
    for (auto& pixel:light.pixels) pixel.a=1.f;
    for (const auto& cameraChange : {std::array{16.f,0.f}, std::array{0.f,-6.f}})
    {
        const float shiftX=cameraChange[0], shiftY=cameraChange[1];
        prior=f.Run({surface,light,current,depthNow,source,Image(),Image({-shiftX,-shiftY,0,0})},seed).primary;
        for (auto& cell:common.pixels) cell={shiftX,shiftY,1,0};
        checks.PixelEquals(compactResult().Probe(),scaled.Probe(),"whole-pixel visibility survives common camera deceleration");
        prior.At(kProbeX,kProbeY).r+=.75f;
        compact.SceneMotionTolerance=.25f;
        checks.PixelEquals(compactResult().Probe(),current.Probe(),"tight motion threshold vetoes a local mismatch at full resolution");
        checks.PixelEquals(compactResult(DlssNrMode_LightVisibilityInspect).Probe(),{1,0,1,1},"full-size debug marks a local motion mismatch purple");
        compact.LookMode=6;
        checks.PixelEquals(compactResult(DlssNrMode_LightVisibilityInspect).Probe(),{0,0,0,1},"final weight excludes full-resolution veto");
        compact.SceneMotionTolerance=64.f;
        checks.PixelEquals(compactResult(DlssNrMode_LightVisibilityInspect).Probe(),{0,.8f,0,1},"final weight includes accepted full-resolution support");
        compact.LookMode=0;
        checks.PixelEquals(compactResult().Probe(),scaled.Probe(),"relaxed motion threshold applies to the authenticated local error");
        prior.At(kProbeX,kProbeY)={-shiftX,-shiftY,prior.Probe().b,.44f};
        checks.PixelEquals(compactResult().Probe(),current.Probe(),"same-colour foreground cannot transfer residual to newly exposed ground at maximum depth");
        checks.PixelEquals(compactResult(DlssNrMode_LightVisibilityInspect).Probe(),{.63f,.2f,.025f,1},"debug distinguishes final foreground veto from motion mismatch");
        motion.At(kProbeX,kProbeY).r=std::nanf("");
        checks.PixelEquals(compactResult().Probe(),current.Probe(),"invalid motion keeps the full-resolution pixel fresh");
        checks.PixelEquals(compactResult(DlssNrMode_LightVisibilityInspect).Probe(),{.82f,.82f,.82f,1},"invalid motion is not a purple threshold rejection");
        motion.At(kProbeX,kProbeY).r=0.f;
    }
    for (auto& pixel:prior.pixels) pixel={0,0,prior.At(0,0).b,.364f};
    for (auto& pixel:common.pixels) pixel={0,0,-.91f,0};
    for (UINT y=0;y<kHeight;++y) for (UINT x=0;x<kWidth;++x)
        motion.At(x,y)={-.09f*(x+.5f-.5f*kWidth),-.09f*(y+.5f-.5f*kHeight),0,0};
    compact.sceneDepth.tolerance=.03f;
    checks.ImageEquals(compactResult(),scaled,"forward plane survives the full-resolution visibility check");
    for (auto& pixel:prior.pixels) pixel.a=.48f;
    checks.ImageExact(compactResult(),current,"forward zoom cannot transfer same-colour occluder history");
    for (auto& pixel:depthNow.pixels) pixel.r=.5f;
    for (auto& pixel:surface.pixels) pixel.a=.5f;
    for (auto& pixel:common.pixels) pixel={0,0,-.9f,0};
    for (auto& pixel:light.pixels) pixel.a=130.f;
    for (UINT y=0;y<kHeight;++y) for (UINT x=0;x<kWidth;++x)
        motion.At(x,y)={-.1f*(x+.5f-.5f*kWidth),-.1f*(y+.5f-.5f*kHeight),0,0};
    compact.sceneDepth.tolerance=.2f;
    for (auto& pixel:prior.pixels) pixel.a=.465f;
    checks.ImageEquals(compactResult(),scaled,"previous depth lies inside the current near span after camera transport");
    for (auto& pixel:prior.pixels) pixel.a=.49f;
    checks.ImageExact(compactResult(),current,"foreground outside transported footprint stays fresh");
    const UINT yawX = 3*kWidth/4, yawY = kHeight/2;
    const float focalLength = .5f*kWidth, cosine = std::cos(.12f), sine = std::sin(.12f);
    for (UINT y=0;y<kHeight;++y) for (UINT x=0;x<kWidth;++x)
    {
        const float horizontal = (x+.5f-focalLength)/focalLength;
        const float denominator = cosine-horizontal*sine;
        depthNow.At(x,y).r=.4f*denominator;
        motion.At(x,y)={focalLength*((horizontal*cosine+sine)/denominator-horizontal),
                        (y+.5f-.5f*kHeight)*(1.f/denominator-1.f),0,0};
    }
    for (UINT y=0;y<surface.height;++y) for (UINT x=0;x<surface.width;++x)
    {
        const float depth=depthNow.At(2*x+1,2*y+1).r;
        surface.At(x,y).a=depth;
        common.At(x,y)={0,0,-.4f/depth,0};
    }
    for (auto& pixel:prior.pixels) pixel.a=.4f;
    for (auto& pixel:light.pixels) pixel.a=1.f;
    checks.PixelEquals(compactResult().At(yawX,yawY),scaled.At(yawX,yawY),"yawed wall visible in the full resolution composition");
    for (auto& pixel:prior.pixels) pixel.a=.54f;
    checks.PixelEquals(compactResult().At(yawX,yawY),current.At(yawX,yawY),"yawed wall cannot inherit a same-colour foreground");
    const float cp=std::cos(.085f), sp=std::sin(.085f);
    for (UINT y=0;y<kHeight;++y) for (UINT x=0;x<kWidth;++x)
    {
        const float a=(x+.5f-focalLength)/focalLength, b=(y+.5f-.5f*kHeight)/focalLength;
        const float z=cosine-sine*a, previousZ=sp*b+cp*z;
        depthNow.At(x,y).r=.4f*previousZ;
        motion.At(x,y)={focalLength*((cosine*a+sine)/previousZ-a),focalLength*((cp*b-sp*z)/previousZ-b),0,0};
    }
    for (UINT y=0;y<surface.height;++y) for (UINT x=0;x<surface.width;++x)
    {
        surface.At(x,y).a=depthNow.At(2*x+1,2*y+1).r;
        common.At(x,y).b=-.4f/surface.At(x,y).a;
    }
    for (auto& pixel:prior.pixels) pixel.a=.4f;
    checks.PixelEquals(compactResult().At(yawX,yawY),scaled.At(yawX,yawY),"combined turn survives full-resolution visibility");
    for (auto& pixel:prior.pixels) pixel.a=.54f;
    checks.PixelEquals(compactResult().At(yawX,yawY),current.At(yawX,yawY),"combined turn vetoes occluding foreground at full resolution");
    for (auto& pixel:common.pixels) pixel={};
    for (auto& pixel:surface.pixels) pixel.a=.4f;
    for (auto& pixel:motion.pixels) pixel={1.55f,0,0,0};
    for (UINT row=0;row<kHeight;++row) for (UINT col=0;col<kWidth;++col)
    {
        const float offset=float(col)-kProbeX;
        depthNow.At(col,row).r=std::clamp(.4f+.05f*offset,.05f,.9f);
        prior.At(col,row).a=std::clamp(.4f+.05f*(offset-1.55f),.05f,.9f);
    }
    checks.PixelEquals(compactResult().Probe(),scaled.Probe(),"full-resolution visibility follows a continuous subpixel slope");
    for (UINT row=0;row<kHeight;++row) for (UINT col=0;col<kWidth;++col)
        prior.At(col,row).a=.4f+.05f*((col<=kProbeX+1?1.f:2.f)-1.55f);
    checks.PixelEquals(compactResult().Probe(),current.Probe(),"full-resolution visibility rejects a same-colour depth step");
    auto fused=expectedFresh;for(auto& p:fused.pixels){p.r+=.02f;p.g-=.01f;p.b+=.03f;}
    const auto corrected=f.Run({expectedFresh,fused,current,Image(),Image(),Image()},compose).primary;
    Image expected=current;
    for (auto& p:expected.pixels) {p.r=(1+p.r)*std::exp2(.02f)-1;p.g=(1+p.g)*std::exp2(-.01f)-1;
        if (p.g<0) p.g=-(std::exp2(-std::log2(1+p.g))-1);p.b=(1+p.b)*std::exp2(.03f)-1;}
    // For these inputs the green logarithm remains nonnegative.
    checks.ImageEquals(corrected,expected,"nonzero history delta reaches full-resolution resolved HDR");
    for (bool reverse : {false, true})
    {
        auto depth=Image({.3f,0,0,0});
        auto edge=expectedFresh;
        for (UINT row=0;row<kHeight;++row) for (UINT col=0;col<kWidth;++col)
            depth.At(col,row).r=((col<kWidth/2) != reverse) ? .3f : .7f;
        for (UINT row=0;row<kHeight/2;++row) for (UINT col=0;col<kWidth/4;++col)
            edge.At(col,row).r+=.08f;
        const auto out=f.Run({expectedFresh,edge,current,depth,Image(),Image()},compose).primary;
        checks.PixelEquals(out.At(kWidth/2,kHeight/2),current.At(kWidth/2,kHeight/2),"rejected layer stays fresh after upsampling");
        checks.Expect(out.At(kWidth/2-1,kHeight/2).r>current.At(kWidth/2-1,kHeight/2).r,"same-layer correction survives at the edge");
    }
    checks.Expect(corrected.Probe().r>current.Probe().r && corrected.Probe().b>current.Probe().b,
        "stored detail can contribute when the fresh model edit disappears");
    auto bad=fused;for(auto& p:bad.pixels)p.r=std::nanf("");
    checks.ImageExact(f.Run({expectedFresh,bad,current,Image(),Image(),Image()},compose).primary,current,
        "nonfinite history never changes the resolved output");
    // A uniform HDR field tests the inverse well above SDR, without a pole.
    for (float value : {.001f,.25f,1.f,16.f,2048.f})
    {
        Image hdr({value,value,value,.375f});
        auto pair=f.Run({hdr,hdr,hdr,Image(),Image(),Image()},c,half);
        auto plus=pair.colourDepth;for(auto& p:plus.pixels){p.r+=.01f;p.g+=.01f;p.b+=.01f;}
        const auto out=f.Run({pair.colourDepth,plus,hdr,Image(),Image(),Image()},compose).primary;
        const float wanted=(1+value)*std::exp2(.01f)-1;
        checks.PixelEquals(out.Probe(),{wanted,wanted,wanted,.375f},"finite reversible scene correction "+std::to_string(value));
    }
}

static void LayerSizeRoundtrip(Fixture& fixture, Checks& checks)
{
    TextureStorage storage;
    storage.inputs.fill(DXGI_FORMAT_R16G16B16A16_FLOAT);
    storage.output = DXGI_FORMAT_R16G16B16A16_FLOAT;
    Inputs inputs {};
    auto& original = inputs[2];
    for (unsigned row = 0; row < original.height; ++row)
        for (unsigned column = 0; column < original.width; ++column)
        {
            const float value = (row + column) % 2 ? .125f : .875f;
            original.At(column, row) = {value, .5f, .25f, value};
        }
    for (float scale : {.5f, 1.5f})
    {
        Constants constants {};
        constants.Mode = DlssNrMode_LayerInput;
        constants.Width = static_cast<unsigned>(original.width * scale);
        constants.Height = static_cast<unsigned>(original.height * scale);
        inputs[0] = original;
        inputs[1] = fixture.Run(inputs, constants, storage).primary;
        if (scale == .5f) checks.Expect(Near(inputs[1].At(2, 2).r, .5f), "downsample integrates the checkerboard");
        inputs[0] = inputs[1];
        constants.Mode = DlssNrMode_LayerReturn;
        constants.Width = original.width;
        constants.Height = original.height;
        checks.ImageExact(fixture.Run(inputs, constants, storage).primary, original, "neutral resized layer preserves native details and alpha");
        for (auto& pixel : inputs[0].pixels) pixel.g -= .125f;
        Image expected = original;
        for (auto& pixel : expected.pixels) pixel.g -= .125f;
        checks.ImageExact(fixture.Run(inputs, constants, storage).primary, expected, "signed layer edit survives return to native grid");
    }
}

int main(int argc, char** argv)
{
    try
    {
        Checks checks;
        if (argc > 1 && std::string(argv[1]) == "--layer-resolution-timing")
        {
            Fixture fixture({}, false, true, true);
            fixture.TimeLayerTransfers();
            return 0;
        }
        if (argc > 1 && std::string(argv[1]) == "--layer-resolution")
        {
            Fixture fixture({}, false, true);
            LayerSizeRoundtrip(fixture, checks);
            return checks.Finish();
        }
        const bool negative = argc > 1 && std::string(argv[1]) == "--negative-control";
        const bool rangeOnly = argc > 1 && std::string(argv[1]) == "--hdr-range";
        std::string source;
        if (argc > 1 && std::string(argv[1]) == "--sdr-footprint-trial")
        {
            source = ReadSource(std::filesystem::path(__FILE__).parent_path().parent_path() / "precompile/dlssnr.hlsl");
            auto candidate = source;
            const auto replace = [&](const std::string& marker, const std::string& before, const std::string& after) {
                const auto start = candidate.find(marker);
                if (start == std::string::npos) throw std::runtime_error("Production trial shader helper missing");
                const auto end = candidate.find("\n}", start);
                const auto pos = candidate.find(before, start);
                if (pos == std::string::npos || pos >= end) throw std::runtime_error("Production SDR branch missing");
                candidate.replace(pos, before.size(), after);
            };
            replace("float3 DecodeProxyToLinear(", "return c;", "return SrgbDecodeUnclipped(c);");
            replace("float3 EncodeLinearToProxy(", "return n;", "return SrgbEncodeUnclipped(n);");
            Fixture production(source, true), linear(candidate, true);
            SdrFootprintTrial(production, linear, checks);
            return checks.Finish();
        }
        if (rangeOnly && argc > 2) source = ReadSource(argv[2]);
        if (negative)
        {
            source = ReadSource(std::filesystem::path(__FILE__).parent_path().parent_path() / "precompile/dlssnr.hlsl");
            const std::string good = "ApplyNonNeutralLook(workingBase, LayerLookToWorking(restored), uv, 1.0, true)";
            const auto start = source.find(good);
            if (start == std::string::npos)
                throw std::runtime_error("Negative-control production layer anchors missing");
            source.replace(start, good.size(), "ApplyNonNeutralLook(base, restored, uv, 1.0, true)");
            std::cout << "NEGATIVE CONTROL: old encoded-domain layer math restored in production CSMain\n";
        }
        const bool finishedPictureOnly = argc > 1 && std::string(argv[1]) == "--finished-picture-reduced";
        Fixture current(source, finishedPictureOnly);
        if (finishedPictureOnly)
        {
            FinishedPictureReducedResolve(current, checks);
            return checks.Finish();
        }
        if (argc>1 && std::string(argv[1])=="--exposure-history")
        {
            ExposureIndependentHistory(current,checks);return checks.Finish();
        }
        if (argc>1 && std::string(argv[1])=="--scene-history")
        {
            SceneDomainHistory(current,checks);return checks.Finish();
        }
        if (rangeOnly)
        {
            HdrRangeIdentity(current, checks);
            return checks.Finish();
        }
        OutsideRangeAndSkin(current, checks);
        AnalyticAndEndpoints(current, checks);
        if (!negative)
        {
            FaithfulSkin(current, checks);
            FusedLayerFeedback(current, checks);
            LayerSizeRoundtrip(current, checks);
            ExposureIndependentHistory(current, checks);
            SceneDomainHistory(current, checks);
            ResolvePreservesModelLighting(current, checks);
            CompositionOwnership(current, checks);
            HighlightResponse(current, checks);
            LayerFinalParity(current, checks);
            CurrentSourceResolve(current, checks);
            HdrRangeIdentity(current, checks);
            FinishedPictureReducedResolve(current, checks);
            {
                // Verify real WARP GPU mode 101 guide packing + non-spatial scaling for MVLowRes,
                // including cropped motion subrects (128 -> 104, analogous to 1280 -> 1024).
                const UINT nativeW = 256, nativeH = 160;
                const UINT renderW = 128, renderH = 80;
                const float gameMvX = -128.0f, gameMvY = -80.0f;
                const float rawMvX = -4.0f / 128.0f, rawMvY = -2.0f / 80.0f; // +4,+2 render px == +8,+4 native px
                DlssNr::Spatial::Settings s;
                s.enabled = true;
                s.centerX = s.centerY = 70.0f;
                s.workX = s.workY = 80.0f;
                const auto layout = DlssNr::Spatial::Build(s, nativeW, nativeH, 1.0f);

                Image dummyColor({}, 4, 4);
                Image depthImg({}, renderW, renderH);
                Image motionImg({}, renderW, renderH);
                for (UINT y = 0; y < renderH; ++y)
                    for (UINT x = 0; x < renderW; ++x)
                    {
                        depthImg.At(x, y) = {0.5f, 0.0f, 0.0f, 1.0f};
                        motionImg.At(x, y) = {rawMvX, rawMvY, 0.0f, 1.0f};
                    }
                Inputs guideInputs;
                guideInputs[0] = dummyColor;
                guideInputs[1] = depthImg;
                guideInputs[2] = motionImg;

                const auto fullRegions = DlssNr::ResolveGuideRegions(
                    {renderW, renderH}, {renderW, renderH}, {renderW, renderH}, {nativeW, nativeH}, true, 0, 0, 0, 0);
                const auto fullConsts = DlssNr::Spatial::GuidePackConstants(
                    layout, fullRegions, gameMvX, gameMvY, nativeW, nativeH, renderW, renderH, true, false);
                const auto fullOut = current.RunSpatialGuides(guideInputs, fullConsts);
                const auto fullCenter = fullOut.colourDepth.At(layout.modelW / 2, layout.modelH / 2);

                const auto cropRegions = DlssNr::ResolveGuideRegions(
                    {renderW, renderH}, {renderW, renderH}, {renderW, renderH}, {nativeW, nativeH}, true, 0, 0, 24, 0);
                const auto cropConsts = DlssNr::Spatial::GuidePackConstants(
                    layout, cropRegions, gameMvX, gameMvY, nativeW, nativeH, renderW, renderH, true, false);
                const auto cropOut = current.RunSpatialGuides(guideInputs, cropConsts);
                const auto cropCenter = cropOut.colourDepth.At(layout.modelW / 2, layout.modelH / 2);

                const auto nonSpatialScale = DlssNr::Spatial::ResolveMotionToTargetScale(
                    cropRegions.motion.width, cropRegions.motion.height, nativeW, nativeH, renderW, renderH,
                    cropRegions.motion.width, cropRegions.motion.height, true, false);
                const float nonSpatialUvX = (rawMvX * gameMvX * nonSpatialScale.x) / static_cast<float>(cropRegions.motion.width);
                const float nonSpatialUvY = (rawMvY * gameMvY * nonSpatialScale.y) / static_cast<float>(cropRegions.motion.height);
                const auto uncroppedScale = DlssNr::Spatial::ResolveMotionToTargetScale(
                    renderW, renderH, nativeW, nativeH, renderW, renderH, renderW, renderH, true, false);

                checks.Expect(cropRegions.motion.width == 104u &&
                              std::abs(fullCenter.r - 8.0f) < 1e-3f &&
                              std::abs(fullCenter.g - 4.0f) < 1e-3f &&
                              std::abs(cropCenter.r - 8.0f) < 1e-3f &&
                              std::abs(cropCenter.g - 4.0f) < 1e-3f &&
                              std::abs(nonSpatialUvX * static_cast<float>(nativeW) - 8.0f) < 1e-3f &&
                              std::abs(nonSpatialUvY * static_cast<float>(nativeH) - 4.0f) < 1e-3f &&
                              std::abs(uncroppedScale.x - 1.0f) < 1e-6f &&
                              std::abs(uncroppedScale.y - 1.0f) < 1e-6f,
                              "WARP GPU mode-101 and non-spatial MVLowRes keep exact displacement without work/render double scaling");
            }
            if (argc > 1)
            {
                Fixture baseline(ReadSource(argv[1]));
                FinalCompatibility(current, baseline, checks);
            }
        }
        return checks.Finish();
    }
    catch (const std::exception& e)
    {
        std::cerr << "ERROR: " << e.what() << '\n';
        return 2;
    }
}

