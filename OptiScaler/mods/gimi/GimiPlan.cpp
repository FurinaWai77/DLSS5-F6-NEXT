#include "GimiPlan.h"
#include "GimiExpression.h"
#include "GimiExpressionParser.h"
#include "GimiOutlineContract.h"
#include "GimiDiffuseContract.h"
#include "GimiVertexContract.h"
#include "GimiCameraFade.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <functional>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace gimi
{
bool KeyChordDown(const std::vector<KeyButton>& chord, const std::array<bool, 256>& keys) noexcept
{
    if (chord.empty()) return false;
    for (const auto& button : chord)
    {
        bool down = keys[button.code];
        if (button.code == 0x10) down = down || keys[0xa0] || keys[0xa1];
        else if (button.code == 0x11) down = down || keys[0xa2] || keys[0xa3];
        else if (button.code == 0x12) down = down || keys[0xa4] || keys[0xa5];
        if (down == button.inverted) return false;
    }
    return true;
}
#ifndef F6_MI_HOST
namespace detail
{
static bool Starts(std::string_view s, std::string_view prefix) { return s.compare(0, prefix.size(), prefix) == 0; }
static bool Integer(std::string_view s, std::uint32_t& value, int base = 10)
{
    if (s.empty()) return false;
    const auto r = std::from_chars(s.data(), s.data() + s.size(), value, base);
    return r.ec == std::errc() && r.ptr == s.data() + s.size();
}
static std::uint8_t ButtonCode(std::string_view name)
{
    if (Starts(name, "vk_")) name.remove_prefix(3);
    if (name.size() == 1 && name[0] >= 'a' && name[0] <= 'z') return static_cast<std::uint8_t>(name[0] - 'a' + 'A');
    if (name.size() == 1 && name[0] >= '0' && name[0] <= '9') return static_cast<std::uint8_t>(name[0]);
    std::uint32_t number = 0;
    if (Starts(name, "0x") && Integer(name.substr(2), number, 16) && number >= 8 && number < 255)
        return static_cast<std::uint8_t>(number);
    if (Starts(name, "f") && Integer(name.substr(1), number) && number >= 1 && number <= 24)
        return static_cast<std::uint8_t>(0x6f + number);
    if (Starts(name, "numpad") && Integer(name.substr(6), number) && number <= 9)
        return static_cast<std::uint8_t>(0x60 + number);
    struct Name { std::string_view text; std::uint8_t code; };
    static constexpr Name names[] = {
        {"lbutton",0x01},{"rbutton",0x02},{"mbutton",0x04},{"xbutton1",0x05},{"xbutton2",0x06},
        {"back",0x08},{"backspace",0x08},{"tab",0x09},{"return",0x0d},{"enter",0x0d},
        {"shift",0x10},{"ctrl",0x11},{"control",0x11},{"alt",0x12},{"menu",0x12},
        {"pause",0x13},{"capital",0x14},{"capslock",0x14},{"escape",0x1b},{"esc",0x1b},
        {"space",0x20},{"prior",0x21},{"pageup",0x21},{"next",0x22},{"pagedown",0x22},
        {"end",0x23},{"home",0x24},{"left",0x25},{"up",0x26},{"right",0x27},{"down",0x28},
        {"snapshot",0x2c},{"insert",0x2d},{"delete",0x2e},{"lwin",0x5b},{"rwin",0x5c},{"apps",0x5d},
        {"multiply",0x6a},{"add",0x6b},{"separator",0x6c},{"subtract",0x6d},{"decimal",0x6e},{"divide",0x6f},
        {"numlock",0x90},{"scroll",0x91},{"lshift",0xa0},{"rshift",0xa1},
        {"lctrl",0xa2},{"lcontrol",0xa2},{"rctrl",0xa3},{"rcontrol",0xa3},
        {"lalt",0xa4},{"lmenu",0xa4},{"ralt",0xa5},{"rmenu",0xa5},
        {"oem_1",0xba},{"oem_plus",0xbb},{"oem_comma",0xbc},{"oem_minus",0xbd},
        {"oem_period",0xbe},{"oem_2",0xbf},{"oem_3",0xc0},{"oem_4",0xdb},
        {"oem_5",0xdc},{"oem_6",0xdd},{"oem_7",0xde},{"oem_102",0xe2},
        {";",0xba},{"=",0xbb},{",",0xbc},{"-",0xbd},{".",0xbe},{"/",0xbf},{"`",0xc0},
        {"[",0xdb},{"\\",0xdc},{"]",0xdd},{"'",0xde}
    };
    for (const auto& entry : names) if (entry.text == name) return entry.code;
    return 0;
}
static bool Parameter(std::string_view s, Id& id)
{
    if (s.empty()) return false;
    const auto component = std::string_view("xyzw").find(s[0]);
    std::uint32_t index = 0;
    if (component == std::string_view::npos || (s.size() > 1 && !Integer(s.substr(1), index)) || index >= IniParameterVectors)
        return false;
    id = index * 4 + static_cast<Id>(component);
    return true;
}
static bool Variable(std::string_view v)
{
    if (v.size() < 2 || v[0] != '$') return false;
    if (v.find('\\') == v.npos && v.find('-') != v.npos) return false;
    for (const auto c : v.substr(1))
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '\\' || c == '.' || c == '-'))
            return false;
    return true;
}

using Scope = std::vector<std::map<std::string, Id>>;

class Compiler
{
    const CompileRequest& request_;
    std::shared_ptr<Plan> plan_{new Plan};
    std::map<std::string, const ConfigSection*> sections_;
    std::map<std::string, std::vector<const ConfigSection*>> regexSections_;
    struct GlobalDeclaration
    {
        const ConfigEntry* entry = nullptr;
        std::string name;
        bool persistent = false, locked = false;
    };
    struct ConstantInitializer
    {
        const ConfigEntry* entry = nullptr;
        const GlobalDeclaration* global = nullptr;
    };
    std::map<std::string, GlobalDeclaration> declarations_;
    std::vector<ConstantInitializer> constantOrder_;
    bool initializingConstants_ = false;
    std::map<std::string, Id> globals_, resources_, programs_;
    std::map<std::string, Id> apmiSnapshots_, apmiStocking_;
    std::set<std::string> apmiMaterialHelpers_;
    std::set<std::string> compilingGlobals_, compilingPrograms_;
    std::set<std::string> triggerFiles_, keySections_;
    std::uint32_t commandCount_ = 0, tokenCount_ = 0;
    std::uint32_t initializationCommands_ = 0;
    std::map<Id, Id> initialResourceOrigins_;
    std::set<std::string> initializingResourceLists_;

    const ConfigSection& Section(std::string name, const SourceLocation& at)
    {
        const auto found = sections_.find(LowerAscii(name));
        if (found == sections_.end()) Fail(at, "Missing section dependency: " + name, DiagnosticCode::MissingDependency);
        return *found->second;
    }
    std::string ResolveSection(std::string_view name, std::string_view ns, const SourceLocation& at)
    {
        const auto qualified = SectionName(name, ns);
        if (sections_.count(qualified)) return qualified;
        const auto plain = LowerAscii(name);
        if (sections_.count(plain)) return plain;
        Fail(at, "Missing section dependency: " + plain, DiagnosticCode::MissingDependency);
    }
    GlobalDeclaration ParseGlobalDeclaration(const ConfigEntry& entry)
    {
        GlobalDeclaration result; result.entry = &entry;
        auto key = Trim(std::string_view(entry.key).substr(7));
        while (!key.empty() && key.front() != '$')
        {
            const auto end = key.find_first_of(" \t");
            const auto flag = key.substr(0, end);
            if (flag == "persist" && !result.persistent) result.persistent = true;
            else if (flag == "locked" && !result.locked) result.locked = true;
            else Fail(entry.source, "Unknown or repeated global modifier: " + flag);
            key = end == key.npos ? std::string{} : Trim(std::string_view(key).substr(end));
        }
        if (!Variable(key)) Fail(entry.source, "Invalid global declaration: " + key);
        result.name = VariableName(key, entry.nameSpace);
        return result;
    }
    Id Global(std::string name, const SourceLocation& at)
    {
        if (const auto existing = globals_.find(name); existing != globals_.end()) return existing->second;
        const auto declaration = declarations_.find(name);
        if (declaration == declarations_.end()) Fail(at, "Unknown variable dependency: " + name, DiagnosticCode::MissingDependency);
        if (!compilingGlobals_.insert(name).second) Fail(at, "Global initializer cycle: " + name, DiagnosticCode::Cycle);
        if (compilingGlobals_.size() > request_.limits.callDepth) Fail(at, "Global initializer depth exceeded", DiagnosticCode::Limit);
        const auto& declared = declaration->second;
        const auto& e = *declared.entry;
        Scope empty(1);
        const Id expression = Expr(e.value.empty() ? "0" : e.value, e, empty, true);
        const auto initial = Constant(plan_->expressions_[expression], at);
        if (plan_->variables_.size() >= request_.maxVariables) Fail(at, "Variable limit exceeded", DiagnosticCode::Limit);
        const Id id = static_cast<Id>(plan_->variables_.size());
        plan_->variables_.push_back({e.source, name, initial, declared.persistent, false, declared.locked});
        globals_.emplace(name, id);
        compilingGlobals_.erase(name);
        return id;
    }
    Id Var(std::string_view name, const ConfigEntry& at, const Scope& scope)
    {
        for (auto i = scope.rbegin(); i != scope.rend(); ++i)
            if (const auto found = i->find(std::string(name)); found != i->end()) return found->second;
        const auto qualified = VariableName(name, at.nameSpace);
        const auto resolved = declarations_.count(qualified) ? qualified : LowerAscii(name);
        if ((initializingConstants_ || !compilingGlobals_.empty()) && !globals_.count(resolved))
            Fail(at.source, "Global static initializer references a not-yet-initialized variable: " + resolved);
        return Global(resolved, at.source);
    }
    Id WritableVariable(std::string_view name, const ConfigEntry& at, const Scope& scope)
    {
        const Id id = Var(name, at, scope);
        if (plan_->variables_[id].locked)
            Fail(at.source, "Locked variable is not writable: " + plan_->variables_[id].name);
        return id;
    }
    void Touch(Target target)
    {
        auto& touch = plan_->touches_;
        if (target.kind == TargetKind::VertexBuffer) touch.vertexBuffers |= std::uint32_t{1} << target.index;
        else if (target.kind == TargetKind::IndexBuffer) touch.indexBuffer = true;
        else if (target.kind == TargetKind::PixelTexture) touch.pixelTextures[target.index / 64] |= std::uint64_t{1} << (target.index % 64);
        else if (target.kind == TargetKind::VertexTexture) touch.vertexTextures[target.index / 64] |= std::uint64_t{1} << (target.index % 64);
        else if (IsComputeBinding(target)) touch.nativeDispatch = true;
        else if (target.kind == TargetKind::This) touch.dynamicThis = true;
    }
    Target TargetOf(std::string_view text, const ConfigEntry& at, bool shader = false)
    {
        const auto name = LowerAscii(Trim(text));
        std::uint32_t index = 0;
        if (name == "null") return {};
        if (name == "this") return {TargetKind::This, 0};
        if (name == "ib") return {TargetKind::IndexBuffer, 0};
        if (name == "od") { plan_->touches_.outputMetadata = true; return {TargetKind::DepthTarget, 0}; }
        if (Starts(name, "o") && Integer(std::string_view(name).substr(1), index) && index < 8)
        { plan_->touches_.outputMetadata = true; return {TargetKind::RenderTarget, index}; }
        if (shader && name == "vs") return {TargetKind::VertexShader, 0};
        if (shader && name == "ps") return {TargetKind::PixelShader, 0};
        if (Starts(name, "vb") && Integer(std::string_view(name).substr(2), index) && index < 32)
            return {TargetKind::VertexBuffer, index};
        if (Starts(name, "ps-t") && Integer(std::string_view(name).substr(4), index) && index < 128)
            return {TargetKind::PixelTexture, index};
        if (Starts(name, "vs-t") && Integer(std::string_view(name).substr(4), index) && index < 128)
            return {TargetKind::VertexTexture, index};
        if (Starts(name, "cs-t") && Integer(std::string_view(name).substr(4), index) && index < 128 && index != IniParameterRegister)
            return {TargetKind::ComputeTexture, index};
        if (Starts(name, "cs-u") && Integer(std::string_view(name).substr(4), index) && index < 8)
            return {TargetKind::ComputeOutput, index};
        if (Starts(name, "resource")) return {TargetKind::Resource, Resource(ResolveSection(name, at.nameSpace, at.source), at.source)};
        Fail(at.source, "Unsupported resource target: " + name);
    }
    static Target RasterConstantOf(std::string_view name)
    {
        Id slot;
        if ((!Starts(name, "vs-cb") && !Starts(name, "ps-cb")) || !Integer(name.substr(5), slot) || slot >= ConstantBufferSlots) return {};
        return {name.front() == 'v' ? TargetKind::VertexConstant : TargetKind::PixelConstant, slot};
    }
    bool SelectedApmiSource(const SourceLocation& source) const
    {
        if (!request_.apmiConstantIdentity || !request_.package || request_.hostApi != HostGraphicsApi::Dx11) return false;
        const auto* origin = request_.config->RootFor(source.file);
        return origin && request_.config->IsSelectedPackage(*origin);
    }
    bool ApmiHost() const
    {
        return request_.package && request_.hostApi == HostGraphicsApi::Dx11 && request_.apmiConstantIdentity &&
            request_.config->host.targetGame == runtime::Game::AzurPromilia;
    }
    bool StaticFilter(const ConfigSection& section) const
    {
        return ApmiHost() && Starts(LowerAscii(section.name), "filter") && section.name.size() > 6 && section.entries.empty();
    }
    void RequireConstantIdentityAlias(Target target, const SourceLocation& source)
    {
        if (target.kind != TargetKind::Resource || plan_->resources_[target.index].kind != ResourceKind::Alias ||
            !SelectedApmiSource(plan_->resources_[target.index].source))
            Fail(source, "APMI constant buffer identity requires an empty selected-package alias");
        plan_->resources_[target.index].constantIdentity = true;
        plan_->touches_.apmiConstantIdentity = true;
    }
    Id Expr(std::string_view value, const ConfigEntry& at, const Scope& scope, bool constant = false)
    {
        auto expression = ExpressionParser(value, at.source, request_.limits.expressionStack, [&](std::string_view token) -> ExprToken {
            if (token == "true") return {ExprOp::Literal, 1};
            if (token == "false") return {ExprOp::Literal, 0};
            if (token == "null") return {ExprOp::Literal, -0.0f};
            if (!token.empty() && token[0] == '$') return {ExprOp::Variable, 0, Var(token, at, scope)};
            if (ApmiHost() && Starts(token, "@filter"))
            {
                const auto& filter = Section(ResolveSection(token.substr(1), at.nameSpace, at.source), at.source);
                if (!StaticFilter(filter)) Fail(filter.source, "Only an empty APMI Filter has a static zero identity");
                return {ExprOp::Literal, 0};
            }
            if (constant) Fail(at.source, "Global initializers may only use constants and declared global variables");
            if (!token.empty() && token.front() == '@')
            {
                if (!SelectedApmiSource(at.source)) Fail(at.source, "Constant buffer identity requires a selected DX11 APMI package");
                token.remove_prefix(1);
                auto target = RasterConstantOf(token);
                if (!IsRasterConstant(target))
                {
                    target = TargetOf(token, at);
                    RequireConstantIdentityAlias(target, at.source);
                }
                plan_->touches_.apmiConstantIdentity = true;
                return {ExprOp::ConstantIdentity, 0.0f, 0, target};
            }
            Id parameter;
            if (Parameter(token, parameter))
            {
                plan_->touches_.iniParameters = true;
                return {ExprOp::Parameter, 0, parameter};
            }
            constexpr std::pair<std::string_view, ExprOp> builtins[] = {{"first_index", ExprOp::FirstIndex},
                {"index_count", ExprOp::IndexCount}, {"vertex_count", ExprOp::VertexCount}, {"instance_count", ExprOp::InstanceCount},
                {"first_vertex", ExprOp::FirstVertex}, {"first_instance", ExprOp::FirstInstance}, {"draw_type", ExprOp::DrawType}};
            for (const auto& builtin : builtins) if (token == builtin.first) return {builtin.second};
            constexpr std::pair<std::string_view, NativeValue> native[] = {
                {"time", NativeValue::Time}, {"window_width", NativeValue::WindowWidth},
                {"window_height", NativeValue::WindowHeight}, {"effective_dpi", NativeValue::EffectiveDpi},
                {"rt_width", NativeValue::RenderTargetWidth}, {"rt_height", NativeValue::RenderTargetHeight},
                {"res_width", NativeValue::ResolutionWidth}, {"res_height", NativeValue::ResolutionHeight},
                {"cursor_window_x", NativeValue::CursorWindowX}, {"cursor_window_y", NativeValue::CursorWindowY},
                {"cursor_hotspot_x", NativeValue::CursorHotspotX}, {"cursor_hotspot_y", NativeValue::CursorHotspotY},
                {"cursor_showing", NativeValue::CursorShowing}, {"cursor_x", NativeValue::CursorX}, {"cursor_y", NativeValue::CursorY},
                {"f6_package_visible", NativeValue::PackageVisible}};
            for (const auto& operand : native)
                if (token == operand.first)
                {
                    if (operand.second == NativeValue::RenderTargetWidth || operand.second == NativeValue::RenderTargetHeight)
                        plan_->touches_.outputMetadata = true;
                    return {ExprOp::NativeValue, 0, static_cast<Id>(operand.second)};
                }
            if (const auto arrow = token.find("->"); arrow != token.npos)
            {
                const auto target = TargetOf(token.substr(0, arrow), at);
                const auto field = token.substr(arrow + 2);
                constexpr std::pair<std::string_view, ResourceProperty> properties[] = {{"stride", ResourceProperty::Stride},
                    {"width", ResourceProperty::Width}, {"height", ResourceProperty::Height},
                    {"format", ResourceProperty::Format}, {"mips", ResourceProperty::Mips}};
                for (const auto& property : properties) if (field == property.first)
                    return {ExprOp::ResourceProperty, 0, static_cast<Id>(property.second), target};
                Fail(at.source, "Unsupported resource descriptor property");
            }
            if (token == "dxgi_format_bc3_unorm_srgb") return {ExprOp::Literal, 78.0f};
            return {ExprOp::Filter, 0, 0, TargetOf(token, at, true)};
        }, [&](Target left, Target right, bool equal) -> ExprToken {
            const auto index = static_cast<Id>(plan_->constantIdentityTests_.size());
            plan_->constantIdentityTests_.push_back({left, right, equal});
            return {ExprOp::ConstantIdentityTest, 0.0f, index};
        }).Compile();
        if (expression.code.size() > request_.maxExpressionTokens - tokenCount_)
            Fail(at.source, "Expression token budget exceeded", DiagnosticCode::Limit);
        tokenCount_ += static_cast<std::uint32_t>(expression.code.size());
        const Id id = static_cast<Id>(plan_->expressions_.size());
        plan_->expressions_.push_back(std::move(expression));
        return id;
    }
    // Global initialization has no runtime callbacks and evaluates in float32.
    float Constant(const Expression& expression, const SourceLocation& at)
    {
        std::vector<float> stack;
        stack.reserve(expression.stack);
        for (const auto& t : expression.code)
        {
            if (t.op == ExprOp::Literal) stack.push_back(t.literal);
            else if (t.op == ExprOp::Variable) stack.push_back(plan_->variables_[t.index].initial);
            // Appended/live operands have no value in startup constants.
            // Reject before any unary/binary stack access, including draw_type.
            else if (ExpressionOperand(t.op)) Fail(at, "Nonconstant global initializer");
            else if (t.op <= ExprOp::Not)
            {
                if (!Unary(t.op, stack.back())) Fail(at, "Nonconstant global initializer");
            }
            else
            {
                const float rhs = stack.back(); stack.pop_back();
                float& lhs = stack.back();
                if (!Binary(t.op, lhs, rhs)) Fail(at, "Nonconstant global initializer");
            }
        }
        if (stack.size() != 1 || !std::isfinite(stack.back())) Fail(at, "Invalid/nonfinite global initializer");
        return stack.back();
    }
    std::filesystem::path AssetPath(const SourceLocation& source, std::string_view value)
    {
        namespace fs = std::filesystem;
        const auto input = source.file.parent_path() / fs::u8path(value);
        const auto* root = request_.config->RootFor(source.file);
        if (!request_.config->externalModsRoot.empty() && root && request_.config->IsSelectedPackage(*root))
        {
            const auto path = input.lexically_normal();
            const auto relative = RelativeBelow(*root, path);
            if (relative.empty() || relative == ".") Fail(source, "Asset escapes its Mod package");
            for (auto existing = path; !existing.empty(); existing = existing.parent_path())
            {
                std::error_code error;
                const auto status = fs::symlink_status(existing, error);
                if (status.type() == fs::file_type::not_found && (!error || error == std::errc::no_such_file_or_directory) &&
                    existing != existing.root_path() && RelativeBelow(*root, existing) != ".") continue;
                if (error || status.type() == fs::file_type::not_found) Fail(source, "Cannot verify Mod asset path");
                if (!IsPlainModPath(existing)) Fail(source, "Asset path crosses a reparse point");
                break;
            }
            return path;
        }
        return fs::weakly_canonical(input);
    }

