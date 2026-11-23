#include <mods/gimi/GimiTextRender.h>
#include <mods/gimi/third_party/textprinter/TextPrinterSource.h>
#include "TextRenderFixture.h"
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace
{
using Microsoft::WRL::ComPtr;
unsigned checks = 0;
void Check(bool value, const char* message)
{
    ++checks;
    if (!value) throw std::runtime_error(message);
}
void Hr(HRESULT result, const char* message) { Check(SUCCEEDED(result), message); }
void Write(const std::filesystem::path& path, std::string_view text)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    Check(static_cast<bool>(file), "Write immutable test input");
}
std::shared_ptr<const gimi::Plan> Plan(const std::filesystem::path& root, std::string_view blend)
{
    Write(root / "Shaders/TextPrinter.hlsl", gimi::detail::FixedTextPrinter);
    Write(root / "Font.dds", "font is supplied by real GPU fixture");
    Write(root / "main.ini", gimi::test::TextRenderConfig(blend));
    gimi::LoadRequest load; load.root = root; load.files = {"main.ini"};
    const auto loaded = gimi::LoadConfig(load);
    Check(static_cast<bool>(loaded), "Load actual common text command grammar");
    gimi::CompileRequest compile; compile.config = loaded.config; compile.entries = {"commandlistentry"};
    const auto compiled = gimi::CompilePlan(compile);
    Check(static_cast<bool>(compiled), "Compile actual common text command grammar");
    return compiled.plan;
}
ComPtr<ID3D11ShaderResourceView> Buffer(ID3D11Device* device, const void* data, UINT bytes, UINT stride)
{
    D3D11_BUFFER_DESC description{};
    description.ByteWidth = bytes; description.Usage = D3D11_USAGE_IMMUTABLE;
    description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (stride) { description.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED; description.StructureByteStride = stride; }
    D3D11_SUBRESOURCE_DATA initial{}; initial.pSysMem = data;
    ComPtr<ID3D11Buffer> buffer;
    Hr(device->CreateBuffer(&description, &initial, buffer.GetAddressOf()), "Create current GPU text buffer");
    D3D11_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format = stride ? DXGI_FORMAT_UNKNOWN : DXGI_FORMAT_R32_UINT;
    view.ViewDimension = D3D11_SRV_DIMENSION_BUFFER; view.Buffer.NumElements = bytes / (stride ? stride : 4);
    ComPtr<ID3D11ShaderResourceView> result;
    Hr(device->CreateShaderResourceView(buffer.Get(), &view, result.GetAddressOf()), "Create current GPU text buffer view");
    return result;
}
void Wait(ID3D11Device* device, ID3D11DeviceContext* context)
{
    D3D11_QUERY_DESC description{D3D11_QUERY_EVENT, 0};
    ComPtr<ID3D11Query> query;
    Hr(device->CreateQuery(&description, query.GetAddressOf()), "Create owning-context completion event");
    context->End(query.Get()); context->Flush();
    const auto start = std::chrono::steady_clock::now();
    HRESULT result;
    while ((result = context->GetData(query.Get(), nullptr, 0, 0)) == S_FALSE)
    {
        Check(std::chrono::steady_clock::now() - start < std::chrono::seconds(15), "GPU text event completes");
        Sleep(1);
    }
    Hr(result, "Observe actual completion of current text work");
}
void Run(const std::filesystem::path& root, D3D_DRIVER_TYPE driver)
{
    const auto window = CreateWindowExW(0, L"STATIC", L"F6 MI text blend fixture", WS_OVERLAPPED,
        0, 0, 64, 64, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    Check(window != nullptr, "Create fixture-owned hidden window");
    struct WindowOwner { HWND window; ~WindowOwner() { DestroyWindow(window); } } owner{window};
    DXGI_SWAP_CHAIN_DESC swap{};
    swap.BufferDesc.Width = swap.BufferDesc.Height = 64; swap.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    swap.SampleDesc.Count = 1; swap.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT | DXGI_USAGE_SHADER_INPUT;
    swap.BufferCount = 1; swap.OutputWindow = window; swap.Windowed = TRUE; swap.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    ComPtr<ID3D11Device> device; ComPtr<ID3D11DeviceContext> context; ComPtr<IDXGISwapChain> chain;
    const D3D_FEATURE_LEVEL requested[] = {D3D_FEATURE_LEVEL_11_0};
    D3D_FEATURE_LEVEL level{};
    Hr(D3D11CreateDeviceAndSwapChain(nullptr, driver, nullptr, 0, requested, 1, D3D11_SDK_VERSION,
        &swap, chain.GetAddressOf(), device.GetAddressOf(), &level, context.GetAddressOf()), "Create real text device and swapchain");
    Check(level >= D3D_FEATURE_LEVEL_11_0, "Use actual FL11 text shader contract");
    std::shared_ptr<const gimi::NativeTextShaderLibrary> libraries[2];
    for (unsigned i = 0; i < 2; ++i)
    {
        const auto plan = Plan(root / std::to_string(i), i ? "add one inv_src_alpha" : "add src_alpha inv_src_alpha");
        std::vector<gimi::Diagnostic> diagnostics;
        libraries[i] = gimi::CreateNativeTextShaderLibrary(plan, device.Get(), diagnostics);
        Check(libraries[i] && diagnostics.empty() && libraries[i]->stages.size() == 1,
              "Authenticate original TextPrinter and create declared GPU pipeline");
        D3D11_BLEND_DESC description{}; libraries[i]->stages[0].blend->GetDesc(&description);
        Check(description.RenderTarget[0].SrcBlend == (i ? D3D11_BLEND_ONE : D3D11_BLEND_SRC_ALPHA) &&
              description.RenderTarget[0].DestBlend == D3D11_BLEND_INV_SRC_ALPHA &&
              description.RenderTarget[0].SrcBlendAlpha == D3D11_BLEND_ONE &&
              description.RenderTarget[0].DestBlendAlpha == D3D11_BLEND_ZERO,
              "GPU state retains independent RGB and alpha factors");
    }
    ComPtr<ID3D11Texture2D> backbuffer;
    Hr(chain->GetBuffer(0, IID_PPV_ARGS(backbuffer.GetAddressOf())), "Retain authentic fixture backbuffer");
    ComPtr<ID3D11RenderTargetView> target;
    Hr(device->CreateRenderTargetView(backbuffer.Get(), nullptr, target.GetAddressOf()), "Create backbuffer output view");
    D3D11_TEXTURE2D_DESC readDescription{}; backbuffer->GetDesc(&readDescription);
    readDescription.Usage = D3D11_USAGE_STAGING; readDescription.BindFlags = 0;
    readDescription.CPUAccessFlags = D3D11_CPU_ACCESS_READ; readDescription.MiscFlags = 0;
    ComPtr<ID3D11Texture2D> readback;
    Hr(device->CreateTexture2D(&readDescription, nullptr, readback.GetAddressOf()), "Create independent pixel oracle readback");
    const std::vector<float> fontPixels(256 * 96, 0);
    D3D11_TEXTURE2D_DESC fontDescription{};
    fontDescription.Width = 256; fontDescription.Height = 96; fontDescription.MipLevels = fontDescription.ArraySize = 1;
    fontDescription.Format = DXGI_FORMAT_R32_FLOAT; fontDescription.SampleDesc.Count = 1;
    fontDescription.Usage = D3D11_USAGE_IMMUTABLE; fontDescription.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA fontInitial{}; fontInitial.pSysMem = fontPixels.data(); fontInitial.SysMemPitch = 256 * sizeof(float);
    ComPtr<ID3D11Texture2D> font;
    Hr(device->CreateTexture2D(&fontDescription, &fontInitial, font.GetAddressOf()), "Create real font input");
    ComPtr<ID3D11ShaderResourceView> fontView;
    Hr(device->CreateShaderResourceView(font.Get(), nullptr, fontView.GetAddressOf()), "Create font SRV");
    const std::vector<unsigned> positions(4096 * 4, 0);
    const auto positionsView = Buffer(device.Get(), positions.data(), static_cast<UINT>(positions.size() * sizeof(unsigned)), 16);
    const unsigned text[] = {0}; const auto textView = Buffer(device.Get(), text, sizeof(text), 0);
    const float parameters[] = {-0.5f, 0.5f, 0.5f, -0.5f, 1, 1, 1, 1, 0.4f, 0.2f, 0.1f, 0.5f, 0, 0, 0, 0, 0, 1};
    const auto parameterView = Buffer(device.Get(), parameters, sizeof(parameters), sizeof(parameters));
    const float iniValues[] = {64, 64, 0, 96};
    D3D11_TEXTURE1D_DESC iniDescription{};
    iniDescription.Width = iniDescription.MipLevels = iniDescription.ArraySize = 1;
    iniDescription.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    iniDescription.Usage = D3D11_USAGE_IMMUTABLE; iniDescription.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA iniInitial{}; iniInitial.pSysMem = iniValues;
    ComPtr<ID3D11Texture1D> ini;
    Hr(device->CreateTexture1D(&iniDescription, &iniInitial, ini.GetAddressOf()), "Create authentic shader parameter format");
    ComPtr<ID3D11ShaderResourceView> iniView;
    Hr(device->CreateShaderResourceView(ini.Get(), nullptr, iniView.GetAddressOf()), "Create text parameter SRV");
    D3D11_BLEND_DESC inheritedDescription{}; inheritedDescription.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    ComPtr<ID3D11BlendState> inheritedBlend;
    Hr(device->CreateBlendState(&inheritedDescription, inheritedBlend.GetAddressOf()), "Create distinct inherited pipeline state");
    const float inheritedFactors[] = {0.1f, 0.2f, 0.3f, 0.4f};
    const D3D11_VIEWPORT inheritedViewport{3, 5, 11, 13, 0.2f, 0.8f};
    auto* originalTarget = target.Get();
    context->OMSetRenderTargets(1, &originalTarget, nullptr);
    context->OMSetBlendState(inheritedBlend.Get(), inheritedFactors, 0x55555555u);
    context->RSSetViewports(1, &inheritedViewport);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    gimi::NativeTextDrawState draw;
    Check(draw.Initialize(device.Get()), "Preallocate shared text draw state");
    // Independent formulas for S=(.4,.2,.1,.5), D=(.1,.3,.2,.8).
    // Each sequence uses two consecutive actual TextPrinter draws, without a clear between them.
    const float expected[2][2][4] = {{{0.25f,0.25f,0.15f,0.5f},{0.525f,0.325f,0.175f,0.5f}},
                                    {{0.45f,0.35f,0.2f,0.5f},{0.425f,0.275f,0.15f,0.5f}}};
    for (unsigned sequence = 0; sequence < 2; ++sequence)
    {
        const float destination[] = {0.1f,0.3f,0.2f,0.8f}; context->ClearRenderTargetView(target.Get(), destination);
        Check(draw.Prepare(context.Get(), chain.Get(), device.Get(), window), "Prepare authentic current backbuffer and snapshot");
        for (unsigned step = 0; step < 2; ++step)
        {
            const unsigned index = sequence ^ step;
            Check(draw.Draw(context.Get(), libraries[index]->stages[0], fontView.Get(), positionsView.Get(),
                textView.Get(), parameterView.Get(), iniView.Get()), "Execute real original TextPrinter pipeline");
            context->CopyResource(readback.Get(), backbuffer.Get()); Wait(device.Get(), context.Get());
            D3D11_MAPPED_SUBRESOURCE mapped{};
            Hr(context->Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped), "Map completed current text pixels");
            const auto* pixel = static_cast<const unsigned char*>(mapped.pData) + 32 * mapped.RowPitch + 32 * 4;
            bool correct = true;
            for (unsigned channel = 0; channel < 4; ++channel)
                correct = correct && std::abs(pixel[channel] / 255.0f - expected[sequence][step][channel]) < 0.012f;
            context->Unmap(readback.Get(), 0);
            Check(correct, "Half-transparent RGB and alpha match independent blend oracle");
            ComPtr<ID3D11BlendState> restored; FLOAT factors[4]{}; UINT mask = 0;
            context->OMGetBlendState(restored.GetAddressOf(), factors, &mask);
            Check(restored.Get() == inheritedBlend.Get() && mask == 0x55555555u, "Restore original OM state after each text draw");
            for (unsigned channel = 0; channel < 4; ++channel)
                Check(factors[channel] == inheritedFactors[channel], "Restore every original blend factor");
            D3D11_VIEWPORT viewport{}; UINT count = 1; context->RSGetViewports(&count, &viewport);
            Check(count == 1 && viewport.TopLeftX == 3 && viewport.TopLeftY == 5 && viewport.Width == 11 &&
                  viewport.Height == 13 && viewport.MinDepth == 0.2f && viewport.MaxDepth == 0.8f,
                  "Restore complete original viewport after each text draw");
            D3D11_PRIMITIVE_TOPOLOGY topology{}; context->IAGetPrimitiveTopology(&topology);
            Check(topology == D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, "Restore original primitive topology");
        }
        draw.Restore(context.Get()); draw.ReleaseTransient();
    }
    ComPtr<ID3D11ShaderResourceView> hostile;
    Hr(device->CreateShaderResourceView(backbuffer.Get(), nullptr, hostile.GetAddressOf()), "Create actual backbuffer-read conflict");
    context->OMSetRenderTargets(0, nullptr, nullptr);
    auto* conflicting = hostile.Get(); context->VSSetShaderResources(5, 1, &conflicting);
    ComPtr<ID3D11ShaderResourceView> observedConflict;
    context->VSGetShaderResources(5, 1, observedConflict.GetAddressOf());
    Check(observedConflict.Get() == hostile.Get(), "Negative control has a physically bound read hazard");
    Check(!draw.Prepare(context.Get(), chain.Get(), device.Get(), window), "Backbuffer read hazard remains refused before draw");
    ID3D11ShaderResourceView* nullView = nullptr; context->VSSetShaderResources(5, 1, &nullView);
    Wait(device.Get(), context.Get()); context->ClearState();
    std::cout << (driver == D3D_DRIVER_TYPE_WARP ? "WARP" : "HARDWARE") << ": 4 real half-alpha TextPrinter draws; state restored; hazard refused\n";
}
}
int main(int argc, char** argv)
{
    try
    {
        Check(argc > 0, "Executable path exists");
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto root = std::filesystem::absolute(argv[0]).parent_path() / ("text-blend-" + std::to_string(stamp));
        Run(root / "warp", D3D_DRIVER_TYPE_WARP);
        Run(root / "hardware", D3D_DRIVER_TYPE_HARDWARE);
        std::cout << "MiTextBlend: " << checks << " production shader/state/pixel checks passed\n";
        return 0;
    }
    catch (const std::exception& error)
    { std::cerr << "MiTextBlend FAIL after " << checks << " checks: " << error.what() << '\n'; return 1; }
}
