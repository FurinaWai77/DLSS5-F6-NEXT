#include "GimiBufferCompute.h"
#include <runtime/PipelineTiming.h>
#include <d3dcompiler.h>
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace gimi
{
namespace
{
using Microsoft::WRL::ComPtr;
bool Same(Binding a, Binding b) noexcept
{
    return a.object==b.object && a.view==b.view && a.generation==b.generation && a.stride==b.stride &&
        a.offset==b.offset && a.format==b.format && a.byteSize==b.byteSize;
}
bool OnDevice(ID3D11DeviceChild* child, ID3D11Device* expected) noexcept
{
    if (!child) return false;
    ComPtr<ID3D11Device> device; child->GetDevice(&device); return device.Get()==expected;
}
bool NoPredicate(ID3D11DeviceContext* context) noexcept
{
    ComPtr<ID3D11Predicate> predicate; BOOL value=FALSE;
    context->GetPredication(&predicate,&value); return !predicate;
}
bool NoOutputConflict(ID3D11DeviceContext* context, ID3D11Resource* output) noexcept
{
    // A UAV setter can implicitly null inputs in OTHER shader stages. Reject
    // those aliases before any setter instead of silently changing game state.
    using Getter=void (STDMETHODCALLTYPE ID3D11DeviceContext::*)(UINT,UINT,ID3D11ShaderResourceView**);
    constexpr Getter getters[]={&ID3D11DeviceContext::VSGetShaderResources,&ID3D11DeviceContext::HSGetShaderResources,
        &ID3D11DeviceContext::DSGetShaderResources,&ID3D11DeviceContext::GSGetShaderResources,
        &ID3D11DeviceContext::PSGetShaderResources,&ID3D11DeviceContext::CSGetShaderResources};
    for (auto getter:getters)
    {
        std::array<ID3D11ShaderResourceView*,128> views{};
        (context->*getter)(0,128,views.data()); bool conflict=false;
        for (auto* view:views) if (view)
        { ComPtr<ID3D11Resource> resource; view->GetResource(&resource); conflict|=resource.Get()==output; view->Release(); }
        if (conflict) return false;
    }
    ComPtr<ID3D11Device> device; context->GetDevice(&device);
    const UINT slots=device->GetFeatureLevel()>=D3D_FEATURE_LEVEL_11_1 ? 64u : 8u;
    std::array<ID3D11UnorderedAccessView*,64> views{};
    context->CSGetUnorderedAccessViews(0,slots,views.data()); bool conflict=false;
    for (auto* view:views) if (view)
    { ComPtr<ID3D11Resource> resource; view->GetResource(&resource); conflict|=resource.Get()==output; view->Release(); }
    if (conflict) return false;
    views={}; context->OMGetRenderTargetsAndUnorderedAccessViews(0,nullptr,nullptr,0,slots,views.data());
    for (auto* view:views) if (view)
    { ComPtr<ID3D11Resource> resource; view->GetResource(&resource); conflict|=resource.Get()==output; view->Release(); }
    return !conflict;
}

bool Number(std::string_view text, UINT& value) noexcept
{
    const auto end = std::from_chars(text.data(), text.data() + text.size(), value);
    return end.ec == std::errc{} && end.ptr == text.data() + text.size();
}

struct Address
{
    UINT step = 0, offset = 0;
    explicit operator bool() const noexcept { return step != 0; }
};

class DispatchStores
{
    using Layout = BufferComputeShader::DispatchLayout;
    static constexpr std::string_view Lanes = "xyzw";
    std::array<std::array<Address, 4>, 4096> addresses_{};
    unsigned pending_ = 0, covered_ = 0, slot_ = 0;
    bool haveCase_ = false;

    static bool Register(std::string_view name, char file, UINT& index, std::string_view& mask) noexcept
    {
        const auto dot = name.find('.');
        if (name.size() < 2 || name.front() != file || dot == name.npos || !Number(name.substr(1, dot - 1), index)) return false;
        mask = name.substr(dot + 1);
        return !mask.empty() && mask.size() <= 4 && mask.find_first_not_of(Lanes) == mask.npos;
    }
    static bool Literal(std::string_view text, std::array<UINT, 4>& values) noexcept
    {
        if (!text.starts_with("l(") || !text.ends_with(')')) return false;
        text.remove_prefix(2); text.remove_suffix(1);
        unsigned count = 0;
        for (;;)
        {
            const auto comma = text.find(',');
            if (count == values.size() || !Number(text.substr(0, comma), values[count++])) return false;
            if (comma == text.npos) break;
            text.remove_prefix(comma + 1);
        }
        if (count == 1) values.fill(values[0]);
        return count == 1 || count == values.size();
    }

public:
    bool Validate(const std::vector<std::string>& body, Layout& layout, std::string& failure)
    {
        failure = body.empty() ? "missing compute executable" : body.front();
        constexpr std::string_view prefix[] = {"ld_indexable(texture1d)(float,float,float,float) r0.xy,l(0,0,0,0),t120.xyzw",
            "ftou r0.x,r0.x", "uge r0.x,vThreadID.x,r0.x", "if_nz r0.x", "ret", "endif"};
        if (body.size() < 18 || !std::equal(std::begin(prefix), std::end(prefix), body.begin()) ||
            !body[6].starts_with("lt r0.x,r0.y,l(") || !body[7].starts_with("lt r0.z,l(") || !body[7].ends_with("),r0.y") ||
            body[8] != "or r0.x,r0.z,r0.x" || body[9] != "if_nz r0.x" || body[10] != "ret" || body[11] != "endif" ||
            body[12] != "ftou r0.x,r0.y" || body[13] != "udiv null,r0.x,r0.x,l(10)" || body.back() != "ret") return false;
        const auto pose = [](std::string_view line, UINT& value) {
            const auto start = line.find("l(") + 2, end = line.find(')', start);
            return end != line.npos && line.substr(start, end - start).ends_with(".000000") &&
                Number(line.substr(start, end - start - 7), value);
        };
        if (!pose(body[6], layout.firstPose) || !pose(body[7], layout.lastPose) || layout.firstPose > layout.lastPose) return false;
        const UINT stride = layout.inputStrides[0];
        if (!stride || stride % 4 || stride > 64) return false;
        for (unsigned slot = 0; slot < layout.outputStrides.size(); ++slot) if (layout.outputStrides[slot]) pending_ |= 1u << slot;
        layout.batched = pending_ != (1u << 7);
        if (!pending_ || (layout.batched && (pending_ & (1u << 7)))) return false;
        if (!layout.batched) { slot_ = 7; haveCase_ = true; }
        bool inSwitch = false, ended = false;
        auto common = addresses_;
        const unsigned complete = (1u << (stride / 4)) - 1;
        for (std::size_t index = 14; index + 1 < body.size(); ++index)
        {
            failure = body[index];
            const std::string_view line = body[index];
            const auto space = line.find(' ');
            const auto opcode = line.substr(0, space);
            const auto args = space == line.npos ? std::string_view{} : line.substr(space + 1);
            if (opcode == "switch")
            {
                if (!layout.batched || inSwitch || ended || args != "r0.x") return false;
                inSwitch = true; common = addresses_; continue;
            }
            if (opcode == "case")
            {
                std::array<UINT, 4> values{};
                if (!inSwitch || haveCase_ || !Literal(args, values) || values[0] >= 7 || !(pending_ & (1u << values[0]))) return false;
                slot_ = values[0]; haveCase_ = true; covered_ = 0; addresses_ = common; continue;
            }
            if (opcode == "default")
            {
                if (!inSwitch || haveCase_ || pending_ || index + 2 >= body.size() || body[index + 1] != "break" || body[index + 2] != "endswitch") return false;
                index += 2; inSwitch = false; ended = true; continue;
            }
            if (opcode == "break")
            {
                if (!inSwitch || !haveCase_ || covered_ != complete) return false;
                pending_ &= ~(1u << slot_); haveCase_ = false; continue;
            }
            if (ended || (inSwitch && !haveCase_) || args.empty()) return false;
            if (opcode == "store_structured")
            {
                if (!haveCase_ || !Store(args, stride, layout.outputStrides[slot_])) return false;
                continue;
            }
            if (!WriteTemporary(opcode, args, layout.batched && !inSwitch)) return false;
        }
        return layout.batched ? ended && !inSwitch && !pending_ : covered_ == complete;
    }

private:
    bool WriteTemporary(std::string_view opcode, std::string_view args, bool protectSelector) noexcept
    {
        if (opcode.starts_with("if") || opcode.starts_with("call") || opcode.starts_with("break") ||
            opcode.starts_with("continue") || opcode.starts_with("ret") || opcode.starts_with("atomic") ||
            opcode.starts_with("imm_atomic")) return false;
        const auto comma = args.find(',');
        auto target = args.substr(0, comma);
        if (opcode == "imul" || opcode == "udiv" || opcode == "umul")
        {
            if (target != "null" || comma == args.npos) return false;
            args.remove_prefix(comma + 1); target = args.substr(0, args.find(','));
        }
        UINT reg = 0;
        std::string_view mask;
        if (!Register(target, 'r', reg, mask) || reg >= addresses_.size() ||
            (protectSelector && !reg && mask.find('x') != mask.npos)) return false;
        std::array<UINT, 4> step{}, offset{};
        bool linear = false;
        if (opcode == "imul" || opcode == "imad")
        {
            const auto begin = target.size() + 1;
            const auto end = args.find(',', begin);
            const auto operand = args.substr(begin, end == args.npos ? args.npos : end - begin);
            if (end != args.npos && (operand == "vThreadID.x" || operand == "vThreadID.xxxx"))
            {
                auto factors = args.substr(end + 1);
                const auto closing = factors.find(')');
                linear = closing != factors.npos && Literal(factors.substr(0, closing + 1), step) &&
                    (opcode == "imul" || Literal(factors.substr(closing + 2), offset));
            }
        }
        for (const auto lane : mask)
        {
            const auto component = Lanes.find(lane);
            addresses_[reg][component] = linear ? Address{step[component], offset[component]} : Address{};
        }
        return true;
    }
    bool Store(std::string_view args, UINT stride, UINT element) noexcept
    {
        const auto first = args.find(','), second = args.find(',', first + 1), third = args.find(',', second + 1);
        if (first == args.npos || second == args.npos || third == args.npos) return false;
        UINT output = 0;
        std::string_view mask;
        if (!Register(args.substr(0, first), 'u', output, mask) || output != slot_) return false;
        std::array<UINT, 4> byte{};
        if (!Literal(args.substr(second + 1, third - second - 1), byte) || byte[0] % 4) return false;
        const auto index = args.substr(first + 1, second - first - 1);
        UINT base = byte[0] / 4;
        if (element == 4 && slot_ < 7)
        {
            UINT reg = 0;
            std::string_view component;
            if (base || !Register(index, 'r', reg, component) || reg >= addresses_.size() || component.size() != 1) return false;
            const auto address = addresses_[reg][Lanes.find(component.front())];
            if (address.step != stride / 4) return false;
            base = address.offset;
        }
        else if (element != stride || index != "vThreadID.x") return false;
        for (const auto lane : mask)
        {
            const auto component = Lanes.find(lane);
            if (base >= stride / 4 || component >= stride / 4 - base) return false;
            covered_ |= 1u << (base + component);
        }
        return true;
    }
};

bool ReflectDispatch(ID3DBlob& bytes, ID3D11ShaderReflection& reflection, const D3D11_SHADER_DESC& desc,
                     BufferComputeShader& shader)
{
    auto& layout = shader.native;
    UINT height = 0, depth = 0;
    reflection.GetThreadGroupSize(&layout.threads, &height, &depth);
    if (!layout.threads || height != 1 || depth != 1) return false;
    std::array<bool, 3> inputs{};
    std::array<bool, 8> outputs{};
    for (UINT index = 0; index < desc.BoundResources; ++index)
    {
        D3D11_SHADER_INPUT_BIND_DESC bind{};
        if (FAILED(reflection.GetResourceBindingDesc(index, &bind)) || bind.BindCount != 1) return false;
        if (bind.Type == D3D_SIT_STRUCTURED && bind.Dimension == D3D_SRV_DIMENSION_BUFFER && bind.BindPoint >= 20 && bind.BindPoint <= 22)
            inputs[bind.BindPoint - 20] = true;
        else if (bind.Type == D3D_SIT_UAV_RWSTRUCTURED && bind.Dimension == D3D_SRV_DIMENSION_BUFFER && bind.BindPoint < outputs.size())
            outputs[bind.BindPoint] = true;
        else if (bind.Type == D3D_SIT_TEXTURE && bind.BindPoint == IniParameterRegister &&
                 bind.Dimension == D3D_SRV_DIMENSION_TEXTURE1D && bind.ReturnType == D3D_RETURN_TYPE_FLOAT) shader.parameters = true;
        else if (bind.Type == D3D_SIT_CBUFFER && bind.BindPoint == 0)
        {
            const auto* name = bind.Name;
            const auto cb = reflection.GetConstantBufferByName(name);
            D3D11_SHADER_BUFFER_DESC buffer{};
            if (!cb || FAILED(cb->GetDesc(&buffer)) || buffer.Size != 96) return false;
            shader.constantBytes[0] = buffer.Size;
        }
        else return false;
    }
    if (!shader.parameters || !shader.constantBytes[0]) return false;
    ComPtr<ID3DBlob> assembly;
    if (FAILED(D3DDisassemble(bytes.GetBufferPointer(), bytes.GetBufferSize(), 0, nullptr, &assembly))) return false;
    std::string_view text(static_cast<const char*>(assembly->GetBufferPointer()), assembly->GetBufferSize());
    std::vector<std::string> body;
    bool model = false;
    while (!text.empty())
    {
        const auto end = text.find('\n');
        const auto line = Trim(text.substr(0, end));
        text.remove_prefix(end == text.npos ? text.size() : end + 1);
        if (!model) { model = line == "cs_5_0"; continue; }
        if (line.empty() || line.starts_with("//") || line.front() == '\0') continue;
        const auto stride = [&](std::string_view prefix, UINT first, auto& strides) {
            auto rest = std::string_view(line).substr(prefix.size());
            const auto comma = rest.find(',');
            UINT slot = 0, value = 0;
            if (comma == rest.npos || !Number(rest.substr(0, comma), slot) || slot < first || slot - first >= strides.size() ||
                strides[slot - first] || !Number(Trim(rest.substr(comma + 1)), value) || !value || value % 4) return false;
            strides[slot - first] = value; return true;
        };
        constexpr std::string_view input = "dcl_resource_structured t", output = "dcl_uav_structured u";
        if (line.starts_with(input)) { if (!stride(input, 20, layout.inputStrides)) return false; }
        else if (line.starts_with(output)) { if (!stride(output, 0, layout.outputStrides)) return false; }
        else if (!line.starts_with("dcl_"))
        {
            std::size_t split = 0;
            unsigned parentheses = 0;
            for (; split < line.size(); ++split)
            {
                if (line[split] == '(') ++parentheses;
                else if (line[split] == ')') --parentheses;
                else if (!parentheses && (line[split] == ' ' || line[split] == '\t')) break;
            }
            auto& canonical = body.emplace_back();
            for (const auto character : std::string_view(line).substr(0, split))
                if (character != ' ' && character != '\t') canonical.push_back(character);
            if (split < line.size())
            {
                canonical.push_back(' ');
                for (const auto character : std::string_view(line).substr(split + 1))
                    if (character != ' ' && character != '\t') canonical.push_back(character);
            }
        }
    }
    for (unsigned slot = 0; slot < inputs.size(); ++slot) if (!inputs[slot] || !layout.inputStrides[slot]) return false;
    for (unsigned slot = 0; slot < outputs.size(); ++slot) if (outputs[slot] != (layout.outputStrides[slot] != 0)) return false;
    std::string failure;
    const bool valid = DispatchStores{}.Validate(body, layout, failure);
    if (!valid) shader.error = "compute write proof: " + failure;
    return valid;
}

bool Reflect(ID3DBlob& bytes, const ComputeSpec& spec, BufferComputeShader& out)
{
    ComPtr<ID3D11ShaderReflection> reflection;
    if (FAILED(D3DReflect(bytes.GetBufferPointer(),bytes.GetBufferSize(),IID_PPV_ARGS(&reflection)))) return false;
    D3D11_SHADER_DESC desc{};
    if (FAILED(reflection->GetDesc(&desc)) || D3D11_SHVER_GET_TYPE(desc.Version)!=D3D11_SHVER_COMPUTE_SHADER ||
        D3D11_SHVER_GET_MAJOR(desc.Version)!=5 || D3D11_SHVER_GET_MINOR(desc.Version)) return false;
    if (spec.inheritsCompute) return ReflectDispatch(bytes, *reflection.Get(), desc, out);
    bool input=false, output=false;
    for (UINT n=0; n<desc.BoundResources; ++n)
    {
        D3D11_SHADER_INPUT_BIND_DESC bind{};
        if (FAILED(reflection->GetResourceBindingDesc(n,&bind)) || bind.BindCount!=1) return false;
        if (bind.Type==D3D_SIT_TEXTURE && bind.BindPoint==0 && bind.Dimension==D3D_SRV_DIMENSION_BUFFER && bind.ReturnType==D3D_RETURN_TYPE_FLOAT)
            input=true;
        else if (bind.Type==D3D_SIT_TEXTURE && bind.BindPoint==IniParameterRegister &&
            bind.Dimension==D3D_SRV_DIMENSION_TEXTURE1D && bind.ReturnType==D3D_RETURN_TYPE_FLOAT) out.parameters=true;
        else if (bind.Type==D3D_SIT_UAV_RWSTRUCTURED && bind.BindPoint==0 && bind.Dimension==D3D_SRV_DIMENSION_BUFFER) output=true;
        else if (bind.Type==D3D_SIT_CBUFFER && bind.BindPoint<14 && spec.pixelConstants[bind.BindPoint]!=InvalidId)
        {
            const auto cb=reflection->GetConstantBufferByName(bind.Name); D3D11_SHADER_BUFFER_DESC d{};
            if (!cb || FAILED(cb->GetDesc(&d)) || !d.Size || d.Size>65536 || d.Size%16) return false;
            out.constantBytes[bind.BindPoint]=d.Size;
        }
        else return false; // no hidden samplers, counters, other SRVs/UAVs/stages
    }
    // The bytecode declaration is the actual structured element ABI; names,
    // source structs and an IA stride cannot substitute for this value.
    ComPtr<ID3DBlob> assembly;
    if (FAILED(D3DDisassemble(bytes.GetBufferPointer(),bytes.GetBufferSize(),0,nullptr,&assembly))) return false;
    const std::string_view text(static_cast<const char*>(assembly->GetBufferPointer()),assembly->GetBufferSize());
    const auto declaration=text.find("dcl_uav_structured u0, ");
    if (declaration==text.npos) return false;
    const auto first=text.data()+declaration+std::string_view("dcl_uav_structured u0, ").size();
    const auto parsed=std::from_chars(first,text.data()+text.size(),out.structuredStride);
    return input && output && parsed.ec==std::errc{} && out.structuredStride && !(out.structuredStride%4);
}
}

bool NoComputeOutputConflict(ID3D11DeviceContext* context, ID3D11Resource* output) noexcept
{
    return NoOutputConflict(context, output);
}

std::shared_ptr<const BufferComputeLibrary> CreateBufferComputeLibrary(
    std::shared_ptr<const Plan> plan, ID3D11Device* device, std::vector<Diagnostic>& diagnostics)
{
    try
    {
        if (!plan || !device || (!plan->Computes().empty() && device->GetFeatureLevel()<D3D_FEATURE_LEVEL_11_0))
            throw std::runtime_error("Private buffer compute requires the real FL11 device");
        auto library=std::make_shared<BufferComputeLibrary>(); library->plan=plan; library->shaders.resize(plan->Computes().size());
        std::size_t total=0;
        for (Id n=0; n<library->shaders.size(); ++n)
        {
            const auto& spec=plan->Computes()[n];
            auto fail=[&](std::string message) { diagnostics.push_back({DiagnosticCode::Unsupported,spec.source,std::move(message)}); };
            std::ifstream file(spec.shader,std::ios::binary|std::ios::ate);
            const auto size=file ? file.tellg() : std::streampos(-1);
            if (size<=0 || size>1024*1024 || total>8u*1024u*1024u-static_cast<std::size_t>(size))
            { fail("Compute source missing or exceeds preload budget"); return {}; }
            std::vector<char> source(static_cast<std::size_t>(size)); file.seekg(0);
            if (!file.read(source.data(),source.size()) || file.peek()!=std::char_traits<char>::eof())
            { fail("Compute source changed/incomplete during preload"); return {}; }
            total+=source.size();
            ComPtr<ID3DBlob> bytes, errors;
            const D3D_SHADER_MACRO macros[]={{"COMPUTE_SHADER",""},{nullptr,nullptr}};
            const auto name=PathUtf8(spec.shader);
            auto& shader=library->shaders[n];
            if (FAILED(D3DCompile(source.data(),source.size(),name.c_str(),macros,nullptr,"main","cs_5_0",
                D3DCOMPILE_OPTIMIZATION_LEVEL3|D3DCOMPILE_ALL_RESOURCES_BOUND,0,&bytes,&errors)) || !bytes || !Reflect(*bytes.Get(),spec,shader))
            { fail(spec.inheritsCompute ? (shader.error.empty() ? "Native compute shader reflection refused" : shader.error) :
                                         "Compute compile/reflected t0/t120/u0/PS-CB reader contract refused"); return {}; }
            if ((!spec.inheritsCompute && shader.structuredStride!=plan->Resources()[spec.output].stride) ||
                FAILED(device->CreateComputeShader(bytes->GetBufferPointer(),bytes->GetBufferSize(),nullptr,&shader.shader)))
            { fail("Compute UAV structured stride differs from bytecode or shader creation failed"); return {}; }
        }
        return library;
    }
    catch (const std::exception& e) { diagnostics.push_back({DiagnosticCode::Unsupported,{},e.what()}); return {}; }
}

struct Dx11BufferCompute::Storage
{
    ComPtr<ID3D11Device> device;
    std::shared_ptr<const Dx11StaticResources> statics;
    std::shared_ptr<const BufferComputeLibrary> library;
    struct Output { Dx11LeaseView view; ComPtr<ID3D11Buffer> staging; std::uint64_t version=1; };
    std::vector<Output> outputs;
    struct Shape { UINT bytes=0, offset=0; };
    std::array<Shape,32> requests{};
    std::array<std::shared_ptr<const BufferComputeInput>,32> inputs{};
    std::uint64_t inputBytes=0, lastInvocation=0;
    bool failed=false, constantOffsets=false;
    Output* Find(Binding binding) noexcept
    {
        for (auto& out:outputs) if (Same(binding,out.view.binding)) return &out;
        return nullptr;
    }
};

Dx11BufferCompute::Dx11BufferCompute(ID3D11Device* device, std::shared_ptr<const Dx11StaticResources> statics,
    std::shared_ptr<const BufferComputeLibrary> library) : state_(std::make_unique<Storage>())
{
    auto& s=*state_;
    if (!device || !statics || !library || library->plan!=statics->Files()->PlanOwner()) throw std::invalid_argument("Invalid compute owners");
    s.device=device; s.statics=std::move(statics); s.library=std::move(library);
    D3D11_FEATURE_DATA_D3D11_OPTIONS options{};
    s.constantOffsets=SUCCEEDED(device->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS,&options,sizeof(options))) && options.ConstantBufferOffsetting;
    for (Id n=0; n<s.library->plan->Resources().size(); ++n)
    {
        const auto kind=s.library->plan->Resources()[n].kind;
        if (kind!=ResourceKind::WritableStructuredBuffer && kind!=ResourceKind::PositionsBuffer) continue;
        Storage::Output out;
        if (!s.statics->Get(n,out.view) || !out.view.buffer || !out.view.uav || !out.view.binding.byteSize) throw std::runtime_error("Missing private compute output owner");
        D3D11_BUFFER_DESC desc{}; desc.ByteWidth=out.view.binding.byteSize; desc.Usage=D3D11_USAGE_STAGING; desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        if (FAILED(device->CreateBuffer(&desc,nullptr,&out.staging))) throw std::runtime_error("Private scalar staging allocation failed");
        s.outputs.push_back(std::move(out));
    }
}
Dx11BufferCompute::~Dx11BufferCompute()=default;

