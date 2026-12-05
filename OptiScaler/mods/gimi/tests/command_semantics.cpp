#include <mods/gimi/GimiCommands.h>
#include <mods/gimi/GimiExpression.h>
#include "TextRenderFixture.h"
#include <mods/gimi/MiGame.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>

#if defined(_WINDOWS_) || defined(__d3d11_h__) || defined(__d3d11_1_h__) || defined(__dxgiformat_h__)
#error GIMI language and VM headers must not import Windows or graphics SDK types
#endif

namespace
{
unsigned checks = 0;

void Check(bool condition, const char* message)
{
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

void Write(const std::filesystem::path& path, std::string_view text)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!stream) throw std::runtime_error("Cannot write fixture");
}

gimi::LoadResult Load(const std::filesystem::path& directory)
{
    gimi::LoadRequest request;
    request.root = directory;
    request.files = {"main.ini"};
    return gimi::LoadConfig(request);
}

std::shared_ptr<const gimi::Plan> Compile(const std::filesystem::path& directory,
                                         std::string_view source,
                                         std::string entry = "commandlistentry",
                                         std::initializer_list<std::string> additional = {})
{
    Write(directory / "main.ini", source);
    const auto loaded = Load(directory);
    if (!loaded)
        throw std::runtime_error("Load failed: " + loaded.diagnostics.front().message);
    gimi::CompileRequest request;
    request.config = loaded.config;
    request.entries = {std::move(entry)};
    request.entries.insert(request.entries.end(), additional.begin(), additional.end());
    const auto compiled = gimi::CompilePlan(request);
    if (!compiled)
        throw std::runtime_error("Compile failed: " + compiled.diagnostics.front().message);
    return compiled.plan;
}

gimi::Id Program(const gimi::Plan& plan, std::string_view name)
{
    for (gimi::Id index = 0; index < plan.Programs().size(); ++index)
        if (plan.Programs()[index].name == name) return index;
    throw std::runtime_error("Missing fixture program");
}

gimi::Id Variable(const gimi::Plan& plan, std::string_view name)
{
    for (gimi::Id index = 0; index < plan.Variables().size(); ++index)
        if (plan.Variables()[index].name == name) return index;
    throw std::runtime_error("Missing fixture variable");
}

gimi::Id Resource(const gimi::Plan& plan, std::string_view name)
{
    for (gimi::Id index = 0; index < plan.Resources().size(); ++index)
        if (plan.Resources()[index].name == name) return index;
    throw std::runtime_error("Missing fixture resource");
}

float Value(const gimi::CommandState& state, std::string_view name)
{
    float value = 0;
    Check(state.ReadVariable(Variable(*state.PlanOwner(), name), value), "Read actual VM variable");
    return value;
}

gimi::PrepareResult Prepare(gimi::CommandState& state, gimi::CommandQueries queries = {})
{
    const gimi::ProgramInvocation invocation{Program(*state.PlanOwner(), "commandlistentry"), {}};
    gimi::DrawContext draw;
    draw.indexCount = 3;
    draw.physicalCall = gimi::PhysicalDrawCall::DrawIndexed;
    return state.PrepareDraw(&invocation, 1, draw, queries);
}

void ExactExpressions(const std::filesystem::path& root)
{
    struct Example { const char* text; float expected; };
    const Example examples[] = {
        {"null", -0.0f}, {"null == 0", 1}, {"null != 0", 0},
        {"null === 0", 0}, {"null !== 0", 1}, {"null === -0", 1}, {"null !== -0", 0},
        {"true === 1", 1}, {"false === 0", 1}, {"NULL === -0.0", 1},
        {"0 === null == false", 1}, {"null !== 0 === true", 1},
        {"1 + 2 === 3 && 0 !== null", 1}, {"2 > 1 === true", 1},
        {"-2**2 === 4", 1}, {"4**-2 === 0.0625", 1}, {"2**3**2 === 512", 1},
        {"!null === 1", 1}, {"+null === null", 1}, {"-null === 0", 1},
        {"037731.17 === 37731.17", 1}, {"1e-3 !== 1", 1},
        {"(0 / 0) === (0 / 0)", 1}, {"(0 / 0) == (0 / 0)", 0}
    };
    std::string source = "[Constants]\n";
    for (unsigned i = 0; i < std::size(examples); ++i)
        source += "global $c" + std::to_string(i) + " = " + examples[i].text +
                  "\nglobal $r" + std::to_string(i) + " = 7\n";
    source += "[CommandListEntry]\n";
    for (unsigned i = 0; i < std::size(examples); ++i)
        source += "$r" + std::to_string(i) + " = " + examples[i].text + "\n";
    const auto plan = Compile(root / "exact-expressions", source);
    gimi::CommandState state(plan);
    for (unsigned i = 0; i < std::size(examples); ++i)
        Check(gimi::IniParameterBits(Value(state, "$c" + std::to_string(i))) ==
              gimi::IniParameterBits(examples[i].expected), "Constant expression has exact expected float32 bits");
    Check(static_cast<bool>(Prepare(state)), "Prepare exact comparison runtime program");
    state.Accept();
    for (unsigned i = 0; i < std::size(examples); ++i)
        Check(gimi::IniParameterBits(Value(state, "$r" + std::to_string(i))) ==
              gimi::IniParameterBits(examples[i].expected), "Runtime and startup constant semantics agree");

    // Check specific quiet NaN payloads without requiring nonfinite writes or
    // changing the production parameter/native-value admission rules.
    for (const auto rhs : {0x7fc01234u, 0x7fc01235u, 0xffc01234u})
    {
        const auto nan = std::bit_cast<float>(0x7fc01234u);
        float lhs = nan;
        Check(gimi::detail::Binary(gimi::ExprOp::Identical, lhs, std::bit_cast<float>(rhs)) &&
              lhs == (rhs == 0x7fc01234u ? 1.0f : 0.0f), "Exact comparison distinguishes NaN payload and sign");
        lhs = nan;
        Check(gimi::detail::Binary(gimi::ExprOp::NotIdentical, lhs, std::bit_cast<float>(rhs)) &&
              lhs == (rhs != 0x7fc01234u ? 1.0f : 0.0f), "Not-identical complements exact bit comparison");
    }
    for (const auto* invalid : {"0 ==== 0", "0 !=== 0", "null ===", "=== null"})
    {
        const auto directory = root / "invalid-operator";
        Write(directory / "main.ini", std::string("[Constants]\nglobal $v=0\n[CommandListEntry]\n$v=") + invalid + "\n");
        const auto loaded = Load(directory);
        Check(static_cast<bool>(loaded), "Malformed operator reaches the actual expression compiler");
        gimi::CompileRequest request; request.config = loaded.config; request.entries = {"commandlistentry"};
        const auto rejected = gimi::CompilePlan(request);
        Check(!rejected && rejected.diagnostics.size() == 1 &&
              rejected.diagnostics[0].source.file.filename() == "main.ini" && rejected.diagnostics[0].source.line == 4,
              "Extracted parser preserves exact source diagnostics for malformed operators");
    }
}

struct FilterQueries
{
    bool bindingKnown = true, filterKnown = true, useMetadata = false, metadataKnown = true;
    gimi::Binding binding;
    float filter = 0;
    unsigned reads = 0, metadataReads = 0, filters = 0;
    static bool Read(void* context, gimi::Target target, gimi::Binding& value) noexcept
    {
        auto& self = *static_cast<FilterQueries*>(context); ++self.reads;
        if (!self.bindingKnown || !(target == gimi::Target{gimi::TargetKind::PixelTexture, 0})) return false;
        value = self.binding; return true;
    }
    static bool Metadata(void* context, gimi::Target target, gimi::Binding& value) noexcept
    {
        auto& self = *static_cast<FilterQueries*>(context); ++self.metadataReads;
        if (!self.metadataKnown || !(target == gimi::Target{gimi::TargetKind::PixelTexture, 0})) return false;
        value = self.binding; return true;
    }
    static bool Filter(void* context, const gimi::Plan&, const gimi::MatchQuery&, float& value) noexcept
    {
        auto& self = *static_cast<FilterQueries*>(context); ++self.filters;
        if (!self.filterKnown) return false;
        value = self.filter; return true;
    }
    gimi::CommandQueries Queries()
    {
        gimi::CommandQueries q; q.context = this; q.readBinding = Read;
        q.readMetadataBinding = useMetadata ? Metadata : nullptr; q.filterIndex = Filter; return q;
    }
};

void ResourceNullExpressions(const std::filesystem::path& root)
{
    const auto plan = Compile(root / "resource-null", R"ini([Constants]
global $seen=7
global $empty=7
global $bound=7
global $regular=7
global $cleared=7
[ResourceAlias]
[CommandListEntry]
$seen=9
ResourceAlias=ref ps-t0
$empty=ResourceAlias === null
$bound=ResourceAlias !== null
$regular=ResourceAlias == null
ResourceAlias=null
$cleared=ResourceAlias === null
)ini");
    const auto alias = Resource(*plan, "resourcealias");
    const gimi::Binding retained{99, 98, 97};
    for (unsigned kind = 0; kind < 3; ++kind)
    {
        FilterQueries query;
        if (kind) query.binding = {11, 12, 13};
        query.filter = kind == 2 ? 6.0f : 0.0f;
        gimi::CommandState state(plan);
        Check(state.InitializeResource(alias, retained), "Initialize distinct original alias owner");
        const auto prepared = Prepare(state, query.Queries());
        Check(static_cast<bool>(prepared), "Prepare known null, bound no-match and matched resource expressions");
        state.Discard();
        gimi::Binding binding;
        Check(state.ReadResource(alias, binding) && binding.object == retained.object && Value(state, "$seen") == 7,
              "Discard restores alias ownership and all comparison writes");
        Check(static_cast<bool>(Prepare(state, query.Queries())), "Reprepare exact resource predicate after discard");
        state.Accept();
        Check(Value(state, "$empty") == (kind ? 0.0f : 1.0f) &&
              Value(state, "$bound") == (kind ? 1.0f : 0.0f) &&
              Value(state, "$regular") == (kind == 2 ? 0.0f : 1.0f) && Value(state, "$cleared") == 1,
              "Bound/no-match is +0, known-null is -0, and explicit null cleanup is visible in order");
        Check(kind ? query.filters > 0 : query.filters == 0, "Known-null requires no filter metadata callback");
    }
    for (const bool unknownBinding : {false, true})
    {
        FilterQueries query; query.binding = {11, 12, 13};
        query.bindingKnown = !unknownBinding; query.filterKnown = false;
        gimi::CommandState state(plan); Check(state.InitializeResource(alias, retained), "Retain alias for unknown negative control");
        const auto prepared = Prepare(state, query.Queries());
        Check(!prepared && prepared.error == (unknownBinding ? gimi::ExecutionError::UnknownBinding : gimi::ExecutionError::UnknownFilter),
              "Unknown binding/filter refuses instead of fabricating a null value");
        gimi::Binding binding;
        Check(!prepared.batch.actions && !prepared.batch.count && state.ReadResource(alias, binding) &&
              binding.object == retained.object && Value(state, "$seen") == 7,
              "Unknown predicate exposes no tape and rolls back reached writes and owner changes");
    }
    for (const auto* expression : {"false && ps-t0 !== null", "true || ps-t0 === null"})
    {
        const auto eager = Compile(root / "eager-filter", std::string("[Constants]\nglobal $seen=7\n[CommandListEntry]\n$seen=") + expression + "\n");
        gimi::CommandState state(eager); FilterQueries query; query.bindingKnown = false;
        const auto prepared = Prepare(state, query.Queries());
        Check(!prepared && prepared.error == gimi::ExecutionError::UnknownBinding && query.reads == 1 && Value(state, "$seen") == 7,
              "Logical operators eagerly query both operands; unknown cannot short-circuit to success");
    }
    {
        const auto metadataPlan = Compile(root / "metadata-filter",
            "[Constants]\nglobal $v=0\n[CommandListEntry]\n$v=ps-t0 == 0\n");
        gimi::CommandState state(metadataPlan); FilterQueries query;
        query.useMetadata = true; query.bindingKnown = false; query.binding = {11, 12, 13}; query.filter = 0;
        const auto prepared = Prepare(state, query.Queries());
        Check(static_cast<bool>(prepared) && query.metadataReads == 1 && query.reads == 0 && query.filters == 1,
              "Filter uses authenticated metadata binding when the normal content lease is unavailable");
        state.Discard();
        auto checked = query.Queries();
        checked.readCheckBinding = [](void*, gimi::Target, gimi::Binding&, bool& noCandidates) noexcept {
            noCandidates = true;
            return true;
        };
        const auto exact = Compile(root / "bound-unmatched-filter",
            "[Constants]\nglobal $v=0\n[CommandListEntry]\n$v=ps-t0 !== null\n");
        gimi::CommandState unmatched(exact);
        Check(static_cast<bool>(Prepare(unmatched, checked)), "prepare bound unmatched predicate");
        unmatched.Accept();
        Check(Value(unmatched, "$v") == 1 && query.filters == 1, "bound no-candidate is positive zero, distinct from empty");
    }
}

