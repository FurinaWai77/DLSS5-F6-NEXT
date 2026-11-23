#include <menu/MiRocketCards.h>
#include <mods/gimi/GimiSelectionPlan.h>
#include <mods/zzmi/ZzmiBuiltin.h>

#include <Windows.h>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace
{
namespace fs = std::filesystem;
using gimi::HostGraphicsApi;
using gimi::runtime::Game;

void Check(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

void Write(const fs::path& file, std::string_view content)
{
    fs::create_directories(file.parent_path());
    std::ofstream stream(file, std::ios::binary);
    stream << content;
    Check(static_cast<bool>(stream), "write Rocket fixture file");
}

gimi::LoadResult LoadChoice(const gimi::runtime::Selection& selection)
{
    gimi::LoadRequest request;
    if (const auto* error = gimi::MakeSelectionLoadRequest(selection, HostGraphicsApi::Dx11, request))
        throw std::runtime_error(error);
    return gimi::LoadConfig(request);
}

void CheckComponents()
{
    using namespace gimi::runtime;
    using gimi::Target;
    using gimi::TargetKind;
    Selection choice;
    choice.component = " VS-T127 @Face |ps-t0@Body|vb007@Hair";
    const auto parsed = ParseComponents(choice);
    Check(parsed.error == ComponentError::None && parsed.entries.size() == 3 &&
          parsed.entries[0].component == "face" && parsed.entries[0].target == Target{TargetKind::VertexTexture,127} &&
          parsed.entries[1].target == Target{TargetKind::PixelTexture,0} &&
          parsed.entries[2].target == Target{TargetKind::VertexBuffer,7}, "qualified targets keep stage and index");
    choice.component = "Face|Body";
    choice.trigger = "VS-T127";
    const auto legacy = ParseComponents(choice);
    Check(legacy.error == ComponentError::None && legacy.entries.size() == 2 &&
          legacy.entries.back().target == parsed.entries.front().target, "legacy trigger uses the same target grammar");
    for (const auto* invalid : {"ps-t128@a", "vs-t128@a", "vb8@a", "ib@a|", "ib@a|A", "ib@a|vb0@ A ",
                                "@a", "vs@@a", "|part", "cs-t1@part"})
    {
        choice.component = invalid;
        const auto rejected = ParseComponents(choice);
        Check(rejected.error != ComponentError::None && rejected.entries.empty(), "invalid list produced partial entries");
    }
    choice.component = " \t";
    Check(ParseComponents(choice).error == ComponentError::None && choice.PackageMode(), "blank components select a package");
    choice.entries = {{"Face", "vs-t127"}};
    Check(ParseComponents(choice).error == ComponentError::MixedInput, "structured and serialized selections cannot mix");
    choice.component.clear();
    Check(ParseComponents(choice).entries.at(0).target == parsed.entries[0].target, "structured target matches serialized target");
    choice.entries.clear();
    for (unsigned i = 0; i < MaxComponentSelections; ++i) choice.entries.push_back({std::to_string(i), "ib"});
    Check(ParseComponents(choice).entries.size() == MaxComponentSelections, "64 explicit components accepted");
    choice.entries.push_back({"overflow", "ib"});
    Check(ParseComponents(choice).error == ComponentError::InvalidName, "65th component refused");
    choice.entries.clear();
    choice.component.assign(256, 'x');
    Check(ParseComponents(choice).error == ComponentError::TooLong, "legacy field limit");
    choice.component = "ib@" + std::string(8190, 'x');
    Check(ParseComponents(choice).error == ComponentError::TooLong, "qualified field limit");
}

void CheckPackageRequests(const fs::path& root)
{
    gimi::runtime::Selection choice;
    choice.ini = gimi::PathUtf8(root/"one") + '|' + gimi::PathUtf8(root/"two");
    choice.hostRoot = gimi::PathUtf8(root/"d3dx.ini");
    choice.modsRoot = gimi::PathUtf8(root/"Mods");
    choice.namespaceRoot = gimi::PathUtf8(root);
    const auto library = gimi::PathUtf8(root/"Core.ini");
    for (auto api : {HostGraphicsApi::Dx11, HostGraphicsApi::Dx12})
    {
        choice.component = " \t";
        choice.libraries = library;
        gimi::LoadRequest request;
        Check(!gimi::MakeSelectionLoadRequest(choice, api, request) && request.hostApi == api &&
              request.packages == std::vector<fs::path>{root/"one",root/"two"} && request.libraries.at(0) == root/"Core.ini" &&
              request.modsRoot == root/"Mods" && request.hostRoot == root/"d3dx.ini" && request.namespaceRoot == root,
              "both backends receive the complete ordered request");
        for (unsigned i = 1; i < 16; ++i) choice.libraries += '|' + library;
        Check(!gimi::MakeSelectionLoadRequest(choice, api, request) && request.libraries.size() == 16, "16 libraries accepted");
        choice.libraries += '|' + library;
        Check(gimi::MakeSelectionLoadRequest(choice, api, request) && request.libraries.size() == 16, "invalid request left output intact");
        choice.libraries = "relative.ini";
        Check(gimi::MakeSelectionLoadRequest(choice, api, request), "relative library refused");
        choice.libraries = library + '|';
        Check(gimi::MakeSelectionLoadRequest(choice, api, request), "empty library token refused");
        choice.libraries.clear();
        choice.component = "Face";
        Check(gimi::MakeSelectionLoadRequest(choice, api, request), "multiple packages require package mode");
    }
    choice.ini = gimi::PathUtf8(root/"one");
    gimi::LoadRequest request;
    Check(!gimi::MakeSelectionLoadRequest(choice, HostGraphicsApi::Dx11, request) &&
          gimi::MakeSelectionLoadRequest(choice, HostGraphicsApi::Dx12, request), "explicit components require the DX11 executor");
    choice.component.clear();
    choice.importRoot = choice.hostRoot;
    Check(!gimi::MakeSelectionLoadRequest(choice, HostGraphicsApi::Dx11, request) &&
          gimi::MakeSelectionLoadRequest(choice, HostGraphicsApi::Dx12, request), "legacy state import stays DX11-only");
}

void ClickCard(const std::vector<gimi::RocketPackage>& cards, bool builtIn = false)
{
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(640, 360);
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;

    gimi::runtime::Selection applied;
    ImVec2 click;
    unsigned submissions = 0;
    const auto frame = [&] {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(20, 20));
        ImGui::SetNextWindowSize(ImVec2(600, 320));
        ImGui::Begin("MI test", nullptr, ImGuiWindowFlags_NoTitleBar);
        const auto origin = ImGui::GetCursorScreenPos();
        click = ImVec2(origin.x + 10, origin.y + ImGui::GetFrameHeight() / 2);
        if (const auto* choice = DrawMiRocketCards(cards, applied, "Apply full package", "Selected", builtIn ? "###mi.zzmi.cards" : "###mi.rocket.cards"))
        {
            ++submissions;
            applied = choice->selection;
        }
        ImGui::End();
        ImGui::Render();
    };
    frame();
    io.AddMousePosEvent(click.x, click.y);
    frame();
    Check(!submissions && applied.ini.empty() && !applied.enabled, "opening the cards must not enable or select a MOD");
    io.AddMouseButtonEvent(0, true);
    frame();
    io.AddMouseButtonEvent(0, false);
    frame();
    frame();
    ImGui::DestroyContext();
    Check(submissions == 1 && applied == cards.front().selection, "one full-card click submits the exact selection once");
    Check(applied.enabled && applied.component.empty() && applied.entries.empty(), "the click enables whole-package mode");
    if (builtIn)
    {
        Check(applied == zzmi::PhoenixCardSelection() && applied.hostRoot.empty() && applied.libraries.empty(), "built-in card inherited a file or original host");
        return;
    }
    const auto loaded = LoadChoice(applied);
    Check(loaded && loaded.config->files.size() == 2 && loaded.config->selectedRoots.size() == 1,
          "the submission loads just the chosen package and host");
}
}