void Dx11BufferCompute::PrepareInputs()
{
    auto& s=*state_;
    for (unsigned n=0; n<s.requests.size(); ++n)
    {
        const auto request=s.requests[n];
        if (!request.bytes || s.inputs[n]) continue;
        const auto bytes=request.bytes-request.offset;
        if (bytes>8u*1024u*1024u || s.inputBytes+bytes>64u*1024u*1024u) continue;
        auto input=std::make_shared<BufferComputeInput>(); input->sourceBytes=request.bytes; input->offset=request.offset;
        D3D11_BUFFER_DESC desc{}; desc.ByteWidth=bytes; desc.Usage=D3D11_USAGE_DEFAULT; desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        D3D11_SHADER_RESOURCE_VIEW_DESC view{}; view.Format=DXGI_FORMAT_R32_FLOAT; view.ViewDimension=D3D11_SRV_DIMENSION_BUFFER; view.Buffer.NumElements=bytes/4;
        if (FAILED(s.device->CreateBuffer(&desc,nullptr,&input->copy)) || FAILED(s.device->CreateShaderResourceView(input->copy.Get(),&view,&input->view)))
            throw std::runtime_error("Exact compute VB float copy/view creation failed");
        s.inputBytes+=bytes; s.inputs[n]=std::move(input);
    }
}

