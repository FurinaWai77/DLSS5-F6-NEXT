#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <resource_tracking/DrawObservation_Dx11.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;

static void Check(bool ok, const char* label) { if (!ok) throw std::runtime_error(label); }
static void Hr(HRESULT result) {
    if (FAILED(result)) {
        std::fprintf(stderr, "HRESULT 0x%08lx\n", result);
        throw std::runtime_error("D3D call failed");
    }
}

static fs::path AssetPath(const fs::path& requested, const wchar_t* filename) {
    const fs::path lib = LR"(D:\APPS\test\TEST\HoYoShadeHub_Portable_1.4.5.0_x64_Full\OptiScaler\local\F6-ASI\Lib)";
    Check(requested.is_absolute(), "asset path must be absolute");
    const auto approved = fs::canonical(lib);
    Check(_wcsicmp(approved.c_str(), lib.c_str()) == 0, "F6-ASI Lib must resolve to its designated location");
    const auto resolved = fs::canonical(requested);
    const auto relative = resolved.lexically_relative(approved);
    Check(!relative.empty() && *relative.begin() != L".." && _wcsicmp(resolved.filename().c_str(), filename) == 0 &&
          fs::is_regular_file(resolved), "asset must resolve to its named file under F6-ASI Lib");
    return resolved;
}

static void WriteProfile(uint64_t shaderHash) {
    const auto scratch = fs::canonical(fs::current_path());
    Check(scratch.root_name() == L"D:" && scratch.parent_path().filename() == L"build",
          "working directory must be a dedicated D: build subdirectory");
    std::ostringstream profile;
    profile << "[TAA.Profile]\nSchema=1\nStage=pixel\nShaderHash=" << std::hex << shaderHash
            << "\nColorSlot=2\nDepthSlot=0\nMotionSlot=1\nOutputSlot=0\nMotionEncoding=linear\n"
               "MotionUnits=pixels\nMotionScaleX=1\nMotionScaleY=1\nMotionJittered=false\n"
               "JitterSlot=0\nJitterOffsetX=0\nJitterOffsetY=4\nJitterUnits=pixels\n"
               "JitterScaleX=1\nJitterScaleY=1\nDepthInverted=true\nHDR=false\n"
               "History=preserve-original\nThreadsX=8\nThreadsY=8\n";
    const auto text = profile.str();
    const auto path = scratch / L"taa-profile.ini";
    const auto file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(file != INVALID_HANDLE_VALUE, "create new scratch taa-profile.ini (must not already exist)");
    DWORD written = 0;
    const auto size = static_cast<DWORD>(text.size());
    const bool saved = WriteFile(file, text.data(), size, &written, nullptr) && written == size;
    const bool closed = CloseHandle(file) != FALSE;
    Check(saved && closed, "profile write");
}

using QueryClock = std::chrono::steady_clock;
static constexpr auto QueryTimeout = std::chrono::seconds(10);

static bool QueryReady(ID3D11DeviceContext* context, ID3D11Query* query) {
    BOOL done = FALSE;
    const auto result = context->GetData(query, &done, sizeof(done), D3D11_ASYNC_GETDATA_DONOTFLUSH);
    if (result == S_FALSE) return false;
    if (result != S_OK || !done) {
        std::fprintf(stderr, "D3D11 event GetData: HRESULT 0x%08lx, done=%d\n", result, done);
        throw std::runtime_error("D3D11 event query failed");
    }
    return true;
}