    Id Resource(const std::string& name, const SourceLocation& at)
    {
        if (const auto found = resources_.find(name); found != resources_.end()) return found->second;
        const auto& section = Section(name, at);
        triggerFiles_.insert(LowerAscii(PathUtf8(section.source.file)));
        ResourceSpec spec{section.source, name};
        std::set<std::string> keys;
        std::string type;
        const ConfigEntry* bindFlags = nullptr;
        const ConfigEntry* miscFlags = nullptr;
        const ConfigEntry* filename = nullptr;
        const std::filesystem::path* origin = nullptr;
        for (const auto& e : section.entries)
        {
            if (!e.hasEquals || !keys.insert(e.key).second) Fail(e.source, "Malformed/duplicate Resource property: " + e.key);
            if (e.key == "filename")
            {
                filename = &e;
                auto value = e.value;
                if (value.size() >= 2 && value.front() == '"' && value.back() == '"') value = value.substr(1, value.size() - 2);
                std::replace(value.begin(), value.end(), '\\', '/');
                spec.filename = AssetPath(e.source, value);
                origin = request_.config->RootFor(e.source.file);
                if (!origin || origin->empty()) Fail(e.source, "Resource source has no admitted package root");
                // Windows root components are case insensitive. Canonical path
                // spelling alone need not match the INI's filename spelling.
                auto a = origin->begin(), b = spec.filename.begin();
                for (; a != origin->end(); ++a, ++b)
                    if (b == spec.filename.end() || LowerAscii(PathUtf8(*a)) != LowerAscii(PathUtf8(*b)))
                        Fail(e.source, "Resource escapes its declaring package root");
                if (b == spec.filename.end()) Fail(e.source, "Resource filename names its package root");
            }
            else if (e.key == "type") type = LowerAscii(e.value);
            else if (e.key == "format") spec.format = LowerAscii(e.value);
            else if (e.key == "bind_flags") bindFlags = &e;
            else if (e.key == "misc_flags") miscFlags = &e;
            else if (e.key == "data") spec.data = e.value;
            else if (e.key == "array")
            { if (!Integer(e.value, spec.array) || !spec.array) Fail(e.source, "Invalid Resource array length"); }
            else if (e.key == "stride")
            {
                if (!Integer(e.value, spec.stride) || !spec.stride) Fail(e.source, "Invalid Resource stride");
            }
            else Fail(e.source, "Unsupported Resource property: " + e.key);
        }
        const bool scalarOutput = type == "rwbuffer" && spec.format == "r32_float";
        const auto arrayLimit = scalarOutput ? ApmiCopyByteLimit / 4u : 4096u;
        if (spec.array > arrayLimit) Fail(section.source, "Resource array exceeds native slice", DiagnosticCode::Limit);
        const auto flags = bindFlags ? LowerAscii(Trim(bindFlags->value)) : std::string{};
        if (type == "byteaddressbuffer" || (type == "buffer" && flags == "vertex_buffer"))
        {
            const bool raw = type == "byteaddressbuffer";
            if (request_.hostApi != HostGraphicsApi::Dx11 || filename || keys.contains("format") || keys.contains("array") || keys.contains("data") ||
                (raw ? (spec.stride != 4 || flags != "shader_resource" || !miscFlags || LowerAscii(Trim(miscFlags->value)) != "buffer_allow_raw_views") :
                       (spec.stride != ApmiVertexStride || miscFlags)))
                Fail(miscFlags ? miscFlags->source : section.source, "Invalid DX11 raw/vertex copy destination declaration");
            spec.kind = raw ? ResourceKind::RawCopyBuffer : ResourceKind::VertexCopyBuffer;
        }
        else if (miscFlags) Fail(miscFlags->source, "Explicit misc_flags require a raw copy destination");
        else if (type == "rwbuffer")
        {
            const bool palette = spec.format == "r32g32b32a32_float" &&
                (flags == "shader_resource unordered_access" || flags == "unordered_access shader_resource");
            if (request_.hostApi != HostGraphicsApi::Dx11 || !(palette || (scalarOutput && !bindFlags)) || !spec.array ||
                keys.contains("stride") || keys.contains("data") || filename)
                Fail(section.source, "Unsupported DX11 RWBuffer format, size or binding declaration");
            spec.kind = ResourceKind::WritableTypedBuffer;
            spec.stride = scalarOutput ? 4 : 16;
        }
        else if (bindFlags) Fail(bindFlags->source, "Explicit bind_flags require a supported buffer declaration");
        else if (type == "structuredbuffer")
        {
            if (!spec.format.empty() || (!spec.array && (spec.filename.empty() || !spec.stride || spec.stride % 4 || spec.stride > 2048)))
                Fail(section.source, "StructuredBuffer requires an array or a file with an aligned structure stride and no typed format");
            if (spec.filename.empty() && spec.data.empty())
            {
                if (!spec.stride || spec.stride % 4 || spec.stride > 2048 || std::uint64_t(spec.stride) * spec.array > 8u * 1024u * 1024u)
                    Fail(section.source, "Writable StructuredBuffer requires aligned stride <=2048 and at most 8MiB");
                spec.kind = spec.stride == 16 && spec.array == 4096 ? ResourceKind::PositionsBuffer : ResourceKind::WritableStructuredBuffer;
            }
            else
            {
                if (!spec.filename.empty() && !spec.data.empty()) Fail(section.source, "Resource filename and data cannot coexist");
                spec.kind = ResourceKind::StructuredBuffer;
            }
        }
        else if (!spec.data.empty())
        {
            if (!spec.filename.empty() || type != "buffer" || spec.array || spec.stride)
                Fail(section.source, "Unsupported inline buffer declaration");
            spec.kind = ResourceKind::InlineBuffer;
        }
        else if (spec.filename.empty())
        {
            if (!keys.empty()) Fail(section.source, "Only empty aliases or explicit supported resource declarations are allowed");
        }
        else
        {
            const auto extension = LowerAscii(PathUtf8(spec.filename.extension()));
            if (type.empty()) type = extension == ".buf" || extension == ".ib" || extension == ".vb" ? "buffer" : "texture2d";
            if (type == "buffer") spec.kind = ResourceKind::FileBuffer;
            else if (type == "texture2d") spec.kind = ResourceKind::FileTexture;
            else Fail(section.source, "Unsupported Resource type: " + type);
            // Resource decoder/format validator is the next preload stage; this
            // stage neither guesses formats nor calls DDS/GPU creation routines.
        }
        if (filename)
        {
            std::error_code error;
            const auto status = std::filesystem::status(spec.filename, error);
            spec.absentFile = status.type() == std::filesystem::file_type::not_found &&
                (!error || error == std::errc::no_such_file_or_directory) &&
                spec.kind == ResourceKind::FileTexture && LowerAscii(PathUtf8(spec.filename.extension())) == ".dds" &&
                !request_.config->host.rootIni.empty() && request_.config->IsSelectedPackage(*origin);
            if (!std::filesystem::is_regular_file(status) && !spec.absentFile)
                Fail(filename->source, "Missing or inaccessible resource file", DiagnosticCode::MissingDependency);
        }
        if (plan_->resources_.size() >= request_.maxResources) Fail(at, "Resource limit exceeded", DiagnosticCode::Limit);
        const Id id = static_cast<Id>(plan_->resources_.size());
        plan_->resources_.push_back(std::move(spec)); resources_.emplace(name, id);
        return id;
    }

    void InitializeScalars(const ConfigSection& section)
    {
        const auto variableCount = plan_->variables_.size();
        const auto expressionCount = plan_->expressions_.size();
        for (const auto& entry : section.entries)
        {
            if (++initializationCommands_ > request_.limits.instructions)
                Fail(entry.source, "Static scalar initialization instruction budget exceeded", DiagnosticCode::Limit);
            const auto raw = LowerAscii(entry.raw);
            if (Starts(entry.key, "local ") && !entry.hasEquals)
                Fail(entry.source, "Static locals require an explicit initializer");
            if (!(Starts(entry.key, "local ") || Variable(entry.key) || Starts(raw, "if ") || Starts(raw, "elif ") ||
                Starts(raw, "else if ") || raw == "else" || raw == "endif"))
                Fail(entry.source, "Static scalar initialization cannot execute phased, resource or device commands");
        }
        std::array<std::vector<Command>, 2> phases;
        Commands(section, ProgramKind::CommandList, phases);
        if (!phases[1].empty()) Fail(section.source, "Static scalar initialization cannot execute POST");
        for (auto index = expressionCount; index < plan_->expressions_.size(); ++index)
            for (const auto& token : plan_->expressions_[index].code)
                if ((ExpressionOperand(token.op) && token.op != ExprOp::Literal && token.op != ExprOp::Variable) ||
                    (token.op == ExprOp::Variable && plan_->variables_[token.index].persistent))
                    Fail(plan_->expressions_[index].source, "Static scalar initialization requires non-persisted variables or constants");
        for (const auto& command : phases[0])
            if (command.op == CommandOp::Assign)
            {
                const auto& variable = plan_->variables_[command.index];
                if (variable.persistent) Fail(command.source, "Static scalar initialization cannot overwrite persisted state");
                const auto& code = plan_->expressions_[command.expressions[0]].code;
                if (variable.local && variable.source.file == command.source.file && variable.source.line == command.source.line &&
                    std::any_of(code.begin(), code.end(), [&](const auto& token) { return token.op == ExprOp::Variable && token.index == command.index; }))
                    Fail(command.source, "Static local initialization cannot depend on a previous invocation");
            }
        for (std::size_t next = 0; next < phases[0].size();)
        {
            const auto& command = phases[0][next++];
            if (command.op == CommandOp::Assign)
                plan_->variables_[command.index].initial = Constant(plan_->expressions_[command.expressions[0]], command.source);
            else if (command.op == CommandOp::Jump || (command.op == CommandOp::BranchFalse &&
                !Constant(plan_->expressions_[command.expressions[0]], command.source))) next = command.index;
            else if (command.op != CommandOp::BranchFalse) Fail(command.source, "Unsupported static scalar instruction");
        }
        plan_->variables_.resize(variableCount);
        plan_->expressions_.resize(expressionCount);
    }

    void InitializeResources(const ConfigEntry& entry)
    {
        if (++commandCount_ > request_.maxCommands || ++initializationCommands_ > request_.limits.instructions)
            Fail(entry.source, "Static resource initialization command budget exceeded", DiagnosticCode::Limit);
        if (!entry.hasEquals) Fail(entry.source, "Static resource initialization requires '='", DiagnosticCode::InvalidSyntax);
        auto value = LowerAscii(Trim(entry.value));
        if (entry.key == "run")
        {
            if (!Starts(value, "commandlist")) Fail(entry.source, "Static initialization run requires a CommandList");
            const auto name = ResolveSection(value, entry.nameSpace, entry.source);
            const auto& section = Section(name, entry.source);
            if (!Starts(LowerAscii(section.name), "commandlist")) Fail(entry.source, "Static initialization requires a CommandList section");
            if (!initializingResourceLists_.insert(name).second)
                Fail(entry.source, "Static initialization run cycle: " + name, DiagnosticCode::Cycle);
            if (initializingResourceLists_.size() > request_.limits.callDepth)
                Fail(entry.source, "Static initialization run depth exceeded", DiagnosticCode::Limit);
            triggerFiles_.insert(LowerAscii(PathUtf8(section.source.file)));
            for (const auto& declaration : section.declarations)
                triggerFiles_.insert(LowerAscii(PathUtf8(declaration.file)));
            if (ApmiHost() && std::any_of(section.entries.begin(), section.entries.end(), [](const ConfigEntry& command) {
                return Starts(command.key, "local ") || Variable(command.key) || Starts(command.key, "if ");
            })) InitializeScalars(section);
            else for (const auto& command : section.entries)
            {
                triggerFiles_.insert(LowerAscii(PathUtf8(command.source.file)));
                InitializeResources(command);
            }
            initializingResourceLists_.erase(name);
            return;
        }
        // No branches, variables, phase prefixes, parameter writes, pipeline
        // operands or GPU copy/create operations are admitted by this subset.
        if (!Starts(entry.key, "resource"))
            Fail(entry.source, "Static initialization supports only resource alias references and nested run");
        const auto destination = TargetOf(entry.key, entry);
        if (destination.kind != TargetKind::Resource || plan_->resources_[destination.index].kind != ResourceKind::Alias)
            Fail(entry.source, "Static initialization destination must be an empty resource alias");
        constexpr std::string_view suffix = " unless_null";
        bool unlessNull = false;
        if (value.size() >= suffix.size() && value.compare(value.size() - suffix.size(), suffix.size(), suffix) == 0)
        {
            unlessNull = true; value = Trim(std::string_view(value).substr(0, value.size() - suffix.size()));
        }
        const bool reference = Starts(value, "ref ");
        if (reference) value = Trim(std::string_view(value).substr(4));
        if (value != "null" && (!reference || !Starts(value, "resource")))
            Fail(entry.source, "Static initialization requires explicit ref Resource or null");
        const auto source = TargetOf(value, entry);
        Id origin = InvalidId;
        if (source.kind == TargetKind::Resource)
        {
            const auto& resource = plan_->resources_[source.index];
            if (resource.kind == ResourceKind::Alias)
            {
                const auto previous = initialResourceOrigins_.find(source.index);
                if (previous != initialResourceOrigins_.end()) origin = previous->second;
            }
            else if (IsBufferCopyDestination(resource.kind))
                Fail(entry.source, "Static initialization cannot reference a buffer copy destination");
            else if (!resource.absentFile)
            {
                if (resource.kind == ResourceKind::PositionsBuffer || resource.kind == ResourceKind::WritableTypedBuffer)
                    Fail(entry.source, "Static initialization cannot reference a writable GPU output");
                origin = source.index;
            }
        }
        else if (source.kind != TargetKind::Null) Fail(entry.source, "Invalid static resource initialization source");
        if (unlessNull && origin == InvalidId) return;
        // Snapshot now: A=ref B followed by B=ref C must not retarget A.
        initialResourceOrigins_[destination.index] = origin;
        plan_->initialResources_.push_back({entry.source, destination.index, origin});
    }

    bool IsMetadata(std::string_view key, ProgramKind kind) const
    {
        if (key == "f6_original_passes" || key == "f6_skinning" || key == "f6_mesh_passes")
            return kind == ProgramKind::TextureOverride && request_.hostApi == HostGraphicsApi::Dx12;
        if (kind == ProgramKind::ShaderRegex) return key == "shader_model" || key == "temps" || key == "filter_index";
        if (kind != ProgramKind::TextureOverride && kind != ProgramKind::ShaderOverride) return false;
        constexpr std::string_view keys[] = {"hash", "match_bind_flags", "match_usage", "match_type", "match_format", "match_first_index", "match_index_count", "match_priority", "filter_index", "allow_duplicate_hash", "override_vertex_count", "override_byte_stride", "uav_byte_stride"};
        return std::find(std::begin(keys), std::end(keys), key) != std::end(keys);
    }
    void Override(const ConfigSection& section, Id program, ProgramKind kind)
    {
        OverrideSpec spec;
        spec.source = section.source; spec.program = program; spec.shader = kind == ProgramKind::ShaderOverride;
        bool texture2D = false;
        std::set<std::string> keys;
        for (const auto& e : section.entries)
        {
            if (!IsMetadata(e.key, kind)) continue;
            if (!e.hasEquals || !keys.insert(e.key).second) Fail(e.source, "Malformed/duplicate identity metadata: " + e.key);
            const auto value = LowerAscii(Trim(e.value));
            if (e.key == "hash")
            {
                const auto expected = spec.shader ? 16u : 8u;
                const auto r = std::from_chars(value.data(), value.data() + value.size(), spec.hash, 16);
                if (value.size() != expected || r.ec != std::errc() || r.ptr != value.data() + value.size())
                    Fail(e.source, "Expected exact upstream " + std::to_string(expected) + "-digit hash");
            }
            else if (e.key == "f6_skinning")
            {
                if (value != "linear_blend") Fail(e.source, "Expected f6_skinning = linear_blend");
                spec.skinnedMesh = true;
            }
            else if (e.key == "f6_original_passes" || e.key == "f6_mesh_passes")
            {
                auto& passes = e.key == "f6_original_passes" ? spec.originalPasses : spec.meshPasses;
                std::string_view remaining(value);
                for (;;)
                {
                    const auto comma = remaining.find(',');
                    const auto pair = Trim(remaining.substr(0, comma));
                    std::uint32_t vertex = 0, pixel = 0;
                    const auto hex = [](const char* begin, std::uint32_t& result) {
                        const auto parsed = std::from_chars(begin, begin + 8, result, 16);
                        return parsed.ec == std::errc{} && parsed.ptr == begin + 8;
                    };
                    if (pair.size() != 17 || pair[8] != ':' || !hex(pair.data(), vertex) || !hex(pair.data() + 9, pixel) ||
                        passes.size() == 16 || std::find(passes.begin(), passes.end(), std::pair{vertex, pixel}) != passes.end())
                        Fail(e.source, "Expected up to 16 unique VS:PS CRC32C pairs (8 hex digits each)");
                    passes.emplace_back(vertex, pixel);
                    if (comma == remaining.npos) break;
                    remaining.remove_prefix(comma + 1);
                }
            }
            else if (e.key == "override_vertex_count" || e.key == "override_byte_stride" || e.key == "uav_byte_stride")
            {
                std::uint32_t n = 0;
                if (spec.shader || !Integer(value, n) || !n) Fail(e.source, "Expected positive TextureOverride buffer creation metadata");
                if (e.key == "override_vertex_count") spec.resize.vertexCount = n;
                else if (e.key == "override_byte_stride") spec.resize.byteStride = n;
                else spec.resize.uavStride = n;
            }
            else if (e.key == "match_first_index" || e.key == "match_index_count")
            {
                if (spec.shader) Fail(e.source, "Shader draw-range metadata is outside this slice");
                auto number = value;
                if (e.key == "match_index_count")
                {
                    // Parse once; draw comparisons remain integer/unsigned even
                    // above float's exact range. Field arithmetic is unsupported.
                    const std::pair<std::string_view, UnsignedComparison> operators[] = {
                        {"<=", UnsignedComparison::LessEqual}, {">=", UnsignedComparison::GreaterEqual},
                        {"=", UnsignedComparison::Equal}, {"!", UnsignedComparison::NotEqual},
                        {"<", UnsignedComparison::Less}, {">", UnsignedComparison::Greater}};
                    for (const auto& [text, op] : operators) if (number.starts_with(text))
                    { spec.indexCountComparison = op; number = Trim(std::string_view(number).substr(text.size())); break; }
                }
                std::uint32_t n;
                if (!Integer(number, n)) Fail(e.source, "Expected unsigned literal draw-range predicate");
                if (e.key == "match_first_index") { spec.hasFirstIndex = true; spec.firstIndex = n; }
                else { spec.hasIndexCount = true; spec.indexCount = n; }
            }
            else if (e.key == "match_bind_flags")
            {
                // Deliberately exact bare flags only. +/- and numeric masks
                // must not silently acquire the semantics of a bare flag.
                if (spec.shader) Fail(e.source, "Shader descriptor metadata unsupported");
                const std::pair<std::string_view, ResourceBind> flags[] = {
                    {"index_buffer", ResourceBind::IndexBuffer}, {"shader_resource", ResourceBind::ShaderResource},
                    {"render_target", ResourceBind::RenderTarget}};
                std::string_view remaining(value);
                while (!remaining.empty())
                {
                    const auto begin = remaining.find_first_not_of(" \t");
                    if (begin == remaining.npos) break;
                    remaining.remove_prefix(begin);
                    const auto end = remaining.find_first_of(" \t");
                    const auto token = remaining.substr(0, end);
                    auto bit = ResourceBind::None;
                    for (const auto& flag : flags) if (token == flag.first) bit = flag.second;
                    if (bit == ResourceBind::None || (spec.bindFlags & bit) != ResourceBind::None)
                        Fail(e.source, "Unsupported/duplicate bare match_bind_flags token");
                    spec.bindFlags = spec.bindFlags | bit;
                    if (end == remaining.npos) break;
                    remaining.remove_prefix(end);
                }
            }
            else if (e.key == "match_usage")
            {
                if (spec.shader) Fail(e.source, "Shader descriptor metadata unsupported");
                if (value == "default") spec.usage = ResourceUsage::Default;
                else if (value == "immutable") spec.usage = ResourceUsage::Immutable;
                else if (value == "dynamic") spec.usage = ResourceUsage::Dynamic;
                else if (value == "staging") spec.usage = ResourceUsage::Staging;
                else Fail(e.source, "Unsupported exact resource match_usage");
            }
            else if (e.key == "match_type")
            {
                if (spec.shader || (value != "buffer" && value != "texture2d"))
                    Fail(e.source, "Only Buffer/Texture2D descriptor rules are supported");
                texture2D = value == "texture2d";
            }
            else if (e.key == "match_format")
            {
                if (spec.shader || value != "r8_typeless") Fail(e.source, "Unsupported exact resource match_format");
                spec.resourceFormat = ResourceFormat::R8Typeless;
            }
            else if (e.key == "match_priority")
            {
                const auto r = std::from_chars(value.data(), value.data() + value.size(), spec.priority);
                if (r.ec != std::errc() || r.ptr != value.data() + value.size()) Fail(e.source, "Invalid match_priority");
            }
            else if (e.key == "allow_duplicate_hash")
            {
                if (!spec.shader) Fail(e.source, "allow_duplicate_hash is ShaderOverride metadata");
                if (value == "overrule" || value == "2") spec.duplicatePolicy = ShaderDuplicatePolicy::Overrule;
                else if (value == "true" || value == "1") spec.duplicatePolicy = ShaderDuplicatePolicy::Cooperative;
                else if (value != "false" && value != "0")
                    Fail(e.source, "allow_duplicate_hash requires true, false or overrule");
            }
            else
            {
                Scope scope(1);
                const Id expression = Expr(value, e, scope, true);
                spec.filterIndex = Constant(plan_->expressions_[expression], e.source);
                spec.hasFilterIndex = true;
            }
        }
        const bool descriptor = keys.count("match_bind_flags") || keys.count("match_usage") || keys.count("match_type") || keys.count("match_format");
        if (spec.skinnedMesh && (!keys.contains("hash") || !spec.hasFirstIndex || !spec.hasIndexCount ||
            spec.indexCountComparison != UnsignedComparison::Equal || !spec.indexCount))
            Fail(section.source, "Skinned mesh requires an IB hash and exact source draw range");
        if (!spec.meshPasses.empty() && !spec.skinnedMesh)
            Fail(section.source, "f6_mesh_passes requires f6_skinning");
        if (!spec.originalPasses.empty() && (keys.size() != 4 || !keys.contains("hash") || !spec.hasFirstIndex ||
            !spec.hasIndexCount || spec.indexCountComparison != UnsignedComparison::Equal || !spec.indexCount || spec.indexCount % 3 ||
            std::uint64_t(spec.firstIndex) + spec.indexCount > UINT32_MAX))
            Fail(section.source, "Original triangle ranges require only hash, exact first/count and f6_original_passes");
        if (keys.count("hash") && descriptor)
            Fail(section.source, "Mixed hash/descriptor rules unsupported; do not silently discard predicates");
        if (!keys.count("hash"))
        {
            if (spec.shader || !keys.count("match_bind_flags"))
                Fail(section.source, "Override requires an upstream hash or supported exact resource descriptor", DiagnosticCode::MissingDependency);
            if (texture2D)
            {
                if (!keys.count("match_format") || spec.bindFlags != (ResourceBind::ShaderResource | ResourceBind::RenderTarget))
                    Fail(section.source, "Texture2D descriptor requires implemented exact format and SRV/RTV flags");
                spec.matchKind = OverrideMatchKind::Texture2DDescriptor;
            }
            else
            {
                if (keys.count("match_format") || spec.bindFlags != ResourceBind::IndexBuffer)
                    Fail(section.source, "Buffer descriptor requires exact INDEX_BUFFER flags without texture format");
                spec.matchKind = OverrideMatchKind::BufferDescriptor;
            }
        }
        if (spec.resize.vertexCount || spec.resize.byteStride || spec.resize.uavStride)
        {
            const auto bytes = std::uint64_t(spec.resize.vertexCount) * spec.resize.byteStride;
            if (spec.matchKind != OverrideMatchKind::Hash || !spec.resize.vertexCount || !spec.resize.byteStride || bytes > UINT32_MAX || (bytes % 4) ||
                spec.hasFirstIndex || spec.hasIndexCount || (spec.resize.uavStride && bytes % spec.resize.uavStride))
                Fail(section.source, "Unsupported buffer creation size/stride or draw-dependent resize");
            spec.resize.hash = static_cast<std::uint32_t>(spec.hash); spec.resize.byteWidth = static_cast<std::uint32_t>(bytes);
        }
        plan_->overrides_.push_back(spec);
    }

