#include "GimiHostConfig.h"

#include <algorithm>
#include <charconv>
#include <iterator>
#include <set>

namespace gimi
{
namespace
{
struct HostFailure { Diagnostic diagnostic; };

[[noreturn]] void Fail(DiagnosticCode code, const SourceLocation& source, std::string message)
{
    throw HostFailure{{code, source, std::move(message)}};
}

void Adapt(Config& config, HostGraphicsApi api)
{
    auto& host = config.host;
    const auto boolean = [](const ConfigEntry& entry) {
        const auto value = LowerAscii(Trim(entry.value));
        if (value != "0" && value != "1" && value != "true" && value != "false")
            Fail(DiagnosticCode::InvalidSyntax, entry.source, "Host boolean requires 0/1/false/true: " + entry.key);
        return value == "1" || value == "true";
    };
    const auto integer = [](const ConfigEntry& entry, int minimum, int maximum) {
        int value = 0;
        const auto text = Trim(entry.value);
        const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
        if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() || value < minimum || value > maximum)
            Fail(DiagnosticCode::InvalidSyntax, entry.source, "Host integer outside supported range: " + entry.key);
        return value;
    };
    const auto root = LowerAscii(PathUtf8(host.rootIni));
    for (const auto& section : config.sections)
        if (section.canonicalName == "loader" && LowerAscii(PathUtf8(section.source.file)) == root)
            for (const auto& entry : section.entries)
                if (entry.key == "target")
                {
                    const auto target = Trim(entry.value);
                    host.targetGame = runtime::GameFromExecutable(std::wstring(target.begin(), target.end()));
                }
    const bool apmi = api == HostGraphicsApi::Dx11 && host.targetGame == runtime::Game::AzurPromilia;
    bool hasModule = false;
    for (auto& section : config.sections)
    {
        if (LowerAscii(PathUtf8(section.source.file)) != root) continue;
        const auto name = LowerAscii(section.name);
        const bool hostSection = name == "loader" || name == "hunting" || name == "system" ||
            name == "device" || name == "stereo" || name == "rendering" ||
            name == "profile" || name == "logging" || name == "input";
        if (!hostSection) continue;
        std::set<std::string> seen;
        for (const auto& entry : section.entries)
        {
            if (!entry.hasEquals || !seen.insert(entry.key).second)
                Fail(DiagnosticCode::InvalidSyntax, entry.source, "Ambiguous host setting: " + entry.key);
            const auto value = LowerAscii(Trim(entry.value));
            std::string mapping;
            HostSettingKind kind = HostSettingKind::Native;
            const auto fixed = [&](std::string_view expected, const char* meaning) {
                if (value != expected)
                    Fail(DiagnosticCode::Unsupported, entry.source, "F6 host requires " + name + "." + entry.key +
                        "=" + std::string(expected) + "; implement the corresponding native owner before importing this value");
                mapping = meaning;
            };
            if (name == "loader")
            {
                if (entry.key == "target")
                {
                    if (host.targetGame == runtime::Game::Unknown)
                        Fail(DiagnosticCode::Unsupported, entry.source, "Host target is not a supported MI executable");
                    mapping = "MI executable admission; Runtime must match the actual game; no process is launched";
                }
                else if (entry.key == "module")
                {
                    if (api == HostGraphicsApi::Dx12) fixed("d3d12.dll", "native DX12 source queue and indexed mesh executor");
                    else fixed("d3d11.dll", "source DX11 backend; existing Opt device/capture only");
                    hasModule = true;
                }
                else if (entry.key == "require_admin")
                { boolean(entry); kind = HostSettingKind::SourceTool; mapping = "original launcher privilege request; F6 never elevates"; }
                else if (entry.key == "loader" || entry.key == "launch")
                { kind = HostSettingKind::SourceTool; mapping = "original launcher metadata; never executed by native import"; }
            }
            else if (api == HostGraphicsApi::Dx12)
                Fail(DiagnosticCode::Unsupported, entry.source, "Unmapped native DX12 host setting: " + name + "." + entry.key);
            else if (name == "hunting")
            {
                if (entry.key == "hunting" && apmi && value == "1")
                { kind = HostSettingKind::SourceTool; mapping = "APMI standalone hunting UI and hotkeys are not installed in F6"; }
                else if (entry.key == "hunting") fixed("0", "hunting disabled; native import installs no hunting owner");
                else
                {
                    static constexpr std::string_view controls[] = {
                        "marking_mode", "next_marking_mode", "marking_actions", "previous_pixelshader", "next_pixelshader", "mark_pixelshader",
                        "previous_vertexshader", "next_vertexshader", "mark_vertexshader", "previous_indexbuffer", "next_indexbuffer", "mark_indexbuffer",
                        "previous_vertexbuffer", "next_vertexbuffer", "mark_vertexbuffer", "previous_vertexbuffer_slot", "next_vertexbuffer_slot",
                        "previous_computeshader", "next_computeshader", "mark_computeshader",
                        "previous_geometryshader", "next_geometryshader", "mark_geometryshader", "previous_domainshader", "next_domainshader", "mark_domainshader",
                        "previous_hullshader", "next_hullshader", "mark_hullshader", "done_hunting", "toggle_hunting", "analyse_frame", "analyse_options",
                        "repeat_rate", "verbose_overlay", "take_screenshot", "reload_fixes", "reload_config", "wipe_user_config", "show_original",
                        "monitor_performance", "freeze_performance_monitor", "monitor_performance_interval"};
                    if (entry.key == "overlay_buffer_hash_lifetime")
                    { integer(entry, 0, INT_MAX); kind = HostSettingKind::SourceTool; mapping = "original hunting overlay hash lifetime; no hunting overlay is installed"; }
                    else if (std::find(std::begin(controls), std::end(controls), entry.key) != std::end(controls))
                    { kind = HostSettingKind::SourceTool; mapping = "original debug-host control; F6 menu owns reload/disable/diagnostics, original key is not installed"; }
                }
            }
            else if (name == "system")
            {
                if (entry.key == "check_foreground_window") fixed("1", "existing HWND-bound KeyboardFrame focus admission");
                else if (entry.key == "skip_early_includes_load") fixed("1", "immutable import at existing Present preparation");
                else if (entry.key == "dll_initialization_delay" || entry.key == "config_initialization_delay") fixed("0", "no additional initialization delay");
                else if (entry.key == "settings_auto_save_interval")
                { host.saveIntervalSeconds = integer(entry, -1, 86400); mapping = "native per-session persistent-state save interval; -1 disables timed saves"; }
                else if (entry.key == "load_library_redirect")
                { fixed("2", "original loader policy; no library redirection or secondary core in F6"); kind = HostSettingKind::SourceTool; }
                else if (entry.key == "allow_check_interface" || entry.key == "allow_create_device" || entry.key == "allow_platform_update")
                { fixed("1", "original proxy creation policy; F6 uses its existing game device owner"); kind = HostSettingKind::SourceTool; }
                else if (entry.key == "screen_width" || entry.key == "screen_height")
                { if (!apmi || value != "-1") integer(entry, entry.key == "screen_width" ? 640 : 480, entry.key == "screen_width" ? 15360 : 8640);
                  kind = HostSettingKind::SourceTool; mapping = "original host fallback dimensions retained; native HWND/Mouse values remain real and never substituted"; }
                else if (entry.key == "clear_unknown_settings")
                { boolean(entry); kind = HostSettingKind::SourceTool; mapping = "original XXMI sidecar maintenance; F6 retains unknown values in its independent append-only state"; }
            }
            else if (name == "device")
            {
                if (entry.key == "hide_cursor" || entry.key == "cursor_upscaling_bypass")
                { boolean(entry); mapping = "R1045 native input/cursor owner on actual client pixels"; }
                else if (entry.key == "upscaling") fixed("0", "unvirtualized real client coordinates; no SCREEN_UPSCALING hook");
                else if (entry.key == "force_stereo") fixed("0", "mono native device; no stereo owner");
                else if (entry.key == "full_screen")
                { fixed("0", "original window-creation preference; F6 retains the actual game-owned swapchain without changing its mode"); kind = HostSettingKind::SourceTool; }
                else if (entry.key == "get_resolution_from") fixed("swap_chain", "real swapchain resolution used by capture and texture identity");
            }
            else if (name == "stereo")
            {
                if (entry.key == "automatic_mode" || entry.key == "unlock_separation" || entry.key == "unlock_convergence" ||
                    entry.key == "create_profile" || entry.key == "force_no_nvapi")
                    fixed("0", "stereo behavior disabled; no native stereo/driver profile modifications");
            }
            else if (name == "rendering")
            {
                if (entry.key == "shader_hash") fixed("3dmigoto", "existing authentic unseeded FNV-1 shader identity");
                else if (entry.key == "ini_params") fixed("120", "existing complete immutable IniParams t120 pages");
                else if (entry.key == "texture_hash" || entry.key == "track_texture_updates" || entry.key == "track_region_hashes")
                    fixed("0", "existing capture creation identity policy; no per-draw hash/readback");
                else if (entry.key == "track_implicit_index_buffers")
                { boolean(entry); mapping = "native indexed draws query the actual IA binding, including a still-bound earlier IB; no null-to-previous rebind"; }
                else if (entry.key == "allow_buffer_resize")
                { host.allowBufferResize = boolean(entry); mapping = "existing creation-time CompileBufferResizeRules admission"; }
                else if (entry.key == "rasterizer_disable_scissor" || entry.key == "fix_sv_position") fixed("0", "no global raster/shader transformation");
                else if (entry.key == "stereo_params") fixed("-1", "no stereo parameter SRV");
                else if (entry.key == "recursive_include") fixed("1", "bounded source include resolver inside each original library authority");
                else if (entry.key == "assemble_signature_comments" || entry.key == "disassemble_undecipherable_custom_data" || entry.key == "patch_assembly_cb_offsets")
                    fixed("1", "existing exact supported shader transformations preserve real original DXBC signatures; unsupported shader grammar still rejects");
                else if (entry.key == "cache_shaders" || entry.key == "export_fixed" || entry.key == "export_shaders" ||
                         entry.key == "export_hlsl" || entry.key == "export_binary" || entry.key == "dump_usage")
                { fixed("0", "original disk cache/export disabled; native immutable preload remains bounded"); kind = HostSettingKind::Inactive; }
                else if (entry.key == "override_directory" || entry.key == "cache_directory" || entry.key == "storage_directory")
                { kind = HostSettingKind::SourceTool; mapping = "original debug/cache path; never discovery, write authority, or automatic ShaderFixes import"; }
            }
            else if (name == "logging")
            {
                if (entry.key == "log_level")
                {
                    if (value != "disabled" && value != "none" && !(apmi && value == "warning"))
                        Fail(DiagnosticCode::Unsupported, entry.source, "Unsupported standalone host log level: " + value);
                    kind = HostSettingKind::SourceTool; mapping = "standalone host log level; F6 keeps its own diagnostics";
                }
                else if (entry.key == "unbuffered" && apmi && value == "1")
                { kind = HostSettingKind::SourceTool; mapping = "standalone host file buffering; F6 does not open its log"; }
                else if (entry.key == "show_warnings")
                { boolean(entry); kind = HostSettingKind::SourceTool; mapping = "original warning overlay; F6 reports its own compiler and runtime diagnostics"; }
                else if (entry.key == "calls" || entry.key == "input" || entry.key == "debug" || entry.key == "unbuffered" ||
                    entry.key == "force_cpu_affinity" || entry.key == "convergence" || entry.key == "separation" ||
                    entry.key == "debug_locks" || entry.key == "crash")
                    fixed("0", "original API logging/OS debugging side effects disabled");
            }
            else if (name == "input")
            {
                if (entry.key == "input") { host.inputEnabled = boolean(entry); mapping = "native initial key-disable state; does not enable MOD selection"; }
                else if (entry.key == "toggle_input")
                { fixed("ctrl alt shift vk_end", "same-owner KeyboardFrame rising edge, no second input hook"); host.toggleInput = true; }
                else if (entry.key == "input_disable_mode")
                {
                    if (value != "mods" && value != "all") Fail(DiagnosticCode::Unsupported, entry.source, "Native input_disable_mode supports mods/all only");
                    host.disableAllInput = value == "all"; mapping = "original recursive-MOD versus core-library key scope; core cycles remain active in mods scope";
                }
            }
            if (mapping.empty())
                Fail(DiagnosticCode::Unsupported, entry.source, "Unsupported native host setting " + name + "." + entry.key +
                    "; add a real native mapping before importing it (no field is discarded)");
            host.settings.push_back({entry.source, name, entry.key, entry.value, std::move(mapping), kind});
        }
        section.adaptedHost = true;
    }
    if (api == HostGraphicsApi::Dx12 && !hasModule)
        Fail(DiagnosticCode::MissingDependency, {host.rootIni, 1}, "Native DX12 HostRoot requires [Loader] module=d3d12.dll");
}
}

std::optional<Diagnostic> AdaptHostConfig(Config& config, HostGraphicsApi api)
{
    try { Adapt(config, api); return std::nullopt; }
    catch (const HostFailure& failure) { return failure.diagnostic; }
}
}