void OutputFormatExpressions(const std::filesystem::path& root)
{
    using namespace gimi;
    const auto plan = Compile(root / "output-format", R"ini([Constants]
global $route=-1
global $format=-99
global $depth=-99
[CommandListEntry]
$route=ps == 4568507 || o4->format == 34
$format=o4->format
$depth=od->format
)ini");
    struct Probe { Binding output; float shaderFilter; bool metadataKnown; };
    struct Example { Probe probe; bool accepted; float route, format; };
    const Example examples[] = {
        {{{}, 4568507, true}, true, 1, -2},
        {{{}, 0, true}, true, 0, -2},
        {{{11, 12, 13, 0, 0, 34}, 0, true}, true, 1, 34},
        {{{11, 14, 13, 0, 0, 35}, 0, true}, true, 0, 35},
        {{{}, 4568507, false}, false, -1, -99},
        {{{0, 12, 13}, 4568507, true}, false, -1, -99},
        {{{11, 0, 13, 0, 0, 34}, 4568507, true}, false, -1, -99},
        {{{11, 12, 13}, 4568507, true}, false, -1, -99},
    };
    for (const auto& example : examples)
    {
        auto probe = example.probe;
        CommandState state(plan);
        CommandQueries queries;
        queries.context = &probe;
        queries.readBinding = [](void*, Target target, Binding& binding) noexcept {
            binding = {20, 0, 21}; return target == Target{TargetKind::PixelShader, 0};
        };
        queries.filterIndex = [](void* context, const Plan&, const MatchQuery&, float& filter) noexcept {
            filter = static_cast<Probe*>(context)->shaderFilter; return true;
        };
        queries.readMetadataBinding = [](void* context, Target target, Binding& binding) noexcept {
            const auto& observed = *static_cast<Probe*>(context);
            if (target == Target{TargetKind::DepthTarget, 0}) { binding = {15, 16, 13, 0, 0, 45}; return true; }
            binding = observed.output;
            return target == Target{TargetKind::RenderTarget, 4} && observed.metadataKnown;
        };
        queries.resourceProperty = [](void*, Target, Binding, ResourceProperty, float& value) noexcept {
            value = 33; return true;
        };
        const auto prepared = Prepare(state, queries);
        Check(bool(prepared) == example.accepted, "Output format distinguishes a known-null or typed RTV from unknown metadata");
        if (prepared) state.Accept();
        else Check(!prepared.batch.count && !prepared.batch.actions, "Unknown output format exposes no tape");
        Check(Value(state, "$route") == example.route && Value(state, "$format") == example.format &&
              Value(state, "$depth") == (example.accepted ? 45 : -99),
              "Sailor shader or output-format guard respects an authenticated RTV, even when PS matches");
    }
}

void NativeNullExpressions(const std::filesystem::path& root)
{
    const auto plan = Compile(root / "native-null", R"ini([Constants]
global $pre=0
global $post=0
[ResourceAlias]
[Present]
$pre=ResourceAlias === null
x0=null !== 0
post $post=ResourceAlias !== null
post y0=null === -0
)ini", "present");
    const auto alias = Resource(*plan, "resourcealias");
    const gimi::ProgramInvocation invocation{Program(*plan, "present"), {}};
    gimi::Diagnostic diagnostic; gimi::PresentValueRequirements requirements{}; bool native = false;
    Check(gimi::ValidatePresentVariables(*plan, invocation.program, diagnostic, requirements, &native) && native &&
          !requirements[0] && !requirements[1], "Native alias predicates need no fabricated draw facts or native values");
    for (const bool bound : {false, true})
    {
        gimi::CommandState state(plan); FilterQueries query;
        Check(state.InitializeResource(alias, bound ? gimi::Binding{11,12,13} : gimi::Binding{}), "Initialize authentic native alias");
        Check(static_cast<bool>(state.PrepareNativePresent(&invocation, 1, {}, query.Queries())) && state.AcceptNativePresent(),
              "Native PRE evaluates resource-null and literal comparisons");
        Check(Value(state, "$pre") == (bound ? 0.0f : 1.0f) && state.Parameters()[0] == 1,
              "Native PRE retains exact filter signed-zero distinction");
        Check(static_cast<bool>(state.PrepareNativePost({}, query.Queries())) && state.AcceptNativePresent() &&
              Value(state, "$post") == (bound ? 1.0f : 0.0f) && state.Parameters()[1] == 1,
              "Native POST preserves the same alias and bit comparison semantics");
    }
    const auto rejected = Compile(root / "native-draw-filter", "[Constants]\nglobal $v=0\n[Present]\n$v=ps-t0 === null\n", "present");
    requirements = {}; native = false;
    Check(!gimi::ValidatePresentVariables(*rejected, Program(*rejected, "present"), diagnostic, requirements, &native),
          "Exact operators do not relax native pipeline-query provenance");
}

void ParameterTransactions(const std::filesystem::path& root)
{
    auto plan = Compile(root / "parameters", R"ini([Constants]
global $seen = 0
global $after = 0
x0 = 0.125
w4095 = 3.5
[CommandListEntry]
x0 = x0 + 0.125
$seen = x0
post y0 = x0 * 2
post $after = y0
)ini");
    gimi::CommandState state(plan);
    Check(state.Parameters()[0] == 0.125f && state.Parameters().back() == 3.5f,
          "Ordered Constants initialize one complete CPU parameter image");
    Check(state.InitializeParameter(20, -0.0f), "Explicit preload parameter initialization");
    Check(gimi::IniParameterBits(state.Parameters()[20]) == 0x80000000u, "Signed zero remains exact");
    const auto revision = state.ParameterRevision();
    const auto cancelled = Prepare(state);
    Check(static_cast<bool>(cancelled), "Prepare continuous parameter transaction");
    Check(state.Parameters()[0] == 0.125f && state.ParameterRevision() == revision,
          "Pending writes cannot alter committed image/revision");
    Check(!state.InitializeParameter(0, 9), "No preload mutation inside pending transaction");
    state.Discard();
    Check(state.Parameters()[0] == 0.125f && state.ParameterRevision() == revision,
          "Discard retains the preceding committed image");
    // Historical distinct values are unlimited by the former 512/4096 closure.
    for (unsigned i = 0; i < 4100; ++i)
    {
        const auto prepared = Prepare(state);
        Check(static_cast<bool>(prepared), "Runtime parameter value need not be enumerated at load");
        state.Accept();
        const auto expected = 0.25f + static_cast<float>(i) * 0.125f;
        Check(state.Parameters()[0] == expected && state.Parameters()[1] == expected * 2,
              "PRE and POST ordered writes commit their actual values");
    }
    Check(state.ParameterRevision() == revision + 4100, "Each committed parameter transaction advances revision once");
    Check(state.Parameters().back() == 3.5f && gimi::IniParameterBits(state.Parameters()[20]) == 0x80000000u,
          "Unwritten defaults and signed zero survive every transaction");
    Check(Value(state, "$seen") == state.Parameters()[0] && Value(state, "$after") == state.Parameters()[1],
          "Later expressions read the reached writes");
}

void NativeParameterTransactions(const std::filesystem::path& root)
{
    auto plan = Compile(root / "native-parameters", R"ini([Constants]
global $seen = 0
x0 = 0.125
w4095 = 3.5
[Present]
x0 = time
$seen = x0
post x0 = x0 + 0.25
post y0 = time
post w4095 = w4095 + 0.125
post $seen = x0
)ini", "present");
    const gimi::ProgramInvocation invocation{Program(*plan, "present"), {}};
    gimi::Diagnostic diagnostic;
    gimi::PresentValueRequirements requirements{};
    bool native = false;
    Check(gimi::ValidatePresentVariables(*plan, invocation.program, diagnostic, requirements, &native) && native,
          "Native dynamic parameters need no text/overlay or finite-value template");
    const auto time = static_cast<unsigned>(gimi::NativeValue::Time);
    Check((requirements[0] & gimi::NativeValueBit(gimi::NativeValue::Time)) &&
          (requirements[1] & gimi::NativeValueBit(gimi::NativeValue::Time)),
          "Native TIME requirements retain authentic PRE and POST phases");
    gimi::NativePresentValues values;
    values.known = gimi::NativeValueBit(gimi::NativeValue::Time);
    values.values[time] = 12.03125f;
    gimi::CommandState state(plan);
    const auto revision = state.ParameterRevision();
    const auto pre = [&] { return state.PrepareNativePresent(&invocation, 1, values, {}); };
    Check(static_cast<bool>(pre()), "Prepare native continuous parameter PRE");
    Check(state.Parameters()[0] == 0.125f && state.ParameterRevision() == revision,
          "Native pending PRE leaves committed parameters unchanged");
    state.DiscardNativePresent();
    Check(state.Parameters()[0] == 0.125f && Value(state, "$seen") == 0,
          "Native PRE discard restores variable and parameter state");
    Check(static_cast<bool>(pre()) && state.AcceptNativePresent(), "Commit native parameter PRE");
    Check(state.Parameters()[0] == values.values[time] && state.ParameterRevision() == revision + 1,
          "Native PRE commits one complete CPU image and revision");
    Check(!state.PrepareNativePost({}, {}), "Unknown reached POST TIME refuses the phase");
    Check(state.Parameters()[0] == values.values[time] && state.ParameterRevision() == revision + 1 &&
          Value(state, "$seen") == values.values[time], "Failed native POST retains committed PRE");
    values.values[time] += 0.03125f;
    Check(static_cast<bool>(pre()) && state.AcceptNativePresent(), "Next native frame remains usable");
    Check(static_cast<bool>(state.PrepareNativePost(values, {})), "Prepare ordered native parameter POST");
    Check(state.Parameters()[0] == values.values[time] && state.Parameters()[1] == 0,
          "Pending native POST cannot publish reached writes");
    state.DiscardNativePresent();
    Check(state.Parameters()[0] == values.values[time] && state.Parameters().back() == 3.5f &&
          state.ParameterRevision() == revision + 2, "Native POST discard retains exact PRE image/revision");
    Check(static_cast<bool>(pre()) && state.AcceptNativePresent() &&
          static_cast<bool>(state.PrepareNativePost(values, {})) && state.AcceptNativePresent(),
          "Commit complete native parameter pair");
    Check(state.Parameters()[0] == values.values[time] + 0.25f && state.Parameters()[1] == values.values[time] &&
          state.Parameters().back() == 3.625f && state.ParameterRevision() == revision + 4 &&
          Value(state, "$seen") == state.Parameters()[0], "Both native phases preserve ordered values and revisions");
    for (const auto* numerator : {"1", "0"})
    {
        auto invalid = Compile(root / (std::string("nonfinite-") + numerator),
            std::string("[Constants]\nglobal $den=0\nglobal $seen=0\n[Present]\nx0=time\n") +
            "post $seen=9\npost x0=x0+0.25\npost y0=" + numerator + "/$den\n", "present");
        gimi::CommandState rejected(invalid);
        const gimi::ProgramInvocation entry{Program(*invalid, "present"), {}};
        Check(static_cast<bool>(rejected.PrepareNativePresent(&entry, 1, values, {})) && rejected.AcceptNativePresent(),
              "Nonfinite POST negative control starts with committed authentic PRE");
        const auto before = rejected.ParameterRevision();
        const auto post = rejected.PrepareNativePost(values, {});
        Check(!post && post.error == gimi::ExecutionError::InvalidExpression,
              "Both infinite and NaN parameter writes reject at the common VM boundary");
        Check(rejected.Parameters()[0] == values.values[time] && rejected.Parameters()[1] == 0 &&
              rejected.ParameterRevision() == before && Value(rejected, "$seen") == 0,
              "Nonfinite native POST rolls back variables and pending writes while retaining PRE");
    }
}