    static std::string RegexName(const ConfigSection& section)
    {
        // Split the local spelling, not canonical namespace/path dots.
        return SectionName(std::string_view(section.name).substr(0, section.name.find('.')), section.nameSpace);
    }
    void ShaderRegex(const ConfigSection& section, Id program)
    {
        ShaderRegexGroup group;
        group.source = section.source; group.name = section.canonicalName; group.program = program;
        const auto found = regexSections_.find(group.name);
        if (found == regexSections_.end()) Fail(section.source, "Missing coherent ShaderRegex group", DiagnosticCode::MissingDependency);
        const ConfigSection* pattern = nullptr;
        const ConfigSection* replacement = nullptr;
        for (const auto* member : found->second)
        {
            group.sections.push_back({member->source, member->canonicalName, member->entries});
            if (member == &section) continue;
            const auto local = LowerAscii(member->name);
            const auto suffix = local.substr(local.find('.') + 1);
            if (suffix == "pattern") pattern = member;
            else if (suffix == "pattern.replace") replacement = member;
            else if (suffix == "insertdeclarations")
                for (const auto& entry : member->entries)
                {
                    // Validate the COMPLETE group below. A declaration alone
                    // cannot opt into Outline resources or a new output ABI.
                    group.declarations.push_back(entry.raw);
                }
            else Fail(member->source, "Unsupported ShaderRegex member: " + member->name);
        }
        if (replacement && !pattern) Fail(replacement->source, "ShaderRegex replacement requires its real Pattern", DiagnosticCode::MissingDependency);
        if (pattern)
        {
            ShaderRegexPattern rule; rule.source = pattern->source;
            for (const auto& entry : pattern->entries) rule.pattern += entry.raw;
            if (rule.pattern.empty() || rule.pattern.size() > 262144)
                Fail(pattern->source, "Empty or oversized ShaderRegex Pattern", DiagnosticCode::Limit);
            if (replacement)
            {
                rule.replace = true; rule.replacementSource = replacement->source;
                for (const auto& entry : replacement->entries) rule.replacement += entry.raw;
                if (rule.replacement.size() > 262144) Fail(replacement->source, "ShaderRegex replacement exceeds text bound", DiagnosticCode::Limit);
            }
            group.patterns.push_back(std::move(rule));
        }
        std::set<std::string> metadata;
        for (const auto& entry : section.entries)
            if (entry.key == "temps" || entry.key == "filter_index")
            {
                if (!entry.hasEquals || !metadata.insert(entry.key).second)
                    Fail(entry.source, "Malformed/duplicate ShaderRegex metadata", DiagnosticCode::InvalidSyntax);
                if (entry.key == "filter_index")
                {
                    const auto text = Trim(entry.value);
                    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), group.filterIndex);
                    if (parsed.ec != std::errc() || parsed.ptr != text.data() + text.size() || !std::isfinite(group.filterIndex))
                        Fail(entry.source, "ShaderRegex filter_index must be a finite float literal", DiagnosticCode::InvalidSyntax);
                    group.hasFilterIndex = true;
                }
                else
                {
                    std::set<std::string> names; std::string token;
                    const auto take = [&] {
                        if (token.empty()) return;
                        if (token.size() > 32 || !((token[0] >= 'A' && token[0] <= 'Z') || (token[0] >= 'a' && token[0] <= 'z') || token[0] == '_') ||
                            token.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") != token.npos)
                            Fail(entry.source, "Invalid named shader temporary", DiagnosticCode::InvalidSyntax);
                        names.insert(std::exchange(token, std::string{}));
                    };
                    for (char ch : entry.value) { if (ch == ' ' || ch == '\t') take(); else token += ch; }
                    take();
                    if (names.size() > 64) Fail(entry.source, "Named shader temporary bound exceeded", DiagnosticCode::Limit);
                    group.temps.assign(names.begin(), names.end());
                }
            }
        bool declared = false;
        for (const auto& entry : section.entries) if (entry.key == "shader_model")
        {
            if (declared || !entry.hasEquals)
                Fail(entry.source, "Duplicate/malformed ShaderRegex shader_model", DiagnosticCode::InvalidSyntax);
            declared = true;
            const auto text = LowerAscii(Trim(entry.value));
            constexpr std::pair<std::string_view, ShaderModel> models[] = {
                {"vs_4_0", ShaderModel::VS40}, {"vs_4_1", ShaderModel::VS41},
                {"vs_5_0", ShaderModel::VS50}, {"vs_5_1", ShaderModel::VS51},
                {"ps_4_0", ShaderModel::PS40}, {"ps_4_1", ShaderModel::PS41},
                {"ps_5_0", ShaderModel::PS50}, {"ps_5_1", ShaderModel::PS51}};
            std::size_t at = 0;
            while (at < text.size())
            {
                const auto end = text.find_first_of(" \t", at);
                const auto token = std::string_view(text).substr(at, end == text.npos ? text.size() - at : end - at);
                const auto model = std::find_if(std::begin(models), std::end(models), [&](const auto& value) { return value.first == token; });
                if (model == std::end(models))
                    Fail(entry.source, "Unsupported exact ShaderRegex shader_model: " + std::string(token) +
                         "; only reflected VS/PS 4_0, 4_1, 5_0 and 5_1 are implemented");
                if (std::find(group.models.begin(), group.models.end(), model->second) == group.models.end())
                    group.models.push_back(model->second);
                at = end == text.npos ? text.size() : text.find_first_not_of(" \t", end);
                if (at == text.npos) break;
            }
            if (group.models.empty()) Fail(entry.source, "ShaderRegex requires a nonempty exact shader_model set");
        }
        if (!declared) Fail(section.source, "ShaderRegex is missing shader_model", DiagnosticCode::MissingDependency);
        constexpr std::string_view coverageDeclaration = "dcl_resource_texture2d(float,float,float,float)t";
        if (group.declarations.size() == 1 && pattern && replacement && !group.temps.empty() &&
            std::all_of(group.models.begin(), group.models.end(), [](ShaderModel model) { return model == ShaderModel::PS40 || model == ShaderModel::PS50; }))
        {
            const auto text = outline::CompactDeclaration(group.declarations.front());
            Id slot;
            if (Starts(text, coverageDeclaration) && Integer(std::string_view(text).substr(coverageDeclaration.size()), slot) &&
                slot < 128 && slot != IniParameterRegister) group.coverageTexture = slot;
        }
        group.cameraFade = SelectedApmiSource(section.source) && section.entries.size() == 1 &&
            std::all_of(group.sections.begin(), group.sections.end(), [&](const auto& member) {
                return member.source.file == section.source.file;
            }) && cameraFade::ExactPattern(group);
        if (group.RequiresBytecode() && !group.cameraFade && group.coverageTexture == InvalidId && (group.models.size() != 1 ||
            (group.models.front() != ShaderModel::PS50 && group.models.front() != ShaderModel::VS50)))
            Fail(section.source, "Bytecode consumers require exact ps_5_0 or typed vs_5_0; other models retain model-only support");
        const bool exactOutline = outline::ExactTemplate(group);
        const bool vertexStage = group.models.size() == 1 && group.models.front() == ShaderModel::VS50;
        for (const auto& member : group.sections)
            if (LowerAscii(member.name).ends_with(".insertdeclarations"))
                for (const auto& declaration : member.lines)
                {
                    const auto compact = outline::CompactDeclaration(declaration.raw);
                    if (vertexStage ? !vertex::Declaration(compact) :
                        (group.coverageTexture == InvalidId && !exactOutline && !diffuse::ExactTemplate(group) && compact !=
                            "dcl_resource_texture1d(float,float,float,float)t120"))
                        Fail(declaration.source, vertexStage ?
                            "Typed VS insertion supports only Texture1D<float4> t120 and exact immediate CB8[7]/CB12[10]/CB13[10]" :
                            "New shader resources/outputs require the complete exact local Outline or Diffuse template");
                }
        if ((!group.temps.empty() || !group.declarations.empty()) && group.patterns.empty())
            Fail(section.source, "Temporary/declaration insertion requires an actual Pattern in this bounded consumer slice");
        if (!group.cameraFade && (!group.declarations.empty() || std::any_of(group.patterns.begin(), group.patterns.end(), [](const auto& p) { return p.replace; })))
            plan_->touches_.iniParameters = true;
        plan_->shaderRegex_.push_back(std::move(group));
    }

    struct Flow
    {
        std::array<Id, 2> begin{};
        std::array<Id, 2> branch{InvalidId, InvalidId};
        std::array<std::vector<Id>, 2> ends;
        bool hasElse = false;
    };
    void Emit(std::array<std::vector<Command>, 2>& lists, Command command, int phase)
    {
        for (int p = 0; p != 2; ++p)
            if (phase == -1 || phase == p)
            {
                if (++commandCount_ > request_.maxCommands) Fail(command.source, "Command budget exceeded", DiagnosticCode::Limit);
                lists[p].push_back(command);
            }
    }
    void Commands(const ConfigSection& section, ProgramKind kind, std::array<std::vector<Command>, 2>& lists)
    {
        Scope scope(1);
        std::vector<Flow> flow;
        for (const auto& e : section.entries)
        {
            if (IsMetadata(e.key, kind) || (kind == ProgramKind::RasterCustom && (e.key == "cull" || e.key == "front"))) continue;
            auto key = e.key;
            const auto value = LowerAscii(Trim(e.value));
            const auto raw = LowerAscii(e.raw);
            int phase = 0;
            bool explicitPhase = false;
            if (Starts(key, "post ")) { key.erase(0, 5); phase = 1; explicitPhase = true; }
            else if (Starts(key, "pre ")) { key.erase(0, 4); explicitPhase = true; }
            const bool isIf = Starts(raw, "if ");
            const bool isElif = Starts(raw, "elif ") || Starts(raw, "else if ");
            const bool isElse = raw == "else", isEnd = raw == "endif";
            // Raw flow syntax contains equality operators; the INI delimiter
            // splitter must not turn `if $vs == 12345564` into an assignment.
            if (isIf || isElif || isElse || isEnd)
            {
                if (isIf)
                {
                    const Id expression = Expr(Trim(std::string_view(raw).substr(3)), e, scope);
                    Flow f;
                    for (int p = 0; p != 2; ++p)
                    {
                        f.begin[p] = f.branch[p] = static_cast<Id>(lists[p].size());
                        Command branch; branch.source = e.source; branch.op = CommandOp::BranchFalse; branch.expressions[0] = expression;
                        Emit(lists, branch, p);
                    }
                    flow.push_back(std::move(f)); scope.emplace_back();
                    if (flow.size() > request_.limits.callDepth) Fail(e.source, "Flow nesting limit exceeded", DiagnosticCode::Limit);
                }
                else
                {
                    if (flow.empty()) Fail(e.source, "Unpaired flow-control directive", DiagnosticCode::InvalidSyntax);
                    auto& f = flow.back();
                    if ((isElif || isElse) && f.hasElse) Fail(e.source, "Flow branch after else", DiagnosticCode::InvalidSyntax);
                    scope.pop_back();
                    if (isEnd)
                    {
                        for (int p = 0; p != 2; ++p)
                        {
                            const Id end = static_cast<Id>(lists[p].size());
                            // A phase with no commands in any branch must not
                            // query live draw state merely to skip empty arms.
                            if (std::all_of(lists[p].begin() + f.begin[p], lists[p].end(), [](const Command& c) {
                                return c.op == CommandOp::BranchFalse || c.op == CommandOp::Jump;
                            }))
                            {
                                commandCount_ -= end - f.begin[p];
                                lists[p].resize(f.begin[p]);
                                continue;
                            }
                            if (f.branch[p] != InvalidId) lists[p][f.branch[p]].index = end;
                            for (const auto jump : f.ends[p]) lists[p][jump].index = end;
                        }
                        flow.pop_back();
                    }
                    else
                    {
                        Id expression = InvalidId;
                        if (isElif) expression = Expr(Trim(std::string_view(raw).substr(Starts(raw, "elif ") ? 5 : 8)), e, scope);
                        for (int p = 0; p != 2; ++p)
                        {
                            f.ends[p].push_back(static_cast<Id>(lists[p].size()));
                            Command jump; jump.source = e.source; jump.op = CommandOp::Jump; Emit(lists, jump, p);
                            lists[p][f.branch[p]].index = static_cast<Id>(lists[p].size());
                            if (isElif)
                            {
                                f.branch[p] = static_cast<Id>(lists[p].size());
                                Command branch; branch.source = e.source; branch.op = CommandOp::BranchFalse;
                                branch.expressions[0] = expression; Emit(lists, branch, p);
                            }
                            else f.branch[p] = InvalidId;
                        }
                        f.hasElse = isElse; scope.emplace_back();
                    }
                }
                continue;
            }
            if ((kind == ProgramKind::TextureOverride || kind == ProgramKind::ShaderOverride) && Starts(key, "match_"))
                Fail(e.source, "Unsupported override predicate: " + key);
            Command command; command.source = e.source;
            if (SelectedApmiSource(e.source) && Starts(key, "resource") && value == "copy vs-cb2")
            {
                const auto index = static_cast<std::size_t>(&e - section.entries.data());
                if (phase != 0 || index + 2 >= section.entries.size()) Fail(e.source, "APMI material capture needs paired PRE owner references");
                const auto& view = section.entries[index + 1];
                const auto& object = section.entries[index + 2];
                MaterialEquals(view, view.key, "ref vs-cb0");
                MaterialEquals(object, object.key, "ref vs-cb1");
                command.op = CommandOp::ApmiMaterialCapture;
                command.index = MaterialSnapshot(e, key, view.key, object.key);
                Emit(lists, command, 0);
                continue;
            }
            if (Starts(key, "local "))
            {
                const auto name = Trim(std::string_view(key).substr(6));
                if (!Variable(name) || name.find('\\') != name.npos) Fail(e.source, "Invalid lexical local name");
                if (name.find_first_of(".-") != name.npos) Fail(e.source, "Local names must be plain identifiers");
                for (const auto& level : scope) if (level.count(name)) Fail(e.source, "Local redeclares a visible local: " + name);
                if (plan_->variables_.size() >= request_.maxVariables) Fail(e.source, "Variable limit exceeded", DiagnosticCode::Limit);
                const Id id = static_cast<Id>(plan_->variables_.size());
                plan_->variables_.push_back({e.source, section.canonicalName + ":" + name, 0, false, true});
                scope.back().emplace(name, id);
                if (!e.hasEquals) continue;
                command.op = CommandOp::Assign; command.index = id; command.expressions[0] = Expr(e.value, e, scope);
            }
            else if (!key.empty() && key.front() == '$')
            {
                if (!Variable(key)) Fail(e.source, "Unsupported variable assignment target: " + key);
                command.op = CommandOp::Assign; command.index = WritableVariable(key, e, scope); command.expressions[0] = Expr(e.value, e, scope);
            }
            else if (Parameter(key, command.index))
            {
                command.op = CommandOp::SetParameter; command.expressions[0] = Expr(e.value, e, scope);
                plan_->touches_.iniParameters = true;
            }
            else if (key == "store")
            {
                // Narrow native scalar store. All required branches compile;
                // this is neither an alias nor a general GPU readback command.
                const auto first = value.find(','), second = first == value.npos ? value.npos : value.find(',', first + 1);
                if (first == value.npos || second == value.npos || value.find(',', second + 1) != value.npos)
                    Fail(e.source, "store requires exactly $variable, ps-cbN, float-index");
                const auto variable = Trim(std::string_view(value).substr(0, first));
                const auto target = Trim(std::string_view(value).substr(first + 1, second - first - 1));
                const auto scalar = Trim(std::string_view(value).substr(second + 1));
                if (Starts(target, "resource"))
                {
                    if (!Variable(variable) || !Integer(scalar, command.constantFloat)) Fail(e.source, "Invalid private buffer scalar store");
                    command.sourceTarget = TargetOf(target, e);
                    const auto& resource = plan_->resources_[command.sourceTarget.index];
                    if ((resource.kind != ResourceKind::WritableStructuredBuffer && resource.kind != ResourceKind::PositionsBuffer) ||
                        std::uint64_t(command.constantFloat) * 4 + 4 > std::uint64_t(resource.stride) * resource.array)
                        Fail(e.source, "store requires a declared writable structured buffer and an in-range float scalar index");
                    command.op = CommandOp::StoreBuffer; command.index = WritableVariable(variable, e, scope);
                    Emit(lists, command, phase); continue;
                }
                if (!Variable(variable) || !Starts(target, "ps-cb") ||
                    !Integer(std::string_view(target).substr(5), command.constantSlot) ||
                    command.constantSlot >= ConstantBufferSlots ||
                    !Integer(scalar, command.constantFloat) || command.constantFloat >= 16384)
                    Fail(e.source, "store requires a declared variable, PS CB slot 0..13 and float index 0..16383");
                command.op = CommandOp::StorePixelConstant; command.index = WritableVariable(variable, e, scope);
            }
            else if (key == "f6_compute_dispatch" && kind == ProgramKind::Compute)
            {
                const auto comma = value.find(',');
                if (comma == value.npos || !Integer(value.substr(0, comma), command.index) || command.index >= plan_->computes_.size())
                    Fail(e.source, "Invalid compiled compute descriptor");
                command.op = CommandOp::Compute;
                std::size_t begin = comma + 1;
                for (unsigned n=0; n<3; ++n)
                {
                    const auto end=value.find(',',begin);
                    if ((n<2 && end==value.npos) || (n==2 && end!=value.npos)) Fail(e.source,"Dispatch requires exactly three dimensions");
                    command.expressions[n]=Expr(Trim(std::string_view(value).substr(begin,end==value.npos ? value.size()-begin : end-begin)),e,scope);
                    begin=end+1;
                }
            }
            else if (key == "run")
            {
                const bool custom = Starts(value, "customshader");
                const bool unbind = value == "builtincommandlistunbindallrendertargets";
                if (!custom && !unbind && !Starts(value, "commandlist")) Fail(e.source, "Unsupported explicit run target: " + value);
                command.op = CommandOp::Run; command.together = explicitPhase;
                command.index = ProgramOf(unbind ? value : ResolveSection(value, e.nameSpace, e.source), e.source);
                if (plan_->programs_[command.index].kind == ProgramKind::ApmiMaterialHelper)
                    Fail(e.source, "APMI material compute helper requires its complete save, draw and restore scope");
                // Fixed ParseRunShader defaults to PRE; unlike CommandList it
                // executes its own PRE+POST once, not again at native POST.
                if (!explicitPhase && !custom) phase = -1;
            }
            else if (key == "checktextureoverride")
            {
                command.op = CommandOp::Check; command.together = explicitPhase;
                command.sourceTarget = TargetOf(value, e);
                if (command.sourceTarget.kind == TargetKind::Null) Fail(e.source, "Cannot check null target");
                if (IsComputeBinding(command.sourceTarget)) Touch(command.sourceTarget);
                if (!explicitPhase) phase = -1;
            }
            else if (Starts(key, "vs-cb"))
            {
                // Real Offset cleanup is a null setter, not a resource filter,
                // alias, CPU store or authorization to bind arbitrary buffers.
                if (!Integer(std::string_view(key).substr(5), command.index) ||
                    command.index >= ConstantBufferSlots || value != "null")
                    Fail(e.source, "VS constant-buffer cleanup requires an exact slot and bare null");
                command.op = CommandOp::UnbindVertexConstant;
                plan_->touches_.vertexConstantNulls |= std::uint32_t{1} << command.index;
            }
            else if (key == "mouse_draw" && (kind == ProgramKind::SoftwareMouse || kind == ProgramKind::SoftwareMouseBW))
            {
                command.op = CommandOp::MouseDraw;
                command.index = kind == ProgramKind::SoftwareMouse ? 1u : 2u;
            }
            else if (key == "handling")
            {
                if (value != "skip" || phase == 1) Fail(e.source, "Only PRE handling=skip is supported");
                command.op = CommandOp::Skip;
            }
            else if (key == "clear")
            {
                command.op = CommandOp::ClearTarget;
                command.sourceTarget = TargetOf(value, e);
                if (command.sourceTarget.kind != TargetKind::Resource)
                    Fail(e.source, "Bare clear requires a private resource");
                const auto resourceKind = plan_->resources_[command.sourceTarget.index].kind;
                if (resourceKind == ResourceKind::WritableStructuredBuffer || resourceKind == ResourceKind::PositionsBuffer)
                    command.op = CommandOp::ClearBuffer;
                else if (resourceKind != ResourceKind::Alias)
                    Fail(e.source, "Bare clear requires a private copy_desc alias or writable structured buffer");
                plan_->touches_.clearTargets = true;
            }
            else if (key == "draw" && value == "from_caller")
            {
                command.op = CommandOp::DrawFromCaller;
            }
            else if ((key == "drawindexed" || key == "drawindexedinstanced") && value == "auto")
            {
                command.op = key == "drawindexed" ? CommandOp::DrawIndexedAuto : CommandOp::DrawIndexedInstancedAuto;
            }
            else if (key == "drawindexed" || key == "draw" || key == "drawindexedinstanced")
            {
                const unsigned arguments = key == "draw" ? 2u : key == "drawindexedinstanced" ? 5u : 3u;
                command.op = key == "draw" ? CommandOp::Draw : key == "drawindexedinstanced" ? CommandOp::DrawIndexedInstanced : CommandOp::DrawIndexed;
                std::size_t begin = 0;
                for (unsigned i = 0; i < arguments; ++i)
                {
                    const auto comma = value.find(',', begin);
                    if ((i + 1 != arguments && comma == value.npos) || (i + 1 == arguments && comma != value.npos))
                        Fail(e.source, arguments == 2 ? "draw requires exactly vertexCount, firstVertex" :
                            "indexed draw requires exactly count, [instances,] firstIndex, baseVertex [,firstInstance]");
                    command.expressions[i] = Expr(Trim(std::string_view(value).substr(begin, comma == value.npos ? value.size() - begin : comma - begin)), e, scope);
                    begin = comma == value.npos ? value.size() : comma + 1;
                }
            }
            else if (key == "o0" && (value == "set_viewport bb" || value == "set_viewport no_view_cache bb"))
            {
                // A real native swapchain operand, not a fabricated resource ID.
                // The dedicated Present packet proves the owning RTV/viewport.
                command.op = CommandOp::BackbufferViewport;
                command.destination = {TargetKind::RenderTarget, 0};
                plan_->touches_.backbufferViewport = plan_->touches_.outputSetters = true;
            }
            else
            {
                command.op = CommandOp::Reference;
                command.destination = TargetOf(key, e);
                if (command.destination.kind == TargetKind::Null) Fail(e.source, "Cannot assign to null");
                auto source = value;
                bool reference = false, copy = false, description = false;
                if (Starts(source, "ref ")) { reference = true; source = Trim(std::string_view(source).substr(4)); }
                else if (Starts(source, "reference ")) { reference = true; source = Trim(std::string_view(source).substr(10)); }
                else if (Starts(source, "copy ")) { copy = true; source = Trim(std::string_view(source).substr(5)); }
                else if (Starts(source, "copy_desc ")) { description = true; source = Trim(std::string_view(source).substr(10)); }
                constexpr std::string_view suffix = " unless_null";
                if (source.size() >= suffix.size() && source.compare(source.size() - suffix.size(), suffix.size(), suffix) == 0)
                {
                    command.unlessNull = true; source = Trim(std::string_view(source).substr(0, source.size() - suffix.size()));
                }
                if (const auto constant = RasterConstantOf(source); IsRasterConstant(constant))
                {
                    if (!e.hasEquals || !reference || command.unlessNull || !SelectedApmiSource(e.source))
                        Fail(e.source, "Raster constant buffers support only explicit APMI identity references; content copy/binding is unsupported");
                    RequireConstantIdentityAlias(command.destination, e.source);
                    command.op = CommandOp::ReferenceConstantIdentity;
                    command.sourceTarget = constant;
                    Emit(lists, std::move(command), phase);
                    continue;
                }
                command.sourceTarget = TargetOf(source, e);
                const auto* copyDestination = command.destination.kind == TargetKind::Resource ?
                    &plan_->resources_[command.destination.index] : nullptr;
                if (copy)
                {
                    if (copyDestination && IsBufferCopyDestination(copyDestination->kind))
                    {
                        const auto operand = command.sourceTarget;
                        const auto* resource = operand.kind == TargetKind::Resource ? &plan_->resources_[operand.index] : nullptr;
                        const bool rawDestination = copyDestination->kind == ResourceKind::RawCopyBuffer;
                        const bool typedVertexData = resource && resource->kind == ResourceKind::WritableTypedBuffer && resource->format == "r32_float" &&
                            (std::uint64_t(resource->stride) * resource->array) % ApmiVertexStride == 0;
                        if (command.unlessNull || (rawDestination ? (operand.kind != TargetKind::ComputeTexture || (operand.index != 0 && operand.index != 2)) :
                            (!resource || resource == copyDestination || !(typedVertexData || resource->kind == ResourceKind::VertexCopyBuffer))))
                            Fail(e.source, "Copy requires cs-t0/cs-t2 to raw storage, or integral 40-byte vertex records to private vertex storage");
                        command.op = CommandOp::CopyBuffer;
                    }
                    else
                    {
                        if (command.sourceTarget.kind != TargetKind::DepthTarget || !copyDestination || copyDestination->kind != ResourceKind::Alias)
                            Fail(e.source, "Only explicit copy oD to an alias is supported for textures");
                        command.op = CommandOp::CopyDepth;
                        plan_->touches_.depthCopy = true;
                    }
                }
                else
                {
                    if (copyDestination && IsBufferCopyDestination(copyDestination->kind))
                        Fail(e.source, "Buffer copy destinations can only be written by explicit copy");
                    if (command.sourceTarget.kind == TargetKind::Resource)
                    {
                        const auto sourceKind = plan_->resources_[command.sourceTarget.index].kind;
                        if ((sourceKind == ResourceKind::RawCopyBuffer &&
                             (command.destination.kind != TargetKind::ComputeTexture || (command.destination.index != 10 && command.destination.index != 11))) ||
                            (sourceKind == ResourceKind::VertexCopyBuffer &&
                             (command.destination.kind != TargetKind::VertexBuffer || (command.destination.index != 0 && command.destination.index != 3))))
                            Fail(e.source, "Copy-backed buffers require an exact compute SRV or IA consumer");
                    }
                }
                if (description)
                {
                    if ((command.sourceTarget.kind != TargetKind::RenderTarget && command.sourceTarget.kind != TargetKind::DepthTarget) ||
                        command.destination.kind != TargetKind::Resource ||
                        plan_->resources_[command.destination.index].kind != ResourceKind::Alias)
                        Fail(e.source, "copy_desc requires an actual OM output and an empty declared alias");
                    auto& resource = plan_->resources_[command.destination.index];
                    if (resource.outputSlot == InvalidId)
                    {
                        if (plan_->outputAliasCount_ == OutputAliasCapacity)
                            Fail(e.source, "Private output alias capacity exceeded", DiagnosticCode::Limit);
                        resource.outputSlot = plan_->outputAliasCount_++;
                    }
                    command.op = CommandOp::CopyDescription; plan_->touches_.outputDescription = true;
                }
                if (command.sourceTarget.kind != TargetKind::Null && !reference && !copy && !description &&
                    (command.destination.kind == TargetKind::Resource ||
                     (command.sourceTarget.kind != TargetKind::Resource && command.sourceTarget.kind != command.destination.kind)))
                    Fail(e.source, "Implicit/full GPU copy is unsupported; explicit ref is required for alias destinations");
                const bool outputSource = command.sourceTarget.kind == TargetKind::RenderTarget || command.sourceTarget.kind == TargetKind::DepthTarget;
                const bool outputDestination = command.destination.kind == TargetKind::RenderTarget || command.destination.kind == TargetKind::DepthTarget;
                if (outputDestination)
                {
                    if ((command.sourceTarget.kind != TargetKind::Null &&
                         (!reference || command.sourceTarget.kind != TargetKind::Resource ||
                          plan_->resources_[command.sourceTarget.index].kind != ResourceKind::Alias)) || copy || description)
                        Fail(e.source, "OM setter requires null or explicit ref from an owning alias");
                    plan_->touches_.outputSetters = true;
                }
                if (outputSource && !copy && !description)
                {
                    if (!reference || command.destination.kind != TargetKind::Resource ||
                        plan_->resources_[command.destination.index].kind != ResourceKind::Alias)
                        Fail(e.source, "OM reference requires an explicit owning alias destination");
                    plan_->touches_.outputReferences = true;
                }
                Touch(command.destination);
                if (IsComputeBinding(command.sourceTarget)) Touch(command.sourceTarget);
            }
            if (!e.hasEquals) Fail(e.source, "Command requires '='", DiagnosticCode::InvalidSyntax);
            Emit(lists, std::move(command), phase);
        }
        if (!flow.empty()) Fail(section.source, "Missing endif", DiagnosticCode::InvalidSyntax);
    }

    std::filesystem::path StagePath(const ConfigEntry& entry)
    {
        auto filename = Trim(entry.value);
        if (filename.size() >= 2 && filename.front() == '"' && filename.back() == '"') filename = filename.substr(1, filename.size() - 2);
        std::replace(filename.begin(), filename.end(), '\\', '/');
        const auto path = AssetPath(entry.source, filename);
        const auto* root = request_.config->RootFor(entry.source.file);
        if (!root || root->empty()) Fail(entry.source, "Shader source has no package authority");
        auto part = path.begin();
        for (const auto& directory : *root)
        {
            if (part == path.end() || LowerAscii(PathUtf8(directory)) != LowerAscii(PathUtf8(*part)))
                Fail(entry.source, "Shader source escapes its declaring package root");
            ++part;
        }
        if (part == path.end() || !std::filesystem::is_regular_file(path))
            Fail(entry.source, "Missing shader source", DiagnosticCode::MissingDependency);
        return path;
    }

    std::string MaterialValue(const ConfigEntry& entry, std::string_view key)
    {
        if (!entry.hasEquals || entry.key != key || !SelectedApmiSource(entry.source))
            Fail(entry.source, "Unexpected command in the APMI material sequence: " + entry.raw);
        return LowerAscii(Trim(entry.value));
    }

    void MaterialEquals(const ConfigEntry& entry, std::string_view key, std::string_view value)
    {
        if (MaterialValue(entry, key) != value) Fail(entry.source, "Unexpected operand in the APMI material sequence: " + entry.raw);
    }

    void MaterialFlow(const ConfigEntry& entry, std::string_view line)
    {
        if (!SelectedApmiSource(entry.source) || LowerAscii(Trim(entry.raw)) != line)
            Fail(entry.source, "Unexpected branch in the APMI material sequence: " + entry.raw);
    }

    const ConfigSection& MaterialSection(const ConfigEntry& at, std::string_view name, bool resource = false)
    {
        if (name.empty() || (resource ? !Starts(name, "resource") : !Starts(name, "commandlist") && !Starts(name, "customshader")))
            Fail(at.source, "APMI material requires a private declared section");
        const auto& section = Section(ResolveSection(name, at.nameSpace, at.source), at.source);
        if (!SelectedApmiSource(section.source) || section.source.file != at.source.file || section.declarations.size() != 1)
            Fail(section.source, "APMI material sections must belong to the same selected INI");
        return section;
    }

    std::string MaterialRef(const ConfigEntry& entry, std::string_view key)
    {
        const auto value = MaterialValue(entry, key);
        if (!Starts(value, "ref resource")) Fail(entry.source, "APMI material requires an explicit ref to a declared resource");
        return value.substr(4);
    }

    std::string MaterialSaved(const ConfigEntry& entry, std::string_view slot)
    {
        MaterialEquals(entry, entry.key, "ref " + std::string(slot));
        const auto& section = MaterialSection(entry, entry.key, true);
        if (!section.entries.empty()) Fail(section.source, "APMI material save requires an empty resource alias");
        return entry.key;
    }

    Id MaterialSnapshot(const ConfigEntry& at, std::string_view name, std::string_view view, std::string_view object)
    {
        const auto& body = MaterialSection(at, name, true);
        const auto& viewOwner = MaterialSection(at, view, true);
        const auto& objectOwner = MaterialSection(at, object, true);
        if (body.entries.size() != 2 || !viewOwner.entries.empty() || !objectOwner.entries.empty() || &viewOwner == &objectOwner)
            Fail(body.source, "APMI body snapshot needs private constant storage and distinct owner aliases");
        MaterialEquals(body.entries[0], "type", "buffer");
        MaterialEquals(body.entries[1], "bind_flags", "constant_buffer");
        const auto [found, inserted] = apmiSnapshots_.emplace(body.canonicalName, static_cast<Id>(plan_->apmiMaterialSnapshots_.size()));
        if (inserted) plan_->apmiMaterialSnapshots_.push_back({body.source, viewOwner.canonicalName, objectOwner.canonicalName});
        const auto& spec = plan_->apmiMaterialSnapshots_[found->second];
        if (spec.viewOwner != viewOwner.canonicalName || spec.objectOwner != objectOwner.canonicalName)
            Fail(at.source, "APMI body snapshot writer and reader disagree about their owners");
        plan_->touches_.apmiMaterial = true;
        return found->second;
    }

    struct MaterialComputeShape { std::filesystem::path stage; std::string input, output; };
    MaterialComputeShape MaterialCompute(const ConfigSection& section)
    {
        const auto& entries = section.entries;
        const bool stocking = entries.size() == 9;
        if (entries.size() != 6 && !stocking) Fail(section.source, "Unsupported APMI material compute sequence");
        MaterialValue(entries[0], "cs");
        MaterialComputeShape result{StagePath(entries[0])};
        const auto uav = MaterialSaved(entries[stocking ? 2 : 1], "cs-u0");
        if (stocking)
        {
            const auto cb = MaterialSaved(entries[1], "cs-cb0");
            result.input = MaterialRef(entries[3], "cs-cb0");
            MaterialEquals(entries[7], "cs-cb0", "ref " + cb);
        }
        const auto& assign = entries[stocking ? 4 : 2];
        const auto work = MaterialValue(assign, "cs-u0");
        const auto& storage = MaterialSection(assign, work, true);
        if (storage.entries.size() != 4) Fail(storage.source, "APMI material work requires 89 uint4 UAV rows");
        MaterialEquals(storage.entries[0], "type", "rwbuffer");
        MaterialEquals(storage.entries[1], "format", "r32g32b32a32_uint");
        MaterialEquals(storage.entries[2], "array", "89");
        MaterialEquals(storage.entries[3], "bind_flags", "unordered_access");
        MaterialEquals(entries[stocking ? 5 : 3], "dispatch", "2, 1, 1");
        MaterialEquals(entries[stocking ? 6 : 4], "cs-u0", "ref " + uav);
        MaterialEquals(entries.back(), entries.back().key, "copy " + work);
        result.output = entries.back().key;
        const auto& destination = MaterialSection(entries.back(), result.output, true);
        if (destination.entries.size() != 2) Fail(destination.source, "APMI material output requires pure constant storage");
        MaterialEquals(destination.entries[0], "type", "buffer");
        MaterialEquals(destination.entries[1], "bind_flags", "constant_buffer");
        return result;
    }

    void ApmiBodyMaterial(const ConfigSection& section, std::array<std::vector<Command>, 2>& lists)
    {
        const auto& e = section.entries;
        if (e.size() != 13) Fail(section.source, "Unsupported APMI scene material sequence");
        MaterialValue(e[0], "ps");
        const auto saved0 = MaterialSaved(e[1], "cs-cb0"), saved1 = MaterialSaved(e[2], "cs-cb1");
        MaterialEquals(e[3], "cs-cb0", "ref vs-cb2");
        const auto body = MaterialRef(e[5], "cs-cb1");
        const auto guard = LowerAscii(Trim(e[4].raw));
        const auto prefix = "if @" + body + " != 0 && @";
        constexpr std::string_view objectCheck = " == @vs-cb1 && @", viewCheck = " == @vs-cb0";
        const auto split = guard.find(objectCheck, prefix.size());
        if (!guard.starts_with(prefix) || !guard.ends_with(viewCheck) || split == guard.npos ||
            split + objectCheck.size() >= guard.size() - viewCheck.size())
            Fail(e[4].source, "APMI scene material requires both snapshot owner comparisons");
        const auto object = std::string_view(guard).substr(prefix.size(), split - prefix.size());
        const auto view = std::string_view(guard).substr(split + objectCheck.size(), guard.size() - viewCheck.size() - split - objectCheck.size());
        const auto snapshot = MaterialSnapshot(e[5], body, view, object);
        MaterialFlow(e[6], "else");
        const auto& defaults = MaterialSection(e[7], MaterialRef(e[7], "cs-cb1"), true);
        if (defaults.entries.size() != 4) Fail(defaults.source, "APMI scene material requires a typed constant default file");
        MaterialEquals(defaults.entries[0], "type", "buffer");
        MaterialEquals(defaults.entries[1], "bind_flags", "constant_buffer");
        MaterialEquals(defaults.entries[2], "format", "r32g32b32a32_uint");
        MaterialValue(defaults.entries[3], "filename");
        MaterialFlow(e[8], "endif");
        const auto& helper = MaterialSection(e[9], MaterialValue(e[9], "run"));
        const auto compute = MaterialCompute(helper);
        apmiMaterialHelpers_.insert(helper.canonicalName);
        if (!compute.input.empty()) Fail(e[9].source, "APMI scene material requires its separate two-input CS");
        MaterialEquals(e[10], "cs-cb0", "ref " + saved0);
        MaterialEquals(e[11], "cs-cb1", "ref " + saved1);
        const auto& draw = MaterialSection(e[12], MaterialValue(e[12], "run"));
        const auto& d = draw.entries;
        if (d.size() != 13 && d.size() != 16) Fail(draw.source, "Unsupported APMI scene draw scope");
        const auto pixel = MaterialValue(d[1], d[1].key);
        if (pixel != "ref ps-cb2" && pixel != "ref ps-cb3") Fail(d[1].source, "APMI scene material only replaces PS b2 or b3");
        const auto slot = pixel.substr(4);
        const auto savedVs = MaterialSaved(d[0], "vs-cb2"), savedPs = MaterialSaved(d[1], slot);
        MaterialEquals(d[2], "vs-cb2", "ref " + compute.output);
        MaterialEquals(d[3], slot, "ref " + compute.output);
        MaterialEquals(d[d.size() - 2], slot, "ref " + savedPs);
        MaterialEquals(d.back(), "vs-cb2", "ref " + savedVs);
        const auto textures = (d.size() - 7) / 3;
        std::set<std::string> touched;
        for (std::size_t offset = 0; offset < textures; ++offset)
        {
            const auto& write = d[4 + textures + offset];
            const auto target = TargetOf(write.key, write);
            const auto input = TargetOf(MaterialValue(write, write.key), write);
            if (target.kind != TargetKind::PixelTexture || !touched.insert(write.key).second ||
                input.kind != TargetKind::Resource || plan_->resources_[input.index].kind != ResourceKind::FileTexture)
                Fail(write.source, "APMI scene scope requires distinct private PS textures");
            const auto saved = MaterialSaved(d[4 + offset], write.key);
            MaterialEquals(d[d.size() - 3 - offset], write.key, "ref " + saved);
        }
        const auto& nested = d[4 + 2 * textures];
        if (!Starts(LowerAscii(MaterialSection(nested, MaterialValue(nested, "run")).name), "commandlist"))
            Fail(nested.source, "APMI scene shader requires a nested mesh command list");
        const Id index = static_cast<Id>(plan_->apmiMaterials_.size());
        plan_->apmiMaterials_.push_back({section.source, compute.stage, StagePath(e[0]), StagePath(defaults.entries[3]), snapshot,
            pixel == "ref ps-cb2" ? 2u : 3u});
        auto mesh = draw;
        mesh.entries.assign(d.begin() + 4, d.end() - 2);
        Command begin; begin.source = e[0].source; begin.op = CommandOp::ApmiMaterialBegin; begin.index = index;
        Emit(lists, begin, 0);
        mesh.entries[2 * textures].key = "pre run";
        Commands(mesh, ProgramKind::CommandList, lists);
        if (!lists[1].empty()) Fail(draw.source, "APMI scene material scope may not contain POST commands");
        begin.source = d.back().source; begin.op = CommandOp::ApmiMaterialEnd;
        Emit(lists, begin, 0);
    }

    void ApmiStockingMaterial(const ConfigSection& section, bool begin, std::array<std::vector<Command>, 2>& lists)
    {
        const auto& e = section.entries;
        if (e.size() != (begin ? 12u : 8u)) Fail(section.source, "Unsupported APMI stocking material scope");
        const auto& helper = MaterialSection(e[0], "customshaderstockingdensity");
        const auto compute = MaterialCompute(helper);
        if (begin) apmiMaterialHelpers_.insert(helper.canonicalName);
        if (compute.input.empty()) Fail(helper.source, "APMI stocking material requires its single-input CS");
        MaterialFlow(e[0], "if ps == 733061 || ps == 733062");
        MaterialFlow(e[begin ? 4 : 2], "if ps == 733061");
        MaterialFlow(e[begin ? 7 : 4], "else");
        MaterialFlow(e[e.size() - 2], "endif");
        MaterialFlow(e.back(), "endif");
        if (begin)
        {
            if (MaterialSaved(e[1], "vs-cb2") != compute.input) Fail(e[1].source, "Stocking CS does not consume the saved VS slot");
            if (&MaterialSection(e[2], MaterialValue(e[2], "run")) != &helper) Fail(e[2].source, "Unexpected stocking CS");
            MaterialEquals(e[3], "vs-cb2", "ref " + compute.output);
            if (MaterialSaved(e[5], "ps-cb3") != "resourcestockingsavedps" || MaterialSaved(e[8], "ps-cb2") != e[5].key)
                Fail(section.source, "Stocking branches must save the corresponding original PS slot");
            MaterialEquals(e[6], "ps-cb3", "ref " + compute.output);
            MaterialEquals(e[9], "ps-cb2", "ref " + compute.output);
        }
        else
        {
            MaterialEquals(e[1], "vs-cb2", "ref " + compute.input);
            MaterialEquals(e[3], "ps-cb3", "ref resourcestockingsavedps");
            MaterialEquals(e[5], "ps-cb2", "ref resourcestockingsavedps");
        }
        const auto [found, inserted] = apmiStocking_.emplace(helper.canonicalName, static_cast<Id>(plan_->apmiMaterials_.size()));
        if (inserted) plan_->apmiMaterials_.push_back({helper.source, compute.stage});
        plan_->touches_.apmiMaterial = true;
        Command command; command.source = e[0].source; command.op = begin ? CommandOp::ApmiMaterialBegin : CommandOp::ApmiMaterialEnd;
        command.index = found->second;
        Scope scope(1);
        command.expressions[0] = Expr("ps == 733061 || ps == 733062", e[0], scope);
        command.expressions[1] = Expr("ps == 733061", e[begin ? 4 : 2], scope);
        Emit(lists, command, 0);
    }

    void BackbufferShader(const ConfigSection& section, std::array<std::vector<Command>, 2>& lists)
    {
        BackbufferShaderSpec spec; spec.source = section.source;
        std::set<std::string> properties;
        unsigned command = 0;
        for (const auto& entry : section.entries)
        {
            const auto value = LowerAscii(Trim(entry.value));
            const auto& key = entry.key;
            if (!entry.hasEquals || !properties.insert(key).second) Fail(entry.source, "Duplicate or malformed backbuffer shader declaration");
            if (key == "vs" || key == "ps") (key == "vs" ? spec.vertex : spec.pixel) = StagePath(entry);
            else if (key == "hs" || key == "ds" || key == "gs" || key == "cs")
            { if (value != "null") Fail(entry.source, "Backbuffer shader requires explicit null auxiliary stages"); }
            else if (key == "blend" && value == "add src_alpha inv_src_alpha") continue;
            else if (key == "cull" && value == "none") continue;
            else if (key == "topology" && value == "triangle_strip") continue;
            else if (command == 0 && key == "run" && value == "builtincommandlistunbindallrendertargets") ++command;
            else if (command == 1 && key == "o0" && (value == "set_viewport bb" || value == "set_viewport no_view_cache bb")) ++command;
            else if (command == 2 && key == "draw")
            {
                const auto comma = value.find(',');
                if (comma == value.npos || !Integer(Trim(value.substr(0, comma)), spec.count) ||
                    !Integer(Trim(value.substr(comma + 1)), spec.first) || !spec.count || spec.count > 65536 ||
                    spec.first > UINT32_MAX - (spec.count - 1)) Fail(entry.source, "Invalid backbuffer vertex-ID draw range");
                ++command;
            }
            else Fail(entry.source, "Unsupported scoped backbuffer shader property or command order: " + key);
        }
        if (command != 3 || properties.size() != 12 || spec.vertex.empty() || spec.pixel.empty())
            Fail(section.source, "Incomplete backbuffer shader state or draw sequence");
        Command draw; draw.source = spec.source; draw.op = CommandOp::BackbufferDraw;
        draw.index = static_cast<Id>(plan_->backbufferShaders_.size());
        plan_->backbufferShaders_.push_back(std::move(spec));
        plan_->touches_.backbufferViewport = plan_->touches_.iniParameters = true;
        Emit(lists, std::move(draw), 0);
    }

    void Compute(const ConfigSection& section, std::array<std::vector<Command>, 2>& lists)
    {
        ComputeSpec spec; spec.source = section.source;
        const auto binds = [&](std::string_view slot) {
            return std::any_of(section.entries.begin(), section.entries.end(), [&](const auto& entry) { return entry.key == slot; });
        };
        const bool copiesPose = std::any_of(section.entries.begin(), section.entries.end(), [](const auto& entry) {
            const auto value = LowerAscii(Trim(entry.value));
            return Starts(value, "copy ") && Trim(std::string_view(value).substr(5)) == "cs-t2";
        });
        const bool morph = binds("cs-t11") && binds("cs-t12") && binds("cs-t13");
        const bool noMorph = !binds("cs-t11") && !binds("cs-t12") && !binds("cs-t13");
        const bool copiesResource = std::any_of(section.entries.begin(), section.entries.end(), [](const auto& entry) {
            return Starts(entry.key, "resource") && Starts(LowerAscii(Trim(entry.value)), "copy resource");
        });
        if (copiesPose && binds("cs-t10") && binds("cs-t14") && binds("cs-u2"))
            spec.mode = ComputeMode::ApmiAttach;
        else if (binds("cs-t8") && binds("cs-t9") && binds("cs-t10") && binds("cs-u1") &&
                 (morph || (request_.package && noMorph && copiesResource)))
        {
            spec.mode = ComputeMode::ApmiSkin;
            spec.apmiMorph = morph;
        }
        else if (std::any_of(section.entries.begin(), section.entries.end(), [](const auto& entry) {
            return Starts(entry.key, "cs-t") && entry.key != "cs-t0";
        })) spec.mode = ComputeMode::AfterCaller;
        const bool skin = spec.mode == ComputeMode::ApmiSkin;
        if (spec.mode != ComputeMode::VertexFromIa && !skin) plan_->touches_.nativeDispatch = true;
        if (spec.mode == ComputeMode::ApmiAttach) plan_->touches_.apmiAttach = true;
        const bool fromIa = spec.mode == ComputeMode::VertexFromIa;
        ConfigSection commands = section; commands.entries.clear();
        const auto firstCompute = plan_->computes_.size();
        unsigned flow = 0, dispatches = 0;
        bool cs = false;
        for (auto entry : section.entries)
        {
            const auto value = LowerAscii(Trim(entry.value));
            if (entry.key == "f6_compute_dispatch") Fail(entry.source,"Reserved internal instruction");
            if (entry.key == "cs")
            {
                if (cs) Fail(entry.source, "Duplicate compute stage");
                cs = true; spec.shader = StagePath(entry);
                continue;
            }
            if (entry.key == "flags")
            {
                if (value != "optimization_level3 all_resources_bound skip_validation" && value != "optimization_level3")
                    Fail(entry.source, "Unsupported compute compiler flags");
                continue; // D3DCompile keeps validation enabled; reflection proves the consumer ABI.
            }
            if (fromIa && (entry.key == "cs-u0" || entry.key == "cs-t0" || Starts(entry.key, "cs-cb")))
            {
                if (flow) Fail(entry.source, "Conditional compute binding snapshots are not implemented");
                if (entry.key == "cs-u0")
                {
                    if (value == "null") spec.output = InvalidId;
                    else
                    {
                        if (!Starts(value, "ref ") && !Starts(value, "reference ")) Fail(entry.source, "Compute UAV requires an explicit private resource reference");
                        const auto target = TargetOf(Trim(value.substr(value.find(' ') + 1)), entry);
                        if (target.kind != TargetKind::Resource) Fail(entry.source, "Compute UAV is not a private resource");
                        const auto& r=plan_->resources_[target.index];
                        if (r.kind!=ResourceKind::WritableStructuredBuffer && r.kind!=ResourceKind::PositionsBuffer) Fail(entry.source, "Compute UAV requires a writable structured buffer");
                        spec.output=target.index;
                    }
                }
                else if (entry.key == "cs-t0")
                {
                    if (value == "null") spec.vertexSlot = InvalidId;
                    else
                    {
                        const auto target=TargetOf(value,entry);
                        if (target.kind!=TargetKind::VertexBuffer) Fail(entry.source,"Compute t0 requires the actual IA vertex buffer copy");
                        spec.vertexSlot=target.index;
                    }
                }
                else
                {
                    Id destination=InvalidId, source=InvalidId;
                    if (!Integer(std::string_view(entry.key).substr(5),destination) || destination>=14) Fail(entry.source,"Invalid compute constant slot");
                    if (value!="null" && (!Starts(value,"ps-cb") || !Integer(std::string_view(value).substr(5),source) || source>=14)) Fail(entry.source,"Compute constants require a real PS CB source");
                    spec.pixelConstants[destination]=source;
                }
                continue;
            }
            if (Starts(LowerAscii(entry.raw), "if ")) ++flow;
            if (LowerAscii(entry.raw)=="endif") { if (!flow) Fail(entry.source,"Unpaired compute flow"); --flow; }
            if (entry.key=="dispatch")
            {
                if (!cs || (fromIa && (spec.output==InvalidId || spec.vertexSlot==InvalidId)) || plan_->computes_.size()>=256)
                    Fail(entry.source,"Incomplete/budget-exceeding compute Dispatch contract");
                const auto id=plan_->computes_.size(); plan_->computes_.push_back(spec); ++dispatches;
                entry.key="f6_compute_dispatch"; entry.value=std::to_string(id)+","+entry.value;
            }
            commands.entries.push_back(std::move(entry));
        }
        if (!cs || !dispatches) Fail(section.source,"Compute requires a real stage and Dispatch");
        Commands(commands, ProgramKind::Compute, lists);
        if (skin)
        {
            if (!request_.package || request_.hostApi != HostGraphicsApi::Dx11 || dispatches != 1 || !lists[1].empty())
                Fail(section.source, "APMI Skin needs one DX11 package PRE compute and publication sequence");
            auto& skinSpec = plan_->computes_[firstCompute];
            for (const auto& command : lists[0])
            {
                switch (command.op)
                {
                case CommandOp::Assign: case CommandOp::BranchFalse: case CommandOp::Jump:
                case CommandOp::Compute: case CommandOp::CopyBuffer: break;
                case CommandOp::Reference:
                {
                    const auto slot = ApmiSkinSlot(command.destination);
                    const auto src = command.sourceTarget;
                    if (slot == ApmiSkinSlots || !(ApmiSkinBindingMask(skinSpec.apmiMorph) & (1u << slot)) ||
                        (src.kind != TargetKind::Resource && src.kind != TargetKind::Null))
                        Fail(command.source, "APMI Skin accepts only its private input/output bindings and their cleanup");
                    if (src.kind == TargetKind::Null) break;
                    const auto& resource = plan_->resources_[src.index];
                    const bool typed = resource.kind == ResourceKind::WritableTypedBuffer;
                    const bool immutable = resource.kind == ResourceKind::FileBuffer || resource.kind == ResourceKind::InlineBuffer;
                    const bool valid = slot == ApmiSkinInputs ? typed && resource.format == "r32_float" :
                        slot == 2 ? typed && resource.format == "r32g32b32a32_float" :
                        slot == 3 ? resource.kind == ResourceKind::RawCopyBuffer :
                        immutable && resource.format == (slot == 1 || slot == 5 ? "r32_uint" : "r32_float");
                    if (!valid) Fail(command.source, "APMI Skin binding has no matching resource type");
                    if (slot == ApmiSkinInputs)
                    {
                        if (skinSpec.output != InvalidId && skinSpec.output != src.index)
                            Fail(command.source, "APMI Skin must write one declared scalar output");
                        skinSpec.output = src.index;
                    }
                    break;
                }
                default: Fail(command.source, "APMI Skin program contains an unqualified effect");
                }
            }
            for (const auto& command : lists[0]) if (command.op == CommandOp::CopyBuffer &&
                command.sourceTarget == Target{TargetKind::Resource, skinSpec.output})
            {
                if (skinSpec.apmiPosition != InvalidId)
                    Fail(command.source, "APMI Skin needs exactly one output-to-current vertex copy");
                skinSpec.apmiPosition = command.destination.index;
            }
            for (const auto& command : lists[0]) if (command.op == CommandOp::CopyBuffer &&
                command.sourceTarget != Target{TargetKind::Resource, skinSpec.output})
            {
                if (command.sourceTarget != Target{TargetKind::Resource, skinSpec.apmiPosition} ||
                    (skinSpec.apmiPrevious != InvalidId && skinSpec.apmiPrevious != command.destination.index))
                    Fail(command.source, "APMI Skin history must copy only its paired position stream");
                skinSpec.apmiPrevious = command.destination.index;
            }
            if (skinSpec.output == InvalidId || skinSpec.apmiPosition == InvalidId || skinSpec.apmiPrevious == InvalidId)
                Fail(section.source, "APMI Skin needs its scalar output, current vertices and previous vertices");
            plan_->touches_.apmiSkin = true;
        }
        else if (spec.mode != ComputeMode::ApmiAttach) plan_->touches_.iniParameters = true;
    }

    void FormatText(const ConfigSection& section, std::array<std::vector<Command>, 2>& lists)
    {
        // Full sequence from the provided main.ini, independent of section and
        // resource names. No extra property/branch/dispatch can be discarded.
        constexpr std::string_view keys[] = {"cs", "vs", "ps", "hs", "ds", "gs", "cs-t100", "",
            "cs-t113", "cs-t114", "clear", "cs-u0", "dispatch", "", "cs-u0", "cs-t100", "cs-t113", "cs-t114"};
        if (section.entries.size() != std::size(keys)) Fail(section.source, "Unsupported CustomShader command closure; only exact FormatText compute sequence is implemented");
        for (unsigned i = 0; i < std::size(keys); ++i)
            if (!keys[i].empty() && (!section.entries[i].hasEquals || section.entries[i].key != keys[i]))
                Fail(section.entries[i].source, "Unsupported CustomShader order/property; no partial execution");
        for (const unsigned i : {1u, 2u, 3u, 4u, 5u, 14u, 15u, 16u, 17u})
            if (LowerAscii(Trim(section.entries[i].value)) != "null") Fail(section.entries[i].source, "CustomShader stage/unbind must be explicit null");
        const auto& cs = section.entries[0];
        std::string path = Trim(cs.value);
        if (path.size() >= 2 && path.front() == '"' && path.back() == '"') path = path.substr(1, path.size() - 2);
        std::replace(path.begin(), path.end(), '\\', '/');
        FormatTextSpec spec; spec.source = cs.source;
        spec.shader = AssetPath(cs.source, path);
        const auto* root = request_.config->RootFor(cs.source.file);
        if (!root || root->empty()) Fail(cs.source, "Compute source has no admitted package root");
        auto a = root->begin(), b = spec.shader.begin();
        for (; a != root->end(); ++a, ++b)
            if (b == spec.shader.end() || LowerAscii(PathUtf8(*a)) != LowerAscii(PathUtf8(*b)))
                Fail(cs.source, "Compute source escapes its admitted package root");
        if (b == spec.shader.end() || !std::filesystem::is_regular_file(spec.shader)) Fail(cs.source, "Missing explicit compute HLSL", DiagnosticCode::MissingDependency);
        auto resource = [&](unsigned i) {
            const auto& e = section.entries[i]; const auto value = LowerAscii(Trim(e.value));
            if (!Starts(value, "resource")) Fail(e.source, "FormatText slot requires an explicit Resource");
            return Resource(ResolveSection(value, e.nameSpace, e.source), e.source);
        };
        spec.font = resource(6); spec.text = resource(8); spec.parameters = resource(9); spec.positions = resource(11);
        if (resource(10) != spec.positions) Fail(section.entries[10].source, "FormatText clear and u0 must name the same resource");
        const auto guard = LowerAscii(Trim(section.entries[7].raw));
        constexpr std::string_view suffix = " !== null";
        if (!Starts(guard, "if ") || guard.size() <= 3 + suffix.size() ||
            guard.compare(guard.size() - suffix.size(), suffix.size(), suffix) != 0)
            Fail(section.entries[7].source, "FormatText requires the real resource !== null guard");
        const auto guarded = Trim(std::string_view(guard).substr(3, guard.size() - 3 - suffix.size()));
        if (Resource(ResolveSection(guarded, section.entries[7].nameSpace, section.entries[7].source), section.entries[7].source) != spec.text ||
            LowerAscii(Trim(section.entries[13].raw)) != "endif") Fail(section.entries[7].source, "FormatText guard does not pair its actual text resource");
        auto dispatch = LowerAscii(Trim(section.entries[12].value));
        dispatch.erase(std::remove_if(dispatch.begin(), dispatch.end(), [](char c) { return c == ' ' || c == '\t'; }), dispatch.end());
        if (dispatch != "1,1,1") Fail(section.entries[12].source, "Only the real one-group FormatText dispatch is supported");
        if (plan_->resources_[spec.positions].kind != ResourceKind::PositionsBuffer)
            Fail(section.entries[11].source, "FormatText u0 requires declared structured output, not an alias or fake material");
        Command command; command.source = section.source; command.op = CommandOp::FormatText;
        command.index = static_cast<Id>(plan_->formatText_.size());
        plan_->formatText_.push_back(std::move(spec));
        plan_->touches_.iniParameters = true;
        Emit(lists, std::move(command), 0);
    }

    void RenderText(const ConfigSection& section, std::array<std::vector<Command>, 2>& lists)
    {
        // The installed main.ini's complete ordered VS/GS/PS declaration.
        // BuiltIn unbind, bb, fixed draw and post unbinds become one native
        // draw action later. Arbitrary CustomShader syntax remains refused.
        constexpr std::string_view keys[] = {
            "vs", "gs", "ps", "hs", "ds", "cs", "depth_clip_enable", "cull", "blend", "topology",
            "run", "o0", "gs-t100", "ps-t100", "post gs-t100", "post ps-t100",
            "gs-t112", "gs-t113", "gs-t114", "ps-t114", "draw", "gs-t112", "gs-t113",
            "gs-t114", "ps-t114", "resourcetext", "resourcetextparams"};
        if (section.entries.size() != std::size(keys))
            Fail(section.source, "Unsupported RenderText declaration/command count");
        for (unsigned i = 0; i < std::size(keys); ++i)
            if (!section.entries[i].hasEquals || section.entries[i].key != keys[i])
                Fail(section.entries[i].source, "Unsupported RenderText property or order");
        auto value = [&](unsigned i) { return LowerAscii(Trim(section.entries[i].value)); };
        for (const unsigned i : {3u, 4u, 5u, 14u, 15u, 21u, 22u, 23u, 24u, 25u, 26u})
            if (value(i) != "null") Fail(section.entries[i].source, "RenderText requires an original explicit null stage/unbind");
        for (const auto& [index, expected] : {std::pair{6u, "false"}, {7u, "none"},
             {9u, "point_list"}, {10u, "builtincommandlistunbindallrendertargets"},
             {11u, "set_viewport no_view_cache bb"}})
            if (value(index) != expected)
                Fail(section.entries[index].source, "Unsupported RenderText raster/OM/backbuffer state");
        TextBlendSource blendSource;
        if (value(8) == "add src_alpha inv_src_alpha") blendSource = TextBlendSource::SourceAlpha;
        else if (value(8) == "add one inv_src_alpha") blendSource = TextBlendSource::One;
        else Fail(section.entries[8].source, "Unsupported RenderText RGB blend; expected add src_alpha/one inv_src_alpha");
        auto draw = value(20);
        draw.erase(std::remove_if(draw.begin(), draw.end(), [](char c) { return c == ' ' || c == 9; }), draw.end());
        if (draw != "4096,0") Fail(section.entries[20].source, "RenderText requires the original point draw");
        auto shaderPath = [&](unsigned i) {
            const auto& e = section.entries[i];
            std::string path = Trim(e.value);
            if (path.size() >= 2 && path.front() == '"' && path.back() == '"') path = path.substr(1, path.size() - 2);
            std::replace(path.begin(), path.end(), static_cast<char>(92), '/');
            const auto resolved = AssetPath(e.source, path);
            const auto* root = request_.config->RootFor(e.source.file);
            if (!root || root->empty()) Fail(e.source, "RenderText source has no admitted package root");
            auto a = root->begin(), b = resolved.begin();
            for (; a != root->end(); ++a, ++b)
                if (b == resolved.end() || LowerAscii(PathUtf8(*a)) != LowerAscii(PathUtf8(*b)))
                    Fail(e.source, "RenderText source escapes its package root");
            if (b == resolved.end() || !std::filesystem::is_regular_file(resolved))
                Fail(e.source, "Missing explicit RenderText HLSL", DiagnosticCode::MissingDependency);
            return resolved;
        };
        RenderTextSpec spec; spec.source = section.source; spec.shader = shaderPath(0); spec.blendSource = blendSource;
        if (shaderPath(1) != spec.shader || shaderPath(2) != spec.shader)
            Fail(section.source, "RenderText VS/GS/PS must use one declared source");
        auto resource = [&](unsigned i) {
            const auto& e = section.entries[i]; const auto name = value(i);
            if (!Starts(name, "resource")) Fail(e.source, "RenderText binding requires explicit Resource");
            return Resource(ResolveSection(name, e.nameSpace, e.source), e.source);
        };
        spec.font = resource(12); spec.positions = resource(16);
        spec.text = resource(17); spec.parameters = resource(18);
        if (resource(13) != spec.font || resource(19) != spec.parameters ||
            plan_->resources_[spec.positions].kind != ResourceKind::PositionsBuffer ||
            plan_->resources_[spec.text].kind != ResourceKind::Alias ||
            plan_->resources_[spec.parameters].kind != ResourceKind::Alias ||
            plan_->resources_[spec.font].kind != ResourceKind::FileTexture)
            Fail(section.source, "RenderText resources differ from fixed Font/Text/Params/Position contract");
        for (const unsigned i : {25u, 26u})
        {
            const auto& e = section.entries[i];
            const auto id = Resource(ResolveSection(e.key, e.nameSpace, e.source), e.source);
            if (id != (i == 25 ? spec.text : spec.parameters))
                Fail(e.source, "RenderText final alias clear targets wrong Resource");
        }
        Command render; render.source = section.source; render.op = CommandOp::RenderText;
        render.index = static_cast<Id>(plan_->renderText_.size());
        plan_->renderText_.push_back(std::move(spec));
        plan_->touches_.iniParameters = true;
        Emit(lists, std::move(render), 0);
        for (const unsigned i : {25u, 26u})
        {
            Command clear; clear.source = section.entries[i].source; clear.op = CommandOp::Reference;
            clear.destination = {TargetKind::Resource, i == 25 ? plan_->renderText_.back().text : plan_->renderText_.back().parameters};
            Emit(lists, std::move(clear), 0);
        }
    }

    void DebugOverlay(const ConfigSection& section, std::array<std::vector<Command>, 2>& lists)
    {
        // This exact original CustomShader is a separate fullscreen pipeline.
        // No arbitrary shader/state property, sampler preset or implicit draw ABI.
        constexpr std::string_view keys[] = {
            "vs", "hs", "ds", "gs", "ps", "cs", "alpha_to_coverage", "sample_mask",
            "blend_factor[0]", "blend_factor[1]", "blend_factor[2]", "blend_factor[3]",
            "blend", "alpha", "cull", "topology", "draw"};
        constexpr std::string_view values[] = {
            "", "null", "null", "null", "", "null", "0", "ffffffff",
            "0", "0", "0", "0", "add src_alpha inv_src_alpha", "add one zero", "back", "triangle_list", "3,0"};
        if (section.entries.size() != std::size(keys))
            Fail(section.source, "DebugShaderOutput requires its complete original CustomShader declaration");
        for (unsigned i = 0; i < std::size(keys); ++i)
        {
            const auto& e = section.entries[i];
            if (!e.hasEquals || e.key != keys[i]) Fail(e.source, "Unsupported DebugShaderOutput property/order");
            if (i == 0 || i == 4) continue;
            auto value = LowerAscii(Trim(e.value));
            if (i == 16) value.erase(std::remove_if(value.begin(), value.end(),
                [](char c) { return c == ' ' || c == 9; }), value.end());
            if (value != values[i]) Fail(e.source, "Unsupported DebugShaderOutput state or draw");
        }
        auto shaderPath = [&](unsigned i) {
            const auto& e = section.entries[i];
            auto path = Trim(e.value);
            if (path.size() >= 2 && path.front() == '"' && path.back() == '"') path = path.substr(1, path.size() - 2);
            std::replace(path.begin(), path.end(), static_cast<char>(92), '/');
            const auto resolved = AssetPath(e.source, path);
            const auto* root = request_.config->RootFor(e.source.file);
            if (!root || root->empty()) Fail(e.source, "DebugShaderOutput source has no admitted package root");
            auto a = root->begin(), b = resolved.begin();
            for (; a != root->end(); ++a, ++b)
                if (b == resolved.end() || LowerAscii(PathUtf8(*a)) != LowerAscii(PathUtf8(*b)))
                    Fail(e.source, "DebugShaderOutput source escapes its package root");
            if (b == resolved.end() || !std::filesystem::is_regular_file(resolved))
                Fail(e.source, "Missing explicit DebugShaderOutput HLSL", DiagnosticCode::MissingDependency);
            return resolved;
        };
        DebugOverlaySpec spec; spec.source = section.source; spec.shader = shaderPath(0);
        if (shaderPath(4) != spec.shader) Fail(section.source, "DebugShaderOutput VS/PS require the same original source");
        Command command; command.source = section.source; command.op = CommandOp::DebugOverlay;
        command.index = static_cast<Id>(plan_->debugOverlays_.size());
        plan_->debugOverlays_.push_back(std::move(spec));
        plan_->touches_.debugOverlay = plan_->touches_.iniParameters = true;
        Emit(lists, std::move(command), 0);
    }

    void Mouse(const ConfigSection& section, ProgramKind kind, Id program,
               std::array<std::vector<Command>, 2>& lists)
    {
        constexpr std::pair<std::string_view, std::string_view> outer[] = {
            {"vs", "shaders\\mouse.hlsl"},
            {"ps", "shaders\\mouse.hlsl"},
            {"hs", "null"},
            {"ds", "null"},
            {"gs", "null"},
            {"cull", "none"},
            {"topology", "triangle_strip"},
            {"run", "builtincommandlistunbindallrendertargets"},
            {"o0", "set_viewport bb"},
            {"local $bak_x0", "x0"},
            {"local $bak_y0", "y0"},
            {"local $bak_z0", "z0"},
            {"local $bak_w0", "w0"},
            {"local $bak_x1", "x1"},
            {"local $bak_y1", "y1"},
            {"local $bak_z1", "z1"},
            {"local $bak_w1", "w1"},
            {"run", "commandlist\\gimiv8\\passwindowinfo"},
            {"x1", "x0"},
            {"y1", "y0"},
            {"x0", "cursor_window_x"},
            {"y0", "cursor_window_y"},
            {"z0", "cursor_hotspot_x"},
            {"w0", "cursor_hotspot_y"},
            {"z1", "cursor_showing"},
            {"resourcesoftwaremousebackuptexture1", "reference vs-t100"},
            {"resourcesoftwaremousebackuptexture2", "reference vs-t101"},
            {"resourcesoftwaremousebackuptexture3", "reference ps-t100"},
            {"resourcesoftwaremousebackuptexture4", "reference ps-t101"},
            {"vs-t100", "resourcemask"},
            {"vs-t101", "resourcecolor"},
            {"ps-t100", "resourcemask"},
            {"ps-t101", "resourcecolor"},
            {"blend", "add src_alpha inv_src_alpha"},
            {"w1", "1"},
            {"draw", "4, 0"},
            {"run", "customshadersoftwaremousebw"},
            {"post vs-t100", "reference resourcesoftwaremousebackuptexture1"},
            {"post vs-t101", "reference resourcesoftwaremousebackuptexture2"},
            {"post ps-t100", "reference resourcesoftwaremousebackuptexture3"},
            {"post ps-t101", "reference resourcesoftwaremousebackuptexture4"},
            {"x0", "$bak_x0"},
            {"y0", "$bak_y0"},
            {"z0", "$bak_z0"},
            {"w0", "$bak_w0"},
            {"x1", "$bak_x1"},
            {"y1", "$bak_y1"},
            {"z1", "$bak_z1"},
            {"w1", "$bak_w1"}};
        constexpr std::pair<std::string_view, std::string_view> bw[] = {
            {"blend", "add inv_dest_color src_alpha"},
            {"w1", "2"},
            {"draw", "4, 0"}};
        const bool nested = kind == ProgramKind::SoftwareMouseBW;
        const auto* expected = nested ? bw : outer;
        const auto count = nested ? std::size(bw) : std::size(outer);
        if (section.entries.size() != count) Fail(section.source, "SoftwareMouse requires its complete original declaration");
        for (std::size_t n = 0; n < count; ++n)
        {
            const auto& entry = section.entries[n];
            auto value = LowerAscii(Trim(entry.value));
            if (!entry.hasEquals || entry.key != expected[n].first || value != expected[n].second)
                Fail(entry.source, "SoftwareMouse property/order/command differs from the fixed original");
        }
        if (!nested)
        {
            const auto& entry = section.entries[0]; auto path = Trim(entry.value);
            std::replace(path.begin(), path.end(), static_cast<char>(92), '/');
            const auto resolved = AssetPath(entry.source, path);
            const auto* root = request_.config->RootFor(entry.source.file);
            if (!root || root->empty()) Fail(entry.source, "Mouse source has no admitted package root");
            auto a = root->begin(), b = resolved.begin();
            for (; a != root->end(); ++a, ++b)
                if (b == resolved.end() || LowerAscii(PathUtf8(*a)) != LowerAscii(PathUtf8(*b)))
                    Fail(entry.source, "Mouse source escapes its admitted package root");
            if (b == resolved.end() || !std::filesystem::is_regular_file(resolved))
                Fail(entry.source, "Missing original Mouse VS/PS source", DiagnosticCode::MissingDependency);
            plan_->programs_[program].mouse = static_cast<Id>(plan_->softwareMouse_.size());
            plan_->softwareMouse_.push_back({entry.source, resolved});
        }
        ConfigSection commands = section; commands.entries.clear();
        for (auto entry : section.entries)
        {
            if (entry.key == "vs" || entry.key == "ps" || entry.key == "hs" || entry.key == "ds" || entry.key == "gs" ||
                entry.key == "cull" || entry.key == "topology" || entry.key == "blend") continue;
            if (entry.key == "draw") { entry.key = "mouse_draw"; entry.raw = "mouse_draw = 4, 0"; }
            commands.entries.push_back(std::move(entry));
        }
        Commands(commands, kind, lists);
        plan_->touches_.iniParameters = plan_->touches_.backbufferViewport = true;
    }

    Id ProgramOf(const std::string& name, const SourceLocation& at)
    {
        if (compilingPrograms_.count(name)) Fail(at, "CommandList run cycle: " + name, DiagnosticCode::Cycle);
        if (const auto found = programs_.find(name); found != programs_.end()) return found->second;
        if (name == "builtincommandlistunbindallrendertargets")
        {
            // XXMI IniHandler.cpp's exact built-in: nine null setters, PRE only.
            // Ordinary run phase pairing is preserved by a real CommandList IR.
            if (plan_->programs_.size() >= request_.maxPrograms) Fail(at, "Program limit exceeded", DiagnosticCode::Limit);
            const Id id = static_cast<Id>(plan_->programs_.size());
            Program builtin{at, name, ProgramKind::CommandList, {}};
            for (unsigned slot = 0; slot < 9; ++slot)
            {
                if (++commandCount_ > request_.maxCommands) Fail(at, "Command budget exceeded", DiagnosticCode::Limit);
                Command command; command.source = at; command.op = CommandOp::Reference;
                command.destination = {slot == 8 ? TargetKind::DepthTarget : TargetKind::RenderTarget, slot == 8 ? 0u : slot};
                builtin.commands[0].push_back(command);
            }
            plan_->programs_.push_back(std::move(builtin)); programs_.emplace(name, id);
            plan_->touches_.outputSetters = true;
            return id;
        }
        const auto& section = Section(name, at);
        triggerFiles_.insert(LowerAscii(PathUtf8(section.source.file)));
        // Global merged Present executes as one ordered program. Retain every
        // physical contributor, including empty headers, in its dependency set.
        for (const auto& declaration : section.declarations)
            triggerFiles_.insert(LowerAscii(PathUtf8(declaration.file)));
        for (const auto& entry : section.entries)
            triggerFiles_.insert(LowerAscii(PathUtf8(entry.source.file)));
        const auto lower = LowerAscii(section.name);
        const auto& sourceEntries = section.entries;
        const bool apmi = SelectedApmiSource(section.source);
        const bool bodyMaterial = apmi && Starts(lower, "customshader") && sourceEntries.size() >= 4 &&
            sourceEntries[0].key == "ps" && sourceEntries[3].key == "cs-cb0";
        const bool stockingBefore = apmi && lower == "commandliststockingdensitybefore";
        const bool stockingAfter = apmi && lower == "commandliststockingdensityafter";
        const bool materialHelper = apmi && Starts(lower, "customshader") && sourceEntries.size() >= 3 && sourceEntries[0].key == "cs" &&
            (LowerAscii(Trim(sourceEntries[1].value)) == "ref cs-u0" ||
             (LowerAscii(Trim(sourceEntries[1].value)) == "ref cs-cb0" && LowerAscii(Trim(sourceEntries[2].value)) == "ref cs-u0"));
        ProgramKind kind;
        if (materialHelper) kind = ProgramKind::ApmiMaterialHelper;
        else if (bodyMaterial || Starts(lower, "commandlist")) kind = ProgramKind::CommandList;
        else if (Starts(lower, "textureoverride")) kind = ProgramKind::TextureOverride;
        else if (Starts(lower, "shaderoverride")) kind = ProgramKind::ShaderOverride;
        else if (Starts(lower, "shaderregex") && lower.find('.') == lower.npos) kind = ProgramKind::ShaderRegex;
        else if (lower == "present") kind = ProgramKind::Present;
        // XXMI's default CustomShader has no stage/state overrides. With no
        // entries its PRE/POST are empty, including the legacy Help dummy.
        // Keep the declaration, dependencies and program budget. One nonempty
        // entry must still traverse the strict real shader contracts below.
        else if (Starts(lower, "customshader") && section.entries.empty()) kind = ProgramKind::EmptyCustomShader;
        else if (lower == "customshadersoftwaremouse") kind = ProgramKind::SoftwareMouse;
        else if (lower == "customshadersoftwaremousebw") kind = ProgramKind::SoftwareMouseBW;
        else if (lower == "customshaderrendertext") kind = ProgramKind::RenderText;
        else if (lower == "customshadershowshaderoutput") kind = ProgramKind::DebugOverlay;
        else if (Starts(lower, "customshader") && section.entries.size() == 4 &&
            section.entries[0].key == "cull" && section.entries[1].key == "front" &&
            section.entries[2].key == "run" && section.entries[3].key == "run") kind = ProgramKind::RasterCustom;
        else if (Starts(lower, "customshader"))
        {
            const ConfigEntry* graphics = nullptr;
            const ConfigEntry* compute = nullptr;
            std::set<std::string> declared;
            for (const auto& entry : section.entries)
            {
                if (entry.key != "cs" && entry.key != "vs" && entry.key != "ps" && entry.key != "gs" &&
                    entry.key != "hs" && entry.key != "ds") continue;
                if (!declared.insert(entry.key).second || !entry.hasEquals || Trim(entry.value).empty())
                    Fail(entry.source, "Invalid or duplicate CustomShader stage: " + entry.key);
                if (LowerAscii(Trim(entry.value)) == "null") continue;
                if (entry.key == "cs") compute = &entry;
                else if (!graphics) graphics = &entry;
            }
            if (graphics && compute) Fail(graphics->source, "Mixed compute/raster CustomShader is unsupported");
            if (graphics) kind = ProgramKind::BackbufferShader;
            else if (!compute) Fail(section.source, "Unsupported CustomShader without an active shader stage: " + section.name);
            else kind = std::any_of(section.entries.begin(), section.entries.end(), [](const auto& e) { return e.key == "cs-t113"; }) ? ProgramKind::FormatText : ProgramKind::Compute;
        }
        else Fail(at, "Unsupported executable section: " + name);
        if (plan_->programs_.size() >= request_.maxPrograms) Fail(at, "Program limit exceeded", DiagnosticCode::Limit);
        if (compilingPrograms_.size() >= request_.limits.callDepth) Fail(at, "Run dependency depth exceeded", DiagnosticCode::Limit);
        const Id id = static_cast<Id>(plan_->programs_.size());
        plan_->programs_.push_back({section.source, name, kind, {}});
        programs_.emplace(name, id); compilingPrograms_.insert(name);
        // Recursive compilation may reallocate programs_; keep the lists local.
        std::array<std::vector<Command>, 2> lists;
        if (kind == ProgramKind::RasterCustom)
        {
            const auto cull = LowerAscii(Trim(section.entries[0].value));
            const auto front = LowerAscii(Trim(section.entries[1].value));
            const unsigned raster = cull == "none" && front == "counterclockwise" ? 1u :
                cull == "back" && front == "clockwise" ? 2u : 0u;
            if (!raster || std::any_of(section.entries.begin(), section.entries.end(), [](const auto& e) { return !e.hasEquals; }))
                Fail(section.source, "Unsupported scoped CustomShader raster contract");
            plan_->programs_[id].raster = raster;
            plan_->touches_.rasterCustom = plan_->touches_.outputMetadata = true;
        }
        if (kind == ProgramKind::ShaderRegex) ShaderRegex(section, id);
        if (bodyMaterial) ApmiBodyMaterial(section, lists);
        else if (stockingBefore || stockingAfter) ApmiStockingMaterial(section, stockingBefore, lists);
        else if (kind == ProgramKind::ApmiMaterialHelper) MaterialCompute(section);
        else if (kind == ProgramKind::Compute) Compute(section, lists);
        else if (kind == ProgramKind::BackbufferShader) BackbufferShader(section, lists);
        else if (kind == ProgramKind::FormatText) FormatText(section, lists);
        else if (kind == ProgramKind::RenderText) RenderText(section, lists);
        else if (kind == ProgramKind::DebugOverlay) DebugOverlay(section, lists);
        else if (kind == ProgramKind::SoftwareMouse || kind == ProgramKind::SoftwareMouseBW) Mouse(section, kind, id, lists);
        else Commands(section, kind, lists);
        plan_->programs_[id].commands = std::move(lists);
        if (kind == ProgramKind::TextureOverride || kind == ProgramKind::ShaderOverride) Override(section, id, kind);
        compilingPrograms_.erase(name);
        return id;
    }

    void KeyCycle(const ConfigSection& section)
    {
        if (!keySections_.insert(section.canonicalName).second) return;
        if (plan_->keyCycles_.size() >= 256) Fail(section.source, "Key cycle limit exceeded", DiagnosticCode::Limit);
        KeyCycleSpec cycle; cycle.source = section.source; cycle.name = section.canonicalName;
        const auto* authority = request_.config->RootFor(section.source.file);
        if (!authority) Fail(section.source, "Key source has no admitted package owner");
        cycle.modLocal = request_.config->IsSelectedPackage(*authority);
        std::map<std::string, const ConfigEntry*> fields;
        std::set<Id> assigned;
        Scope empty(1);
        for (const auto& entry : section.entries)
        {
            if (!entry.hasEquals && entry.raw.size() == 1 && ButtonCode(entry.raw) >= 0xba) continue;
            if (!entry.hasEquals || entry.source.file != section.source.file ||
                !fields.emplace(entry.key, &entry).second)
                Fail(entry.source, "Key entry is missing '=', duplicated, or from another file");
            if (Variable(entry.key))
            {
                KeyCycleAssignment assignment;
                assignment.variable = WritableVariable(entry.key, entry, empty);
                if (!assigned.insert(assignment.variable).second) Fail(entry.source, "Duplicate resolved Key variable");
                const auto text = Trim(entry.value);
                std::size_t start = 0;
                while (start < text.size())
                {
                    const auto comma = text.find(',', start);
                    auto literal = Trim(std::string_view(text).substr(start, comma == text.npos ? text.size() - start : comma - start));
                    KeyCycleValue value;
                    if (!literal.empty())
                    {
                        if (literal[0] == '+') literal.erase(0, 1);
                        const auto result = std::from_chars(literal.data(), literal.data() + literal.size(), value.value);
                        if (result.ec != std::errc() || result.ptr != literal.data() + literal.size() || !std::isfinite(value.value))
                            Fail(entry.source, "Key presets require finite float literals or blank entries");
                        value.write = true;
                    }
                    if (assignment.values.size() >= 256) Fail(entry.source, "Key preset limit exceeded", DiagnosticCode::Limit);
                    assignment.values.push_back(value);
                    if (comma == text.npos) break;
                    start = comma + 1;
                }
                cycle.stages = std::max(cycle.stages, static_cast<std::uint32_t>(assignment.values.size()));
                if (assignment.values.empty()) assignment.values.push_back({});
                cycle.assignments.push_back(std::move(assignment));
            }
            else if (entry.key != "key" && entry.key != "type" && entry.key != "condition" && entry.key != "smart" && entry.key != "wrap")
                Fail(entry.source, "Unsupported Key field: " + entry.key);
        }
        const auto required = [&](std::string_view key) -> const ConfigEntry& {
            const auto found = fields.find(std::string(key));
            if (found == fields.end()) Fail(section.source, "Key cycle is missing " + std::string(key));
            return *found->second;
        };
        const auto& key = required("key");
        const auto& type = required("type");
        const auto mode = LowerAscii(Trim(type.value));
        if (mode == "hold")
        {
            cycle.mode = KeyMode::Hold;
            if (fields.count("smart") || fields.count("wrap") ||
                std::any_of(cycle.assignments.begin(), cycle.assignments.end(), [](const auto& assignment) {
                    return assignment.values.size() != 1 || !assignment.values.front().write;
                })) Fail(type.source, "Key hold requires one finite value per variable and no cycle options");
        }
        else if (mode != "cycle") Fail(type.source, "Unsupported Key type: expected cycle or hold");
        if (cycle.assignments.empty()) Fail(section.source, "Key cycle requires a writable variable preset");
        if (!cycle.stages) Fail(section.source, "Key cycle has no presets");
        const auto addButton = [&](std::uint8_t code, bool inverted) {
            if (!code) Fail(key.source, "Unsupported button in Key chord");
            if (cycle.chord.size() >= 16) Fail(key.source, "Key chord limit exceeded", DiagnosticCode::Limit);
            if (std::any_of(cycle.chord.begin(), cycle.chord.end(), [=](const KeyButton& b) { return b.code == code; }))
                Fail(key.source, "Repeated or contradictory Key button");
            cycle.chord.push_back({code, inverted});
        };
        auto chord = LowerAscii(Trim(key.value));
        while (!chord.empty())
        {
            const auto end = chord.find_first_of(" \t");
            auto token = chord.substr(0, end);
            chord = end == chord.npos ? std::string{} : Trim(std::string_view(chord).substr(end));
            if (token == "no_modifiers")
                for (const auto code : {0x10,0x11,0x12,0x5b,0x5c}) addButton(static_cast<std::uint8_t>(code), true);
            else
            {
                const bool inverted = Starts(token, "no_");
                if (inverted) token.erase(0, 3);
                addButton(ButtonCode(token), inverted);
            }
        }
        if (cycle.chord.empty()) Fail(key.source, "Key chord is empty");
        for (const auto field : {"smart", "wrap"})
            if (const auto found = fields.find(field); found != fields.end())
            {
                const auto value = LowerAscii(Trim(found->second->value));
                if (value != "true" && value != "false" && value != "0" && value != "1")
                    Fail(found->second->source, "Key smart/wrap requires true or false");
                (std::string_view(field) == "smart" ? cycle.smart : cycle.wrap) = value == "true" || value == "1";
            }
        if (const auto found = fields.find("condition"); found != fields.end())
        {
            const auto& condition = *found->second;
            cycle.condition = Expr(condition.value, condition, empty);
            for (const auto& token : plan_->expressions_[cycle.condition].code)
                if (DrawExpressionOperand(token.op) || token.op == ExprOp::NativeValue)
                    Fail(condition.source, "Key condition requires only variables and literals at the input boundary");
        }
        plan_->keyCycles_.push_back(std::move(cycle));
        triggerFiles_.insert(LowerAscii(PathUtf8(section.source.file)));
    }

    void QualifyConstantIdentityAliases()
    {
        if (!plan_->touches_.apmiConstantIdentity) return;
        auto& resources = plan_->resources_;
        const auto emptyAlias = [&](Target target) {
            return target.kind == TargetKind::Resource && resources[target.index].kind == ResourceKind::Alias;
        };
        const auto identityAlias = [&](Target target) { return emptyAlias(target) && resources[target.index].constantIdentity; };
        std::vector<Id> parents(resources.size());
        for (Id index = 0; index < parents.size(); ++index) parents[index] = index;
        const auto group = [&](Id index) {
            while (parents[index] != index) { parents[index] = parents[parents[index]]; index = parents[index]; }
            return index;
        };
        for (const auto& program : plan_->programs_)
            for (const auto& phase : program.commands)
                for (const auto& command : phase)
                    if (command.op == CommandOp::Reference && emptyAlias(command.sourceTarget) && emptyAlias(command.destination))
                        parents[group(command.destination.index)] = group(command.sourceTarget.index);
        std::vector<bool> identityGroups(resources.size());
        for (Id index = 0; index < resources.size(); ++index)
            if (resources[index].constantIdentity) identityGroups[group(index)] = true;
        for (Id index = 0; index < resources.size(); ++index)
            if (identityGroups[group(index)]) RequireConstantIdentityAlias({TargetKind::Resource, index}, resources[index].source);

        for (auto& program : plan_->programs_)
            for (unsigned phase = 0; phase < program.commands.size(); ++phase)
                for (auto& command : program.commands[phase])
                {
                    if (!identityAlias(command.destination) && !identityAlias(command.sourceTarget) &&
                        command.op != CommandOp::ReferenceConstantIdentity) continue;
                    const bool present = program.kind == ProgramKind::Present;
                    const auto source = command.sourceTarget;
                    if (!SelectedApmiSource(command.source) || !identityAlias(command.destination) || command.unlessNull ||
                        (command.op != CommandOp::Reference && command.op != CommandOp::ReferenceConstantIdentity) ||
                        !(identityAlias(source) || source.kind == TargetKind::Null || (!present && IsRasterConstant(source))))
                        Fail(command.source, "APMI constant identity aliases cannot supply GPU bindings, copies or ordinary resource queries");
                    if (phase != (present ? 1u : 0u))
                        Fail(command.source, "APMI constant identity references require raster PRE or Present POST");
                    command.op = CommandOp::ReferenceConstantIdentity;
                }
        for (const auto& expression : plan_->expressions_)
            for (const auto& token : expression.code)
                if ((token.op == ExprOp::Filter || token.op == ExprOp::ResourceProperty) && identityAlias(token.target))
                    Fail(expression.source, "Use an exact @ comparison for APMI constant identity aliases");
        for (const auto& initializer : plan_->initialResources_)
            if (resources[initializer.destination].constantIdentity)
                Fail(initializer.source, "APMI constant identity aliases always start empty");
    }

