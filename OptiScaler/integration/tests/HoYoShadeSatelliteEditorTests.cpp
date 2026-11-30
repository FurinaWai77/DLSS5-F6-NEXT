#include "../HoYoShadeCorePaths.h"
#include "../HoYoShadeEditorRuntime.h"
#include <cstdio>
#include <stdexcept>

namespace Editor = HoYoShade::Editor;
namespace fs = std::filesystem;
using HoYoShade::OwnedRuntime::Binding;
using Status = Editor::SatellitePresetStatus;

namespace
{
void Check(bool condition, const char* description)
{
    if (!condition) throw std::runtime_error(description);
}

void Write(const fs::path& path, const char* data)
{
    std::ofstream file(path, std::ios::binary);
    file << data;
    file.close();
    Check(bool(file), "write fixture");
}

std::string Read(const fs::path& path)
{
    std::ifstream file(path, std::ios::binary);
    Check(bool(file), "read fixture");
    return std::string(std::istreambuf_iterator<char>(file), {});
}

fs::path LivePath(const Binding& binding)
{
    CSimpleIniA settings(true);
    Check(Editor::ReadIni(settings, fs::u8path(binding.configPathUtf8)), "read private config");
    const auto path = fs::u8path(settings.GetValue("GENERAL", "PresetPath", ""));
    Check(path.is_absolute() && path.filename() == L"Live.ini", "private absolute preset path");
    Check(path.parent_path() == fs::u8path(binding.configPathUtf8).parent_path(), "private config and preset share a directory");
    Check(fs::u8path(settings.GetValue("ADDON", "AddonPath", "")) == path.parent_path(), "private add-on directory");
    return path;
}

double Value(const fs::path& path)
{
    CSimpleIniA preset(true);
    Check(Editor::ReadIni(preset, path), "read lane preset");
    return preset.GetDoubleValue("Probe.fx", "Intensity", -1.0);
}

struct Runtime {
    fs::path path;
    HoYoShade::Selection::EventState events;
    unsigned switches = 0, reloads = 0;
    bool veto = false, immediateReload = false;