static void WaitQuery(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11Query* query,
                      QueryClock::time_point deadline) {
    if (QueryReady(context, query)) return;
    context->Flush();
    while (QueryClock::now() < deadline) {
        if (QueryReady(context, query)) return;
        Hr(device->GetDeviceRemovedReason());
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    throw std::runtime_error("D3D11 event query timed out");
}

struct FrameEvent {
    ComPtr<ID3D11Query> query;
    bool pending = false;
};

struct OutputVerification {
    uint64_t hash = 14695981039346656037ull;
    unsigned frames = 0;
};

static void VerifyOutput(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11Texture2D* target,
                         ID3D11Texture2D* staging, ID3D11Query* copyDone, unsigned width, unsigned height,
                         OutputVerification& verification) {
    context->CopyResource(staging, target);
    context->End(copyDone);
    WaitQuery(device, context, copyDone, QueryClock::now() + QueryTimeout);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    Hr(context->Map(staging, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped));
    bool allFinite = true;
    bool centerFallback = false;
    const auto* bytes = static_cast<const unsigned char*>(mapped.pData);
    for (unsigned row = 0; row < height; ++row) {
        const auto* rowBytes = bytes + static_cast<size_t>(row) * mapped.RowPitch;
        for (unsigned column = 0; column < width; ++column) {
            std::array<uint16_t, 4> pixel;
            const auto* pixelBytes = rowBytes + column * sizeof(pixel);
            std::memcpy(pixel.data(), pixelBytes, sizeof(pixel));
            if (row == height / 2 && column == width / 2) {
                centerFallback = pixel[0] == 0x3c00 && pixel[1] == 0 && pixel[2] == 0x3c00;
            }
            for (auto channel : pixel) allFinite = allFinite && (channel & 0x7c00u) != 0x7c00u;
            for (size_t offset = 0; offset < sizeof(pixel); ++offset) {
                verification.hash ^= pixelBytes[offset];
                verification.hash *= 1099511628211ull;
            }
        }
    }
    context->Unmap(staging, 0);
    Check(allFinite, "non-finite RGBA16F output");
    Check(!centerFallback, "output center matches the original magenta shader result");
    ++verification.frames;
}
static ComPtr<ID3DBlob> Compile(const char* text, const char* profile) {
    ComPtr<ID3DBlob> result, errors;
    Hr(D3DCompile(text, std::strlen(text), "TAA perf bench host", nullptr, nullptr, "main", profile,
                  D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &result, &errors));
    return result;
}

static double QpcToMs(int64_t ticks, int64_t freq) {
    return static_cast<double>(ticks) * 1000.0 / static_cast<double>(freq);
}

static int64_t QpcNow() {
    LARGE_INTEGER li{};
    QueryPerformanceCounter(&li);
    return li.QuadPart;
}

static uint16_t FloatToHalf(float value) {
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    uint32_t sign = (bits >> 16) & 0x8000u;
    int32_t exp = static_cast<int32_t>((bits >> 23) & 0xffu) - 127 + 15;
    uint32_t mant = bits & 0x7fffffu;
    if (exp <= 0) {
        if (exp < -10) return static_cast<uint16_t>(sign);
        mant = (mant | 0x800000u) >> (1 - exp);
        return static_cast<uint16_t>(sign | ((mant + 0x1000u) >> 13));
    }
    if (exp >= 31) return static_cast<uint16_t>(sign | 0x7c00u);
    return static_cast<uint16_t>(sign | (static_cast<uint32_t>(exp) << 10) | ((mant + 0x1000u) >> 13));
}

static float HalfToFloat(uint16_t h) {
    uint32_t sign = (static_cast<uint32_t>(h & 0x8000u)) << 16;
    uint32_t exp = (h >> 10) & 0x1fu;
    uint32_t mant = h & 0x3ffu;
    uint32_t bits = 0;
    if (exp == 0) {
        if (mant == 0) {
            bits = sign;
        } else {
            exp = 1;
            while ((mant & 0x400u) == 0) { mant <<= 1; --exp; }
            mant &= 0x3ffu;
            bits = sign | ((exp + 127 - 15) << 23) | (mant << 13);
        }
    } else if (exp == 31) {
        bits = sign | 0x7f800000u | (mant << 13);
    } else {
        bits = sign | ((exp + 127 - 15) << 23) | (mant << 13);
    }
    float out = 0.0f;
    std::memcpy(&out, &bits, sizeof(out));
    return out;
}

struct Stats {
    double mean = 0.0;
    double p50 = 0.0;
    double p95 = 0.0;
    double p99 = 0.0;
    double min = 0.0;
    double max = 0.0;
    double sum = 0.0;
};

static Stats Summarize(std::vector<double> values) {
    Stats s{};
    if (values.empty()) return s;
    s.sum = std::accumulate(values.begin(), values.end(), 0.0);
    s.mean = s.sum / static_cast<double>(values.size());
    std::sort(values.begin(), values.end());
    auto pct = [&](double q) {
        const double idx = q * static_cast<double>(values.size() - 1);
        const size_t lo = static_cast<size_t>(std::floor(idx));
        const size_t hi = static_cast<size_t>(std::ceil(idx));
        const double t = idx - static_cast<double>(lo);
        return values[lo] * (1.0 - t) + values[hi] * t;
    };
    s.min = values.front();
    s.max = values.back();
    s.p50 = pct(0.50);
    s.p95 = pct(0.95);
    s.p99 = pct(0.99);
    return s;
}

struct BenchConfig {
    fs::path dllPath;
    fs::path inputPath;
    unsigned width = 640;
    unsigned height = 360;
    unsigned srcWidth = 640;
    unsigned srcHeight = 360;
    unsigned sourceFrames = 12;
    unsigned runFrames = 120;
    unsigned warmup = 16;
    unsigned extraDraws = 0;
    unsigned paceUs = 0;
    unsigned maxInFlight = 2;
    bool perFrameSync = false;
    bool verifyOut = false;
};

static std::vector<std::vector<unsigned char>> LoadFrames(const BenchConfig& cfg) {
    const size_t srcPlane = static_cast<size_t>(cfg.srcWidth) * cfg.srcHeight;
    const size_t dstPlane = static_cast<size_t>(cfg.width) * cfg.height;
    const size_t expectedBytes = static_cast<size_t>(cfg.sourceFrames) * srcPlane * 16;
    Check(fs::file_size(cfg.inputPath) == expectedBytes, "input size mismatch");
    std::ifstream input(cfg.inputPath, std::ios::binary);
    Check(bool(input), "open grass-input.bin");
    std::vector<unsigned char> raw(srcPlane * 16);
    std::vector<std::vector<unsigned char>> frames(cfg.sourceFrames);
    const bool sameSize = (cfg.srcWidth == cfg.width && cfg.srcHeight == cfg.height);
    const float scaleX = static_cast<float>(cfg.width) / static_cast<float>(cfg.srcWidth);
    const float scaleY = static_cast<float>(cfg.height) / static_cast<float>(cfg.srcHeight);

    for (unsigned f = 0; f < cfg.sourceFrames; ++f) {
        Check(bool(input.read(reinterpret_cast<char*>(raw.data()), raw.size())), "read source frame");
        if (sameSize) {
            frames[f] = raw;
            continue;
        }
        std::vector<unsigned char> scaled(dstPlane * 16);
        const auto* srcColor = raw.data();
        const auto* srcDepth = raw.data() + srcPlane * 8;
        const auto* srcMotion = reinterpret_cast<const uint16_t*>(raw.data() + srcPlane * 12);
        auto* dstColor = scaled.data();
        auto* dstDepth = scaled.data() + dstPlane * 8;
        auto* dstMotion = reinterpret_cast<uint16_t*>(scaled.data() + dstPlane * 12);
        for (unsigned y = 0; y < cfg.height; ++y) {
            const unsigned sy = (y * cfg.srcHeight) / cfg.height;
            for (unsigned x = 0; x < cfg.width; ++x) {
                const unsigned sx = (x * cfg.srcWidth) / cfg.width;
                const size_t si = static_cast<size_t>(sy) * cfg.srcWidth + sx;
                const size_t di = static_cast<size_t>(y) * cfg.width + x;
                std::memcpy(dstColor + di * 8, srcColor + si * 8, 8);
                std::memcpy(dstDepth + di * 4, srcDepth + si * 4, 4);
                const float mx = HalfToFloat(srcMotion[si * 2 + 0]) * scaleX;
                const float my = HalfToFloat(srcMotion[si * 2 + 1]) * scaleY;
                dstMotion[di * 2 + 0] = FloatToHalf(mx);
                dstMotion[di * 2 + 1] = FloatToHalf(my);
            }
        }
        frames[f] = std::move(scaled);
    }
    return frames;
}

static void RunBench(const BenchConfig& cfg) {
    LARGE_INTEGER freqLi{};
    Check(QueryPerformanceFrequency(&freqLi) && freqLi.QuadPart > 0, "QPC frequency unavailable");
    const int64_t qpcFreq = freqLi.QuadPart;

    const size_t plane = static_cast<size_t>(cfg.width) * cfg.height;
    auto preloaded = LoadFrames(cfg);
    std::vector<unsigned char> zeroMotion(plane * 4, 0);

    auto pixel = Compile(
        "struct O{float4 color:SV_Target0;float4 history:SV_Target1;};"
        "O main(float4 p:SV_Position){O o;o.color=float4(1,0,1,1);o.history=float4(0,1,0,1);return o;}",
        "ps_5_0");
    auto vertex = Compile(
        "float4 main(uint id:SV_VertexID):SV_Position{"
        "return float4(float2((id<<1)&2,id&2)*float2(2,-2)+float2(-1,1),0,1);}",
        "vs_5_0");
    std::array<ComPtr<ID3DBlob>, 4> dummyPsBlobs = {
        Compile("float4 main(float4 p:SV_Position):SV_Target{return float4(0.11,0.22,0.33,1);}", "ps_5_0"),
        Compile("float4 main(float4 p:SV_Position):SV_Target{return float4(0.44,0.15,0.26,1);}", "ps_5_0"),
        Compile("float4 main(float4 p:SV_Position):SV_Target{return float4(0.17,0.58,0.29,1);}", "ps_5_0"),
        Compile("float4 main(float4 p:SV_Position):SV_Target{return float4(0.31,0.42,0.63,1);}", "ps_5_0"),
    };

    WriteProfile(DrawObservationDx11::ShaderByteHash(pixel->GetBufferPointer(), pixel->GetBufferSize()));

    const auto module = LoadLibraryExW(cfg.dllPath.c_str(), nullptr,
                                       LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) {
        std::fprintf(stderr, "LoadLibraryExW: error %lu\n", GetLastError());
        throw std::runtime_error("load explicitly selected F6 DLL");
    }
    std::wstring loadedPath(32768, L'\0');
    const auto loadedLength = GetModuleFileNameW(module, loadedPath.data(), static_cast<DWORD>(loadedPath.size()));
    Check(loadedLength != 0 && loadedLength < loadedPath.size(), "get loaded F6 DLL path");
    loadedPath.resize(loadedLength);
    Check(fs::canonical(loadedPath) == cfg.dllPath, "loaded F6 DLL path differs from selected asset");
    std::this_thread::sleep_for(std::chrono::seconds(1));

    HWND window = CreateWindowExW(0, L"STATIC", L"F6 perf bench fixture", WS_OVERLAPPEDWINDOW,
                                  0, 0, cfg.width, cfg.height, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    Check(window != nullptr, "hidden fixture window");

    DXGI_SWAP_CHAIN_DESC chainDesc{};
    chainDesc.BufferDesc.Width = cfg.width;
    chainDesc.BufferDesc.Height = cfg.height;
    chainDesc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    chainDesc.BufferCount = 2;
    chainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    chainDesc.OutputWindow = window;
    chainDesc.SampleDesc.Count = 1;
    chainDesc.Windowed = TRUE;

    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain> chain;
    Hr(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
                                     D3D11_SDK_VERSION, &chainDesc, &chain, &device, nullptr, &context));

    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    Hr(device->CreateVertexShader(vertex->GetBufferPointer(), vertex->GetBufferSize(), nullptr, &vs));
    Hr(device->CreatePixelShader(pixel->GetBufferPointer(), pixel->GetBufferSize(), nullptr, &ps));
    std::array<ComPtr<ID3D11PixelShader>, 4> dummyPs;
    for (size_t i = 0; i < dummyPs.size(); ++i)
        Hr(device->CreatePixelShader(dummyPsBlobs[i]->GetBufferPointer(), dummyPsBlobs[i]->GetBufferSize(), nullptr, &dummyPs[i]));

    auto makeTex = [&](unsigned w, unsigned h, DXGI_FORMAT format, bool staging = false) {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = w;
        desc.Height = h;
        desc.Format = format;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.SampleDesc.Count = 1;
        desc.Usage = staging ? D3D11_USAGE_STAGING : D3D11_USAGE_DEFAULT;
        desc.CPUAccessFlags = staging ? D3D11_CPU_ACCESS_READ : 0;
        desc.BindFlags = staging ? 0 : (D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
        ComPtr<ID3D11Texture2D> item;
        Hr(device->CreateTexture2D(&desc, nullptr, &item));
        return item;
    };

    std::array<ComPtr<ID3D11Texture2D>, 3> inputs{
        makeTex(cfg.width, cfg.height, DXGI_FORMAT_R32_FLOAT),
        makeTex(cfg.width, cfg.height, DXGI_FORMAT_R16G16_FLOAT),
        makeTex(cfg.width, cfg.height, DXGI_FORMAT_R16G16B16A16_FLOAT),
    };
    auto target = makeTex(cfg.width, cfg.height, DXGI_FORMAT_R16G16B16A16_FLOAT);
    auto auxiliary = makeTex(cfg.width, cfg.height, DXGI_FORMAT_R16G16B16A16_FLOAT);
    auto readback = makeTex(cfg.width, cfg.height, DXGI_FORMAT_R16G16B16A16_FLOAT, true);
    auto dummyRt = makeTex(64, 64, DXGI_FORMAT_R8G8B8A8_UNORM);

    std::array<ComPtr<ID3D11ShaderResourceView>, 3> views;
    for (unsigned slot = 0; slot < inputs.size(); ++slot)
        Hr(device->CreateShaderResourceView(inputs[slot].Get(), nullptr, &views[slot]));
    ComPtr<ID3D11RenderTargetView> targetRtv, auxRtv, dummyRtv;
    Hr(device->CreateRenderTargetView(target.Get(), nullptr, &targetRtv));
    Hr(device->CreateRenderTargetView(auxiliary.Get(), nullptr, &auxRtv));
    Hr(device->CreateRenderTargetView(dummyRt.Get(), nullptr, &dummyRtv));

    D3D11_BUFFER_DESC cbDesc{};
    cbDesc.ByteWidth = 16;
    cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbDesc.Usage = D3D11_USAGE_DYNAMIC;
    cbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    ComPtr<ID3D11Buffer> constants;
    Hr(device->CreateBuffer(&cbDesc, nullptr, &constants));

    D3D11_DEPTH_STENCIL_DESC ds{};
    ds.DepthFunc = D3D11_COMPARISON_ALWAYS;
    ComPtr<ID3D11DepthStencilState> noDepth;
    Hr(device->CreateDepthStencilState(&ds, &noDepth));

    D3D11_VIEWPORT mainVp{0, 0, static_cast<float>(cfg.width), static_cast<float>(cfg.height), 0, 1};
    D3D11_VIEWPORT dummyVp{0, 0, 64.0f, 64.0f, 0, 1};

    D3D11_QUERY_DESC qDesc{};
    qDesc.Query = D3D11_QUERY_EVENT;
    const unsigned ringDepth = cfg.perFrameSync || cfg.verifyOut ? 1 : cfg.maxInFlight;
    std::vector<FrameEvent> frameEvents(ringDepth);
    for (auto& slot : frameEvents) Hr(device->CreateQuery(&qDesc, &slot.query));
    ComPtr<ID3D11Query> copyDone;
    Hr(device->CreateQuery(&qDesc, &copyDone));
    unsigned nextSlot = 0;
    FrameEvent* latest = nullptr;
    auto clearRetiredFrames = [&] {
        for (auto& slot : frameEvents) slot.pending = false;
        latest = nullptr;
    };
    auto drainFrames = [&] {
        if (latest) {
            WaitQuery(device.Get(), context.Get(), latest->query.Get(), QueryClock::now() + QueryTimeout);
            clearRetiredFrames();
        }
    };
    OutputVerification verification;
    auto verifyTarget = [&] {
        VerifyOutput(device.Get(), context.Get(), target.Get(), readback.Get(), copyDone.Get(),
                     cfg.width, cfg.height, verification);
        clearRetiredFrames();
    };

    std::vector<double> tRingWait, tUpload, tExtra, tTaa, tPresent, tEventEnd, tPostSubmitWait, tFrameCpu, tInterval;
    tRingWait.reserve(cfg.runFrames);
    tUpload.reserve(cfg.runFrames);
    tExtra.reserve(cfg.runFrames);
    tTaa.reserve(cfg.runFrames);
    tPresent.reserve(cfg.runFrames);
    tEventEnd.reserve(cfg.runFrames);
    tPostSubmitWait.reserve(cfg.runFrames);
    tFrameCpu.reserve(cfg.runFrames);
    tInterval.reserve(cfg.runFrames);

    int64_t benchStartQpc = 0;
    int64_t benchSubmitEndQpc = 0;
    int64_t benchCompleteEndQpc = 0;
    int64_t prevFrameStartQpc = 0;

    const unsigned totalFrames = cfg.warmup + cfg.runFrames;
    for (unsigned index = 0; index < totalFrames; ++index) {
        if (index == cfg.warmup) drainFrames();
        const auto deadline = cfg.paceUs > 0
            ? QueryClock::now() + std::chrono::microseconds(cfg.paceUs)
            : QueryClock::time_point{};

        const unsigned srcIdx = (index <= cfg.warmup) ? 0u : ((index - cfg.warmup) % cfg.sourceFrames);
        const auto& frame = preloaded[srcIdx];
        const bool measured = index >= cfg.warmup;
        const bool lastFrame = index + 1 == totalFrames;
        const int64_t frameStart = QpcNow();
        if (index == cfg.warmup) benchStartQpc = frameStart;

        auto& slot = frameEvents[nextSlot];
        if (slot.pending) {
            WaitQuery(device.Get(), context.Get(), slot.query.Get(), QueryClock::now() + QueryTimeout);
            slot.pending = false;
        }
        const int64_t t0 = QpcNow();

        // Phase 1: Upload inputs
        context->ClearState();
        context->UpdateSubresource(inputs[2].Get(), 0, nullptr, frame.data(), cfg.width * 8, 0);
        context->UpdateSubresource(inputs[0].Get(), 0, nullptr, frame.data() + plane * 8, cfg.width * 4, 0);
        context->UpdateSubresource(inputs[1].Get(), 0, nullptr,
                                   index <= cfg.warmup ? zeroMotion.data() : frame.data() + plane * 12,
                                   cfg.width * 4, 0);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        Hr(context->Map(constants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped));
        std::memset(mapped.pData, 0, 16);
        context->Unmap(constants.Get(), 0);
        const int64_t t1 = QpcNow();

        // Phase 2: Extra non-matching DX11 draws (mix of 80% non-candidate Draw(12) + 20% candidate-shaped Draw(3) with 4 distinct dummy PS hashes)
        if (cfg.extraDraws > 0) {
            context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            context->VSSetShader(vs.Get(), nullptr, 0);
            ID3D11RenderTargetView* drt[]{dummyRtv.Get()};
            context->OMSetRenderTargets(1, drt, nullptr);
            context->OMSetDepthStencilState(noDepth.Get(), 0);
            context->RSSetViewports(1, &dummyVp);
            for (unsigned d = 0; d < cfg.extraDraws; ++d) {
                if ((d & 3u) == 0u) {
                    context->PSSetShader(dummyPs[(d >> 2) & 3u].Get(), nullptr, 0);
                }
                const UINT vcount = (d % 5u == 0u) ? 3u : 12u;
                context->Draw(vcount, 0);
            }
        }
        const int64_t t2 = QpcNow();

        // Phase 3: Exact 1 matching TAA Draw(3, 0)
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vs.Get(), nullptr, 0);
        context->PSSetShader(ps.Get(), nullptr, 0);
        ID3D11ShaderResourceView* srvs[]{views[0].Get(), views[1].Get(), views[2].Get()};
        context->PSSetShaderResources(0, 3, srvs);
        context->PSSetConstantBuffers(0, 1, constants.GetAddressOf());
        ID3D11RenderTargetView* rtvs[]{targetRtv.Get(), auxRtv.Get()};
        context->OMSetRenderTargets(2, rtvs, nullptr);
        context->OMSetDepthStencilState(noDepth.Get(), 0);
        context->RSSetViewports(1, &mainVp);
        context->Draw(3, 0);
        context->ClearState();
        const int64_t t3 = QpcNow();

        // Phase 4: Present
        Hr(chain->Present(0, 0));
        const int64_t t4 = QpcNow();

        context->End(slot.query.Get());
        const int64_t submitted = QpcNow();
        slot.pending = true;
        latest = &slot;
        nextSlot = (nextSlot + 1) % ringDepth;
        if (cfg.verifyOut && measured) verifyTarget();
        else if (cfg.perFrameSync) drainFrames();
        const int64_t t5 = QpcNow();
        if (lastFrame) {
            benchSubmitEndQpc = submitted;
            drainFrames();
            benchCompleteEndQpc = QpcNow();
        }

        if (measured && !cfg.verifyOut) {
            tRingWait.push_back(QpcToMs(t0 - frameStart, qpcFreq));
            tUpload.push_back(QpcToMs(t1 - t0, qpcFreq));
            tExtra.push_back(QpcToMs(t2 - t1, qpcFreq));
            tTaa.push_back(QpcToMs(t3 - t2, qpcFreq));
            tPresent.push_back(QpcToMs(t4 - t3, qpcFreq));
            tEventEnd.push_back(QpcToMs(submitted - t4, qpcFreq));
            tPostSubmitWait.push_back(QpcToMs(t5 - submitted, qpcFreq));
            tFrameCpu.push_back(QpcToMs(t5 - frameStart, qpcFreq));
            if (index > cfg.warmup) {
                tInterval.push_back(QpcToMs(frameStart - prevFrameStartQpc, qpcFreq));
            }
            prevFrameStartQpc = frameStart;
        }

        if (cfg.paceUs > 0 && !lastFrame && index + 1 != cfg.warmup) {
            std::this_thread::sleep_until(deadline);
        }
    }

    if (!cfg.verifyOut) verifyTarget();
    Check(verification.frames == (cfg.verifyOut ? cfg.runFrames : 1u), "unexpected number of verified frames");
    std::printf("BENCH_VERIFY {\"verified_frames\":%u,\"rgba16f_fnv1a64\":\"%016llx\"}\n",
                verification.frames, static_cast<unsigned long long>(verification.hash));
    if (cfg.verifyOut) {
        std::fflush(stdout);
        ExitProcess(0);
    }

    const double totalSubmitMs = QpcToMs(benchSubmitEndQpc - benchStartQpc, qpcFreq);
    const double totalCompleteMs = QpcToMs(benchCompleteEndQpc - benchStartQpc, qpcFreq);
    Check(totalCompleteMs > 0.0 && totalSubmitMs <= totalCompleteMs, "invalid timing window");
    auto sRing = Summarize(tRingWait);
    auto sUp = Summarize(tUpload);
    auto sEx = Summarize(tExtra);
    auto sTa = Summarize(tTaa);
    auto sPr = Summarize(tPresent);
    auto sEvent = Summarize(tEventEnd);
    auto sPost = Summarize(tPostSubmitWait);
    auto sFr = Summarize(tFrameCpu);
    auto sIn = Summarize(tInterval);

    std::printf(
        "BENCH_JSON {\"width\":%u,\"height\":%u,\"run_frames\":%u,\"warmup\":%u,\"extra_draws\":%u,"
        "\"pace_us\":%u,\"sync_mode\":\"%s\",\"ring_depth\":%u,"
        "\"total_submit_ms\":%.4f,\"d3d11_event_complete_ms\":%.4f,\"d3d11_event_completed_fps\":%.3f,"
        "\"ring_wait_ms\":{\"mean\":%.4f,\"p50\":%.4f,\"p95\":%.4f},"
        "\"upload_ms\":{\"mean\":%.4f,\"p50\":%.4f,\"p95\":%.4f},"
        "\"extra_draws_ms\":{\"mean\":%.4f,\"p50\":%.4f,\"p95\":%.4f},"
        "\"taa_draw_ms\":{\"mean\":%.4f,\"p50\":%.4f,\"p95\":%.4f},"
        "\"present_ms\":{\"mean\":%.4f,\"p50\":%.4f,\"p95\":%.4f},"
        "\"event_end_ms\":{\"mean\":%.4f,\"p50\":%.4f,\"p95\":%.4f},"
        "\"post_submit_wait_ms\":{\"mean\":%.4f,\"p50\":%.4f,\"p95\":%.4f},"
        "\"frame_cpu_ms\":{\"mean\":%.4f,\"p50\":%.4f,\"p95\":%.4f},"
        "\"frame_interval_samples\":%zu,"
        "\"frame_interval_ms\":{\"mean\":%.4f,\"p50\":%.4f,\"p95\":%.4f}}\n",
        cfg.width, cfg.height, cfg.runFrames, cfg.warmup, cfg.extraDraws,
        cfg.paceUs, cfg.perFrameSync ? "per-frame" : "end-drain", ringDepth,
        totalSubmitMs, totalCompleteMs, (static_cast<double>(cfg.runFrames) * 1000.0) / totalCompleteMs,
        sRing.mean, sRing.p50, sRing.p95,
        sUp.mean, sUp.p50, sUp.p95,
        sEx.mean, sEx.p50, sEx.p95,
        sTa.mean, sTa.p50, sTa.p95,
        sPr.mean, sPr.p50, sPr.p95,
        sEvent.mean, sEvent.p50, sEvent.p95,
        sPost.mean, sPost.p50, sPost.p95,
        sFr.mean, sFr.p50, sFr.p95,
        tInterval.size(),
        sIn.mean, sIn.p50, sIn.p95);
    std::printf("PASS %u measured frames %ux%u\n", cfg.runFrames, cfg.width, cfg.height);
    std::fflush(stdout);
    ExitProcess(0);
}

int wmain(int argc, wchar_t** argv) {
    try {
        Check(argc >= 9, "usage: NrPerfBenchHost width height sourceFrames runFrames --dll path --input path [options]");
        BenchConfig cfg{};
        cfg.width = std::stoul(argv[1]);
        cfg.height = std::stoul(argv[2]);
        cfg.srcWidth = cfg.width;
        cfg.srcHeight = cfg.height;
        cfg.sourceFrames = std::stoul(argv[3]);
        cfg.runFrames = std::stoul(argv[4]);
        for (int i = 5; i < argc; ++i) {
            std::wstring arg = argv[i];
            auto next = [&]() -> std::wstring {
                Check(i + 1 < argc, "missing option argument");
                return argv[++i];
            };
            if (arg == L"--dll") cfg.dllPath = next();
            else if (arg == L"--input") cfg.inputPath = next();
            else if (arg == L"--extra-draws") cfg.extraDraws = std::stoul(next());
            else if (arg == L"--pace-us") cfg.paceUs = std::stoul(next());
            else if (arg == L"--warmup") cfg.warmup = std::stoul(next());
            else if (arg == L"--max-in-flight") cfg.maxInFlight = std::stoul(next());
            else if (arg == L"--sync-mode") {
                const auto m = next();
                if (m == L"per-frame") cfg.perFrameSync = true;
                else if (m == L"end-drain") cfg.perFrameSync = false;
                else Check(false, "invalid sync-mode");
            } else if (arg == L"--verify-out") {
                cfg.verifyOut = true;
            } else if (arg == L"--scale-from") {
                const auto s = next();
                const auto x = s.find(L'x');
                Check(x != std::wstring::npos, "invalid --scale-from WxH");
                cfg.srcWidth = std::stoul(s.substr(0, x));
                cfg.srcHeight = std::stoul(s.substr(x + 1));
            } else {
                Check(false, "unknown option");
            }
        }
        Check(cfg.width && cfg.width <= 4096 && cfg.height && cfg.height <= 4096, "invalid dimensions");
        Check(cfg.srcWidth && cfg.srcWidth <= 4096 && cfg.srcHeight && cfg.srcHeight <= 4096, "invalid source dimensions");
        Check(cfg.sourceFrames > 0 && cfg.sourceFrames <= 10000 && cfg.runFrames > 0 && cfg.runFrames <= 10000 &&
              cfg.warmup <= 10000, "invalid frame counts");
        Check(cfg.maxInFlight > 0 && cfg.maxInFlight <= 256, "max-in-flight must be in [1, 256]");
        cfg.dllPath = AssetPath(cfg.dllPath, L"OptiScaler.dll");
        cfg.inputPath = AssetPath(cfg.inputPath, L"grass-input.bin");
        RunBench(cfg);
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAIL: %s\n", error.what());
        return 1;
    }
}
