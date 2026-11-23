#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <mods/gimi/GimiIdentity.h>
#include <mods/gimi/GimiCaptureDiagnostics.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>

using Microsoft::WRL::ComPtr;

namespace
{
void Check(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}
void Hr(HRESULT result)
{
    if (FAILED(result))
    {
        std::fprintf(stderr, "HRESULT=%08lX\n", static_cast<unsigned long>(result));
        throw std::runtime_error("Graphics fixture API failed");
    }
}
ComPtr<ID3DBlob> Compile(const char* source, const char* target)
{
    ComPtr<ID3DBlob> code, errors;
    Hr(D3DCompile(source, std::strlen(source), nullptr, nullptr, nullptr, "main", target,
        D3DCOMPILE_ENABLE_STRICTNESS, 0, &code, &errors));
    return code;
}
std::array<unsigned char, 16> FactoryBytes(const void* address)
{
    std::array<unsigned char, 16> bytes{};
    SIZE_T count = 0;
    Check(ReadProcessMemory(GetCurrentProcess(), address, bytes.data(), bytes.size(), &count) && count == bytes.size(),
          "Read real D3D11 factory entry bytes");
    return bytes;
}
std::uint32_t BufferHash(const std::array<std::uint16_t, 3>& indices, D3D11_BUFFER_DESC descriptor)
{
    std::uint32_t data = 0, hash = 0;
    Check(gimi::HashBuffer(descriptor, {indices.data(), sizeof(indices)}, data, hash), "Hash actual fixture index contents");
    return hash;
}
std::uint64_t ShaderHash(ID3DBlob* code)
{
    std::uint64_t hash = 0;
    const auto* bytes = static_cast<const unsigned char*>(code->GetBufferPointer());
    for (SIZE_T index = 0; index < code->GetBufferSize(); ++index) hash = (hash * 1099511628211ull) ^ bytes[index];
    return hash;
}
}

