#include "MiAsiApi.h"
#include <Windows.h>
#include <atomic>
#include <stdexcept>

namespace
{
std::atomic<const mi::AsiApi*> loadedApi {nullptr};
std::atomic<bool> startupComplete {false};

const mi::AsiApi* LoadApi()
{
    HMODULE host = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&LoadApi), &host)) return nullptr;
    std::wstring path(32768, L'\0');
    const auto length = GetModuleFileNameW(host, path.data(), static_cast<DWORD>(path.size()));
    if (!length || length >= path.size()) return nullptr;
    path.resize(length);
    const auto asiPath = std::filesystem::path(path).parent_path() / L"F6Mod.asi";
    const auto module = LoadLibraryExW(asiPath.c_str(), nullptr,
                                       LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) return nullptr;
    const auto getApi = reinterpret_cast<mi::GetAsiApi>(GetProcAddress(module, mi::AsiEntryPoint));
    const auto* api = getApi ? getApi(mi::AsiRevision, sizeof(mi::AsiApi), mi::AsiBuildFingerprint) : nullptr;
    HMODULE pinned = nullptr;
    const bool ready = api && api->load && api->compile && api->compileResize && api->scan && api->assess &&
        api->authorizationStatus && api->authorized && api->restoreAuthorization && api->authorize &&
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                           reinterpret_cast<LPCWSTR>(module), &pinned);
    FreeLibrary(module);
    return ready ? api : nullptr;
}

const mi::AsiApi* Api()
{
    // The pinned module owns config and plan destructors, including plans
    // retained while GPU work retires.
    static const auto* api = []() noexcept -> const mi::AsiApi* {
        try
        {
            const auto* loaded = LoadApi();
            loadedApi.store(loaded, std::memory_order_release);
            return loaded;
        }
        catch (...) { return nullptr; }
    }();
    return api;
}

constexpr auto Missing = "F6Mod.asi is missing or incompatible with this OptiScaler build.";
}

namespace gimi
{
bool IsMiAsiAvailable() noexcept
{
    return loadedApi.load(std::memory_order_acquire) != nullptr;
}

bool IsMiAsiStartupComplete() noexcept
{
    return startupComplete.load(std::memory_order_acquire);
}

bool IsMiAuthorized() noexcept
{
    const auto* api = loadedApi.load(std::memory_order_acquire);
    return api && api->authorized();
}

mi::auth::Status MiAuthorizationStatus() noexcept
{
    if (const auto* api = loadedApi.load(std::memory_order_acquire)) return api->authorizationStatus();
    return mi::auth::Status::Unavailable;
}

void RestoreMiAuthorization() noexcept
{
    if (const auto* api = Api()) api->restoreAuthorization();
    startupComplete.store(true, std::memory_order_release);
}

void RequestMiAuthorization(const char* token) noexcept
{
    if (const auto* api = loadedApi.load(std::memory_order_acquire)) api->authorize(token);
}

LoadResult LoadConfig(const LoadRequest& request)
{
    const auto* api = Api();
    LoadResult result;
    if (api && api->load(result, request)) return result;
    return {nullptr, {{DiagnosticCode::Io, {request.root, 1}, api ? "Mod configuration failed." : Missing}}};
}

CompileResult CompilePlan(const CompileRequest& request)
{
    const auto* api = Api();
    CompileResult result;
    if (api && api->compile(result, request)) return result;
    return {nullptr, {{DiagnosticCode::Io, {}, api ? "Mod plan compilation failed." : Missing}}};
}

BufferResizeResult CompileBufferResizeRules(const Config& config)
{
    const auto* api = Api();
    BufferResizeResult result;
    if (api && api->compileResize(result, config)) return result;
    return {{}, {{DiagnosticCode::Io, {}, api ? "Mod buffer rules failed." : Missing}}};
}

std::vector<RocketPackage> ScanModCatalog(runtime::Game game, HostGraphicsApi api,
    const std::filesystem::path& selectedHost, const std::filesystem::path& scanRoot, ModCatalogSource source)
{
    const auto* module = Api();
    std::vector<RocketPackage> result;
    if (module && module->scan(result, game, api, selectedHost, scanRoot, source)) return result;
    throw std::runtime_error(module ? "Mod catalog scan failed." : Missing);
}

std::vector<RocketPackage> DiscoverRocketPackages(runtime::Game game, HostGraphicsApi api,
    const std::filesystem::path& selectedHost)
{
    return ScanModCatalog(game, api, selectedHost, {}, ModCatalogSource::Legacy);
}

ModSelectionAssessment AssessModSelection(runtime::Game game, HostGraphicsApi api, const runtime::Selection& selection)
{
    const auto* module = Api();
    ModSelectionAssessment result;
    if (module && module->assess(result, game, api, selection)) return result;
    result.error = module ? "Mod selection assessment failed." : Missing;
    return result;
}
}