void OrderedIncludes(const std::filesystem::path& root)
{
    const auto directory = root / "includes";
    Write(directory / "main.ini", R"ini([IncludeZ]
include = z.ini
[IncludeA]
include = a.ini
[Constants]
global $root = 0
[CommandListEntry]
$root = 1
$root = 2
)ini");
    Write(directory / "a.ini", R"ini(namespace = shared
[IncludeLater]
include = later.ini
[Constants]
global $value = 4
)ini");
    Write(directory / "z.ini", "namespace = other\n[Constants]\nglobal $value = 9\n");
    Write(directory / "later.ini", "namespace = last\n[Constants]\nglobal $value = 12\n");
    const auto loaded = Load(directory);
    Check(static_cast<bool>(loaded), "Load real ordered include graph");
    Check(loaded.config->files.size() == 4, "Each physical include loaded once");
    Check(loaded.config->files[1].path.filename() == "a.ini", "Include wave uses canonical section order");
    Check(loaded.config->files[2].path.filename() == "z.ini", "Current include wave precedes nested wave");
    Check(loaded.config->files[3].path.filename() == "later.ini", "Nested include follows current wave");
    gimi::CompileRequest request;
    request.config = loaded.config;
    request.entries = {"commandlistentry"};
    const auto compiled = gimi::CompilePlan(request);
    Check(static_cast<bool>(compiled), "Compile merged Constants and duplicate commands");
    gimi::CommandState state(compiled.plan);
    Check(Value(state, "$\\shared\\value") == 4, "First include retains namespace");
    Check(Value(state, "$\\other\\value") == 9, "Second include has independent variable");
    Check(Value(state, "$\\last\\value") == 12, "Nested include retains namespace");
    const auto prepared = Prepare(state);
    Check(static_cast<bool>(prepared), "Prepare repeated assignment program");
    state.Accept();
    Check(Value(state, "$root") == 2, "Repeated commands retain ordered final write");
}

void ExplicitExcludedInclude(const std::filesystem::path& root)
{
    const auto directory = root / "excluded";
    Write(directory / "main.ini", R"ini([Include]
exclude_recursive = DISABLED*
include_recursive = tree
include = tree/DISABLED_explicit.ini
[CommandListEntry]
)ini");
    Write(directory / "tree" / "enabled.ini", "namespace = enabled\n[Constants]\nglobal $value = 1\n");
    Write(directory / "tree" / "DISABLED_explicit.ini", "namespace = explicit\n[Constants]\nglobal $value = 2\n");
    Write(directory / "tree" / "DISABLED_hidden.ini", "[UnsupportedHidden]\nkey = value\n");
    const auto loaded = Load(directory);
    Check(static_cast<bool>(loaded), "Explicit DISABLED include is admitted");
    Check(loaded.config->files.size() == 3, "Recursive exclusion retains explicit dependency only");
    Check(std::none_of(loaded.config->files.begin(), loaded.config->files.end(), [](const auto& file) {
        return file.path.filename() == "DISABLED_hidden.ini";
    }), "Recursive exclusion does not load hidden file");
}

void PhaseOrder(const std::filesystem::path& root)
{
    const auto plan = Compile(root / "phases", R"ini([Constants]
global $value = 0
[CommandListEntry]
$value = $value * 10 + 1
run = CommandListChild
$value = $value * 10 + 3
post $value = $value * 10 + 4
post run = CommandListChild
[CommandListChild]
$value = $value * 10 + 2
post $value = $value * 10 + 5
)ini");
    gimi::CommandState state(plan);
    const auto prepared = Prepare(state);
    Check(static_cast<bool>(prepared), "Prepare production PRE/run/POST program");
    Check(prepared.batch.includesDrawBoundary, "Combined tape identifies real original boundary");
    Check(prepared.batch.count == 1, "Pure assignments emit only original boundary");
    Check(prepared.batch.actions[0].op == gimi::ActionOp::OriginalDrawBoundary, "Original boundary is explicit");
    state.Accept();
    Check(Value(state, "$value") == 1235425, "Ordinary run follows each phase; explicit post run executes child PRE then POST at its position");
}

void RollbackAndLeases(const std::filesystem::path& root)
{
    const auto plan = Compile(root / "rollback", R"ini([Constants]
global $value = 7
[ResourceAlias]
[ResourceOther]
[CommandListEntry]
$value = 9
ResourceAlias = ref ResourceOther
drawindexed = -1, 0, 0
)ini");
    gimi::CommandState state(plan);
    const gimi::Binding original{11, 21, 31, 16, 0, 0, 48};
    const gimi::Binding other{12, 22, 32, 16, 0, 0, 48};
    Check(state.InitializeResource(Resource(*plan, "resourcealias"), original), "Initialize retained alias lease");
    Check(state.InitializeResource(Resource(*plan, "resourceother"), other), "Initialize source lease");
    const auto prepared = Prepare(state);
    Check(prepared.error == gimi::ExecutionError::InvalidDrawArguments, "Reject invalid runtime draw arguments");
    Check(prepared.batch.count == 0 && prepared.batch.actions == nullptr, "Failed prepare exposes no tape");
    Check(Value(state, "$value") == 7, "Rollback variable after later failure");
    gimi::Binding current;
    Check(state.ReadResource(Resource(*plan, "resourcealias"), current), "Read alias after rollback");
    Check(current.object == original.object && current.view == original.view && current.generation == original.generation,
          "Rollback exact alias object/view/generation");
    Check(!state.FinishInvocation(), "Failed prepare does not open completed invocation");
}

void DiscardAndBoundary(const std::filesystem::path& root)
{
    const auto plan = Compile(root / "discard", R"ini([Constants]
global $value = 7
[CommandListEntry]
$value = 13
handling = skip
drawindexed = 3, 0, 0
post draw = 3, 0
)ini");
    gimi::CommandState state(plan);
    auto prepared = Prepare(state);
    Check(static_cast<bool>(prepared), "Prepare skip plus replacement draws");
    Check(prepared.batch.count == 3, "Replacement/original/POST tape has three operations");
    Check(prepared.batch.actions[0].op == gimi::ActionOp::DrawIndexed, "PRE replacement precedes boundary");
    Check(prepared.batch.actions[1].op == gimi::ActionOp::OriginalDrawBoundary && prepared.batch.actions[1].skipOriginal,
          "Skip is attached to unique original boundary");
    Check(prepared.batch.actions[2].op == gimi::ActionOp::Draw, "POST replacement follows boundary");
    Check(Prepare(state).error == gimi::ExecutionError::PendingBatch, "Unaccepted tape prevents overlapping invocation");
    state.Discard();
    Check(Value(state, "$value") == 7, "Discard restores prepared state");
    prepared = Prepare(state);
    Check(static_cast<bool>(prepared), "Discard permits next preparation");
    state.Accept();
    Check(Value(state, "$value") == 13, "Accepted state persists");
}

struct Constants
{
    unsigned reads = 0;
    bool known = false;
    float value = 0;
    static bool Read(void* context, gimi::Id slot, gimi::Id scalar, float& result) noexcept
    {
        auto& constants = *static_cast<Constants*>(context);
        ++constants.reads;
        if (!constants.known || slot != 2 || scalar != 5) return false;
        result = constants.value;
        return true;
    }
};

void CurrentConstantQuery(const std::filesystem::path& root)
{
    const auto plan = Compile(root / "store", R"ini([Constants]
global $value = 7
global persist $enabled = 0
[CommandListEntry]
if $enabled
store = $value, ps-cb2, 5
endif
)ini");
    gimi::CommandState state(plan);
    Constants constants;
    gimi::CommandQueries queries;
    queries.context = &constants;
    queries.readPixelConstant = Constants::Read;
    Check(static_cast<bool>(Prepare(state, queries)), "Unreached branch needs no constant permission");
    state.Accept();
    Check(constants.reads == 0 && Value(state, "$value") == 7, "Unreached store does not query or synthesize value");
    Check(state.InitializeVariable(Variable(*plan, "$enabled"), 1), "Enable reached store branch");
    const auto unavailable = Prepare(state, queries);
    Check(unavailable.error == gimi::ExecutionError::UnknownConstant, "Unknown current constant rejects reached branch");
    Check(Value(state, "$value") == 7, "Unknown store preserves previous variable");
    constants.known = true;
    constants.value = 42.25f;
    Check(static_cast<bool>(Prepare(state, queries)), "Known current shadow supplies store");
    state.Accept();
    Check(Value(state, "$value") == 42.25f, "Store uses actual query result");
    constants.value = -11.5f;
    Check(static_cast<bool>(Prepare(state, queries)), "Query changes on next invocation");
    state.Accept();
    Check(Value(state, "$value") == -11.5f, "Store does not cache prior query result");
}

void OrderedContinuations(const std::filesystem::path& root)
{
    const auto plan = Compile(root / "ordered-prefix", R"ini([Constants]
global $value = 0
[ResourceAlias]
[ResourceA]
[ResourceB]
[CommandListEntry]
$value = 1
ResourceAlias = ref ResourceA
x120 = $value
run = CommandListChild
[CommandListChild]
run = CommandListGrandchild
$value = 999
ResourceAlias = ref ResourceA
x120 = 999
drawindexed = -1, 0, 0
[CommandListGrandchild]
draw = 3, 0
store = $value, ps-cb2, 5
ResourceAlias = ref ResourceB
x120 = $value
draw = 3, 0
)ini");
    gimi::CommandState state(plan);
    const gimi::Binding a{11, 21, 31, 16, 0, 0, 48}, b{12, 22, 32, 16, 0, 0, 48};
    Check(state.InitializeResource(Resource(*plan, "resourcea"), a), "Initialize ordered source A");
    Check(state.InitializeResource(Resource(*plan, "resourceb"), b), "Initialize ordered source B");
    Constants constants;
    gimi::CommandQueries queries;
    queries.context = &constants; queries.readPixelConstant = Constants::Read;
    const gimi::ProgramInvocation entry{Program(*plan, "commandlistentry"), {}};
    gimi::DrawContext draw;
    draw.drawIndexed = false; draw.vertexCount = 3; draw.physicalCall = gimi::PhysicalDrawCall::Draw;
    auto segment = state.BeginDraw(&entry, 1, draw, queries);
    Check(static_cast<bool>(segment) && segment.batch.ordered && !segment.batch.final,
          "Begin ordered invocation at first nested effect");
    Check(segment.batch.count == 3 && segment.batch.actions[2].op == gimi::ActionOp::Draw,
          "First segment owns only its alias, parameter and raster prefix");
    Check(constants.reads == 0, "Query after effect is not speculated into first segment");
    Check(state.ResumeDraw(queries).error == gimi::ExecutionError::PendingBatch,
          "Continuation cannot overtake an unaccepted segment");
    state.Accept();
    Check(Value(state, "$value") == 1 && state.Parameters()[120 * 4] == 1,
          "First prefix commits exact variable and parameter state");
    gimi::Binding binding;
    Check(state.ReadResource(Resource(*plan, "resourcealias"), binding) && binding.object == a.object,
          "First prefix commits exact alias A");
    const auto firstRevision = state.ParameterRevision();
    constants.known = true; constants.value = 42.25f;
    segment = state.ResumeDraw(queries);
    Check(static_cast<bool>(segment) && !segment.batch.final && segment.batch.count == 3,
          "Resume reaches the next real effect from retained nested PC");
    Check(constants.reads == 1, "Resumed query observes newly supplied authentic host value");
    state.Accept();
    Check(Value(state, "$value") == 42.25f && state.Parameters()[120 * 4] == 42.25f,
          "Second prefix commits current query value and parameter image");
    Check(state.ReadResource(Resource(*plan, "resourcealias"), binding) && binding.object == b.object,
          "Second prefix commits exact alias B");
    const auto secondRevision = state.ParameterRevision();
    Check(secondRevision == firstRevision + 1, "Only the newly accepted parameter range advances revision");
    segment = state.ResumeDraw(queries);
    Check(segment.error == gimi::ExecutionError::InvalidDrawArguments && !segment.batch.actions,
          "Late argument failure exposes no unsubmitted suffix");
    Check(Value(state, "$value") == 42.25f && state.Parameters()[120 * 4] == 42.25f &&
          state.ParameterRevision() == secondRevision,
          "Late failure rolls repeated writes back to last accepted prefix");
    Check(state.ReadResource(Resource(*plan, "resourcealias"), binding) && binding.object == b.object,
          "Late failure retains B rather than replaying A or the invocation start");
    Check(state.CanInitialize(), "Failed continuation closes its serial invocation");

    const auto postPlan = Compile(root / "ordered-post", R"ini([Constants]
global $value = 5
[CommandListEntry]
$value = 11
post store = $value, ps-cb2, 5
)ini");
    for (const bool known : {false, true})
    {
        gimi::CommandState post(postPlan);
        const gimi::ProgramInvocation postEntry{Program(*postPlan, "commandlistentry"), {}};
        constants.reads = 0; constants.known = known; constants.value = 77;
        segment = post.BeginDraw(&postEntry, 1, draw, queries);
        Check(static_cast<bool>(segment) && segment.batch.includesDrawBoundary && !segment.batch.final,
              "Original boundary suspends before POST");
        Check(constants.reads == 0, "POST store is never evaluated before original boundary acknowledgement");
        post.Accept();
        Check(Value(post, "$value") == 11, "Original prefix state is committed independently of POST");
        segment = post.ResumeDraw(queries);
        Check(constants.reads == 1, "POST reads its actual continuation position once");
        if (known)
        {
            Check(static_cast<bool>(segment) && segment.batch.final && segment.batch.count == 0,
                  "CPU-only final suffix still requires explicit acceptance");
            post.Accept();
            Check(Value(post, "$value") == 77, "Final POST commits the current host value");
        }
        else
        {
            Check(segment.error == gimi::ExecutionError::UnknownConstant,
                  "Unknown POST content remains a refusal after the boundary");
            Check(Value(post, "$value") == 11, "Unknown POST retains accepted original prefix");
        }
        Check(post.CanInitialize(), "Ordered final or failed suffix closes invocation");
        Check(post.ResumeDraw(queries).error == gimi::ExecutionError::InvalidPhase,
              "A completed continuation cannot be replayed");
    }
}

