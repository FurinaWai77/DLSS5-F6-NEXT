#include "MiRocketCatalog.h"
#include "GimiPlan.h"
#include <Windows.h>
#include <algorithm>
#include <map>
#include <set>

namespace gimi
{
namespace
{
namespace fs = std::filesystem;

const wchar_t* RocketGameDirectory(runtime::Game game)
{
    const auto* profile = runtime::ProfileFor(game);
    return profile ? profile->rocketDirectory : nullptr;
}

#ifndef F6_MI_HOST
bool IsFile(const fs::path& path)
{
    std::error_code ec;
    return fs::is_regular_file(path, ec);
}

// A manually selected directory is a Mod source in its own right.
std::vector<RocketPackage> CatalogFolder(const fs::path& scanRoot, ModCatalogSource source)
{
    const auto attributes = [](const fs::path& path) -> DWORD {
        if (!IsExternalModEntry(path)) return INVALID_FILE_ATTRIBUTES;
        const DWORD flags = GetFileAttributesW(path.c_str());
        return flags & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE) ? INVALID_FILE_ATTRIBUTES : flags;
    };
    const auto root = NormalizeModDirectory(scanRoot);
    if (root.empty()) return {};
    if (!IsExternalModRoot(root)) throw std::runtime_error("Mod catalog root is missing or inadmissible");
    constexpr unsigned maxEntries = 8192;
    unsigned scanned = 0;
    const auto hasIni = [&](const fs::path& folder) {
        std::error_code error;
        for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, error), end;
             !error && it != end && scanned < maxEntries; it.increment(error))
        {
            ++scanned;
            const auto flags = attributes(it->path());
            if (flags == INVALID_FILE_ATTRIBUTES) { it.disable_recursion_pending(); continue; }
            if (it.depth() >= 8) it.disable_recursion_pending();
            if (!(flags & FILE_ATTRIBUTE_DIRECTORY) && LowerAscii(PathUtf8(it->path().extension())) == ".ini") return true;
        }
        return false;
    };
    const auto rootUtf8 = PathUtf8(root);
    std::vector<RocketPackage> packages;
    const auto add = [&](const fs::path& path) {
        runtime::Selection selection;
        selection.enabled = true;
        selection.ini = PathUtf8(path);
        selection.namespaceRoot = rootUtf8;
        selection.scanRoot = rootUtf8;
        packages.push_back({PathUtf8(path.filename()), std::move(selection)});
    };
    std::error_code ec;
    for (fs::directory_iterator it(root, ec), end;
         !ec && it != end && scanned < maxEntries; it.increment(ec))
    {
        ++scanned;
        const auto& path = it->path();
        const auto flags = attributes(path);
        if (flags == INVALID_FILE_ATTRIBUTES) continue;
        if (!(flags & FILE_ATTRIBUTE_DIRECTORY))
        {
            if (LowerAscii(PathUtf8(path.extension())) == ".ini") add(path);
            continue;
        }
        if (source != ModCatalogSource::Rocket)
        {
            if (hasIni(path)) add(path);
            continue;
        }
        std::vector<fs::path> children;
        bool directIni = false;
        std::error_code childError;
        for (fs::directory_iterator child(path, fs::directory_options::skip_permission_denied, childError), end;
             !childError && child != end && scanned < maxEntries; child.increment(childError))
        {
            ++scanned;
            const auto childFlags = attributes(child->path());
            if (childFlags == INVALID_FILE_ATTRIBUTES) continue;
            if (!(childFlags & FILE_ATTRIBUTE_DIRECTORY) && LowerAscii(PathUtf8(child->path().extension())) == ".ini")
            {
                directIni = true;
                break;
            }
            if (childFlags & FILE_ATTRIBUTE_DIRECTORY) children.push_back(child->path());
        }
        if (directIni) { add(path); continue; }
        for (const auto& child : children)
            if (hasIni(child)) add(child);
    }
    if (ec) throw fs::filesystem_error("Mod catalog enumeration failed", root, ec);
    std::sort(packages.begin(), packages.end(), [](const auto& a, const auto& b) {
        const auto left = LowerAscii(a.name), right = LowerAscii(b.name);
        return left == right ? a.selection.ini < b.selection.ini : left < right;
    });
    return packages;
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
        return IsFile(backing / L"config.ini")
            ? Catalog(backing, folder, game, api) : std::vector<RocketPackage>{};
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
        if (auto packages = at(candidate); !packages.empty()) return packages;
    return {};
}

