#pragma once
#include <cstdint>
#include <string_view>

namespace gimi::runtime
{
enum class Game : std::uint8_t { Unknown, Genshin, StarRail, ZenlessZoneZero };

// Admission uses the actual executable basename, never a launcher selection or
// graphics feature label. A recognized process still needs an explicit user
// selection and the same complete command/resource contracts as every other MI.
constexpr Game GameFromExecutable(std::wstring_view executable) noexcept
{
    struct Entry { std::wstring_view name; Game game; };
    constexpr Entry games[] = {{L"yuanshen.exe", Game::Genshin}, {L"genshinimpact.exe", Game::Genshin},
                              {L"starrail.exe", Game::StarRail}, {L"zenlesszonezero.exe", Game::ZenlessZoneZero}};
    for (const auto& entry : games)
    {
        if (entry.name.size() != executable.size()) continue;
        bool match = true;
        for (std::size_t i = 0; i < executable.size(); ++i)
        {
            const auto c = executable[i];
            const auto lower = c >= L'A' && c <= L'Z' ? c + (L'a' - L'A') : c;
            if (lower != entry.name[i]) { match = false; break; }
        }
        if (match) return entry.game;
    }
    return Game::Unknown;
}
}