bool Dx11BufferCompute::Prepare(ID3D11DeviceContext* context, const Action& action, Dx11ResourceProvider& provider,
    BufferComputeDispatch& out) noexcept
{
    out={}; auto& s=*state_;
    if (s.failed || !context || context->GetType()!=D3D11_DEVICE_CONTEXT_IMMEDIATE || !OnDevice(context,s.device.Get()) ||
        action.op!=ActionOp::Compute || action.compute>=s.library->shaders.size()) return false;
    const auto& spec=s.library->plan->Computes()[action.compute]; const auto& shader=s.library->shaders[action.compute];
    if (spec.inheritsCompute) return false;
    auto* output=s.Find(action.binding);
    if (!output || output->version==UINT64_MAX || !action.previous.object || action.previous.generation!=s.statics->DeviceGeneration() ||
        action.previous.offset%4 || action.previous.byteSize%4 || action.previous.offset>=action.previous.byteSize || !action.previous.stride) return false;
    ComPtr<ID3D11Buffer> vertex; UINT stride=0,offset=0;
    context->IAGetVertexBuffers(spec.vertexSlot,1,&vertex,&stride,&offset);
    if (!vertex || stride!=action.previous.stride || offset!=action.previous.offset ||
        !provider.RetainVertexRead(vertex.Get(),nullptr,out.vertex) || out.vertex.buffer!=vertex.Get() ||
        out.vertex.object!=action.previous.object || out.vertex.generation!=action.previous.generation ||
        out.vertex.bufferDesc.ByteWidth!=action.previous.byteSize) return false;
    unsigned slot=0;
    for (;slot<s.requests.size();++slot)
        if (!s.requests[slot].bytes || (s.requests[slot].bytes==action.previous.byteSize && s.requests[slot].offset==offset)) break;
    if (slot==s.requests.size()) return false;
    s.requests[slot]={action.previous.byteSize,offset};
    if (!s.inputs[slot]) return false; // exact copy/view creation is queued to Present
    out.input=s.inputs[slot];
    if (s.constantOffsets) context->QueryInterface(IID_PPV_ARGS(&out.ranges));
    for (Id n=0;n<14;++n) if (shader.constantBytes[n])
    {
        ComPtr<ID3D11Buffer> cb; UINT first=0,count=0;
        if (out.ranges) out.ranges->PSGetConstantBuffers1(spec.pixelConstants[n],1,&cb,&first,&count);
        else context->PSGetConstantBuffers(spec.pixelConstants[n],1,&cb);
        if (!cb || !provider.RetainVertexRead(cb.Get(),nullptr,out.constants[n]) || out.constants[n].buffer!=cb.Get() ||
            out.constants[n].generation!=s.statics->DeviceGeneration() || !OnDevice(cb.Get(),s.device.Get())) return false;
        const auto bytes=out.constants[n].bufferDesc.ByteWidth;
        if (!out.ranges) count=bytes/16;
        if (!count || std::uint64_t(first)*16+shader.constantBytes[n]>bytes || std::uint64_t(count)*16<shader.constantBytes[n]) return false;
        out.first[n]=first; out.count[n]=count;
        if (out.ranges) out.ranges->CSGetConstantBuffers1(n,1,&out.savedConstants[n],&out.savedFirst[n],&out.savedCount[n]);
        else context->CSGetConstantBuffers(n,1,&out.savedConstants[n]);
    }
    if (!NoPredicate(context) || !NoOutputConflict(context,output->view.resource)) return false;
    UINT classes=0; context->CSGetShader(&out.savedShader,nullptr,&classes); if (classes) return false;
    context->CSGetShaderResources(0,1,&out.savedInput); context->CSGetShaderResources(IniParameterRegister,1,&out.savedParameters);
    context->CSGetUnorderedAccessViews(0,1,&out.savedOutput);
    out.library=s.library; out.statics=s.statics; out.output=output->view; out.shader=action.compute;
    out.x=action.count; out.y=action.first; out.z=action.instances;
    return out.x && out.y && out.z;
}

