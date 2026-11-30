#pragma once
#include <mods/gimi/GimiDx11Executor.h>
#include <d3d11_4.h>

struct CameraBuffer final : gimi::Dx11GameLease { Microsoft::WRL::ComPtr<ID3D11Buffer> buffer; };
struct CameraPipeline final : gimi::Dx11PipelineOwner {};

struct CameraPacket final : gimi::Dx11ResourceProvider, gimi::Dx11DrawOwner
{
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    ID3D11PixelShader* expectedPixel = nullptr;
    ID3D11ShaderResourceView* expectedView = nullptr;
    gimi::Dx11RetainedBinding vertex;
    std::shared_ptr<const gimi::Dx11ExecutionLease> pending;
    Microsoft::WRL::ComPtr<ID3D11Fence> fence;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext4> queue;
    std::uint64_t serial = 0;
    bool internal = false, verified = false, submitted = false;
    bool Current(ID3D11Device* actual, ID3D11DeviceContext* immediate, const gimi::DrawEpochs&) const noexcept override
    { return actual == device && immediate == context; }
    bool Reserve(std::shared_ptr<const gimi::Dx11ExecutionLease> packet, std::uint64_t& ticket) noexcept override
    { if (pending) return false; pending = std::move(packet); ticket = ++serial; submitted = false; return true; }
    bool Extend(std::uint64_t ticket, std::uint64_t) noexcept override { return pending && ticket == serial; }
    bool Commit(std::uint64_t ticket) noexcept override { return pending && ticket == serial; }
    bool Finish(std::uint64_t ticket, gimi::Dx11ExecutionOutcome outcome) noexcept override
    {
        if (!pending || serial != ticket) return false;
        if (outcome == gimi::Dx11ExecutionOutcome::NoGpuWork) { pending.reset(); return true; }
        return submitted = outcome == gimi::Dx11ExecutionOutcome::Submitted && SUCCEEDED(queue->Signal(fence.Get(), ticket));
    }
    bool Retire()
    {
        if (!pending || !submitted) return false;
        auto event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!event) return false;
        context->Flush();
        const bool ready = SUCCEEDED(fence->SetEventOnCompletion(serial, event)) && WaitForSingleObject(event, 3000) == WAIT_OBJECT_0;
        CloseHandle(event);
        const auto completed = fence->GetCompletedValue();
        if (!ready || completed == UINT64_MAX || completed < serial) return false;
        pending.reset(); return true;
    }
    bool EnterInternal(ID3D11DeviceContext* immediate, std::uint64_t& token) noexcept override
    { if (internal || immediate != context) return false; token = 1; return internal = true; }
    bool InternalActive(ID3D11DeviceContext* immediate) const noexcept override { return immediate == context && internal; }
    void LeaveInternal(ID3D11DeviceContext*, std::uint64_t) noexcept override { internal = false; }
    bool SupportsRaster(bool indexed) const noexcept override { return !indexed; }
    gimi::Dx11RasterResult SubmitRaster(ID3D11DeviceContext* immediate, const gimi::Dx11RasterCommand& command) noexcept override
    {
        Microsoft::WRL::ComPtr<ID3D11PixelShader> pixel;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> texture;
        immediate->PSGetShader(&pixel, nullptr, nullptr);
        immediate->PSGetShaderResources(gimi::IniParameterRegister, 1, &texture);
        verified = pending && !submitted && internal && command.originalBoundary && pixel.Get() == expectedPixel && texture.Get() == expectedView;
        command.InvokeOriginal(immediate); return {true, true, true};
    }
    bool StableForInvocation(const gimi::Dx11PipelineBinding&) const noexcept override { return true; }
    bool CurrentBinding(gimi::Target target, gimi::Binding& binding) const noexcept override
    {
        if (target == gimi::Target{gimi::TargetKind::VertexBuffer, 0}) { binding = vertex.value.binding; return true; }
        binding = {}; return target.kind == gimi::TargetKind::IndexBuffer;
    }
    bool ResolveGame(gimi::Binding binding, gimi::Dx11RetainedBinding& retained) const noexcept override
    { if (binding != vertex.value.binding) return false; retained = vertex; return true; }
    bool RetainVertexRead(ID3D11Resource*, ID3D11ShaderResourceView*, gimi::Dx11VertexReadLease&) const noexcept override { return false; }
    bool Indices(const gimi::Dx11LeaseView&, DXGI_FORMAT, UINT, UINT, UINT, gimi::IndexWindow&) const noexcept override { return false; }
};
