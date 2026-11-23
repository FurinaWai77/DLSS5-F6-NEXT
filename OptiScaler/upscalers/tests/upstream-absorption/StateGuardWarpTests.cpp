// SPDX-License-Identifier: GPL-3.0-or-later
#define NOMINMAX
#include "../../Dx11BridgeStateGuard.h"
#include <d3dcompiler.h>
#include <d3d11sdklayers.h>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>

using Microsoft::WRL::ComPtr;
namespace
{
unsigned checks = 0;
void Check(bool value, const char* label)
{
    ++checks;
    if (!value) throw std::runtime_error(label);
}
ComPtr<ID3DBlob> Compile(const char* code)
{
    ComPtr<ID3DBlob> blob, errors;
    const auto hr = D3DCompile(code, std::strlen(code), nullptr, nullptr, nullptr, "main", "cs_5_0",
        D3DCOMPILE_SKIP_OPTIMIZATION, 0, &blob, &errors);
    if (FAILED(hr) && errors) std::fprintf(stderr, "%s\n", static_cast<const char*>(errors->GetBufferPointer()));
    Check(SUCCEEDED(hr), "compile compute canary");
    return blob;
}
struct Buffer
{
    ComPtr<ID3D11Buffer> resource;
    ComPtr<ID3D11ShaderResourceView> srv;
    ComPtr<ID3D11UnorderedAccessView> uav;
};
Buffer MakeBuffer(ID3D11Device* device, UINT value, bool counter = false)
{
    Buffer result;
    D3D11_BUFFER_DESC desc {};
    desc.ByteWidth = 16 * sizeof(UINT);
    desc.StructureByteStride = sizeof(UINT);
    desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
    UINT data[16] {value};
    D3D11_SUBRESOURCE_DATA initial {data, 0, 0};
    Check(SUCCEEDED(device->CreateBuffer(&desc, &initial, &result.resource)), "create canary buffer");
    Check(SUCCEEDED(device->CreateShaderResourceView(result.resource.Get(), nullptr, &result.srv)), "create canary SRV");
    D3D11_UNORDERED_ACCESS_VIEW_DESC view {};
    view.Format = DXGI_FORMAT_UNKNOWN;
    view.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
    view.Buffer.NumElements = 16;
    view.Buffer.Flags = counter ? D3D11_BUFFER_UAV_FLAG_COUNTER : 0;
    Check(SUCCEEDED(device->CreateUnorderedAccessView(result.resource.Get(), &view, &result.uav)), "create canary UAV");
    return result;
}
UINT Read(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11Buffer* source)
{
    D3D11_BUFFER_DESC desc {};
    source->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.MiscFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Buffer> staging;
    Check(SUCCEEDED(device->CreateBuffer(&desc, nullptr, &staging)), "create readback buffer");
    context->CopyResource(staging.Get(), source);
    D3D11_MAPPED_SUBRESOURCE mapped {};
    Check(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "read canary GPU result");
    const UINT value = *static_cast<const UINT*>(mapped.pData);
    context->Unmap(staging.Get(), 0);
    return value;
}
void Run(D3D_FEATURE_LEVEL requested)
{
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    D3D_FEATURE_LEVEL actual {};
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_DEBUG,
        &requested, 1, D3D11_SDK_VERSION, &device, &actual, &context);
    const bool debug = SUCCEEDED(hr);
    if (FAILED(hr)) hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0,
        &requested, 1, D3D11_SDK_VERSION, &device, &actual, &context);
    Check(SUCCEEDED(hr) && actual == requested, "create requested WARP feature level");
    ComPtr<ID3D11InfoQueue> info;
    device.As(&info);
    auto input = MakeBuffer(device.Get(), 7);
    auto output = MakeBuffer(device.Get(), 0);
    auto counted = MakeBuffer(device.Get(), 0, true);
    const auto blob = Compile("StructuredBuffer<uint> src:register(t0); RWStructuredBuffer<uint> dst:register(u0);"
        "cbuffer Values:register(b0){uint add;}; [numthreads(1,1,1)] void main(){dst[0]=src[0]+add;}");
    const auto otherBlob = Compile("RWStructuredBuffer<uint> dst:register(u0);"
        "[numthreads(1,1,1)] void main(){dst[0]=999;}");
    ComPtr<ID3D11ComputeShader> shader, other;
    Check(SUCCEEDED(device->CreateComputeShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &shader)),
        "create original game shader");
    Check(SUCCEEDED(device->CreateComputeShader(otherBlob->GetBufferPointer(), otherBlob->GetBufferSize(), nullptr, &other)),
        "create temporary pass shader");
    D3D11_BUFFER_DESC constants {};
    constants.ByteWidth = 16;
    constants.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    const UINT constantData[4] {100};
    D3D11_SUBRESOURCE_DATA initial {constantData, 0, 0};
    ComPtr<ID3D11Buffer> cb;
    Check(SUCCEEDED(device->CreateBuffer(&constants, &initial, &cb)), "create game constants");
    const UINT lastSlot = requested >= D3D_FEATURE_LEVEL_11_1 ? D3D11_1_UAV_SLOT_COUNT - 1
                                                           : D3D11_PS_CS_UAV_REGISTER_COUNT - 1;
    for (int mode = 0; mode != 3; ++mode)
    {
        context->ClearState();
        context->CSSetShader(shader.Get(), nullptr, 0);
        auto* srv = input.srv.Get();
        auto* uav = output.uav.Get();
        auto* rawCb = cb.Get();
        auto* countUav = counted.uav.Get();
        const UINT count = 5;
        context->CSSetShaderResources(0, 1, &srv);
        context->CSSetConstantBuffers(0, 1, &rawCb);
        context->CSSetUnorderedAccessViews(0, 1, &uav, nullptr);
        context->CSSetUnorderedAccessViews(lastSlot, 1, &countUav, &count);
        if (info) info->ClearStoredMessages();
        try
        {
            Dx11BridgeStateGuard guard(context.Get(), actual);
            ComPtr<ID3D11UnorderedAccessView> cleared;
            context->CSGetUnorderedAccessViews(0, 1, &cleared);
            Check(!cleared, "entry clears original game write binding");
            auto* readOriginalOutput = output.srv.Get();
            context->CSSetShaderResources(0, 1, &readOriginalOutput);
            ComPtr<ID3D11ShaderResourceView> accepted;
            context->CSGetShaderResources(0, 1, &accepted);
            Check(accepted.Get() == output.srv.Get(), "input formerly bound as game UAV can be read by pass");
            context->CSSetShader(other.Get(), nullptr, 0);
            auto* temporaryWrite = input.uav.Get();
            context->CSSetUnorderedAccessViews(0, 1, &temporaryWrite, nullptr);
            ID3D11Buffer* emptyConstant = nullptr;
            context->CSSetConstantBuffers(0, 1, &emptyConstant);
            if (mode == 1) throw 1;
            if (mode == 2) { guard.Restore(); guard.Restore(); }
        }
        catch (int) {}
        ComPtr<ID3D11ComputeShader> restored;
        context->CSGetShader(&restored, nullptr, nullptr);
        Check(restored.Get() == shader.Get(), "game shader restored on every exit");
        ComPtr<ID3D11ShaderResourceView> restoredInput;
        context->CSGetShaderResources(0, 1, &restoredInput);
        Check(restoredInput.Get() == input.srv.Get(), "game SRV restores after conflicting temporary UAV");
        context->Dispatch(1, 1, 1);
        Check(Read(device.Get(), context.Get(), output.resource.Get()) == 107, "next game dispatch produces original pixels");
        D3D11_BUFFER_DESC countDesc {};
        countDesc.ByteWidth = 16;
        ComPtr<ID3D11Buffer> countResult;
        Check(SUCCEEDED(device->CreateBuffer(&countDesc, nullptr, &countResult)), "create counter result");
        context->CopyStructureCount(countResult.Get(), 0, counted.uav.Get());
        Check(Read(device.Get(), context.Get(), countResult.Get()) == 5, "hidden append/consume counter preserved");
        if (info)
        {
            for (UINT64 i = 0; i < info->GetNumStoredMessages(); ++i)
            {
                SIZE_T size = 0;
                info->GetMessage(i, nullptr, &size);
                auto bytes = std::make_unique<unsigned char[]>(size);
                auto* message = reinterpret_cast<D3D11_MESSAGE*>(bytes.get());
                info->GetMessage(i, message, &size);
                if (message->Severity <= D3D11_MESSAGE_SEVERITY_WARNING)
                    std::fprintf(stderr, "D3D11: %s\n", message->pDescription);
                Check(message->Severity > D3D11_MESSAGE_SEVERITY_WARNING, "no state or feature-level debug warnings");
            }
        }
    }
    context->ClearState();
    {
        Dx11BridgeStateGuard guard(context.Get(), actual);
        context->CSSetShader(other.Get(), nullptr, 0);
    }
    ComPtr<ID3D11ComputeShader> nullShader;
    context->CSGetShader(&nullShader, nullptr, nullptr);
    Check(!nullShader, "original null compute shader restored");
    context->ClearState();
    std::printf("WARP feature-level=0x%X debug-layer=%d passed\n", static_cast<unsigned>(actual), debug);
}