bool Dx11BufferCompute::Submit(ID3D11DeviceContext* context, const BufferComputeDispatch* dispatch, ID3D11ShaderResourceView* parameters) noexcept
{
    auto& s=*state_;
    if (!dispatch || dispatch->library!=s.library || dispatch->statics!=s.statics || !dispatch->input ||
        dispatch->shader>=s.library->shaders.size() || s.failed || !OnDevice(context,s.device.Get())) return false;
    const auto& d=*dispatch; const auto& shader=s.library->shaders[d.shader];
    if (shader.parameters && !parameters) return false;
    auto* output=s.Find(d.output.binding);
    if (!output || output->version==UINT64_MAX || !NoPredicate(context) || !NoOutputConflict(context,output->view.resource)) return false;
    D3D11_BOX box{d.input->offset,0,0,d.input->sourceBytes,1,1};
    context->CopySubresourceRegion(d.input->copy.Get(),0,0,0,0,d.vertex.buffer,0,&box);
    auto* input=d.input->view.Get(); auto* uav=d.output.uav; const UINT keep=UINT32_MAX;
    context->CSSetShader(shader.shader.Get(),nullptr,0); context->CSSetShaderResources(0,1,&input);
    if (shader.parameters) context->CSSetShaderResources(IniParameterRegister,1,&parameters);
    for (Id n=0;n<14;++n) if (shader.constantBytes[n])
    {
        auto* cb=d.constants[n].buffer;
        if (d.ranges) d.ranges->CSSetConstantBuffers1(n,1,&cb,&d.first[n],&d.count[n]);
        else context->CSSetConstantBuffers(n,1,&cb);
    }
    context->CSSetUnorderedAccessViews(0,1,&uav,&keep);
    context->Dispatch(d.x,d.y,d.z);
    ID3D11UnorderedAccessView* empty=nullptr; context->CSSetUnorderedAccessViews(0,1,&empty,&keep);
    input=d.savedInput.Get(); context->CSSetShaderResources(0,1,&input);
    if (shader.parameters) { input=d.savedParameters.Get(); context->CSSetShaderResources(IniParameterRegister,1,&input); }
    for (Id n=0;n<14;++n) if (shader.constantBytes[n])
    {
        auto* cb=d.savedConstants[n].Get();
        if (d.ranges) d.ranges->CSSetConstantBuffers1(n,1,&cb,&d.savedFirst[n],&d.savedCount[n]);
        else context->CSSetConstantBuffers(n,1,&cb);
    }
    uav=d.savedOutput.Get(); context->CSSetUnorderedAccessViews(0,1,&uav,&keep); context->CSSetShader(d.savedShader.Get(),nullptr,0);
    ++output->version;
    return SUCCEEDED(s.device->GetDeviceRemovedReason());
}