void LogicalDescriptors(const std::filesystem::path& root)
{
    const auto plan = Compile(root / "descriptors", R"ini([CommandListEntry]
[TextureOverrideBuffer]
match_bind_flags = index_buffer
match_usage = immutable
[TextureOverrideTexture]
match_type = texture2d
match_bind_flags = shader_resource render_target
match_usage = default
match_format = r8_typeless
)ini");
    const auto buffers = plan->BufferDescriptorCandidates();
    const auto textures = plan->TextureDescriptorCandidates();
    Check(buffers.second == 1 && textures.second == 1, "Compile both descriptor kinds without graphics SDK");
    Check(buffers.first->bindFlags == gimi::ResourceBind::IndexBuffer &&
          buffers.first->usage == gimi::ResourceUsage::Immutable, "Buffer rule retains logical usage and exact binding intent");
    Check(textures.first->bindFlags == (gimi::ResourceBind::ShaderResource | gimi::ResourceBind::RenderTarget) &&
          textures.first->resourceFormat == gimi::ResourceFormat::R8Typeless, "Texture rule retains logical format and both bindings");
    const auto directory = root / "slot-limit";
    const auto lastSlot = gimi::ConstantBufferSlots - 1;
    const auto legal = Compile(directory, "[Constants]\nglobal $value = 0\n[CommandListEntry]\nstore = $value, ps-cb" +
        std::to_string(lastSlot) + ", 0\nvs-cb" + std::to_string(lastSlot) + " = null\n");
    Check(legal->Touches().vertexConstantNulls == (std::uint32_t{1} << lastSlot), "Last logical constant slot compiles exactly");
    Write(directory / "main.ini", "[Constants]\nglobal $value = 0\n[CommandListEntry]\nstore = $value, ps-cb" +
        std::to_string(gimi::ConstantBufferSlots) + ", 0\n");
    const auto loaded = Load(directory);
    gimi::CompileRequest request;
    request.config = loaded.config;
    request.entries = {"commandlistentry"};
    const auto rejected = gimi::CompilePlan(request);
    Check(!rejected && rejected.diagnostics.front().source.line == 4, "First unavailable constant slot fails at source");

    for (const auto flags : {"index_buffer index_buffer", "0x2", "+index_buffer", "-index_buffer"})
    {
        Write(directory / "main.ini", std::string("[CommandListEntry]\n[TextureOverrideInvalid]\nmatch_bind_flags = ") +
            flags + "\nmatch_usage = immutable\n");
        const auto invalid = Load(directory);
        Check(static_cast<bool>(invalid), "Invalid descriptor flags retain parseable source");
        request.config = invalid.config;
        const auto result = gimi::CompilePlan(request);
        Check(!result && !result.diagnostics.empty() && result.diagnostics.front().source.line == 3,
              "Duplicate, numeric and signed descriptor flags reject at the actual source line");
    }
    Write(directory / "main.ini", "[CommandListEntry]\n[TextureOverrideInvalid]\nhash = 12345678\n"
        "match_bind_flags = index_buffer\nmatch_usage = immutable\n");
    const auto mixed = Load(directory);
    Check(static_cast<bool>(mixed), "Mixed hash and descriptor source loads");
    request.config = mixed.config;
    const auto mixedResult = gimi::CompilePlan(request);
    Check(!mixedResult && !mixedResult.diagnostics.empty() &&
          mixedResult.diagnostics.front().source.file.filename() == "main.ini",
          "Hash and descriptor matching cannot silently acquire combined authority");
}

void HostAdapter(const std::filesystem::path& root)
{
    const auto directory = root / "host";
    const auto host = directory / "d3dx.ini";
    const auto mod = directory / "Mods" / "Selected";
    Write(mod / "main.ini", "namespace = selected\n[CommandListEntry]\n");
    Write(directory / "Core" / "core.ini", "[CommandListCore]\n");
    Write(host, R"ini([Include]
include = Core/core.ini
include_recursive = Mods
[Loader]
target = YuanShen.exe
module = d3d11.dll
require_admin = false
launch = retained-only
[System]
settings_auto_save_interval = -1
screen_width = 1920
screen_height = 1080
[Input]
input = false
toggle_input = ctrl alt shift vk_end
input_disable_mode = all
[Rendering]
allow_buffer_resize = false
cache_shaders = 0
)ini");
    gimi::LoadRequest request;
    request.root = mod;
    request.files = {"main.ini"};
    request.hostRoot = host;
    const auto loaded = gimi::LoadConfig(request);
    if (!loaded) throw std::runtime_error("Host fixture: " + loaded.diagnostics.front().message);
    Check(static_cast<bool>(loaded), "Load selected MOD with separate original-host adapter");
    Check(!loaded.config->host.inputEnabled && loaded.config->host.disableAllInput && loaded.config->host.toggleInput,
          "Host input values retain native interpretation");
    Check(!loaded.config->host.allowBufferResize && loaded.config->host.saveIntervalSeconds == -1,
          "Host resize and persistence policy survive extraction");
    Check(loaded.config->files.size() == 3, "Host core includes and selected MOD retain separate provenance");
    Check(loaded.config->host.userConfig == directory / "d3dx_user.ini", "Host user state keeps original authority");
    const auto& settings = loaded.config->host.settings;
    const auto setting = [&](std::string_view key) -> const gimi::HostSetting& {
        const auto found = std::find_if(settings.begin(), settings.end(), [&](const auto& entry) { return entry.key == key; });
        if (found == settings.end()) throw std::runtime_error("Missing adapted host field");
        return *found;
    };
    Check(setting("launch").kind == gimi::HostSettingKind::SourceTool && setting("launch").value == "retained-only",
          "Source-tool setting retains value and non-execution disposition");
    Check(setting("cache_shaders").kind == gimi::HostSettingKind::Inactive, "Inactive host setting retains explicit disposition");
    Check(setting("target").source.file == host && setting("target").source.line == 5, "Host field retains exact source line");
    Check(std::count_if(loaded.config->sections.begin(), loaded.config->sections.end(), [](const auto& section) {
        return section.adaptedHost;
    }) == 4, "Only admitted root host sections are marked adapted");
    Write(host, "[System]\nsettings_auto_save_interval = 90000\n");
    auto rejected = gimi::LoadConfig(request);
    Check(!rejected && rejected.diagnostics.front().code == gimi::DiagnosticCode::InvalidSyntax &&
          rejected.diagnostics.front().source.line == 2, "Out-of-range host field keeps syntax diagnostic");
    Write(host, "[Rendering]\nunknown_native_setting = 0\n");
    rejected = gimi::LoadConfig(request);
    Check(!rejected && rejected.diagnostics.front().code == gimi::DiagnosticCode::Unsupported &&
          rejected.diagnostics.front().source.file == host, "Unknown host setting remains required");
    Write(host, "[Input]\ninput = true\ninput = false\n");
    rejected = gimi::LoadConfig(request);
    Check(!rejected && rejected.diagnostics.front().code == gimi::DiagnosticCode::InvalidSyntax &&
          rejected.diagnostics.front().source.line == 3, "Duplicate host field remains ambiguous");
    const std::string sourceOptions = "[Hunting]\nhunting=1\n[System]\nscreen_width=-1\nscreen_height=-1\n"
        "[Logging]\nunbuffered=1\nlog_level=warning\n[Include]\ninclude_recursive=Mods\n[Loader]\nmodule=d3d11.dll\ntarget=";
    Write(host, sourceOptions + "AzurPromilia.exe\n");
    const auto apHost = gimi::LoadConfig(request);
    Check(apHost && std::count_if(apHost.config->host.settings.begin(), apHost.config->host.settings.end(), [](const auto& field) {
        return field.kind == gimi::HostSettingKind::SourceTool;
    }) == 5, "AP standalone diagnostics and dimensions retain source-only dispositions before Loader");
    Write(host, sourceOptions + "YuanShen.exe\n");
    rejected = gimi::LoadConfig(request);
    Check(!rejected && rejected.diagnostics.front().source.line == 2, "AP options do not change other game hosts");
    Write(host, sourceOptions + "AzurPromilia.exe\n[Rendering]\nunknown_native_setting=1\n");
    Check(!gimi::LoadConfig(request), "AP host still rejects unknown keys");
    Write(host, "[Include]\ninclude = Core/core.ini\ninclude_recursive = Mods\n[Loader]\ntarget = YuanShen.exe\n");
    Write(directory / "Core" / "core.ini", "[Rendering]\nshader_hash = 3dmigoto\n");
    const auto includedHost = gimi::LoadConfig(request);
    Check(static_cast<bool>(includedHost), "Included section is retained as ordinary source");
    Check(std::none_of(includedHost.config->sections.begin(), includedHost.config->sections.end(), [&](const auto& section) {
        return section.source.file.filename() == "core.ini" && section.adaptedHost;
    }), "Included host-shaped section does not acquire root host authority");
    gimi::CompileRequest compile;
    compile.config = includedHost.config;
    compile.entries = {"commandlist\\selected\\entry"};
    Check(!gimi::CompilePlan(compile), "Unadapted host-shaped dependency is not silently discarded");
}

void GameAdmission()
{
    using gimi::runtime::Game;
    using gimi::runtime::GameFromExecutable;
    Check(GameFromExecutable(L"YuanShen.exe") == Game::Genshin, "Original Genshin executable remains admitted");
    Check(GameFromExecutable(L"GenshinImpact.exe") == Game::Genshin, "Global Genshin executable remains admitted");
    Check(GameFromExecutable(L"StarRail.exe") == Game::StarRail, "StarRail uses common MI entry");
    Check(GameFromExecutable(L"ZenlessZoneZero.exe") == Game::ZenlessZoneZero, "ZZZ uses common MI entry");
    Check(GameFromExecutable(L"sTaRrAiL.ExE") == Game::StarRail, "Executable matching preserves Windows case semantics");
    Check(GameFromExecutable(L"AzUrPrOmIlIa.ExE") == Game::AzurPromilia, "APMI accepts the actual executable");
    for (const auto* name : {L"", L"YuanShen.exe.old", L"StarRailLauncher.exe", L"HonkaiImpact3rd.exe",
                            L"D:\\StarRail.exe", L"OptiScaler.dll", L"ZenlessZoneZero.exe ", L"AzurPromiliaLauncher.exe", L"AzurPromilia.exe.bak"})
        Check(GameFromExecutable(name) == Game::Unknown, "Unknown executable does not gain MI admission");
}

void ApmiStaticFilter(const std::filesystem::path& root)
{
    const auto host = root / "apmi-startup";
    const auto selected = host / "Mods" / "selected";
    Write(host / "d3dx.ini", "[Loader]\ntarget=AzurPromilia.exe\nmodule=d3d11.dll\n[Include]\ninclude=Core/main.ini\ninclude_recursive=Mods\n");
    Write(selected / "mod.ini", "namespace=fixture\n[FilterEmpty]\n");
    gimi::LoadRequest load;
    load.packages = {selected}; load.hostRoot = host / "d3dx.ini";
    const auto compile = [&](std::string_view body, std::string_view filter = "", bool apmi = true) {
        Write(host / "Core/main.ini", std::string("namespace=core\n[Constants]\nrun=CommandListInit\nglobal $result=11\n"
            "global persist $saved=5\n[FilterEmpty]\n") + std::string(filter) + "\n[CommandListInit]\nlocal $identity=-1\n" + std::string(body));
        const auto loaded = gimi::LoadConfig(load);
        if (!loaded) throw std::runtime_error(loaded.diagnostics.front().message);
        gimi::CompileRequest request; request.package = true; request.config = loaded.config;
        request.apmiConstantIdentity = apmi; return gimi::CompilePlan(request);
    };
    const auto result = compile("$identity=@FilterEmpty\nif $identity != 0\n$result=21\nelse\n$result=$result+6\nendif\n");
    if (!result) throw std::runtime_error(result.diagnostics.front().message);
    Check(result.plan->Variables().size() == 2 && result.plan->Variables()[Variable(*result.plan, "$\\core\\result")].initial == 17,
          "AP empty-filter identity chooses real startup branch, later declaration does not overwrite, locals stay private");
    Check(!compile("$identity=@FilterMissing\n"), "Missing Filter does not pretend to be empty");
    Check(!compile("$identity=@FilterEmpty\n", "match_format=R8_UINT"), "Nonempty Filter cannot borrow empty identity");
    Check(!compile("if 0\n$result=time\nendif\n"), "Dead startup branches cannot conceal runtime queries");
    Check(!compile("if 0\n$saved=8\nendif\n"), "Even dead startup branches cannot overwrite persisted settings");
    Check(!compile("$result=$saved\n"), "Startup cannot bake persisted variable defaults");
    Check(!compile("local $sticky=$sticky+1\n"), "Startup cannot collapse a persistent lexical slot into a fresh zero");
    Check(!compile("post $result=1\n"), "Startup cannot flatten PRE and POST");
    Check(!compile("$identity=@FilterEmpty\n", "", false), "Other game compilers do not acquire AP startup interpretation");
}