    auto Events() const { return events; }
    auto Path() const { return path; }
    void EmitReload()
    {
        events.reloadRevision = events.topology = ++events.revision;
        events.reloadObserved = true;
    }
    void Switch(const std::string& next)
    {
        ++switches;
        events.topology = events.presetRevision = ++events.revision;
        if (veto) return;
        path = fs::u8path(next);
        if (immediateReload) EmitReload();
    }
    void Reload() { ++reloads; }
};

void TestSwitch(const fs::path& live)
{
    Runtime runtime{live};
    Editor::Detail::SatellitePreset lane(live, 1, false);
    CSimpleIniA latest(true);
    Check(Editor::ReadIni(latest, live), "read starting private draft");
    Check(lane.Advance(runtime, {&latest, 1}) == Status::Pending, "no init evidence");
    runtime.events.topology = ++runtime.events.revision;
    Check(lane.Advance(runtime, {&latest, 1}) == Status::Pending, "init alone is not loaded");
    runtime.EmitReload();
    Check(lane.Advance(runtime, {&latest, 1}) == Status::Ready, "init with matching loaded path");
    runtime.Switch(HoYoShade::Selection::Utf8(live));
    Check(lane.Advance(runtime, {&latest, 1}) == Status::Pending, "same-path preset event is not a completed reload");
    runtime.EmitReload();
    Check(lane.Advance(runtime, {&latest, 1}) == Status::Ready, "same private preset can finish late initialization");
    runtime.switches = 0;
    latest.SetDoubleValue("Probe.fx", "Intensity", 0.75);
    Check(lane.Advance(runtime, {&latest, 2}) == Status::Pending, "edit stages one fresh path");
    Check(runtime.switches == 1 && runtime.reloads == 1 && runtime.path != live, "one switch and one deferred reload");
    Check(Value(runtime.path) == 0.75 && Value(live) == 0.5, "new value does not overwrite cached old preset");
    Check(lane.Advance(runtime, {&latest, 2}) == Status::Pending, "old reload and request callback alone cannot resume");
    runtime.EmitReload();
    Check(lane.Advance(runtime, {&latest, 1}) == Status::Pending, "no reversion to older edit");
    Check(lane.Advance(runtime, {&latest, 2}) == Status::Ready, "later matching reload resumes");
    Check(lane.Advance(runtime, {&latest, 2}) == Status::Ready && runtime.switches == 1 && runtime.reloads == 1,
        "steady revision performs no switch or reload");

    runtime.immediateReload = true;
    Check(lane.Advance(runtime, {&latest, 3}) == Status::Pending, "synchronous reload still yields switching tick");
    Check(lane.Advance(runtime, {&latest, 3}) == Status::Ready && runtime.reloads == 1, "no extra reload after synchronous reload");
    const auto old = runtime.path;
    runtime.veto = true;
    Check(lane.Advance(runtime, {&latest, 4}) == Status::Unavailable, "preset event can precede a rejected switch");
    Check(lane.Advance(runtime, {&latest, 4}) == Status::Unavailable && runtime.switches == 3 && runtime.path == old,
        "rejected switch is not retried or rendered as the old edit");

    runtime.veto = runtime.immediateReload = false;
    Check(lane.Advance(runtime, {&latest, 5}) == Status::Pending, "newer edit can replace rejected edit");
    Check(lane.Advance(runtime, {&latest, 6}) == Status::Pending && runtime.switches == 5,
        "newer edit can supersede pending edit without resuming stale drawing");
    runtime.EmitReload();
    Check(lane.Advance(runtime, {&latest, 6}) == Status::Ready, "latest edit confirms");
    runtime.Switch(HoYoShade::Selection::Utf8(live));
    Check(lane.Advance(runtime, {&latest, 6}) == Status::Unavailable, "unexpected external switch revokes approval");
}

void TestPrivateFiles()
{
    HoYoShade::Selection::Files fixture{Editor::PrivateDirectory(fs::temp_directory_path(), L"F6-HoYoShade-Satellite-Test-")};
    Check(!fixture.directory.empty(), "create isolated input directory");
    const auto base = fixture.directory / L"base";
    const auto profile = fixture.directory / L"profile";
    fs::create_directory(base);
    fs::create_directory(profile);
    const auto config = profile / L"ReShade.ini";
    const auto seed = base / L"Preset.ini";
    const auto decoy = profile / L"Preset.ini";
    const auto userPreset = profile / L"Saved.ini";
    const char* ini = "[GENERAL]\nEffectSearchPaths=.\nTextureSearchPaths=.\nPresetPath=./Preset.ini\n";
    const char* seedText = "Techniques=Probe@Probe.fx\n[Probe.fx]\nIntensity=0.25\n";
    const char* savedText = "Techniques=Probe@Probe.fx\n[Probe.fx]\nIntensity=0.375\n";
    Write(config, ini);
    Write(seed, seedText);
    Write(decoy, "Techniques=Wrong@Wrong.fx\n");
    Write(userPreset, savedText);

    auto pathLane = Editor::SatelliteMirror::Prepare(config, base);
    Binding pathBinding;
    Check(pathLane.Configure(pathBinding) && Value(LivePath(pathBinding)) == 0.25, "fixture preset is relative to the supplied base");
    auto bundleLane = Editor::SatelliteMirror::Prepare(config, base, Editor::AssetLayout::DllBundle);
    Binding bundleBinding;
    Check(bundleLane.Configure(bundleBinding) && Value(LivePath(bundleBinding)) == 0.25, "bundle relative preset uses the same seed");
    Check(!Editor::SatelliteMirror::Prepare(config, profile / L"missing", Editor::AssetLayout::DllBundle), "missing bundle assets rejected");

    Editor::Controller editor;
    Check(!editor.ReadSatelliteDraft().preset && !editor.ReadSatelliteDraft().revision, "absent workspace has no mirror revision");
    editor.workspace = Editor::Workspace::Prepare(config, base, userPreset);
    Check(editor.workspace.files && editor.workspace.draft->GetDoubleValue("Probe.fx", "Intensity") == 0.375,
        "primary workspace prefers saved user preset over original seed");
    editor.workspace.draft->SetDoubleValue("Probe.fx", "Intensity", 0.5);
    Binding firstBinding, secondBinding;
    auto firstLane = Editor::SatelliteMirror::Prepare(editor.workspace, editor.ReadSatelliteDraft());
    auto secondLane = Editor::SatelliteMirror::Prepare(editor.workspace, editor.ReadSatelliteDraft());
    Check(firstLane.Configure(firstBinding) && secondLane.Configure(secondBinding), "bind independent editor lane owners");
    const auto first = LivePath(firstBinding), second = LivePath(secondBinding);
    Check(first.parent_path() != second.parent_path() && first.parent_path() != editor.workspace.files->directory,
        "lanes own distinct private files");
    Check(Value(first) == 0.5 && Value(second) == 0.5, "clones latest in-memory draft, not saved or initial files");
    TestSwitch(first);
    Check(Value(second) == 0.5, "editing one lane does not rewrite its sibling");
    Check(Read(config) == ini && Read(seed) == seedText && Read(userPreset) == savedText, "user files unchanged");

    auto runtimeLifetime = firstBinding.configLifetime;
    firstLane = {};
    firstBinding = {};
    Check(fs::exists(first) && fs::exists(first.parent_path() / L"Live-6.ini"), "runtime lifetime retains all private preset versions");
    runtimeLifetime.reset();
    Check(!fs::exists(first.parent_path()) && fs::exists(second), "last runtime owner removes only its lane directory");

    // LauncherConfig & ExistingCore relative path resolution tests.
    const auto gameDir = fixture.directory / L"game";
    const auto coreDir = fixture.directory / L"hub_core";
    fs::create_directory(gameDir);
    fs::create_directory(coreDir);
    const auto coreDll = coreDir / L"ReShade64.dll";
    const auto gameIni = gameDir / L"ReShade.ini";
    const auto coreIni = coreDir / L"ReShade.ini";
    Write(coreDll, "core-stub");
    const auto missingMatch = HoYoShade::CorePaths::LauncherConfig(gameDir, coreDll);
    Check(missingMatch.status == HoYoShade::CorePaths::LauncherConfigStatus::Missing && missingMatch.config.empty(),
        "LauncherConfig returns Missing when neither game nor core ini exists");

    const char* relIni =
        "[ADDON]\n"
        "AddonPath=D:\\Launcher\\Addons\n"
        "LoadFromDllMain=foo.addon64\n"
        "[GENERAL]\n"
        "EffectSearchPaths=.\\reshade-shaders\\Shaders\\**,Shaders\n"
        "TextureSearchPaths=.\\reshade-shaders\\Textures\\**\n";
    Write(coreIni, relIni);
    const auto fallbackMatch = HoYoShade::CorePaths::LauncherConfig(gameDir, coreDll);
    Check(fallbackMatch.status == HoYoShade::CorePaths::LauncherConfigStatus::Found &&
        fallbackMatch.coreFallback && fallbackMatch.config == coreIni,
        "LauncherConfig falls back to core directory ini when game ini is absent");

    fs::create_directory(gameIni);
    const auto dirErrorMatch = HoYoShade::CorePaths::LauncherConfig(gameDir, coreDll);
    Check(dirErrorMatch.status == HoYoShade::CorePaths::LauncherConfigStatus::AccessError &&
        dirErrorMatch.config == gameIni && !dirErrorMatch.coreFallback,
        "LauncherConfig does not silently fall back when game ini path is an access error");
    fs::remove(gameIni);

    Write(gameIni, "[GENERAL]\n");
    const auto gameMatch = HoYoShade::CorePaths::LauncherConfig(gameDir, coreDll);
    Check(gameMatch.status == HoYoShade::CorePaths::LauncherConfigStatus::Found &&
        !gameMatch.coreFallback && gameMatch.config == gameIni,
        "LauncherConfig prefers game ini when both game and core ini exist");

    auto existingWorkspace = Editor::Workspace::Prepare(
        coreIni, coreDir, fixture.directory / L"unused_saved.ini", Editor::AssetLayout::ExistingCore, coreDir, true);
    Check(bool(existingWorkspace.files), "ExistingCore workspace prepares cleanly");
    CSimpleIniA materializedIni(true);
    Check(Editor::ReadIni(materializedIni, existingWorkspace.config), "read materialized ExistingCore ini");
    Check(fs::u8path(materializedIni.GetValue("ADDON", "AddonPath", "")) == existingWorkspace.files->directory &&
        *materializedIni.GetValue("ADDON", "LoadFromDllMain", "nonempty") == '\0',
        "ExistingCore fallback isolates shared launcher addons to private directory");
    const auto effPaths = Editor::SplitList(materializedIni.GetValue("GENERAL", "EffectSearchPaths", ""));
    const auto texPaths = Editor::SplitList(materializedIni.GetValue("GENERAL", "TextureSearchPaths", ""));
    Check(effPaths.size() == 2 && fs::u8path(effPaths[0]).is_absolute() && fs::u8path(effPaths[1]).is_absolute(),
        "ExistingCore rewrites relative EffectSearchPaths to absolute paths");
    Check(effPaths[0] == HoYoShade::Selection::Utf8((coreDir / L"reshade-shaders" / L"Shaders" / L"**").lexically_normal()),
        "ExistingCore EffectSearchPaths first entry resolved against base");
    Check(effPaths[1] == HoYoShade::Selection::Utf8((coreDir / L"Shaders").lexically_normal()),
        "ExistingCore EffectSearchPaths second entry resolved against base");
    Check(texPaths.size() == 1 && texPaths[0] == HoYoShade::Selection::Utf8((coreDir / L"reshade-shaders" / L"Textures" / L"**").lexically_normal()),
        "ExistingCore rewrites relative TextureSearchPaths against base");
    Check(Read(coreIni) == relIni, "original launcher core ReShade.ini remains untouched");
}
}

int main()
{
    try {
        TestPrivateFiles();
        std::puts("HoYoShade satellite editor: passed");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