public:
    explicit Compiler(const CompileRequest& request) : request_(request) {}
    std::shared_ptr<const Plan> Compile()
    {
        if (!request_.config || request_.package != request_.entries.empty())
            Fail({}, "Select an explicit configuration and either component entries or package mode", DiagnosticCode::InvalidSyntax);
        if (!request_.limits.actions || !request_.limits.instructions || !request_.limits.callDepth ||
            !request_.limits.matchesPerCheck || !request_.limits.expressionStack || request_.limits.callDepth > 64 || request_.limits.expressionStack > 512)
            Fail({}, "Invalid execution limits", DiagnosticCode::Limit);
        plan_->config_ = request_.config; plan_->limits_ = request_.limits;
        for (const auto& section : request_.config->sections)
        {
            sections_.emplace(section.canonicalName, &section);
            if (Starts(LowerAscii(section.name), "shaderregex"))
                regexSections_[RegexName(section)].push_back(&section);
        }
        // Every explicitly loaded file/include is required. An imported main
        // model entry or TexFx group cannot disappear merely because no literal
        // run points into its file. This collects declarations, not executions.
        for (const auto& file : request_.config->files)
            triggerFiles_.insert(LowerAscii(PathUtf8(file.path)));
        for (const auto& section : request_.config->sections)
            if (section.canonicalName == "constants")
                for (const auto& e : section.entries)
                {
                    const auto& key = e.key;
                    const GlobalDeclaration* global = nullptr;
                    if (Starts(key, "global "))
                    {
                        const auto declaration = ParseGlobalDeclaration(e);
                        const auto [position, inserted] = declarations_.emplace(declaration.name, declaration);
                        if (!inserted) Fail(e.source, "Duplicate global declaration: " + declaration.name);
                        global = &position->second;
                    }
                    else
                    {
                        Id scalar;
                        if (!e.hasEquals || (key != "run" && !Parameter(key, scalar)))
                            Fail(e.source, "Unsupported Constants command; only globals, static IniParams and static resource initialization run are implemented");
                    }
                    constantOrder_.push_back({&e, global});
                }
        // Globals, static parameters and resource initialization calls keep
        // their original merged order. Alias snapshots do not execute a GPU
        // tape or admit dynamic Constants commands.
        initializingConstants_ = true;
        if (ApmiHost())
            for (const auto& initializer : constantOrder_)
                if (initializer.global) Global(initializer.global->name, initializer.entry->source);
        for (const auto& initializer : constantOrder_)
        {
            const auto* entry = initializer.entry;
            const auto& key = entry->key;
            if (initializer.global) Global(initializer.global->name, entry->source);
            else if (key == "run") InitializeResources(*entry);
            else
            {
                Id scalar;
                if (!Parameter(key, scalar)) Fail(entry->source, "Invalid initial IniParams scalar", DiagnosticCode::InvalidSyntax);
                Scope empty(1);
                const auto expression = Expr(entry->value, *entry, empty, true);
                for (const auto& token : plan_->expressions_[expression].code)
                    if (token.op == ExprOp::Variable && plan_->variables_[token.index].persistent)
                        Fail(entry->source, "Static IniParams initialisation from a persisted variable is unsupported");
                const auto value = Constant(plan_->expressions_[expression], entry->source);
                plan_->initialParameters_.push_back({entry->source, scalar, value});
                plan_->touches_.iniParameters = true;
            }
        }
        initializingConstants_ = false;
        // Static parameter/resource initialization consumes merged Constants.
        // Keep all of its real contributor files in the automatic-trigger
        // closure; accepting initial values must not drop companion captures.
        if (!plan_->initialParameters_.empty() || !plan_->initialResources_.empty())
            for (const auto& initializer : constantOrder_)
                triggerFiles_.insert(LowerAscii(PathUtf8(initializer.entry->source.file)));
        for (const auto& file : request_.triggerFiles)
        {
            if (!file.is_absolute() && request_.config->root.empty())
                Fail({file, 1}, "Relative trigger files require one selected package root");
            const auto absolute = std::filesystem::weakly_canonical(file.is_absolute() ? file : request_.config->root / file);
            triggerFiles_.insert(LowerAscii(PathUtf8(absolute)));
        }
        for (const auto& entry : request_.entries)
        {
            const auto& section = Section(entry, {});
            triggerFiles_.insert(LowerAscii(PathUtf8(section.source.file)));
            plan_->entries_.push_back(ProgramOf(section.canonicalName, section.source));
        }
        std::size_t previousFiles;
        do
        {
            previousFiles = triggerFiles_.size();
            for (const auto& section : request_.config->sections)
                if (triggerFiles_.count(LowerAscii(PathUtf8(section.source.file))) ||
                    std::any_of(section.declarations.begin(), section.declarations.end(), [&](const auto& at) {
                        return triggerFiles_.count(LowerAscii(PathUtf8(at.file))) != 0; }) ||
                    std::any_of(section.entries.begin(), section.entries.end(), [&](const auto& entry) {
                        return triggerFiles_.count(LowerAscii(PathUtf8(entry.source.file))) != 0; }))
                {
                    const auto name = LowerAscii(section.name);
                    if (Starts(name, "textureoverride") || Starts(name, "shaderoverride") || name == "present")
                        ProgramOf(section.canonicalName, section.source);
                    else if (Starts(name, "shaderregex"))
                    {
                        const auto main = sections_.find(RegexName(section));
                        if (main == sections_.end())
                            Fail(section.source, "ShaderRegex member has no main group: " + section.name, DiagnosticCode::MissingDependency);
                        ProgramOf(main->first, section.source);
                    }
                    else if (Starts(name, "customshader")) ProgramOf(section.canonicalName, section.source);
                    else if (Starts(name, "key")) KeyCycle(section);
                    else if (Starts(name, "resource") || Starts(name, "commandlist") || Starts(name, "include") || name == "constants" || StaticFilter(section)) {}
                    else if (section.adaptedHost && !request_.config->host.rootIni.empty() &&
                        section.source.file == request_.config->host.rootIni) {} // every field already has an explicit native/source-tool disposition
                    else Fail(section.source, "Unsupported required dependency section: " + section.name);
                }
        } while (previousFiles != triggerFiles_.size());
        for (const auto& program : plan_->programs_)
            if (program.kind == ProgramKind::ApmiMaterialHelper && !apmiMaterialHelpers_.contains(program.name))
                Fail(program.source, "APMI material compute helper has no complete runnable scope");
        if (plan_->touches_.apmiMaterial)
        {
            if (!plan_->touches_.apmiSkin || plan_->apmiMaterials_.size() > 16 || plan_->apmiMaterialSnapshots_.size() > 8)
                Fail({}, "APMI material requires its bounded indexed Skin lane");
            std::vector<bool> captured(plan_->apmiMaterialSnapshots_.size()), read(captured.size());
            for (const auto& program : plan_->programs_)
                for (const auto& command : program.commands[0])
                    if (command.op == CommandOp::ApmiMaterialCapture) captured[command.index] = true;
            for (const auto& material : plan_->apmiMaterials_)
                if (material.snapshot != InvalidId) read[material.snapshot] = true;
            for (Id index = 0; index < captured.size(); ++index)
                if (!captured[index] || !read[index])
                    Fail(plan_->apmiMaterialSnapshots_[index].source, "APMI body storage must have both qualified capture and reader");
        }
        // A misspelled trigger file must not silently drop all of its dependencies.
        for (const auto& file : triggerFiles_)
            if (std::none_of(request_.config->files.begin(), request_.config->files.end(), [&](const auto& f) {
                return LowerAscii(PathUtf8(f.path)) == file; }))
                Fail({std::filesystem::u8path(file), 1}, "Required trigger file was not loaded", DiagnosticCode::MissingDependency);
        QualifyConstantIdentityAliases();
        std::stable_sort(plan_->overrides_.begin(), plan_->overrides_.end(), [&](const auto& a, const auto& b) {
            return std::tuple(a.shader, a.matchKind, a.hash, a.shader ? 0 : a.priority, std::string_view(plan_->programs_[a.program].name)) <
                   std::tuple(b.shader, b.matchKind, b.hash, b.shader ? 0 : b.priority, std::string_view(plan_->programs_[b.program].name));
        });
        const auto& overrides = plan_->overrides_;
        for (auto first = overrides.begin(); first != overrides.end(); )
        {
            if (!first->shader) { ++first; continue; }
            const auto last = std::find_if(first + 1, overrides.end(), [&](const auto& rule) { return rule.hash != first->hash; });
            if (last - first > 1)
            {
                const auto unapproved = std::find_if(first, last, [](const auto& rule) {
                    return rule.duplicatePolicy == ShaderDuplicatePolicy::Reject;
                });
                if (unapproved != last && std::none_of(first, last, [](const auto& rule) {
                    return rule.duplicatePolicy == ShaderDuplicatePolicy::Overrule;
                })) Fail(unapproved->source, "Duplicate ShaderOverride hash requires every section to opt in or any section to overrule");
                if (static_cast<std::size_t>(last - first) > plan_->limits_.matchesPerCheck)
                    Fail(first->source, "ShaderOverride group exceeds bounded program capacity", DiagnosticCode::Limit);
            }
            first = last;
        }
        std::sort(plan_->shaderRegex_.begin(), plan_->shaderRegex_.end(), [](const auto& a, const auto& b) {
            return a.name < b.name;
        });
        if (std::any_of(plan_->shaderRegex_.begin(), plan_->shaderRegex_.end(), [](const auto& group) { return group.cameraFade; }))
        {
            for (const auto& section : request_.config->sections)
            {
                const auto name = LowerAscii(section.name);
                if (Starts(name, "shaderregex") || Starts(name, "include")) continue;
                for (const auto& source : section.declarations)
                    if (SelectedApmiSource(source)) Fail(source, "Camera-only selection contains a non-regex Mod section");
            }
            if (!plan_->overrides_.empty() || !plan_->resources_.empty() || plan_->touches_.iniParameters ||
                !std::all_of(plan_->shaderRegex_.begin(), plan_->shaderRegex_.end(), [](const auto& group) { return group.cameraFade; }) ||
                std::any_of(plan_->programs_.begin(), plan_->programs_.end(), [](const auto& program) {
                    return !program.commands[0].empty() || !program.commands[1].empty(); }))
                Fail(plan_->shaderRegex_.front().source, "APMI camera-only draw entry cannot substitute for resource or command callbacks in a mixed plan");
            plan_->cameraFadeOnly_ = true;
        }
        plan_->overrideIndices_.assign(plan_->programs_.size(), InvalidId);
        for (Id i = 0; i < plan_->overrides_.size(); ++i) plan_->overrideIndices_[plan_->overrides_[i].program] = i;
        // Accumulate potential binding requirements through aliases, once at Load.
        // All referenced preloaded resources receive the plan's conservative mask;
        // no recursive graph/flags propagation occurs in a draw.
        for (auto& resource : plan_->resources_) resource.bindings = plan_->touches_;
        std::vector<std::uint8_t> reach(plan_->programs_.size());
        std::function<void(Id, std::uint8_t)> mark = [&](Id id, std::uint8_t bit) {
            if (id >= reach.size() || (reach[id] & bit)) return;
            reach[id] |= bit;
            for (const auto& phase : plan_->programs_[id].commands)
                for (const auto& command : phase) if (command.op == CommandOp::Run) mark(command.index, bit);
        };
        for (Id id = 0; id < plan_->programs_.size(); ++id)
        {
            const auto kind = plan_->programs_[id].kind;
            if (kind == ProgramKind::Present || kind == ProgramKind::SoftwareMouse || kind == ProgramKind::SoftwareMouseBW)
                mark(id, 1); // declaration capability only; never an automatic entry
            if (kind == ProgramKind::ShaderOverride || kind == ProgramKind::ShaderRegex || kind == ProgramKind::TextureOverride) mark(id, 2);
        }
        for (const auto& section : request_.config->sections) if (LowerAscii(section.name) == "device")
            for (const auto& entry : section.entries)
            {
                const auto value = LowerAscii(Trim(entry.value));
                if (entry.key == "hide_cursor")
                {
                    if (value != "0" && value != "1" && value != "false" && value != "true")
                        Fail(entry.source, "hide_cursor requires an actual boolean");
                    plan_->hideCursor_ = value == "1" || value == "true";
                }
                // F6 owns actual client coordinates and has no XXMI upscaling
                // hook. Refuse explicit virtual-coordinate policy, never guess
                // GAME_INTERNAL dimensions from an SR texture.
                if (entry.key == "upscaling" && value != "0" && value != "false")
                    Fail(entry.source, "F6 mouse owns actual client pixels; Device.upscaling (SCREEN_UPSCALING) is unsupported");
                if (entry.key == "cursor_upscaling_bypass" && value != "0" && value != "1" && value != "false" && value != "true")
                    Fail(entry.source, "cursor_upscaling_bypass requires an actual boolean");
            }
        plan_->nativeOnly_.resize(reach.size());
        for (Id id = 0; id < reach.size(); ++id) plan_->nativeOnly_[id] = reach[id] == 1;
        for (Id id = 0; id < reach.size(); ++id)
            if (plan_->programs_[id].kind == ProgramKind::BackbufferShader && (reach[id] & 2))
                Fail(plan_->programs_[id].source, "A backbuffer CustomShader cannot run from a scene draw");
        // The GS must read exactly the Position object written by the CS, not
        // another equally shaped buffer or a separately inferred alias.
        for (const auto& render : plan_->renderText_)
            if (std::none_of(plan_->formatText_.begin(), plan_->formatText_.end(), [&](const auto& format) {
                return format.shader == render.shader && format.font == render.font &&
                    format.text == render.text && format.parameters == render.parameters &&
                    format.positions == render.positions; }))
                Fail(render.source, "RenderText has no paired fixed FormatText output/resource contract");
        return std::move(plan_);
    }
};
} // namespace detail

