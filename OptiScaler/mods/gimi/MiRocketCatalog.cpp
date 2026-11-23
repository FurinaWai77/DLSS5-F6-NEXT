#include "MiRocketCatalog.h"
#include <Windows.h>
#include <algorithm>

namespace gimi
{
namespace
{
namespace fs = std::filesystem;

const wchar_t* RocketGameDirectory(runtime::Game game)
{
    switch (game)
    {
    case runtime::Game::Genshin: return L"YS";
    case runtime::Game::StarRail: return L"SR";
    case runtime::Game::ZenlessZoneZero: return L"ZZZ";
    default: return nullptr;
    }
}

bool IsFile(const fs::path& path)
{
    std::error_code ec;
    return fs::is_regular_file(path, ec);
}

std::vector<RocketPackage> Catalog(const fs::path& backing, const wchar_t* folder, runtime::Game game,
                                   HostGraphicsApi api)
{
    const auto host = backing / L"Config" / folder / L"d3dx.ini";
    const auto mods = backing / L"Mods" / folder;
    if (!IsFile(host)) return {};

    std::vector<RocketPackage> packages;
    for (const auto& directory : DiscoverHostModDirectories(host, mods, game, api))
    {
        runtime::Selection selection;
        selection.enabled = true;
        selection.ini = PathUtf8(directory);
        selection.hostRoot = PathUtf8(host);
        selection.modsRoot = PathUtf8(mods);
        packages.push_back({PathUtf8(directory.filename()), std::move(selection)});
    }
    return packages;
}

std::vector<RocketPackage> SearchDirectory(const fs::path& parent, const wchar_t* folder, runtime::Game game,
                                           HostGraphicsApi api)
{
    const auto at = [&](const fs::path& install) {
        const auto backing = install / L"backing";
        return IsFile(backing / L"config.ini") ? Catalog(backing, folder, game, api) : std::vector<RocketPackage>{};
    };
    if (auto packages = at(parent); !packages.empty()) return packages;

    std::vector<fs::path> candidates;
    std::error_code ec;
    for (fs::directory_iterator it(parent, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec))
    {
        std::error_code statusError;
        if (fs::is_directory(it->symlink_status(statusError)) && IsFile(it->path() / L"backing" / L"config.ini"))
            candidates.push_back(it->path());
    }
    std::sort(candidates.begin(), candidates.end());
    for (const auto& candidate : candidates)
        if (auto packages = Catalog(candidate / L"backing", folder, game, api); !packages.empty()) return packages;
    return {};
}
}

std::vector<RocketPackage> DiscoverRocketPackages(runtime::Game game, HostGraphicsApi api, const fs::path& selectedHost)
{
    const auto folder = RocketGameDirectory(game);
    if (!folder) return {};

    constexpr auto configVariable = L"HYSX_ROCKET_CONFIG";
    if (const DWORD capacity = GetEnvironmentVariableW(configVariable, nullptr, 0))
    {
        std::wstring value(capacity, L'\0');
        const DWORD length = GetEnvironmentVariableW(configVariable, value.data(), capacity);
        if (!length || length >= capacity) return {};
        value.resize(length);
        const fs::path config(value);
        return config.is_absolute() && IsFile(config) ? Catalog(config.parent_path(), folder, game, api) : std::vector<RocketPackage>{};
    }

    if (selectedHost.is_absolute())
    {
        const auto backing = selectedHost.parent_path().parent_path().parent_path();
        if (IsFile(backing / L"config.ini"))
            if (auto packages = Catalog(backing, folder, game, api); !packages.empty()) return packages;
    }

    const DWORD drives = GetLogicalDrives();
    for (unsigned letter = 0; letter < 26; ++letter)
    {
        if (!(drives & (1ul << letter))) continue;
        const wchar_t root[] = {static_cast<wchar_t>(L'A' + letter), L':', L'\\', L'\0'};
        if (GetDriveTypeW(root) != DRIVE_FIXED) continue;
        for (const auto* directory : {L"Apps", L"Program Files", L"Program Files (x86)", L""})
            if (auto packages = SearchDirectory(fs::path(root) / directory, folder, game, api); !packages.empty())
                return packages;
    }
    return {};
}

std::shared_ptr<const RocketCatalogScan> RocketCatalogScan::Start(runtime::Game game, HostGraphicsApi api,
    fs::path selectedHost)
{
    auto scan = std::shared_ptr<RocketCatalogScan>(new RocketCatalogScan(game, api, std::move(selectedHost)));
    struct Job
    {
        std::shared_ptr<RocketCatalogScan> scan;

        static void CALLBACK Run(PTP_CALLBACK_INSTANCE, void* context) noexcept
        {
            const std::unique_ptr<Job> job(static_cast<Job*>(context));
            auto& scan = *job->scan;
            try { scan.packages_ = DiscoverRocketPackages(scan.game_, scan.api_, scan.selectedHost_); }
            catch (const std::exception&) { }
            scan.ready_.store(true, std::memory_order_release);
        }
    };
    auto* job = new Job{scan};
    if (!TrySubmitThreadpoolCallback(Job::Run, job, nullptr))
    {
        delete job;
        scan->ready_.store(true, std::memory_order_release);
    }
    return scan;
}
}