void LockedVariables(const std::filesystem::path& root)
{
    const auto directory = root / "locked";
    const auto plan = Compile(directory, R"ini([Constants]
global locked $\SlotFix\default_filter = -1
global $\SlotFix\is_disable_glow = $\SlotFix\default_filter
global locked $\TTL\version = 2.30
global locked $\TTL\exists = 1
global locked $\TTL\default_alpha = 0.5
global $alpha = $\TTL\default_alpha
global locked $zero
global locked persist $frozen = 7
global persist locked $other_frozen = 9
global persist $saved = 6
global locked $shadow = 3
global $locked = 3
global $result = 0
[CommandListEntry]
local $shadow = 4
$shadow = 5
$locked = $\SlotFix\default_filter + 3
$result = $\TTL\exists + $alpha + $zero + $shadow
)ini");
    gimi::CommandState state(plan);
    for (const auto* name : {"$\\slotfix\\default_filter", "$\\ttl\\version", "$\\ttl\\exists",
                            "$\\ttl\\default_alpha", "$zero", "$frozen", "$other_frozen", "$shadow"})
        Check(plan->Variables()[Variable(*plan, name)].locked, "Locked permission survives canonical declaration");
    Check(Value(state, "$\\slotfix\\default_filter") == -1 && Value(state, "$\\slotfix\\is_disable_glow") == -1,
          "ZZMI initializer reads prior locked default filter");
    Check(Value(state, "$\\ttl\\version") == 2.30f && Value(state, "$alpha") == 0.5f && Value(state, "$zero") == 0,
          "Locked metadata and absent initializer retain real values");
    Check(!state.InitializeVariable(Variable(*plan, "$frozen"), 99) && Value(state, "$frozen") == 7,
          "Persistence cannot overwrite locked declaration");
    Check(!state.InitializeVariable(Variable(*plan, "$other_frozen"), 99) && Value(state, "$other_frozen") == 9,
          "Modifier order cannot bypass locked persistence permission");
    Check(state.InitializeVariable(Variable(*plan, "$saved"), 17) && Value(state, "$saved") == 17,
          "Ordinary persisted variable remains writable");
    Check(static_cast<bool>(Prepare(state)), "Read locked globals and write lexical shadow");
    state.Discard();
    Check(Value(state, "$result") == 0 && Value(state, "$locked") == 3, "Discard rolls back ordinary writes");
    Check(static_cast<bool>(Prepare(state)), "Prepare locked-read invocation again");
    state.Accept();
    Check(Value(state, "$result") == 6.5f && Value(state, "$shadow") == 3 && Value(state, "$locked") == 2,
          "Lexical shadow is independent; variable named locked is ordinarily writable");
    const auto reject = [&](std::string_view source, std::string_view diagnostic) {
        Write(directory / "main.ini", source);
        const auto loaded = Load(directory);
        Check(static_cast<bool>(loaded), "Rejected declaration/write still loads as source");
        gimi::CompileRequest request; request.config = loaded.config; request.entries = {"commandlistentry"};
        const auto compiled = gimi::CompilePlan(request);
        Check(!compiled && !compiled.diagnostics.empty() &&
              compiled.diagnostics.front().message.find(diagnostic) != std::string::npos,
              "Invalid locked declaration or writer has explicit diagnostic");
        return compiled.diagnostics.front().source;
    };
    for (const auto* writer : {"$frozen = 1", "post $frozen = 1", "if 0\n$frozen = 1\nendif",
                               "store = $frozen, ps-cb2, 5", "post store = $frozen, ps-cb2, 5"})
    {
        const auto at = reject(std::string("[Constants]\nglobal locked $frozen = 7\n[CommandListEntry]\n") + writer + "\n",
                               "Locked variable is not writable");
        Check(at.line == (std::string_view(writer).starts_with("if") ? 5u : 4u), "Writer diagnostic points to exact PRE/POST line");
    }
    reject("[Constants]\nglobal locked $\\SlotFix\\default_filter = -1\n[CommandListEntry]\n$\\SlotFix\\default_filter = 0\n",
           "Locked variable is not writable");
    reject("[Constants]\nglobal locked locked $value = 1\n[CommandListEntry]\n", "repeated global modifier");
    reject("[Constants]\nglobal mystery $value = 1\n[CommandListEntry]\n", "Unknown or repeated global modifier");
    reject("[Constants]\nglobal locked value = 1\n[CommandListEntry]\n", "global modifier");
    reject("[Constants]\nglobal locked $value = 1\nglobal $value = 2\n[CommandListEntry]\n", "Duplicate global declaration");
    reject("[Constants]\nglobal locked $value = $later\nglobal $later = 2\n[CommandListEntry]\n", "not-yet-initialized");
    reject("[Constants]\nglobal locked $value = 1/0\n[CommandListEntry]\n", "nonfinite");
    Write(directory / "KeyBindings.ini", "namespace = GIMIv8\n[KeyToggleMods]\nkey = no_modifiers f6\ntype = cycle\n$costume_mods = 0,1\n");
    const auto keyAt = reject("[Include]\ninclude = KeyBindings.ini\n[Constants]\nglobal locked $costume_mods = 1\n[CommandListEntry]\n",
                              "Locked variable is not writable");
    Check(keyAt.file.filename() == "KeyBindings.ini" && keyAt.line == 5, "Native Key target shares locked writer validation");
}

void TextBlendDeclarations(const std::filesystem::path& root)
{
    const auto directory = root / "text-blend";
    Write(directory / "Shaders/TextPrinter.hlsl", "compiler fixture only; GPU test authenticates full source separately");
    Write(directory / "Font.dds", "compiler fixture");
    for (const auto mode : {gimi::TextBlendSource::SourceAlpha, gimi::TextBlendSource::One})
    {
        const auto source = gimi::test::TextRenderConfig(mode == gimi::TextBlendSource::One ?
            "add one inv_src_alpha" : "add src_alpha inv_src_alpha");
        const auto plan = Compile(directory, source);
        Check(plan->RenderTexts().size() == 1 && plan->RenderTexts()[0].blendSource == mode,
              "RenderText retains declared RGB source factor in common typed plan");
    }
    auto source = gimi::test::TextRenderConfig("add zero inv_src_alpha");
    Write(directory / "main.ini", source);
    const auto loaded = Load(directory);
    Check(static_cast<bool>(loaded), "Unsupported text blend remains source");
    gimi::CompileRequest request; request.config = loaded.config; request.entries = {"commandlistentry"};
    const auto rejected = gimi::CompilePlan(request);
    Check(!rejected && rejected.diagnostics.front().source.line == 13 &&
          rejected.diagnostics.front().message.find("RGB blend") != std::string::npos,
          "Unknown text blend rejects at actual property line");
}

void PackageCheckAdmission(const std::filesystem::path& root)
{
    const auto plan = Compile(root / "package-check", R"ini([Constants]
global $seen = 0
[CommandListEntry]
$seen = 1
if $seen == 0
    pre checktextureoverride = ps-t0
endif
[CommandListChecked]
pre checktextureoverride = ps-t0
[CommandListPostOnly]
post checktextureoverride = ps-t0
[TextureOverridePackage]
hash = eeeeffff
if $seen == 0
    $seen = 1
    ps-t1 = ref ps-t2
    pre checktextureoverride = ps-t1
else
    $seen = 2
endif
)ini", "commandlistentry", {"commandlistchecked", "commandlistpostonly"});
    const auto package = Program(*plan, "textureoverridepackage");
    const gimi::Target first{gimi::TargetKind::PixelTexture, 0};
    const gimi::Target second{gimi::TargetKind::PixelTexture, 1};
    struct Queries
    {
        gimi::Id program;
        unsigned slots = 0;
        static bool Read(void*, gimi::Target target, gimi::Binding& binding) noexcept
        {
            if (target.kind != gimi::TargetKind::PixelTexture || target.index > 2) return false;
            binding = target.index == 1 ? gimi::Binding{} : gimi::Binding{11 + target.index, 21 + target.index, 3};
            return true;
        }
        static bool Match(void* context, const gimi::Plan&, const gimi::MatchQuery& query,
                          gimi::Id* matches, std::uint32_t capacity, std::uint32_t& count) noexcept
        {
            auto& self = *static_cast<Queries*>(context);
            count = 0;
            if (!capacity || query.target.index > 1 || query.binding.object != (query.target.index == 0 ? 11u : 13u))
                return false;
            self.slots |= 1u << query.target.index;
            matches[count++] = self.program;
            return true;
        }
    } lookup{package};
    gimi::CommandQueries queries;
    queries.context = &lookup; queries.readBinding = &Queries::Read; queries.textureMatches = &Queries::Match;
    gimi::DrawContext draw;
    draw.drawIndexed = true; draw.indexCount = 3; draw.physicalCall = gimi::PhysicalDrawCall::DrawIndexed;
    std::vector<std::uint8_t> selection(plan->Programs().size(), gimi::SelectDependency);
    selection[package] = gimi::SelectPackageCheck;
    gimi::CommandState state(plan);
    const auto begin = [&](std::string_view entry) {
        const gimi::ProgramInvocation invocation{Program(*plan, entry), {}};
        return state.BeginDraw(&invocation, 1, draw, queries, gimi::InvalidId, nullptr, 0, nullptr, selection.data(), true);
    };
    const auto skipped = begin("commandlistentry");
    Check(!skipped && skipped.error == gimi::ExecutionError::RequiredProgramMissing && !skipped.batch.count &&
          lookup.slots == 0 && Value(state, "$seen") == 0, "Missing actual Check rolls back before the original boundary");
    // Source-level Run to TextureOverride is also refused by the compiler.
    // Exercise the VM independently by passing the callback as a root.
    const auto direct = begin("textureoverridepackage");
    Check(!direct && direct.error == gimi::ExecutionError::UnselectedOverride && lookup.slots == 0,
          "Direct Run cannot enter an automatically selected package callback");
    const auto post = begin("commandlistpostonly");
    Check(!post && post.error == gimi::ExecutionError::RequiredProgramMissing && lookup.slots == 0,
          "POST-only Check cannot authorize the physical draw");
    const auto nested = begin("commandlistchecked");
    Check(nested && nested.batch.includesDrawBoundary && lookup.slots == 3,
          "Actual nested Check can match the same override after a different game binding was assigned");
    state.Accept();
    const auto tail = state.ResumeDraw(queries);
    Check(tail && tail.batch.final, "Nested callback has a complete ordered continuation");
    state.Accept();
    Check(Value(state, "$seen") == 2,
          "Nested callback effects commit through the normal ordered draw boundary");

    // The explicit path still requires its exact named ingress, even if an
    // actual Check reached the same program on another slot.
    selection[package] = gimi::SelectExplicit;
    const gimi::OverrideRequirement requirement{package, second, {13, 23, 3}};
    const gimi::ProgramInvocation invocation{Program(*plan, "commandlistchecked"), first};
    const auto manual = state.BeginDraw(&invocation, 1, draw, queries, gimi::InvalidId, &requirement, 1, nullptr, selection.data());
    Check(!manual && manual.error == gimi::ExecutionError::UnselectedOverride && !manual.batch.count,
          "Explicit selection still refuses the right rule on the wrong original slot");
}

