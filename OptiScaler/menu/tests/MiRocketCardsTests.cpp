#include <menu/MiRocketCards.h>
#include <mods/gimi/GimiSelectionPlan.h>
#include <mods/gimi/GimiUserState.h>
#ifdef F6_MI_HOST
#include <mods/MiAsiApi.h>
#endif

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

std::shared_ptr<const gimi::RocketCatalogScan> Scan(Game game, HostGraphicsApi api, const fs::path& root,
                                                  gimi::ModCatalogSource source = gimi::ModCatalogSource::Xxmi)
{
    auto scan = gimi::RocketCatalogScan::Start(game, api, {}, root, source);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!scan->Packages() && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    Check(scan->Packages() != nullptr, "ZZZ catalog worker finished");
    return scan;
}

void CheckModTexture(const std::string& mod)
{
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(640, 360);
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    MiPreviewCache::detail::Cache cache;
    const auto query = [&] {
        ImGui::NewFrame();
        const auto preview = cache.Query(mod);
        ImGui::EndFrame();
        return preview;
    };
    const auto upload = [&]() -> ImTextureData* {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (std::chrono::steady_clock::now() < deadline)
        {
            query();
            for (auto* texture : GImGui->UserTextures)
                if (texture->Status == ImTextureStatus_WantCreate)
                {
                    Check(texture->Pixels != nullptr && texture->Width == 1 && texture->Height == 1,
                          "decoded thumbnail reached the backend");
                    texture->SetTexID(1);
                    texture->SetStatus(ImTextureStatus_OK);
                    return texture;
                }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        throw std::runtime_error("timed out waiting for the thumbnail texture");
    };
    auto* texture = upload();
    Check(query().state == MiPreviewCache::LookupResult::State::Ready && !texture->Pixels,
          "the uploaded texture releases staging pixels");
    texture->SetTexID(ImTextureID_Invalid);
    texture->SetStatus(ImTextureStatus_Destroyed);
    Check(query().state == MiPreviewCache::LookupResult::State::Loading, "a destroyed renderer texture is requested again");
    texture = upload();
    Check(query().state == MiPreviewCache::LookupResult::State::Ready, "recreated renderer can show the thumbnail again");
    cache.Clear();
    Check(texture->Status == ImTextureStatus_OK, "clearing after drawing keeps this frame's texture usable");
    ImGui::NewFrame(); cache.BeginFrame(); ImGui::EndFrame();
    Check(texture->Status == ImTextureStatus_WantDestroy, "retirement advances without querying a card");
    texture->SetTexID(ImTextureID_Invalid);
    texture->SetStatus(ImTextureStatus_Destroyed);
    ImGui::NewFrame(); cache.BeginFrame(); ImGui::EndFrame();
    Check(GImGui->UserTextures.empty(), "retired textures release their cache registration");
    const std::string second = mod + "|" + mod;
    const auto firstDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (GImGui->UserTextures.empty() && std::chrono::steady_clock::now() < firstDeadline) {
        query();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    Check(GImGui->UserTextures.Size == 1, "first thumbnail is awaiting backend receipt");
    const auto start = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - start < std::chrono::milliseconds(120)) {
        ImGui::NewFrame(); cache.BeginFrame();
        cache.Query(mod); cache.Query(second);
        ImGui::EndFrame();
        Check(GImGui->UserTextures.Size <= 1, "a stalled backend cannot accumulate thumbnail creates");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    Check(GImGui->UserTextures.Size == 1, "backend has one thumbnail to receive");
    GImGui->UserTextures[0]->SetTexID(1);
    GImGui->UserTextures[0]->SetStatus(ImTextureStatus_OK);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (GImGui->UserTextures.Size < 2 && std::chrono::steady_clock::now() < deadline) {
        ImGui::NewFrame(); cache.Query(mod); cache.Query(second); ImGui::EndFrame();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    Check(GImGui->UserTextures.Size == 2, "receiving one thumbnail admits the next");
    Check(cache.NeedsMaintenance(), "a pending upload needs a backend frame even after closing the menu");
    GImGui->UserTextures[1]->SetStatus(ImTextureStatus_Destroyed);
    ImGui::NewFrame(); cache.BeginFrame(); ImGui::EndFrame();
    Check(!cache.NeedsMaintenance() && GImGui->UserTextures.Size == 1,
          "a rejected first upload is reclaimed without querying its card");
    ImGui::NewFrame();
    Check(cache.Query(second).state == MiPreviewCache::LookupResult::State::None, "no repeated decode on failed upload");
    ImGui::EndFrame();
    cache.Clear();
    for (auto* pending : GImGui->UserTextures) { pending->SetTexID(ImTextureID_Invalid); pending->SetStatus(ImTextureStatus_Destroyed); }
    ImGui::NewFrame(); cache.BeginFrame(); ImGui::EndFrame();
    ImGui::DestroyContext();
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

void ClickCard(const std::vector<gimi::RocketPackage>& cards)
{
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(640, 360);
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;

    gimi::runtime::Selection draft;
    ImVec2 firstClick, secondClick, secondCoverClick;
    unsigned submissions = 0;
    unsigned coverRequests = 0;
    const auto frame = [&] {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(20, 20));
        ImGui::SetNextWindowSize(ImVec2(600, 320));
        ImGui::Begin("MI test", nullptr, ImGuiWindowFlags_NoTitleBar);
        const auto origin = ImGui::GetCursorScreenPos();
        const auto available = ImGui::GetContentRegionAvail().x;
        const auto font = ImGui::GetFontSize();
        const auto gap = std::max(8.0f, font * 0.65f);
        const auto width = std::clamp(font * 10.8f, 142.0f, 196.0f);
        const auto columns = std::clamp(int(std::floor((available + gap) / (width + gap))), 2, 5);
        firstClick = ImVec2(origin.x + 10, origin.y + ImGui::GetFrameHeight() / 2);
        const auto cardWidth = std::floor((available - gap * (columns - 1)) / columns);
        secondClick = ImVec2(firstClick.x + cardWidth + gap, firstClick.y);
        const auto& style = ImGui::GetStyle();
        const auto cardHeight = std::floor(cardWidth * 1.15f) + ImGui::GetTextLineHeight() + style.FramePadding.y * 1.9f;
        secondCoverClick = ImVec2(secondClick.x, secondClick.y + cardHeight + style.ItemSpacing.y);
        const gimi::RocketPackage* coverRequested = nullptr;
        if (const auto* choice = DrawMiRocketCards(cards, draft, "###mi.rocket.cards", nullptr, 0.0f,
                                                   "Set cover", &coverRequested, "Add cover"))
        {
            ++submissions;
            Check(!gimi::ToggleCatalogPackage(draft, *choice), "toggle the clicked card in the staged set");
        }
        if (coverRequested)
        {
            ++coverRequests;
            Check(coverRequested == &cards[1], "the missing cover action targets its own Mod");
        }
        ImGui::End();
        ImGui::Render();
    };
    frame();
    Check(!submissions && draft.ini.empty() && !draft.enabled, "opening the cards must not enable or select a MOD");
    const auto click = [&](ImVec2 position) {
        io.AddMousePosEvent(position.x, position.y); frame();
        io.AddMouseButtonEvent(0, true); frame();
        io.AddMouseButtonEvent(0, false); frame();
    };
    const auto coverDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < coverDeadline &&
           MiPreviewCache::Get(cards[1].selection.ini).state == MiPreviewCache::LookupResult::State::Loading)
    {
        frame();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    click(secondCoverClick);
    Check(coverRequests == 1 && submissions == 0 && draft.ini.empty(), "adding a cover does not select or enable the Mod");
    click(firstClick);
    click(secondClick);
    Check(submissions == 2 && draft.ini == cards[0].selection.ini + '|' + cards[1].selection.ini && draft.enabled && draft.PackageMode(),
          "clicking a second card keeps the first checked");
    const auto loaded = LoadChoice(draft);
    Check(loaded && loaded.config->files.size() == 3 && loaded.config->selectedRoots.size() == 2,
          "the combined selection loads both packages with one host");
    click(firstClick);
    Check(draft.ini == cards[1].selection.ini && draft.enabled, "unchecking one leaves the other enabled");
    click(secondClick);
    ImGui::DestroyContext();
    Check(submissions == 4 && draft.ini.empty() && !draft.enabled, "unchecking the last card disables the empty set");
}
}

int wmain(int argc, wchar_t** argv)
{
    try
    {
        if ((argc == 3 || argc == 4) && std::wstring_view(argv[1]) == L"--assess-apmi")
        {
            const auto backing = fs::canonical(argv[2]);
            const auto config = backing / "config.ini";
            Check(fs::is_regular_file(config) && SetEnvironmentVariableW(L"HYSX_ROCKET_CONFIG", config.c_str()), "explicit Rocket backing");
            const auto cards = gimi::DiscoverRocketPackages(Game::AzurPromilia, HostGraphicsApi::Dx11);
            Check(!cards.empty(), "no admitted AP packages under this backing");
            gimi::runtime::Selection combined;
            bool compiled = true;
            const auto assess = [&](const std::string& label, auto selection) {
                if (argc == 4)
                {
                    selection.scanRoot = gimi::PathUtf8(backing / L"Mods" / L"AP");
                    selection.bundledHost = gimi::PathUtf8(fs::canonical(argv[3]));
                }
                const auto result = gimi::AssessModSelection(Game::AzurPromilia, HostGraphicsApi::Dx11, selection);
                std::cout << label << ": " << (result.error.empty() ? "plan compiled (not rendered)" : result.error) << '\n';
                compiled &= result.error.empty();
            };
            for (const auto& card : cards)
            {
                assess(card.name, card.selection);
                if (const auto error = gimi::ToggleCatalogPackage(combined, card)) throw std::runtime_error(error);
            }
            if (cards.size() > 1) assess("combined", combined);
            return compiled ? 0 : 3;
        }
#ifdef F6_MI_HOST
        if (argc == 2 && std::wstring_view(argv[1]) == L"--missing-mod-asi")
        {
            const auto loaded = gimi::LoadConfig({});
            Check(!loaded && loaded.diagnostics.size() == 1 &&
                  loaded.diagnostics.front().message.find("F6Mod.asi") != std::string::npos,
                  "missing ASI reports a package-load diagnostic");
            Check(Scan(Game::StarRail, HostGraphicsApi::Dx11, fs::temp_directory_path())->Failed(),
                  "missing ASI is not an empty successful catalog");
            std::cout << "PASS missing ASI rejected by loader and catalog\n";
            return 0;
        }
        if (argc == 2 && std::wstring_view(argv[1]) == L"--mod-asi-abi")
        {
            const auto module = LoadLibraryW(L".\\F6Mod.asi");
            Check(module != nullptr, "load the staged Mod ASI for ABI checks");
            const auto api = reinterpret_cast<mi::GetAsiApi>(GetProcAddress(module, mi::AsiEntryPoint));
            constexpr auto size = sizeof(mi::AsiApi);
            constexpr auto fingerprint = mi::AsiBuildFingerprint;
            Check(api && api(mi::AsiRevision, size, fingerprint) &&
                  !api(mi::AsiRevision + 1, size, fingerprint) && !api(mi::AsiRevision - 1, size, fingerprint) &&
                  !api(mi::AsiRevision, size - 1, fingerprint) &&
                  !api(mi::AsiRevision, size, fingerprint ^ 4), "reject incompatible ASI version, layout and build");
            Check(!GetProcAddress(module, "F6ModGetApi") && !GetProcAddress(module, "F6ModGetApiV6"), "legacy ASI signatures are not exported");
            Check(!gimi::IsMiAsiAvailable() && !gimi::IsMiAsiStartupComplete() &&
                  gimi::MiAuthorizationStatus() == mi::auth::Status::Unavailable,
                  "polling availability and authorization does not initialize the ASI");
            FreeLibrary(module);
            std::cout << "PASS Mod ASI rejects incompatible API revisions and layouts\n";
            return 0;
        }
#endif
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
        const auto backing = fs::temp_directory_path() / ("f6-rocket-cards-" + std::to_string(stamp)) / "backing";
        const auto mods = backing / "Mods/SR";
        const auto standalone = backing / "F6-Mods/ZZZ";
        gimi::runtime::Selection legacy;
        legacy.ini = gimi::PathUtf8(standalone / "Outfit/mesh.ini");
        Write(standalone / "Outfit/mesh.ini", "[Constants]\n");
        Write(standalone / "Second/mesh.ini", "[Constants]\n");
        const auto inferred = gimi::SelectionCatalogRoot(Game::ZenlessZoneZero, legacy);
        Check(inferred == standalone && Scan(Game::ZenlessZoneZero, HostGraphicsApi::Dx12, inferred)->Packages()->size() == 2,
              "Legacy standalone selection discovers sibling ZZZ packages");
        Check(gimi::SelectionCatalogRoot(Game::Genshin, legacy).empty(), "Keep game catalogs separate");
        legacy.bundledHost = "D:/MiCore/ZZMI/d3dx.ini";
        Check(gimi::SelectionCatalogRoot(Game::ZenlessZoneZero, legacy).empty(), "Bundled session uses its selected source");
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
        const auto apMods = backing / "Mods/AP";
        Write(backing / "Config/AP/d3dx.ini", "[Loader]\ntarget=AzurPromilia.exe\nmodule=d3d11.dll\n[Include]\ninclude_recursive=../../Mods/AP\nexclude_recursive=DISABLED*\nexclude_recursive=desktop.ini\n");
        Write(apMods / "Character/Outfit/nested/mod.ini", "[ShaderOverrideEntry]\nhash=0123456789abcdef\nchecktextureoverride=ib\n[TextureOverrideMesh]\nhash=12345678\ndrawindexed=3,0,0\n");
        Write(apMods / "Character/Other/nested/mod.ini", "[Constants]\nglobal $other=1\n");
        Write(apMods / "Character/DISABLED Third/mod.ini", "[Constants]\n");
        Write(apMods / "Character/desktop.ini", "[ignored]\n");
        const auto apCards = gimi::DiscoverRocketPackages(Game::AzurPromilia, HostGraphicsApi::Dx11);
        Check(apCards.size() == 2 && apCards.back().name == "Outfit", "AP category is not one combined package");
        const auto& outfit = apCards.back().selection;
        const auto apPlan = gimi::AssessModSelection(Game::AzurPromilia, HostGraphicsApi::Dx11, outfit);
        Check(apPlan.error.empty() && apPlan.drawCommands == 1, "selected AP indexed override compiles through native MI");
        Check(!gimi::AssessModSelection(Game::StarRail, HostGraphicsApi::Dx11, outfit).error.empty() &&
              !gimi::AssessModSelection(Game::AzurPromilia, HostGraphicsApi::Dx12, outfit).error.empty(), "AP refuses wrong game or backend");
        Write(backing / L"Config/ZZZ/d3dx.ini",
              "[Loader]\ntarget=ZenlessZoneZero.exe\nmodule=d3d11.dll\n[Include]\ninclude_recursive=../../Mods/ZZZ\n");
        Write(backing / L"Mods/ZZZ/example/mod.ini", "[Constants]\nglobal $appearance=1\n");
        const auto thumbnail = first / "preview.bmp";
        constexpr unsigned char bmp[] = {
            0x42, 0x4d, 58, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0,
            40, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 24, 0,
            0, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            32, 64, 128, 0
        };
        Write(thumbnail, {reinterpret_cast<const char*>(bmp), sizeof(bmp)});
        CheckModTexture(gimi::PathUtf8(first));
        Write(second / "character.bmp", "not a mod preview");
        Write(second / "B-Variant.jpg", "name alone does not designate a preview");
        Write(mods / "loose.ini", "[Constants]\n");
        Write(mods / "preview.jpg", "belongs to somebody else");
        Check(MiPreviewCache::detail::FindBestPreviewImage(gimi::PathUtf8(second)).empty(), "no cover uses placeholder");
        Check(MiPreviewCache::detail::FindBestPreviewImage(gimi::PathUtf8(mods / "loose.ini")).empty(), "loose INI never borrows a sibling cover");
        using MiPreviewCache::detail::SaveCustomCover;
        using MiPreviewCache::detail::FindBestPreviewImage;
        Write(first / "Remielle.png", {reinterpret_cast<const char*>(bmp), sizeof(bmp)});
        SaveCustomCover(first, first / "Remielle.png");
        Check(FindBestPreviewImage(gimi::PathUtf8(first)) == first / "f6-preview.png", "explicit Mod cover wins over the existing preview");
        Check(FindBestPreviewImage(gimi::PathUtf8(first), false) == thumbnail, "automatic preview is still available if the custom cover fails");
        CheckModTexture(gimi::PathUtf8(first));
        SaveCustomCover(mods / "loose.ini", thumbnail);
        Check(FindBestPreviewImage(gimi::PathUtf8(mods / "loose.ini")) == mods / "loose.f6-preview.png", "loose INI has its own cover file");
        Write(mods / "unrelated.ini", "[Constants]\n");
        Check(FindBestPreviewImage(gimi::PathUtf8(mods / "unrelated.ini")).empty(), "another loose INI does not inherit the new cover");
        bool invalidImageRejected = false;
        try { SaveCustomCover(mods / "loose.ini", second / "character.bmp"); }
        catch (const std::runtime_error&) { invalidImageRejected = true; }
        Check(invalidImageRejected && FindBestPreviewImage(gimi::PathUtf8(mods / "loose.ini")) == mods / "loose.f6-preview.png",
              "an unreadable replacement preserves the previous cover");
        const auto alternate = backing / L"其他 Mods";
        Write(alternate / "Only/mod.ini", "[Constants]\n");
        const auto mixed = backing / "Mixed source";
        constexpr std::string_view testRule = "[TextureOverrideModel]\nhash=12345678\nmatch_first_index=0\nvb0=ResourceData\n"
                                              "[ResourceData]\ntype=Buffer\nstride=4\nfilename=data.buf\n";
        Write(mixed / "A.ini", "[Include]\ninclude=Common.ini\n");
        Write(mixed / "B.ini", "[Include]\ninclude=Common.ini\n");
        Write(mixed / "Common.ini", testRule);
        Write(mixed / "Folder/mod.ini", testRule);
        Write(mixed / "data.buf", "data");
        Write(mixed / "Folder/data.buf", "binary");
        for (auto game : {Game::Genshin, Game::StarRail, Game::ZenlessZoneZero, Game::AzurPromilia})
        {
            auto api = game == Game::ZenlessZoneZero ? HostGraphicsApi::Dx12 : HostGraphicsApi::Dx11;
            auto one = Scan(game, api, mods);
            auto two = Scan(game, api, alternate);
            Check(one->Packages()->size() == 4 && two->Packages()->size() == 1 &&
                  !one->Matches(game, api, {}, alternate, gimi::ModCatalogSource::Xxmi), "source change replaces old catalog and excludes disabled mods");
            Check(Scan(game, api, {})->Packages()->empty(), "no source means an empty list");
            Check(Scan(game, api, backing / "absent")->Failed(), "missing explicit source is a failed scan");
            auto choice = two->Packages()->front().selection;
            const auto bundled = backing / "MiCore" / std::to_string(int(game)) / "d3dx.ini";
            std::string target = game == Game::Genshin ? "YuanShen.exe" : game == Game::StarRail ? "StarRail.exe" :
                game == Game::AzurPromilia ? "AzurPromilia.exe" : "ZenlessZoneZero.exe";
            Write(bundled, "[Loader]\ntarget=" + target + "\nmodule=" + (api == HostGraphicsApi::Dx12 ? "d3d12.dll" : "d3d11.dll") +
                  "\n[Include]\ninclude=Core/main.ini\ninclude_recursive=Mods\n");
            Write(bundled.parent_path() / "Core/main.ini", "namespace=fixture\n[Constants]\nglobal $core=1\n");
            choice.bundledHost = gimi::PathUtf8(bundled);
            choice.launchSource = "XXMI";
            choice.launchScanRoot = choice.scanRoot;
            gimi::LoadRequest request;
            Check(!gimi::MakeSelectionLoadRequest(choice, api, request), "bundled load request");
            const auto loaded = gimi::LoadConfig(request);
            if (!loaded)
            {
                const auto& failure = loaded.diagnostics.front();
                throw std::runtime_error(gimi::PathUtf8(failure.source.file) + ':' + std::to_string(failure.source.line) + ": " + failure.message);
            }
            Check(loaded.config->files.size() == 3 && loaded.config->host.targetGame == game, "host, core and one external Mod loaded");
            auto trailing = request;
            trailing.modsRoot /= "";
            Check(bool(gimi::LoadConfig(trailing)), "trailing directory separator preserves package containment");
            request.packages = {first};
            Check(!gimi::LoadConfig(request), "old source is rejected by actual loader");

            choice = one->Packages()->front().selection;
            choice.bundledHost = gimi::PathUtf8(bundled);
            choice.launchSource = "XXMI";
            choice.launchScanRoot = choice.scanRoot;
            Check(!gimi::ToggleCatalogPackage(choice, one->Packages()->at(1)) && gimi::ParsePackagePaths(choice.ini).size() == 2,
                  "add a second Mod without dropping the source or first package");
            const auto combined = choice;
            Check(gimi::ToggleCatalogPackage(choice, two->Packages()->front()) && choice == combined,
                  "reject a different scan root and preserve the checked set");
            Check(!gimi::MakeSelectionLoadRequest(choice, api, request), "build the combined bundled request");
            const auto combinedConfig = gimi::LoadConfig(request);
            Check(combinedConfig && combinedConfig.config->files.size() == 4 && combinedConfig.config->selectedRoots.size() == 2,
                  "both external Mods share one bundled core");
            const auto assessment = gimi::AssessModSelection(game, api, choice);
            Check(assessment.error.empty(), "the current backend can compile the combined selection in preflight");
            const auto historyPath = bundled.parent_path() / "selection-v1.ini";
            std::vector<gimi::runtime::Selection> history;
            std::string error;
            Check(gimi::SaveSelection(historyPath, choice, history, error) && gimi::LoadSelections(historyPath, history, error) &&
                  history.size() == 1 && history.front().ini == choice.ini && history.front().launchSource == "XXMI" &&
                  history.front().scanRoot == choice.scanRoot, "remember both Mods and their per-game source");

            auto mixedScan = Scan(game, api, mixed);
            gimi::runtime::Selection mixedChoice;
            const auto& folderCard = mixedScan->Packages()->back();
            auto equivalent = folderCard.selection;
            equivalent.ini = gimi::PathUtf8(mixed) + "\\unused\\..\\FOLDER\\";
            Check(gimi::CatalogPathKey(fs::u8path(equivalent.ini)) == gimi::CatalogPathKey(fs::u8path(folderCard.selection.ini)) &&
                  !gimi::ToggleCatalogPackage(equivalent, folderCard) && equivalent.ini.empty(), "same path toggles off across spellings");
            for (const auto& card : *mixedScan->Packages())
                if (card.name != "Common.ini")
                    Check(!gimi::ToggleCatalogPackage(mixedChoice, card), "stage loose INIs and a sibling directory together");
            Check(gimi::ParsePackagePaths(mixedChoice.ini).size() == 3, "all three distinct paths are staged");
            for (const auto* core : {"", choice.bundledHost.c_str()})
            {
                mixedChoice.bundledHost = core;
                Check(!gimi::MakeSelectionLoadRequest(mixedChoice, api, request), "mixed package request");
                const auto mixedConfig = gimi::LoadConfig(request);
                if (!mixedConfig) throw std::runtime_error(mixedConfig.diagnostics.front().message);
                Check(mixedConfig && mixedConfig.config->files.size() == (*core ? 6 : 4),
                      "loose INIs and a sibling folder all load, with or without a bundled core");
                const auto mixedAssessment = gimi::AssessModSelection(game, api, mixedChoice);
                if (!mixedAssessment.error.empty()) throw std::runtime_error(mixedAssessment.error);
                if (mixedAssessment.assetFiles != 2 || mixedAssessment.assetBytes != 10 || mixedAssessment.sharedHashes != 1)
                    throw std::runtime_error("unexpected asset or hash counts: " + std::to_string(mixedAssessment.assetFiles) + '/' +
                        std::to_string(mixedAssessment.assetBytes) + '/' + std::to_string(mixedAssessment.sharedHashes));
                request.packages.push_back(mixed / "Folder/mod.ini");
                Check(!gimi::LoadConfig(request), "cannot select a directory and the same INI inside it");
                auto loose = mixedChoice;
                Check(!gimi::ToggleCatalogPackage(loose, folderCard), "unstage independent conflicting folder");
                const auto sharedHelper = gimi::AssessModSelection(game, api, loose);
                Check(sharedHelper.error.empty() && sharedHelper.sharedHashes == 0 && sharedHelper.assetFiles == 1,
                      "two includes of one physical rule are not a hash conflict");
            }
        }
        Write(alternate / "Category/A/mod.ini", "[Constants]\n");
        Write(alternate / "Category/B/mod.ini", "[Constants]\n");
        const auto rocket = Scan(Game::StarRail, HostGraphicsApi::Dx11, alternate, gimi::ModCatalogSource::Rocket);
        Check(rocket->Packages()->size() == 3 && rocket->Packages()->front().name == "A",
              "Rocket categories show each Mod's own card");
        std::cout << "PASS four games: bundled core inputs, source switching, grouped mods and own previews\n";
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
        std::cout << "PASS Rocket cards: background discovery, exclusions, Unicode label, multi-select and combined loading\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL Rocket cards: " << error.what() << '\n';
        return 1;
    }
}