int wmain(int argumentCount, wchar_t** arguments)
{
    try
    {
        Check(argumentCount == 3, "Expected early/late and native/wrapped");
        const std::wstring timing = arguments[1], route = arguments[2];
        Check(timing == L"early" || timing == L"late", "Invalid ingress timing");
        Check(route == L"native" || route == L"wrapped", "Invalid factory route");
        const bool early = timing == L"early";
        const auto oldCode = Compile("float4 main():SV_Target{return float4(1,0,0,1);}", "ps_5_0");
        const auto newCode = Compile("float4 main():SV_Target{return float4(0,1,0,1);}", "ps_5_0");
        const auto oldVertexCode = Compile("float4 main(float2 position:POSITION):SV_Position{return float4(position,0,1);}", "vs_5_0");
        const auto newVertexCode = Compile("float4 main(float2 position:POSITION):SV_Position{return float4(position*.5,0,1);}", "vs_5_0");
        const std::array<std::uint16_t, 3> oldIndices{0, 1, 2}, newIndices{2, 1, 0};
        D3D11_BUFFER_DESC descriptor{};
        descriptor.ByteWidth = sizeof(oldIndices);
        descriptor.Usage = D3D11_USAGE_IMMUTABLE;
        descriptor.BindFlags = D3D11_BIND_INDEX_BUFFER;
        const auto oldHash = BufferHash(oldIndices, descriptor), newHash = BufferHash(newIndices, descriptor);
        Check(oldHash != newHash && ShaderHash(oldCode.Get()) != ShaderHash(newCode.Get()) &&
            ShaderHash(oldVertexCode.Get()) != ShaderHash(newVertexCode.Get()), "Future positive controls have distinct byte identities");
        const auto native = GetProcAddress(GetModuleHandleW(L"d3d11.dll"), "D3D11CreateDevice");
        Check(native != nullptr, "Resolve actual D3D11 factory");
        const auto before = FactoryBytes(reinterpret_cast<const void*>(native));
        using CreateFactory = HRESULT(WINAPI*)(REFIID, void**);
        const auto create = reinterpret_cast<CreateFactory>(GetProcAddress(GetModuleHandleW(L"dxgi.dll"), "CreateDXGIFactory1"));
        Check(create != nullptr, "Resolve source system DXGI factory before F6 entry");
        const auto factoryBefore = FactoryBytes(reinterpret_cast<const void*>(create));
        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> context;
        ComPtr<ID3D11PixelShader> oldShader, newShader;
        ComPtr<ID3D11VertexShader> oldVertex, newVertex;
        ComPtr<ID3D11Buffer> oldIndex, newIndex;
        const auto createDeviceAndOldObjects = [&] {
            Hr(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
                D3D11_SDK_VERSION, &device, nullptr, &context));
            Hr(device->CreatePixelShader(oldCode->GetBufferPointer(), oldCode->GetBufferSize(), nullptr, &oldShader));
            Hr(device->CreateVertexShader(oldVertexCode->GetBufferPointer(), oldVertexCode->GetBufferSize(), nullptr, &oldVertex));
            const D3D11_SUBRESOURCE_DATA data{oldIndices.data(), 0, 0};
            Hr(device->CreateBuffer(&descriptor, &data, &oldIndex));
            std::printf("device-return-and-immediate-objects pid=%lu timing=%ls device=%p context=%p ps=%p vs=%p ib=%p\n",
                GetCurrentProcessId(), timing.c_str(), device.Get(), context.Get(), oldShader.Get(), oldVertex.Get(), oldIndex.Get());
        };
        if (!early) createDeviceAndOldObjects();
        const auto module = LoadLibraryW(L"OptiScaler.dll");
        Check(module != nullptr, "Load actual isolated F6 DLL");
        const auto deadline = GetTickCount64() + 10000;
        while (FactoryBytes(reinterpret_cast<const void*>(native)) == before)
        {
            Check(GetTickCount64() < deadline, "D3D11 factory detour was not published");
            Sleep(10);
        }
        wchar_t loadedPath[32768]{};
        Check(GetModuleFileNameW(module, loadedPath, 32768) != 0, "Read actual loaded DLL path");
        std::printf("factory-entry-changed pid=%lu address=%p loaded=%ls\n", GetCurrentProcessId(), reinterpret_cast<void*>(native), loadedPath);
        const auto read = reinterpret_cast<gimi::runtime::ReadCaptureAtQuiescentPointV1>(GetProcAddress(module, "F6MiReadCaptureAtQuiescentPointV1"));
        Check(read != nullptr, "Resolve read-only production capture diagnostics");
        Check(read(device.Get(), nullptr, nullptr, nullptr) == FALSE, "Null diagnostic result rejects");
        gimi::runtime::CaptureDiagnostics invalid;
        invalid.size = sizeof(invalid) - 1;
        Check(read(device.Get(), nullptr, nullptr, &invalid) == FALSE && invalid.size == sizeof(invalid) - 1,
              "ABI size mismatch rejects before writing result");
        invalid.size = sizeof(invalid); invalid.version = 2;
        Check(read(device.Get(), nullptr, nullptr, &invalid) == FALSE && invalid.version == 2,
              "ABI version mismatch rejects before writing result");
        const auto inspect = [&](ID3D11DeviceChild* shader, ID3D11Buffer* buffer, bool shaderKnown, bool bufferKnown,
                                 std::uint64_t shaderHash, std::uint32_t bufferHash, const char* label) {
            gimi::runtime::CaptureDiagnostics snapshot;
            Check(read(device.Get(), shader, buffer, &snapshot) != FALSE, "Read actual production capture registry");
            std::printf("capture=%s pid=%u device_generation=%llu source=%u captured=%u coverage=%u future_creations=%u lost=%u "
                "shader=%p known=%u shader_hash=%016llX ib=%p known=%u content=%u buffer_hash=%08X message=%s\n",
                label, snapshot.pid, static_cast<unsigned long long>(snapshot.deviceGeneration), static_cast<unsigned>(snapshot.firstSource),
                snapshot.captured, snapshot.contextCoverage, snapshot.futureCreationCoverage, snapshot.coverageLost,
                shader, snapshot.shaderKnown, static_cast<unsigned long long>(snapshot.shaderHash), buffer,
                snapshot.bufferKnown, snapshot.bufferContentKnown, snapshot.bufferHash, snapshot.message);
            Check(snapshot.pid == GetCurrentProcessId() && snapshot.enabled, "Snapshot belongs to actual enabled host PID");
            Check(snapshot.captured && snapshot.deviceGeneration && snapshot.contextCoverage && snapshot.futureCreationCoverage &&
                snapshot.creationResult == 0 && !snapshot.coverageLost && !snapshot.opaque && !snapshot.exhausted,
                "Real device/context and future creation hooks are committed");
            Check(snapshot.firstSource == (early ? gimi::runtime::CaptureSource::DeviceCreation : gimi::runtime::CaptureSource::DeviceAdoption),
                  "Actual factory return and late adoption retain distinct origins");
            Check(static_cast<bool>(snapshot.shaderKnown) == shaderKnown && static_cast<bool>(snapshot.bufferKnown) == bufferKnown,
                  "Missed creation history is not invented");
            if (shaderKnown) Check(snapshot.shaderHash == shaderHash && snapshot.shaderObject &&
                snapshot.shaderDeviceGeneration == snapshot.deviceGeneration, "Shader bytecode identity binds actual capture generation");
            if (bufferKnown) Check(snapshot.bufferHash == bufferHash && snapshot.bufferContentKnown && snapshot.bufferObject &&
                snapshot.bufferDeviceGeneration == snapshot.deviceGeneration, "Initial buffer bytes bind actual capture generation");
            return snapshot.deviceGeneration;
        };
        if (early)
        {
            createDeviceAndOldObjects();
            inspect(oldShader.Get(), oldIndex.Get(), true, true, ShaderHash(oldCode.Get()), oldHash, "immediate-ps-ib");
            inspect(oldVertex.Get(), oldIndex.Get(), true, true, ShaderHash(oldVertexCode.Get()), oldHash, "immediate-vs-ib");
        }
        WNDCLASSW windowClass{};
        windowClass.lpfnWndProc = DefWindowProcW;
        windowClass.hInstance = GetModuleHandleW(nullptr);
        windowClass.lpszClassName = L"F6MiEarlyHookFixture";
        Check(RegisterClassW(&windowClass) != 0, "Register hidden fixture window");
        const auto window = CreateWindowExW(0, windowClass.lpszClassName, L"MI fixture", WS_OVERLAPPEDWINDOW,
            0, 0, 512, 512, nullptr, nullptr, windowClass.hInstance, nullptr);
        Check(window != nullptr, "Create hidden fixture window");
        ComPtr<IDXGIFactory2> factory;
        const auto factoryDeadline = GetTickCount64() + 10000;
        while (FactoryBytes(reinterpret_cast<const void*>(create)) == factoryBefore)
        {
            Check(GetTickCount64() < factoryDeadline, "Public DXGI factory hook was not published");
            Sleep(10);
        }
        std::printf("dxgi-factory-entry-changed pid=%lu address=%p\n", GetCurrentProcessId(), reinterpret_cast<void*>(create));
        Hr(create(IID_PPV_ARGS(&factory)));
        constexpr GUID wrappedFactoryId{0x1af622a3, 0x82d0, 0x49cd, {0x12, 0x4f, 0xcc, 0xe0, 0x51, 0x22, 0xc2, 0x22}};
        ComPtr<IUnknown> wrapper;
        const auto queried = factory->QueryInterface(wrappedFactoryId, &wrapper);
        Check(route == L"wrapped" ? SUCCEEDED(queried) : queried == E_NOINTERFACE, "Verify actual native/wrapped factory identity");
        DXGI_SWAP_CHAIN_DESC1 chainDescriptor{};
        chainDescriptor.Width = chainDescriptor.Height = 512;
        chainDescriptor.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        chainDescriptor.BufferCount = chainDescriptor.SampleDesc.Count = 1;
        chainDescriptor.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        chainDescriptor.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        ComPtr<IDXGISwapChain1> chain;
        Hr(factory->CreateSwapChainForHwnd(device.Get(), window, &chainDescriptor, nullptr, nullptr, &chain));
        inspect(oldShader.Get(), oldIndex.Get(), early, early, ShaderHash(oldCode.Get()), oldHash, "old-ps-old-ib");
        inspect(oldVertex.Get(), oldIndex.Get(), early, early, ShaderHash(oldVertexCode.Get()), oldHash, "old-vs-old-ib");
        Hr(device->CreatePixelShader(newCode->GetBufferPointer(), newCode->GetBufferSize(), nullptr, &newShader));
        Hr(device->CreateVertexShader(newVertexCode->GetBufferPointer(), newVertexCode->GetBufferSize(), nullptr, &newVertex));
        const D3D11_SUBRESOURCE_DATA newData{newIndices.data(), 0, 0};
        Hr(device->CreateBuffer(&descriptor, &newData, &newIndex));
        Check(oldShader.Get() != newShader.Get() && oldVertex.Get() != newVertex.Get() && oldIndex.Get() != newIndex.Get(),
              "Old objects remain alive beside distinct future creations");
        const auto generation = inspect(newShader.Get(), newIndex.Get(), true, true, ShaderHash(newCode.Get()), newHash, "new-ps-new-ib");
        Check(inspect(newVertex.Get(), newIndex.Get(), true, true, ShaderHash(newVertexCode.Get()), newHash, "new-vs-new-ib") == generation,
              "VS and PS belong to the same observed device generation");
        Check(inspect(oldShader.Get(), newIndex.Get(), early, true, ShaderHash(oldCode.Get()), newHash, "old-ps-new-ib") == generation,
              "Old shader remains Unknown after future buffer registration");
        Check(inspect(newShader.Get(), oldIndex.Get(), true, early, ShaderHash(newCode.Get()), oldHash, "new-ps-old-ib") == generation,
              "Old buffer remains Unknown after future shader registration");
        std::printf("PASS MI creation-history controls timing=%ls route=%ls registry_pairs=6 pid=%lu\n", timing.c_str(), route.c_str(), GetCurrentProcessId());
        return 0;
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "FAIL MI hook host: %s\n", error.what());
        return 1;
    }
}