void SelectedPackages(const std::filesystem::path& root)
{
    const auto directory = root / "selected-packages";
    const auto host = directory / "Config" / "d3dx.ini";
    const auto mods = directory / "Mods";
    const auto first = mods / "A";
    const auto second = mods / "B";
    Write(host, "[Include]\ninclude=Core/main.ini\ninclude_recursive=../Mods\nexclude_recursive=DISABLED*\n");
    Write(host.parent_path() / "Core/main.ini", "namespace=support\n[Constants]\nglobal $common=1\n[ResourceShared]\n");
    Write(first / "main.ini", R"ini(namespace = first
[Constants]
global $choice=0
[KeyChoice]
key = no_modifiers f6
type = cycle
$choice = 0,1
[ResourceTexture]
filename=missing.dds
[CommandListEntry]
Resource\support\Shared=ref ResourceTexture unless_null
)ini");
    Write(second / "main.ini", R"ini(namespace = second
[Constants]
global $choice=0
[KeyChoice]
key = no_modifiers f7
type = cycle
$choice = 0,1
[CommandListEntry]
Resource\support\Shared=ref Resource\first\Texture
)ini");
    Write(first / "DISABLED_broken.ini", "[malformed\n");
    Write(mods / "Unselected/main.ini", "[malformed\n");
    const auto disabled = mods / "DISABLED_pack" / "Nested";
    Write(disabled / "main.ini", "[malformed\n");

    gimi::LoadRequest request;
    request.packages = gimi::ParsePackagePaths(gimi::PathUtf8(second / "main.ini") + " | " + gimi::PathUtf8(first));
    request.hostRoot = host;
    request.modsRoot = mods;
    const auto loaded = gimi::LoadConfig(request);
    Check(loaded && loaded.config->files.size() == 4, "One host, one core, two selected packages; no sibling or disabled source");
    const auto& files = loaded.config->files;
    Check(files[2].packageRoot == first && files[3].packageRoot == second, "Selected sources preserve recursive host order");
    Check(loaded.config->IsSelectedPackage(files[2].packageRoot) && loaded.config->IsSelectedPackage(files[3].packageRoot) &&
        !loaded.config->IsSelectedPackage(files[1].packageRoot), "Core and package callback provenance stay distinct");
    gimi::CompileRequest compile;
    compile.config = loaded.config;
    compile.entries = {"commandlist\\first\\entry", "commandlist\\second\\entry"};
    const auto compiled = gimi::CompilePlan(compile);
    if (!compiled) throw std::runtime_error(compiled.diagnostics.front().message);
    const auto& plan = *compiled.plan;
    Check(plan.KeyCycles().size() == 2 && plan.KeyCycles()[0].modLocal && plan.KeyCycles()[1].modLocal,
        "Both selected package key sets obey original mod input policy");
    Check(Variable(plan, "$\\first\\choice") != Variable(plan, "$\\second\\choice"), "Each package keeps its variables");
    const auto texture = Resource(plan, "resource\\first\\texture");
    const auto shared = Resource(plan, "resource\\support\\shared");
    Check(plan.Resources()[texture].absentFile && plan.Resources()[texture].kind == gimi::ResourceKind::FileTexture,
        "A declared but missing DDS remains a typed resource with an initial null binding");
    gimi::CommandState state(compiled.plan);
    const gimi::Binding retained{99, 98, 97};
    Check(state.InitializeResource(shared, retained), "Seed shared alias with a preceding binding");
    const auto run = [&](std::string_view name) {
        const gimi::ProgramInvocation command{Program(plan, name), {}};
        gimi::DrawContext draw;
        Check(static_cast<bool>(state.PrepareDraw(&command, 1, draw, {})), "Run known-null resource reference");
        state.Accept();
    };
    gimi::Binding binding;
    run("commandlist\\first\\entry");
    Check(state.ReadResource(shared, binding) && binding.object == retained.object, "unless_null preserves the preceding alias");
    run("commandlist\\second\\entry");
    Check(state.ReadResource(shared, binding) && !binding.object, "Bare ref clears the shared alias on a null source");

    auto invalid = request;
    invalid.packages = {first, first / "main.ini"};
    Check(!gimi::LoadConfig(invalid), "Overlapping package authority is rejected");
    invalid.packages = {mods};
    Check(!gimi::LoadConfig(invalid), "A package selection cannot expand to the Mods container");
    invalid.packages = {first, disabled / "main.ini"};
    const auto excluded = gimi::LoadConfig(invalid);
    Check(!excluded && excluded.diagnostics.front().message.find("excluded") != std::string::npos,
        "Explicit selection respects disabled ancestors");
    invalid = request;
    invalid.hostRoot.clear();
    Check(!gimi::LoadConfig(invalid), "Multiple packages require one original host");
    compile.entries.clear();
    compile.package = true;
    Write(second / "main.ini", "[TextureOverrideCrossPackage]\nhash=1a2b3c4d\nps-t0=ResourceForeign\n"
        "[ResourceForeign]\nfilename=../A/missing.dds\n");
    compile.config = gimi::LoadConfig(request).config;
    const auto escaped = gimi::CompilePlan(compile);
    Check(!escaped && escaped.diagnostics.front().message.find("escapes") != std::string::npos,
        "Selecting the other package does not grant its filesystem authority");
    Write(second / "main.ini", "[TextureOverrideMissingMesh]\nhash=1a2b3c4d\nib=ResourceMesh\n"
        "[ResourceMesh]\ntype=buffer\nfilename=missing.ib\n");
    compile.config = gimi::LoadConfig(request).config;
    const auto missingMesh = gimi::CompilePlan(compile);
    Check(!missingMesh && missingMesh.diagnostics.front().code == gimi::DiagnosticCode::MissingDependency,
        "A missing mesh cannot authorize skip or replacement");
}

void BackbufferDeclarations(const std::filesystem::path& root)
{
    const auto directory = root / "backbuffer";
    Write(directory / "shaders/screen.hlsl", "fixture source for compiler admission only");
    const std::string entry = "[Constants]\nglobal $mouse=0\n[Present]\n$mouse=cursor_x\npost $mouse=cursor_y\nrun=CustomShaderPanel\n";
    const std::string declarations = "[CustomShaderPanel]\nvs=shaders/screen.hlsl\nps=shaders/screen.hlsl\nds=null\nhs=null\ncs=null\ngs=null\n"
        "blend=ADD SRC_ALPHA INV_SRC_ALPHA\ntopology=triangle_strip\ncull=none\n";
    const std::string bind = "run=BuiltInCommandListUnbindAllRenderTargets\no0=set_viewport bb\n";
    const auto plan = Compile(directory, entry + declarations + bind + "draw=4,0\n", "present");
    Check(plan->BackbufferShaders().size() == 1 && plan->BackbufferShaders()[0].count == 4, "A vertex-ID strip has a scoped draw");
    gimi::Diagnostic failure; gimi::PresentValueRequirements values{}; bool native = false;
    Check(gimi::ValidatePresentVariables(*plan, Program(*plan, "present"), failure, values, &native) && native &&
        values[0] == gimi::NativeValueBit(gimi::NativeValue::CursorX) && values[1] == gimi::NativeValueBit(gimi::NativeValue::CursorY),
        "Each Present phase requires only its own relative cursor fact");
    const auto refuse = [&](const std::string& text, std::string_view why) {
        Write(directory / "main.ini", text);
        gimi::CompileRequest request; request.config = Load(directory).config; request.package = true;
        const auto result = gimi::CompilePlan(request);
        Check(!result && result.diagnostics.front().message.find(why) != std::string::npos, "Unsupported shader cannot silently activate");
    };
    refuse(entry + declarations + "draw=4,0\n" + bind, "command order");
    refuse(entry + declarations + bind + "draw=0,0\n", "draw range");
    refuse(entry + declarations + bind + "draw=4,0\n[TextureOverrideScene]\nhash=12345678\nrun=CustomShaderPanel\n", "scene draw");

    const auto uncached = Compile(directory,
        "[Present]\nrun=CommandListViewport\n[CommandListViewport]\n"
        "run=BuiltInCommandListUnbindAllRenderTargets\no0=set_viewport no_view_cache bb\n", "present");
    const auto& viewport = uncached->Programs()[Program(*uncached, "commandlistviewport")].commands[0].back();
    Check(viewport.op == gimi::CommandOp::BackbufferViewport && viewport.destination == gimi::Target{gimi::TargetKind::RenderTarget, 0},
          "No-view-cache swaps bind the same fresh native backbuffer viewport");
}

void ApmiCopyContracts(const std::filesystem::path& root)
{
    using namespace gimi;
    const auto input = root / "apmi-buffer-copy";
    const std::string raw = "[ResourceRaw]\ntype=ByteAddressBuffer\nmisc_flags=buffer_allow_raw_views\nbind_flags=shader_resource\nstride=4\n";
    const std::string vertex = "[ResourceVertex]\ntype=Buffer\nbind_flags=vertex_buffer\nstride=40\n";
    const auto compile = [&](const std::string& commands, const std::string& declarations, HostGraphicsApi api = HostGraphicsApi::Dx11) {
        Write(input / "main.ini", "[CommandListEntry]\n" + commands + "\n" + declarations);
        const auto loaded = Load(input);
        Check(bool(loaded), "Load APMI copy test");
        CompileRequest request;
        request.config = loaded.config;
        request.entries = {"commandlistentry"};
        request.hostApi = api;
        return CompilePlan(request);
    };
    const std::string snapshot = "ResourceRaw=copy cs-t2\ncs-t10=ResourceRaw";
    const auto ready = compile(snapshot, raw);
    Check(ready && ready.plan->Resources().front().kind == ResourceKind::RawCopyBuffer && ready.plan->Touches().nativeDispatch,
          "Raw snapshot requires native Dispatch, not an immutable allocation");
    Check(!compile(snapshot, raw, HostGraphicsApi::Dx12), "APMI raw copies do not admit native DX12");
    Check(!compile(snapshot, raw + "array=1\n"), "Reject static allocation disguised as raw destination");
    Check(!compile("ResourceRaw=copy cs-t1", raw), "Reject an unqualified native slot");
    Check(!compile("ResourceRaw=copy cs-t2 unless_null", raw), "A missing snapshot must not leave old data available");
    Check(!compile("ResourceRaw=ref cs-t2", raw), "Raw snapshot is not a live game view reference");
    Check(!compile(snapshot + "\nps-t10=ResourceRaw", raw), "Reject a raw snapshot at a raster texture slot");
    Check(bool(compile("if (cs-t0 == 6683050 && cs-t1 == 5582804) || (cs-u0 == 10355629 && cs-t2 == 8830182)\n" +
                       snapshot + "\nendif", raw)), "APMI PRE dispatch predicates preserve the CS SRV/UAV operands");
    Check(!compile("ResourceVertex=copy ResourceVertex", vertex), "Reject self-copy into the same history seat");
    Check(!compile("ResourceVertex=copy ResourceRaw", raw + vertex), "Reject raw to vertex conversion without a typed producer");
    Check(!compile("ResourceVertex=copy ResourceOutput", vertex + "[ResourceOutput]\ntype=RWBuffer\nformat=R32_FLOAT\narray=11\n"),
          "Require integral 40-byte records");

    struct CopyQueries
    {
        Binding input{10, 11, 8, 0, 0, 0, 256};
        Binding output{20, 21, 8, 4, 0, 0, 128};
        static bool Read(void* opaque, Target target, Binding& value) noexcept
        {
            if (!(target == Target{TargetKind::ComputeTexture, 2})) return false;
            value = static_cast<CopyQueries*>(opaque)->input;
            return true;
        }
        static bool Copy(void* opaque, Target target, Binding source, Id, Binding& value) noexcept
        {
            const auto& self = *static_cast<CopyQueries*>(opaque);
            if (!(target == Target{TargetKind::ComputeTexture, 2}) || source != self.input) return false;
            value = self.output;
            return true;
        }
    } copy;
    CommandQueries queries;
    queries.context = &copy;
    queries.readBinding = CopyQueries::Read;
    queries.prepareBufferCopy = CopyQueries::Copy;
    const ProgramInvocation entry{ready.plan->Entries().front(), {}};
    DrawContext draw;
    draw.drawIndexed = false;
    draw.physicalCall = PhysicalDrawCall::Dispatch;
    CommandState state(ready.plan);
    Check(state.InitializeResource(0, {}), "Initialize known-null raw destination");
    auto prepared = state.PrepareDraw(&entry, 1, draw, queries);
    Check(prepared && prepared.batch.count == 4 && prepared.batch.actions[0].op == ActionOp::CopyBuffer &&
          prepared.batch.actions[0].previous == copy.input && prepared.batch.actions[2].op == ActionOp::Bind &&
          prepared.batch.actions[2].binding == copy.output, "Retain copy source and bind the new raw view at the tape position");
    state.Accept();
    Binding committed;
    Check(state.ReadResource(0, committed) && committed == copy.output, "Only accepted raw copy publishes its version");
    copy.output.object = 30;
    copy.output.byteSize = 260;
    Check(!state.PrepareDraw(&entry, 1, draw, queries) && state.ReadResource(0, committed) && committed.object == 20,
          "Oversized destination rolls back without replacing history");
    copy.input = {};
    Check(!state.PrepareDraw(&entry, 1, draw, queries), "Known null native view is not a successful capture");

    Write(input / "attach.hlsl", "[numthreads(64,1,1)] void main(){}\n");
    const std::string attachment = raw + R"ini(
[ResourceMap]
[ResourcePalette]
type=RWBuffer
format=R32G32B32A32_FLOAT
array=4
bind_flags=shader_resource unordered_access
[CustomShaderAttach]
cs=attach.hlsl
ResourceRaw=copy cs-t2
cs-t10=ResourceRaw
cs-t14=ResourceMap
cs-u2=ResourcePalette
dispatch=1,1,1
cs-t10=null
cs-t14=null
cs-u2=null
)ini";
    const auto filtered = "if cs-u0 == 10355629 && cs-t2 == 8830182\nrun=CustomShaderAttach\nendif\n";
    const auto admits = [&](std::string rootProgram) {
        Write(input / "main.ini", attachment + std::move(rootProgram));
        const auto loaded = Load(input);
        Check(bool(loaded), "Load APMI callback qualification fixture");
        CompileRequest request; request.config = loaded.config; request.package = true;
        const auto compiled = CompilePlan(request);
        Check(compiled && compiled.plan->Touches().apmiAttach, "Compile structural APMI Attach mode independently of live binding proof");
        std::vector<bool> roots;
        Diagnostic failure;
        return QualifyApmiDispatch(*compiled.plan, roots, failure);
    };
    const std::string shaderRoot = "[ShaderOverrideAttach]\nhash=10749e66a6e6de89\n";
    Check(admits(shaderRoot + filtered), "Qualify exact shader and resource-filtered PRE Attach root");
    Check(!admits(shaderRoot + "run=CustomShaderAttach\n"), "Do not admit an unfiltered APMI attach root");
    Check(!admits(shaderRoot + filtered + "post run=CustomShaderAttach\n"), "Do not admit an APMI post-dispatch suffix");
    Check(!admits(shaderRoot + filtered + "handling=skip\n"), "An APMI attach cannot replace the original dispatch");
    Check(!admits(std::string("[TextureOverrideApply]\nhash=e045fcaa\n") + filtered), "A texture callback is not a CS hash root");

    const std::string skin = R"ini(