std::vector<RocketPackage> DiscoverRocketCatalog(runtime::Game game, HostGraphicsApi api,
                                                  const fs::path& selectedHost)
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
        return config.is_absolute() && IsFile(config)
            ? Catalog(config.parent_path(), folder, game, api) : std::vector<RocketPackage>{};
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
#endif
}

#ifndef F6_MI_ASI
const char* ToggleCatalogPackage(runtime::Selection& selection, const RocketPackage& package)
{
    auto paths = ParsePackagePaths(selection.ini);
    if (!selection.ini.empty() && paths.empty()) return "The current Mod paths cannot be edited as a list.";
    const auto& card = package.selection;
    const bool bundled = !selection.bundledHost.empty();
    const auto samePath = [](const std::string& left, const std::string& right) {
        return CatalogPathKey(fs::u8path(left)) == CatalogPathKey(fs::u8path(right));
    };
    auto next = selection;
    if (paths.empty())
    {
        next = card;
        next.ini.clear();
        next.bundledHost = selection.bundledHost;
        next.launchSource = selection.launchSource;
        next.launchScanRoot = selection.launchScanRoot;
    }
    else if (!selection.PackageMode() || !selection.libraries.empty() || !selection.importRoot.empty() ||
             !samePath(selection.scanRoot, card.scanRoot) ||
             (!bundled && (!samePath(selection.hostRoot, card.hostRoot) || !samePath(selection.modsRoot, card.modsRoot) ||
                (!selection.namespaceRoot.empty() && !samePath(selection.namespaceRoot, card.namespaceRoot)))))
        return "The selected Mods use a different source or manual settings. Clear the selection before adding these Mods.";

    const auto found = std::find_if(paths.begin(), paths.end(), [&](const auto& path) { return samePath(PathUtf8(path), card.ini); });
    if (found == paths.end()) paths.push_back(fs::u8path(card.ini));
    else paths.erase(found);
    next.ini.clear();
    for (const auto& path : paths)
    {
        if (!next.ini.empty()) next.ini += '|';
        next.ini += PathUtf8(path);
    }
    if (!paths.empty() && ParsePackagePaths(next.ini).size() != paths.size())
        return "The Mod selection exceeds the package count or path length limit.";
    next.enabled = !paths.empty();
    selection = std::move(next);
    return nullptr;
}
#endif

#ifndef F6_MI_HOST
ModSelectionAssessment AssessModSelection(runtime::Game game, HostGraphicsApi api, const runtime::Selection& selection)
{
    ModSelectionAssessment result;
    if (game == runtime::Game::AzurPromilia && api != HostGraphicsApi::Dx11)
    {
        result.error = "APMI requires a DX11 game source.";
        return result;
    }
    const auto fail = [&](const std::vector<Diagnostic>& diagnostics) {
        if (diagnostics.empty()) { result.error = "Could not prepare the selected Mods."; return; }
        const auto& first = diagnostics.front();
        result.error = PathUtf8(first.source.file) + ':' + std::to_string(first.source.line) + ": " + first.message;
    };
    LoadRequest request;
    if (const auto error = MakeSelectionLoadRequest(selection, api, request)) { result.error = error; return result; }
    std::map<std::string, std::size_t> fileOwners;
    const auto loaded = request.packages.size() > 1 ? LoadConfigForAssessment(request, fileOwners) : LoadConfig(request);
    if (!loaded) { fail(loaded.diagnostics); return result; }
    if (!loaded.config->host.AcceptsGame(game)) { result.error = "The core targets a different game."; return result; }
    CompileRequest compile;
    compile.config = loaded.config;
    compile.package = true;
    compile.hostApi = api;
    compile.apmiConstantIdentity = game == runtime::Game::AzurPromilia;
    const auto compiled = CompilePlan(compile);
    if (!compiled) { fail(compiled.diagnostics); return result; }

    std::set<std::string> files;
    std::set<std::string> missing;
    const auto& plan = *compiled.plan;
    for (const auto& resource : plan.Resources())
    {
        if (resource.filename.empty() && !resource.absentFile) continue;
        if (resource.absentFile) { missing.insert(resource.name); continue; }
        if (!files.insert(LowerAscii(PathUtf8(resource.filename))).second) continue;
        std::error_code error;
        const auto size = fs::file_size(resource.filename, error);
        if (error) missing.insert(resource.name);
        else
        {
            ++result.assetFiles;
            result.assetBytes += (std::min)(size, UINT64_MAX - result.assetBytes);
        }
    }
    result.missingAssets = missing.size();
    for (const auto& program : plan.Programs())
        for (const auto& phase : program.commands)
            for (const auto& command : phase)
                switch (command.op)
                {
                case CommandOp::Draw: case CommandOp::DrawIndexed: case CommandOp::DrawIndexedInstanced:
                case CommandOp::DrawIndexedAuto: case CommandOp::DrawIndexedInstancedAuto:
                case CommandOp::DrawFromCaller: case CommandOp::BackbufferDraw:
                    ++result.drawCommands; break;
                case CommandOp::Compute: ++result.computeCommands; break;
                default: break;
                }

    if (request.packages.size() < 2) return result;
    std::map<std::pair<bool, std::uint64_t>, std::size_t> owners;
    constexpr auto shared = std::size_t(-1);
    for (const auto& rule : plan.Overrides())
    {
        if (rule.matchKind != OverrideMatchKind::Hash) continue;
        const auto file = fileOwners.find(PathUtf8(rule.source.file));
        if (file == fileOwners.end()) continue;
        const auto [owner, inserted] = owners.try_emplace({rule.shader, rule.hash}, file->second);
        if (!inserted && owner->second != file->second && owner->second != shared)
        {
            owner->second = shared;
            ++result.sharedHashes;
        }
    }
    return result;
}