BufferResizeResult CompileBufferResizeRules(const Config& config)
{
    BufferResizeResult result;
    const auto fail = [&](const SourceLocation& at, const char* text) {
        result.diagnostics.push_back({DiagnosticCode::Unsupported, at, text});
    };
    for (const auto& section : config.sections)
    {
        const bool requested = std::any_of(section.entries.begin(), section.entries.end(), [](const auto& e) {
            return e.key == "override_vertex_count" || e.key == "override_byte_stride" || e.key == "uav_byte_stride";
        });
        if (!requested)
        {
            if (section.name.find("VertexLimitRaise") != std::string::npos)
                fail(section.source, "Unsupported legacy implicit VertexLimitRaise size; explicit count and stride required");
            continue;
        }
        BufferResizeRule rule; bool hash = false, count = false, stride = false, uav = false;
        bool valid = LowerAscii(section.name).starts_with("textureoverride");
        for (const auto& e : section.entries)
        {
            const auto value = LowerAscii(Trim(e.value));
            auto number = [&](std::uint32_t& out, bool& seen, int base) {
                if (seen || !e.hasEquals || value.empty()) { valid = false; return; }
                seen = true; const auto r = std::from_chars(value.data(), value.data() + value.size(), out, base);
                valid &= r.ec == std::errc() && r.ptr == value.data() + value.size();
            };
            if (e.key == "hash") { number(rule.hash, hash, 16); valid &= value.size() == 8; }
            else if (e.key == "override_vertex_count") number(rule.vertexCount, count, 10);
            else if (e.key == "override_byte_stride") number(rule.byteStride, stride, 10);
            else if (e.key == "uav_byte_stride") number(rule.uavStride, uav, 10);
            else if (e.key.starts_with("match_")) valid = false;
        }
        const auto bytes = std::uint64_t(rule.vertexCount) * rule.byteStride;
        if (!valid || !hash || !count || !stride || !rule.vertexCount || !rule.byteStride ||
            !bytes || bytes > 128u * 1024u * 1024u || bytes % 4 || (uav && (!rule.uavStride || bytes % rule.uavStride)))
        { fail(section.source, "Unsupported explicit buffer resize: exact hash, positive integral size/stride, no draw-dependent matching required"); continue; }
        rule.byteWidth = static_cast<std::uint32_t>(bytes);
        auto same = std::find_if(result.rules.begin(), result.rules.end(), [&](const auto& r) { return r.hash == rule.hash; });
        if (same != result.rules.end())
        {
            if (same->byteStride != rule.byteStride || same->uavStride != rule.uavStride)
            { fail(section.source, "Unsupported conflicting per-hash UAV/vertex stride"); continue; }
            if (rule.byteWidth > same->byteWidth) *same = rule;
        }
        else if (result.rules.size() < 128) result.rules.push_back(rule);
        else fail(section.source, "Buffer resize rule capacity exceeded");
    }
    if (!result) result.rules.clear();
    return result;
}