[ResourceOutput]
type=RWBuffer
format=R32_FLOAT
array=20
[ResourcePosition]
type=Buffer
bind_flags=vertex_buffer
stride=40
[ResourcePrevious]
type=Buffer
bind_flags=vertex_buffer
stride=40
[CustomShaderSkin]
cs=attach.hlsl
cs-t8=null
cs-t9=null
cs-t10=ResourcePalette
cs-t11=null
cs-t12=null
cs-t13=null
cs-u1=ResourceOutput
dispatch=1,1,1
ResourcePrevious=copy ResourcePosition
ResourcePosition=copy ResourceOutput
)ini";
    const std::string checkEntry = "[ShaderOverrideRaster]\nhash=1122334455667788\nchecktextureoverride=ib\n";
    const std::string rasterEntry = "[TextureOverrideSkin]\nhash=e045fca1\nrun=CustomShaderSkin\n";
    const auto skinPlan = [&](const std::string& attachEntry, const std::string& drawEntries) {
        Write(input / "main.ini", attachment + skin + attachEntry + drawEntries);
        const auto loaded = Load(input);
        Check(bool(loaded), "Load APMI Skin ingress fixtures");
        CompileRequest request; request.config = loaded.config; request.package = true;
        const auto compiled = CompilePlan(request);
        Check(compiled && compiled.plan->Touches().apmiSkin, "Compile structural APMI Skin lane independently of live binding proof");
        return compiled.plan;
    };
    std::vector<bool> dispatch, raster;
    Diagnostic failure;
    const auto valid = skinPlan(shaderRoot + filtered, checkEntry + rasterEntry);
    Check(QualifyApmiDispatch(*valid, dispatch, failure) && QualifyApmiRaster(*valid, raster, failure) &&
        std::count(raster.begin(), raster.end(), true) == 1, "Separate exact PRE raster and Dispatch admission");
    const ProgramInvocation attachEntry{valid->Candidates(0x10749e66a6e6de89ull, true).first->program, {}};
    CommandState attachState(valid);
    CommandQueries missingFilter;
    missingFilter.readMetadataBinding = +[](void*, Target target, Binding& binding) noexcept {
        if (target != Target{TargetKind::ComputeOutput, 0}) return false;
        binding = {10, 1, 1}; return true;
    };
    missingFilter.filterIndex = +[](void*, const Plan&, const MatchQuery&, float&) noexcept { return false; };
    const auto missing = attachState.PrepareDraw(&attachEntry, 1, draw, missingFilter);
    Check(!missing && missing.error == ExecutionError::UnknownFilter && missing.failedBinding == Target{TargetKind::ComputeOutput, 0},
        "APMI Attach reports the missing filter operand without inventing a no-match");
    const auto restoreVertex = [&](unsigned restoreSlot) {
        const auto plan = skinPlan(shaderRoot + filtered, checkEntry +
            "[TextureOverrideSkin]\nhash=e045fca1\nhandling=skip\nif vb0 == 7\nResourceSaved=ref vb0\nvb" + std::to_string(restoreSlot) +
            "=ref ResourceSaved\n$restored=vb0 == 7\nendif\n[Constants]\nglobal $restored=0\n[ResourceSaved]\n");
        const auto rootEntry = plan->Candidates(0x1122334455667788ull, true).first->program;
        const auto callback = plan->Candidates(0xe045fca1, false).first->program;
        std::vector<std::uint8_t> selection(plan->Programs().size(), SelectDependency);
        selection[rootEntry] = SelectPackageRasterCheck;
        selection[callback] = SelectPackageCheck;
        const ProgramInvocation entry{rootEntry, {}};
        CommandState state(plan);
        CommandQueries queries;
        queries.context = &selection;
        queries.readBinding = +[](void*, Target target, Binding& binding) noexcept {
            if (target != Target{TargetKind::IndexBuffer, 0}) return false;
            binding = {5, 0, 1}; return true;
        };
        queries.readOriginalVertex = +[](void*, Target target, Binding& binding) noexcept {
            if (target != Target{TargetKind::VertexBuffer, 0}) return false;
            binding = {UINT64_MAX, 1, 1, 0, 0, 1}; return true;
        };
        queries.readMetadataBinding = +[](void*, Target target, Binding& binding) noexcept {
            if (target != Target{TargetKind::VertexBuffer, 0}) return false;
            binding = {17, 0, 1, 40, 8, 0, 128}; return true;
        };
        queries.filterIndex = +[](void*, const Plan&, const MatchQuery& query, float& value) noexcept {
            if (query.target != Target{TargetKind::VertexBuffer, 0} || query.binding != Binding{17, 0, 1, 40, 8, 0, 128}) return false;
            value = 7; return true;
        };
        queries.textureMatches = +[](void* opaque, const Plan&, const MatchQuery&, Id* ids, std::uint32_t capacity,
                                     std::uint32_t& count) noexcept {
            const auto& admission = *static_cast<const std::vector<std::uint8_t>*>(opaque);
            if (!capacity) return false;
            ids[0] = static_cast<Id>(std::find(admission.begin(), admission.end(), SelectPackageCheck) - admission.begin());
            count = 1; return true;
        };
        DrawContext draw;
        draw.indexCount = 3; draw.physicalCall = PhysicalDrawCall::DrawIndexed;
        const auto result = state.PrepareDraw(&entry, 1, draw, queries, InvalidId, nullptr, 0, nullptr, selection.data(), true);
        if (restoreSlot)
        {
            Check(!result && result.error == ExecutionError::UnknownBinding && result.failedBinding == Target{TargetKind::VertexBuffer, restoreSlot},
                "A restore-only native vertex cannot be rebound to another slot");
            return;
        }
        Check(result && result.batch.skipOriginal && result.batch.count == 3 && !result.batch.actions[0].binding.object &&
            result.batch.actions[1].binding.IsOriginalVertex(), "Restore only the exact native vertex without publishing a persistent lease");
        const auto alias = result.batch.actions[0].destination.index;
        state.Accept();
        Check(Value(state, "$restored") == 1, "Filtering a restored VB uses its original metadata, never its restore token");
        Binding committed;
        Check(state.ReadResource(alias, committed) && !committed.object, "Native vertex restore token expires with the draw");
    };
    restoreVertex(0);
    restoreVertex(1);
    const auto emptyHistory = skinPlan(shaderRoot + filtered, checkEntry +
        "[TextureOverrideSkin]\nhash=e045fca1\nhandling=skip\nResourceSaved=ref vb3\n"
        "vb3=ref ResourceHistory\ndrawindexed=3,0,0\nvb3=ref ResourceSaved\n[ResourceSaved]\n[ResourceHistory]\n");
    const ProgramInvocation historyEntry{emptyHistory->Candidates(0x1122334455667788ull, true).first->program, {}};
    auto historyCallback = emptyHistory->Candidates(0xe045fca1, false).first->program;
    std::vector<std::uint8_t> historySelection(emptyHistory->Programs().size(), SelectDependency);
    historySelection[historyEntry.program] = SelectPackageRasterCheck;
    historySelection[historyCallback] = SelectPackageCheck;
    const auto history = std::find_if(emptyHistory->Resources().begin(), emptyHistory->Resources().end(),
        [](const auto& resource) { return LowerAscii(resource.name) == "resourcehistory"; });
    Check(history != emptyHistory->Resources().end(), "Find the unbound-history fixture resource");
    CommandState historyState(emptyHistory);
    const Binding replacementHistory{37, 0, 1, 40, 0, 0, 120};
    Check(historyState.InitializeResource(static_cast<Id>(history - emptyHistory->Resources().begin()), replacementHistory),
          "Seed the replacement history resource");
    CommandQueries historyQueries;
    historyQueries.context = &historyCallback;
    historyQueries.readBinding = +[](void*, Target target, Binding& binding) noexcept {
        if (target == Target{TargetKind::IndexBuffer, 0}) { binding = {5, 0, 1}; return true; }
        if (target == Target{TargetKind::VertexBuffer, 3}) { binding = {}; return true; }
        return false;
    };
    historyQueries.textureMatches = +[](void* owner, const Plan&, const MatchQuery&, Id* ids, std::uint32_t capacity,
                                        std::uint32_t& count) noexcept {
        if (!capacity) return false;
        *ids = *static_cast<const Id*>(owner); count = 1; return true;
    };
    DrawContext historyDraw;
    historyDraw.indexCount = 3; historyDraw.physicalCall = PhysicalDrawCall::DrawIndexed;
    const auto historyTape = historyState.PrepareDraw(&historyEntry, 1, historyDraw, historyQueries, InvalidId, nullptr, 0,
        nullptr, historySelection.data(), true);
    Check(historyTape && historyTape.batch.skipOriginal && historyTape.batch.count == 5 &&
          historyTape.batch.actions[1].op == ActionOp::Bind && historyTape.batch.actions[1].binding == replacementHistory &&
          historyTape.batch.actions[2].op == ActionOp::DrawIndexed && historyTape.batch.actions[3].op == ActionOp::Bind &&
          historyTape.batch.actions[3].destination == Target{TargetKind::VertexBuffer, 3} && !historyTape.batch.actions[3].binding.object,
          "Save a null VB3, bind the package history for the draw, then restore VB3 to null");
    historyState.Discard();
    const auto rasterAdmitted = [&](std::string declarations, const char* tape) {
        const auto candidate = skinPlan(shaderRoot + filtered, "[Constants]\n" + std::move(declarations) +
            "[ShaderOverrideRaster]\nhash=1122334455667788\n" + tape + rasterEntry);
        return QualifyApmiRaster(*candidate, raster, failure) && std::count(raster.begin(), raster.end(), true) == 1;
    };
    const std::string passVars = "global $pass=0\nglobal $other=0\n";
    for (const auto& mode : {"1", "2"})
    {
        const auto tape = std::string("if ib == 15412350\npre $pass=") + mode + "\nchecktextureoverride=ib\npre $pass=0\nendif\n";
        Check(rasterAdmitted(passVars, tape.c_str()), "Admit a bounded PRE pass scope around an exact index check");
    }
    for (const auto* tape : {
        "pre $pass=1\nchecktextureoverride=ib\n",
        "pre $pass=1\nchecktextureoverride=ib\npost $pass=0\n",
        "pre $pass=1\nchecktextureoverride=ib\npre $other=0\n",
        "pre $pass=1\npre checktextureoverride=ib\npre $pass=0\n",
        "pre $pass=1\nchecktextureoverride=vb0\npre $pass=0\n",
        "pre $pass=$other+1\nchecktextureoverride=ib\npre $pass=0\n",
        "if $other\npre $pass=1\nchecktextureoverride=ib\nendif\npre $pass=0\n",
        "pre $pass=1\nchecktextureoverride=ib\npre $pass=0\nhandling=skip\n"})
        Check(!rasterAdmitted(passVars, tape), "Refuse an unbalanced or broader shader wrapper");
    Check(!rasterAdmitted("global persist $pass=0\n", "pre $pass=1\nchecktextureoverride=ib\npre $pass=0\n"),
        "Pass scope must not overwrite a persisted setting");
    const auto mixed = skinPlan(shaderRoot + filtered + "run=CustomShaderSkin\n", checkEntry + rasterEntry);
    Check(!QualifyApmiDispatch(*mixed, dispatch, failure), "Skin in an Attach Dispatch closure is refused at load");
    const auto post = skinPlan(shaderRoot + filtered, checkEntry + "[TextureOverrideSkin]\nhash=e045fca1\npost run=CustomShaderSkin\n");
    Check(!QualifyApmiRaster(*post, raster, failure), "Skin must not run after the original raster");
    const auto stray = skinPlan(shaderRoot + filtered, checkEntry + rasterEntry +
        "[TextureOverrideStray]\nhash=e045fca2\nResourcePosition=copy ResourceOutput\n");
    Check(!QualifyApmiRaster(*stray, raster, failure), "Reject a vertex copy outside its Skin producer");
}