std::vector<RocketPackage> DiscoverRocketPackages(runtime::Game game, HostGraphicsApi api, const fs::path& selectedHost)
{
    if (game == runtime::Game::AzurPromilia && api != HostGraphicsApi::Dx11) return {};
    return DiscoverRocketCatalog(game, api, selectedHost);
}

std::vector<RocketPackage> ScanModCatalog(runtime::Game game, HostGraphicsApi api,
    const fs::path& selectedHost, const fs::path& scanRoot, ModCatalogSource source)
{
    if (game == runtime::Game::AzurPromilia && api != HostGraphicsApi::Dx11) return {};
    if (source == ModCatalogSource::Legacy && scanRoot.empty())
        return DiscoverRocketPackages(game, api, selectedHost);
    return CatalogFolder(scanRoot, source);
}
#endif

#ifndef F6_MI_ASI
fs::path SelectionCatalogRoot(runtime::Game game, const runtime::Selection& selection)
{
    if (!selection.scanRoot.empty()) return fs::u8path(selection.scanRoot);
    if (!selection.bundledHost.empty()) return {};
    const auto* directory = RocketGameDirectory(game);
    if (!directory || !selection.hostRoot.empty()) return {};
    // Older standalone installs persisted only the selected INI below F6-Mods/<game>.
    // Recognise that layout lexically; arbitrary package parents are not scan roots.
    const auto paths = ParsePackagePaths(selection.ini);
    if (paths.empty() || !paths.front().is_absolute()) return {};
    auto parent = paths.front().lexically_normal().parent_path();
    for (; parent.has_relative_path(); parent = parent.parent_path())
        if (_wcsicmp(parent.filename().c_str(), directory) == 0 &&
            _wcsicmp(parent.parent_path().filename().c_str(), L"F6-Mods") == 0)
        {
            const auto prefix = LowerAscii(PathUtf8(parent)) + '/';
            if (std::all_of(paths.begin(), paths.end(), [&](const auto& path) {
                    return LowerAscii(PathUtf8(path.lexically_normal())).starts_with(prefix);
                })) return parent;
            break;
        }
    return {};
}

std::shared_ptr<const RocketCatalogScan> RocketCatalogScan::Start(runtime::Game game, HostGraphicsApi api,
    fs::path selectedHost, fs::path scanRoot, ModCatalogSource source)
{
    auto scan = std::shared_ptr<RocketCatalogScan>(new RocketCatalogScan(game, api, std::move(selectedHost), std::move(scanRoot), source));
    struct Job
    {
        std::shared_ptr<RocketCatalogScan> scan;

        static void CALLBACK Run(PTP_CALLBACK_INSTANCE, void* context) noexcept
        {
            const std::unique_ptr<Job> job(static_cast<Job*>(context));
            auto& scan = *job->scan;
            try
            {
                scan.packages_ = ScanModCatalog(scan.game_, scan.api_, scan.selectedHost_, scan.scanRoot_, scan.source_);
            }
            catch (...) { scan.failed_ = true; }
            scan.ready_.store(true, std::memory_order_release);
        }
    };
    auto* job = new Job{scan};
    if (!TrySubmitThreadpoolCallback(Job::Run, job, nullptr))
    {
        delete job;
        scan->failed_ = true;
        scan->ready_.store(true, std::memory_order_release);
    }
    return scan;
}
#endif
}
