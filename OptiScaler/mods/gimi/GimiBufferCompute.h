#pragma once

#include "GimiDx11Resources.h"

namespace gimi
{
struct BufferComputeShader
{
    struct DispatchLayout
    {
        std::array<UINT, 3> inputStrides{};
        std::array<UINT, 8> outputStrides{};
        UINT threads = 0, firstPose = 0, lastPose = 0;
        bool batched = false;
    } native;
    Microsoft::WRL::ComPtr<ID3D11ComputeShader> shader;
    std::array<UINT, 14> constantBytes{};
    UINT structuredStride = 0;
    bool parameters = false;
    std::string error;
};
struct BufferComputeLibrary
{
    std::shared_ptr<const Plan> plan;
    std::vector<BufferComputeShader> shaders;
};
std::shared_ptr<const BufferComputeLibrary> CreateBufferComputeLibrary(
    std::shared_ptr<const Plan>, ID3D11Device*, std::vector<Diagnostic>&);
bool NoComputeOutputConflict(ID3D11DeviceContext*, ID3D11Resource*) noexcept;

// A typed float view of the exact IA byte range. Source ownership belongs to
// each dispatch, never to an untyped pointer or an assumed immutable VB hash.
struct BufferComputeInput
{
    Microsoft::WRL::ComPtr<ID3D11Buffer> copy;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
    UINT sourceBytes = 0, offset = 0;
};
struct BufferComputeDispatch
{
    std::shared_ptr<const BufferComputeLibrary> library;
    std::shared_ptr<const Dx11StaticResources> statics;
    std::shared_ptr<const BufferComputeInput> input;
    Dx11VertexReadLease vertex;
    std::array<Dx11VertexReadLease, 14> constants;
    std::array<UINT, 14> first{}, count{}, savedFirst{}, savedCount{};
    std::array<Microsoft::WRL::ComPtr<ID3D11Buffer>, 14> savedConstants;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext1> ranges;
    Microsoft::WRL::ComPtr<ID3D11ComputeShader> savedShader;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> savedInput, savedParameters;
    Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> savedOutput;
    Dx11LeaseView output;
    Id shader = InvalidId;
    UINT x = 0, y = 0, z = 0;
};
struct BufferStoreResult
{
    bool ready = false, issued = false;
    std::uint64_t invocation = 0, writeVersion = 0, microseconds = 0;
};

// One serial immediate-context session. Shader/staging creation is load-owned;
// requested VB copy shapes are created at the existing Present preparation.
// Dispatch objects are packet-owned until the existing real queue/fence retires.
class Dx11BufferCompute final
{
    struct Storage;
    std::unique_ptr<Storage> state_;
public:
    Dx11BufferCompute(ID3D11Device*, std::shared_ptr<const Dx11StaticResources>,
                      std::shared_ptr<const BufferComputeLibrary>);
    ~Dx11BufferCompute();
    void PrepareInputs(); // off draw, existing internal suppression required
    bool Prepare(ID3D11DeviceContext*, const Action&, Dx11ResourceProvider&,
                 BufferComputeDispatch&) noexcept;
    bool Submit(ID3D11DeviceContext*, const BufferComputeDispatch*, ID3D11ShaderResourceView*) noexcept;
    bool CanClear(Binding, Dx11LeaseView&) const noexcept;
    bool Clear(ID3D11DeviceContext*, Binding) noexcept;
    // Caller reserves failure retention BEFORE this synchronous GPU copy/Map.
    // A successful Map proves this copy complete, not an unrelated retirement.
    BufferStoreResult ReadScalar(ID3D11DeviceContext*, Binding, Id floatIndex,
                                 std::uint64_t invocation, float&) noexcept;
};
}