void ApmiConstantIdentities(const std::filesystem::path& root)
{
    using namespace gimi;
    const auto input = root / "apmi-constant-identities";
    const std::string prefix = R"ini(
[Constants]
global $same=0
global $previous=0
global $empty=0
global $aliasempty=0
global $posts=0
[ResourceCurrent]
[ResourceStage]
[ResourcePrevious]
[ShaderOverrideRaster]
hash=1122334455667788
checktextureoverride=ib
[TextureOverridePart]
hash=01020304
ResourceCurrent=ref vs-cb0
)ini";
    const std::string conditions = R"ini(
$same=@vs-cb0 != 0 && (@vs-cb0 == @ps-cb2)
$previous=@ResourcePrevious != 0 && @ResourceCurrent == @ResourcePrevious
$empty=0 == @vs-cb1
$aliasempty=0 == @ResourceCurrent
)ini";
    const std::string present = R"ini(
[Present]
post ResourceStage=ref ResourceCurrent
post ResourcePrevious=ref ResourceStage
post ResourceCurrent=null
post ResourceStage=null
post $posts=$posts+1
)ini";
    const auto compile = [&](const std::string& text, bool apmi = true, HostGraphicsApi api = HostGraphicsApi::Dx11) {
        Write(input / "main.ini", text);
        const auto loaded = Load(input);
        Check(bool(loaded), "Load the APMI constant identity fixture");
        CompileRequest request; request.config = loaded.config; request.package = true;
        request.apmiConstantIdentity = apmi; request.hostApi = api;
        return CompilePlan(request);
    };
    const auto result = compile(prefix + conditions + present);
    if (!result) throw std::runtime_error(result.diagnostics.front().message);
    const auto& plan = *result.plan;
    const auto current = Resource(plan, "resourcecurrent"), previous = Resource(plan, "resourceprevious");
    const auto raster = Program(plan, "shaderoverrideraster"), part = Program(plan, "textureoverridepart");
    const auto presentId = Program(plan, "present");
    Check(plan.Touches().apmiConstantIdentity && plan.Resources()[current].constantIdentity && plan.Resources()[previous].constantIdentity &&
        plan.Resources()[Resource(plan, "resourcestage")].constantIdentity, "Infer identity-only aliases across ordinary ref chains");
    std::vector<bool> rasterChecks;
    Diagnostic diagnostic;
    Check(QualifyApmiRaster(plan, rasterChecks, diagnostic) && rasterChecks[raster], "Qualify the exact raster entry for identity-only plans");
    PresentValueRequirements values{};
    bool nativeGpu = true;
    Check(ValidatePresentVariables(plan, presentId, diagnostic, values, &nativeGpu) && !nativeGpu,
        "Rollover is CPU-only POST and does not reserve a GPU packet");
    CommandState state(result.plan);
    Binding binding;
    Check(!state.ReadResource(current, binding) && !state.InitializeResource(current, {1}), "Identity aliases never expose or receive GPU bindings");
    struct Inputs
    {
        Id part;
        std::uint64_t vertex = 0x1'00000000'000000ull, pixel = vertex + 1;
        unsigned reads = 0;
        bool known = true;
    } inputs{part};
    CommandQueries queries;
    queries.context = &inputs;
    queries.readBinding = +[](void*, Target target, Binding& output) noexcept {
        if (target != Target{TargetKind::IndexBuffer, 0}) return false;
        output = {123}; return true;
    };
    queries.readConstantIdentity = +[](void* raw, Target target, std::uint64_t& output) noexcept {
        auto& input = *static_cast<Inputs*>(raw);
        ++input.reads;
        if (target == Target{TargetKind::VertexConstant, 0}) { output = input.vertex; return true; }
        if (target == Target{TargetKind::VertexConstant, 1}) { output = 0; return true; }
        if (target == Target{TargetKind::PixelConstant, 2} && input.known) { output = input.pixel; return true; }
        return false;
    };
    queries.textureMatches = +[](void* raw, const Plan&, const MatchQuery& query, Id* ids, std::uint32_t capacity,
                                 std::uint32_t& count) noexcept {
        if (!capacity || query.target != Target{TargetKind::IndexBuffer, 0} || query.binding.object != 123) return false;
        ids[0] = static_cast<Inputs*>(raw)->part; count = 1; return true;
    };
    std::vector<std::uint8_t> admission(plan.Programs().size(), SelectDependency);
    admission[raster] = SelectPackageRasterCheck; admission[part] = SelectPackageCheck;
    const ProgramInvocation rasterEntry{raster, {TargetKind::VertexShader, 0}}, presentEntry{presentId, {}};
    DrawContext draw; draw.indexCount = 3; draw.physicalCall = PhysicalDrawCall::DrawIndexed;
    const auto prepare = [&] { return state.PrepareDraw(&rasterEntry, 1, draw, queries, InvalidId, nullptr, 0, nullptr, admission.data(), true); };
    const auto accept = [&] {
        const auto prepared = prepare();
        Check(prepared && prepared.batch.count == 1 && prepared.batch.actions[0].op == ActionOp::OriginalDrawBoundary,
            "Identity checks and alias captures do not emit GPU actions");
        Check(!state.PendingResource(current, binding), "Identity alias cannot escape a pending tape");
        state.Accept();
    };
    const NativePresentValues frame;
    const auto begin = [&] { Check(bool(state.BeginVariablePresent(&presentEntry, 1, frame, true)), "Preflight invariant identity POST"); };
    accept();
    Check(inputs.reads == 3 && Value(state, "$same") == 0 && Value(state, "$previous") == 0 && Value(state, "$empty") == 1,
        "Opaque IDs that differ beyond float precision remain distinct; true null is known");
    begin();
    Check(state.CompleteVariablePresent(false, frame) && Value(state, "$posts") == 0, "Cancelled Present does not publish POST");
    begin();
    Check(state.InvalidateConstantIdentities() && state.CompleteVariablePresent(true, frame) && Value(state, "$posts") == 1,
        "A failed actual return clears identities without losing unrelated per-frame POST resets");
    inputs.pixel = inputs.vertex;
    accept();
    Check(Value(state, "$same") == 1 && Value(state, "$previous") == 0, "Same VS/PS object matches; failed Present did not roll forward");
    begin();
    Check(state.CompleteVariablePresent(true, frame), "Publish the current identity only after matched Present returns");
    inputs.known = false;
    ++inputs.vertex;
    Check(!prepare() && Value(state, "$same") == 1, "Unknown live PS binding rolls the whole command tape back");
    begin();
    Check(state.CompleteVariablePresent(true, frame), "An aborted capture does not corrupt the next Present rollover");
    inputs.known = true;
    inputs.vertex = inputs.pixel = 0;
    accept();
    Check(Value(state, "$previous") == 0 && Value(state, "$aliasempty") == 1, "Current aliases clear on rollover; actual null captures stay null");
    inputs.vertex = inputs.pixel = 0x1'00000000'000000ull;
    accept();
    begin();
    Check(state.CompleteVariablePresent(true, frame), "Roll a known original buffer through the two aliases");
    accept();
    Check(Value(state, "$previous") == 1, "Previous provenance matches the next draw without GPU content or pointer conversion");

    Check(!compile(prefix + conditions + present, false) && !compile(prefix + conditions + present, true, HostGraphicsApi::Dx12),
        "Identity commands cannot leak to another game's compiler or native DX12");
    for (const auto* command : {"$same=@vs-cb0\n", "$same=@vs-cb0+1\n", "$same=@vs-cb0==1\n", "$same=@vs-cb0==@ib\n",
        "ResourceCurrent=copy vs-cb0\n", "ps-cb2=ref ResourceCurrent\n", "vb0=ref ResourcePrevious\n", "$same=ResourcePrevious==0\n",
        "post ResourceCurrent=null\n"})
        Check(!compile(prefix + conditions + command + present), "Refuse untyped identity arithmetic, GPU access and raster POST alias writes");
    Check(!compile(prefix + conditions + "[Present]\npost ResourcePrevious=ref vs-cb0\n"), "Never query a raster constant at native Present");
    const auto wrongRoot = compile(prefix + conditions + present + "[ShaderOverrideBad]\nhash=4444555566667777\n$empty=@vs-cb0==0\n");
    Check(wrongRoot && !QualifyApmiRaster(*wrongRoot.plan, rasterChecks, diagnostic), "Identity effects need an authenticated resource Check, not a shader root");
}

void Diagnostics(const std::filesystem::path& root)
{
    const auto palette = root / "apmi-palette";
    const std::string prefix = "[CommandListEntry]\nvs-t0=ResourcePalette\n[ResourcePalette]\n";
    for (const auto* declaration : {
        "type=RWBuffer\nformat=R32G32B32A32_FLOAT\narray=2476\nbind_flags=shader_resource\n",
        "type=RWBuffer\nformat=R32_UINT\narray=2476\nbind_flags=shader_resource unordered_access\n",
        "type=RWBuffer\nformat=R32_FLOAT\narray=2097153\n",
        "type=RWBuffer\nformat=R32_FLOAT\narray=0\n",
        "type=RWBuffer\nformat=R32_FLOAT\narray=8280\nbind_flags=vertex_buffer\n",
        "type=StructuredBuffer\nstride=4\narray=8280\n",
        "type=RWBuffer\nformat=R32G32B32A32_FLOAT\narray=4097\nbind_flags=shader_resource unordered_access\n",
        "type=RWBuffer\nformat=R32G32B32A32_FLOAT\narray=2476\nbind_flags=shader_resource unordered_access\nstride=16\n"})
    {
        Write(palette / "main.ini", prefix + declaration);
        const auto loaded = Load(palette);
        Check(bool(loaded), "Load negative APMI declaration");
        gimi::CompileRequest request;
        request.config = loaded.config;
        request.entries = {"commandlistentry"};
        Check(!gimi::CompilePlan(request), "Reject unsupported typed views, flags, size or stride");
    }
    const auto cycle = root / "cycle";
    Write(cycle / "main.ini", "[Include]\ninclude = other.ini\n[CommandListEntry]\n");
    Write(cycle / "other.ini", "[Include]\ninclude = main.ini\n");
    const auto cyclic = Load(cycle);
    Check(!cyclic && cyclic.diagnostics.front().code == gimi::DiagnosticCode::Cycle, "Include cycle has explicit diagnostic");
    Check(cyclic.diagnostics.front().source.line == 2, "Cycle diagnostic retains actual include line");
    const auto unsupported = root / "unsupported";
    Write(unsupported / "main.ini", "[CommandListEntry]\n[CustomShaderRequired]\ncs = skinning.hlsl\ndispatch = 1, 1, 1\n");
    const auto loaded = Load(unsupported);
    Check(static_cast<bool>(loaded), "Unknown required shader still parses as source");
    gimi::CompileRequest request;
    request.config = loaded.config;
    request.entries = {"commandlistentry"};
    const auto compiled = gimi::CompilePlan(request);
    Check(!compiled, "Unreferenced required CustomShader is not silently dropped");
    Check(!compiled.diagnostics.empty() && compiled.diagnostics.front().source.file.filename() == "main.ini",
          "Unsupported required closure retains source identity");
}
}

int main(int argumentCount, char** arguments)
{
    try
    {
        if (argumentCount < 1) throw std::runtime_error("Missing executable path");
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto root = std::filesystem::absolute(arguments[0]).parent_path() / ("gimi-fixtures-" + std::to_string(stamp));
        OrderedIncludes(root);
        ExactExpressions(root);
        ResourceNullExpressions(root);
        OutputFormatExpressions(root);
        NativeNullExpressions(root);
        ParameterTransactions(root);
        NativeParameterTransactions(root);
        ExplicitExcludedInclude(root);
        PhaseOrder(root);
        RollbackAndLeases(root);
        DiscardAndBoundary(root);
        CurrentConstantQuery(root);
        OrderedContinuations(root);
        GameAdmission();
        LockedVariables(root);
        TextBlendDeclarations(root);
        LogicalDescriptors(root);
        HostAdapter(root);
        ApmiStaticFilter(root);
        SelectedPackages(root);
        PackageCheckAdmission(root);
        BackbufferDeclarations(root);
        ApmiCopyContracts(root);
        ApmiConstantIdentities(root);
        Diagnostics(root);
        std::cout << "GimiLanguage: " << checks << " production compiler/VM checks passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "GimiLanguage FAIL after " << checks << " checks: " << error.what() << '\n';
        return 1;
    }
}