void LinkedShader()
{
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    Check(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
        D3D11_SDK_VERSION, &device, nullptr, &context)), "create linkage WARP device");
    const auto blob = Compile("interface IValue{uint Value();};"
        "class AddThree:IValue{uint Value(){return 3;}}; AddThree concrete; IValue selected;"
        "RWStructuredBuffer<uint> dst:register(u0);"
        "[numthreads(1,1,1)] void main(){dst[0]=selected.Value();}");
    ComPtr<ID3D11ClassLinkage> linkage;
    ComPtr<ID3D11ComputeShader> shader;
    ComPtr<ID3D11ClassInstance> instance;
    Check(SUCCEEDED(device->CreateClassLinkage(&linkage)), "create actual shader class linkage");
    Check(SUCCEEDED(device->CreateComputeShader(blob->GetBufferPointer(), blob->GetBufferSize(), linkage.Get(), &shader)),
        "create shader with dynamic class slot");
    Check(SUCCEEDED(linkage->CreateClassInstance("AddThree", 0, 0, 0, 0, &instance)), "create linked class instance");
    auto output = MakeBuffer(device.Get(), 0);
    auto* rawInstance = instance.Get();
    auto* uav = output.uav.Get();
    context->CSSetShader(shader.Get(), &rawInstance, 1);
    context->CSSetUnorderedAccessViews(0, 1, &uav, nullptr);
    {
        Dx11BridgeStateGuard guard(context.Get(), device->GetFeatureLevel());
        context->CSSetShader(nullptr, nullptr, 0);
    }
    ID3D11ClassInstance* restoredClass = nullptr;
    ComPtr<ID3D11ComputeShader> restoredShader;
    UINT classCount = 1;
    context->CSGetShader(&restoredShader, &restoredClass, &classCount);
    Check(restoredShader.Get() == shader.Get() && classCount == 1 && restoredClass == instance.Get(),
        "shader and dynamic class instance identity restored together");
    if (restoredClass) restoredClass->Release();
    context->Dispatch(1, 1, 1);
    Check(Read(device.Get(), context.Get(), output.resource.Get()) == 3, "restored linked shader executes its original class");
    context->ClearState();
}
}
int main()
{
    try { Run(D3D_FEATURE_LEVEL_11_0); Run(D3D_FEATURE_LEVEL_11_1); LinkedShader(); }
    catch (const std::exception& error) { std::fprintf(stderr, "FAILED: %s\n", error.what()); return 1; }
    std::printf("StateGuardWarp: %u checks passed\n", checks);
}
