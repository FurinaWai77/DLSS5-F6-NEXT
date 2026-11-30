// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <filesystem>
#include <vector>
#include <cwchar>

namespace HoYoShade::CorePaths
{
inline bool Named(const std::filesystem::path& path, const wchar_t* name)
{ return !_wcsicmp(path.filename().c_str(), name); }

inline std::filesystem::path AdjacentBundle(const std::filesystem::path& module)
{
    if (!module.is_absolute()) return {};
    const auto root = module.parent_path() / L"HoYoShade";
    // A core-only directory is also used by legacy installations. The
    // bundled config or assets mark this as a self-contained installation.
    std::error_code error;
    if (std::filesystem::exists(root / L"ReShade.ini", error) || error) return root;
    if (std::filesystem::exists(root / L"reshade-shaders", error) || error) return root;
    return {};
}

// Legacy launcher layouts. Only used when no adjacent bundle was selected.
inline std::vector<std::filesystem::path> Candidates(const std::filesystem::path& directory)
{
    namespace fs = std::filesystem;
    std::vector<fs::path> result {directory / L"HoYoShade/ReShade64.dll"};
    const auto parent = directory.parent_path();
    if ((Named(parent, L"local") || Named(parent, L"official")) && Named(parent.parent_path(), L"OptiScaler"))
        result.push_back(parent.parent_path().parent_path() / L"HoYoShade/ReShade64.dll");
    // cache/games/<game>/OptiRuntime/<identity>[/OptiScaler]
    const auto identity = Named(directory, L"OptiScaler") ? parent : directory;
    if (Named(identity.parent_path(), L"OptiRuntime")) {
        const auto games = identity.parent_path().parent_path().parent_path();
        if (Named(games, L"games") && Named(games.parent_path(), L"cache"))
            result.push_back(games.parent_path().parent_path() / L"HoYoShade/ReShade64.dll");
    }
    return result;
}
inline std::filesystem::path Unique(const std::vector<std::filesystem::path>& directories)
{
    namespace fs = std::filesystem;
    fs::path found;
    for (const auto& directory : directories) {
        if (directory.empty()) continue;
        for (const auto& candidate : Candidates(directory)) {
            std::error_code error;
            if (!fs::is_regular_file(candidate, error)) continue;
            const auto path = fs::canonical(candidate, error);
            if (error) return {};
            if (!found.empty() && _wcsicmp(found.c_str(), path.c_str())) return {};
            found = path;
        }
    }
    return found;
}

struct LauncherConfigMatch {
    std::filesystem::path config;
    bool coreFallback = false;
};

inline LauncherConfigMatch LauncherConfig(const std::filesystem::path& game, const std::filesystem::path& core)
{
    namespace fs = std::filesystem;
    std::error_code error;
    const auto gameConfig = game / L"ReShade.ini";
    if (!game.empty() && gameConfig.is_absolute() && fs::is_regular_file(gameConfig, error))
        return {gameConfig, false};
    error.clear();
    if (!core.empty()) {
        const auto coreConfig = core.parent_path() / L"ReShade.ini";
        if (coreConfig.is_absolute() && fs::is_regular_file(coreConfig, error))
            return {coreConfig, true};
    }
    return {};
}
}