CompileResult CompilePlan(const CompileRequest& request)
{
    try { return {detail::Compiler(request).Compile(), {}}; }
    catch (const detail::CompileFailure& e) { return {nullptr, {e.diagnostic}}; }
    catch (const std::exception& e) { return {nullptr, {{DiagnosticCode::Io, {}, e.what()}}}; }
}

bool QualifyApmiDispatch(const Plan& plan, std::vector<bool>& roots, Diagnostic& failure)
{
    enum : unsigned { Copy = 1, Attach = 2, Filter = 4, Unsupported = 8 };
    constexpr unsigned qualified = Copy | Attach | Filter;
    const auto& programs = plan.Programs();
    std::vector<int> closure(programs.size(), -1);
    const auto inspect = [&](auto&& self, Id id, unsigned depth) -> unsigned {
        if (depth == plan.Limits().callDepth) return Unsupported;
        if (closure[id] >= 0) return static_cast<unsigned>(closure[id]);
        const auto& program = programs[id];
        unsigned result = 0;
        for (unsigned phase = 0; phase < program.commands.size(); ++phase)
            for (const auto& command : program.commands[phase])
            {
                if (phase) result |= Unsupported;
                switch (command.op)
                {
                case CommandOp::Run: result |= self(self, command.index, depth + 1); break;
                case CommandOp::Assign: case CommandOp::BranchFalse: case CommandOp::Jump: break;
                case CommandOp::CopyBuffer:
                    result |= plan.Resources()[command.destination.index].kind == ResourceKind::RawCopyBuffer ? Copy : Unsupported;
                    break;
                case CommandOp::Compute:
                    result |= plan.Computes()[command.index].mode == ComputeMode::ApmiAttach ? Attach : Unsupported;
                    break;
                case CommandOp::Reference:
                    if (command.destination == Target{TargetKind::ComputeTexture, 10} ||
                        command.destination == Target{TargetKind::ComputeTexture, 14} ||
                        command.destination == Target{TargetKind::ComputeOutput, 2}) break;
                    result |= Unsupported;
                    break;
                default: result |= Unsupported; break;
                }
                if (command.op == CommandOp::BranchFalse)
                    for (const auto& token : plan.Expressions()[command.expressions[0]].code)
                        if (token.op == ExprOp::Filter && IsComputeBinding(token.target)) result |= Filter;
                for (const auto expression : command.expressions) if (expression != InvalidId)
                    for (const auto& token : plan.Expressions()[expression].code)
                        if (token.op == ExprOp::ConstantIdentityTest) result |= Unsupported;
            }
        closure[id] = static_cast<int>(result);
        return result;
    };
    std::vector<bool> admitted(programs.size());
    for (Id id = 0; id < programs.size(); ++id)
    {
        const auto& program = programs[id];
        if (program.kind == ProgramKind::Compute || program.kind == ProgramKind::CommandList) continue;
        const auto effects = inspect(inspect, id, 0);
        if (!(effects & (Copy | Attach))) continue;
        const auto* spec = plan.OverrideForProgram(id);
        const auto& configuration = *plan.Configuration();
        const auto* origin = configuration.RootFor(program.source.file);
        if (effects != qualified || program.kind != ProgramKind::ShaderOverride || !spec || !spec->shader ||
            spec->matchKind != OverrideMatchKind::Hash || !origin || !configuration.IsSelectedPackage(*origin))
        {
            failure = {DiagnosticCode::Unsupported, program.source,
                "APMI Attach requires a selected PRE shader-hash and CS resource-filter closure"};
            return false;
        }
        admitted[id] = true;
    }
    if (std::find(admitted.begin(), admitted.end(), true) != admitted.end())
    {
        roots = std::move(admitted);
        return true;
    }
    failure = {DiagnosticCode::Unsupported, {}, "No exact APMI Attach dispatch root"};
    return false;
}

