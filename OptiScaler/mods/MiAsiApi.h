#pragma once

#include "MiAuthorization.h"
#include "gimi/GimiPlan.h"
#include "gimi/MiRocketCatalog.h"

namespace mi
{
// Private interface for a co-built x64 pair using the same MSVC runtime.
// Change the revision when changing any type passed through this table.
inline constexpr std::uint32_t AsiRevision = 5;
inline constexpr std::uint64_t AsiBuildFingerprint = (std::uint64_t{_MSC_FULL_VER} << 32) |
    (std::uint64_t{_MSVC_STL_UPDATE} << 8) | (std::uint64_t{_ITERATOR_DEBUG_LEVEL} << 4)
#ifdef _CPPRTTI
    | 8
#endif
#ifdef _DEBUG
    | 4
#endif
#ifdef _DLL
    | 2
#endif
#ifdef _MT
    | 1
#endif
    ;
struct AsiApi
{
    bool (*load)(gimi::LoadResult&, const gimi::LoadRequest&) noexcept;
    bool (*compile)(gimi::CompileResult&, const gimi::CompileRequest&) noexcept;
    bool (*compileResize)(gimi::BufferResizeResult&, const gimi::Config&) noexcept;
    bool (*scan)(std::vector<gimi::RocketPackage>&, gimi::runtime::Game, gimi::HostGraphicsApi,
                 const std::filesystem::path&, const std::filesystem::path&, gimi::ModCatalogSource) noexcept;
    bool (*assess)(gimi::ModSelectionAssessment&, gimi::runtime::Game, gimi::HostGraphicsApi,
                   const gimi::runtime::Selection&) noexcept;
    decltype(&auth::Read) authorizationStatus;
    decltype(&auth::Authorized) authorized;
    decltype(&auth::Restore) restoreAuthorization;
    decltype(&auth::Request) authorize;
};
inline constexpr char AsiEntryPoint[] = "F6ModGetApiV5";
using GetAsiApi = const AsiApi* (*)(std::uint32_t revision, std::uint32_t tableSize, std::uint64_t fingerprint) noexcept;
}

namespace gimi
{
bool IsMiAsiAvailable() noexcept;
bool IsMiAsiStartupComplete() noexcept;
bool IsMiAuthorized() noexcept;
mi::auth::Status MiAuthorizationStatus() noexcept;
void RestoreMiAuthorization() noexcept;
void RequestMiAuthorization(const char* token) noexcept;
}
