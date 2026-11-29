#include "MiAsiApi.h"

namespace
{
template <auto Function, typename Result, typename... Args>
bool Call(Result& result, Args... args) noexcept
{
    try
    {
        result = Function(args...);
        return true;
    }
    catch (...) { return false; }
}
}

extern "C" __declspec(dllexport) const mi::AsiApi* F6ModGetApiV5(
    std::uint32_t revision, std::uint32_t tableSize, std::uint64_t fingerprint) noexcept
{
    static constexpr mi::AsiApi api {Call<gimi::LoadConfig>, Call<gimi::CompilePlan>, Call<gimi::CompileBufferResizeRules>,
                                   Call<gimi::ScanModCatalog>, Call<gimi::AssessModSelection>,
                                   mi::auth::Read, mi::auth::Authorized, mi::auth::Restore, mi::auth::Request};
    return revision == mi::AsiRevision && tableSize == sizeof(api) && fingerprint == mi::AsiBuildFingerprint ? &api : nullptr;
}