bool QualifyApmiRaster(const Plan& plan, std::vector<bool>& rasterChecks, Diagnostic& failure)
{
    const auto& programs = plan.Programs();
    const auto& resources = plan.Resources();
    const auto& config = *plan.Configuration();
    const auto refuse = [&](const SourceLocation& source, const char* reason) {
        failure = {DiagnosticCode::Unsupported, source, reason}; return false;
    };
    std::vector<bool> vertexAliases(resources.size()), outputs(resources.size());
    for (const auto& spec : plan.Computes()) if (spec.mode == ComputeMode::ApmiSkin)
    {
        if (spec.output >= resources.size() || outputs[spec.output])
            return refuse(spec.source, "APMI Skin requires a distinct scalar output per vertex pair");
        outputs[spec.output] = true;
        for (const auto alias : {spec.apmiPosition, spec.apmiPrevious})
        {
            if (alias >= resources.size() || resources[alias].kind != ResourceKind::VertexCopyBuffer || vertexAliases[alias])
                return refuse(spec.source, "APMI Skin requires exclusive current/previous vertex aliases");
            vertexAliases[alias] = true;
        }
    }
    constexpr unsigned SkinEffect = 1, ConstantEffect = 2, MaterialEffect = 4;
    std::vector<std::array<unsigned, 2>> localEffects(programs.size());
    for (Id id = 0; id < programs.size(); ++id)
    {
        const auto& program = programs[id];
        for (unsigned phase = 0; phase < program.commands.size(); ++phase)
        {
            auto& effects = localEffects[id][phase];
            for (const auto& command : program.commands[phase])
            {
                if (command.op == CommandOp::Compute && plan.Computes()[command.index].mode == ComputeMode::ApmiSkin)
                    effects |= SkinEffect;
                if (command.op == CommandOp::ReferenceConstantIdentity && program.kind != ProgramKind::Present)
                    effects |= ConstantEffect;
                if (command.op == CommandOp::ApmiMaterialCapture || command.op == CommandOp::ApmiMaterialBegin || command.op == CommandOp::ApmiMaterialEnd)
                    effects |= MaterialEffect;
                for (const auto expression : command.expressions) if (expression != InvalidId)
                    if (std::any_of(plan.Expressions()[expression].code.begin(), plan.Expressions()[expression].code.end(),
                        [](const ExprToken& token) { return token.op == ExprOp::ConstantIdentityTest; })) effects |= ConstantEffect;
            }
            for (const auto& command : program.commands[phase])
                if (command.op == CommandOp::CopyBuffer && resources[command.destination.index].kind == ResourceKind::VertexCopyBuffer &&
                    (phase || !(effects & SkinEffect) || program.kind != ProgramKind::Compute || !vertexAliases[command.destination.index]))
                    return refuse(command.source, "Vertex copy must belong to its APMI Skin PRE producer");
        }
    }
    std::vector<std::array<int, 2>> memo(programs.size(), {-1, -1});
    const auto closure = [&](auto&& self, Id id, unsigned phase) -> unsigned {
        auto& cached = memo[id][phase];
        if (cached >= 0) return static_cast<unsigned>(cached);
        auto effects = localEffects[id][phase];
        for (const auto& command : programs[id].commands[phase]) if (command.op == CommandOp::Run)
        {
            const auto kind = programs[command.index].kind;
            const bool paired = command.together || kind == ProgramKind::RasterCustom ||
                kind == ProgramKind::SoftwareMouse || kind == ProgramKind::SoftwareMouseBW;
            effects |= paired ? self(self, command.index, 0) | self(self, command.index, 1) : self(self, command.index, phase);
        }
        cached = static_cast<int>(effects);
        return effects;
    };
    const auto indexCheck = [](const Command& command) {
        return command.op == CommandOp::Check && command.sourceTarget == Target{TargetKind::IndexBuffer, 0} && !command.together;
    };
    const auto branch = [](const Command& command) { return command.op == CommandOp::BranchFalse || command.op == CommandOp::Jump; };
    const auto checkOnly = [&](const Command& command) { return indexCheck(command) || branch(command); };
    const auto sets = [&](const Command& command, float value) {
        if (command.op != CommandOp::Assign) return false;
        const auto& expression = plan.Expressions()[command.expressions[0]].code;
        return expression.size() == 1 && expression.front().op == ExprOp::Literal && expression.front().literal == value;
    };
    const auto rasterIngress = [&](const Program& program) {
        const auto& pre = program.commands[0];
        const auto& post = program.commands[1];
        if (!std::any_of(pre.begin(), pre.end(), indexCheck) || !std::all_of(post.begin(), post.end(), checkOnly)) return false;
        if (std::all_of(pre.begin(), pre.end(), checkOnly)) return true;

        std::vector<bool> scopeInterior(pre.size() + 1);
        for (std::size_t position = 0; position < pre.size(); ++position)
        {
            const auto& command = pre[position];
            if (checkOnly(command)) continue;
            if ((!sets(command, 1.0f) && !sets(command, 2.0f)) || position + 2 >= pre.size() ||
                !indexCheck(pre[position + 1]) || !sets(pre[position + 2], 0.0f) || pre[position + 2].index != command.index)
                return false;
            const auto& variable = plan.Variables()[command.index];
            if (variable.persistent || variable.local || variable.initial != 0.0f) return false;
            scopeInterior[position + 1] = scopeInterior[position + 2] = true;
            position += 2;
        }
        return std::none_of(pre.begin(), pre.end(), [&](const Command& command) {
            return branch(command) && (command.index >= scopeInterior.size() || scopeInterior[command.index]);
        });
    };
    std::vector<bool> admitted(programs.size());
    unsigned selectedEffects = 0;
    for (Id id = 0; id < programs.size(); ++id)
    {
        const auto& program = programs[id];
        if (program.kind != ProgramKind::TextureOverride && program.kind != ProgramKind::ShaderOverride &&
            program.kind != ProgramKind::ShaderRegex && program.kind != ProgramKind::Present) continue;
        const auto* origin = config.RootFor(program.source.file);
        const auto* spec = plan.OverrideForProgram(id);
        const bool selected = origin && config.IsSelectedPackage(*origin) && spec && spec->matchKind == OverrideMatchKind::Hash;
        const auto pre = closure(closure, id, 0), post = closure(closure, id, 1);
        if (post || (pre && (!selected || program.kind != ProgramKind::TextureOverride)))
            return refuse(program.source, "APMI Skin and constant identity require an exact selected raster resource Check in PRE");
        selectedEffects |= pre;
        admitted[id] = selected && program.kind == ProgramKind::ShaderOverride && rasterIngress(program);
    }
    if (plan.Touches().apmiSkin && !(selectedEffects & SkinEffect)) return refuse({}, "No exact APMI Skin raster resource callback");
    if (plan.Touches().apmiMaterial && !(selectedEffects & MaterialEffect)) return refuse({}, "No exact APMI material raster resource callback");
    if (plan.Touches().apmiConstantIdentity && (!(selectedEffects & ConstantEffect) || std::find(admitted.begin(), admitted.end(), true) == admitted.end()))
        return refuse({}, "No exact APMI constant identity raster callback and shader ingress");
    rasterChecks = std::move(admitted);
    return true;
}
#endif

