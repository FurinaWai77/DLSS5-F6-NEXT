#include "mods/gimi/GimiPipelineDiagnostics.h"
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

namespace
{
thread_local std::size_t allocations = 0;
void Require(bool condition, const char* message)
{
    if (!condition) { std::fprintf(stderr, "%s\n", message); std::exit(1); }
}
}

void* operator new(std::size_t bytes)
{
    ++allocations;
    if (auto* allocation = std::malloc(bytes ? bytes : 1)) return allocation;
    throw std::bad_alloc{};
}
void* operator new[](std::size_t bytes) { return ::operator new(bytes); }
void operator delete(void* allocation) noexcept { std::free(allocation); }
void operator delete[](void* allocation) noexcept { std::free(allocation); }
void operator delete(void* allocation, std::size_t) noexcept { std::free(allocation); }
void operator delete[](void* allocation, std::size_t) noexcept { std::free(allocation); }

int main()
{
    using namespace gimi;
    using Microsoft::WRL::ComPtr;
    constexpr char hlsl[] = "float4 main(float4 position : POSITION) : SV_Position { return position; }";
    ComPtr<ID3DBlob> code;
    Require(SUCCEEDED(D3DCompile(hlsl, sizeof(hlsl) - 1, nullptr, nullptr, nullptr,
        "main", "vs_5_0", 0, 0, &code, nullptr)), "compile authentic VS 5.0");
    ComPtr<ID3D11ShaderReflection> reflection;
    D3D11_SHADER_DESC desc{};
    Require(SUCCEEDED(D3DReflect(code->GetBufferPointer(), code->GetBufferSize(), IID_PPV_ARGS(&reflection))) &&
        SUCCEEDED(reflection->GetDesc(&desc)), "reflect exact VS");
    const auto capture = [&](std::uint64_t object, std::uint64_t generation) {
        return CaptureShaderSource({Knowledge::Known, 0x8F1E, object, generation}, ShaderModel::VS50,
            code->GetBufferPointer(), code->GetBufferSize(), *reflection.Get(), desc);
    };

    auto warm = capture(1, 1);
    Require(warm.status == ShaderSourceStatus::Ready && warm.source, "admit warm shader");
    const auto charge = warm.source->PayloadBytes();
    Require(charge == sizeof(ShaderSource) + 2 * sizeof(ShaderSignatureParameter) + warm.source->Bytes().capacity() &&
        charge < sizeof(ShaderSignature), "only real signature entries are charged");
    Require(MatchesOriginalShaderSignature(*warm.source, *reflection.Get()), "compact signature retains all authentic fields");
    auto unusableDesc = desc;
    unusableDesc.OutputParameters = GimiSignatureCapacity + 1;
    const auto invalid = CaptureShaderSource(warm.source->Original(), ShaderModel::VS50,
        code->GetBufferPointer(), code->GetBufferSize(), *reflection.Get(), unusableDesc);
    Require(invalid.status == ShaderSourceStatus::InvalidSignature && !invalid.source && RetainedShaderSourceBytes() == charge,
        "bad signature has a distinct status and holds no budget");

    std::vector<std::shared_ptr<const ShaderSource>> live;
    constexpr std::size_t warmShaders = GimiShaderSourceBudget / sizeof(ShaderSignature) + 1;
    for (std::size_t index = 0; index < warmShaders; ++index)
    {
        auto receipt = capture(index + 2, 1);
        Require(receipt.status == ShaderSourceStatus::Ready, "capture past the old fixed-signature pressure threshold");
        live.push_back(std::move(receipt.source));
    }
    const auto coldObject = warmShaders + 2;
    auto cold = capture(coldObject, 2);
    Require(cold.source && cold.status == ShaderSourceStatus::Ready, "cold VS admitted after warm-shader pressure");
    auto identity = cold.source->Original();
    auto previous = identity;
    previous.generation = 1;
    auto wrongObject = identity;
    wrongObject.object = warm.source->Original().object;

    PipelineDrawFailures upperBody, hair;
    const auto allocationMark = allocations;
    const auto signature = cold.source->Signature();
    Require(signature.inputs.size() == 1 && signature.outputs.size() == 1 &&
        std::strcmp(signature.inputs.front().semantic.data(), "POSITION") == 0, "draw reads exact entries in place");
    Require(CheckShaderReceipt(cold.source.get(), identity, ShaderModel::VS50, true, true, 9, 12) == ShaderReceiptFailure::None,
        "cold source binds to exact generation");
    Require(CheckShaderReceipt(cold.source.get(), previous, ShaderModel::VS50, true, true, 9, 12) ==
        ShaderReceiptFailure::CaptureGenerationMismatch, "previous generation refused despite matching hash");
    Require(CheckShaderReceipt(cold.source.get(), wrongObject, ShaderModel::VS50, true, true, 9, 12) ==
        ShaderReceiptFailure::SourceIdentityMismatch, "another shader with the same bytecode hash cannot borrow a receipt");
    Require(CheckShaderReceipt(nullptr, identity, ShaderModel::VS50, true, true, 9, 12) == ShaderReceiptFailure::MissingSource &&
        CheckShaderReceipt(cold.source.get(), identity, ShaderModel::VS50, true, true, 9, 0) == ShaderReceiptFailure::InvalidReplacementLease,
        "missing source and bad lease are distinct");
    Require(upperBody.Record({13, 14, identity, {}, ShaderSourceStatus::BudgetLimit, ShaderSourceStatus::Unknown, PipelineFailureStage::Vertex}) &&
        !upperBody.Record({13, 15}) && hair.Record({13, 16, previous, {}, ShaderSourceStatus::Ready, ShaderSourceStatus::Unknown,
            PipelineFailureStage::Vertex, PipelineRefusalKind::CaptureGenerationMismatch}), "sample once per part and category");
    Require(upperBody.preparation == 2 && upperBody.firstPreparation.draw == 14 && upperBody.pendingPreparation &&
        hair.identity == 1 && hair.pendingIdentity && hair.firstIdentity.vertex.generation == 1 && !hair.preparation &&
        allocations == allocationMark, "draw-side views and counters allocate nothing and keep first rejection");

    for (auto object = coldObject + 1;; ++object)
    {
        auto receipt = capture(object, 2);
        if (receipt.status == ShaderSourceStatus::BudgetLimit)
        {
            Require(!receipt.source && receipt.requestedBytes == charge &&
                receipt.usedAtBudgetRefusal == RetainedShaderSourceBytes() &&
                receipt.usedAtBudgetRefusal <= GimiShaderSourceBudget &&
                receipt.requestedBytes > GimiShaderSourceBudget - receipt.usedAtBudgetRefusal, "strict 32 MiB cap with refusal proof");
            auto reader = live.back();
            live.pop_back();
            Require(capture(object, 2).status == ShaderSourceStatus::BudgetLimit, "budget follows the last owning reader");
            reader.reset();
            Require(capture(object, 2).status == ShaderSourceStatus::Ready, "released storage admits another new shader");
            break;
        }
        Require(receipt.status == ShaderSourceStatus::Ready && receipt.source, "unexpected capture failure under pressure");
        live.push_back(std::move(receipt.source));
    }
    live.clear();
    warm.source.reset();
    cold.source.reset();
    Require(RetainedShaderSourceBytes() == 0, "all shader charges retire with their last reader");
    std::puts("GIMI compact shader source, cold generation and component refusal tests passed");
}