int wmain(int argc, wchar_t** argv)
{
    try
    {
        if (argc == 2)
        {
            SetEnvironmentVariableW(L"HYSX_ROCKET_CONFIG", nullptr);
            const auto packages = gimi::DiscoverRocketPackages(Game::StarRail, HostGraphicsApi::Dx11);
            const auto expected = fs::weakly_canonical(argv[1]);
            for (const auto& card : packages)
            {
                if (fs::weakly_canonical(fs::u8path(card.selection.ini)) != expected) continue;
                const auto loaded = LoadChoice(card.selection);
                Check(loaded && loaded.config->selectedRoots.size() == 1, "the actual Rocket card loads one original package");
                std::cout << "PASS real Rocket catalog: " << card.name << ", " << loaded.config->files.size()
                          << " input INIs\n";
                return 0;
            }
            throw std::runtime_error("actual Rocket package card not discovered without history or environment override");
        }

        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        CheckComponents();
        CheckPackageRequests(fs::temp_directory_path());
        std::cout << "PASS component bindings and DX11/DX12 package requests\n";
        Check(zzmi::PhoenixCardAvailable(Game::ZenlessZoneZero, HostGraphicsApi::Dx12) &&
              !zzmi::PhoenixCardAvailable(Game::StarRail, HostGraphicsApi::Dx12) &&
              !zzmi::PhoenixCardAvailable(Game::ZenlessZoneZero, HostGraphicsApi::Dx11), "built-in card shown on wrong route");
        ClickCard({{"Phoenix", zzmi::PhoenixCardSelection()}}, true);
        std::cout << "PASS ZZZ native card: no default selection, one click submits the standalone built-in package\n";
        const auto backing = fs::temp_directory_path() / ("f6-rocket-cards-" + std::to_string(stamp)) / "backing";
        const auto mods = backing / "Mods/SR";
        const auto host = backing / "Config/SR/d3dx.ini";
        const auto first = mods / L"A-晴歌";
        const auto second = mods / "B-Variant";
        Write(backing / "config.ini", "");
        Write(host, "[Loader]\ntarget=StarRail.exe\nmodule=d3d11.dll\n[Include]\n"
                    "include_recursive=../../Mods/SR\nexclude_recursive=disabled*\nexclude_recursive=desktop.ini\n");
        Write(first / "nested/mesh.INI", "[Constants]\nglobal $appearance=1\n");
        Write(second / "mesh.ini", "[Constants]\nglobal $appearance=2\n");
        Write(mods / "DISABLED Hidden/mesh.ini", "[Constants]\n");
        Write(mods / "Empty/thumbnail.jpg", "");
        Write(mods / "Excluded/DISABLED Nested/mesh.ini", "[Constants]\n");
        Write(mods / "Metadata/desktop.ini", "");
        const auto config = backing / "config.ini";
        Check(SetEnvironmentVariableW(L"HYSX_ROCKET_CONFIG", config.c_str()) != 0, "set test-process Rocket location");
        Check(gimi::DiscoverRocketPackages(Game::Genshin, HostGraphicsApi::Dx11).empty(), "no packages from a different game");
        Check(gimi::DiscoverRocketPackages(Game::StarRail, HostGraphicsApi::Dx12).empty(), "no cards for a mismatched host API");
        const auto scan = gimi::RocketCatalogScan::Start(Game::StarRail, HostGraphicsApi::Dx11, {});
        Check(scan->Matches(Game::StarRail, HostGraphicsApi::Dx11, {}) &&
              !scan->Matches(Game::StarRail, HostGraphicsApi::Dx11, host) &&
              !scan->Matches(Game::ZenlessZoneZero, HostGraphicsApi::Dx11, {}) &&
              !scan->Matches(Game::StarRail, HostGraphicsApi::Dx12, {}), "catalog results include game, API and host identity");
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (!scan->Packages() && std::chrono::steady_clock::now() < deadline) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        const auto* packages = scan->Packages();
        Check(packages && packages->size() == 2, "only enabled folders containing a real INI become cards without history");
        Check(packages->front().name == gimi::PathUtf8(first.filename()), "preserve the Unicode Rocket folder label");
        const auto& selection = packages->front().selection;
        Check(fs::weakly_canonical(fs::u8path(selection.ini)) == fs::weakly_canonical(first) &&
              selection.hostRoot == gimi::PathUtf8(host) && selection.modsRoot == gimi::PathUtf8(mods),
              "compose package, original INI and Mods root into one selection");
        ClickCard(*packages);

        fs::remove(host);
        Check(gimi::DiscoverRocketPackages(Game::StarRail, HostGraphicsApi::Dx11).empty(), "no cards without the original host");
        std::cout << "PASS Rocket cards: background discovery, exclusions, Unicode label, single click, whole-package loading\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL Rocket cards: " << error.what() << '\n';
        return 1;
    }
}