bool Dx11BufferCompute::CanClear(Binding binding, Dx11LeaseView& out) const noexcept
{
    auto& s=*state_; auto* output=s.Find(binding);
    if (!output || s.failed || output->version==UINT64_MAX) return false;
    out=output->view; return true;
}
bool Dx11BufferCompute::Clear(ID3D11DeviceContext* context, Binding binding) noexcept
{
    auto& s=*state_; Dx11LeaseView view;
    if (!OnDevice(context,s.device.Get()) || !CanClear(binding,view) || !NoPredicate(context)) return false;
    const UINT zero[4]{}; context->ClearUnorderedAccessViewUint(view.uav,zero); ++s.Find(binding)->version;
    return SUCCEEDED(s.device->GetDeviceRemovedReason());
}
BufferStoreResult Dx11BufferCompute::ReadScalar(ID3D11DeviceContext* context, Binding binding, Id scalar,
    std::uint64_t invocation, float& value) noexcept
{
    auto& s=*state_; BufferStoreResult result; auto* output=s.Find(binding);
    if (s.failed || !output || !invocation || invocation<=s.lastInvocation || !OnDevice(context,s.device.Get()) ||
        context->GetType()!=D3D11_DEVICE_CONTEXT_IMMEDIATE || std::uint64_t(scalar)*4+4>output->view.binding.byteSize || !NoPredicate(context)) return result;
    s.lastInvocation=invocation; result.invocation=invocation; result.writeVersion=output->version;
    const auto start=std::chrono::steady_clock::now();
    result.issued=true;
    // Whole structured-resource copy: both boundaries are stride-aligned.
    // This staging image is never reused after a failed Map.
    context->CopyResource(output->staging.Get(),output->view.buffer);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context->Map(output->staging.Get(),0,D3D11_MAP_READ,0,&mapped))) { s.failed=true; return result; }
    float actual=0; std::memcpy(&actual,static_cast<const unsigned char*>(mapped.pData)+std::size_t(scalar)*4,4);
    context->Unmap(output->staging.Get(),0);
    result.microseconds=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count();
    PipelineTiming::RecordCpuBlock(PipelineTiming::BlockSource::GimiSyncReadback, static_cast<double>(result.microseconds) / 1000.0);
    result.ready=std::isfinite(actual) && SUCCEEDED(s.device->GetDeviceRemovedReason());
    if (result.ready) value=actual;
    return result;
}
}
