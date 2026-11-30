#include <mods/gimi/GimiUserState.h>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace
{
unsigned checks = 0;
void Check(bool condition, const char* message)
{
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
void Write(const std::filesystem::path& path, std::string_view source)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary);
    stream.write(source.data(), static_cast<std::streamsize>(source.size()));
    Check(static_cast<bool>(stream), "Write fixture-owned state input");
}
std::string Read(const std::filesystem::path& path)
{
    std::ifstream stream(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}
gimi::Id Variable(const gimi::Plan& plan, std::string_view name)
{
    for (gimi::Id id = 0; id < plan.Variables().size(); ++id)
        if (plan.Variables()[id].name == name) return id;
    throw std::runtime_error("Missing test variable");
}
float Value(const gimi::CommandState& state, std::string_view name)
{
    float result = 0;
    Check(state.ReadVariable(Variable(*state.PlanOwner(), name), result), "Read committed actual state");
    return result;
}
}
int main(int argc, char** argv)
{
    try
    {
        Check(argc > 0, "Executable path exists");
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto root = std::filesystem::absolute(argv[0]).parent_path() / ("user-state-" + std::to_string(stamp));
        Write(root / "main.ini", "[Constants]\nglobal persist $shared = 1\nglobal persist locked $frozen = 7\n[CommandListEntry]\n");
        gimi::LoadRequest load; load.root = root; load.files = {"main.ini"};
        const auto loaded = gimi::LoadConfig(load);
        Check(static_cast<bool>(loaded), "Load actual persisted and locked variable grammar");
        gimi::CompileRequest compile; compile.config = loaded.config; compile.entries = {"commandlistentry"};
        const auto compiled = gimi::CompilePlan(compile);
        Check(static_cast<bool>(compiled), "Compile common persisted and locked variables");
        const auto plan = compiled.plan;
        using gimi::runtime::Game;
        const Game games[] = {Game::Genshin, Game::StarRail, Game::ZenlessZoneZero, Game::AzurPromilia};
        std::filesystem::path paths[std::size(games)];
        for (unsigned i = 0; i < std::size(games); ++i)
        {
            paths[i] = gimi::PerGameUserStatePath(root / "local-app-data", games[i]);
            Check(paths[i].is_absolute(), "Each actual game has explicit absolute state authority");
            const auto host = root / ("original-" + std::to_string(i)) / "d3dx.ini";
            Write(host, "[Include]\nuser_config = d3dx_user.ini\n");
            Write(host.parent_path() / "d3dx_user.ini", "[Constants]\n$shared = " + std::to_string(10 + i) + "\n$frozen = 999\n");
            gimi::CommandState commands(plan); gimi::PersistentState persistent; std::string error;
            Check(persistent.Load(commands, paths[i], gimi::PathUtf8(host), error), "Persist-locked does not prevent actual Session state load");
            Check(error.empty() && persistent.Imported() && Value(commands, "$shared") == static_cast<float>(10 + i),
                  "Each game's first import uses its own original user state");
            Check(Value(commands, "$frozen") == 7 && !commands.InitializeVariable(Variable(*plan, "$frozen"), 999),
                  "Imported persisted value cannot overwrite locked initializer");
            Check(commands.InitializeVariable(Variable(*plan, "$shared"), static_cast<float>(20 + i)), "Ordinary persisted state remains writable");
            Check(persistent.Save(commands, error) && !persistent.Dirty(), "Save current committed game state");
            Check(Read(paths[i]).find("$frozen") == std::string::npos, "Locked declaration is not a persisted writer");
            Write(host.parent_path() / "d3dx_user.ini", "[Constants]\n$shared = 99\n");
            gimi::CommandState reloaded(plan); gimi::PersistentState reopened;
            Check(reopened.Load(reloaded, paths[i], gimi::PathUtf8(host), error) && !reopened.Imported(),
                  "Existing per-game authority prevents a second original-host import");
            Check(Value(reloaded, "$shared") == static_cast<float>(20 + i) && Value(reloaded, "$frozen") == 7,
                  "Reload preserves game-specific scalar and locked default");
        }
        Check(paths[0] != paths[1] && paths[1] != paths[2] && paths[0] != paths[2], "Same-name variables use distinct game files");
        Check(paths[3] == root / "local-app-data/HoYoShadeHub/F6/GIMI/AzurPromilia/persist-v1.ini" &&
              paths[3] != paths[0] && paths[3] != paths[1] && paths[3] != paths[2], "APMI reopens its own state");
        Check(paths[0] == root / "local-app-data/HoYoShadeHub/F6/GIMI/Genshin/persist-v1.ini",
              "Original Genshin state path remains compatible");
        const auto recentPath = paths[0].parent_path() / "selection-v1.ini";
        std::vector<gimi::runtime::Selection> recent;
        std::string selectionError;
        Check(gimi::LoadSelections(recentPath, recent, selectionError) && recent.empty(), "Missing history keeps the startup defaults");
        Write(recentPath, "[MI]\nVersion=1\nCount=2\n[Selection0]\nEnabled=true\nIni=f6-builtin:zzz/phoenix-body-d\n"
                          "[Selection1]\nEnabled=true\nIni=D:/Mods/Outfit/Outfit.ini\n");
        Check(gimi::LoadSelections(recentPath, recent, selectionError) && recent.size() == 1 &&
              recent.front().ini == "D:/Mods/Outfit/Outfit.ini", "Retired embedded package cannot shadow an external selection");
        std::filesystem::remove(recentPath);
        gimi::runtime::Selection original{true, "D:/Mods/\xe6\xb2\x83\xe9\x9b\x85\xe5\xa6\xae\xe8\x8e\x8e", "", "ib", "D:/Core/library.ini",
            "D:/Core/import.ini", {}, "D:/Core", "D:/Core/d3dx.ini", "D:/Mods"};
        auto probe = original;
        probe.ini = "D:/Mods/Probe";
        probe.component = "ib@coat";
        Check(gimi::SaveSelection(recentPath, original, recent, selectionError) &&
              gimi::SaveSelection(recentPath, probe, recent, selectionError), "Remember two applied packages");
        recent.clear();
        Check(gimi::LoadSelections(recentPath, recent, selectionError) && recent == std::vector{probe, original},
              "Restart restores the active selection and the other complete package");
        original.enabled = false;
        Check(gimi::SaveSelection(recentPath, original, recent, selectionError) && recent == std::vector{original, probe},
              "Reselecting moves an entry to the front and persists its enabled state without duplicating it");
        const auto launcher = root / "rocket/backing";
        const auto package = launcher / "Mods/YS/Character/Outfit";
        const auto realHost = launcher / "Config/YS/d3dx.ini";
        Write(realHost, "[Include]\ninclude_recursive = ../../Mods/YS\n[Loader]\ntarget = YuanShen.exe\n");
        Write(package / "outfit.ini", "[Constants]\nglobal $outfit=1\n");
        gimi::runtime::Selection remembered;
        remembered.ini = gimi::PathUtf8(package);
        remembered.hostRoot = gimi::PathUtf8(root / "mi-outfit-probe/GIMI/d3dx.ini");
        Write(std::filesystem::u8path(remembered.hostRoot), "[Include]\n");
        remembered.modsRoot = gimi::PathUtf8(launcher / "Mods/YS");
        Check(gimi::RepairSelectionPaths(remembered, Game::Genshin) &&
              remembered.hostRoot == gimi::PathUtf8(realHost) &&
              remembered.modsRoot == gimi::PathUtf8(launcher / "Mods/YS") &&
              remembered.namespaceRoot.empty() && remembered.importRoot.empty(),
              "Remembered fixture host is repaired from the selected package's sibling launcher roots");
        Check(!gimi::RepairSelectionPaths(remembered, Game::Genshin), "A valid repaired host and MOD root remain stable on restart");
        const auto alternate = launcher / "Config/Alternate/d3dx.ini";
        auto explicitChoice = remembered;
        explicitChoice.hostRoot = gimi::PathUtf8(alternate);
        Write(alternate, "[Include]\ninclude_recursive=../../Mods/YS\n[Loader]\ntarget=StarRail.exe\n");
        gimi::LoadRequest wrongGame;
        Check(!gimi::MakeSelectionLoadRequest(explicitChoice, gimi::HostGraphicsApi::Dx11, wrongGame), "wrong-game test request is valid");
        const auto otherGame = gimi::LoadConfig(wrongGame);
        Check(otherGame && otherGame.config->host.targetGame == Game::StarRail, "wrong-game host actually admits the selected files");
        Check(gimi::RepairSelectionPaths(explicitChoice, Game::Genshin) && explicitChoice.hostRoot == remembered.hostRoot,
              "A readable wrong-game host yields to the paired Genshin host");
        Write(alternate, "[Include]\ninclude_recursive=../../Mods/YS\n[Loader]\ntarget=GenshinImpact.exe\n");
        explicitChoice.hostRoot = gimi::PathUtf8(alternate);
        Check(!gimi::RepairSelectionPaths(explicitChoice, Game::Genshin) && explicitChoice.hostRoot == gimi::PathUtf8(alternate),
              "A valid explicit same-game host stays selected");
        gimi::runtime::Selection inferred;
        inferred.ini = gimi::PathUtf8(package);
        inferred.modsRoot.clear(); inferred.hostRoot.clear();
        Check(!gimi::RepairSelectionPaths(inferred, Game::StarRail), "A different game's sibling host is not inferred");
        Check(gimi::RepairSelectionPaths(inferred, Game::Genshin) && inferred.hostRoot == gimi::PathUtf8(realHost) &&
              inferred.modsRoot == gimi::PathUtf8(launcher / "Mods/YS"),
              "A selected package under Mods/game recovers its paired Config/game host and container");
        const auto zenlessHost = launcher / "Config/ZZZ/d3dx.ini";
        const auto starRailHost = launcher / "Config/SR/d3dx.ini";
        const auto starRailPackage = launcher / "Mods/SR/Singer/Variant";
        Write(starRailHost, "[Include]\ninclude_recursive=../../Mods/SR\n[Loader]\ntarget=StarRail.exe\nmodule=d3d11.dll\n");
        Write(starRailPackage / "singer.ini", "[Constants]\nglobal $outfit=0\n");
        gimi::runtime::Selection singer; singer.ini = gimi::PathUtf8(starRailPackage);
        Check(gimi::RepairSelectionPaths(singer, Game::StarRail) && singer.hostRoot == gimi::PathUtf8(starRailHost) &&
              singer.modsRoot == gimi::PathUtf8(launcher / "Mods/SR"), "Select the original SRMI host from a nested Rocket character folder");
        const auto zenlessPackage = launcher / "Mods/ZZZ/Body";
        Write(zenlessPackage / "body.ini", "[Constants]\nglobal $variant=0\n");
        const auto hostText = [](const char* module) { return std::string("[Include]\ninclude_recursive=../../Mods/ZZZ\n[Loader]\ntarget=ZenlessZoneZero.exe\nmodule=") + module; };
        gimi::runtime::Selection standalone; standalone.ini = gimi::PathUtf8(zenlessPackage);
        Write(zenlessHost, hostText("d3d11.dll"));
        Check(!gimi::RepairSelectionPaths(standalone, Game::ZenlessZoneZero, gimi::HostGraphicsApi::Dx12) && standalone.hostRoot.empty(),
              "DX12 standalone package below Rocket Mods must not acquire a DX11 sibling host");
        auto legacy = standalone;
        Check(gimi::RepairSelectionPaths(legacy, Game::ZenlessZoneZero) && legacy.hostRoot == gimi::PathUtf8(zenlessHost),
              "Same Rocket directory still restores its host on DX11");
        Write(zenlessHost, hostText("d3d12.dll"));
        Check(gimi::RepairSelectionPaths(standalone, Game::ZenlessZoneZero, gimi::HostGraphicsApi::Dx12) && standalone.hostRoot == gimi::PathUtf8(zenlessHost),
              "DX12 sibling host uses the native host adapter");
        Check(gimi::LoadSelections(paths[1].parent_path() / "selection-v1.ini", recent, selectionError) && recent.empty(),
              "Another game does not inherit mod choices");
        for (unsigned i = 0; i < 3; ++i)
        {
            gimi::CommandState commands(plan); gimi::PersistentState persistent; std::string error;
            Check(persistent.Load(commands, paths[i], {}, error) && Value(commands, "$shared") == static_cast<float>(20 + i),
                  "Other game saves cannot overwrite same-name scalar");
        }
        Check(gimi::PerGameUserStatePath(root, Game::Unknown).empty(), "Unknown game receives no state path");
        Check(gimi::PerGameUserStatePath("relative", Game::Genshin).empty(), "Relative state root is refused");
        gimi::CommandState commands(plan); gimi::PersistentState invalid; std::string error;
        Check(!invalid.Load(commands, "relative/persist.ini", {}, error), "Load refuses unauthenticated relative state location");
        // Older sidecar keys remain byte-preserved, but no longer authorize a write when a declaration becomes locked.
        auto old = Read(paths[2]);
        const auto at = old.find("[F6.GIMI.Commit.v1]");
        Check(at != old.npos, "Saved document has committed transaction");
        old.insert(at, "$frozen = 123\n"); Write(paths[2], old);
        gimi::CommandState restored(plan); gimi::PersistentState priorLocked; error.clear();
        Check(priorLocked.Load(restored, paths[2], {}, error) && Value(restored, "$frozen") == 7,
              "Old sidecar locked key is preserved without mutating declaration");
        Check(commands.InitializeVariable(Variable(*plan, "$shared"), 42), "Test ordinary variable update");
        std::cout << "MiUserState: " << checks << " production load/import/save/reload permission and four-game isolation checks passed\n";
        return 0;
    }
    catch (const std::exception& error)
    { std::cerr << "MiUserState FAIL after " << checks << " checks: " << error.what() << '\n'; return 1; }
}