std::pair<const OverrideSpec*, std::size_t> Plan::Candidates(std::uint64_t hash, bool shader) const noexcept
{
    const auto key = std::make_tuple(shader, OverrideMatchKind::Hash, hash);
    const auto first = std::lower_bound(overrides_.begin(), overrides_.end(), key,
        [](const auto& entry, const auto& k) { return std::make_tuple(entry.shader, entry.matchKind, entry.hash) < k; });
    const auto last = std::upper_bound(first, overrides_.end(), key,
        [](const auto& k, const auto& entry) { return k < std::make_tuple(entry.shader, entry.matchKind, entry.hash); });
    return {first == last ? nullptr : &*first, static_cast<std::size_t>(last - first)};
}
std::pair<const OverrideSpec*, std::size_t> Plan::BufferDescriptorCandidates() const noexcept
{
    const auto key = std::make_pair(false, OverrideMatchKind::BufferDescriptor);
    const auto first = std::lower_bound(overrides_.begin(), overrides_.end(), key,
        [](const auto& entry, const auto& k) { return std::make_pair(entry.shader, entry.matchKind) < k; });
    const auto last = std::upper_bound(first, overrides_.end(), key,
        [](const auto& k, const auto& entry) { return k < std::make_pair(entry.shader, entry.matchKind); });
    return {first == last ? nullptr : &*first, static_cast<std::size_t>(last - first)};
}
std::pair<const OverrideSpec*, std::size_t> Plan::TextureDescriptorCandidates() const noexcept
{
    const auto key = std::make_pair(false, OverrideMatchKind::Texture2DDescriptor);
    const auto first = std::lower_bound(overrides_.begin(), overrides_.end(), key,
        [](const auto& entry, const auto& k) { return std::make_pair(entry.shader, entry.matchKind) < k; });
    const auto last = std::upper_bound(first, overrides_.end(), key,
        [](const auto& k, const auto& entry) { return k < std::make_pair(entry.shader, entry.matchKind); });
    return {first == last ? nullptr : &*first, static_cast<std::size_t>(last - first)};
}
} // namespace gimi
