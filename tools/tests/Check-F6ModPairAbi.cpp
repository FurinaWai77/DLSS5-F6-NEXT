#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <cstdio>
#include "../../OptiScaler/mods/MiAsiApi.h"

int wmain(int argc, wchar_t** argv)
{
    if (argc != 2 || !std::filesystem::path(argv[1]).is_absolute()) return 2;
    const auto module = LoadLibraryExW(argv[1], nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) return 3;
    const auto entry = reinterpret_cast<mi::GetAsiApi>(GetProcAddress(module, mi::AsiEntryPoint));
    const auto* table = entry ? entry(mi::AsiRevision, sizeof(mi::AsiApi), mi::AsiBuildFingerprint) : nullptr;
    const bool match = table && table->load && table->compile && table->compileResize && table->scan && table->assess &&
        table->authorizationStatus && table->authorized && table->restoreAuthorization && table->authorize &&
        !entry(mi::AsiRevision + 1, sizeof(mi::AsiApi), mi::AsiBuildFingerprint) &&
        !entry(mi::AsiRevision, sizeof(mi::AsiApi) - 1, mi::AsiBuildFingerprint) &&
        !entry(mi::AsiRevision, sizeof(mi::AsiApi), mi::AsiBuildFingerprint ^ 1);
    std::printf("%s: %s revision=%u table=%zu fingerprint=%016llX\n", match ? "PASS" : "FAIL",
        mi::AsiEntryPoint, mi::AsiRevision, sizeof(mi::AsiApi), static_cast<unsigned long long>(mi::AsiBuildFingerprint));
    FreeLibrary(module);
    return match ? 0 : 1;
}
